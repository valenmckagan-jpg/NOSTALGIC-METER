#include "PluginEditor.h"
#include <BinaryData.h>

using juce::Colour; using juce::String;

namespace
{
    const Colour lit (0xff58c4ff), soft (0xffc4e4f8), amber (0xffffa22c), white (0xffffffff), red (0xffff5a45), night (0xff0b1116), line (0xff28546e), pit (0xff05080a), green (0xff4dff6e), grey (0xffaab6bd), alert (0xffff4a34);
    const Colour tint[] { Colour (0xff58c4ff), Colour (0xffb48cff), Colour (0xff4fd6c2) };
    String u (const char* s) { return String::fromUTF8 (s); }
    String signedDb (double v, const char* unit = " dB") { v = std::round (v * 10.0) / 10.0; if (std::abs (v) < 0.05) v = 0.0; return (v > 0 ? "+" : "") + String (v, 1) + unit; }
    double powerDb (double p) { return p > 1.0e-14 ? 10.0 * std::log10 (p) : -140.0; }
    const char* const ids[] { "mono", "comp", "width", "side", "harm", "attack", "clean" };
    enum { left, centre, right };
}

LowEndEditor::LowEndEditor (LowEndProcessor& p) : AudioProcessorEditor (p), proc (p),
    face (juce::Typeface::createSystemTypefaceFor (BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize))
{
    setLookAndFeel (&look);
    skins[0] = juce::ImageCache::getFromMemory (BinaryData::negro_jpg, BinaryData::negro_jpgSize);
    skins[1] = juce::ImageCache::getFromMemory (BinaryData::aluminio_jpg, BinaryData::aluminio_jpgSize);
    knob = juce::ImageCache::getFromMemory (BinaryData::perilla_png, BinaryData::perilla_pngSize);
    for (auto& c : curves) c.fill (-140.0f);
    setOpaque (true); setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (1120.0 / 753.0); setResizeLimits (672, 452, 2240, 1506);
    applySize(); seenLoads = proc.loads.load(); startTimerHz (30);
}

LowEndEditor::~LowEndEditor() { stopTimer(); editor.reset(); setLookAndFeel (nullptr); }

void LowEndEditor::applySize()
{
    float z = proc.zoom.load();
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())      // que siempre entre en la pantalla
        z = juce::jmin (z, (float) d->userArea.getWidth() * 0.95f / 1120.0f, (float) d->userArea.getHeight() * 0.86f / 753.0f);
    z = juce::jmax (0.6f, z);
    if (std::abs (z - scale()) > 0.01f) setSize (juce::roundToInt (1120.0f * z), juce::roundToInt (753.0f * z));
}

void LowEndEditor::text (const String& s, float x, float baseline, float size, Colour c, int align)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::Font (juce::FontOptions (face)).withPointHeight (size), s, x, baseline);
    if (align != left) ga.moveRangeOfGlyphs (0, -1, -width (s, size) * (align == right ? 1.0f : 0.5f), 0.0f);
    g->setColour (c); ga.draw (*g);
}

float LowEndEditor::width (const String& s, float size) const
{
    return juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (face)).withPointHeight (size), s);
}

void LowEndEditor::rounded (Rect r, float radius, Colour fill, Colour edge, float thickness)
{
    if (! fill.isTransparent()) { g->setColour (fill); g->fillRoundedRectangle (r, radius); }
    if (! edge.isTransparent()) { g->setColour (edge); g->drawRoundedRectangle (r.reduced (thickness * 0.5f), radius, thickness); }
}

void LowEndEditor::button (Rect r, const String& s, std::function<void()> f, const String& tip, float size, Colour ring)
{
    const bool over = r.contains (mouse);
    g->setGradientFill (juce::ColourGradient (Colour (over ? 0xff646a6e : 0xff54585c), 0, r.getY(), Colour (0xff2b2e31), 0, r.getBottom(), false));
    g->fillRoundedRectangle (r, 5.0f);
    rounded (r, 5.0f, {}, ring.isTransparent() ? Colour (0xff101112) : ring);
    text (s, r.getCentreX(), r.getCentreY() + size * 0.36f, size, Colour (0xffe8edf0), centre);
    hit (r, std::move (f), tip);
}

float LowEndEditor::field (float x, float baseline, const String& label, const String& value, std::function<void()> f, const String& tip, float size)
{
    text (label, x, baseline, size, soft);
    const float a = x + width (label, size) + 7.0f, w = width (value, size);
    text (value, a, baseline, size, amber);
    g->setColour (amber.withAlpha (0.6f)); const float dash[] { 3.0f, 2.5f }; g->drawDashedLine ({ a, baseline + 4.0f, a + w, baseline + 4.0f }, dash, 2);
    hit (Rect (x - 4.0f, baseline - 16.0f, a + w - x + 8.0f, 26.0f), std::move (f), tip);
    return a + w + 15.0f;
}

void LowEndEditor::menu (const juce::StringArray& o, int current, std::function<void (int)> f, Rect at)
{
    juce::PopupMenu m; m.setLookAndFeel (&look);
    for (int i = 0; i < o.size(); ++i) m.addItem (i + 1, o[i], true, i == current);
    juce::Component::SafePointer<LowEndEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal ((at * scale()).toNearestInt())), [safe, f] (int r) { if (safe != nullptr && r > 0) f (r - 1); });
}

void LowEndEditor::edit (Rect r, const String& value, std::function<void (String)> f)
{
    editor = std::make_unique<juce::TextEditor>();
    auto& t = *editor; const float s = scale();
    t.setColour (juce::TextEditor::backgroundColourId, pit); t.setColour (juce::TextEditor::textColourId, white); t.setColour (juce::TextEditor::outlineColourId, amber); t.setColour (juce::TextEditor::focusedOutlineColourId, amber);
    t.setColour (juce::TextEditor::highlightColourId, Colour (0xff1f6d9c)); t.setColour (juce::CaretComponent::caretColourId, white);
    t.setFont (juce::Font (juce::FontOptions (face)).withPointHeight (12.0f * s)); t.setJustification (juce::Justification::centredLeft);
    addAndMakeVisible (t); t.setBounds ((r * s).toNearestInt()); t.setText (value, false); t.selectAll(); t.grabKeyboardFocus();
    juce::Component::SafePointer<LowEndEditor> safe (this);
    auto close = [safe] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->editor.reset(); safe->repaint(); } }); };
    auto finish = [this, f, close, done = std::make_shared<bool> (false)] { if (*done || editor == nullptr) return; *done = true; f (editor->getText()); close(); };
    t.onReturnKey = finish; t.onFocusLost = finish; t.onEscapeKey = [this, close] { if (editor != nullptr) { editor->onFocusLost = nullptr; editor->onReturnKey = nullptr; } close(); };
}

