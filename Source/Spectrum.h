#pragma once
#include "Ring.h"

// Analizador FFT. Une dos: una rapida para todo el rango y otra fina, de 0,7 Hz por linea, para los graves.
// Con un tamano de bloque elegido a mano queda una sola FFT de ese tamano, sin la fina.
// 0 dBFS = senoide a fondo de escala. Calcula en doble precision para llegar al piso de 32 bits.
class Spectrum
{
public:
    static constexpr int deepN = 2048, deepCount = deepN / 2 + 1;
    enum Channel { chL = 0, chR, chBoth, chMid, chSide };

    int highCount = 0;            // lineas de la FFT rapida; despues siguen las de la fina
    double highBin = 1, deepBin = 1;
    std::vector<double> power;    // potencia de cada linea

    // block: 0 = automatico, 1 a 8 = 512 a 65536 muestras
    static int blockSize (int block) noexcept { return block <= 0 ? 0 : 256 << std::min (block, 8); }

    void compute (const Ring& r, int channel, int block = 0)
    {
        const double fs = r.rate.load(), low = r.deepRate.load();
        const bool automatic = block <= 0;
        int n = automatic ? 8192 : blockSize (block);
        while (automatic && n < 32768 && fs / n > 6.0) n *= 2;
        highCount = n / 2 + 1;
        highBin = fs / n;
        deepBin = automatic ? low / deepN : 0.0;      // 0 = sin FFT fina
        power.assign ((size_t) (highCount + deepCount), 0.0);

        const auto end = r.pos.load (std::memory_order_acquire), deepEnd = r.deepPos.load (std::memory_order_acquire);
        run (n, channel, 0, [&] (int i, double& a, double& b) { const auto k = (size_t) ((end - n + i) & (Ring::size - 1)); a = r.audio[0][k]; b = r.audio[1][k]; });
        if (automatic) run (deepN, channel, highCount, [&] (int i, double& a, double& b) { const auto k = (size_t) ((deepEnd - deepN + i) & (Ring::deepSize - 1)); a = r.deep[0][k]; b = r.deep[1][k]; });
    }

private:
    struct Table { int n = 0; std::vector<double> c, s, w; std::vector<int> rev; };
    Table tables[10];                 // una por cada tamano posible
    std::vector<double> re, im;

    const Table& table (int n)
    {
        for (auto& t : tables) if (t.n == n) return t;
        for (auto& t : tables)
            if (t.n == 0)
            {
                t.n = n;
                const double k = 6.283185307179586476925 / n;
                for (int i = 0; i < n / 2; ++i) { t.c.push_back (std::cos (k * i)); t.s.push_back (std::sin (k * i)); }
                for (int i = 0; i < n; ++i) t.w.push_back (0.5 - 0.5 * std::cos (k * i));
                t.rev.assign ((size_t) n, 0);
                for (int i = 1; i < n; ++i) t.rev[(size_t) i] = (t.rev[(size_t) i / 2] / 2) | ((i & 1) ? n / 2 : 0);
                return t;
            }
        return tables[0];
    }

    // L va en la parte real y R en la imaginaria: una sola FFT mide los dos canales
    template <typename Read> void run (int n, int channel, int from, Read read)
    {
        const auto& t = table (n);
        re.resize ((size_t) n); im.resize ((size_t) n);
        for (int i = 0; i < n; ++i)
        {
            double a, b;
            read (i, a, b);
            re[(size_t) t.rev[(size_t) i]] = a * t.w[(size_t) i];
            im[(size_t) t.rev[(size_t) i]] = b * t.w[(size_t) i];
        }
        double* x = re.data(); double* y = im.data();
        for (int size = 2; size <= n; size *= 2)
        {
            const int h = size / 2, step = n / size;
            for (int a = 0; a < n; a += size)
                for (int q = 0; q < h; ++q)
                {
                    const double c = t.c[(size_t) (q * step)], s = t.s[(size_t) (q * step)];
                    const int i = a + q, j = i + h;
                    const double tr = x[j] * c + y[j] * s, ti = y[j] * c - x[j] * s;
                    x[j] = x[i] - tr; y[j] = y[i] - ti;
                    x[i] += tr; y[i] += ti;
                }
        }
        const double g = 4.0 / n;
        for (int k = 0; k <= n / 2; ++k)
        {
            const int m = (n - k) & (n - 1);
            const double lr = 0.5 * (x[k] + x[m]), li = 0.5 * (y[k] - y[m]), rr = 0.5 * (y[k] + y[m]), ri = 0.5 * (x[m] - x[k]);
            double p;
            switch (channel)
            {
                case chL:    p = lr * lr + li * li; break;
                case chR:    p = rr * rr + ri * ri; break;
                case chMid:  p = 0.25 * ((lr + rr) * (lr + rr) + (li + ri) * (li + ri)); break;
                case chSide: p = 0.25 * ((lr - rr) * (lr - rr) + (li - ri) * (li - ri)); break;
                default:     p = 0.5 * (lr * lr + li * li + rr * rr + ri * ri); break;
            }
            power[(size_t) (from + k)] = p * g * g;
        }
    }
};

// Un espectro guardado para comparar
struct Capture
{
    std::vector<float> db;
    int highCount = 0;
    double highBin = 1, deepBin = 1;
    bool visible = false;
    bool used() const noexcept { return ! db.empty(); }
};

// Nivel que le toca a un tramo de frecuencias. La FFT fina manda hasta 140 Hz y se mezcla con la rapida hasta 280
inline float readSpectrum (const float* db, int highCount, double highBin, double deepBin, double fa, double f, double fb) noexcept
{
    auto read = [fa, fb] (const float* d, int count, double bin)
    {
        const double a = fa / bin, b = std::min (count - 1.0, fb / bin);
        if (b - a < 1.0)
        {
            const double m = std::max (0.0, std::min (count - 1.0, 0.5 * (a + b)));
            const int i = (int) m;
            const double q = m - i, u = q * q * (3 - 2 * q);
            return (float) (d[i] * (1 - u) + d[std::min (count - 1, i + 1)] * u);
        }
        float v = -400.0f;
        for (int i = (int) std::ceil (a); i <= (int) b; ++i) v = std::max (v, d[i]);
        return v;
    };
    const double mix = deepBin <= 0 ? 1.0 : std::max (0.0, std::min (1.0, std::log2 (f / 140.0)));
    if (mix <= 0) return read (db + highCount, Spectrum::deepCount, deepBin);
    if (mix >= 1) return read (db, highCount, highBin);
    return (float) (read (db + highCount, Spectrum::deepCount, deepBin) * (1 - mix) + read (db, highCount, highBin) * mix);
}
