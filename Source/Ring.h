#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

// Ultimos segundos de audio, para dibujarlos. Escribe el hilo de audio y lee la ventana.
// Los tamaños son fijos: nunca se pide memoria mientras suena.
struct Ring
{
    static constexpr int size = 1 << 20, block = 64, blocks = size / block, deepSize = 4096;
    enum Kind { left = 0, right, mid, side };

    std::vector<float> audio[2], low[4], high[4], deep[2];
    std::atomic<std::int64_t> pos { 0 }, deepPos { 0 };
    std::atomic<double> rate { 48000.0 }, deepRate { 1500.0 };

    Ring()
    {
        for (auto& v : audio) v.assign ((size_t) size, 0.0f);
        for (auto& v : low) v.assign ((size_t) blocks, 0.0f);
        for (auto& v : high) v.assign ((size_t) blocks, 0.0f);
        for (auto& v : deep) v.assign ((size_t) deepSize, 0.0f);
    }

    void copyFrom (const Ring& o)
    {
        for (int i = 0; i < 2; ++i) { audio[i] = o.audio[i]; deep[i] = o.deep[i]; }
        for (int i = 0; i < 4; ++i) { low[i] = o.low[i]; high[i] = o.high[i]; }
        pos.store (o.pos.load()); deepPos.store (o.deepPos.load()); rate.store (o.rate.load()); deepRate.store (o.deepRate.load());
    }

    float get (int kind, std::int64_t i) const noexcept
    {
        const auto k = (size_t) (i & (size - 1));
        const float l = audio[0][k], r = audio[1][k];
        return kind == left ? l : (kind == right ? r : (kind == mid ? 0.5f * (l + r) : 0.5f * (l - r)));
    }
};

// Baja la frecuencia de muestreo a la mitad, dejando pasar los graves intactos (rechazo de 120 dB)
class Halver
{
public:
    Halver()
    {
        auto bessel = [] (double x) { double sum = 1, term = 1; for (int k = 1; k < 40; ++k) { term *= (x / (2 * k)) * (x / (2 * k)); sum += term; } return sum; };
        double total = 0;
        for (int i = 0; i < taps; ++i)
        {
            const double t = i - taps / 2, w = 2.0 * t / (taps + 1), pi = 3.14159265358979323846;
            fir[i] = (i == taps / 2 ? 0.5 : std::sin (pi * t * 0.5) / (pi * t)) * bessel (12.0 * std::sqrt (std::max (0.0, 1 - w * w))) / bessel (12.0);
            total += fir[i];
        }
        for (auto& f : fir) f /= total;
    }
    void reset() noexcept { for (auto& v : line) v = 0; at = 0; odd = false; }
    bool step (double x, double& out) noexcept
    {
        at = at == 0 ? taps - 1 : at - 1;
        line[at] = line[at + taps] = x;
        odd = ! odd;
        if (odd) return false;
        double y = 0;
        for (int i = 0; i < taps; ++i) y += fir[i] * line[at + i];
        out = y;
        return true;
    }

private:
    static constexpr int taps = 35;
    double fir[taps], line[2 * taps] {};
    int at = 0;
    bool odd = false;
};

class RingWriter
{
public:
    explicit RingWriter (Ring& r) : ring (r) {}

    void prepare (double fs) noexcept
    {
        stages = 0;
        double r = fs;
        while (r > 1900.0 && stages < maxStages) { r *= 0.5; ++stages; }
        for (auto& c : chain) for (auto& h : c) h.reset();
        ring.rate.store (fs);
        ring.deepRate.store (r);
        fill = 0;
    }

    void write (const float* const* in, int n) noexcept
    {
        auto p = ring.pos.load (std::memory_order_relaxed), d = ring.deepPos.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i, ++p)
        {
            const float l = in[0][i], r = in[1][i], v[4] { l, r, 0.5f * (l + r), 0.5f * (l - r) };
            const auto k = (size_t) (p & (Ring::size - 1));
            ring.audio[0][k] = l;
            ring.audio[1][k] = r;

            if ((p & (Ring::block - 1)) == 0 || fill == 0) { for (int c = 0; c < 4; ++c) lo[c] = hi[c] = v[c]; fill = 1; }
            else for (int c = 0; c < 4; ++c) { lo[c] = std::min (lo[c], v[c]); hi[c] = std::max (hi[c], v[c]); }
            if ((p & (Ring::block - 1)) == Ring::block - 1)
                for (int c = 0; c < 4; ++c) { ring.low[c][k / Ring::block] = lo[c]; ring.high[c][k / Ring::block] = hi[c]; }

            bool ready = false;
            for (int c = 0; c < 2; ++c)
            {
                double x = in[c][i];
                ready = true;
                for (int s = 0; s < stages && ready; ++s) ready = chain[c][s].step (x, x);
                if (ready) ring.deep[c][(size_t) (d & (Ring::deepSize - 1))] = (float) x;
            }
            if (ready) ++d;
        }
        ring.deepPos.store (d, std::memory_order_release);
        ring.pos.store (p, std::memory_order_release);
    }

private:
    static constexpr int maxStages = 8;
    Ring& ring;
    Halver chain[2][maxStages];
    float lo[4] {}, hi[4] {};
    int stages = 0, fill = 0;
};
