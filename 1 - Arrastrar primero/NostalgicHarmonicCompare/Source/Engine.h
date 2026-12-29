#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Spectrum.h"

struct Settings
{
    int block = 65536, overlap = 2, average = 2, window = Window::blackmanHarris;   // overlap: 0, 50, 75 y 87.5 %
    double hopFraction() const { static const double h[] { 1.0, 0.5, 0.25, 0.125 }; return h[juce::jlimit (0, 3, overlap)]; }
    double averageSeconds() const { static const double s[] { 0.0, 0.2, 1.0, 3.0, 1.0e9 }; return s[juce::jlimit (0, 4, average)]; }
    bool operator== (const Settings& o) const { return block == o.block && overlap == o.overlap && average == o.average && window == o.window; }
};

// Analiza en un hilo aparte: el audio solo deja las muestras en una cola y nunca espera
class Engine : private juce::Thread
{
public:
    Engine() : juce::Thread ("Harmonic Compare") { queue.resize ((size_t) fifo.getTotalSize()); }
    ~Engine() override { stop(); }

    void prepare (double sampleRate) { rate.store (sampleRate); restart(); }
    void start() { restart(); if (! isThreadRunning()) startThread (juce::Thread::Priority::low); }
    void stop() { signalThreadShouldExit(); notify(); stopThread (3000); }
    void restart() { ++resets; }
    void clearAverage() { ++clears; }

    void configure (const Settings& s) { const juce::ScopedLock l (lock); if (! (s == wanted)) { wanted = s; ++resets; } }

    // Desde el hilo de audio
    void push (const double* x, int n)
    {
        if (! active.load()) return;
        int a, na, b, nb; fifo.prepareToWrite (n, a, na, b, nb);
        for (int i = 0; i < na; ++i) queue[(size_t) (a + i)] = x[i];
        for (int i = 0; i < nb; ++i) queue[(size_t) (b + i)] = x[na + i];
        fifo.finishedWrite (na + nb);
        if (na + nb < n) lost.store (true);
    }

    bool latest (Spectrum& out, juce::uint32& seenVersion)
    {
        const juce::ScopedLock l (lock);
        if (version == seenVersion) return false;
        seenVersion = version; out = shown; return true;
    }

    // Una captura junta varios análisis nuevos y los promedia
    void capture (int graves) { const juce::ScopedLock l (lock); lowFrames = graves; capturing = true; done = false; progress = 0.0f; ++captures; }
    void cancelCapture() { const juce::ScopedLock l (lock); capturing = done = false; }
    bool isCapturing() const { const juce::ScopedLock l (lock); return capturing; }
    float captureProgress() const { const juce::ScopedLock l (lock); return progress; }
    bool takeCapture (Spectrum& out) { const juce::ScopedLock l (lock); if (! done) return false; done = false; out = std::move (captured); return true; }

    std::atomic<bool> active { false };

private:
    struct Decimator      // baja la frecuencia de muestreo a la mitad con un filtro de 170 dB
    {
        std::vector<double> h, z; int pos = 0, phase = 0;
        void prepare (double transition)      // en fracción de la frecuencia de entrada
        {
            const double beta = 0.1102 * (170.0 - 8.7);
            int n = (int) std::ceil ((170.0 - 8.0) / (2.285 * 2.0 * RealFft::pi * transition)) | 1;
            h.resize ((size_t) n); z.assign ((size_t) n * 2, 0.0); pos = phase = 0;
            auto bessel = [] (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 60; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
            const double c = (n - 1) * 0.5; double sum = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double d = i - c, r = d / c, s = std::abs (d) < 1.0e-9 ? 0.5 : std::sin (RealFft::pi * d * 0.5) / (RealFft::pi * d);
                h[(size_t) i] = s * bessel (beta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / bessel (beta); sum += h[(size_t) i];
            }
            for (auto& v : h) v /= sum;
        }
        bool push (double x, double& y)
        {
            const int n = (int) h.size();
            z[(size_t) pos] = z[(size_t) (pos + n)] = x; if (++pos == n) pos = 0;
            phase ^= 1; if (phase) return false;
            const double* p = z.data() + pos; double s = 0.0;
            for (int i = 0; i < n; ++i) s += p[i] * h[(size_t) i];
            y = s; return true;
        }
    };

