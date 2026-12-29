#pragma once
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>

constexpr double kPi = 3.14159265358979323846;

//==================================================== fase lineal
// La separación de graves se calcula a unos 6 kHz: ahí un filtro largo y preciso cuesta poco.
// El resto de la señal se obtiene restando, así con todo en cero la suma es idéntica al original.

struct FirDesign
{
    static std::vector<double> halfband (double transition, double attenuation)
    {
        const double beta = 0.1102 * (attenuation - 8.7);
        const int n = (int) std::ceil ((attenuation - 8.0) / (2.285 * 2.0 * kPi * transition)) | 1;
        auto bessel = [] (double x) { double s = 1.0, t = 1.0; for (int k = 1; k < 60; ++k) { t *= (x / (2.0 * k)) * (x / (2.0 * k)); s += t; } return s; };
        std::vector<double> h ((size_t) n); const double c = (n - 1) * 0.5; double sum = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double d = i - c, r = d / c, s = std::abs (d) < 1.0e-9 ? 0.5 : std::sin (kPi * d * 0.5) / (kPi * d);
            h[(size_t) i] = s * bessel (beta * std::sqrt (std::max (0.0, 1.0 - r * r))) / bessel (beta); sum += h[(size_t) i];
        }
        for (auto& v : h) v /= sum;
        return h;
    }
};

// Cadena de filtros de media banda para bajar y volver a subir la frecuencia de muestreo
struct Resampler
{
    struct Stage { std::vector<double> h; std::vector<double> z; int pos = 0; };
    std::vector<Stage> down, up;
    int factor = 1, delay = 0;      // retardo de ida y vuelta, en muestras

    static std::vector<std::vector<double>> design (double fs, int d, double keep)
    {
        std::vector<std::vector<double>> s;
        for (int k = 1; k < d; k *= 2) { const double in = fs / k; s.push_back (FirDesign::halfband ((in * 0.5 - 2.0 * keep) / in, 110.0)); }
        return s;
    }
    static int delayOf (const std::vector<std::vector<double>>& s) { int d = 0, k = 1; for (auto& h : s) { d += (int) (h.size() - 1) / 2 * k; k *= 2; } return d; }   // un solo sentido

    void prepare (const std::vector<std::vector<double>>& s, bool withDown)
    {
        down.clear(); up.clear(); factor = 1 << s.size();
        for (auto& h : s)
        {
            if (withDown) { Stage a; a.h = h; a.z.assign (h.size() * 2, 0.0); down.push_back (std::move (a)); }
            Stage b; b.h = h; b.z.assign ((h.size() / 2 + 1) * 2, 0.0); up.push_back (std::move (b));
        }
    }
    void reset() { for (auto* v : { &down, &up }) for (auto& s : *v) { std::fill (s.z.begin(), s.z.end(), 0.0); s.pos = 0; } }

    // n es el contador de muestras; devuelve verdadero cuando sale una muestra lenta (n múltiplo de factor)
    bool decimate (double x, unsigned n, double& y)
    {
        for (auto& s : down)
        {
            const int len = (int) s.h.size();
            s.z[(size_t) s.pos] = s.z[(size_t) (s.pos + len)] = x; if (++s.pos == len) s.pos = 0;
            if (n & 1u) return false;
            n >>= 1; const double* p = s.z.data() + s.pos; const double* h = s.h.data();
            const int half = len / 2; double a = h[half] * p[half];
            for (int i = (half & 1) ? 0 : 1; i < half; i += 2) a += h[i] * (p[i] + p[len - 1 - i]);     // los otros coeficientes son cero
            x = a;
        }
        y = x; return true;
    }

    // Entrega la muestra n a frecuencia completa. slow se lee solo cuando n es múltiplo de factor
    double interpolate (double slow, unsigned n) { return pull ((int) 0, slow, n); }

private:
    double pull (int level, double slow, unsigned n)
    {
        if (level == (int) up.size()) return slow;
        auto& s = up[(size_t) level]; const int len = (int) s.h.size(), size = len / 2 + 1;
        if ((n & 1u) == 0)
        {
            const double v = pull (level + 1, slow, n >> 1);
            s.z[(size_t) s.pos] = s.z[(size_t) (s.pos + size)] = v; if (++s.pos == size) s.pos = 0;
        }
        // z guarda las muestras lentas de la más vieja a la más nueva
        const double* p = s.z.data() + s.pos; const double* h = s.h.data(); double a = 0.0;
        for (int i = (int) (n & 1u), k = size - 1; i < len; i += 2, --k) if (h[i] != 0.0) a += h[i] * p[k];
        return 2.0 * a;
    }
};

struct LowFir       // pasa bajos de fase lineal con la misma forma que un Linkwitz-Riley
{
    static constexpr int half = 640, taps = 2 * half + 1;
    std::vector<double> h, next;        // mitad más centro
    double freq = 0.0; int order = 0, fade = 0;

