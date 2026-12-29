#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <vector>

// Lo que la ventana necesita saber de la placa de audio. Solo existe en el programa independiente; en el plugin manda el DAW.
struct AudioControl
{
    struct Row
    {
        juce::String title;
        juce::StringArray names;
        int on = -1;
        std::function<void (int)> pick;
    };
    // Un canal de la consola. Cambia lo que se mide, no el sonido de la placa
    struct Strip
    {
        std::atomic<bool> on { false }, mute { false }, solo { false };
        std::atomic<int> side { 3 };            // 1 = L, 2 = R, 3 = los dos
        std::atomic<float> gain { 0.0f };       // dB; minGain = apagado
        std::atomic<float> level { -200.0f }, peak { -200.0f };
    };
    static constexpr int maxInputs = 64;
    static constexpr float minGain = -90.0f, maxGain = 10.0f;

    virtual int inputs() const = 0;
    virtual juce::String inputName (int) const = 0;
    virtual Strip& strip (int) = 0;
    virtual bool linked (int pair) const = 0;
    virtual void setLinked (int pair, bool) = 0;
    virtual void stripsChanged() = 0;      // despues de tocar un canal: guarda y avisa
    virtual int bits() const = 0;
    virtual int bufferSize() const = 0;

    bool audible (int i)
    {
        bool any = false;
        for (int k = 0; k < inputs(); ++k) any = any || (strip (k).on.load() && strip (k).solo.load());
        const auto& s = strip (i);
        return s.on.load() && ! s.mute.load() && (! any || s.solo.load());
    }

    virtual ~AudioControl() = default;
    virtual std::vector<Row> rows() = 0;
    virtual juce::String status() const = 0;
    virtual bool working() const = 0;
    virtual bool hasPanel() const = 0;
    virtual void showPanel() = 0;
    virtual int revision() const = 0;      // cambia cada vez que hay algo nuevo para mostrar
};
