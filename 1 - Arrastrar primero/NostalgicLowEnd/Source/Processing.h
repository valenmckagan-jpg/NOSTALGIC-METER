#pragma once
#include "Crossover.h"

struct BandSettings
{
    double mono = 0.0, comp = 0.0, width = 100.0, side = 0.0, harmonics = 0.0, attack = 0.0, clean = 0.0;   // dB, dB, %, dB, %, dB, dB
    bool monoOn = true, sideOn = true, defOn = true;
};

struct Follower { double y = 0.0, up = 0.0, dn = 0.0; void set (double a, double r, double fs) { up = 1.0 - std::exp (-1.0 / (a * fs)); dn = 1.0 - std::exp (-1.0 / (r * fs)); } double run (double x) { y += (x > y ? up : dn) * (x - y); return y; } };

inline double gainOf (double dB) { return std::pow (10.0, dB * 0.05); }
inline double dbOf (double x) { return 20.0 * std::log10 (std::max (x, 1.0e-9)); }

// Todo lo que se le hace a una banda. Con los controles en cero sale lo mismo que entra
struct BandProcessor
{
    void prepare (double sampleRate)
    {
        fs = sampleRate; *this = BandProcessor (sampleRate, 0);
    }
    BandProcessor() = default;

    void set (const BandSettings& b, bool now)
    {
        s = b;
        tMono = b.monoOn ? gainOf (b.mono) : 1.0;
        tSide = b.sideOn ? (b.width <= 0.01 ? 0.0 : b.width * 0.01 * gainOf (b.side)) : 1.0;
        tHarm = b.defOn ? b.harmonics * 0.005 : 0.0;
        if (now) { gMono = tMono; gSide = tSide; gHarm = tHarm; }
    }

    struct Out { double m, s, addedM, addedS, noAttackM, noAttackS; };

    Out run (double m, double sd)
    {
        // Volumen de la banda: rápido, lento y promedio de unos segundos
        const double p = m * m + sd * sd;
        const double e = rms.run (p), f = fast.run (p), l = slow.run (f), h = held.run (f);
        if (--count <= 0)
        {
            count = 16;
            const double L = 0.5 * dbOf (e), F = 0.5 * dbOf (f), S = 0.5 * dbOf (l), H = 0.5 * dbOf (h);      // e, f, l y h son potencia
            if (L > -60.0) { average = ready ? average + (L - average) * kAverage : L; ready = true; }
            // Compresión: baja las notas que sobresalen del promedio, sin umbral que ajustar
            tComp = s.monoOn && s.comp > 0.0 && ready ? gainOf (-s.comp * std::clamp ((L - average + 2.0) / 10.0, 0.0, 1.0)) : 1.0;
            const bool audible = F > -70.0;
            // Ataque: solo mientras el volumen está creciendo
            tAttack = s.defOn && s.attack > 0.0 && audible ? gainOf (s.attack * std::clamp ((F - S - 1.5) / 6.0, 0.0, 1.0)) : 1.0;
            // Limpieza: acorta la cola entre un golpe y el siguiente
            tClean = s.defOn && s.clean > 0.0 && H > -70.0 ? gainOf (-s.clean * std::clamp ((H - F - 2.0) / 10.0, 0.0, 1.0)) : 1.0;
        }
        move (gMono, tMono, kSlow); move (gSide, tSide, kSlow); move (gHarm, tHarm, kSlow);
        move (gComp, tComp, kSlow); move (gAttack, tAttack, tAttack > gAttack ? kFast : kSlow); move (gClean, tClean, tClean > gClean ? kFast : kSlow);

        const double cm = m * gMono * gComp, cs = sd * gSide;
        double extra = 0.0;
        if (gHarm > 0.0)
        {
            // Segundo y tercer armónico, en proporción fija a cualquier volumen. Al ser un polinomio no hay aliasing
            const double env = peak.run (std::abs (cm)) + 1.0e-7, u = std::clamp (cm / env, -1.3, 1.3), u2 = u * u;
            double lp, bp, hp; const double x = env * gHarm * ((2.0 * u2 - 1.0) + 0.7 * u * (4.0 * u2 - 3.0));
            block.run (x, cBlock, lp, bp, hp); extra = hp;
        }
        const double c = gClean, a = gAttack * c;
        Out o; o.m = cm * a + extra; o.s = cs * a;
        o.noAttackM = cm * c + extra; o.noAttackS = cs * c;
        o.addedM = extra + cm * c * (gAttack - 1.0); o.addedS = cs * c * (gAttack - 1.0);
        return o;
    }
    double reduction() const { return gComp; }

private:
    BandProcessor (double sampleRate, int) : fs (sampleRate)
    {
        rms.set (0.02, 0.15, fs); fast.set (0.003, 0.05, fs); slow.set (0.06, 0.05, fs); held.set (0.002, 0.45, fs); peak.set (0.003, 0.08, fs);
        cBlock.set (45.0, fs, std::sqrt (0.5));
        kSlow = 1.0 - std::exp (-1.0 / (0.015 * fs)); kFast = 1.0 - std::exp (-1.0 / (0.0012 * fs)); kAverage = 1.0 - std::exp (-16.0 / (3.0 * fs));
    }
    static void move (double& g, double t, double k) { if (g != t) { g += k * (t - g); if (std::abs (g - t) < 1.0e-7) g = t; } }