double LowEndEditor::parseNumber (String s)
{
    s = s.trim().replaceCharacter (',', '.').toLowerCase();
    const auto digits = s.initialSectionContainingOnly ("+-0123456789. ").removeCharacters (" ");
    if (digits.isEmpty() || ! digits.containsAnyOf ("0123456789")) return std::nan ("");
    const auto unit = s.substring (s.indexOfAnyOf ("abcdefghijklmnopqrstuvwxyz") < 0 ? s.length() : s.indexOfAnyOf ("abcdefghijklmnopqrstuvwxyz"));
    return digits.getDoubleValue() * (unit.startsWith ("k") ? 1000.0 : 1.0);
}

void LowEndEditor::editNumber (Rect r, const String& value, std::function<void (double)> f)
{
    edit (r, value, [this, f, value] (String s) { if (s == value) return; const double v = parseNumber (s); if (std::isfinite (v)) f (v); repaint(); });
}

String LowEndEditor::hertz (double f)
{
    auto trim = [] (String s) { return s.containsChar ('.') ? s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".") : s; };
    if (f >= 9999.95 || (f >= 999.9 && std::abs (f / 100.0 - std::round (f / 100.0)) < 1.0e-6)) return trim (String (f / 1000.0, 2)) + " kHz";
    return trim (String (f, f < 100.0 ? 2 : 1)) + " Hz";
}


void LowEndEditor::resized() { editor.reset(); panelSkin = -1; if (getWidth() > 600) proc.zoom.store (juce::jlimit (0.6f, 2.0f, scale())); }

String LowEndEditor::bandName (int i) const { if (bandCount() == 1) return "LOW END"; return i == 0 ? "SUB" : (i == 1 ? "BAJO" : "CUERPO"); }

void LowEndEditor::setParam (const String& s, float v)
{
    if (auto* p = param (s)) { p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (v)); p->endChangeGesture(); }
}

void LowEndEditor::setBands (int n)
{
    const auto old = proc.crossover();
    if (n == 3 && old.edge[(size_t) old.bands] < 200.0) { setParam ("edge1", 50); setParam ("edge2", 110); setParam ("edge3", 250); }
    if (n == 2 && old.bands == 3) { setParam ("edge1", 60); setParam ("edge3", 150); }
    setParam ("bands", (float) n - 1.0f); selected = juce::jmin (selected, n - 1); proc.solo.store (0); repaint();
}

//======================================================================= análisis
void LowEndEditor::timerCallback()
{
    if (seenLoads != proc.loads.load()) { seenLoads = proc.loads.load(); applySize(); }
    selected = juce::jmin (selected, bandCount() - 1);
    if (++frame % 2 == 0) analyse();
    repaint();
}

void LowEndEditor::analyse()
{
    const double fs = proc.rate.load(); if (fs <= 0.0) return;
    const int view = proc.view.load(); if (view == 1) return;
    const int size = fs < 50000 ? 16384 : (fs < 100000 ? 32768 : 65536);
    if (size != fftSize || fs != fftRate)
    {
        fftSize = size; fftRate = fs; fft.prepare (size); window.resize ((size_t) size); work.resize ((size_t) size); power.resize ((size_t) size / 2 + 1); for (auto& s : sums) s.resize (power.size() + 1);
        double sum = 0.0; for (int i = 0; i < size; ++i) { window[(size_t) i] = 0.5 - 0.5 * std::cos (2.0 * kPi * i / size); sum += window[(size_t) i]; }
        fftScale = 4.0 / (sum * sum) / 1.5;      // la suma de los puntos de un tono da su potencia
        for (auto& c : curves) c.fill (-140.0f);
    }
    const auto at = proc.ringAt.load (std::memory_order_acquire);
    auto run = [&] (int a, int b, double ga, double gb, std::vector<double>& out)      // out: suma acumulada
    {
        for (int i = 0; i < size; ++i)
        {
            const auto k = (size_t) ((at - (juce::uint32) size + (juce::uint32) i) & (LowEndProcessor::ringSize - 1));
            double x = ga * proc.ring[a][k].load (std::memory_order_relaxed); if (gb != 0.0) x += gb * proc.ring[b][k].load (std::memory_order_relaxed);
            work[(size_t) i] = x * window[(size_t) i];
        }
        fft.power (work.data(), power.data()); out[0] = 0.0; for (size_t k = 0; k < power.size(); ++k) out[k + 1] = out[k] + power[k] * fftScale;
    };
    const double bin = fs / size;
    auto band = [&] (const std::vector<double>& s, double f0, double f1)      // potencia entre dos frecuencias, con fracciones de punto
    {
        auto value = [&] (double f) { const double p = juce::jlimit (0.0, (double) s.size() - 1.001, f / bin + 0.5); const auto i = (size_t) p; return s[i] + (p - (double) i) * (s[i + 1] - s[i]); };
        return value (f1) - value (f0);
    };

    if (view == 0)
    {
        const int source[4][2] { { LowEndProcessor::inL, LowEndProcessor::inR }, { LowEndProcessor::lowM, 0 }, { LowEndProcessor::lowS, 0 }, { LowEndProcessor::restM, 0 } };
        const double w = std::pow (2.0, 1.0 / 12.0);
        for (int c = 0; c < 4; ++c)
        {
            run (source[c][0], source[c][1], c ? 1.0 : 0.5, c ? 0.0 : 0.5, sums[0]);
            for (int i = 0; i < points; ++i)      // bandas de un sexto de octava
            {
                const double f = specF (104.0f + 4.0f * (float) i); const float d = f / w < fs * 0.5 ? (float) powerDb (band (sums[0], f / w, juce::jmin (f * w, fs * 0.5))) : -140.0f;
                auto& y = curves[(size_t) c][(size_t) i]; y = d > y ? y + 0.6f * (d - y) : juce::jmax (d, y + 0.16f * (d - y));
            }
        }
    }
    else
        for (int side = 0; side < 2; ++side)
        {
            const int a = side ? LowEndProcessor::outL : LowEndProcessor::inL;
            run (a, 0, 1, 0, sums[0]); run (a + 1, 0, 1, 0, sums[1]); run (a, a + 1, 1, 1, sums[2]);
            for (int i = 0; i < 128; ++i)
            {
                const double f = 20.0 * std::pow (25.0, i / 127.0), w = std::pow (2.0, 1.0 / 8.0);
                for (int k = 0; k < 3; ++k) { auto& v = cross[(size_t) side][(size_t) (3 * i + k)]; v += 0.12 * (band (sums[k], f / w, f * w) - v); }
                const double l = cross[(size_t) side][(size_t) (3 * i)], r = cross[(size_t) side][(size_t) (3 * i + 1)], m = cross[(size_t) side][(size_t) (3 * i + 2)];
                correlations[(size_t) side][(size_t) i] = l * r > 1.0e-22 ? (float) juce::jlimit (-1.0, 1.0, 0.5 * (m - l - r) / std::sqrt (l * r)) : 1.0f; if (side == 0) audible[(size_t) i] = l + r > 1.0e-9;
            }
        }
}

