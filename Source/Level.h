#pragma once
#include "Bands.h"
#include <cstdint>

// Medidor de nivel: bandas y total con ponderacion Z, A o C; sonoridad en LUFS y contador de tiempo con senal.
// Todo en dBFS con la referencia de siempre: una senoide a fondo de escala marca 0.

constexpr float silence = -200.0f;
inline float sineDb (double power) noexcept { return power > 1.0e-20 ? (float) (10.0 * std::log10 (2.0 * power)) : silence; }

// Curvas A y C de IEC 61672. Los agudos se ajustan para que la curva sea buena tambien a 44,1 y 48 kHz
class Weighting
{
public:
    void design (int kind, double fs) noexcept
    {
        type = kind;
        const double pi = 3.14159265358979323846, corners[4] { 20.598997, 20.598997, 107.65265, 737.86223 };
        for (int i = 0; i < 4; ++i) { const double k = std::tan (pi * corners[i] / fs); hb[i] = 1.0 / (1.0 + k); ha[i] = (k - 1.0) / (k + 1.0); }
        // Caida de los agudos: un polo y un cero que dan exacto en continua y en un punto alto;
        // de todos los polos posibles queda el que menos se aparta de la curva en el resto
        const double f = 12194.217, high = std::min (16000.0, 0.42 * fs);
        auto want = [f] (double q) { return 1.0 / (1.0 + (q / f) * (q / f)); };
        double wave[8], goal[8], best = 1.0e9;
        for (int i = 0; i < 8; ++i) { const double q = high * (i + 1) / 8.0; wave[i] = std::cos (2.0 * pi * q / fs); goal[i] = want (q); }
        for (int k = 0; k < 400; ++k)
        {
            const double p = -0.6 + 1.55 * k / 400.0, s = 1.0 - p, t2 = goal[7] * (1.0 + p * p - 2.0 * p * wave[7]);
            const double both = (s * s - t2) / (2.0 * (1.0 - wave[7])), root = s * s - 4.0 * both;
            if (root < 0) continue;
            const double b0 = 0.5 * (s + std::sqrt (root)), b1 = s - b0;
            double worst = 0;
            for (int i = 0; i < 7; ++i) worst = std::max (worst, std::abs (std::log ((b0 * b0 + b1 * b1 + 2.0 * b0 * b1 * wave[i]) / (1.0 + p * p - 2.0 * p * wave[i]) / goal[i])));
            if (worst < best) { best = worst; lp = p; l0 = b0; l1 = b1; }
        }
        gain = std::pow (10.0, (kind == 1 ? 1.9997 : 0.0619) / 20.0);
        reset();
    }
    void reset() noexcept { for (auto& c : z) for (auto& v : c) v = 0; }
    void process (const float* in, float* out, int n, int ch) noexcept
    {
        if (type == 0) { std::copy (in, in + n, out); return; }
        auto* s = z[ch];
        const int stages = type == 1 ? 4 : 2;
        for (int i = 0; i < n; ++i)
        {
            double x = in[i] * gain;
            for (int k = 0; k < stages; ++k) { const double y = hb[k] * (x - s[2 * k]) - ha[k] * s[2 * k + 1]; s[2 * k] = x; s[2 * k + 1] = y; x = y; }
            for (int k = 4; k < 6; ++k)      { const double y = l0 * x + l1 * s[2 * k] + lp * s[2 * k + 1];   s[2 * k] = x; s[2 * k + 1] = y; x = y; }
            out[i] = (float) x;
        }
    }
private:
    int type = 0;
    double hb[4] {}, ha[4] {}, l0 = 1, l1 = 0, lp = 0, gain = 1, z[2][12] {};
};

class LevelMeter
{
public:
    enum { fast = 0, slow, peak };

