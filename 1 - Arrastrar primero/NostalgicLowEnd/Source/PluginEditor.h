#pragma once
#include "PluginProcessor.h"
#include "Fft.h"

struct NostalgicLook : public juce::LookAndFeel_V4
{
    NostalgicLook()
    {
        const juce::Colour dark (0xff14181c), text (0xffd2dde4), blue (0xff58c4ff);
        setColour (juce::PopupMenu::backgroundColourId, dark); setColour (juce::PopupMenu::textColourId, text); setColour (juce::PopupMenu::headerTextColourId, blue);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff1f6d9c)); setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
        setColour (juce::TooltipWindow::backgroundColourId, dark); setColour (juce::TooltipWindow::textColourId, text); setColour (juce::TooltipWindow::outlineColourId, juce::Colour (0xff33506a));
    }
};

class LowEndEditor : public juce::AudioProcessorEditor, public juce::TooltipClient, private juce::Timer
{
public:
    explicit LowEndEditor (LowEndProcessor&);
    ~LowEndEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;

    static double parseNumber (juce::String);
    static juce::String hertz (double);
    void tick() { timerCallback(); }          // para las pruebas
    void select (int b) { selected = b; repaint(); }

private:
    using Rect = juce::Rectangle<float>;
    struct Hit { Rect area; std::function<void()> action; juce::String tip; juce::String param; int edge = -1; };

    void timerCallback() override;
    void applySize();
    void parentHierarchyChanged() override { applySize(); }

    void text (const juce::String&, float x, float base, float size, juce::Colour, int align = 0);
    float width (const juce::String&, float size) const;
    void rounded (Rect, float radius, juce::Colour fill, juce::Colour line = {}, float thickness = 1.5f);
    void button (Rect, const juce::String&, std::function<void()>, const juce::String& tip = {}, float size = 12.0f, juce::Colour ring = {});
    float field (float x, float base, const juce::String& label, const juce::String& value, std::function<void()>, const juce::String& tip, float size = 11.0f);
    void hit (Rect r, std::function<void()> f, const juce::String& tip = {}, const juce::String& param = {}, int edge = -1) { hits.push_back ({ r, std::move (f), tip, param, edge }); }
    void drawHeader();
    void drawSpectrum();
    void drawDefinition();
    void drawStereo();
    void drawListen();
    void drawModules();
    void drawKnob (float x, const juce::String& name, const juce::String& param, juce::Colour, const juce::String& shown, const juce::String& tip);
    void drawMeters();

    void analyse();
    int bandCount() const { return proc.crossover().bands; }
    juce::RangedAudioParameter* param (const juce::String& s) const { return proc.state.getParameter (s); }
    void setParam (const juce::String&, float value);
    void toggle (const juce::String& s) { setParam (s, proc.value (s) > 0.5f ? 0.0f : 1.0f); }
    void setBands (int);
    juce::String edgeParam (int edge) const { return "edge" + juce::String (edge == bandCount() ? 3 : edge); }
    juce::String bandName (int) const;
    void menu (const juce::StringArray&, int current, std::function<void (int)>, Rect);
    void edit (Rect, const juce::String&, std::function<void (juce::String)>);
    void editNumber (Rect, const juce::String&, std::function<void (double)>);
    void mainMenu();
    juce::Point<float> base (juce::Point<float> p) const { return p / scale(); }
    float scale() const { return (float) getWidth() / 1120.0f; }
    static float specX (double f) { return 104.0f + 948.0f * (float) (std::log10 (f / 20.0) / 3.0); }
    static double specF (float x) { return 20.0 * std::pow (10.0, 3.0 * (x - 104.0) / 948.0); }

    NostalgicLook look;
    LowEndProcessor& proc;
    juce::Typeface::Ptr face;
    juce::Image skins[2], panel, knob, knobScaled;
    int panelSkin = -1;
    juce::Graphics* g = nullptr;
    std::vector<Hit> hits;
    std::unique_ptr<juce::TextEditor> editor;
    int selected = 0, seenLoads = 0, frame = 0;

    // Análisis
    static constexpr int points = 238;
    RealFft fft; std::vector<double> window, work, power, sums[3]; int fftSize = 0; double fftScale = 1.0, fftRate = 0.0;
    std::array<std::array<float, points>, 4> curves {};      // original, mono, estéreo, resto, en dB
    std::array<std::array<double, 3 * 128>, 2> cross {}; std::array<std::array<float, 128>, 2> correlations {}; std::array<bool, 128> audible {};
    float waveTop = 1.0f, dotTop = 0.05f;

    juce::String dragParam; int dragEdge = -1; float dragValue = 0; juce::Point<float> dragFrom, mouse { -1, -1 };
    juce::TooltipWindow tips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LowEndEditor)
};