//======================================================================= dibujo
void LowEndEditor::paint (juce::Graphics& graphics)
{
    if (panelSkin != proc.skin.load())
    {
        panelSkin = proc.skin.load();
        const float px = juce::jmax (1.0f, (float) graphics.getInternalContext().getPhysicalPixelScaleFactor());
        panel = juce::Image (juce::Image::RGB, juce::roundToInt ((float) getWidth() * px), juce::roundToInt ((float) getHeight() * px), false);
        juce::Graphics p (panel); p.setImageResamplingQuality (juce::Graphics::highResamplingQuality); p.drawImage (skins[panelSkin], panel.getBounds().toFloat());
        const int k = juce::roundToInt (80.0f * scale() * px); knobScaled = knob.rescaled (k, k, juce::Graphics::highResamplingQuality);
    }
    graphics.drawImage (panel, getLocalBounds().toFloat());
    g = &graphics; hits.clear();
    graphics.addTransform (juce::AffineTransform::scale (scale()));
    text ("LOW END MASTER", 1072, 700, 15, panelSkin == 0 ? Colour (0xffa9a8a4) : Colour (0xff1c1b19), right);
    drawHeader();
    const int v = proc.view.load(); if (v == 0) drawSpectrum(); else if (v == 1) drawDefinition(); else drawStereo();
    drawListen(); drawModules(); drawMeters();
    g = nullptr;
}

void LowEndEditor::drawHeader()
{
    text ("LOW END", 62, 42, 14.5f, Colour (0xffe8f4fb));
    const char* names[] { "ESPECTRO", "DEFINICIÓN", "ESTÉREO" }; float x = 172;
    for (int i = 0; i < 3; ++i)
    {
        const auto n = u (names[i]); const bool on = proc.view.load() == i; const Rect r (x, 23, width (n, 12) + 22, 28); rounded (r, 4, on ? Colour (0xff142a38) : night, on ? lit : line);
        text (n, r.getCentreX(), 41.5f, 12, on ? lit : Colour (0xffa9c0ce), centre); hit (r, [this, i] { proc.view.store (i); repaint(); }); x = r.getRight() + 8;
    }
    x = juce::jmax (x + 16.0f, 562.0f);
    x = field (x, 41, "BANDAS", String (bandCount()), [this] { setBands (bandCount() % 3 + 1); }, u ("Cuántas bandas tiene el low end: 1, 2 o 3")) - 3;
    x = field (x, 41, "FASE", proc.crossover().linear ? "LINEAL" : u ("MÍNIMA"), [this] { toggle ("phase"); }, u ("LINEAL no altera la fase, con latencia. MÍNIMA no tiene latencia y conserva mejor el golpe")) - 3;
    const float px = x; field (x, 41, "PENDIENTE", String (proc.crossover().slope) + " dB/OCT", [this, px] { menu ({ "12 dB/OCT", "24 dB/OCT", "48 dB/OCT" }, juce::roundToInt (proc.value ("slope")), [this] (int i) { setParam ("slope", (float) i); }, { px, 24, 170, 26 }); }, u ("Qué tan abrupta es la separación entre bandas"), 10.6f);
    button ({ 984, 22, 74, 30 }, "MENU", [this] { mainMenu(); });
}