    double fs = 48000.0;
    BandSettings s;
    Follower rms, fast, slow, held, peak;
    Svf block; Svf::C cBlock;
    double average = -20.0, kAverage = 0.0, kSlow = 0.0, kFast = 0.0;
    double gMono = 1, gSide = 1, gHarm = 0, gComp = 1, gAttack = 1, gClean = 1, tMono = 1, tSide = 1, tHarm = 0, tComp = 1, tAttack = 1, tClean = 1;
    int count = 0; bool ready = false;
};

//==================================================== separación completa
struct Separator
{
    static constexpr int maxBands = 3;
    struct Settings { int bands = 2, slope = 24; bool linear = true; std::array<double, maxBands + 1> edge { 20, 60, 150, 250 };
        bool open() const { return edge[0] <= 20.5; } };       // en 20 Hz no se deja nada afuera por abajo

    void prepare (double sampleRate)
    {
        fs = sampleRate; int d = 1; while (fs / (d * 2) >= 5400.0) d *= 2;
        slowRate = fs / d;
        const auto stages = Resampler::design (fs, d, 0.4 * slowRate);
        one = Resampler::delayOf (stages); factor = d;
        latency = 2 * one + LowFir::half * d;
        for (int c = 0; c < 2; ++c) { decimator[c].prepare (stages, true); for (auto& r : rise[c]) r.prepare (stages, false); history[c].assign ((size_t) LowFir::taps * 2, 0.0); }
        for (auto& l : line) l.assign ((size_t) latency + 1, 0.0);
        reset();
    }
    void reset()
    {
        for (int c = 0; c < 2; ++c) { decimator[c].reset(); for (auto& r : rise[c]) r.reset(); std::fill (history[c].begin(), history[c].end(), 0.0); for (auto& v : held[c]) v = 0.0;
            for (auto& z : split[c]) z = {};
            for (auto& row : align[c]) for (auto& z : row) z = {};
        }
        for (auto& l : line) std::fill (l.begin(), l.end(), 0.0);
        n = 0; where = 0; at = 0; first = true;
    }
    void set (const Settings& next)
    {
        s = next;
        for (int i = 0; i <= s.bands; ++i)
        {
            const double f = s.edge[(size_t) i];
            if (first) smooth[(size_t) i] = f;
        }
        first = false;
    }
    int delay() const { return latencyFor (s.linear); }
    int latencyFor (bool isLinear) const { return isLinear ? latency : 0; }

