#include "PluginEditor.h"
#include <BinaryData.h>

using juce::String;
using juce::Colour;

namespace
{
    const Colour red { 0xffff3420 }, redOff { 0xff270c0b }, amber { 0xffffa22c }, amberOff { 0xff1c1005 }, panelInk { 0xffd2dde4 }, panelDark { 0xff14181c }, night { 0xff0b1116 };
    const Colour ink { 0xff321706 }, dialRed { 0xffb8260a };
    const Colour captureInk[] { Colour (0xffff5fa8), Colour (0xffffe14d), Colour (0xffb78cff), Colour (0xffffffff) };

    struct Tint { const char* name; Colour lit, dim, text, tag, line, core, dark, second; };
    const Tint tints[] {
        { "Celeste", Colour (0xff58c4ff), Colour (0xff0b1a25), Colour (0xffc4e4f8), Colour (0xff142a38), Colour (0xff28546e), Colour (0xffd8f0ff), Colour (0xff1f3440), amber },
        { "Verde",   Colour (0xff4dff6e), Colour (0xff0a2010), Colour (0xffc6f5cd), Colour (0xff123420), Colour (0xff24633a), Colour (0xffdcffe2), Colour (0xff1c3a24), amber },
        { "Naranja", Colour (0xffff9a26), Colour (0xff241505), Colour (0xffffdcae), Colour (0xff3a240c), Colour (0xff70481a), Colour (0xfffff0d8), Colour (0xff3a2912), Colour (0xfffff0d8) } };
    const Tint& tintOf (const MeterProProcessor& p) { return tints[juce::jlimit (0, 2, p.tint.load())]; }

    constexpr float left = 40.0f, top = 40.0f, moduleH = 268.0f, plotX = 38.0f, plotH = 252.0f;
    constexpr float pivotX = 500.0f, pivotY = 575.0f, radius = 440.0f;

    String utf (const char* s) { return String::fromUTF8 (s); }
    juce::Point<float> polar (float degrees, float r)
    {
        const float a = juce::degreesToRadians (degrees);
        return { pivotX + r * std::sin (a), pivotY - r * std::cos (a) };
    }

    // Numero corto, sin ceros de mas
    String trim (double v, int decimals)
    {
        String s = decimals > 0 ? String (v, decimals) : String (juce::roundToInt (v));   // con 0 decimales JUCE los muestra todos
        if (s.containsChar ('.')) s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return s == "-0" ? "0" : s;
    }
    String hertz (double f, bool unit)
    {
        if (f < 1000.0) return trim (f, f < 10 ? 2 : (f < 100 ? 1 : 0)) + (unit ? " Hz" : "");
        return trim (f / 1000.0, f < 10000 ? 2 : 1) + (unit ? " kHz" : "k");
    }
    String signedNumber (float v, int decimals)
    {
        const String s (std::abs (v) < 0.5f * std::pow (10.0f, (float) -decimals) ? 0.0f : v, decimals);
        return (v > 0 && ! s.startsWithChar ('-') ? "+" : "") + s;
    }
    const char* viewName (int v)
    {
        static const char* n[] { "VU METER", "GONIOMETER", "OSCILLOSCOPE", "CORRELATOR", "FFT ANALYZER" };
        return n[v];
    }
    const char* channelName (int c)
    {
        static const char* n[] { "L", "R", "L+R", "MID", "SIDE" };
        return n[juce::jlimit (0, 4, c)];
    }
    const char* modeName (int m)
    {
        static const char* n[] { "VU", "PPM", "dBFS", "SPL" };
        return n[juce::jlimit (0, 3, m)];
    }
    const char* controlName (const String& id)
    {
        static const std::pair<const char*, const char*> names[] {
            { "cal", "Calibración 0 VU" }, { "splcal", "Calibración SPL" }, { "persist", "Persistencia" },
            { "zh", "Zoom horizontal" }, { "zv", "Zoom vertical" }, { "pos", "Posición" }, { "trig", "Trigger" },
            { "resp", "Respuesta" }, { "x1", "Corte LOW / LO MID" }, { "x2", "Corte LO MID / HI MID" }, { "x3", "Corte HI MID / HIGH" },
            { "tilt", "Curva" }, { "flo", "Graves: desde" }, { "fhi", "Agudos: hasta" }, { "block", "Block size" } };
        for (auto& n : names) if (id == n.first) return n.second;
        return "";
    }
}

MeterProEditor::MeterProEditor (MeterProProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      face (juce::Typeface::createSystemTypefaceFor (BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize))
{
    auto load = [] (const char* d, int n) { return juce::ImageFileFormat::loadFrom (d, (size_t) n); };
    skins[0] = load (BinaryData::negro_jpg, BinaryData::negro_jpgSize);
    skins[1] = load (BinaryData::aluminio_jpg, BinaryData::aluminio_jpgSize);
    dialsImage[0] = load (BinaryData::vuL_jpg, BinaryData::vuL_jpgSize);
    dialsImage[1] = load (BinaryData::vuR_jpg, BinaryData::vuR_jpgSize);
    bandValue.fill (noSignal);
    vuScale = makeScale (proc.choice ("vumode"), proc.choice ("vurange"));

    setLookAndFeel (&look);
    setOpaque (true);

    addChildComponent (field);
    field.setMultiLine (false);
    field.setSelectAllWhenFocused (true);
    field.setJustification (juce::Justification::centredRight);
    field.setColour (juce::TextEditor::backgroundColourId, Colour (0xff05080a));
    field.setColour (juce::TextEditor::textColourId, amber);
    field.setColour (juce::TextEditor::highlightColourId, amber.withAlpha (0.35f));
    field.setColour (juce::TextEditor::highlightedTextColourId, juce::Colours::white);
    field.setColour (juce::TextEditor::outlineColourId, amber);
    field.setColour (juce::TextEditor::focusedOutlineColourId, amber);
    field.setColour (juce::CaretComponent::caretColourId, amber);
    field.onReturnKey = [this] { endEdit (true); };
    field.onEscapeKey = [this] { endEdit (false); };
    field.onFocusLost = [this] { endEdit (true); };

    setResizable (true, true);
    applySize();
    if (resizableCorner != nullptr) resizableCorner->setAlpha (0.35f);
    gonioPos = proc.ring.pos.load();
    proc.editorsOpen.fetch_add (1);
    layout();
    startTimerHz (60);
}

MeterProEditor::~MeterProEditor()
{
    stopTimer();
    if (audio != nullptr) juce::PopupMenu::dismissAllActiveMenus();
    field.onFocusLost = nullptr;
    proc.editorsOpen.fetch_sub (1);
    if (dragging.isNotEmpty()) proc.state.getParameter (dragging)->endChangeGesture();
    setLookAndFeel (nullptr);
}

void MeterProEditor::applySize()
{
    const float w = designW * baseScale, h = designH * baseScale, z = proc.zoom.load();
    auto* c = getConstrainer();
    c->setFixedAspectRatio (0.0);
    setResizeLimits (juce::roundToInt (w * 0.5f), juce::roundToInt (h * 0.5f), juce::roundToInt (w * 2.0f), juce::roundToInt (h * 2.0f));
    c->setFixedAspectRatio ((double) (w / h));
    setSize (juce::roundToInt (w * z), juce::roundToInt (h * z));
}

void MeterProEditor::resized()
{
    if (std::abs ((float) getWidth() / (float) juce::jmax (1, getHeight()) - designW / designH) < 0.05f)
        proc.zoom.store (juce::jlimit (0.5f, 2.0f, scale() / baseScale));
    cacheKey = {};
    phosphor = {};
    resizedAt = juce::Time::getMillisecondCounter();
    if (field.isVisible()) endEdit (false);
}

//==============================================================================
// Valores: como se muestran y como se leen cuando el usuario los escribe
String MeterProEditor::format (const String& id) const
{
    const float v = proc.value (id.toRawUTF8());
    if (id == "zh")      return trim (v, v < 10 ? 2 : 1) + " ms/div";
    if (id == "zv")      return "x" + trim (v, 2);
    if (id == "resp")    return trim (v, 0) + " ms";
    if (id == "tilt")    return trim (v, 2) + " dB/oct";
    if (id == "block")   return v < 0.5f ? String ("AUTO") : String (Spectrum::blockSize (juce::roundToInt (v)));
    if (id == "cal")     return trim (v, 1) + " dBFS";
    if (id == "splcal")  return trim (v, 1) + " dB";
    if (id == "persist") return trim (v, 1) + " %";
    if (id == "pos" || id == "trig") return (v > 0.04f ? "+" : "") + trim (v, 1) + " %";
    if (id == "fhi")     return hertz (f2(), true);
    if (id == "x2" || id == "x3") { float f[3]; proc.crossovers (f); return hertz (f[id == "x2" ? 1 : 2], true); }
    return hertz (v, true);
}

bool MeterProEditor::parse (const String& id, String text, float& out) const
{
    text = text.trim().toLowerCase().replaceCharacter (',', '.').removeCharacters (" ");
    if (text.startsWithChar ('x')) text = text.substring (1);
    if (id == "block" && text.startsWithChar ('a')) { out = 0; return true; }
    const auto number = text.initialSectionContainingOnly ("+-.0123456789");
    if (! number.containsAnyOf ("0123456789")) return false;
    double v = number.getDoubleValue();
    const auto unit = text.substring (number.length());
    if (id == "flo" || id == "fhi" || id == "x1" || id == "x2" || id == "x3") { if (unit.startsWithChar ('k')) v *= 1000.0; }
    else if (id == "zh" || id == "resp") { if (unit.startsWithChar ('s')) v *= 1000.0; }
    else if (id == "cal" && v > 0) v = -v;           // "18" y "-18" valen lo mismo
    if (! std::isfinite (v)) return false;
    if (id == "block")                               // se elige la potencia de dos mas cercana; "16k" = 16384
    {
        if (unit.startsWithChar ('k')) v *= 1024.0;
        out = v <= 0 ? 0.0f : (float) juce::jlimit (1, 8, juce::roundToInt (std::log2 (v / 256.0)));
        return true;
    }
    const auto r = proc.state.getParameterRange (id);
    out = juce::jlimit (r.start, r.end, (float) v);
    return true;
}

void MeterProEditor::setParam (const String& id, float v)
{
    auto* p = proc.state.getParameter (id);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (v));
    p->endChangeGesture();
}

