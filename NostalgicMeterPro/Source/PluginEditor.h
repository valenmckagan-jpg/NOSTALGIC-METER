#pragma once
#include "PluginProcessor.h"
#include "Scales.h"
#include "AudioControl.h"
#include <functional>

struct NostalgicLook : public juce::LookAndFeel_V4
{
    NostalgicLook()
    {
        const juce::Colour dark (0xff14181c), text (0xffd2dde4);
        setColour (juce::TooltipWindow::backgroundColourId, dark);
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, juce::Colour (0xff33506a));
        setColour (juce::PopupMenu::backgroundColourId, dark);
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, juce::Colour (0xff28546e));
        setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    }
    juce::Font getPopupMenuFont() override { return menuFont; }
    juce::Font menuFont { juce::FontOptions (14.0f) };
};

class MeterProEditor : public juce::AudioProcessorEditor,
                       public juce::TooltipClient,
                       private juce::Timer
{
public:
    explicit MeterProEditor (MeterProProcessor&);
    ~MeterProEditor() override;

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

    // Solo en el programa independiente: agrega al menu la eleccion de la placa
    void setAudio (AudioControl* a) { audio = a; }
    void openAudio() { menuOpen = true; skinTab = calTab = false; audioTab = audio != nullptr; }
    void openConsole (bool on) { consoleOpen = on && audio != nullptr; skinTab = audioTab = calTab = false; if (consoleOpen) setParam ("view", (float) viewLevel); }

    // La ventana ocupa todo el monitor: el equipo se ensancha en vez de dejar franjas negras
    std::function<void (bool)> onFullScreen;
    void setFull (bool on);
    void allInputs (bool on);
    static float faderY (float gain);
    static float faderGain (float y);
    bool isFull() const { return full; }

    // Para las pruebas
    void openMenu (bool on, bool look = false) { menuOpen = on; skinTab = look; audioTab = calTab = false; }
    void openCalibration() { menuOpen = true; skinTab = audioTab = false; calTab = true; }
    bool typeValue (const juce::String& id, const juce::String& text);
    void capture (int slot);
    juce::Point<int> centreOf (const juce::String& what, int index = -1);

private:
    using Rect = juce::Rectangle<float>;
    static constexpr float designW = 756.0f, designH = 508.0f, baseScale = 1.35f;

    // Todo lo que se puede tocar en la ventana
    struct Hit
    {
        enum Type { button, slider, number, fader } type = button;
        Rect area;
        juce::String id, text, tip;
        bool on = false;
        int index = 0;
        std::function<void()> action;
    };

    struct Row { juce::String title; juce::StringArray names; int on = -1; std::function<void (int)> pick; const char* sliderId = nullptr; };
    enum Led { ledNone, ledTop, ledSide };

    void timerCallback() override;
    void layout();
    void addTag (float& x, const juce::String& text, const char* id, bool lit = true);
    juce::String layoutKey() const;
    void rebuild (float pixelScale);
    void applySize();
    void showChoices (Rect area, const juce::StringArray&, int on, std::function<void (int)>);
    juce::String fitted (const juce::String&, float size, float width) const;

    // Dibujo fijo
    void drawStatic (juce::Graphics&);
    void drawPanel (juce::Graphics&) const;
    void drawDial (juce::Graphics&, int m) const;
    void drawText (juce::Graphics&, const juce::String&, float x, float y, float size, juce::Colour, int align, float degrees = 0, float weight = 0) const;
    float textWidth (const juce::String&, float size) const;
    void drawMeter (juce::Graphics&, Rect, float level, float peakLevel, float range) const;
    void drawDigits (juce::Graphics&, float x, float y, float h, const juce::String&, bool lit, juce::Colour on = juce::Colour (0xffffa22c), juce::Colour off = juce::Colour (0xff1c1005)) const;
    void cells (juce::Graphics&, Rect, bool vertical, juce::Colour) const;

    // Teclas, visores y perillas de equipo de los 80
    void drawKey (juce::Graphics&, Rect, const juce::String&, bool on, float size, Led, const juce::Colour* light = nullptr, juce::Colour ledColour = {}) const;
    juce::Colour keyInk (bool on) const;
    void drawWell (juce::Graphics&, Rect) const;
    void drawKnob (juce::Graphics&, Rect) const;
    void drawInfo (juce::Graphics&) const;
    float panelSplit() const { return audio != nullptr ? 169.0f : 145.0f; }

    // Nivel, LUFS y consola (LevelView.cpp)
    struct Strips { float x, w, gap, pair; int first, count; };
    void layoutTransport();
    void layoutConsole();
    void consoleTags (float& x);
    void levelRows (std::vector<Row>&);

    juce::String inputTag() const;
    static const char* unitName (int);
    juce::String unitNote (int, bool tight) const;
    float transportY() const { return view() == viewConsole ? 324.0f : 282.0f; }
    float unitsY() const { return view() == viewConsole ? 362.0f : 322.0f; }
    float unitsH() const { return view() == viewConsole ? 50.0f : 90.0f; }
    Rect unitKey (int) const;
    Rect clockArea() const;
    Rect barArea (int index, int count) const;
    Rect sideArea (int side) const;
    Rect loudGraph() const;
    Rect loudBar (int) const;
    Strips strips() const;
    Rect stripArea (int slot) const;
    Rect plateArea (int slot) const;
    float faderX (int slot) const;
    float gainOf (int i) const { return audio != nullptr ? audio->strip (i).gain.load() : 0.0f; }
    void setGain (int i, float);
    void drawTransportStatic (juce::Graphics&) const;
    void drawTransport (juce::Graphics&) const;
    void drawLevelStatic (juce::Graphics&) const;
    void drawLevel (juce::Graphics&) const;
    void drawConsoleStatic (juce::Graphics&) const;
    void drawConsole (juce::Graphics&);
    void updateLevel (float dt, bool idle);

    // Dibujo en movimiento
    void drawNeedles (juce::Graphics&) const;
    void drawGonio (juce::Graphics&) const;
    void drawScope (juce::Graphics&) const;
    void drawWave (juce::Graphics&, int kind, double start, double per, Rect lane, float mid, float size, juce::Colour) const;
    void drawCorrelator (juce::Graphics&) const;
    void drawSpectrum (juce::Graphics&) const;
    void drawStrips (juce::Graphics&) const;
    juce::Path spectrumPath (const float* db, int highCount, double highBin, double deepBin, double nyquist) const;

    void updateNeedles (bool idle);
    void updateGonio (float dt, bool idle);
    void updateSpectrum (float dt, bool idle);
    double findTrigger (double end, double span) const;

    // Medidas
    float scale() const;
    float extra() const { return full ? juce::jmax (0.0f, (float) getWidth() / scale() - designW) : 0.0f; }
    float offsetY() const { return full ? juce::jmax (0.0f, ((float) getHeight() / scale() - designH) * 0.5f) : 0.0f; }
    juce::Rectangle<int> toScreen (Rect r) const { return (r.translated (0, offsetY()) * scale()).toNearestInt(); }
    float moduleW() const { return (menuOpen ? 432.0f : 676.0f) + extra(); }
    int view() const { return consoleOpen && audio != nullptr && proc.choice ("view") == viewLevel ? (int) viewConsole : juce::jlimit (0, (int) numViews - 1, proc.choice ("view")); }
    Rect dialImage (int m) const;
    Rect dialWindow (int m) const;
    int dials() const { return proc.choice ("vumeters") + 1; }
    double f1() const { return proc.value ("flo"); }
    double f2() const { return juce::jmax (f1() * 2.0, (double) proc.value ("fhi")); }
    double topDb() const { return 0.0; }
    double bottomDb() const { return -96.0 - 48.0 * proc.choice ("bits"); }
    double freqAt (float x) const;
    float xFor (double f) const;
    const Ring& source() const { return frozen != nullptr ? *frozen : proc.ring; }

    // Valores
    juce::String format (const juce::String& id) const;
    bool parse (const juce::String& id, juce::String text, float& out) const;
    void setParam (const juce::String& id, float v);
    void beginEdit (const Hit&);
    void endEdit (bool accept);
    const Hit* hitAt (juce::Point<float> design) const;
    juce::Point<float> toDesign (juce::Point<float> p) const { return p / scale() - juce::Point<float> (0, offsetY()); }

    NostalgicLook look;
    MeterProProcessor& proc;
    juce::Typeface::Ptr face;
    juce::Image skins[2], dialsImage[2], scaled, cache;
    int scaledSkin = -1;
    float cacheScale = 0;
    juce::String cacheKey;
    juce::uint32 resizedAt = 0;
    bool draft = false, menuOpen = false, skinTab = false, audioTab = false, calTab = false, consoleOpen = false, full = false;
    int consolePage = 0;
    float grab = 0;
    AudioControl* audio = nullptr;

    std::vector<Hit> hits;
    juce::TextEditor field;
    juce::String editing, dragging;
    Rect dragArea;

    // Lo que se ve en este momento
    ::Scale vuScale;
    float angle[2] { -49, -49 };
    int ledTicks[2] {};
    juce::String vuText[2], vuPeak[2], totalText, percentText[2];
    std::array<juce::String, numBands> bandText;
    std::array<float, numBands> bandValue {};
    float total = noSignal, balance = 0.5f;
    juce::Image phosphor;
    std::int64_t gonioPos = 0;
    std::unique_ptr<Ring> frozen;

    juce::Image capImage, capScaled;
    std::array<float, numBands + 2> barValue {}, barPeak {}, barHold {};     // bandas, y al final L y R
    std::array<juce::String, numBands> barText;
    float loudNow[3] { silence, silence, silence };
    juce::String unitText[numUnits], loudText[5];
    std::vector<float> loudTrace;
    int loudPoints = 0;
    float levelWait = 0;

    Spectrum spectrum;
    std::vector<float> current, peak;
    int spectrumHigh = 0;
    double spectrumHighBin = 1, spectrumDeepBin = 1;
    struct Moment { std::vector<float> power; };
    std::vector<Moment> recent;      // ultimos 3 segundos, para capturar el promedio
    size_t recentAt = 0, recentUsed = 0;
    int spectrumChannel = -1;
    float spectrumWait = 0, recentWait = 0, wheelRest = 0, tagsEnd = 0;
    juce::Point<float> mouse { -1, -1 };

    int numberTicks = 0, idleTicks = 0, misfitTicks = 0;
    juce::uint32 lastBlocks = 0, lastTick = 0;
    juce::TooltipWindow tips { this, 700 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeterProEditor)
};