    void prepare (double sampleRate, int maxBlock)
    {
        fs = sampleRate;
        firstHigh = fs < 80000.0 ? 20 : numBands;
        for (int b = 0; b < numBands; ++b) bank[(size_t) b].design (bandCentre (b), b >= firstHigh ? 2.0 * fs : fs);
        for (auto& v : twice) v.assign ((size_t) std::max (1, maxBlock) * 2, 0.0f);
        for (auto& v : shaped) v.assign ((size_t) std::max (1, maxBlock), 0.0f);
        lastBands = -1; lastWeight = -1; cut[0] = 0;
        clear();
    }
    void clear() noexcept
    {
        for (auto& f : bank) f.reset();
        for (auto& d : doubler) d.reset();
        for (auto& f : split) f.reset();
        for (auto& q : quad) q[0] = q[1] = 0;
        for (auto& h : held) h[0] = h[1] = 0;
        sum[0] = sum[1] = sumTop[0] = sumTop[1] = 0;
        for (auto& b : band) for (auto& v : b) v.store (silence);
        for (auto& v : total) v.store (silence);
        for (auto& v : totalRms) v.store (silence);
    }

    // count: 4, 10 o 31 bandas. weight: 0 = Z, 1 = A, 2 = C
    void process (const float* const* in, int n, int count, int weight, int response, const float* cuts) noexcept
    {
        if (weight != lastWeight) { shape.design (weight, fs); lastWeight = weight; }
        if ((count == 4) != (lastBands == 4)) clear();
        lastBands = count;
        for (int c = 0; c < 2; ++c) shape.process (in[c], shaped[c].data(), n, c);
        const float* x[2] { shaped[0].data(), shaped[1].data() };

        const double seconds = response == slow ? 1.0 : 0.125, coef = 1.0 - std::exp (-1.0 / (seconds * fs));
        const double fall = std::pow (10.0, -(20.0 / 1.7) / 20.0 * n / fs);     // el pico cae 20 dB en 1,7 s
        for (int c = 0; c < 2; ++c)
        {
            double p = sum[c], t = 0;
            for (int i = 0; i < n; ++i) { const double v = x[c][i]; p += (v * v - p) * coef; t = std::max (t, std::abs (v)); }
            sum[c] = p; sumTop[c] = std::max (t, sumTop[c] * fall);
            totalRms[c].store (sineDb (p), std::memory_order_relaxed);
            total[c].store (response == peak ? sineDb (0.5 * sumTop[c] * sumTop[c]) : sineDb (p), std::memory_order_relaxed);
        }

        auto publish = [&] (int b, int c, double power, double top)
        {
            auto& h = held[(size_t) b][c];
            h = std::max (top, h * fall);
            band[(size_t) b][(size_t) c].store (response == peak ? sineDb (0.5 * h * h) : sineDb (power), std::memory_order_relaxed);
        };

        if (count == 4)
        {
            if (std::abs (cuts[0] - cut[0]) + std::abs (cuts[1] - cut[1]) + std::abs (cuts[2] - cut[2]) > 0.0f)
                for (int k = 0; k < 3; ++k) { cut[k] = cuts[k]; split[2 * k].design (cut[k], fs, false); split[2 * k + 1].design (cut[k], fs, true); }
            double top[4][2] {};
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c)
                {
                    const double v = x[c][i], h1 = split[1].step (v, c), h2 = split[3].step (v, c);
                    const double y[4] { split[0].step (v, c), split[2].step (h1, c), split[4].step (h2, c), split[5].step (v, c) };
                    for (int k = 0; k < 4; ++k) { quad[k][c] += (y[k] * y[k] - quad[k][c]) * coef; top[k][c] = std::max (top[k][c], std::abs (y[k])); }
                }
            for (int k = 0; k < 4; ++k) for (int c = 0; c < 2; ++c) publish (k, c, quad[k][c], top[k][c]);
            return;
        }