bool MeterProEditor::typeValue (const String& id, const String& text)
{
    float v = 0;
    if (! parse (id, text, v)) return false;
    // El limite de abajo y el de arriba siempre dejan al menos una octava entre medio
    if (id == "fhi" && v < proc.value ("flo") * 2.0f) setParam ("flo", v * 0.5f);
    if (id == "flo" && proc.value ("fhi") < v * 2.0f) setParam ("fhi", juce::jmin (96000.0f, v * 2.0f));
    setParam (id, v);
    return true;
}

void MeterProEditor::beginEdit (const Hit& h)
{
    if (field.isVisible()) endEdit (true);
    editing = h.id;
    const auto r = (h.area.getWidth() < 74 ? h.area.withSizeKeepingCentre (74, h.area.getHeight()) : h.area).withSizeKeepingCentre (juce::jmax (74.0f, h.area.getWidth()), 19);
    field.setFont (juce::Font (juce::FontOptions (face).withPointHeight (10.0f * scale())));
    field.setBounds ((r * scale()).toNearestInt());
    field.setText (format (editing).upToFirstOccurrenceOf (" ", false, false).trimCharactersAtStart ("x")
                       + (format (editing).endsWith ("kHz") ? "k" : ""), false);
    field.setVisible (true);
    field.toFront (true);
    field.grabKeyboardFocus();
    field.selectAll();
}

void MeterProEditor::endEdit (bool accept)
{
    if (editing.isEmpty()) return;
    const auto id = editing, text = field.getText();
    editing = {};                      // primero se cierra: al esconderse tambien avisa que perdio el foco
    if (accept) typeValue (id, text);
    field.setVisible (false);
    repaint();
}

//==============================================================================
float MeterProEditor::textWidth (const String& t, float size) const
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::Font (juce::FontOptions (face).withPointHeight (size)), t, 0, 0);
    return ga.getBoundingBox (0, -1, true).getWidth();
}

