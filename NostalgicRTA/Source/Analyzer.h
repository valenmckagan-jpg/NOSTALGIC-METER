#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>

// Motor del analizador. No modifica el audio: solo lo mide.
// 31 filtros pasabanda de tercio de octava (Butterworth de orden 6), como los de un RTA de rack.

inline float powerToDb (double p) noexcept { return p > 1.0e-14 ? (float) (10.0 * std::log10 (p)) : -140.0f; }

constexpr int numBands = 31;
constexpr std::array<float, numBands> bandNominal {
    20, 25, 31.5f, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600,
    2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000 };

// Frecuencia central exacta (base 10, IEC 61260)
inline double bandCentre (int i) noexcept { return 1000.0 * std::pow (10.0, (i - 17) / 10.0); }

class BandFilter
{
public:
    void design (double centre, double fs) noexcept
    {
        using C = std::complex<double>;
        const double pi = 3.14159265358979323846, half = std::pow (10.0, 0.05);
        const double top = 0.4875 * fs;                                   // la banda de 20 kHz no entra entera a 44,1 kHz
        const double f1 = std::min (centre / half, top * 0.88), f2 = std::min (centre * half, top);
        const double w1 = 2.0 * fs * std::tan (pi * f1 / fs), w2 = 2.0 * fs * std::tan (pi * f2 / fs);
        const double w0 = std::sqrt (w1 * w2), bw = w2 - w1;

        int s = 0;
        auto stage = [&] (C pole)                                         // polo analógico -> biquad digital
        {
            const C z = (2.0 * fs + pole) / (2.0 * fs - pole);
            a1[s] = -2.0 * z.real();
            a2[s] = std::norm (z);
            ++s;
        };
        for (int k = 0; k < 2; ++k)
        {
            const C lp = k == 0 ? C (-0.5, 0.86602540378443864676) : C (-1.0, 0.0);
            const C half1 = lp * bw * 0.5, root = std::sqrt (half1 * half1 - w0 * w0);
            if (k == 0) { stage (half1 + root); stage (half1 - root); }
            else        stage (half1 + root);
        }

        // Ganancia 1 en el centro
        const double wc = 2.0 * std::atan (w0 / (2.0 * fs));
        for (int i = 0; i < 3; ++i)
        {
            const C e1 = std::polar (1.0, -wc), e2 = std::polar (1.0, -2.0 * wc);
            b0[i] = 1.0 / std::abs ((1.0 - e2) / (1.0 + a1[i] * e1 + a2[i] * e2));
        }
        reset();
    }

    void reset() noexcept { for (auto& s : z1) s[0] = s[1] = 0.0; for (auto& s : z2) s[0] = s[1] = 0.0; power[0] = power[1] = 0.0; }

    void process (const float* const* in, int n, double coef) noexcept
    {
        double p0 = power[0], p1 = power[1];
        for (int i = 0; i < n; ++i)
        {
            double x[2] { in[0][i], in[1][i] };
            for (int s = 0; s < 3; ++s)
                for (int c = 0; c < 2; ++c)
                {
                    const double v = x[c] * b0[s], y = v + z1[s][c];
                    z1[s][c] = z2[s][c] - a1[s] * y;
                    z2[s][c] = -v - a2[s] * y;
                    x[c] = y;
                }
            p0 += (x[0] * x[0] - p0) * coef;
            p1 += (x[1] * x[1] - p1) * coef;
        }
        power[0] = p0;
        power[1] = p1;
    }

    double power[2] {};

private:
    double b0[3] {}, a1[3] {}, a2[3] {}, z1[3][2] {}, z2[3][2] {};
};

// Duplica la frecuencia de muestreo para que las bandas agudas sean exactas a 44,1 y 48 kHz
class Doubler
{
public:
    Doubler()
    {
        auto bessel = [] (double x) { double sum = 1, term = 1; for (int k = 1; k < 30; ++k) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; } return sum; };
        double total = 0;
        for (int i = 0; i < taps; ++i)
        {
            const double t = i - taps / 2 + 0.5, w = 2.0 * t / taps;
            fir[(size_t) i] = std::sin (3.14159265358979323846 * t) / (3.14159265358979323846 * t) * bessel (5.2 * std::sqrt (std::max (0.0, 1 - w * w))) / bessel (5.2);
            total += fir[(size_t) i];
        }
        for (auto& f : fir) f /= total;
        reset();
    }

    void reset() noexcept { line.fill (0.0f); pos = 0; }

    void process (const float* in, float* out, int n) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            pos = pos == 0 ? taps - 1 : pos - 1;
            line[(size_t) pos] = line[(size_t) (pos + taps)] = in[i];
            const float* z = line.data() + pos;
            double y = 0;
            for (int k = 0; k < taps; ++k) y += fir[(size_t) k] * z[k];
            out[2 * i] = z[taps / 2];
            out[2 * i + 1] = (float) y;
        }
    }