    // Entra M y S; salen las bandas, lo que queda afuera y el original alineado en el tiempo
    void run (const double in[2], double band[2][maxBands], double rest[2], double dry[2])
    {
        if ((n & 15u) == 0) glide();
        if (s.linear) linear (in, band, rest, dry); else minimum (in, band, rest, dry);
        ++n;
    }

private:
    void glide()        // las frecuencias se mueven de a poco para que arrastrar no haga ruido
    {
        const double k = 1.0 - std::exp (-16.0 / (0.03 * fs));
        for (int i = 0; i <= s.bands; ++i)
        {
            auto& f = smooth[(size_t) i]; const double t = s.edge[(size_t) i];
            f = std::abs (f - t) < 0.0005 * t ? t : f + k * (t - f);
            if (! s.linear) cut[(size_t) i].set (f, fs, s.slope);
        }
    }

    void linear (const double in[2], double band[2][maxBands], double rest[2], double dry[2])
    {
        const bool open = s.open();
        double y[2]; bool slow = false;
        for (int c = 0; c < 2; ++c) slow = decimator[c].decimate (in[c], n, y[c]);
        if (slow)
        {
            for (int i = 0; i <= s.bands; ++i) fir[(size_t) i].set (s.edge[(size_t) i], slowRate, s.slope, fir[(size_t) i].h.empty());
            for (int c = 0; c < 2; ++c) history[c][(size_t) at] = history[c][(size_t) (at + LowFir::taps)] = y[c];
            if (++at == LowFir::taps) at = 0;
            for (int c = 0; c < 2; ++c) for (int i = open ? 1 : 0; i <= s.bands; ++i) held[c][i] = fir[(size_t) i].run (history[c].data() + at);
            for (int i = 0; i <= s.bands; ++i) fir[(size_t) i].advance();
        }
        for (int c = 0; c < 2; ++c)
        {
            auto& l = line[c]; l[(size_t) where] = in[c]; dry[c] = l[(size_t) ((where + 1) % (int) l.size())];
            double below = open ? 0.0 : rise[c][0].interpolate (held[c][0], n), previous = below, top = 0.0;
            for (int i = 1; i <= s.bands; ++i) { top = rise[c][i].interpolate (held[c][i], n); band[c][i - 1] = top - previous; previous = top; }
            rest[c] = dry[c] - top + below;
        }
        if (++where == (int) line[0].size()) where = 0;
    }

    void minimum (const double in[2], double band[2][maxBands], double rest[2], double dry[2])
    {
        const bool open = s.open(); const int N = s.bands;
        for (int c = 0; c < 2; ++c)
        {
            dry[c] = in[c]; double low, high;
            cut[(size_t) N].run (split[c][N], in[c], low, high);
            for (int i = N - 1; i >= (open ? 1 : 0); --i) high = cut[(size_t) i].allpass (align[c][N][i], high);
            rest[c] = high;
            for (int i = N - 1; i >= 1; --i)
            {
                double l, h; cut[(size_t) i].run (split[c][i], low, l, h);
                for (int j = i - 1; j >= (open ? 1 : 0); --j) h = cut[(size_t) j].allpass (align[c][i][j], h);
                band[c][i] = h; low = l;
            }
            if (! open) { double l, h; cut[0].run (split[c][0], low, l, h); band[c][0] = h; rest[c] += l; }
            else band[c][0] = low;
        }
    }

    double fs = 48000.0, slowRate = 6000.0; int factor = 8, one = 0, latency = 0;
    Settings s; std::array<double, maxBands + 1> smooth { 20, 60, 150, 250 }; bool first = true;
    unsigned n = 0; int where = 0, at = 0;
    Resampler decimator[2], rise[2][maxBands + 1];
    std::vector<double> history[2], line[2]; double held[2][maxBands + 1] {};
    std::array<LowFir, maxBands + 1> fir;
    std::array<Split, maxBands + 1> cut; Split::State split[2][maxBands + 1], align[2][maxBands + 1][maxBands + 1];
};