void LowEndEditor::drawSpectrum()
{
    const auto s = proc.crossover(); auto Y = [] (double d) { return 72.0f + (float) (-juce::jlimit (-60.0, 0.0, d)) * 244.0f / 60.0f; };
    for (int i = 0; i < s.bands; ++i) { const float a = specX (s.edge[(size_t) i]), b = specX (s.edge[(size_t) i + 1]); g->setColour (tint[i].withAlpha (i == selected ? 0.13f : 0.05f)); g->fillRect (Rect (a, 98, b - a, 218)); }
    for (int dec = 10; dec <= 10000; dec *= 10) for (int k = 1; k < 10; ++k) { const double f = dec * k; if (f < 20 || f > 20000) continue; const bool main = k == 1 || k == 2 || k == 5; g->setColour (line.withAlpha (main ? 0.7f : 0.28f)); g->fillRect (Rect (specX (f) - 0.5f, 72, 1, 244)); if (main) text (f >= 1000 ? String (juce::roundToInt (f / 1000)) + "k" : String (juce::roundToInt (f)), juce::jlimit (110.0f, 1044.0f, specX (f)), 333, 10.5f, soft, centre); }
    g->setColour (line.withAlpha (0.7f)); for (int d = 0; d >= -60; d -= 12) { g->fillRect (Rect (104, Y (d) - 0.5f, 948, 1)); } g->drawRect (Rect (104, 72, 948, 244), 1.0f);
    for (int d = 0; d >= -60; d -= 12) text (String (d), 97, Y (d) + 4, 10.5f, d ? soft : red, right);
    {
        juce::Graphics::ScopedSaveState keep (*g); g->reduceClipRegion (104, 72, 949, 244);
        auto curve = [&] (int c, Colour k, float thick, float fill, bool dashed)
        {
            juce::Path p; for (int i = 0; i < points; ++i) { const float x = 104.0f + 4.0f * (float) i, y = 72.0f + juce::jlimit (0.0f, 62.0f, -curves[(size_t) c][(size_t) i]) * 244.0f / 60.0f; if (i) p.lineTo (x, y); else p.startNewSubPath (x, y); }
            if (fill > 0) { auto a = p; a.lineTo (1052, 330); a.lineTo (104, 330); a.closeSubPath(); g->setColour (k.withAlpha (fill)); g->fillPath (a); }
            if (dashed) { const float dash[] { 4, 3 }; juce::Path q; juce::PathStrokeType (thick).createDashedStroke (q, p, dash, 2); p = q; g->setColour (k); g->fillPath (p); }
            else { g->setColour (k); g->strokePath (p, juce::PathStrokeType (thick, juce::PathStrokeType::curved)); }
        };
        curve (3, grey.withAlpha (0.75f), 1.3f, 0.07f, false); curve (2, amber, 1.8f, 0.16f, false); curve (1, lit, 2.0f, 0.16f, false); curve (0, white.withAlpha (0.55f), 1.0f, 0, true);
    }
    for (int i = 0; i < s.bands; ++i)
    {
        const float a = specX (s.edge[(size_t) i]), w = specX (s.edge[(size_t) i + 1]) - a; const Rect r (a, 74, w, 22); const bool on = i == selected;
        rounded (r, 0, on ? tint[i] : night, tint[i], 1.4f); auto name = bandName (i), full = name + "  " + String (juce::roundToInt (s.edge[(size_t) i])) + "-" + String (juce::roundToInt (s.edge[(size_t) i + 1])) + " Hz";
        const auto shown = width (full, 9.8f) < w - 6 ? full : (width (name, 9.8f) < w - 4 ? name : String()); text (shown, r.getCentreX(), 89, 9.8f, on ? night : tint[i], centre);
        hit (r, [this, i] { selected = i; repaint(); }, u ("Elegir esta banda: los módulos de abajo pasan a controlarla"));
    }
    if (specX (s.edge[(size_t) s.bands]) < 720) { rounded ({ 742, 78, 302, 22 }, 3, night.withAlpha (0.9f)); text ("MONO", 754, 93, 11, lit); text (u ("ESTÉREO"), 812, 93, 11, amber); text ("RESTO", 892, 93, 11, Colour (0xffc3ccd1)); text ("ORIGINAL", 958, 93, 11, white); }
    for (int i = 0; i <= s.bands; ++i)
    {
        const float x = specX (s.edge[(size_t) i]), y = 150.0f + (float) (i % 2) * 52.0f; g->setColour (white); g->fillRect (Rect (x - 0.9f, 74, 1.8f, 242));
        g->setColour (Colour (0xffefe4c8)); g->fillEllipse (Rect (18, 18).withCentre ({ x, y })); g->setColour (Colour (0xff101214)); g->drawEllipse (Rect (18, 18).withCentre ({ x, y }), 2);
        juce::Path a; for (float q : { -1.0f, 1.0f }) { a.startNewSubPath (x + q * 15, y - 5); a.lineTo (x + q * 20, y); a.lineTo (x + q * 15, y + 5); } g->setColour (white); g->strokePath (a, juce::PathStrokeType (2, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const Rect tag (juce::jmax (107.0f, x - 32), y + 14, 64, 19); const auto shown = i == 0 && s.open() ? String ("ABIERTO") : hertz (s.edge[(size_t) i]); rounded (tag, 3, night, white, 1); text (shown, tag.getCentreX(), y + 27.5f, i == 0 && s.open() ? 9.0f : 10.2f, white, centre);
        hit ({ x - 14, 98, 28, 218 }, nullptr, i == 0 ? u ("Desde dónde empieza el low end. En ABIERTO toma todo, desde 0 Hz") : u ("Arrastra para mover el corte"), {}, i);
        hit (tag, [this, i, tag, shown] { editNumber (tag.expanded (10, 2), shown, [this, i] (double v) { setParam (edgeParam (i), (float) juce::jlimit (20.0, 500.0, v)); }); }, "Clic para escribir la frecuencia", {}, -1);
    }
}

void LowEndEditor::drawDefinition()
{
    float top = 0.0f; for (int i = 0; i < LowEndProcessor::columns; ++i) top = juce::jmax (top, proc.before[(size_t) i].load(), proc.after[(size_t) i].load());
    const float want = top > 0.5f ? 1.0f : (top > 0.25f ? 0.5f : (top > 0.125f ? 0.25f : 0.125f)); if (want > waveTop || top < waveTop * 0.4f) waveTop = want;
    const int beats = proc.beats.load(), now = proc.column.load(); const int offsetDb = juce::roundToInt (20.0f * std::log10 (waveTop));
    g->setColour (line.withAlpha (0.7f)); for (float y : { 133.0f, 194.0f, 255.0f }) g->fillRect (Rect (104, y - 0.5f, 948, 1)); g->drawRect (Rect (104, 72, 948, 244), 1.0f);
    const int marks = beats > 0 ? juce::jmin (beats, 16) : 4; for (int i = 0; i < marks; ++i) { const float x = 104.0f + 948.0f * (float) i / (float) marks; if (i) g->fillRect (Rect (x - 0.5f, 72, 1, 244)); text (beats > 0 ? String (i + 1) : String (i * 0.5, 1) + " s", x + 4, 333, 10.5f, soft); g->setColour (line.withAlpha (0.7f)); }
    text (String (offsetDb), 97, 76, 10.5f, soft, right); text (String (offsetDb - 6), 97, 137, 10.5f, soft, right); text ("dB", 97, 198, 10.5f, soft, right); text (String (offsetDb - 6), 97, 259, 10.5f, soft, right); text (String (offsetDb), 97, 320, 10.5f, soft, right);
    {
        juce::Graphics::ScopedSaveState keep (*g); g->reduceClipRegion (104, 72, 949, 244);
        auto h = [&] (const std::array<std::atomic<float>, LowEndProcessor::columns>& a, int i) { return juce::jmin (122.0f, a[(size_t) i].load (std::memory_order_relaxed) / waveTop * 122.0f); };
        auto shape = [&] (const std::array<std::atomic<float>, LowEndProcessor::columns>& a, Colour c, float fill, float thick)
        {
            juce::Path p; for (int i = 0; i < LowEndProcessor::columns; ++i) { const float x = 104.0f + 2.0f * (float) i, y = 194.0f - h (a, i); if (i) p.lineTo (x, y); else p.startNewSubPath (x, y); } for (int i = LowEndProcessor::columns; i-- > 0;) p.lineTo (104.0f + 2.0f * (float) i, 194.0f + h (a, i)); p.closeSubPath();
            g->setColour (c.withAlpha (fill)); g->fillPath (p); g->setColour (c); g->strokePath (p, juce::PathStrokeType (thick));
        };
        shape (proc.before, white.withAlpha (0.55f), 0.22f, 1.0f); shape (proc.after, lit, 0.38f, 1.5f);
        juce::RectangleList<float> added; for (int i = 0; i < LowEndProcessor::columns; ++i) { const float a = h (proc.after, i), b = h (proc.withoutAttack, i); if (a > b + 0.7f) { const float x = 103.0f + 2.0f * (float) i; added.addWithoutMerging ({ x, 194 - a, 2, a - b }); added.addWithoutMerging ({ x, 194 + b, 2, a - b }); } }
        g->setColour (green.withAlpha (0.75f)); g->fillRectList (added);
        g->setColour (white.withAlpha (0.8f)); g->fillRect (Rect (104.0f + 2.0f * (float) now, 72, 1.2f, 244));
    }
    rounded ({ 686, 78, 358, 22 }, 3, night.withAlpha (0.9f)); text ("ANTES", 698, 93, 11, white); text (u ("DESPUÉS"), 766, 93, 11, lit); text ("ATAQUE AGREGADO", 852, 93, 11, green);
}

void LowEndEditor::drawStereo()
{
    rounded ({ 62, 70, 262, 262 }, 4, Colour (0xff070c10), line, 1); g->setColour (line.withAlpha (0.75f)); g->fillRect (Rect (192.5f, 74, 1, 254)); g->fillRect (Rect (66, 200.5f, 254, 1)); g->drawLine (103, 111, 283, 291, 1); g->drawLine (283, 111, 103, 291, 1);
    float top = 0.02f; for (int i = 0; i < LowEndProcessor::dots; ++i) top = juce::jmax (top, std::abs (proc.dotL[(size_t) i].load()), std::abs (proc.dotR[(size_t) i].load())); dotTop += (top > dotTop ? 1.0f : 0.05f) * (top - dotTop);
    if (! proc.lowSilent.load())
    {
        juce::Graphics::ScopedSaveState keep (*g); g->reduceClipRegion (64, 72, 258, 258); juce::Path p; const int at = proc.dotAt.load();
        for (int i = 0; i < LowEndProcessor::dots - 2; ++i) { const auto k = (size_t) ((at + 1 + i) % LowEndProcessor::dots); const float l = proc.dotL[k].load() / dotTop, r = proc.dotR[k].load() / dotTop; const float x = 193 + (r - l) * 58, y = 201 - (l + r) * 58; if (i) p.lineTo (x, y); else p.startNewSubPath (x, y); }
        g->setColour (lit.withAlpha (0.22f)); g->strokePath (p, juce::PathStrokeType (3.0f)); g->setColour (Colour (0xff9fdcff)); g->strokePath (p, juce::PathStrokeType (0.9f));
    }
    text ("M", 208, 86, 11, soft, centre); text ("L", 90, 104, 11, soft, centre); text ("R", 296, 104, 11, soft, centre);
    const float c = proc.correlation.load(); text (proc.lowSilent.load() ? String ("---") : (c >= 0 ? "+" : "") + String (c, 2), 312, 324, 11, c > 0.5f ? green : (c > 0 ? amber : red), right);

    auto X = [] (double f) { return 392.0f + 660.0f * (float) (std::log (f / 20.0) / std::log (25.0)); }; auto Y = [] (float v) { return 194.0f - v * 122.0f; };
    g->setColour (red.withAlpha (0.07f)); g->fillRect (Rect (392, 194, 660, 122)); g->setColour (line.withAlpha (0.7f));
    for (float v : { 1.0f, 0.5f, 0.0f, -0.5f, -1.0f }) g->fillRect (Rect (392, Y (v) - 0.5f, 660, 1)); for (int f : { 20, 50, 100, 200, 500 }) g->fillRect (Rect (X (f) - 0.5f, 72, 1, 244));
    const char* labels[] { "+1", "+0.5", "0", "-0.5", "-1" }; for (int i = 0; i < 5; ++i) text (labels[i], 385, Y (1.0f - 0.5f * (float) i) + 4, 10.5f, i == 4 ? red : soft, right); for (int f : { 20, 50, 100, 200, 500 }) text (f == 500 ? String ("500 Hz") : String (f), juce::jlimit (400.0f, 1026.0f, X (f)), 333, 10.5f, soft, centre);
    const auto s = proc.crossover(); for (int i = 0; i <= s.bands; ++i) { g->setColour (white.withAlpha (0.85f)); g->fillRect (Rect (X (s.edge[(size_t) i]) - 0.7f, 72, 1.4f, 244)); if (i < s.bands) text (bandName (i), 0.5f * (X (s.edge[(size_t) i]) + X (s.edge[(size_t) i + 1])), 282, 10.5f, tint[i], centre); }
    for (int side = 0; side < 2; ++side)
    {
        juce::Path p; bool open = false; for (int i = 0; i < 128; ++i) { if (! audible[(size_t) i]) { open = false; continue; } const float x = 392.0f + 660.0f * (float) i / 127.0f, y = Y (juce::jlimit (-1.0f, 1.0f, correlations[(size_t) side][(size_t) i])); if (open) p.lineTo (x, y); else { p.startNewSubPath (x, y); open = true; } }
        if (side == 0) { const float dash[] { 4, 3 }; juce::Path q; juce::PathStrokeType (1.2f).createDashedStroke (q, p, dash, 2); g->setColour (white.withAlpha (0.65f)); g->fillPath (q); } else { g->setColour (lit); g->strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved)); }
    }
    text (u ("CORRELACIÓN"), 404, 306, 11, white); text ("ANTES", 900, 306, 11, white); text (u ("DESPUÉS"), 962, 306, 11, lit);
}