// align: -1 desde la izquierda, 0 centrado, 1 hasta la derecha
void MeterProEditor::drawText (juce::Graphics& g, const String& t, float x, float y, float size, Colour c, int align, float degrees, float weight) const
{
    if (t.isEmpty()) return;
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::Font (juce::FontOptions (face).withPointHeight (size)), t, 0, 0);
    const float w = ga.getBoundingBox (0, -1, true).getWidth();
    juce::Path p;
    ga.createPath (p);
    const auto move = juce::AffineTransform::translation (-w * 0.5f * (float) (align + 1), size * 0.36f).rotated (juce::degreesToRadians (degrees)).translated (x, y);
    g.setColour (c);
    g.fillPath (p, move);
    if (weight > 0) { p.applyTransform (move); g.strokePath (p, juce::PathStrokeType (weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
}

void MeterProEditor::drawDigits (juce::Graphics& g, float x, float y, float h, const String& text, bool lit) const
{
    static const char* shapes[] { "abcdef", "bc", "abged", "abgcd", "fgbc", "afgcd", "afgedc", "abc", "abcdefg", "abcdfg" };
    const float w = h * 0.52f, t = h * 0.115f, gap = t * 0.18f, m = h * 0.5f;
    juce::Path out;
    for (auto s = text.getCharPointer(); ! s.isEmpty(); ++s, x += h * 0.77f)
    {
        if (*s < '0' || *s > '9') continue;
        auto add = [&] (std::initializer_list<juce::Point<float>> pts)
        {
            bool first = true;
            for (auto p : pts)
            {
                const juce::Point<float> q (x + p.x + h * 0.10f * (1.0f - p.y / h), y + p.y);
                if (first) out.startNewSubPath (q); else out.lineTo (q);
                first = false;
            }
            out.closeSubPath();
        };
        auto bar = [&] (float v) { add ({ { t * 0.6f + gap, v }, { t + gap, v - t / 2 }, { w - t - gap, v - t / 2 }, { w - t * 0.6f - gap, v }, { w - t - gap, v + t / 2 }, { t + gap, v + t / 2 } }); };
        auto post = [&] (float v, float a, float b) { add ({ { v, a + gap }, { v + t / 2, a + t / 2 + gap }, { v + t / 2, b - t / 2 - gap }, { v, b - gap }, { v - t / 2, b - t / 2 - gap }, { v - t / 2, a + t / 2 + gap } }); };
        for (const char* k = shapes[*s - '0']; *k != 0; ++k)
            switch (*k)
            {
                case 'a': bar (t / 2); break;
                case 'g': bar (m); break;
                case 'd': bar (h - t / 2); break;
                case 'f': post (t / 2, t / 2, m); break;
                case 'b': post (w - t / 2, t / 2, m); break;
                case 'e': post (t / 2, m, h - t / 2); break;
                default:  post (w - t / 2, m, h - t / 2); break;
            }
    }
    if (lit) { g.setColour (amber.withAlpha (0.14f)); g.strokePath (out, juce::PathStrokeType (4.0f)); }
    g.setColour (lit ? amber : amberOff);
    g.fillPath (out);
}

// LEDs: tramos de 3,5 con separacion de 1,5
void MeterProEditor::cells (juce::Graphics& g, Rect r, bool vertical, Colour c) const
{
    juce::RectangleList<float> list;
    const float length = vertical ? r.getHeight() : r.getWidth();
    for (float p = 0; p < length - 0.5f; p += 5.0f)
        list.addWithoutMerging (vertical ? Rect (r.getX(), r.getY() + p, r.getWidth(), juce::jmin (3.5f, length - p)) : Rect (r.getX() + p, r.getY(), juce::jmin (3.5f, length - p), r.getHeight()));
    g.setColour (c);
    g.fillRectList (list);
}

//==============================================================================
void MeterProEditor::addTag (float& x, const String& text, const char* id, bool lit)
{
    const float w = textWidth (text, 9) + 11;
    Hit h;
    h.type = id != nullptr ? Hit::number : Hit::button;
    h.area = { x, 16, w, 16 };
    h.id = id != nullptr ? id : "tag";
    h.text = text;
    h.on = lit;
    h.tip = id != nullptr ? utf ("Clic para escribir el valor. La rueda del mouse también lo cambia") : String();
    hits.push_back (h);
    x += w + 5;
}

String MeterProEditor::layoutKey() const
{
    String k;
    for (auto* p : proc.getParameters())
        if (auto* q = dynamic_cast<juce::AudioProcessorParameterWithID*> (p)) k << q->getValue() << ',';
    k << (int) menuOpen << (int) skinTab << (int) audioTab << (audio != nullptr ? audio->revision() : 0) << 'a' << proc.skin.load() << proc.tint.load() << 'z' << juce::roundToInt (proc.zoom.load() * 100.0f) << 'r' << proc.ring.rate.load();
    for (auto& c : proc.captures) k << (c.used() ? (c.visible ? 'v' : 'h') : '-');
    return k;
}

void MeterProEditor::layout()
{
    hits.clear();
    const int v = view();
    auto button = [this] (Rect area, const String& text, const char* id, bool on, std::function<void()> action, const String& tip = {})
    {
        Hit h;
        h.area = area; h.id = id; h.text = text; h.on = on; h.action = std::move (action); h.tip = tip;
        hits.push_back (h);
    };

    // Etiquetas de arriba. Las que tienen un valor se pueden escribir
    float x = left + textWidth (viewName (v), 11) + 8;
    switch (v)
    {
        case viewVU:
            addTag (x, modeName (proc.choice ("vumode")), nullptr);
            addTag (x, vuScale.name, nullptr);
            if (proc.choice ("vumode") == modeSPL) addTag (x, format ("splcal"), "splcal");
            else if (proc.choice ("vumode") != modeDBFS) addTag (x, format ("cal"), "cal");
            break;
        case viewGonio: addTag (x, proc.choice ("dots") == 1 ? "DOTS" : "LINES", nullptr); break;
        case viewScope:
            addTag (x, channelName (proc.choice ("channel")), nullptr);
            addTag (x, format ("zh").upToFirstOccurrenceOf ("/", false, false), "zh");
            addTag (x, format ("zv"), "zv");
            break;
        case viewCorr:
            addTag (x, String (proc.bandCount()) + " BANDS", nullptr);
            addTag (x, format ("resp"), "resp");
            break;
        default:
            addTag (x, channelName (proc.choice ("fchannel")), nullptr);
            addTag (x, format ("tilt"), "tilt");
            addTag (x, String (16 + 8 * proc.choice ("bits")) + " BIT", nullptr);
            addTag (x, format ("block"), "block");
            break;
    }
    if (proc.choice ("freeze") == 1 && v != viewFFT) addTag (x, "FREEZE", nullptr);
    tagsEnd = x;

    button ({ 644, 14, 72, 20 }, "MENU", "menu", menuOpen, [this] { menuOpen = ! menuOpen; skinTab = audioTab = false; });

    if (v == viewFFT)
    {
        static const char* ids[] { "capA", "capB", "capC", "capD" };
        for (int i = 0; i < 4; ++i)
            button ({ 468.0f + 31.0f * (float) i, 14, 26, 20 }, String::charToString ((juce::juce_wchar) ('A' + i)), ids[i], proc.captures[i].used() && proc.captures[i].visible,
                    [this, i]
                    {
                        if (! proc.captures[i].used()) capture (i);
                        else { const juce::ScopedLock sl (proc.captureLock); proc.captures[i].visible = ! proc.captures[i].visible; }
                    },
                    proc.captures[i].used() ? utf ("Clic: mostrar u ocultar. Clic derecho: borrar") : utf ("Capturar el promedio de los últimos 3 segundos"));
        button ({ 592, 14, 40, 20 }, "CLR", "clear", false, [this] { const juce::ScopedLock sl (proc.captureLock); for (auto& c : proc.captures) c = {}; }, "Borrar todas las capturas");
    }
    if (v == viewVU)
        for (int m = 0; m < dials(); ++m)
            button (dialImage (m), {}, "dial", false, [this] { for (auto& c : proc.meters) c.maxPeak.store (0.0f); for (auto& l : ledTicks) l = 0; }, "Clic: borrar el pico");

    if (! menuOpen) return;

    // Panel lateral: arriba la pantalla, abajo solo las opciones de esa pantalla
    const bool other = skinTab || audioTab;
    for (int i = 0; i < numViews; ++i)
        button ({ 487, 46.0f + 22.0f * (float) i, 228, 22 }, viewName (i), "view", ! other && v == i,
                [this, i] { skinTab = audioTab = false; setParam ("view", (float) i); });
    const float lastY = 46.0f + 22.0f * (float) numViews;
    if (audio == nullptr) button ({ 487, lastY, 228, 22 }, "ASPECTO Y COLOR", "view", skinTab, [this] { skinTab = true; });
    else
    {
        button ({ 487, lastY, 114, 22 }, "AUDIO", "view", audioTab, [this] { audioTab = true; skinTab = false; });
        button ({ 601, lastY, 114, 22 }, "ASPECTO", "view", skinTab, [this] { skinTab = true; audioTab = false; });
    }

    if (audioTab)
    {
        float y = 189;
        for (auto& r : audio->rows())
        {
            Hit t; t.area = { 498, y, 70, 20 }; t.id = "label"; t.text = r.title;
            hits.push_back (t);
            const Rect area (572, y, 132, 20);
            const bool any = ! r.names.isEmpty();
            button (area, r.on >= 0 && r.on < r.names.size() ? r.names[r.on] : (any ? "Elegir..." : "-"), "box", any,
                    any ? std::function<void()> ([this, area, r] { showChoices (area, r.names, r.on, r.pick); }) : nullptr,
                    r.on >= 0 && r.on < r.names.size() ? r.names[r.on] : String());
            y += 26;
        }
        Hit s; s.area = { 498, 347, 206, 18 }; s.id = "status"; s.text = audio->status(); s.on = audio->working() && s.text == "Midiendo";
        s.tip = s.text;
        hits.push_back (s);
        if (audio->hasPanel()) button ({ 498, 375, 206, 24 }, "PANEL DEL DRIVER", "option", false, [this] { audio->showPanel(); });
        return;
    }

    struct Row { String title; juce::StringArray names; int on = -1; std::function<void (int)> pick; const char* sliderId = nullptr; };
    std::vector<Row> rows;
    auto slide = [&rows] (const char* id) { Row r; r.sliderId = id; rows.push_back (r); };
    auto options = [&rows, this] (const String& title, juce::StringArray names, const char* id)
    {
        Row r;
        r.title = title; r.names = names; r.on = proc.choice (id);
        r.pick = [this, id] (int i) { setParam (id, (float) i); };
        rows.push_back (r);
    };
    const juce::StringArray channels { "L", "R", "L+R", "MID", "SIDE" };
    auto freeze = [&]
    {
        Row r;
        r.names = { "FREEZE" }; r.on = proc.choice ("freeze") == 1 ? 0 : -1;
        r.pick = [this] (int) { setParam ("freeze", proc.choice ("freeze") == 1 ? 0.0f : 1.0f); };
        rows.push_back (r);
    };

    if (skinTab)
    {
        Row a; a.title = "Aspecto"; a.names = { "Negro", "Aluminio" }; a.on = proc.skin.load(); a.pick = [this] (int i) { proc.skin.store (i); };
        Row b; b.title = "Color de los LEDs"; for (auto& t : tints) b.names.add (t.name); b.on = proc.tint.load(); b.pick = [this] (int i) { proc.tint.store (i); };
        Row c; c.title = utf ("Tamaño de la ventana");
        static const int sizes[] { 60, 80, 100, 125, 150 };
        for (int i = 0; i < 5; ++i) { c.names.add (String (sizes[i])); if (std::abs (proc.zoom.load() * 100.0f - (float) sizes[i]) < 1.0f) c.on = i; }
        c.pick = [this] (int i) { proc.zoom.store ((float) sizes[i] / 100.0f); applySize(); };
        rows.push_back (a); rows.push_back (b); rows.push_back (c);
    }
    else switch (v)
    {
        case viewVU:
        {
            options (utf ("Medición"), { "VU", "PPM", "dBFS", "SPL" }, "vumode");
            juce::StringArray names;
            for (int i = 0; i < 4; ++i) names.add (String (makeScale (proc.choice ("vumode"), i).name).replace (" - ", "-"));
            options ("Escala", names, "vurange");
            if (proc.choice ("vumode") == modeSPL) slide ("splcal");
            else if (proc.choice ("vumode") != modeDBFS) slide ("cal");
            options ({}, { "1 MEDIDOR", "2 MEDIDORES" }, "vumeters");
            break;
        }
        case viewGonio: slide ("persist"); options ("Trazo", { utf ("Líneas"), "Puntos" }, "dots"); freeze(); break;
        case viewScope: slide ("zh"); slide ("zv"); slide ("pos"); slide ("trig"); options ({}, channels, "channel"); freeze(); break;
        case viewCorr:
            slide ("resp");
            if (proc.bandCount() == 4) { slide ("x1"); slide ("x2"); slide ("x3"); }
            options ("Bandas", { "4", "10", "31" }, "bands");
            freeze();
            break;
        default:
        {
            slide ("tilt"); slide ("flo"); slide ("fhi"); slide ("block");
            options ({}, { "16 BIT", "24 BIT", "32 BIT" }, "bits");
            options ({}, channels, "fchannel");
            Row r;
            const bool picos = proc.choice ("peaks") == 1, ice = proc.choice ("freeze") == 1;
            r.names = { "PICOS", "FREEZE" };
            r.on = (picos ? 1 : 0) + (ice ? 2 : 0) + 100;       // dos interruptores en una fila
            r.pick = [this, picos, ice] (int i) { if (i == 0) setParam ("peaks", picos ? 0.0f : 1.0f); else setParam ("freeze", ice ? 0.0f : 1.0f); };
            rows.push_back (r);
            break;
        }
    }

    auto heightOf = [] (const Row& r) { return r.sliderId != nullptr ? 31.0f : (r.title.isNotEmpty() ? 44.0f : 24.0f); };
    float used = 0;
    for (auto& r : rows) used += heightOf (r);
    const float gap = juce::jmin (28.0f, (218.0f - used) / (float) (rows.size() + 1)), x0 = 498, w0 = 206;
    float y = 187.0f + (218.0f - used - gap * (float) (rows.size() - 1)) * 0.5f;
    for (auto& r : rows)
    {
        if (r.sliderId != nullptr)
        {
            Hit s;
            s.type = Hit::slider; s.area = { x0, y + 14, w0, 16 }; s.id = r.sliderId; s.tip = "Doble clic: valor original";
            hits.push_back (s);
            Hit n;
            n.type = Hit::number; n.area = { x0 + w0 - 78, y - 1, 78, 15 }; n.id = r.sliderId; n.text = format (r.sliderId); n.tip = "Clic para escribir el valor";
            hits.push_back (n);
        }
        else
        {
            float by = y;
            if (r.title.isNotEmpty())
            {
                Hit t; t.area = { x0, y, w0, 15 }; t.id = "title"; t.text = r.title;
                hits.push_back (t);
                by += 20;
            }
            float total = 0;
            std::vector<float> widths;
            for (auto& n : r.names) { widths.push_back (textWidth (n, 9)); total += widths.back(); }
            const float extra = (w0 - total - 4.0f * (float) (r.names.size() - 1)) / (float) r.names.size();
            float bx = x0;
            for (int i = 0; i < r.names.size(); ++i)
            {
                const bool on = r.on >= 100 ? ((r.on - 100) >> i & 1) != 0 : r.on == i;
                const float bw = widths[(size_t) i] + extra;
                button ({ bx, by, bw, 24 }, r.names[i], "option", on, [pick = r.pick, i] { pick (i); });
                bx += bw + 4;
            }
        }
        y += heightOf (r) + gap;
    }
}

String MeterProEditor::fitted (const String& t, float size, float width) const
{
    if (textWidth (t, size) <= width) return t;
    auto s = t;
    while (s.length() > 1 && textWidth (s + "...", size) > width) s = s.dropLastCharacters (1);
    return s.trimEnd() + "...";
}

void MeterProEditor::showChoices (Rect area, const juce::StringArray& names, int on, std::function<void (int)> pick)
{
    juce::PopupMenu m;
    for (int i = 0; i < names.size(); ++i) m.addItem (i + 1, names[i], true, i == on);
    look.menuFont = juce::Font (juce::FontOptions (face).withPointHeight (juce::jlimit (8.0f, 15.0f, 9.0f * scale())));
    m.setLookAndFeel (&look);
    const auto r = (area * scale()).toNearestInt();
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (r)).withMinimumWidth (r.getWidth()).withMaximumNumColumns (1),
                     [pick, safe = juce::Component::SafePointer<MeterProEditor> (this)] (int k) { if (k > 0 && safe != nullptr) pick (k - 1); });
}

const MeterProEditor::Hit* MeterProEditor::hitAt (juce::Point<float> p) const
{
    for (auto& h : hits)
        if (h.type == Hit::number && h.area.contains (p)) return &h;
    for (auto& h : hits)
        if ((h.type == Hit::slider ? h.area.expanded (5, 2) : h.area).contains (p) && (h.type == Hit::slider || h.action != nullptr)) return &h;
    return nullptr;
}

juce::Point<int> MeterProEditor::centreOf (const String& what)
{
    layout();
    for (auto& h : hits) if (h.id == what || (h.text == what && what.isNotEmpty())) return (h.area.getCentre() * scale()).toInt();
    return { -1, -1 };
}

