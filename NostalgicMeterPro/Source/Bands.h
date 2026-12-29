#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <vector>

// Correlador por bandas y medicion general de fase y balance. No modifica el audio: solo lo mide.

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

    void reset() noexcept { for (auto& s : z1) s[0] = s[1] = 0.0; for (auto& s : z2) s[0] = s[1] = 0.0; power[0] = power[1] = cross = 0.0; }

    void process (const float* const* in, int n, double coef) noexcept
    {
        double p0 = power[0], p1 = power[1], pc = cross, t0 = top[0], t1 = top[1];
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
            pc += (x[0] * x[1] - pc) * coef;
            t0 = std::max (t0, std::abs (x[0]));
            t1 = std::max (t1, std::abs (x[1]));
        }
        top[0] = t0;
        top[1] = t1;
        power[0] = p0;
        power[1] = p1;
        cross = pc;
    }

    double power[2] {}, cross = 0;   // potencia de L y R, y producto entre ambos
    double top[2] {};                // pico desde que se puso en cero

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

// Filtro de cruce Linkwitz-Riley de orden 4, para la vista de cuatro bandas
class Crossover
{
public:
    void design (double f, double fs, bool high) noexcept
    {
        const double w = std::tan (3.14159265358979323846 * std::min (f, 0.45 * fs) / fs), n = 1.0 / (1.0 + std::sqrt (2.0) * w + w * w);
        b0 = (high ? 1.0 : w * w) * n;
        b1 = (high ? -2.0 : 2.0 * w * w) * n;
        a1 = 2.0 * (w * w - 1.0) * n;
        a2 = (1.0 - std::sqrt (2.0) * w + w * w) * n;
    }
    void reset() noexcept { for (auto& s : z) for (auto& c : s) c[0] = c[1] = 0.0; }
    double step (double x, int ch) noexcept
    {
        for (auto& s : z)
        {
            const double y = b0 * x + s[ch][0];
            s[ch][0] = b1 * x - a1 * y + s[ch][1];
            s[ch][1] = b0 * x - a2 * y;
            x = y;
        }
        return x;
    }

private:
    double b0 = 1, b1 = 0, a1 = 0, a2 = 0, z[2][2][2] {};
};

// Correlacion entre dos potencias: +1 iguales, 0 sin relacion, -1 opuestos. noSignal si alguno esta en silencio
constexpr float noSignal = -9.0f;
inline float correlation (double ll, double rr, double lr) noexcept
{
    return ll < 1.0e-10 || rr < 1.0e-10 ? noSignal : (float) std::max (-1.0, std::min (1.0, lr / std::sqrt (ll * rr)));
}

class PhaseMeter
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        fs = sampleRate > 0 ? sampleRate : 48000.0;
        firstHigh = fs < 80000.0 ? 20 : numBands;   // desde 2 kHz se mide al doble de frecuencia, para que sea exacto
        for (int b = 0; b < numBands; ++b) bank[(size_t) b].design (bandCentre (b), b >= firstHigh ? 2.0 * fs : fs);
        for (auto& v : twice) v.assign ((size_t) std::max (1, maxBlock) * 2, 0.0f);
        coef = 1.0 - std::exp (-1.0 / (0.3 * fs));
        ll = rr = lr = 0.0;
        cut[0] = 0.0f;
        lastMode = -1;
    }

    // mode: 0 = sin bandas, o la cantidad de bandas: 4, 10 o 31
    void process (const float* const* in, int n, int mode, float seconds, const float* cuts) noexcept
    {
        for (int i = 0; i < n; ++i)
        {
            const double l = in[0][i], r = in[1][i];
            ll += (l * l - ll) * coef;
            rr += (r * r - rr) * coef;
            lr += (l * r - lr) * coef;
        }
        total.store (correlation (ll, rr, lr), std::memory_order_relaxed);
        const double a = std::sqrt (ll), b = std::sqrt (rr);
        balance.store (a + b > 1.0e-5 ? (float) (a / (a + b)) : -1.0f, std::memory_order_relaxed);

        const int kind = mode == 4 ? 4 : (mode == 0 ? 0 : 31);
        if (kind != lastMode)
        {
            for (auto& f : bank) f.reset();
            for (auto& d : doubler) d.reset();
            for (auto& f : split) f.reset();
            for (auto& q : quad) q[0] = q[1] = q[2] = 0.0;
            lastMode = kind;
        }
        if (kind == 0) return;

        if (kind == 4)
        {
            if (cuts[0] != cut[0] || cuts[1] != cut[1] || cuts[2] != cut[2])
                for (int k = 0; k < 3; ++k) { cut[k] = cuts[k]; split[2 * k].design (cut[k], fs, false); split[2 * k + 1].design (cut[k], fs, true); }
            const double c = 1.0 - std::exp (-1.0 / (seconds * fs));
            for (int i = 0; i < n; ++i)
            {
                double y[4][2];
                for (int ch = 0; ch < 2; ++ch)
                {
                    const double x = in[ch][i], h1 = split[1].step (x, ch), h2 = split[3].step (x, ch);
                    y[0][ch] = split[0].step (x, ch);
                    y[1][ch] = split[2].step (h1, ch);
                    y[2][ch] = split[4].step (h2, ch);
                    y[3][ch] = split[5].step (x, ch);
                }
                for (int k = 0; k < 4; ++k)
                {
                    quad[k][0] += (y[k][0] * y[k][0] - quad[k][0]) * c;
                    quad[k][1] += (y[k][1] * y[k][1] - quad[k][1]) * c;
                    quad[k][2] += (y[k][0] * y[k][1] - quad[k][2]) * c;
                }
            }
            for (int k = 0; k < 4; ++k) band[(size_t) k].store (correlation (quad[k][0], quad[k][1], quad[k][2]), std::memory_order_relaxed);
            return;
        }

        const double c = 1.0 - std::exp (-1.0 / (seconds * fs)), cHigh = 1.0 - std::exp (-1.0 / (seconds * 2.0 * fs));
        const float* high[2] { twice[0].data(), twice[1].data() };
        if (firstHigh < numBands) for (int ch = 0; ch < 2; ++ch) doubler[ch].process (in[ch], twice[ch].data(), n);
        for (int b2 = 0; b2 < numBands; ++b2)
        {
            if (b2 >= firstHigh) bank[(size_t) b2].process (high, 2 * n, cHigh);
            else                 bank[(size_t) b2].process (in, n, c);
        }
        if (mode == 10)      // una octava son tres tercios
            for (int o = 0; o < 10; ++o)
            {
                double p = 0, q = 0, x = 0;
                for (int b2 = 1 + 3 * o; b2 < 4 + 3 * o; ++b2) { p += bank[(size_t) b2].power[0]; q += bank[(size_t) b2].power[1]; x += bank[(size_t) b2].cross; }
                band[(size_t) o].store (correlation (p, q, x), std::memory_order_relaxed);
            }
        else
            for (int b2 = 0; b2 < numBands; ++b2) { const auto& f = bank[(size_t) b2]; band[(size_t) b2].store (correlation (f.power[0], f.power[1], f.cross), std::memory_order_relaxed); }
    }

    std::atomic<float> total { noSignal }, balance { -1.0f };
    std::array<std::atomic<float>, numBands> band {};

private:
    double fs = 48000.0, coef = 0, ll = 0, rr = 0, lr = 0, quad[4][3] {};
    float cut[3] {};
    int firstHigh = numBands, lastMode = -1;
    Doubler doubler[2];
    Crossover split[6];
    std::vector<float> twice[2];
    std::array<BandFilter, numBands> bank;
};
