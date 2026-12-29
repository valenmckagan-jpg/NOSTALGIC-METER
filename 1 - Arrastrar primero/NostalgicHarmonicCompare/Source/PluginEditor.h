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

class HarmonicCompareEditor : public juce::AudioProcessorEditor, public juce::TooltipClient, private juce::Timer
{
public:
    explicit HarmonicCompareEditor (HarmonicCompareProcessor&);
    ~HarmonicCompareEditor() override;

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

    static double parseNumber (juce::String);        // entiende "2.4k", "2400 Hz", "-18 dB"
    static juce::String hertz (double);

    // Para las pruebas
    void openConfig (bool b) { showConfig = b; repaint(); }
    void openGenerator (bool b) { showGenerator = b; repaint(); }
    void zoomTo (double a, double b, double top, double bottom) { zoom = { true, a, b, top, bottom }; repaint(); }
    void zoomOff() { zoom.on = false; repaint(); }
    void tick() { timerCallback(); }
    void startCapture();
    void select (int i) { selected = target = i; repaint(); }

private:
    using Rect = juce::Rectangle<float>;
    struct Hit { Rect area; std::function<void()> action; juce::String tip; std::function<void()> context; };
    struct Zoom { bool on = false; double from = 0, to = 0, top = 0, bottom = -144; };
    struct Axis          // qué frecuencias y niveles se ven, y dónde
    {
        double from = 0, to = 12000, top = 0, bottom = -144; bool log = false; float y0 = 110, y1 = 402;
        float x (double f) const { return 104.0f + 948.0f * (float) (log ? std::log (juce::jmax (1.0e-6, f) / from) / std::log (to / from) : (f - from) / (to - from)); }
        double f (float px) const { const double t = (px - 104.0f) / 948.0; return log ? from * std::pow (to / from, t) : from + (to - from) * t; }
        float y (double d) const { return y0 + (float) ((top - d) / (top - bottom)) * (y1 - y0); }
        double d (float py) const { return top - (py - y0) / (y1 - y0) * (top - bottom); }
    };

    void timerCallback() override;
    void applySize();
    void parentHierarchyChanged() override { applySize(); }

    // Dibujo
    void text (const juce::String&, float x, float base, float size, juce::Colour, int align = 0);
    float width (const juce::String&, float size) const;
    void rounded (Rect, float radius, juce::Colour fill, juce::Colour line = {}, float thickness = 1.5f);
    void button (Rect, const juce::String&, std::function<void()>, const juce::String& tip = {}, float size = 12.0f, juce::Colour ring = {});
    float field (float x, float base, const juce::String& label, const juce::String& value, std::function<void()>, const juce::String& tip, float size = 11.0f);
    void hit (Rect r, std::function<void()> f, const juce::String& tip = {}, std::function<void()> context = {}) { hits.push_back ({ r, std::move (f), tip, std::move (context) }); }
    void drawHeader();
    void drawPlot();
    void drawZoomExtras (const Axis&);
    void drawHarmonicLabels (const Axis&);
    void drawCards();
    void drawConfig();
    void drawGenerator();
    void drawRole();
    juce::Path trace (const Spectrum&, double offset, const Axis&, bool lowOnly, double from = 0, double to = 0) const;
    const juce::Path& cached (int id, const Spectrum&, double offset, const Axis&, bool lowOnly, double from = 0, double to = 0);   // solo recalcula si algo cambió
    bool byOrder() const { return harmonicMode() && proc.config.view == 0; }

    // Estado
    Axis axis() const;
    Axis fullAxis() const;
    double nyquist() const { return juce::jmax (8000.0, proc.sampleRate()) * 0.5; }
    double toneNow() const;
    double referenceTone() const;                           // tono de las columnas H1 a H10
    Axis matched (Axis, double tone) const;                 // alinea por número de armónico
    void measureLive();
    bool harmonicMode() const { return proc.config.mode == 0; }
    Capture& capture (int i) { return proc.captures[(size_t) proc.config.mode][(size_t) i]; }
    const Capture& capture (int i) const { return proc.captures[(size_t) proc.config.mode][(size_t) i]; }
    void menu (const juce::StringArray&, int current, std::function<void (int)>, Rect);
    void edit (Rect, const juce::String&, std::function<void (juce::String)>);
    void editNumber (Rect, const juce::String&, std::function<void (double)>);
    void setTone (double);
    void setMode (int);
    void saved() { proc.changed(); proc.engine.clearAverage(); repaint(); }
    void cardMenu (int);
    void mainMenu();
    void saveImage();
    void calibrate();
    void slideTone (float x);
    bool inPlot (juce::Point<float>) const;
    juce::Point<float> base (juce::Point<float> p) const { return p / scale(); }
    float scale() const { return (float) getWidth() / 1120.0f; }

    NostalgicLook look;
    HarmonicCompareProcessor& proc;
    juce::Typeface::Ptr face;
    juce::Image skins[2], panel;
    int panelSkin = -1;
    juce::Graphics* g = nullptr;            // válido solo mientras se pinta
    std::vector<Hit> hits;
    std::unique_ptr<juce::TextEditor> editor;

    struct Cache { std::array<double, 16> key {}; juce::Path path; };
    std::array<Cache, 10> traces;           // 0 a 3 capturas, 4 en vivo, y lo mismo para la miniatura
    int edits = 0;                          // cambia cada vez que se guarda o borra una captura

    Spectrum live;
    Harmonics liveHarmonics;
    Noise liveNoise;
    juce::uint32 liveVersion = 0, liveAt = 0;
    bool wasConnected = false, showLive = true, showConfig = false, showGenerator = false;
    int selected = 0, target = 0, seenLoads = 0, capturingSlot = -1, capturingMode = 0;
    double capturingTone = 0.0;
    Zoom zoom;
    double external = 0.0;                  // tono detectado cuando no hay generador

    enum class Drag { none, area, slider, window, edgeLeft, edgeRight } drag = Drag::none;
    juce::Point<float> dragFrom, dragTo, mouse { -1, -1 };
    Zoom dragZoom;
    juce::TooltipWindow tips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonicCompareEditor)
};