//==============================================================================
MeterProEditor::Rect MeterProEditor::dialImage (int m) const
{
    const float w = moduleW();
    if (dials() == 1)
    {
        const float iw = juce::jmin (w - 6.0f, 430.0f);
        return { left + (w - iw) * 0.5f, top, iw, iw * 0.548f };
    }
    const float iw = (w - 10.0f) * 0.5f;
    return { left + (float) m * (iw + 10.0f), top + (menuOpen ? 44.0f : 14.0f), iw, iw * 0.548f };
}

MeterProEditor::Rect MeterProEditor::dialWindow (int m) const
{
    const auto r = dialImage (m);
    const float k = r.getWidth() / 1000.0f;
    return { r.getX() + 44.4f * k, r.getY() + 39.1f * k, 910.4f * k, 467.9f * k };
}

void MeterProEditor::drawDial (juce::Graphics& g, int m) const
{
    const auto r = dialImage (m), w = dialWindow (m);
    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
    g.drawImage (dialsImage[m], r);

    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (w.toNearestInt());
    g.addTransform (juce::AffineTransform::scale (w.getWidth() / 1000.0f).translated (w.getX(), w.getY()));

    const float last = vuScale.angle (vuScale.major.back().value);
    const float redA = juce::jmin (last, std::isfinite (vuScale.red) ? vuScale.angle (vuScale.red) : last);
    auto isRed = [this] (float v) { return v > vuScale.red + 0.001f; };
    auto arc = [&g] (float from, float to, float rad, float thick, Colour c)
    {
        juce::Path p;
        p.addCentredArc (pivotX, pivotY, rad, rad, 0, juce::degreesToRadians (from), juce::degreesToRadians (to), true);
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (thick));
    };
    auto tick = [&g] (float a, float r1, float r2, float thick, Colour c) { g.setColour (c); g.drawLine ({ polar (a, r1), polar (a, r2) }, thick); };

    arc (-::Scale::maxAngle, redA, radius, 5.0f, ink);
    if (last > redA) arc (redA - 0.2f, last + 0.25f, radius + 8.0f, 21.0f, dialRed);

    for (auto v : vuScale.minor)
    {
        bool taken = false;
        for (auto& k : vuScale.major) taken = taken || std::abs (k.value - v) < 0.01f;
        if (! taken) tick (vuScale.angle (v), radius - 2, radius + 19, 2.8f, isRed (v) ? dialRed : ink);
    }
    for (auto& k : vuScale.major)
    {
        const float a = vuScale.angle (k.value);
        const auto c = isRed (k.value) ? dialRed : ink;
        const auto p = polar (a, radius + 60);
        tick (a, radius - 2, radius + 32, 6.0f, c);
        drawText (g, k.label, p.x, p.y, 36.0f, c, 0, a * 0.55f, 1.4f);
    }
    if (vuScale.voltage)
        for (int pc = 0; pc <= 100; pc += 10)
        {
            const float a = -48.0f + 96.0f * (float) pc / 100.0f / std::pow (10.0f, vuScale.hi / 20.0f), dot = pc % 20 == 0 ? 4.2f : 2.6f;
            g.setColour (ink);
            g.fillEllipse (Rect (2 * dot, 2 * dot).withCentre (polar (a, radius - 17)));
            if (pc % 20 == 0) { const auto q = polar (a, radius - 42); drawText (g, String (pc), q.x, q.y, 18.0f, ink, 0, a * 0.55f, 0.8f); }
        }
    if (vuScale.signs)
    {
        g.setColour (ink);     g.fillRect (80.0f, 100.0f, 26.0f, 4.5f);
        g.setColour (dialRed); g.fillRect (892.0f, 100.0f, 26.0f, 4.5f); g.fillRect (902.75f, 89.25f, 4.5f, 26.0f);
    }
    const String unit (vuScale.unit);
    drawText (g, unit, 500, 335, unit.length() < 4 ? 64.0f : 48.0f, ink, 0, 0, 1.6f);
    drawText (g, "PEAK", 905, 394, 22.0f, ink, 0, 0, 0.8f);
    drawText (g, "Nostalgic", 104, 468, 17.0f, ink.withAlpha (0.85f), 0, 0, 0.4f);
    if (dials() == 2) drawText (g, m == 0 ? "L" : "R", 905, 468, 22.0f, ink, 0, 0, 0.8f);
}

double MeterProEditor::freqAt (float x) const { return f1() * std::pow (f2() / f1(), (double) (x - left - plotX) / (double) (moduleW() - plotX)); }
float MeterProEditor::xFor (double f) const   { return left + plotX + (moduleW() - plotX) * (float) (std::log (f / f1()) / std::log (f2() / f1())); }

void MeterProEditor::drawPanel (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const Rect panel (486, 40, 230, 370);
    g.setColour (panelDark); g.fillRoundedRectangle (panel, 4);
    g.setColour (c.line);    g.drawRoundedRectangle (panel.reduced (0.5f), 4, 1);
    g.fillRect (487.0f, 46.0f + 22.0f * (numViews + 1) + 4.0f, 228.0f, 1.0f);

    for (auto& h : hits)
    {
        const auto mid = h.area.getCentre();
        if (h.id == "view")
        {
            if (h.on) { g.setColour (c.lit); g.fillRect (h.area); }
            drawText (g, h.text, h.area.getX() + 11, mid.y, 10, h.on ? night : panelInk, -1);
        }
        else if (h.id == "label") drawText (g, h.text, h.area.getX(), mid.y, 9, panelInk, -1);
        else if (h.id == "box")
        {
            g.setColour (Colour (0xff05080a)); g.fillRoundedRectangle (h.area, 3);
            g.setColour (Colour (0xff33506a)); g.drawRoundedRectangle (h.area.reduced (0.6f), 3, 1.2f);
            drawText (g, fitted (h.text, 9, h.area.getWidth() - 28), h.area.getX() + 7, mid.y, 9, h.on ? amber : panelInk.withAlpha (0.4f), -1);
            juce::Path p;
            const float ax = h.area.getRight() - 11;
            p.addTriangle (ax - 4, mid.y - 2.5f, ax + 4, mid.y - 2.5f, ax, mid.y + 3);
            g.setColour (panelInk.withAlpha (h.on ? 0.9f : 0.25f)); g.fillPath (p);
        }
        else if (h.id == "status")
        {
            g.setColour (h.on ? Colour (0xff4dff6e) : red); g.fillEllipse (h.area.getX() + 1, mid.y - 3.5f, 7, 7);
            drawText (g, fitted (h.text, 9, h.area.getWidth() - 16), h.area.getX() + 15, mid.y, 9, panelInk, -1);
        }
        else if (h.id == "title") drawText (g, h.text, h.area.getX(), mid.y, 9.5f, c.lit, -1);
        else if (h.id == "option")
        {
            if (h.on) { g.setColour (c.lit); g.fillRoundedRectangle (h.area, 3); }
            else { g.setColour (Colour (0xff33506a)); g.drawRoundedRectangle (h.area.reduced (0.7f), 3, 1.3f); }
            drawText (g, h.text, mid.x, mid.y, 9, h.on ? night : panelInk, 0);
        }
        else if (h.type == Hit::slider)
        {
            const float v = proc.state.getParameter (h.id)->getValue(), x = h.area.getX() + h.area.getWidth() * v;
            drawText (g, utf (controlName (h.id)), h.area.getX(), h.area.getY() - 7, 9.5f, panelInk, -1);
            const Rect track (h.area.getX(), h.area.getY() + 4, h.area.getWidth(), 9);
            cells (g, track, false, c.dim.brighter (0.12f));
            {
                juce::Graphics::ScopedSaveState save (g);
                g.reduceClipRegion (track.withWidth (track.getWidth() * v).getSmallestIntegerContainer());
                cells (g, track, false, c.lit);
            }
            g.setColour (c.core);
            g.fillRoundedRectangle (x - 2.5f, h.area.getY() + 1, 5, 15, 1);
        }
        else if (h.type == Hit::number && h.area.getX() > 486)
        {
            drawText (g, h.text, h.area.getRight(), mid.y - 0.5f, 9.5f, amber, 1);
            const float w = textWidth (h.text, 9.5f);
            g.setColour (amber.withAlpha (0.45f));
            for (float x = h.area.getRight() - w; x < h.area.getRight(); x += 4) g.fillRect (x, h.area.getBottom() - 1.0f, 2.0f, 0.8f);   // punteado: se puede escribir
        }
    }
}