void LowEndEditor::drawListen()
{
    text ("ESCUCHAR", 62, 364, 11, soft); float x = 62 + width ("ESCUCHAR", 11) + 11; const int n = bandCount(), now = proc.solo.load();
    auto put = [&] (const String& s, int id, Colour c, const char* tip) { const bool on = now == id; const Rect r (x, 345, width (s, n > 2 ? 10.0f : 11.0f) + (n > 2 ? 13.0f : 17.0f), 30); rounded (r, 5, on ? c : night, on ? c : Colour (0xff34566a)); text (s, r.getCentreX(), 364, n > 2 ? 10.0f : 11.0f, on ? night : c, centre); hit (r, [this, id, on] { proc.solo.store (on ? 0 : id); repaint(); }, u (tip)); x = r.getRight() + 5; };
    const Colour pale (0xffe8f4fb); put ("TODO", LowEndProcessor::all, pale, "La mezcla completa, ya procesada"); put ("LOW END", LowEndProcessor::lowEnd, pale, "Solo los graves separados");
    if (n > 1) for (int i = 0; i < n; ++i) put (bandName (i), LowEndProcessor::band1 + i, tint[i], "Solo esta banda");
    put ("MONO", LowEndProcessor::mono, lit, "Solo el centro del low end"); put (u ("ESTÉREO"), LowEndProcessor::stereo, amber, "Solo los costados del low end"); put ("RESTO", LowEndProcessor::rest, Colour (0xffc3ccd1), "Lo que queda fuera del low end"); put ("DIFERENCIA", LowEndProcessor::difference, green, "Solo lo que el plugin cambia");
    const bool m = proc.value ("match") > 0.5f, b = proc.value ("bypass") > 0.5f;
    button ({ 866, 345, 111, 30 }, "IGUALAR VOL.", [this] { toggle ("match"); }, m ? u ("Compensando ") + signedDb (proc.matchDb.load()) : u ("Iguala el volumen al de la entrada, para comparar sin engaños"), 9.6f, m ? green : Colour());
    button ({ 984, 345, 74, 30 }, "BYPASS", [this] { toggle ("bypass"); }, "Escuchar el original", 10, b ? red : Colour());
}

