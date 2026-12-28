#pragma once
#include "PluginProcessor.h"

// Menú y avisos con los colores del medidor
struct NostalgicLook : public juce::LookAndFeel_V4
{
    NostalgicLook()
    {
        const juce::Colour dark (0xff211a14), cream (0xffdcc59a), amber (0xffffab52);
        setColour (juce::PopupMenu::backgroundColourId, dark);
        setColour (juce::PopupMenu::textColourId, cream);
        setColour (juce::PopupMenu::headerTextColourId, amber);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xffb5661c));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xfffff3dc));
        setColour (juce::TooltipWindow::backgroundColourId, dark);
        setColour (juce::TooltipWindow::textColourId, cream);
        setColour (juce::TooltipWindow::outlineColourId, juce::Colour (0xff5a4630));
    }
};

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
    enum Zone { none, dial, display, calKnob, rangeKnob };

    void timerCallback() override;
    int viewKey() const { return proc.choice ("mode") * 100 + proc.choice ("range") * 10 + proc.choice ("meters"); }
    void syncScale();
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
    static const char* modeName (int);

    // Medidas del frente en pulgadas, con el origen en el centro
    static constexpr float frontH = 5.75f;
    float frontW() const { return numMeters() == 2 ? 16.34f : 8.4f; }
    float unit() const { return (float) getWidth() / frontW(); }
    juce::Point<float> at (float x, float z) const { return { (x + frontW() * 0.5f) * unit(), (frontH * 0.5f - z) * unit() }; }
    juce::Rectangle<float> box (float x, float z, float w, float h) const;
    float calX() const { return frontW() * 0.5f - 2.62f; }
    float rangeX() const { return frontW() * 0.5f - 1.12f; }
    float displayX() const { return -frontW() * 0.5f + 1.95f; }
    void applySize();
    bool fits() const;
    juce::Rectangle<float> window (int meter) const;
    int numMeters() const { return proc.choice ("meters") + 1; }

    NostalgicLook look;
    NostalgicVUProcessor& proc;
    juce::Typeface::Ptr face;
    juce::Image back1, back2;                      // originales
    juce::Image scaled1, scaled2, cache;            // a la medida de la ventana
    float cacheScale = 0.0f;
    int cacheKey = -1, scaleKey = -1, shownMeters = 0;
    juce::uint32 resizedAt = 0;
    bool draft = false;
    Scale scale;
    float angle[2] { -48.0f, -48.0f }, drawn[2] { 0.0f, 0.0f };
    int ledTicks[2] {}, ledDrawn[2] {};
    juce::uint32 lastBlocks = 0;
    int idleTicks = 0, showCalTicks = 0, showRangeTicks = 0;
    juce::String shownText, shownCaption;
    float shownCal = -999.0f;
    Zone dragging = none;
    const char* dragId = nullptr;
    bool rangeTurned = false;
    int misfitTicks = 0;
    float wheelSum = 0.0f;
    juce::uint32 wheelAt = 0;
    float dragStart = 0.0f, dragValue = 0.0f;
    juce::TooltipWindow tips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NostalgicVUEditor)
};