//==================================================== medición
struct TruePeak
{
    static constexpr int taps = 16; int phases = 4; std::vector<double> h; double z[taps * 2] {}; int pos = 0;
    void prepare (double fs)
    {
        phases = fs < 60000.0 ? 4 : (fs < 120000.0 ? 2 : 1); h.assign ((size_t) (phases * taps), 0.0);
        for (int p = 0; p < phases; ++p)
        {
            double sum = 0.0;
            for (int i = 0; i < taps; ++i) { const double d = i - (taps / 2 - 1) - (double) p / phases, w = std::abs (d) < taps / 2.0 ? 0.5 + 0.5 * std::cos (kPi * d / (taps / 2.0)) : 0.0; const double v = std::abs (d) < 1.0e-9 ? 1.0 : std::sin (kPi * d) / (kPi * d) * w; h[(size_t) (p * taps + i)] = v; sum += v; }
            for (int i = 0; i < taps; ++i) h[(size_t) (p * taps + i)] /= sum;
        }
        std::fill (std::begin (z), std::end (z), 0.0); pos = 0;
    }
    double run (double x)
    {
        z[pos] = z[pos + taps] = x; if (++pos == taps) pos = 0;
        double top = std::abs (x); const double* p = z + pos;
        for (int k = 1; k < phases; ++k) { double a = 0.0; const double* c = h.data() + k * taps; for (int i = 0; i < taps; ++i) a += c[i] * p[i]; top = std::max (top, std::abs (a)); }
        return top;
    }
};

struct Loudness     // ITU-R BS.1770, ventana de 3 segundos
{
    double b[2][5], z[2][2][2] {}; std::vector<double> blocks; double sum = 0.0, total = 0.0; int size = 4800, count = 0, at = 0; double value = -100.0;
    void prepare (double fs)
    {
        auto put = [this] (int i, double b0, double b1, double b2, double a0, double a1, double a2) { const double v[] { b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 }; std::copy (v, v + 5, b[i]); };
        { const double f = 1681.974450955533, g = 3.999843853973347, q = 0.7071752369554196, k = std::tan (kPi * f / fs), vh = std::pow (10.0, g / 20.0), vb = std::pow (vh, 0.4996667741545416);
          put (0, vh + vb * k / q + k * k, 2.0 * (k * k - vh), vh - vb * k / q + k * k, 1.0 + k / q + k * k, 2.0 * (k * k - 1.0), 1.0 - k / q + k * k); }
        { const double f = 38.13547087602444, q = 0.5003270373238773, k = std::tan (kPi * f / fs), a0 = 1.0 + k / q + k * k; put (1, 1.0, -2.0, 1.0, 1.0, 2.0 * (k * k - 1.0) / a0, (1.0 - k / q + k * k) / a0); }
        size = (int) (fs * 0.1); blocks.assign (30, 0.0); sum = total = 0.0; count = at = 0; value = -100.0; std::fill (&z[0][0][0], &z[0][0][0] + 8, 0.0);
    }
    void run (double l, double r)
    {
        double x[2] { l, r };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < 2; ++i) { const double y = b[i][0] * x[c] + z[c][i][0]; z[c][i][0] = b[i][1] * x[c] - b[i][3] * y + z[c][i][1]; z[c][i][1] = b[i][2] * x[c] - b[i][4] * y; x[c] = y; }
        sum += x[0] * x[0] + x[1] * x[1];
        if (++count == size) { total += sum / size - blocks[(size_t) at]; blocks[(size_t) at] = sum / size; at = (at + 1) % 30; count = 0; sum = 0.0; value = total > 3.0e-9 ? -0.691 + 10.0 * std::log10 (total / 30.0) : -100.0; }
    }
};