void LowEndEditor::drawKnob (float x, const String& name, const String& id, Colour c, const String& shown, const String& tip)
{
    auto* p = param (id); const float v = p->getValue(), a0 = juce::MathConstants<float>::pi * -0.75f, a = a0 + v * juce::MathConstants<float>::pi * 1.5f, cx = x + 54, cy = 475;
    juce::Path back, arc; back.addCentredArc (cx, cy, 49, 49, 0, a0, -a0, true); g->setColour (Colour (0xff33424c)); const juce::PathStrokeType stroke (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded); g->strokePath (back, stroke);
    const float zero = p->getNormalisableRange().start < 0.0f ? a0 + p->convertTo0to1 (0.0f) * juce::MathConstants<float>::pi * 1.5f : a0;
    if (std::abs (a - zero) > 0.01f) { arc.addCentredArc (cx, cy, 49, 49, 0, juce::jmin (a, zero), juce::jmax (a, zero), true); g->setColour (c); g->strokePath (arc, stroke); }
    g->setGradientFill (juce::ColourGradient (Colour (0xb0000000), cx + 2, cy + 8, Colour (0x00000000), cx + 2, cy + 54, true)); g->fillEllipse (Rect (92, 92).withCentre ({ cx + 2, cy + 8 }));
    g->drawImage (knobScaled, Rect (80, 80).withCentre ({ cx, cy }));
    juce::Path mark; mark.addRoundedRectangle (-2.0f, -28.0f, 4.0f, 22.0f, 2.0f); g->setColour (Colour (0xfff4efe2)); g->fillPath (mark, juce::AffineTransform::rotation (a).translated (cx, cy));
    text (name, cx, 539, 11.5f, Colour (0xffe8f4fb), centre); text (shown, cx, 561, 13, amber, centre);
    hit ({ x, 425, 108, 98 }, nullptr, tip, id);
    const Rect val (x + 8, 546, 92, 22); hit (val, [this, id, val, shown] { editNumber (val, shown, [this, id] (double n) { setParam (id, (float) n); }); }, "Clic para escribir el valor. Doble clic en la perilla vuelve a cero");
}

