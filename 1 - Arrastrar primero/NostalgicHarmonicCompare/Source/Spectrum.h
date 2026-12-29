#pragma once
#include "Fft.h"
#include "Link.h"
#include <array>
#include <algorithm>

inline double toDb (double p) { return p > 1.0e-30 ? 10.0 * std::log10 (p) : -300.0; }
inline double fromDb (double d) { return std::pow (10.0, d / 10.0); }

// Un análisis terminado. Los valores son potencia: un seno de pico 1.0 (0 dBFS) vale 1
struct Spectrum
{
    double fs = 0.0;
    int size = 0, window = Window::blackmanHarris;
    std::vector<float> main, low;       // banda completa, y graves con más detalle

    bool valid() const { return fs > 0.0 && size > 0 && (int) main.size() == size / 2 + 1; }
    bool hasLow() const { return (int) low.size() == Grid::lowSize / 2 + 1; }
    double binWidth() const { return fs / size; }
    double lowWidth() const { return Grid::lowRate (fs) / Grid::lowSize; }

    // Potencia entre dos frecuencias, sin doble conteo por la ventana
    template <typename Weight> double band (double a, double b, Weight&& weight) const
    {
        const double split = hasLow() ? juce::jlimit (0.0, Grid::lowLimit (fs), juce::jmax (100.0, 10.0 * binWidth())) : 0.0;
        double sum = 0.0;
        auto add = [&] (const std::vector<float>& s, double width, double from, double to, double enbw)
        {
            const int first = juce::jmax (2, (int) std::ceil (from / width)), last = juce::jmin ((int) s.size() - 1, (int) std::ceil (to / width) - 1);
            for (int k = first; k <= last; ++k) sum += s[(size_t) k] * weight (k * width) / enbw;
        };
        if (split > 0.0 && a < split) add (low, lowWidth(), a, juce::jmin (b, split), Window::enbw (Window::hann));
        if (b > split) add (main, binWidth(), juce::jmax (a, split), b + binWidth() * 0.5, Window::enbw (window));
        return sum;
    }

    // Lo que se dibuja en una columna que va de a hasta b
    double column (double a, double b, bool lowOnly) const
    {
        const double centre = 0.5 * (a + b);
        if (lowOnly) return ! hasLow() || b > Grid::lowLimit (fs) ? 0.0 : read (low, lowWidth(), a, b);
        const double mainBand = Window::enbw (window) * binWidth(), cross = juce::jmin (mainBand / 0.12, Grid::lowLimit (fs) * 0.9);

        if (hasLow() && centre < cross)
        {
            // En graves el ancho de cada lectura crece con la frecuencia, hasta empalmar con el FFT principal
            const double w = lowWidth(), e = Window::enbw (Window::hann);
            const double width = juce::jmax (e * w, b - a, mainBand * centre / cross);
            const double own = read (low, w, centre - 0.01 * w, centre + 0.01 * w);
            const int c = (int) std::lround (centre / w), r = juce::jmax (1, (int) std::lround (width / w * 0.5));
            // El fondo se promedia sin contar los picos, así un zumbido se ve como una línea y no como un bloque
            float bins[512]; int count = 0; const int step = juce::jmax (1, (2 * r + 1) / 400);
            for (int k = juce::jmax (1, c - r); k <= c + r && k < (int) low.size() && count < 512; k += step) bins[count++] = low[(size_t) k];
            if (count < 3) return own;
            std::nth_element (bins, bins + count / 2, bins + count);
            const double limit = 12.0 * bins[count / 2]; double sum = 0.0; int used = 0;
            for (int i = 0; i < count; ++i) if (bins[i] <= limit) { sum += bins[i]; ++used; }
            const double noise = used > 0 ? sum / used * width / (e * w) : 0.0;
            return own > 12.0 * noise ? own : (width > 3.0 * e * w ? noise : juce::jmax (noise * 0.5, own));
        }
        if (! hasLow() && b < Window::lobe (window) * binWidth()) return 0.0;      // ahí solo hay derrame de la continua
        return read (main, binWidth(), a, b);
    }

    static double read (const std::vector<float>& s, double width, double a, double b)
    {
        const double p = juce::jlimit (0.0, (double) s.size() - 1.001, 0.5 * (a + b) / width);
        const int first = (int) std::ceil (a / width), last = (int) std::ceil (b / width) - 1;
        if (last - first < 1)      // zoom: se une un punto con el otro
        {
            const auto i = (size_t) p; const double t = p - (double) i;
            return fromDb (toDb (s[i]) * (1.0 - t) + toDb (s[i + 1]) * t);
        }
        double sum = 0.0, top = 0.0; int count = 0;
        for (int k = juce::jmax (0, first); k <= last && k < (int) s.size(); ++k) { sum += s[(size_t) k]; top = juce::jmax (top, (double) s[(size_t) k]); ++count; }
        if (count == 0) return 0.0;
        const double mean = sum / count;
        return top > 10.0 * mean || count < 6 ? top : mean;       // un pico angosto nunca se pierde
    }
};

struct Weighting
{
    static double a (double f)
    {
        const double q = f * f, n = 12194.0 * 12194.0;
        const double r = n * q * q / ((q + 20.6 * 20.6) * std::sqrt ((q + 107.7 * 107.7) * (q + 737.9 * 737.9)) * (q + n));
        return r * r * fromDb (2.0);
    }
    static double itu (double f)
    {
        const double h1 = -4.737338981378384e-24 * std::pow (f, 6) + 2.043828333606125e-15 * std::pow (f, 4) - 1.363894795463638e-7 * f * f + 1.0;
        const double h2 = 1.306612257412824e-19 * std::pow (f, 5) - 2.118150887518656e-11 * std::pow (f, 3) + 5.559488023498642e-4 * f;
        const double r = 1.246332637532143e-4 * f / std::sqrt (h1 * h1 + h2 * h2);
        return r * r * fromDb (18.2);
    }
};

