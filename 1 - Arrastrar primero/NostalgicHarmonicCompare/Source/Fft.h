#pragma once
#include <vector>
#include <cmath>
#include <utility>

// FFT real en precisión doble: hace falta para leer armónicos por debajo de -144 dB
class RealFft
{
public:
    void prepare (int size)
    {
        if (size == n) return;
        n = size; half = n / 2;
        re.assign ((size_t) half, 0.0); im = re;
        cs.resize ((size_t) half); sn.resize ((size_t) half); rev.resize ((size_t) half);
        for (int i = 0; i < half; ++i)
        {
            cs[(size_t) i] = std::cos (2.0 * pi * i / n);
            sn[(size_t) i] = -std::sin (2.0 * pi * i / n);
        }
        int bits = 0; while ((1 << bits) < half) ++bits;
        for (int i = 0; i < half; ++i)
        {
            int r = 0; for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }
    }

    // x tiene n muestras ya ventaneadas; out recibe |X|^2 en n/2 + 1 puntos
    void power (const double* x, double* out)
    {
        for (int i = 0; i < half; ++i) { const auto r = (size_t) rev[(size_t) i]; re[r] = x[2 * i]; im[r] = x[2 * i + 1]; }

        for (int len = 2; len <= half; len <<= 1)
        {
            const int h = len / 2, step = n / len;
            for (int i = 0; i < half; i += len)
                for (int j = 0; j < h; ++j)
                {
                    const double c = cs[(size_t) (j * step)], s = sn[(size_t) (j * step)];
                    const auto a = (size_t) (i + j), b = a + (size_t) h;
                    const double tr = re[b] * c - im[b] * s, ti = re[b] * s + im[b] * c;
                    re[b] = re[a] - tr; im[b] = im[a] - ti; re[a] += tr; im[a] += ti;
                }
        }

        out[0] = (re[0] + im[0]) * (re[0] + im[0]);
        out[half] = (re[0] - im[0]) * (re[0] - im[0]);
        for (int k = 1; k < half; ++k)
        {
            const auto a = (size_t) k, b = (size_t) (half - k);
            const double er = 0.5 * (re[a] + re[b]), ei = 0.5 * (im[a] - im[b]);
            const double or_ = 0.5 * (im[a] + im[b]), oi = -0.5 * (re[a] - re[b]);
            const double r = er + or_ * cs[a] - oi * sn[a], i = ei + or_ * sn[a] + oi * cs[a];
            out[k] = r * r + i * i;
        }
    }

    static constexpr double pi = 3.14159265358979323846;

private:
    int n = 0, half = 0;
    std::vector<double> re, im, cs, sn;
    std::vector<int> rev;
};

// Ventanas de suma de cosenos. Con el tono justo en un punto del FFT no derraman nada fuera de su lóbulo
struct Window
{
    enum { hann, blackmanHarris, flatTop };

    static int lobe (int type) { return type == hann ? 2 : (type == flatTop ? 5 : 7); }   // puntos a cada lado

    static std::vector<double> terms (int type)
    {
        if (type == hann) return { 0.5, 0.5 };
        if (type == flatTop) return { 0.21557895, 0.41663158, 0.277263158, 0.083578947, 0.006947368 };
        return { 0.27105140069342, 0.43329793923448, 0.21812299954311, 0.06592544638803, 0.01081174209837, 0.00077658482522, 0.00001388721735 };
    }

    static double enbw (int type)
    {
        const auto a = terms (type); double s = a[0] * a[0];
        for (size_t i = 1; i < a.size(); ++i) s += 0.5 * a[i] * a[i];
        return s / (a[0] * a[0]);
    }

    void prepare (int type, int size)
    {
        if (type == kind && size == (int) w.size()) return;
        kind = type; w.resize ((size_t) size);
        const auto a = terms (type); double sum = 0.0;
        for (int i = 0; i < size; ++i)
        {
            double v = 0.0;
            for (size_t t = 0; t < a.size(); ++t) v += (t & 1 ? -a[t] : a[t]) * std::cos (2.0 * RealFft::pi * (double) t * i / size);
            w[(size_t) i] = v; sum += v;
        }
        scale = 4.0 / (sum * sum);   // un seno de pico A da A^2
    }

    int kind = -1;
    double scale = 1.0;
    std::vector<double> w;
};