// Todo lo que no se mueve
void MeterProEditor::drawStatic (juce::Graphics& g)
{
    const auto& c = tintOf (proc);
    const int v = view();
    const float w = moduleW(), right = left + w;

    drawText (g, "METER PRO", 722, 470, 12, proc.skin.load() == 0 ? Colour (0xffa9a8a4) : Colour (0xff1c1b19), 1);
    drawText (g, viewName (v), left, 24, 11, c.text, -1);

    for (auto& h : hits)
    {
        const auto mid = h.area.getCentre();
        if (h.area.getY() > 35) continue;
        if (h.id == "menu")
        {
            g.setColour (c.dark); g.fillRoundedRectangle (h.area, 3);
            drawText (g, h.text, h.area.getX() + 7, mid.y, 10, c.text, -1);
            juce::Path p;
            const float ax = h.area.getRight() - 12, ay = mid.y;
            if (menuOpen) p.addTriangle (ax - 5, ay + 3.5f, ax + 5, ay + 3.5f, ax, ay - 3.5f); else p.addTriangle (ax - 5, ay - 3.5f, ax + 5, ay - 3.5f, ax, ay + 3.5f);
            g.setColour (c.text); g.fillPath (p);
        }
        else if (h.id.startsWith ("cap"))
        {
            const int i = h.id[3] - 'A';
            const bool used = proc.captures[i].used();
            if (h.on) { g.setColour (captureInk[i]); g.fillRoundedRectangle (h.area, 3); }
            else { g.setColour (used ? captureInk[i] : c.line); g.drawRoundedRectangle (h.area.reduced (0.7f), 3, 1.4f); }
            drawText (g, h.text, mid.x, mid.y, 10, h.on ? night : (used ? captureInk[i] : c.text), 0);
        }
        else if (h.id == "clear")
        {
            g.setColour (c.line); g.drawRoundedRectangle (h.area.reduced (0.7f), 3, 1.4f);
            drawText (g, h.text, mid.x, mid.y, 9, c.text, 0);
        }
        else
        {
            const auto k = h.text == "FREEZE" ? amber : c.lit;
            g.setColour (k); g.drawRoundedRectangle (h.area.reduced (0.7f), 2, 1.4f);
            drawText (g, h.text, mid.x, mid.y, 9, k, 0);
        }
    }
    if (v == viewFFT) if (tagsEnd < 386.0f) drawText (g, "CAPTURE", 461, 24, 10, c.text, 1);

    switch (v)
    {
        case viewVU: for (int m = 0; m < dials(); ++m) drawDial (g, m); break;

        case viewGonio:
        {
            const float cx = left + w * 0.5f, cy = 175, r = 133;
            juce::Path big, inner;
            for (auto* p : { &big, &inner }) { const float q = p == &big ? r : r * 0.5f; p->startNewSubPath (cx, cy - q); p->lineTo (cx + q, cy); p->lineTo (cx, cy + q); p->lineTo (cx - q, cy); p->closeSubPath(); }
            g.setColour (c.line);
            g.strokePath (big, juce::PathStrokeType (1));
            g.drawLine (cx, cy - r, cx, cy + r, 0.8f); g.drawLine (cx - r, cy, cx + r, cy, 0.8f);
            g.setColour (c.line.withAlpha (0.55f));
            g.strokePath (inner, juce::PathStrokeType (1));
            const float dashes[] { 2, 4 };
            g.drawDashedLine ({ cx - r / 2, cy - r / 2, cx + r / 2, cy + r / 2 }, dashes, 2, 1); g.drawDashedLine ({ cx + r / 2, cy - r / 2, cx - r / 2, cy + r / 2 }, dashes, 2, 1);
            drawText (g, "L", cx - 76, cy - 76, 12, c.text, 0); drawText (g, "R", cx + 76, cy - 76, 12, c.text, 0);
            break;
        }

        case viewScope:
        {
            const bool two = proc.choice ("channel") == 2;
            g.setColour (c.dim.withAlpha (0.45f)); g.fillRect (left, top, w, moduleH);
            g.setColour (c.line.withAlpha (0.38f));
            for (int i = 1; i < 10; ++i) if (i != 5) g.fillRect (left + w * (float) i / 10.0f, top, 1.0f, moduleH);
            for (int i = 1; i < 8; ++i) g.fillRect (left, top + moduleH * (float) i / 8.0f, w, 1.0f);
            g.setColour (c.line);
            g.fillRect (left + w * 0.5f, top, 1.0f, moduleH); g.fillRect (left, top + moduleH * 0.5f, w, 1.0f);
            if (two) { g.fillRect (left, top + moduleH * 0.25f, w, 1.0f); g.fillRect (left, top + moduleH * 0.75f, w, 1.0f); }
            break;
        }

        case viewCorr:
        {
            static const char* marks[] { "+1", "+.5", "0", "-.5", "-1" };
            for (int i = 0; i < 5; ++i)
            {
                const float y = 64.0f + 50.0f * (float) i;
                drawText (g, marks[i], left + 32, y, 10, i > 2 ? red : c.text, 1);
                g.setColour (c.line.withAlpha (i == 2 ? 1.0f : 0.5f)); g.fillRect (left + 40, y, w - 40, 1.0f);
            }
            const int n = proc.bandCount();
            const float span = w - (menuOpen ? 52.0f : 56.0f), x0 = right - span, step = span / (float) n, cw = std::floor (step * (n == 4 ? 0.8f : (n == 10 ? 0.76f : 0.7f)));
            float f[3]; proc.crossovers (f);
            static const char* names[] { "LOW", "LO MID", "HI MID", "HIGH" };
            const String ranges[] { "20-" + hertz (f[0], false), hertz (f[0], false) + "-" + hertz (f[1], false), hertz (f[1], false) + "-" + hertz (f[2], false), hertz (f[2], false) + "-20k" };
            for (int i = 0; i < n; ++i)
            {
                const float x = x0 + (float) i * step + (step - cw) * 0.5f, mid = x + cw * 0.5f;
                cells (g, { x, 64, cw, 100 }, true, c.dim); cells (g, { x, 164, cw, 100 }, true, redOff);
                if (n == 4) { drawText (g, names[i], mid, 279, 11, c.text, 0); drawText (g, ranges[i], mid, 294, 9, c.text.withAlpha (0.8f), 0); }
                else if (n == 10 || i % 3 == 2) drawText (g, hertz (std::floor (bandNominal[(size_t) (n == 10 ? 2 + 3 * i : i)]), false), mid, 279, 9, c.text, 0);
            }
            break;
        }

        default:
        {
            const double range = topDb() - bottomDb();
            auto line = [&] (double db)
            {
                const float y = top + (float) (-db / range) * plotH;
                drawText (g, String (juce::roundToInt (db)), left + 32, juce::jlimit (top + 4, top + plotH - 2, y), 9, db > -6 ? red : c.text, 1);
                g.setColour (c.line.withAlpha (db > -1 ? 1.0f : 0.38f)); g.fillRect (left + plotX, y, w - plotX, 1.0f);
            };
            for (double db = 0; db > -range + range * 0.07; db -= 20) line (db);
            line (-range);

            // Cada decada lleva todas sus lineas; los numeros entran donde hay lugar
            std::vector<float> usedX;
            for (double m : { 1.0, 2.0, 5.0, 3.0, 7.0, 4.0, 6.0, 8.0, 9.0, 1.5, 2.5 })
                for (double p = 1; p < 100001; p *= 10)
                {
                    const double f = m * p;
                    if (f < f1() * 0.999 || f > f2() * 1.001) continue;
                    const float x = xFor (f);
                    if (m == std::floor (m)) { g.setColour (c.line.withAlpha (m == 1.0 ? 0.6f : 0.26f)); g.fillRect (juce::jmin (x, right - 1), top, 1.0f, plotH); }
                    const String t (hertz (f, false));
                    const float half = textWidth (t, 9) * 0.5f, tx = juce::jlimit (left + plotX + half - 2, right - half, x);
                    bool room = std::abs (tx - x) < 12;
                    for (size_t i = 0; i + 1 < usedX.size(); i += 2) room = room && std::abs (usedX[i] - tx) > usedX[i + 1] + half + 5;
                    if (! room) continue;
                    usedX.push_back (tx); usedX.push_back (half);
                    drawText (g, t, tx, top + plotH + 10, 9, c.text, 0);
                }

            const double nyquist = proc.ring.rate.load() * 0.5;
            const float nx = xFor (nyquist);
            if (nyquist < f2() * 1.001 && nyquist > f1())
            {
                g.setColour (red.withAlpha (0.07f)); g.fillRect (Rect::leftTopRightBottom (nx, top, right, top + plotH));
                g.setColour (red);
                const float dashes[] { 4, 3 }, lx = juce::jmin (nx, right - 1);
                g.drawDashedLine ({ lx, top, lx, top + plotH }, dashes, 2, 1.5f);
            }
            break;
        }
    }

    // Fase total y balance
    const float cx = menuOpen ? 256.0f : 378.0f, half = menuOpen ? 115.0f : 240.0f, end = menuOpen ? 472.0f : 716.0f;
    g.setColour (c.line.withAlpha (0.6f)); g.fillRect (34.0f, 320.0f, (menuOpen ? 474.0f : 722.0f) - 34.0f, 1.0f);
    drawText (g, "PHASE", left, 338, 11, c.text, -1);
    drawText (g, "-1", cx - half - 6, 338, 9, red, 1); drawText (g, "+1", cx + half + 5, 338, 9, c.text, -1);
    cells (g, { cx - half, 330, half, 16 }, false, redOff); cells (g, { cx, 330, half, 16 }, false, c.dim);
    drawText (g, "BALANCE", left, 362, 11, c.text, -1);
    for (int i = -4; i <= 4; ++i) if (! menuOpen || i % 2 == 0) drawText (g, String (std::abs (i) * 25), cx + half * (float) i / 4.0f, 362, 9, c.text, 0);
    drawText (g, "L", left, 391, 12, c.text, -1); drawText (g, "R", end, 391, 12, c.text, 1);
    cells (g, { cx - half, 378, half * 2, 24 }, false, c.dim);
    drawDigits (g, 57, 379, 22, "888", false); drawDigits (g, menuOpen ? 381.0f : 626.0f, 379, 22, "888", false);
    drawText (g, "%", 111, 396, 10, amber, -1); drawText (g, "%", menuOpen ? 435.0f : 680.0f, 396, 10, amber, -1);

    if (menuOpen) drawPanel (g);
}

void MeterProEditor::rebuild (float ps)
{
    const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * ps)), h = juce::jmax (1, juce::roundToInt ((float) getHeight() * ps));
    const bool moving = juce::Time::getMillisecondCounter() - resizedAt < 250;
    const int skin = juce::jlimit (0, 1, proc.skin.load());
    if (scaled.getWidth() != w || scaled.getHeight() != h || scaledSkin != skin || (draft && ! moving))
    {
        draft = moving;
        scaledSkin = skin;
        scaled = juce::Image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        juce::Graphics g (scaled);
        g.setImageResamplingQuality (moving ? juce::Graphics::lowResamplingQuality : juce::Graphics::highResamplingQuality);
        g.drawImage (skins[skin], juce::Rectangle<int> (w, h).toFloat());
    }
    vuScale = makeScale (proc.choice ("vumode"), proc.choice ("vurange"));
    layout();
    auto canvas = scaled.createCopy();
    {
        juce::Graphics g (canvas);
        g.addTransform (juce::AffineTransform::scale (ps * scale()));
        drawStatic (g);
    }
    cache = juce::NativeImageType().convert (canvas);
    cacheScale = ps;
    cacheKey = layoutKey();
}

