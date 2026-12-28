#pragma once
#include "PluginProcessor.h"

struct NostalgicLook : public juce::LookAndFeel_V4
{
    NostalgicLook()
    {
        const juce::Colour dark (0xff14181c), text (0xffd2dde4), blue (0xff58c4ff);
        setColour (juce::PopupMenu::backgroundColourId, dark);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::headerTextColourId, blue);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff1f6d9c));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::TooltipWindow::backgroundColourId, dark);
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, juce::Colour (0xff33506a));
    }
};

class NostalgicRTAEditor : public juce::AudioProcessorEditor,
                           public juce::TooltipClient,
                           private juce::Timer
{
public:
    explicit NostalgicRTAEditor (NostalgicRTAProcessor&);
    ~NostalgicRTAEditor() override;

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
    enum Zone { none, bandsButton, responseButton, holdButton, resetButton, freezeButton, gainKnob, rangeKnob, menuTag };

    void timerCallback() override;
    void rebuild (float pixelScale);
    void drawPanel (juce::Graphics&) const;                    // serigrafía de la pantalla, con todo apagado
    void drawSegments (juce::Graphics&, bool lit) const;       // barras del espectro y del master
    void drawText (juce::Graphics&, const juce::String&, float x, float y, float height, juce::Colour, int align) const;
    void drawNumber (juce::Graphics&, float x, float y, float height, const juce::String&, bool lit) const;
    void drawKnobPointer (juce::Graphics&, float x, float proportion) const;
    void drawLed (juce::Graphics&, int button, bool on) const;
    void showMenu();
    void lookChanged();
    void setParam (const char* id, float realValue);
    void resetPeaks();
    void applySize();
    Zone zoneAt (juce::Point<float>) const;
    float textWidth (const juce::String&, float height) const;

    // Medidas del frente en pulgadas, con el origen en el centro
    static constexpr float frontW = 12.6f, frontH = 6.35f;
    float unit() const { return (float) getWidth() / frontW; }
    juce::Point<float> at (float x, float z) const { return { (x + frontW * 0.5f) * unit(), (frontH * 0.5f - z) * unit() }; }
    juce::Rectangle<float> box (float x, float z, float w, float h) const { return juce::Rectangle<float> (w * unit(), h * unit()).withCentre (at (x, z)); }

    // La pantalla se dibuja en una cuadrícula propia de 2280 x 936
    juce::AffineTransform screen() const;
    juce::Rectangle<float> screenArea() const { return box (0.0f, 0.70f, 11.3f, 11.3f * 936.0f / 2280.0f); }

    int columns() const { return proc.choice ("bands") == 0 ? numBands : 10; }
    float rangeDb() const { static const float r[] { 80, 60, 40, 20 }; return r[juce::jlimit (0, 3, proc.choice ("range"))]; }
    float topDb() const { return -std::round (proc.value ("gain")); }
    double columnPower (int column) const;
    int segmentsFor (float db) const;
    juce::int64 viewKey() const;

    NostalgicLook look;
    NostalgicRTAProcessor& proc;
    juce::Typeface::Ptr face;
    juce::Image skins[2], scaled, off, on;
    int scaledSkin = -1;
    float cacheScale = 0.0f;
    juce::int64 cacheKey = -1;
    juce::uint32 resizedAt = 0;
    bool draft = false;

    // Lo que se ve en este momento
    struct Frame
    {
        std::array<int, numBands> level {}, hold {};
        int rms[2] {}, peak[2] {}, top[2] { -1, -1 };
        juce::String number[4];
        bool operator== (const Frame& o) const
        {
            for (int i = 0; i < 2; ++i) if (rms[i] != o.rms[i] || peak[i] != o.peak[i] || top[i] != o.top[i]) return false;
            for (int i = 0; i < 4; ++i) if (number[i] != o.number[i]) return false;
            return level == o.level && hold == o.hold;
        }
    };
    Frame frame, shown;
    std::array<float, numBands> levelDb {}, holdDb {}, holdAge {};
    float masterDb[2][2] {};      // [canal][rms, pico]
    int numberTicks = 0, idleTicks = 0, resetFlash = 0, misfitTicks = 0;
    int lastColumns = 0, lastSource = 0;
    juce::uint32 lastBlocks = 0, lastTick = 0;
    juce::int64 shownKey = -1;

    Zone dragging = none;
    float dragStart = 0.0f, dragValue = 0.0f, wheelSum = 0.0f;
    bool turned = false, gesture = false;
    juce::uint32 wheelAt = 0;
    juce::TooltipWindow tips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NostalgicRTAEditor)
};