    struct Band          // muestras recientes, ventana, FFT y promedio de una banda
    {
        std::vector<double> ring, frame, power, mean, sum; Window window; RealFft fft;
        int size = 0, write = 0, filled = 0, sinceHop = 0, hop = 1, frames = 0, sinceTaken = 0, fresh = 0; double weight = 0.0;
        bool due = false;
        void prepare (int n, int type, int hopSize)
        {
            size = n; hop = juce::jmax (1, hopSize); fft.prepare (n); window.prepare (type, n);
            ring.assign ((size_t) n, 0.0); frame.resize ((size_t) n); power.resize ((size_t) n / 2 + 1);
            mean.assign (power.size(), 0.0); sum.assign (power.size(), 0.0);
            write = filled = sinceHop = frames = sinceTaken = fresh = 0; weight = 0.0; due = false;
        }
        void push (double x)
        {
            ring[(size_t) write] = x; if (++write == size) write = 0;
            if (filled < size) ++filled;
            if (fresh < size) ++fresh;
            ++sinceTaken;
            if (++sinceHop >= hop) { sinceHop = 0; due = true; }
        }
        bool ready() const { return due && filled == size; }
        void analyse()
        {
            due = false;
            const auto first = (size_t) (size - write);
            for (size_t i = 0; i < (size_t) size; ++i) frame[i] = (i < first ? ring[i + (size_t) write] : ring[i - first]) * window.w[i];
            fft.power (frame.data(), power.data());
            for (auto& p : power) p *= window.scale;
        }
        void average (double seconds, double elapsed)
        {
            weight += 1.0;
            const double k = juce::jmax (1.0 / weight, seconds > 0.0 ? 1.0 - std::exp (-elapsed / seconds) : 1.0);
            for (size_t i = 0; i < mean.size(); ++i) mean[i] += k * (power[i] - mean[i]);
        }
        void collect() { for (size_t i = 0; i < sum.size(); ++i) sum[i] += power[i]; ++frames; sinceTaken = 0; }
        void beginCollect() { std::fill (sum.begin(), sum.end(), 0.0); frames = fresh = 0; sinceTaken = size; }
        static void copy (const std::vector<double>& from, std::vector<float>& to, double scale) { to.resize (from.size()); for (size_t i = 0; i < from.size(); ++i) to[i] = (float) (from[i] * scale); }
    };

    static constexpr int mainFrames = 10;

    void prepareAll()
    {
        fs = rate.load();
        { const juce::ScopedLock l (lock); now = wanted; }
        main.prepare (now.block, now.window, (int) (now.block * now.hopFraction()));
        const int d = Grid::decimation (fs);
        low.prepare (Grid::lowSize, Window::hann, (int) (Grid::lowSize * juce::jmin (0.0625, now.hopFraction())));
        stages.clear();
        const double keep = Grid::lowLimit (fs);
        for (int k = 1; k < d; k *= 2) { stages.emplace_back(); const double in = fs / k; stages.back().prepare ((in * 0.5 - 2.0 * keep) / in); }
        elapsedMain = elapsedLow = 0.0;
    }

    void publish (Spectrum& s, const std::vector<double>& a, double scaleA, const std::vector<double>& b, double scaleB, bool withLow) const
    {
        s.fs = fs; s.size = now.block; s.window = now.window;
        Band::copy (a, s.main, scaleA);
        if (withLow) Band::copy (b, s.low, scaleB); else s.low.clear();
    }