void MeterProEditor::paint (juce::Graphics& g)
{
    const float ps = juce::jmax (0.1f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (cacheKey != layoutKey() || ! juce::approximatelyEqual (ps, cacheScale)) rebuild (ps);
    g.drawImageTransformed (cache, juce::AffineTransform::scale ((float) getWidth() / (float) cache.getWidth(), (float) getHeight() / (float) cache.getHeight()));

    g.addTransform (juce::AffineTransform::scale (scale()));
    switch (view())
    {
        case viewVU:    drawNeedles (g); break;
        case viewGonio: drawGonio (g); break;
        case viewScope: drawScope (g); break;
        case viewCorr:  drawCorrelator (g); break;
        default:        drawSpectrum (g); break;
    }
    drawStrips (g);
}

//==============================================================================
void MeterProEditor::drawStrips (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const float cx = menuOpen ? 256.0f : 378.0f, half = menuOpen ? 115.0f : 240.0f, end = menuOpen ? 472.0f : 716.0f;
    auto glow = [&g] (Rect r, Colour k) { for (float e : { 5.0f, 3.0f, 1.5f }) { g.setColour (k.withAlpha (0.07f)); g.fillRoundedRectangle (r.expanded (e), e); } };

    if (total > noSignal + 1)
    {
        const float len = (float) juce::jmax (1, juce::roundToInt (std::abs (total) * half / 5.0f)) * 5.0f;
        const Rect r (total < 0 ? cx - len : cx, 330, len, 16);
        glow (r, total < 0 ? red : c.lit);
        cells (g, r, false, total < 0 ? red : c.lit);
    }
    g.setColour (c.text); g.fillRect (cx - 0.75f, 327.0f, 1.5f, 22.0f);
    drawText (g, totalText, end, 338, 12, amber, 1);

    if (balance >= 0)
    {
        const float a = (float) juce::roundToInt (balance * half / 5.0f) * 5.0f, b = (float) juce::roundToInt ((1.0f - balance) * half / 5.0f) * 5.0f;
        const Rect r (cx - a, 378, a + b, 24);
        glow (r, c.lit);
        cells (g, r, false, c.lit);
    }
    drawDigits (g, 57, 379, 22, percentText[0], true);
    drawDigits (g, menuOpen ? 381.0f : 626.0f, 379, 22, percentText[1], true);
}

void MeterProEditor::drawNeedles (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    for (int m = 0; m < dials(); ++m)
    {
        const auto w = dialWindow (m), r = dialImage (m);
        {
            juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (w.toNearestInt());
            g.addTransform (juce::AffineTransform::scale (w.getWidth() / 1000.0f).translated (w.getX(), w.getY()));

            if (ledTicks[m] > 0)
            {
                const juce::Point<float> led (905, 345);
                auto disc = [&g, led] (float d, Colour in, Colour out) { g.setGradientFill ({ in, led, out, led.translated (d * 0.5f, 0), true }); g.fillEllipse (Rect (d, d).withCentre (led)); };
                disc (143, Colour (0xaaff3408), Colour (0x00ff3408));
                disc (36, Colour (0xffffb27a), Colour (0xfff01c04));
            }
            auto blade = [this, m] (float base, float tip, float from, float to)
            {
                juce::Path p;
                p.startNewSubPath (-base, -from); p.lineTo (-tip, -to); p.lineTo (tip, -to); p.lineTo (base, -from); p.closeSubPath();
                p.applyTransform (juce::AffineTransform::rotation (juce::degreesToRadians (angle[m])).translated (pivotX, pivotY));
                return p;
            };
            for (int i = 4; i >= 1; --i)
            {
                auto s = blade (2.0f + 1.8f * (float) i, 1.0f + 1.8f * (float) i, 128, 464);
                s.applyTransform (juce::AffineTransform::translation (17, 15));
                g.setColour (Colour (0xff3a1502).withAlpha (0.055f)); g.fillPath (s);
            }
            g.setColour (Colour (0xff1a0c05)); g.fillPath (blade (3.6f, 1.5f, 111, 466));
        }
        const float y = r.getBottom() + 18, mid = r.getCentreX();
        drawText (g, vuText[m], mid - 8, y, 17, amber, 1);
        drawText (g, "PEAK", mid + 14, y, 9, c.text, -1);
        drawText (g, vuPeak[m], mid + 52, y, 12, amber, -1);
    }
}

void MeterProEditor::drawGonio (juce::Graphics& g) const
{
    if (phosphor.isValid()) g.drawImage (phosphor, Rect (270, 270).withCentre ({ left + moduleW() * 0.5f, 175 }));
}

double MeterProEditor::findTrigger (double end, double span) const
{
    // Busca hacia atras el ultimo cruce hacia arriba, sobre la señal suavizada, para que la onda quede quieta
    const auto& r = source();
    const double fs = r.rate.load();
    const int channel = proc.choice ("channel"), kind = channel == 2 ? Ring::mid : (channel < 2 ? channel : channel - 1);
    const auto last = (std::int64_t) (end - span), first = last - (std::int64_t) (fs * 0.12), warm = first - (std::int64_t) (fs * 0.01);
    const float level = proc.value ("trig") * 0.01f, a = (float) (1.0 - std::exp (-6.2832 * 500.0 / fs));
    float y1 = 0, y2 = 0, before = 0;
    std::int64_t found = -1;
    double part = 0;
    for (auto i = warm; i < last; ++i)
    {
        y1 += (r.get (kind, i) - y1) * a;
        y2 += (y1 - y2) * a;
        if (i > first && before <= level && y2 > level) { found = i; part = (double) ((level - before) / juce::jmax (1.0e-9f, y2 - before)); }
        before = y2;
    }
    return found < 0 ? end - span : (double) found - 1.0 + part;
}

void MeterProEditor::drawWave (juce::Graphics& g, int kind, double start, double per, Rect lane, float mid, float size, Colour c) const
{
    const auto& r = source();
    juce::Graphics::ScopedSaveState save (g);
    g.reduceClipRegion (lane.toNearestInt());
    auto y = [&] (float v) { return juce::jlimit (lane.getY() - 20, lane.getBottom() + 20, mid - v * size); };
    juce::Path p;

    if (per < 4.0)   // de cerca: la onda, muestra por muestra
    {
        const auto a = (std::int64_t) std::floor (start), b = (std::int64_t) std::ceil (start + per * lane.getWidth()) + 1;
        p.preallocateSpace ((int) (b - a) * 3 + 8);
        for (auto i = a; i <= b; ++i)
        {
            const float x = lane.getX() + (float) (((double) i - start) / per);
            if (i == a) p.startNewSubPath (x, y (r.get (kind, i))); else p.lineTo (x, y (r.get (kind, i)));
        }
        g.setColour (c.withAlpha (0.15f)); g.strokePath (p, juce::PathStrokeType (6, juce::PathStrokeType::curved));
        g.setColour (c);                   g.strokePath (p, juce::PathStrokeType (1.7f, juce::PathStrokeType::curved));
        return;
    }

    // De lejos: minimo y maximo de cada columna. Las columnas quedan fijas al audio para que no titilen
    const double step = per * 0.5;
    const auto first = (std::int64_t) std::floor (start / step);
    const int n = (int) (lane.getWidth() * 2) + 2;
    std::vector<juce::Point<float>> down;
    down.reserve ((size_t) n);
    p.preallocateSpace (n * 6 + 8);
    float lastLo = 0, lastHi = 0;
    for (int k = 0; k < n; ++k)
    {
        const double from = (double) (first + k) * step, to = from + step;
        float lo = 1.0e9f, hi = -1.0e9f;
        if (step >= 3 * Ring::block)
            for (auto i = (std::int64_t) from / Ring::block; i <= (std::int64_t) to / Ring::block; ++i)
            {
                const auto q = (size_t) (i & (Ring::blocks - 1));
                lo = juce::jmin (lo, r.low[kind][q]); hi = juce::jmax (hi, r.high[kind][q]);
            }
        else
            for (auto i = (std::int64_t) from; i <= (std::int64_t) to; ++i) { const float v = r.get (kind, i); lo = juce::jmin (lo, v); hi = juce::jmax (hi, v); }
        if (k > 0) { lo = juce::jmin (lo, lastHi); hi = juce::jmax (hi, lastLo); }   // sin huecos entre columnas
        lastLo = lo; lastHi = hi;
        const float x = lane.getX() + (float) ((from - start) / per);
        if (k == 0) p.startNewSubPath (x, y (hi) - 0.75f); else p.lineTo (x, y (hi) - 0.75f);
        down.push_back ({ x, y (lo) + 0.75f });
    }
    for (size_t i = down.size(); i-- > 0;) p.lineTo (down[i]);
    p.closeSubPath();
    g.setColour (c.withAlpha (0.12f)); g.strokePath (p, juce::PathStrokeType (3.5f, juce::PathStrokeType::beveled));
    g.setColour (c);                   g.fillPath (p);
}

void MeterProEditor::drawScope (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const auto& r = source();
    const double fs = r.rate.load(), span = juce::jmin (proc.value ("zh") * 0.01 * fs, (double) Ring::size - fs * 0.1 - 4096.0);   // 10 divisiones
    const auto end = (double) r.pos.load (std::memory_order_acquire);
    const float w = moduleW(), gain = proc.value ("zv"), level = proc.value ("trig") * 0.01f;
    const double per = span / w;
    const bool close = span < fs * 0.15;
    const double start = close ? findTrigger (end, span) : end - span;
    const int channel = proc.choice ("channel");
    const float shift = proc.value ("pos") * 0.01f;

    if (channel == 2)
    {
        const float h = moduleH * 0.5f;
        for (int i = 0; i < 2; ++i)
        {
            const Rect lane (left, top + h * (float) i + (i == 1 ? 1.0f : 0.0f), w, h - 1);
            drawWave (g, i, start, per, lane, top + h * ((float) i + 0.5f) - shift * h * 0.5f, 62 * gain, i == 0 ? c.lit : c.second);
            drawText (g, i == 0 ? "L" : "R", left + 6, lane.getY() + 12, 11, night, -1, 0, 3);
            drawText (g, i == 0 ? "L" : "R", left + 6, lane.getY() + 12, 11, c.text, -1);
        }
        if (close) { juce::Path p; const float y = top + h * 0.5f - shift * h * 0.5f - level * 62 * gain; if (y > top && y < top + h) { p.addTriangle (left, y, left + 9, y - 5, left + 9, y + 5); g.setColour (amber); g.fillPath (p); } }
        return;
    }
    const int kind = channel < 2 ? channel : channel - 1;
    const float mid = top + moduleH * 0.5f - shift * moduleH * 0.5f;
    drawWave (g, kind, start, per, { left, top, w, moduleH }, mid, 126 * gain, channel == 1 ? c.second : c.lit);
    drawText (g, channelName (channel), left + 6, top + 12, 11, c.text, -1);
    if (close) { juce::Path p; const float y = mid - level * 126 * gain; if (y > top && y < top + moduleH) { p.addTriangle (left, y, left + 9, y - 5, left + 9, y + 5); g.setColour (amber); g.fillPath (p); } }
}

void MeterProEditor::drawCorrelator (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const int n = proc.bandCount();
    const float w = moduleW(), span = w - (menuOpen ? 52.0f : 56.0f), x0 = left + w - span, step = span / (float) n, cw = std::floor (step * (n == 4 ? 0.8f : (n == 10 ? 0.76f : 0.7f)));
    for (int i = 0; i < n; ++i)
    {
        const float x = x0 + (float) i * step + (step - cw) * 0.5f, v = bandValue[(size_t) i];
        if (v > noSignal + 1)
        {
            const float h = (float) juce::jmax (1, juce::roundToInt (std::abs (v) * 20.0f)) * 5.0f;
            const Rect r (x, v < 0 ? 164.0f : 164.0f - h, cw, h);
            const auto k = v < 0 ? red : c.lit;
            for (float e : { 4.0f, 2.0f }) { g.setColour (k.withAlpha (0.09f)); g.fillRoundedRectangle (r.expanded (e), e); }
            cells (g, r, true, k);
        }
        if (n != 31) drawText (g, bandText[(size_t) i], x + cw * 0.5f, 48, n == 4 ? (menuOpen ? 11.0f : 12.0f) : 9.0f, amber, 0);
    }
}

juce::Path MeterProEditor::spectrumPath (const float* db, int highCount, double highBin, double deepBin, double nyquist) const
{
    juce::Path p;
    const float w = moduleW() - plotX, x0 = left + plotX;
    const double lo = f1(), ratio = std::log (f2() / lo), range = topDb() - bottomDb(), tilt = proc.value ("tilt");
    const float stepX = juce::jlimit (0.4f, 1.0f, 1.0f / scale());
    bool first = true;
    p.preallocateSpace ((int) (w / stepX) * 3 + 16);
    for (float x = 0; x <= w; x += stepX)
    {
        const double f = lo * std::exp (ratio * x / w);
        if (f > nyquist) break;
        const double v = readSpectrum (db, highCount, highBin, deepBin, lo * std::exp (ratio * (x - stepX * 0.5) / w), f, lo * std::exp (ratio * (x + stepX * 0.5) / w)) + tilt * std::log2 (f / 1000.0);
        const float y = top + (float) juce::jlimit (-0.06, 1.05, (topDb() - v) / range) * plotH;
        if (first) p.startNewSubPath (x0 + x, y); else p.lineTo (x0 + x, y);
        first = false;
    }
    return p;
}

void MeterProEditor::drawSpectrum (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const float w = moduleW(), right = left + w;
    const double nyquist = proc.ring.rate.load() * 0.5;
    const Rect plot (left + plotX, top, w - plotX, plotH);
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (plot.toNearestInt());
        if (! current.empty())
        {
            const auto line = spectrumPath (current.data(), spectrumHigh, spectrumHighBin, spectrumDeepBin, nyquist);
            if (! line.isEmpty())
            {
                auto area = line;
                area.lineTo (line.getCurrentPosition().x, plot.getBottom() + 10); area.lineTo (plot.getX(), plot.getBottom() + 10); area.closeSubPath();
                g.setColour (c.lit.withAlpha (0.20f)); g.fillPath (area);
                if (proc.choice ("peaks") == 1) { g.setColour (c.second.withAlpha (0.9f)); g.strokePath (spectrumPath (peak.data(), spectrumHigh, spectrumHighBin, spectrumDeepBin, nyquist), juce::PathStrokeType (1.1f)); }
                g.setColour (c.lit.withAlpha (0.14f)); g.strokePath (line, juce::PathStrokeType (5));
                g.setColour (c.lit);                   g.strokePath (line, juce::PathStrokeType (1.6f));
            }
        }
        for (int i = 0; i < 4; ++i)
        {
            const auto& q = proc.captures[i];
            if (! q.used() || ! q.visible) continue;
            g.setColour (captureInk[i]);
            g.strokePath (spectrumPath (q.db.data(), q.highCount, q.highBin, q.deepBin, juce::jmin (96000.0, (q.highCount - 1) * q.highBin)), juce::PathStrokeType (1.7f));
        }
    }

    // Lectura bajo el mouse
    if (plot.contains (mouse) && ! current.empty())
    {
        const double f = freqAt (mouse.x), db = topDb() - (topDb() - bottomDb()) * (mouse.y - top) / plotH;
        g.setColour (c.text.withAlpha (0.5f));
        g.fillRect (mouse.x, plot.getY(), 1.0f, plot.getHeight()); g.fillRect (plot.getX(), mouse.y, plot.getWidth(), 1.0f);
        const String t = hertz (f, true) + "   " + String (db, 1) + " dB";
        const float tw = textWidth (t, 10) + 14, tx = juce::jlimit (plot.getX() + 2, right - tw - 2, mouse.x + 8), ty = mouse.y > plot.getY() + 46 ? mouse.y - 22 : mouse.y + 6;
        g.setColour (panelDark.withAlpha (0.92f)); g.fillRoundedRectangle (tx, ty, tw, 17, 3);
        drawText (g, t, tx + 7, ty + 8.5f, 10, amber, -1);
    }
    else
    {
        const float nx = xFor (nyquist);
        const String t = "NYQUIST " + trim (nyquist / 1000.0, 2) + " kHz";
        const float x = juce::jlimit (plot.getX() + textWidth (t, 9) + 6, right - 6, nx - 5);
        drawText (g, t, x, top + 9, 9, night, 1, 0, 3); drawText (g, t, x, top + 9, 9, red, 1);
    }
}