void LowEndEditor::drawModules()
{
    const int b = selected; auto id = [b] (const char* s) { return LowEndProcessor::id (s, b); }; auto val = [&] (const char* s) { return (double) proc.value (id (s)); };
    auto frameOf = [&] (float x, float w, const String& name, Colour c, const char* on)
    {
        const bool active = proc.value (id (on)) > 0.5f; const Rect r (x, 386, w, 226); rounded (r, 6, night, active ? c : c.withAlpha (0.35f)); text (name, x + 10, 411, 13, active ? c : c.withAlpha (0.5f)); text (bandName (b), x + 19 + width (name, 13), 411, 11, white);
        const Rect sw (r.getRight() - 46, 397, 36, 18); rounded (sw, 9, active ? c : Colour (0xff1b2126), active ? Colour() : Colour (0xff5f7482), 1.2f); g->setColour (active ? night : Colour (0xff9fb6c4)); g->fillEllipse (active ? sw.getRight() - 16 : sw.getX() + 2, 399, 14, 14); const auto pid = id (on); hit (sw.expanded (5), [this, pid] { toggle (pid); }, u ("Activa o desactiva este módulo en esta banda"));
    };
    auto bar = [&] (float x, float w, const String& name, double power, Colour c, const String& other = {})
    {
        const double d = powerDb (power); const auto shown = other.isNotEmpty() ? other : (d < -90 ? String ("---") : String (d, 1) + " dB"); text (name, x + 10, 589, 10.5f, soft); text (shown, x + w - 10, 589, 10.5f, white, right);
        const float a = x + 18 + width (name, 10.5f), e = x + w - (other.isNotEmpty() ? 88.0f : 78.0f); const Rect r (a, 581, e - a, 7); rounded (r, 3.5f, pit, Colour (0xff2a2d30), 1); const float f = other.isNotEmpty() ? 0.0f : (float) juce::jlimit (0.0, 1.0, (d + 60.0) / 60.0); if (f > 0.02f) rounded (r.withWidth (juce::jmax (7.0f, r.getWidth() * f)), 3.5f, c);
    };
    const auto k = (size_t) b;
    frameOf (62, 234, "MONO", lit, "onM"); drawKnob (71, "NIVEL", id ("mono"), lit, signedDb (val ("mono")), u ("Nivel del centro en esta banda")); drawKnob (179, u ("COMPRESIÓN"), id ("comp"), lit, String (val ("comp"), 1) + " dB", u ("Baja las notas que sobresalen del promedio, hasta esta cantidad"));
    const double gr = dbOf (proc.bandReduction[k].load()); bar (62, 234, gr < -0.1 ? "GR " + String (gr, 1) : String ("NIVEL"), proc.bandMono[k].load(), lit);
    const bool folded = val ("onS") > 0.5 && val ("width") < 0.5; frameOf (304, 234, u ("ESTÉREO"), amber, "onS"); drawKnob (313, "ANCHO", id ("width"), amber, String (juce::roundToInt (val ("width"))) + " %", u ("0 % deja la banda en mono, 100 % la deja como está")); drawKnob (421, "NIVEL", id ("side"), amber, folded ? String ("MONO") : signedDb (val ("side")), u ("Ajuste fino del nivel de los costados")); bar (304, 234, "NIVEL", proc.bandSide[k].load(), amber, folded ? String ("EN MONO") : String());
    frameOf (546, 344, u ("DEFINICIÓN"), green, "onD"); drawKnob (556, u ("ARMÓNICOS"), id ("harm"), green, String (juce::roundToInt (val ("harm"))) + " %", u ("Agrega segundo y tercer armónico, para que el grave se perciba en parlantes chicos")); drawKnob (664, "ATAQUE", id ("attack"), green, signedDb (val ("attack")), u ("Realza el comienzo de cada golpe, sin subir la cola")); drawKnob (772, "LIMPIEZA", id ("clean"), green, val ("clean") > 0 ? "-" + String (val ("clean"), 1) + " dB" : String ("0.0 dB"), u ("Acorta la cola entre un golpe y el siguiente")); bar (546, 344, "AGREGADO", proc.bandAdded[k].load(), green);
}

void LowEndEditor::drawMeters()
{
    const bool over = proc.outClip[0].load() || proc.outClip[1].load(); const Rect r (898, 386, 160, 226);
    rounded (r, 6, night, over ? alert : Colour (0xff34566a), over ? 2.0f : 1.0f); text ("ENTRADA", 936, 402, 9, Colour (0xffe8f4fb), centre); text ("SALIDA", 1022, 402, 9, Colour (0xffe8f4fb), centre);
    auto Y = [] (double d) { return d >= 0 ? 432.0f - (float) juce::jmin (3.0, d) * 3.0f : (d > -12 ? 432.0f - (float) d * 2.6f : 463.2f + (float) juce::jmin (36.0, -12 - d) * 59.0f / 36.0f); };
    for (int d : { 0, -6, -12, -24, -36, -48 }) text (String (d), 979, Y (d) + 3.5f, 9, d ? soft : red, centre);
    const float xs[] { 912, 938, 998, 1024 };
    for (int i = 0; i < 4; ++i)
    {
        const bool out = i > 1; const int c = i % 2; const bool clip = out ? proc.outClip[c].load() : proc.inClip[c].load(); const double d = dbOf (out ? proc.outPeak[c].load() : proc.inPeak[c].load()); const float x = xs[i];
        rounded ({ x, 406, 20, 11 }, 2.5f, clip ? alert : Colour (0xff2a100c), clip ? Colour (0xffffb3a6) : Colour (0xff5c2a22), 1); rounded ({ x, 420, 20, 103 }, 2, pit, Colour (0xff2a2d30), 1);
        auto part = [&] (double hi, double lo, Colour k) { const float a = Y (juce::jmin (d, hi)), z = Y (lo); if (d > lo && z > a) { g->setColour (k); g->fillRect (Rect (x + 1, a, 18, z - a)); } };
        part (-6, -48, lit); part (0, -6, amber); part (3, 0, alert); text (c ? "R" : "L", x + 10, 534, 9.4f, soft, centre);
    }
    g->setColour (red); g->fillRect (Rect (911, 431.5f, 48, 1)); g->fillRect (Rect (997, 431.5f, 48, 1));
    hit ({ 902, 392, 152, 145 }, [this] { proc.clearPeaks(); }, u ("La luz roja queda encendida si la señal pasó de 0. Clic para borrar"));
    const double hold = dbOf (proc.outHold.load()); const Rect pr (906, 539, 144, 19); rounded (pr, 3, over ? Colour (0xffa8210f) : pit);
    text (over ? "SATURA" : "PICO", 911, 552.5f, 10.5f, over ? white : soft); text (hold < -90 ? String ("---") : signedDb (hold), 1045, 552.5f, 10.5f, white, right); hit (pr, [this] { proc.clearPeaks(); }, "Pico real (true peak) de la salida. Clic para borrar");
    text ("LUFS", 911, 573, 10.5f, soft); const float l = proc.loudness.load(); text (l < -70 ? String ("---") : String (l, 1), 1045, 573, 10.5f, white, right); hit ({ 906, 560, 144, 18 }, nullptr, u ("Volumen de los últimos 3 segundos"));
    text ("GANANCIA", 911, 593, 9.2f, soft); const auto gs = signedDb (proc.value ("out")); text (gs, 1045, 593, 9.8f, amber, right); const float w = width (gs, 9.8f), dash[] { 3.0f, 2.5f }; g->setColour (amber.withAlpha (0.6f)); g->drawDashedLine ({ 1045 - w, 597, 1045, 597 }, dash, 2);
    hit ({ 906, 580, 144, 22 }, [this, gs] { editNumber ({ 976, 580, 76, 22 }, gs, [this] (double v) { setParam ("out", (float) v); }); }, u ("Ganancia de salida. Arrastra, usa la rueda o haz clic para escribir"), "out");
}