    void run() override
    {
        int seenReset = -1, seenClear = -1, seenCapture = 0;
        std::vector<double> chunk (4096);
        while (! threadShouldExit())
        {
            if (rate.load() <= 0.0) { wait (30); continue; }
            if (seenReset != resets.load() || lost.exchange (false))
            {
                seenReset = resets.load(); seenClear = clears.load();
                fifo.finishedRead (fifo.getNumReady()); prepareAll();
                const juce::ScopedLock l (lock); if (capturing) { progress = 0.0f; seenCapture = captures - 1; }
            }
            if (seenClear != clears.load()) { seenClear = clears.load(); main.weight = low.weight = 0.0; main.filled = low.filled = 0; }
            bool take; { const juce::ScopedLock l (lock); take = capturing; if (seenCapture != captures) { seenCapture = captures; main.beginCollect(); low.beginCollect(); } }

            const int ready = juce::jmin (fifo.getNumReady(), (int) chunk.size());
            if (ready == 0) { wait (4); continue; }
            int a, na, b, nb; fifo.prepareToRead (ready, a, na, b, nb);
            for (int i = 0; i < na; ++i) chunk[(size_t) i] = queue[(size_t) (a + i)];
            for (int i = 0; i < nb; ++i) chunk[(size_t) (na + i)] = queue[(size_t) (b + i)];
            fifo.finishedRead (na + nb);

            bool changed = false;
            for (int i = 0; i < ready; ++i)
            {
                double x = chunk[(size_t) i];
                main.push (x);
                bool deep = true;
                for (auto& s : stages) { double y; if (! s.push (x, y)) { deep = false; break; } x = y; }
                if (deep) low.push (x);

                // Con bloques chicos se analiza como mucho cada 5 ms: más rápido no se llega a ver
                elapsedMain += 1.0 / fs;
                if (main.ready() && elapsedMain >= 0.005)
                {
                    // Si la PC va atrasada se saltea este análisis, así la imagen no se acumula
                    if (fifo.getNumReady() > juce::jmax (main.hop * 2, (int) (fs * 0.25)) && ! take) { main.due = false; continue; }
                    main.analyse(); main.average (now.averageSeconds(), elapsedMain); elapsedMain = 0.0; changed = true;
                    if (take && main.fresh == main.size && main.sinceTaken >= main.size / 4 && main.frames < 400) main.collect();
                }
                if (deep)
                {
                    elapsedLow += Grid::decimation (fs) / fs;
                    if (low.ready())
                    {
                        low.analyse(); low.average (now.averageSeconds(), elapsedLow); elapsedLow = 0.0; changed = true;
                        if (take && low.fresh == low.size && low.sinceTaken >= low.size / 4) low.collect();
                    }
                }
            }

            if (changed && main.weight > 0.0)
            {
                const juce::ScopedLock l (lock);
                publish (shown, main.mean, 1.0, low.mean, 1.0, low.weight > 0.0); ++version;
            }
            if (take)
            {
                const float m = juce::jmin (1.0f, (float) main.frames / mainFrames), g = juce::jmin (1.0f, (float) low.frames / lowFrames);
                const float p = 0.5f * juce::jmin ((float) low.fresh / (float) low.size, 1.0f) + 0.5f * juce::jmin (m, g);
                const juce::ScopedLock l (lock);
                if (capturing) progress = p;
                if (capturing && main.frames >= mainFrames && low.frames >= lowFrames)
                {
                    publish (captured, main.sum, 1.0 / main.frames, low.sum, 1.0 / low.frames, true);
                    capturing = false; done = true;
                }
            }
        }
    }

    juce::CriticalSection lock;       // entre este hilo y la ventana; el audio no lo usa
    juce::AbstractFifo fifo { 1 << 19 };
    std::vector<double> queue;
    std::atomic<bool> lost { false };
    std::atomic<int> resets { 0 }, clears { 0 };
    std::atomic<double> rate { 0.0 };
    Settings wanted, now;
    Spectrum shown, captured;
    juce::uint32 version = 0;
    int captures = 0, lowFrames = 1;      // graves: cuántos análisis de esa banda espera la captura
    bool capturing = false, done = false;
    float progress = 0.0f;
    double fs = 0.0, elapsedMain = 0.0, elapsedLow = 0.0;
    Band main, low;
    std::vector<Decimator> stages;
};