//==============================================================================
void MeterProEditor::updateNeedles (bool idle)
{
    const auto fresh = makeScale (proc.choice ("vumode"), proc.choice ("vurange"));
    const bool changed = fresh.name != vuScale.name || fresh.unit != vuScale.unit;
    if (changed) vuScale = fresh;
    const bool one = dials() == 1;
    for (int m = 0; m < 2; ++m)
    {
        float v = one ? juce::jmax (proc.reading (0), proc.reading (1)) : proc.reading (m);
        if (idle) v = -140;
        const float target = vuScale.angle (v);
        angle[m] = changed ? target : angle[m] + (target - angle[m]) * (idle ? 0.10f : 0.65f);
        bool hit = proc.meters[m].peakFlag.exchange (false);
        if (one && m == 0) hit = proc.meters[1].peakFlag.exchange (false) || hit;
        ledTicks[m] = hit ? 60 : juce::jmax (0, ledTicks[m] - 1);
        if (numberTicks == 0)
        {
            const float p = gainToDb (one ? juce::jmax (proc.meters[0].maxPeak.load(), proc.meters[1].maxPeak.load()) : proc.meters[m].maxPeak.load());
            vuText[m] = v < (proc.choice ("vumode") == modeSPL ? 20.0f : -90.0f) ? String ("---") : (proc.choice ("vumode") == modeSPL ? String (v, 1) : signedNumber (v, 1));
            vuPeak[m] = p < -99 ? String ("---") : signedNumber (p, 1);
        }
    }
}

// Fosforo: cada cuadro se apaga un poco y se dibuja encima el audio nuevo
void MeterProEditor::updateGonio (float dt, bool idle)
{
    const int side = juce::jlimit (64, 1600, juce::roundToInt (270.0f * scale() * juce::jmax (1.0f, cacheScale)));
    if (phosphor.getWidth() != side) phosphor = juce::Image (juce::Image::ARGB, side, side, true, juce::SoftwareImageType());

    const float persist = proc.value ("persist") * 0.01f;
    const float keep = persist <= 0.001f ? 0.0f : std::exp (-dt / (0.015f + 1.2f * persist * persist * persist));
    if (keep <= 0) phosphor.clear (phosphor.getBounds());
    else
    {
        juce::Image::BitmapData d (phosphor, juce::Image::BitmapData::readWrite);
        const int k = juce::jmin (255, (int) (keep * 256.0f));   // con 255 siempre baja algo: no quedan manchas
        for (int y = 0; y < side; ++y)
        {
            auto* p = d.getLinePointer (y);
            for (int i = 0; i < side * d.pixelStride; ++i) p[i] = (juce::uint8) (p[i] * k >> 8);
        }
    }
    if (idle) return;

    const auto& r = proc.ring;
    const auto end = r.pos.load (std::memory_order_acquire);
    const double fs = r.rate.load();
    const auto least = (std::int64_t) (fs * (persist <= 0.001f ? 0.03 : 0.004));
    auto from = juce::jmax (gonioPos, end - (std::int64_t) (fs * 0.05));
    if (end - from < least) from = end - least;
    gonioPos = end;
    const int hop = juce::jmax (1, (int) std::ceil ((double) (end - from) / 1400.0));

    juce::Graphics g (phosphor);
    const float mid = (float) side * 0.5f, unit = (float) side / 270.0f * 133.0f;
    g.setColour (tintOf (proc).lit);
    auto point = [&] (std::int64_t i)
    {
        const float l = r.get (Ring::left, i), rr = r.get (Ring::right, i);
        return juce::Point<float> (mid - 0.5f * (l - rr) * unit, mid - 0.5f * (l + rr) * unit);
    };
    if (proc.choice ("dots") == 1)
    {
        const float s = juce::jmax (1.0f, (float) side / 270.0f * 1.1f);
        juce::RectangleList<float> dots;
        for (auto i = from; i < end; i += hop) dots.addWithoutMerging (Rect (s, s).withCentre (point (i)));
        g.fillRectList (dots);
    }
    else
    {
        juce::Path p;
        p.preallocateSpace ((int) ((end - from) / hop) * 3 + 8);
        p.startNewSubPath (point (from));
        for (auto i = from + hop; i < end; i += hop) p.lineTo (point (i));
        g.strokePath (p, juce::PathStrokeType ((float) side / 270.0f * 1.0f));
    }
}

