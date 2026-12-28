#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>

// Balística de los medidores. No modifica el audio: solo lo mide.

inline float gainToDb (double g) noexcept { return g > 1.0e-7 ? (float) (20.0 * std::log10 (g)) : -140.0f; }

// Aguja de VU: sistema de segundo orden. Llega al 99 % en 300 ms y se pasa apenas ~1,5 %.
class Needle
{
public:
    void prepare (double sampleRate) noexcept
    {
        dt = 1.0 / sampleRate;
        reset (0.0);
    }

    void reset (double v) noexcept { x = v; vel = 0.0; }

    void step (double target) noexcept
    {
        vel += (w * w * (target - x) - 2.0 * zeta * w * vel) * dt;
        x += vel * dt;
    }

    double get() const noexcept { return std::max (0.0, x); }

private:
    static constexpr double w = 13.6, zeta = 0.80;
    double x = 0.0, vel = 0.0, dt = 1.0 / 48000.0;
};

class ChannelMeter
{
public:
    void prepare (double sr) noexcept
    {
        vu.prepare (sr);
        ppmAttack  = 1.0 - std::exp (-1.0 / (0.0032 * sr));
        ppmRelease = std::pow (10.0, -(24.0 / 2.8) / 20.0 / sr);   // cae 24 dB en 2,8 s
        dbfsRelease = std::pow (10.0, -(20.0 / 1.7) / 20.0 / sr);  // cae 20 dB en 1,7 s
        splCoef = 1.0 - std::exp (-1.0 / (0.125 * sr));            // respuesta "Fast"
        ppm = dbfs = spl = 0.0;
        publish();
    }

    void process (const float* in, int n) noexcept
    {
        float blockPeak = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            double a = std::abs ((double) in[i]);
            if (! (a < 1.0e6)) a = 0.0;   // ignora valores inválidos

            vu.step (a * 1.5707963267948966);                      // promedio de una senoide = su pico
            ppm = a > ppm ? ppm + (a - ppm) * ppmAttack : ppm * ppmRelease;
            dbfs = std::max (a, dbfs * dbfsRelease);
            spl += (a * a - spl) * splCoef;
            blockPeak = std::max (blockPeak, (float) a);
        }

        if (blockPeak > maxPeak.load (std::memory_order_relaxed))
            maxPeak.store (blockPeak, std::memory_order_relaxed);

        if (blockPeak >= 0.8912509f)                               // -1 dBFS
            peakFlag.store (true, std::memory_order_relaxed);

        publish();
    }

    std::atomic<float> vuDb { -140.0f }, ppmDb { -140.0f }, dbfsDb { -140.0f }, splDb { -140.0f };
    std::atomic<float> maxPeak { 0.0f };
    std::atomic<bool> peakFlag { false };

private:
    void publish() noexcept
    {
        vuDb.store (gainToDb (vu.get()), std::memory_order_relaxed);
        ppmDb.store (gainToDb (ppm * 1.016), std::memory_order_relaxed);
        dbfsDb.store (gainToDb (dbfs), std::memory_order_relaxed);
        splDb.store (gainToDb (std::sqrt (spl)), std::memory_order_relaxed);
    }

    Needle vu;
    double ppm = 0, dbfs = 0, spl = 0;
    double ppmAttack = 0, ppmRelease = 0, dbfsRelease = 0, splCoef = 0;
};
