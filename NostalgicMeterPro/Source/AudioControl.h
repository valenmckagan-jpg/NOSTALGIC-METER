#pragma once
#include <juce_core/juce_core.h>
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
    virtual ~AudioControl() = default;
    virtual std::vector<Row> rows() = 0;
    virtual juce::String status() const = 0;
    virtual bool working() const = 0;
    virtual bool hasPanel() const = 0;
    virtual void showPanel() = 0;
    virtual int revision() const = 0;      // cambia cada vez que hay algo nuevo para mostrar
};