    static void design (std::vector<double>& out, double fc, double fs, int slope)
    {
        out.resize (half + 1); const int m = slope / 12;                 // 1 / (1 + (f/fc)^2m), exacto
        const double wc = 2.0 * kPi * fc / fs; double sum = 0.0;
        for (int i = 0; i <= half; ++i)
        {
            double v = 0.0;
            for (int k = 1; k <= m; ++k)
            {
                const double th = (2 * k - 1) * kPi / (2.0 * m), c = std::cos (th), s = std::sin (th);
                v += std::exp (-s * wc * i) * std::sin (th + c * wc * i);
            }
            const double r = (double) i / half, w = r < 0.6 ? 1.0 : 0.5 + 0.5 * std::cos (kPi * (r - 0.6) / 0.4);
            out[(size_t) i] = v * w; sum += i ? 2.0 * v * w : v * w;
        }
        for (auto& v : out) v /= sum;
    }
    void set (double fc, double fs, int slope, bool now)
    {
        if (now) { design (h, fc, fs, slope); freq = fc; order = slope; fade = 0; return; }
        if (fade == 0 && (std::abs (fc - freq) > 1.0e-6 * fc || slope != order)) { design (next, fc, fs, slope); freq = fc; order = slope; fade = fadeLength; }
    }
    void advance() { if (fade > 0 && --fade == 0) std::swap (h, next); }
    double run (const double* p) const      // p apunta a taps muestras, la más vieja primero
    {
        const double a = apply (h, p);
        if (fade == 0) return a;
        const double k = (double) fade / fadeLength; return a * k + apply (next, p) * (1.0 - k);
    }
    static constexpr int fadeLength = 180;
private:
    static double apply (const std::vector<double>& c, const double* p)
    {
        const double* a = p + half; double s0 = c[0] * a[0], s1 = 0.0, s2 = 0.0, s3 = 0.0; const double* q = c.data();
        for (int i = 1; i <= half; i += 4)
        {
            s0 += q[i] * (a[i] + a[-i]);             s1 += q[i + 1] * (a[i + 1] + a[-i - 1]);
            s2 += q[i + 2] * (a[i + 2] + a[-i - 2]); s3 += q[i + 3] * (a[i + 3] + a[-i - 3]);
        }
        return s0 + s1 + s2 + s3;
    }
};

//==================================================== fase mínima
struct Svf
{
    double s1 = 0.0, s2 = 0.0;
    struct C { double g = 0.1, k = 1.0, a = 1.0; void set (double f, double fs, double q) { g = std::tan (kPi * std::min (f / fs, 0.49)); k = 1.0 / q; a = 1.0 / (1.0 + g * (g + k)); } };
    void run (double x, const C& c, double& lp, double& bp, double& hp)
    {
        hp = (x - (c.g + c.k) * s1 - s2) * c.a; const double v1 = c.g * hp; bp = v1 + s1; s1 = bp + v1;
        const double v2 = c.g * bp; lp = v2 + s2; s2 = lp + v2;
    }
};

struct Split        // Linkwitz-Riley de 12, 24 o 48 dB por octava, con su pasa todo para alinear las demás bandas
{
    Svf::C c[2]; int slope = 24;
    void set (double f, double fs, int s)
    {
        slope = s;
        if (s == 12) c[0].set (f, fs, 0.5);
        else if (s == 24) c[0].set (f, fs, std::sqrt (0.5));
        else { c[0].set (f, fs, 0.541196100146197); c[1].set (f, fs, 1.306562964876377); }
    }
    struct State { Svf f[7]; };
    void run (State& z, double x, double& low, double& high) const
    {
        double l, b, h, d1, d2;
        z.f[0].run (x, c[0], l, b, h);
        if (slope == 12) { low = l; high = -h; return; }
        if (slope == 24) { z.f[1].run (l, c[0], low, d1, d2); z.f[2].run (h, c[0], d1, d2, high); return; }
        double l2, h2, t = l; z.f[1].run (t, c[1], l2, d1, d2); z.f[2].run (h, c[1], d1, d2, h2);
        z.f[3].run (l2, c[0], l, d1, d2); z.f[4].run (l, c[1], low, d1, d2);
        z.f[5].run (h2, c[0], d1, d2, h); z.f[6].run (h, c[1], d1, d2, high);
    }
    double allpass (State& z, double x) const
    {
        double l, b, h; z.f[0].run (x, c[0], l, b, h);
        if (slope == 12) return l - h;
        x -= 2.0 * c[0].k * b;
        if (slope == 48) { z.f[1].run (x, c[1], l, b, h); x -= 2.0 * c[1].k * b; }
        return x;
    }
};