void MeterProEditor::updateSpectrum (float dt, bool idle)
{
    spectrumWait += dt;
    if (spectrumWait < 0.030f) return;
    const float step = juce::jmin (0.2f, spectrumWait);
    spectrumWait = 0;

    const int channel = proc.choice ("fchannel");
    spectrum.compute (proc.ring, channel, proc.choice ("block"));
    const size_t n = spectrum.power.size();
    if (current.size() != n || channel != spectrumChannel || ! juce::approximatelyEqual (spectrumHighBin, spectrum.highBin) || ! juce::approximatelyEqual (spectrumDeepBin, spectrum.deepBin))
    {
        current.assign (n, -320.0f);
        peak.assign (n, -320.0f);
        recent.assign (30, {});
        recentAt = recentUsed = 0;
        recentWait = 1.0f;
        spectrumChannel = channel;
        spectrumHigh = spectrum.highCount;
        spectrumHighBin = spectrum.highBin;
        spectrumDeepBin = spectrum.deepBin;
    }

    const float rise = 1.0f - std::exp (-step / 0.055f), fall = 29.0f * step, peakFall = 4.0f * step;
    for (size_t i = 0; i < n; ++i)
    {
        const float v = idle ? -320.0f : (float) (10.0 * std::log10 (spectrum.power[i] + 1.0e-32));
        auto& now = current[i];
        now = v > now ? (now < -300 ? v : now + (v - now) * rise) : juce::jmax (v, now - fall);
        peak[i] = juce::jmax (now, peak[i] - peakFall);
    }
    recentWait += step;
    if (! idle && recentWait >= 0.1f)
    {
        recentWait = 0;
        auto& m = recent[recentAt].power;
        m.resize (n);
        for (size_t i = 0; i < n; ++i) m[i] = (float) spectrum.power[i];
        recentAt = (recentAt + 1) % recent.size();
        recentUsed = juce::jmin (recent.size(), recentUsed + 1);
    }
}

void MeterProEditor::capture (int slot)
{
    if (recentUsed == 0 || slot < 0 || slot > 3) return;
    Capture c;
    c.db.assign (current.size(), 0.0f);
    std::vector<double> sum (current.size(), 0.0);
    for (size_t k = 0; k < recentUsed; ++k) for (size_t i = 0; i < sum.size(); ++i) sum[i] += recent[k].power[i];
    for (size_t i = 0; i < sum.size(); ++i) c.db[i] = (float) (10.0 * std::log10 (sum[i] / (double) recentUsed + 1.0e-32));
    c.highCount = spectrumHigh; c.highBin = spectrumHighBin; c.deepBin = spectrumDeepBin; c.visible = true;
    {
        const juce::ScopedLock sl (proc.captureLock);
        proc.captures[slot] = std::move (c);
    }
    proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
}

void MeterProEditor::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();
    const float dt = lastTick == 0 ? 0.016f : juce::jlimit (0.0f, 0.2f, (float) (now - lastTick) * 0.001f);
    lastTick = now;

    if (std::abs ((float) getWidth() / (float) juce::jmax (1, getHeight()) - designW / designH) < 0.05f) misfitTicks = 0;
    else if (++misfitTicks == 15 || misfitTicks == 60) applySize();      // insiste si el host quedo con otra proporcion

    const auto blocks = proc.blocks.load();
    idleTicks = blocks == lastBlocks ? idleTicks + 1 : 0;
    lastBlocks = blocks;
    const bool idle = idleTicks > 15, hold = proc.choice ("freeze") == 1;

    if (hold && frozen == nullptr) { frozen = std::make_unique<Ring>(); frozen->copyFrom (proc.ring); }
    else if (! hold && frozen != nullptr) { frozen.reset(); gonioPos = proc.ring.pos.load(); }

    if (! hold)
    {
        updateNeedles (idle);
        if (view() == viewGonio) updateGonio (dt, idle);
        if (view() == viewFFT) updateSpectrum (dt, idle);

        total = idle ? noSignal : proc.phase.total.load();
        balance = idle ? -1.0f : proc.phase.balance.load();
        const int n = proc.bandCount();
        for (int i = 0; i < n; ++i) bandValue[(size_t) i] = idle ? noSignal : proc.phase.band[(size_t) i].load();
        if (numberTicks == 0)
        {
            totalText = total < noSignal + 1 ? String ("---") : signedNumber (total, 2);
            const int l = juce::roundToInt (balance * 100.0f);
            percentText[0] = balance < 0 ? String ("   ") : String (l).paddedLeft (' ', 3);
            percentText[1] = balance < 0 ? String ("   ") : String (100 - l).paddedLeft (' ', 3);
            for (int i = 0; i < n; ++i) bandText[(size_t) i] = bandValue[(size_t) i] < noSignal + 1 ? String ("---") : signedNumber (bandValue[(size_t) i], 2);
        }
        numberTicks = (numberTicks + 1) % 7;      // los numeros se leen mejor si no cambian todo el tiempo
    }
    repaint();
}

//==============================================================================
void MeterProEditor::mouseDown (const juce::MouseEvent& e)
{
    if (field.isVisible()) endEdit (true);
    layout();
    const auto* found = hitAt (toDesign (e.position));
    if (found == nullptr) return;
    const Hit h = *found;                         // la accion puede rearmar la lista

    if (e.mods.isPopupMenu())
    {
        if (h.id.startsWith ("cap")) { const juce::ScopedLock sl (proc.captureLock); proc.captures[h.id[3] - 'A'] = {}; }
        return;
    }
    if (h.type == Hit::number) { beginEdit (h); return; }
    if (h.type == Hit::slider)
    {
        dragging = h.id;
        dragArea = h.area;
        proc.state.getParameter (dragging)->beginChangeGesture();
        mouseDrag (e);
        return;
    }
    const auto old = proc.skin.load() * 10 + proc.tint.load();
    if (h.action != nullptr) h.action();
    if (old != proc.skin.load() * 10 + proc.tint.load()) proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
}

void MeterProEditor::mouseDrag (const juce::MouseEvent& e)
{
    mouse = toDesign (e.position);
    if (dragging.isEmpty()) return;
    auto* p = proc.state.getParameter (dragging);
    float v = juce::jlimit (0.0f, 1.0f, (mouse.x - dragArea.getX()) / dragArea.getWidth());
    if (dragging == "flo") v = juce::jmin (v, p->convertTo0to1 (juce::jmin (40000.0f, proc.value ("fhi") * 0.5f)));
    if (dragging == "fhi") v = juce::jmax (v, p->convertTo0to1 (proc.value ("flo") * 2.0f));
    if ((dragging == "pos" || dragging == "trig") && std::abs (v - 0.5f) < 0.012f) v = 0.5f;      // el centro es facil de encontrar
    p->setValueNotifyingHost (v);
}

void MeterProEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragging.isNotEmpty()) proc.state.getParameter (dragging)->endChangeGesture();
    dragging = {};
}

void MeterProEditor::mouseMove (const juce::MouseEvent& e)
{
    mouse = toDesign (e.position);
    const auto* h = hitAt (mouse);
    setMouseCursor (h == nullptr ? juce::MouseCursor::NormalCursor
                                 : (h->type == Hit::number ? juce::MouseCursor::IBeamCursor : (h->type == Hit::slider ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::PointingHandCursor)));
}

void MeterProEditor::mouseExit (const juce::MouseEvent&) { mouse = { -1, -1 }; }

void MeterProEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto* h = hitAt (toDesign (e.position));
    if (h == nullptr || h->type != Hit::slider) return;
    auto* p = proc.state.getParameter (h->id);
    setParam (h->id, p->convertFrom0to1 (p->getDefaultValue()));
}

void MeterProEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto at = toDesign (e.position);
    const float d = std::abs (w.deltaY) > std::abs (w.deltaX) ? w.deltaY : w.deltaX;    // con Shift, algunos equipos mandan la rueda de costado
    if (juce::approximatelyEqual (d, 0.0f)) return;
    String id;
    float amount = juce::jlimit (-0.05f, 0.05f, d * 0.08f);
    if (const auto* h = hitAt (at)) { if (h->type != Hit::button) id = h->id; }
    if (id.isEmpty() && view() == viewScope && Rect (left, top, moduleW(), moduleH).contains (at))
    {
        id = e.mods.isShiftDown() || e.mods.isCommandDown() ? "zv" : "zh";
        if (id == "zh") amount = -amount;                                               // hacia adelante acerca
    }
    if (id.isEmpty()) return;
    if (id == "block")                                                                      // va de a un tamano por vez
    {
        wheelRest += amount;
        if (std::abs (wheelRest) < 0.015f) return;
        amount = wheelRest > 0 ? 0.125f : -0.125f;
        wheelRest = 0;
    }
    auto* p = proc.state.getParameter (id);
    p->beginChangeGesture();
    p->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, p->getValue() + amount));
    p->endChangeGesture();
}

String MeterProEditor::getTooltip()
{
    const auto p = toDesign (getMouseXYRelative().toFloat());
    if (const auto* h = hitAt (p)) return h->tip;
    if (view() == viewScope && Rect (left, top, moduleW(), moduleH).contains (p)) return utf ("Rueda: zoom horizontal. Shift + rueda: zoom vertical");
    return {};
}
