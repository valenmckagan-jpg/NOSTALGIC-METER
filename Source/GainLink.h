#pragma once
#include <juce_core/juce_core.h>
#include <array>

// Conecta dos Nostalgic VU del mismo canal para medir reducción de ganancia:
// el que está antes del compresor publica su nivel y el que está después, en modo GR, lo compara.
struct LevelTrace
{
    static constexpr int maxPoints = 256;
    float power[2][maxPoints] {};
    int points = 0, samples = 0, step = 0;
    juce::int64 position = -1;
    juce::uint32 stampMs = 0;

    bool matches (const LevelTrace& o) const noexcept
    {
        return points > 0 && points == o.points && samples == o.samples;
    }
};

class GainLink
{
public:
    // Automático: el host procesa los efectos de un canal uno tras otro en el mismo hilo,
    // así que el último Nostalgic VU que pasó por este hilo es el que está más arriba en la cadena.
    static LevelTrace& threadTrace()
    {
        static thread_local LevelTrace t;
        return t;
    }

    static void publish (const LevelTrace& t, int link)
    {
        threadTrace() = t;

        if (link > 0)
        {
            auto& s = slot (link);
            const juce::SpinLock::ScopedTryLockType sl (s.lock);
            if (sl.isLocked()) s.trace = t;
        }
    }

    static bool fetch (LevelTrace& dest, const LevelTrace& own, int link)
    {
        if (link == 0)
        {
            const auto& t = threadTrace();
            if (! t.matches (own) || t.position != own.position || own.stampMs - t.stampMs > 400)
                return false;
            dest = t;
            return true;
        }

        auto& s = slot (link);
        const juce::SpinLock::ScopedTryLockType sl (s.lock);
        if (! sl.isLocked() || ! s.trace.matches (own) || own.stampMs - s.trace.stampMs > 400)
            return false;
        dest = s.trace;
        return true;
    }

private:
    struct Slot { juce::SpinLock lock; LevelTrace trace; };
    static Slot& slot (int link)
    {
        static std::array<Slot, 9> slots;
        return slots[(size_t) juce::jlimit (0, 8, link)];
    }
};