        const double coefHigh = 1.0 - std::exp (-1.0 / (seconds * 2.0 * fs));
        const float* high[2] { twice[0].data(), twice[1].data() };
        if (firstHigh < numBands) for (int c = 0; c < 2; ++c) doubler[c].process (x[c], twice[c].data(), n);
        for (int b = 0; b < numBands; ++b)
        {
            auto& f = bank[(size_t) b];
            f.top[0] = f.top[1] = 0;
            if (b >= firstHigh) f.process (high, 2 * n, coefHigh); else f.process (x, n, coef);
        }
        if (count == 10)
            for (int o = 0; o < 10; ++o)
                for (int c = 0; c < 2; ++c)
                {
                    double p = 0, t = 0;
                    for (int b = 1 + 3 * o; b < 4 + 3 * o; ++b) { p += bank[(size_t) b].power[c]; t = std::max (t, bank[(size_t) b].top[c]); }
                    publish (o, c, p, t);
                }
        else
            for (int b = 0; b < numBands; ++b) for (int c = 0; c < 2; ++c) publish (b, c, bank[(size_t) b].power[c], bank[(size_t) b].top[c]);
    }

    std::array<std::array<std::atomic<float>, 2>, numBands> band {};
    std::array<std::atomic<float>, 2> total {}, totalRms {};     // total sigue a lo elegido; totalRms es siempre RMS

private:
    double fs = 48000.0, sum[2] {}, sumTop[2] {}, quad[4][2] {};
    std::array<std::array<double, 2>, numBands> held {};
    float cut[3] {};
    int firstHigh = numBands, lastBands = -1, lastWeight = -1;
    Weighting shape;
    Doubler doubler[2];
    Crossover split[6];
    std::vector<float> twice[2], shaped[2];
    std::array<BandFilter, numBands> bank;
};

// Sonoridad segun ITU-R BS.1770 y EBU R128, y tiempo con senal
class Loudness
{
public:
    static constexpr int history = 3000;            // 5 minutos, un punto cada 100 ms
    static constexpr float automatic = -110.5f;     // por debajo, el umbral es automatico

    Loudness() { for (auto& v : trace) v.store (silence); }

    void prepare (double sampleRate)
    {
        fs = sampleRate;
        const double pi = 3.14159265358979323846;
        {
            const double k = std::tan (pi * 1681.974450955533 / fs), q = 0.7071752369554196, vh = std::pow (10.0, 3.999843853973347 / 20.0), vb = std::pow (vh, 0.4996667741545416), a0 = 1.0 + k / q + k * k;
            b[0][0] = (vh + vb * k / q + k * k) / a0; b[0][1] = 2.0 * (k * k - vh) / a0; b[0][2] = (vh - vb * k / q + k * k) / a0;
            a[0][0] = 2.0 * (k * k - 1.0) / a0; a[0][1] = (1.0 - k / q + k * k) / a0;
        }
        {
            const double k = std::tan (pi * 38.13547087602444 / fs), q = 0.5003270373238773, a0 = 1.0 + k / q + k * k;
            b[1][0] = 1.0; b[1][1] = -2.0; b[1][2] = 1.0;
            a[1][0] = 2.0 * (k * k - 1.0) / a0; a[1][1] = (1.0 - k / q + k * k) / a0;
        }
        const double k = std::tan (pi * 20.0 / fs);
        hb = 1.0 / (1.0 + k); ha = (k - 1.0) / (k + 1.0);

        factor = fs < 80000.0 ? 4 : (fs < 160000.0 ? 2 : 1);
        auto bessel = [] (double x) { double s = 1, t = 1; for (int i = 1; i < 30; ++i) { t *= (x / (2 * i)) * (x / (2 * i)); s += t; } return s; };
        for (int p = 1; p < factor; ++p)
        {
            double all = 0;
            for (int i = 0; i < taps; ++i)
            {
                const double t = i - taps / 2 + 1 - (double) p / factor, w = 2.0 * t / taps;
                fir[p][i] = (std::abs (t) < 1.0e-9 ? 1.0 : std::sin (pi * t) / (pi * t)) * bessel (6.0 * std::sqrt (std::max (0.0, 1.0 - w * w))) / bessel (6.0);
                all += fir[p][i];
            }
            for (auto& v : fir[p]) v /= all;
        }
        stepLength = std::max (1, (int) std::lround (fs * 0.1));
        tickLength = std::max (1, (int) std::lround (fs * 0.05));
        for (auto& c : z) for (auto& s : c) s[0] = s[1] = 0;
        for (auto& c : line) for (auto& v : c) v = 0;
        for (auto& c : dc) for (auto& v : c) v = 0;
        at = filled = tickFilled = 0; energy = 0; tick[0] = tick[1] = 0;
        restart();
    }

