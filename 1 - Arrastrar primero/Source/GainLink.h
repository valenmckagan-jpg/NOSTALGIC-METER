#pragma once
#include <juce_core/juce_core.h>
#include <array>
#include <atomic>
#include <cmath>

// Conecta dos Nostalgic VU del mismo canal para medir reducción de ganancia:
// el que está antes del compresor publica su nivel y el que está después, en modo GR, lo compara.
struct LevelTrace
{
    static constexpr int maxPoints = 256;
    float power[2][maxPoints] {};
    int points = 0, samples = 0, step = 0;
    juce::uint32 stampMs = 0;
    juce::uint32 owner = 0, serial = 0;   // qué medidor lo publicó y cuántas veces

    // Los dos medidores pueden recibir bloques de distinto tamaño: se busca el punto equivalente
    float at (int channel, int k, int ownPoints) const noexcept
    {
        const int i = ownPoints == points ? k : (k + 1) * points / juce::jmax (1, ownPoints) - 1;
        return power[channel][juce::jlimit (0, juce::jmax (0, points - 1), i)];
    }
};

class GainLink
{
public:
    static constexpr juce::uint32 staleMs = 500;

    // Automático: el host procesa los efectos de un canal uno tras otro en el mismo hilo, así que el
    // último Nostalgic VU que pasó por este hilo es el que está más arriba en la cadena.
    // Si el host cambió de hilo por el medio, y hay un solo Nostalgic VU publicando, se usa ese.
    static juce::uint32 newId() { static std::atomic<juce::uint32> next { 0 }; return ++next; }

    static void publish (const LevelTrace& t, int link)
    {
        threadTrace() = t;
        store (hub().open[(size_t) index (t.owner)], t);
        if (link > 0) store (hub().numbered[(size_t) juce::jlimit (0, 8, link)], t);
    }

    static bool fetch (LevelTrace& dest, juce::uint32 now, int link)
    {
        if (link > 0) return load (hub().numbered[(size_t) juce::jlimit (0, 8, link)], dest, now);

        // Si el rastro de este hilo es el mismo que ya se leyó, el medidor de arriba no pasó por acá
        const auto& t = threadTrace();
        const bool fresh = t.points > 0 && now - t.stampMs < staleMs && alive (t.owner)
                        && ! (t.owner == dest.owner && t.serial == dest.serial);
        if (fresh) { dest = t; return true; }

        Slot* only = nullptr;
        for (auto& s : hub().open)
            if (s.owner.load() != 0 && now - s.stamp.load() < staleMs)
            {
                if (only != nullptr) return false;
                only = &s;
            }
        return only != nullptr && load (*only, dest, now);
    }

    static void forget (juce::uint32 id)
    {
        for (auto& s : hub().open)     if (s.owner.load() == id) s.owner.store (0);
        for (auto& s : hub().numbered) if (s.owner.load() == id) s.owner.store (0);
    }

private:
    struct Slot
    {
        juce::SpinLock lock;
        LevelTrace trace;
        std::atomic<juce::uint32> owner { 0 }, stamp { 0 };
    };
    struct Hub { std::array<Slot, 64> open; std::array<Slot, 9> numbered; };

    static Hub& hub() { static Hub h; return h; }
    static LevelTrace& threadTrace() { static thread_local LevelTrace t; return t; }

    static bool alive (juce::uint32 id)
    {
        for (auto& s : hub().open) if (s.owner.load() == id) return true;
        return false;
    }

    static int index (juce::uint32 id)
    {
        auto& o = hub().open;
        for (int i = 0; i < 64; ++i) if (o[(size_t) i].owner.load() == id) return i;
        for (int i = 0; i < 64; ++i)
        {
            juce::uint32 empty = 0;
            if (o[(size_t) i].owner.compare_exchange_strong (empty, id)) return i;
        }
        return 63;
    }

