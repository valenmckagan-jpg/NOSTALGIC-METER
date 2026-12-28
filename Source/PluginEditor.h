#pragma once
#include "PluginProcessor.h"

class NostalgicVUEditor : public juce::AudioProcessorEditor,
                          public juce::TooltipClient,
                          private juce::Timer
{
public:
    explicit NostalgicVUEditor (NostalgicVUProcessor&);
    ~NostalgicVUEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;

private:
    enum Zone { none, button0, button1, button2, button3, button4, lcd, lcdLabel, calKnob, rangeKnob, metersSwitch };

    void timerCallback() override;
    void rebuild (float pixelScale);
    void drawDial (juce::Graphics&, int meter) const;
    void drawNeedle (juce::Graphics&, int meter) const;
    void drawKnobPointer (juce::Graphics&, float x, float z, float proportion) const;
    void drawText (juce::Graphics&, const juce::String&, float x, float y, float height, juce::Colour, float weight, float degrees = 0) const;
    void showMenu();
    void setParam (const char* id, float realValue);
    void nudge (const char* id, float amount);
    const char* calId() const;
    Zone zoneAt (juce::Point<float>) const;
    juce::String lcdText() const, lcdCaption() const;

    // Medidas del frente en pulgadas: 19 x 7, con el origen en el centro
    float unit() const { return (float) getWidth() / 19.0f; }
    juce::Point<float> at (float x, float z) const { return { (x + 9.5f) * unit(), (3.5f - z) * unit() }; }
    juce::Rectangle<float> box (float x, float z, float w, float h) const;
    juce::Rectangle<float> window (int meter) const;
    int numMeters() const { return proc.choice ("meters") + 1; }

    NostalgicVUProcessor& proc;
    juce::Typeface::Ptr face;
    juce::Image back1, back2, lit, cache, cacheLit;
    float cacheScale = 0.0f;
    int cacheKey = -1;
    Scale scale;
    float angle[2] { -48.0f, -48.0f }, drawn[2] { 0.0f, 0.0f };
    int ledTicks[2] {}, ledDrawn[2] {};
    juce::uint32 lastBlocks = 0;
    int idleTicks = 0, showCalTicks = 0, showRangeTicks = 0;
    juce::String shownText, shownCaption;
    float shownCal = -999.0f;
    Zone dragging = none;
    float dragStart = 0.0f, dragValue = 0.0f;
    juce::TooltipWindow tips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NostalgicVUEditor)
};