struct Harmonics
{
    static constexpr int count = 10;
    double tone = 0.0;
    std::array<double, count> level {};      // dBFS de H1 a H10
    std::array<bool, count> seen {};         // supera el ruido
    int inside = 0;                          // cuántos entran en el muestreo
    double thd = -1.0;                       // en %, negativo si no se puede medir
    double even = 0.0;                       // parte par de la distorsión, 0 a 1
    std::array<int, 3> order {};             // los más fuertes, 0 si no hay

    bool valid() const { return thd >= 0.0; }
};

inline Harmonics measureHarmonics (const Spectrum& s, double tone)
{
    Harmonics h; h.tone = tone;
    if (! s.valid() || tone <= 0.0) return h;
    const bool lowBand = Grid::usesLow (tone, s.fs, s.size);
    if (lowBand && ! s.hasLow()) return h;
    const auto& d = lowBand ? s.low : s.main;
    const double width = lowBand ? s.lowWidth() : s.binWidth(), enbw = Window::enbw (lowBand ? (int) Window::hann : s.window);
    const double spacing = tone / width;
    int lobe = lowBand ? 2 : Window::lobe (s.window);
    if (lowBand) lobe = juce::jmin (lobe, juce::jmax (1, (int) ((spacing - 1.0) / 2.0)));
    if (spacing < 2 * lobe + 1) return h;            // el bloque es muy chico para este tono
    const double limit = lowBand ? Grid::lowLimit (s.fs) : s.fs * 0.5;

    std::vector<float> around;
    double total = 0.0, evens = 0.0, base = 0.0;
    std::array<double, Harmonics::count> power {};
    for (int n = 1; n <= Harmonics::count; ++n)
    {
        h.level[(size_t) n - 1] = -300.0;
        const int c = (int) std::lround (n * tone / width);
        if (n * tone >= limit || c + lobe >= (int) d.size()) break;
        h.inside = n;
        double sum = 0.0, top = 0.0;
        for (int k = juce::jmax (1, c - lobe); k <= c + lobe; ++k) { sum += d[(size_t) k]; top = juce::jmax (top, (double) d[(size_t) k]); }
        around.clear();
        const int reach = juce::jmin (lobe + 26, (int) (spacing * 0.5));
        for (int o = lobe + 1; o <= reach; ++o)
        {
            if (c - o > lobe) around.push_back (d[(size_t) (c - o)]);
            if (c + o < (int) d.size()) around.push_back (d[(size_t) (c + o)]);
        }
        double floor = 0.0;
        if (! around.empty()) { std::nth_element (around.begin(), around.begin() + (long) around.size() / 2, around.end()); floor = around[around.size() / 2]; }
        const double p = juce::jmax (0.0, sum - floor * (2 * lobe + 1)) / enbw;
        h.level[(size_t) n - 1] = toDb (p);
        h.seen[(size_t) n - 1] = top > 8.0 * floor && p > 1.0e-21;
        if (n == 1) base = p;
        else if (h.seen[(size_t) n - 1]) { power[(size_t) n - 1] = p; total += p; if (n % 2 == 0) evens += p; }
    }
    if (base < 1.0e-12 || ! h.seen[0]) return h;
    h.thd = 100.0 * std::sqrt (total / base);
    h.even = total > 0.0 ? evens / total : 0.0;
    for (int i = 0; i < 3; ++i)
    {
        int best = 0;
        for (int n = 2; n <= Harmonics::count; ++n) if (power[(size_t) n - 1] > (best ? power[(size_t) best - 1] : 0.0)) best = n;
        h.order[(size_t) i] = best;
        if (best) power[(size_t) best - 1] = 0.0;
    }
    return h;
}

struct Noise
{
    double total = -300.0, weightedA = -300.0, weightedItu = -300.0;   // dBFS
    double hum = 0.0, humLevel = -300.0;                               // frecuencia del zumbido, 0 si no hay
    bool silent() const { return total < -230.0; }
    double bits() const { return juce::jmax (0.0, (-total - 1.76) / 6.02); }
};

inline Noise measureNoise (const Spectrum& s, double from, double to)
{
    Noise n;
    if (! s.valid()) return n;
    to = juce::jmin (to, s.fs * 0.5);
    n.total = toDb (s.band (from, to, [] (double) { return 1.0; }));
    n.weightedA = toDb (s.band (from, to, [] (double f) { return Weighting::a (f); }));
    n.weightedItu = toDb (s.band (from, to, [] (double f) { return Weighting::itu (f); }));

    // Zumbido de red: 50 o 60 Hz y sus múltiplos
    if (s.hasLow())
    {
        double best = 0.0;
        const double w = s.lowWidth();
        std::vector<float> around;
        for (int base : { 50, 60 })
            for (int m = 1; m <= 4; ++m)
            {
                const int c = (int) std::lround (base * m / w);
                double top = 0.0; around.clear();
                for (int k = c - 1; k <= c + 1; ++k) top = juce::jmax (top, (double) s.low[(size_t) k]);
                for (int o = 5; o <= 18; ++o) { around.push_back (s.low[(size_t) (c - o)]); around.push_back (s.low[(size_t) (c + o)]); }
                std::nth_element (around.begin(), around.begin() + 14, around.end());
                double sum = 0.0; for (int k = c - 2; k <= c + 2; ++k) sum += s.low[(size_t) k];
                if (top > 25.0 * around[14] && top > 1.0e-20 && top > best) { best = top; n.hum = base * m; n.humLevel = toDb (sum / Window::enbw (Window::hann)); }
            }
    }
    return n;
}