    static void store (Slot& s, const LevelTrace& t)
    {
        const juce::SpinLock::ScopedTryLockType sl (s.lock);
        if (! sl.isLocked()) return;
        s.trace = t;
        s.owner.store (t.owner);
        s.stamp.store (t.stampMs);
    }

    static bool load (Slot& s, LevelTrace& dest, juce::uint32 now)
    {
        const juce::SpinLock::ScopedTryLockType sl (s.lock);
        if (! sl.isLocked() || s.owner.load() == 0 || s.trace.points == 0 || now - s.trace.stampMs >= staleMs) return false;
        dest = s.trace;
        return true;
    }
};

// Algunos compresores entregan el audio tarde (los de Universal Audio, los que tienen lookahead).
// Compara cómo sube y baja el nivel antes y después, descubre ese retardo y devuelve los dos niveles alineados.
class DelayFinder
{
public:
    static constexpr int maxLag = 400, size = 1024;   // un paso = 1 ms

    void reset() noexcept
    {
        for (auto& h : pre) h.fill (0.0f);
        feature.fill (0.0f); corr.fill (0.0); preLog.fill (-90.0f); postLog.fill (-90.0f);
        now = 0; lag = 0; ex = ey = 0.0; sinceCheck = 0; settled = 0;
    }

    void push (const float (&before)[2], const float (&after)[2]) noexcept
    {
        now = (now + 1) & (size - 1);
        pre[0][(size_t) now] = before[0];
        pre[1][(size_t) now] = before[1];

        const auto old = (size_t) ((now - 6) & (size - 1));
        preLog[(size_t) now]  = toDb (before[0] + before[1]);
        postLog[(size_t) now] = toDb (after[0] + after[1]);
        const float x = clip (preLog[(size_t) now] - preLog[old]), y = clip (postLog[(size_t) now] - postLog[old]);
        feature[(size_t) now] = x;

        constexpr double keep = 0.99975;               // memoria de unos 4 segundos
        for (int l = 0; l < maxLag; ++l)
            corr[(size_t) l] = corr[(size_t) l] * keep + (double) y * feature[(size_t) ((now - l) & (size - 1))];
        ex = ex * keep + (double) x * x;
        ey = ey * keep + (double) y * y;

        ++settled;
        if (++sinceCheck >= 100) { sinceCheck = 0; decide(); }
    }

    float aligned (int channel) const noexcept { return pre[(size_t) channel][(size_t) ((now - lag) & (size - 1))]; }
    int lagMs() const noexcept { return lag; }
    bool ready() const noexcept { return settled > 1200; }   // el retardo lleva más de un segundo sin cambiar

private:
    static float toDb (float p) noexcept { return 10.0f * std::log10 (p + 1.0e-7f); }
    static float clip (float v) noexcept { return juce::jlimit (-12.0f, 12.0f, v); }

    void decide() noexcept
    {
        if (ex < 200.0 || ey < 200.0) return;          // nivel demasiado parejo: el retardo no cambia la lectura
        double best = 0.0;
        for (auto c : corr) best = juce::jmax (best, c);
        if (best < 0.35 * std::sqrt (ex * ey)) return;

        // En música repetitiva hay varios parecidos: vale el primero
        int l = 0;
        while (l < maxLag - 1 && corr[(size_t) l] < 0.90 * best) ++l;
        while (l < maxLag - 1 && corr[(size_t) (l + 1)] > corr[(size_t) l]) ++l;
        if (corr[(size_t) l] > 1.02 * corr[(size_t) lag] || l < lag)
        {
            if (std::abs (l - lag) > 1) settled = 0;
            lag = l;
        }
    }

    std::array<std::array<float, size>, 2> pre;
    std::array<float, size> feature, preLog, postLog;
    std::array<double, maxLag> corr;
    int now = 0, lag = 0, sinceCheck = 0, settled = 0;
    double ex = 0, ey = 0;
};
