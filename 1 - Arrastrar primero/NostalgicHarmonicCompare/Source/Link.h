#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <cmath>

// Cuadrícula de frecuencias que comparten el generador y el analizador.
// Todas las frecuencias son k * fs / modulo, así cada tono cae exacto en un punto del FFT.
struct Grid
{
    static constexpr int lowSize = 16384;

    static int decimation (double fs) { int d = 1; while (fs / (d * 2) >= 5400.0) d *= 2; return d; }
    static juce::int64 modulus (double fs) { return (juce::int64) decimation (fs) * lowSize; }
    static double lowRate (double fs) { return fs / decimation (fs); }
    static double lowLimit (double fs) { return 0.4 * lowRate (fs); }        // hasta acá es plana la banda de graves
    static double lowToneMax (double fs) { return lowLimit (fs) / 12.0; }

    // Tonos tan graves que el bloque principal no separa sus armónicos: se miden en la banda de graves
    static bool usesLow (double f, double fs, int n) { return f <= lowToneMax (fs) && f * n / fs < 20.0; }

    static juce::int64 snap (double f, double fs, int n)
    {
        const auto m = modulus (fs);
        const juce::int64 step = usesLow (f, fs, n) ? 1 : juce::jmax ((juce::int64) 1, m / n);
        const auto last = m / 2 / step - 1;
        const auto k = (juce::int64) std::llround (f * (double) m / fs / (double) step);
        return juce::jlimit ((juce::int64) (step == 1 ? 3 : 1), last, k) * step;
    }
    static double frequency (double f, double fs, int n) { return (double) snap (f, fs, n) * fs / (double) modulus (fs); }
};

// Estado del generador, común a todas las copias del plugin abiertas en el programa
struct Link
{
    std::atomic<double> tone { 1000.0 };
    std::atomic<float> level { -18.0f };
    std::atomic<bool> on { false }, silence { false }, listen { false };
    std::atomic<int> block { 65536 };
    std::atomic<juce::uint32> stamp { 0 };        // último momento en que trabajó un generador
    std::atomic<double> generatorRate { 0.0 };

    bool connected() const
    {
        const auto s = stamp.load();
        return s != 0 && juce::Time::getMillisecondCounter() - s < 700;
    }
};