//======================================================================= ratón
void LowEndEditor::mouseDown (const juce::MouseEvent& e)
{
    editor.reset(); const auto p = base (e.position); mouse = p; dragParam.clear(); dragEdge = -1; dragFrom = p;
    if (e.mods.isPopupMenu()) { mainMenu(); return; }
    for (auto i = hits.size(); i-- > 0;) if (hits[i].area.contains (p))
    {
        const auto h = hits[i];
        if (h.param.isNotEmpty()) { dragParam = h.param; dragValue = param (h.param)->getValue(); param (dragParam)->beginChangeGesture(); }
        else if (h.edge >= 0) { dragEdge = h.edge; dragParam = edgeParam (h.edge); param (dragParam)->beginChangeGesture(); }
        else if (h.action) h.action();
        return;
    }
}

void LowEndEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = base (e.position); if (dragParam.isEmpty()) return; auto* q = param (dragParam);
    if (dragEdge >= 0)
    {
        const auto s = proc.crossover(); const double lo = dragEdge > 0 ? s.edge[(size_t) dragEdge - 1] * 1.25 : 20.0, hi = dragEdge < s.bands ? s.edge[(size_t) dragEdge + 1] / 1.25 : 500.0;
        const double f = dragEdge == 0 && p.x < 107 ? 20.0 : juce::jlimit (lo, juce::jmax (lo, hi), specF (p.x)); q->setValueNotifyingHost (q->convertTo0to1 ((float) (f < 100 ? std::round (f * 2) / 2 : std::round (f))));
    }
    else
    {
        const float d = (mouse.y - p.y) + (p.x - mouse.x) * 0.5f; dragValue = juce::jlimit (0.0f, 1.0f, dragValue + d * (e.mods.isShiftDown() || e.mods.isCommandDown() ? 0.0008f : 0.005f)); q->setValueNotifyingHost (dragValue);
    }
    mouse = p; repaint();
}

void LowEndEditor::mouseUp (const juce::MouseEvent& e)
{
    if (dragParam.isEmpty()) return; param (dragParam)->endChangeGesture(); const auto id = dragParam; dragParam.clear(); dragEdge = -1;
    if (id == "out" && base (e.position).getDistanceFrom (dragFrom) < 2) for (auto i = hits.size(); i-- > 0;) if (hits[i].param == id) { const auto f = hits[i].action; if (f) f(); break; }
}

void LowEndEditor::mouseMove (const juce::MouseEvent& e)
{
    mouse = base (e.position); auto c = juce::MouseCursor::NormalCursor;
    for (auto i = hits.size(); i-- > 0;) if (hits[i].area.contains (mouse)) { c = hits[i].edge >= 0 ? juce::MouseCursor::LeftRightResizeCursor : (hits[i].param.isNotEmpty() ? juce::MouseCursor::UpDownResizeCursor : (hits[i].action ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor)); break; }
    setMouseCursor (c);
}
void LowEndEditor::mouseExit (const juce::MouseEvent&) { mouse = { -1, -1 }; }

void LowEndEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto p = base (e.position); for (auto i = hits.size(); i-- > 0;) if (hits[i].area.contains (p)) { const auto id = hits[i].edge >= 0 ? edgeParam (hits[i].edge) : hits[i].param; if (id.isNotEmpty() && id != "out") { auto* q = param (id); setParam (id, q->convertFrom0to1 (q->getDefaultValue())); } return; }
}

void LowEndEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto p = base (e.position); for (auto i = hits.size(); i-- > 0;) if (hits[i].area.contains (p)) { const auto id = hits[i].param; if (id.isNotEmpty()) { auto* q = param (id); q->beginChangeGesture(); q->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, q->getValue() + w.deltaY * (e.mods.isShiftDown() ? 0.02f : 0.12f))); q->endChangeGesture(); repaint(); } return; }
}

String LowEndEditor::getTooltip() { const auto p = base (getMouseXYRelative().toFloat()); for (auto i = hits.size(); i-- > 0;) if (hits[i].area.contains (p)) return hits[i].tip; return {}; }

void LowEndEditor::mainMenu()
{
    juce::PopupMenu m, size; m.setLookAndFeel (&look); m.addSectionHeader ("Nostalgic Low End Master " JucePlugin_VersionString);
    m.addItem (1, "Aspecto negro", true, proc.skin.load() == 0); m.addItem (2, "Aspecto aluminio", true, proc.skin.load() == 1);
    for (int v : { 60, 80, 100, 125, 150, 200 }) size.addItem (100 + v, String (v) + " %", true, std::abs (scale() * 100 - (float) v) < 2); m.addSubMenu (u ("Tamaño"), size);
    m.addSeparator(); m.addItem (3, "Poner esta banda en cero"); m.addItem (4, "Poner todo en cero");
    juce::Component::SafePointer<LowEndEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return; auto& s = *safe;
        if (r <= 2) s.proc.skin.store (r - 1);
        else if (r <= 4) { for (int b = 0; b < 3; ++b) if (r == 4 || b == s.selected) for (auto* n : ids) { const auto id = LowEndProcessor::id (n, b); s.setParam (id, s.param (id)->convertFrom0to1 (s.param (id)->getDefaultValue())); } if (r == 4) s.setParam ("out", 0); }
        else { s.proc.zoom.store ((float) (r - 100) / 100.0f); s.setSize (juce::roundToInt (11.20f * (float) (r - 100)), juce::roundToInt (7.53f * (float) (r - 100))); }
        s.repaint();
    });
}