private:
    static constexpr int taps = 72;
    std::array<double, taps> fir;
    std::array<float, 2 * taps> line;
    int pos = 0;
};

class Analyzer
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        fs = sampleRate > 0 ? sampleRate : 48000.0;
        firstHigh = fs < 80000.0 ? 20 : numBands;                         // desde 2 kHz para arriba
        for (int b = 0; b < numBands; ++b) bank[(size_t) b].design (bandCentre (b), b >= firstHigh ? 2.0 * fs : fs);
        for (auto& v : twice) v.assign ((size_t) std::max (1, maxBlock) * 2, 0.0f);
        for (auto& d : doubler) d.reset();
        peakFall = std::pow (10.0, -(20.0 / 1.7) / 20.0 / fs);            // el pico cae 20 dB en 1,7 s
        rmsCoef = 1.0 - std::exp (-1.0 / (0.3 * fs));
        for (int c = 0; c < 2; ++c)
        {
            peak[c] = rms[c] = 0.0;
            peakDb[c].store (-140.0f); rmsDb[c].store (-140.0f); maxPeak[c].store (0.0f);
            for (auto& v : bandPower[c]) v.store (0.0f);
        }
        wasActive = false;
    }

    // Con la ventana cerrada solo mide el master, para no gastar procesador
    void process (const float* const* in, int n, bool slow, bool bandsActive) noexcept
    {
        for (int c = 0; c < 2; ++c)
        {
            double p = peak[c], r = rms[c];
            float top = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const double a = std::abs ((double) in[c][i]);
                p = std::max (a, p * peakFall);
                r += (a * a - r) * rmsCoef;
                top = std::max (top, (float) a);
            }
            peak[c] = p;
            rms[c] = r;
            peakDb[c].store (powerToDb (p * p), std::memory_order_relaxed);
            rmsDb[c].store (powerToDb (r), std::memory_order_relaxed);

            float old = maxPeak[c].load (std::memory_order_relaxed);
            while (top > old && ! maxPeak[c].compare_exchange_weak (old, top)) {}
        }

        if (bandsActive && ! wasActive) { for (auto& b : bank) b.reset(); for (auto& d : doubler) d.reset(); }
        wasActive = bandsActive;
        if (! bandsActive) return;

        const double seconds = slow ? 1.0 : 0.125, coef = 1.0 - std::exp (-1.0 / (seconds * fs)), coefHigh = 1.0 - std::exp (-1.0 / (seconds * 2.0 * fs));
        const float* high[2] { twice[0].data(), twice[1].data() };
        if (firstHigh < numBands) for (int c = 0; c < 2; ++c) doubler[c].process (in[c], twice[c].data(), n);
        for (size_t b = 0; b < (size_t) numBands; ++b)
        {
            if ((int) b >= firstHigh) bank[b].process (high, 2 * n, coefHigh);
            else                      bank[b].process (in, n, coef);
            for (int c = 0; c < 2; ++c) bandPower[c][b].store ((float) bank[b].power[c], std::memory_order_relaxed);
        }
    }

    // source: 0 = L+R (promedio de potencia), 1 = L, 2 = R
    double power (int band, int source) const noexcept
    {
        const double l = bandPower[0][(size_t) band].load (std::memory_order_relaxed), r = bandPower[1][(size_t) band].load (std::memory_order_relaxed);
        return source == 1 ? l : (source == 2 ? r : 0.5 * (l + r));
    }

    std::atomic<float> peakDb[2] { -140.0f, -140.0f }, rmsDb[2] { -140.0f, -140.0f }, maxPeak[2] { 0.0f, 0.0f };

private:
    double fs = 48000.0, peakFall = 0, rmsCoef = 0, peak[2] {}, rms[2] {};
    bool wasActive = false;
    int firstHigh = numBands;
    Doubler doubler[2];
    std::vector<float> twice[2];
    std::array<BandFilter, numBands> bank;
    std::array<std::atomic<float>, numBands> bandPower[2];
};