    void process (const float* const* in, int n, float threshold, bool paused) noexcept
    {
        if (wantReset.exchange (false)) restart();
        for (int i = 0; i < n; ++i)
        {
            at = at == 0 ? taps - 1 : at - 1;
            for (int c = 0; c < 2; ++c)
            {
                double x = in[c][i];
                line[c][at] = line[c][at + taps] = x;
                if (! paused)
                {
                    peak = std::max (peak, std::abs (x));
                    for (int p = 1; p < factor; ++p) { const double* q = line[c] + at; double y = 0; for (int t = 0; t < taps; ++t) y += fir[p][t] * q[t]; peak = std::max (peak, std::abs (y)); }
                }
                const double h1 = hb * (x - dc[c][0]) - ha * dc[c][1]; dc[c][0] = x; dc[c][1] = h1;
                tick[c] += h1 * h1;
                for (int s = 0; s < 2; ++s)
                {
                    const double y = b[s][0] * x + z[c][s][0];
                    z[c][s][0] = b[s][1] * x - a[s][0] * y + z[c][s][1];
                    z[c][s][1] = b[s][2] * x - a[s][1] * y;
                    x = y;
                }
                energy += x * x;
            }
            if (++tickFilled >= tickLength) { listen (sineDb (std::max (tick[0], tick[1]) / tickFilled), threshold, paused); tickFilled = 0; tick[0] = tick[1] = 0; }
            if (++filled >= stepLength) { finish (energy / filled, paused); filled = 0; energy = 0; }
        }
        truePeak.store (peak > 1.0e-9 ? (float) (20.0 * std::log10 (peak)) : silence, std::memory_order_relaxed);
    }

    void reset() noexcept { wantReset.store (true); }

    std::atomic<float> momentary { silence }, shortTerm { silence }, integrated { silence }, range { 0 }, truePeak { silence }, usedThreshold { -70.0f };
    std::atomic<double> seconds { 0 };
    std::atomic<bool> signal { false };
    std::array<std::atomic<float>, history> trace;
    std::atomic<int> traceAt { 0 };

private:
    static constexpr int taps = 24, bins = 900;     // de -70 a +20 LUFS, cada 0,1
    static double loudness (double e) noexcept { return e > 1.0e-20 ? -0.691 + 10.0 * std::log10 (e) : -200.0; }
    static int bin (double l) noexcept { return std::max (0, std::min (bins - 1, (int) std::floor ((l + 70.0) * 10.0))); }

    void restart() noexcept
    {
        for (int i = 0; i < bins; ++i) { count[i] = shortCount[i] = 0; power[i] = shortPower[i] = 0; }
        for (auto& v : last) v = 0;
        steps = 0; peak = 0; run = 0; hold = 0; quiet = 0; learned = -70.0f; known = false;
        for (auto& v : recent) v = 0;
        integrated.store (silence); range.store (0); momentary.store (silence); shortTerm.store (silence); truePeak.store (silence); seconds.store (0);
        for (auto& v : trace) v.store (silence, std::memory_order_relaxed);
    }

    void finish (double e, bool paused) noexcept
    {
        for (int i = 29; i > 0; --i) last[i] = last[i - 1];
        last[0] = e;
        steps = std::min (steps + 1, 30);
        double m = 0, s = 0;
        for (int i = 0; i < 4; ++i) m += last[i] * 0.25;
        for (int i = 0; i < 30; ++i) s += last[i] / 30.0;
        const double lm = loudness (m), ls = loudness (s);
        momentary.store (steps >= 4 ? (float) lm : silence, std::memory_order_relaxed);
        shortTerm.store (steps >= 30 ? (float) ls : silence, std::memory_order_relaxed);
        if (paused) return;
        const int t = (traceAt.load (std::memory_order_relaxed) + 1) % history;
        trace[(size_t) t].store (steps >= 30 ? (float) ls : (steps >= 4 ? (float) lm : silence), std::memory_order_relaxed);
        traceAt.store (t, std::memory_order_release);

        if (steps >= 4 && lm > -70.0) { ++count[bin (lm)]; power[bin (lm)] += m; }
        if (steps >= 30 && ls > -70.0) { ++shortCount[bin (ls)]; shortPower[bin (ls)] += s; }
        double e1 = 0, n1 = 0, e2 = 0, n2 = 0;
        for (int i = 0; i < bins; ++i) { e1 += power[i]; n1 += count[i]; }
        if (n1 > 0)
        {
            const int gate = bin (std::max (-70.0, loudness (e1 / n1) - 10.0));
            for (int i = gate; i < bins; ++i) { e2 += power[i]; n2 += count[i]; }
            integrated.store (n2 > 0 ? (float) loudness (e2 / n2) : silence, std::memory_order_relaxed);
        }
        e1 = n1 = n2 = 0;
        for (int i = 0; i < bins; ++i) { e1 += shortPower[i]; n1 += shortCount[i]; }
        if (n1 > 0)
        {
            const int gate = bin (std::max (-70.0, loudness (e1 / n1) - 20.0));
            for (int i = gate; i < bins; ++i) n2 += shortCount[i];
            double seen = 0; int lo = -1, hi = gate;
            for (int i = gate; i < bins; ++i) { seen += shortCount[i]; if (lo < 0 && seen >= 0.10 * n2) lo = i; if (seen >= 0.95 * n2) { hi = i; break; } }
            range.store (0.1f * (float) (hi - std::max (gate, lo)), std::memory_order_relaxed);
        }
    }

    // Cada 50 ms. El umbral automatico aprende el ruido de fondo: un nivel bajo que se queda quieto 2 segundos.
    // Nunca pasa de -60 dBFS, asi que un sonido bajo pero claro siempre cuenta.
    void listen (float level, float threshold, bool paused) noexcept
    {
        const bool any = level > silence + 1;
        for (int i = 39; i > 0; --i) recent[i] = recent[i - 1];
        recent[0] = level;
        quiet = std::min (quiet + 1, 40);
        if (quiet >= 40 && any)
        {
            float lo = 100, hi = silence;
            for (auto v : recent) { lo = std::min (lo, v); hi = std::max (hi, v); }
            if (hi - lo < 5.0f && hi < -50.0f) { learned = known ? std::min (learned, hi + 3.0f) : hi + 3.0f; known = true; }
        }
        else if (quiet >= 40) { learned = std::min (learned, -90.0f); known = true; }      // silencio digital: no hay ruido que esquivar
        const float limit = threshold <= automatic ? std::max (-110.0f, std::min (-60.0f, learned)) : threshold;
        usedThreshold.store (limit, std::memory_order_relaxed);
        hold = level > limit ? 6 : std::max (0, hold - 1);          // los huecos de menos de 0,3 s no cortan
        signal.store (hold > 0, std::memory_order_relaxed);
        if (hold > 0 && ! paused) { run += (double) tickLength / fs; seconds.store (run, std::memory_order_relaxed); }
    }

    double fs = 48000.0, b[2][3] {}, a[2][2] {}, z[2][2][2] {}, hb = 1, ha = 0, dc[2][2] {}, fir[4][taps] {}, line[2][2 * taps] {};
    double energy = 0, last[30] {}, peak = 0, run = 0, tick[2] {}, power[bins] {}, shortPower[bins] {};
    std::int64_t count[bins] {}, shortCount[bins] {};
    float recent[40] {}, learned = -70.0f;
    int factor = 4, at = 0, filled = 0, stepLength = 4800, tickFilled = 0, tickLength = 2400, steps = 0, hold = 0, quiet = 0;
    bool known = false;
    std::atomic<bool> wantReset { false };
};
