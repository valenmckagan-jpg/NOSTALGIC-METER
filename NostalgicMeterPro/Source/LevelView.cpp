#include "PluginEditor.h"
#include "Style.h"

// Medidor de nivel, LUFS, contador y consola; y las teclas y perillas que usan todas las pantallas
using namespace style;

namespace
{
    constexpr float barTop = 56.0f, barBottom = 251.0f, barH = barBottom - barTop, loudRange = 45.0f;
    constexpr float stripTop = 41.0f, plateTop = 99.0f, plateH = 160.0f;
    const Colour well { 0xff05080a }, plateInk { 0xff2b2822 };

    // Recorrido del fader, como en una consola: mas fino cerca de 0 dB
    const float taper[][2] { { 10, 0 }, { 5, .11f }, { 0, .22f }, { -5, .34f }, { -10, .46f }, { -20, .63f }, { -30, .76f }, { -40, .86f }, { -60, .95f }, { -90, 1 } };
    constexpr int taperPoints = (int) (sizeof (taper) / sizeof (taper[0]));

    String number (float v) { return v <= -150.0f ? String ("---") : String (std::abs (v) < 0.05f ? 0.0f : v, 1); }
}

//==============================================================================
Colour MeterProEditor::keyInk (bool on) const
{
    return proc.skin.load() == 1 ? Colour (0xff1c1b19) : (on ? tintOf (proc).lit : Colour (0xffe2e4e5));
}

void MeterProEditor::drawKey (juce::Graphics& g, Rect r, const String& text, bool on, float size, Led led, const Colour* light, Colour ledColour) const
{
    const auto& c = tintOf (proc);
    const bool alu = proc.skin.load() == 1, glow = on && light != nullptr;
    const float round = 3.0f;
    if (! on) { g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (r.translated (0, 1.8f).expanded (0.4f, 0.4f), round + 0.5f); }
    if (glow) { g.setColour (light->withAlpha (0.22f)); g.fillRoundedRectangle (r.expanded (2.5f), round + 2.5f); }

    const Colour up[] { Colour (alu ? 0xfff3f2ee : 0xff5b5f63), Colour (alu ? 0xffcbc9c4 : 0xff383b3e), Colour (alu ? 0xffa5a39e : 0xff232527) };
    const Colour down[] { Colour (alu ? 0xff96948f : 0xff101213), Colour (alu ? 0xffb4b2ad : 0xff1f2123), Colour (alu ? 0xffc6c4bf : 0xff2a2d2f) };
    const auto* tone = on ? down : up;
    juce::ColourGradient fill (glow ? light->brighter (0.55f) : tone[0], 0, r.getY(), glow ? light->darker (0.08f) : tone[2], 0, r.getBottom(), false);
    if (! glow) fill.addColour (on ? 0.55 : 0.47, tone[1]);
    g.setGradientFill (fill);
    g.fillRoundedRectangle (r, round);
    if (on)
    {
        juce::ColourGradient shade (juce::Colours::black.withAlpha (glow ? 0.25f : 0.55f), 0, r.getY(), juce::Colours::transparentBlack, 0, r.getY() + 4.5f, false);
        g.setGradientFill (shade); g.fillRoundedRectangle (r, round);
        g.setColour (juce::Colours::white.withAlpha (0.12f)); g.fillRect (r.getX() + 2, r.getBottom() + 0.6f, r.getWidth() - 4, 0.8f);
    }
    else { g.setColour (juce::Colours::white.withAlpha (alu ? 0.85f : 0.28f)); g.fillRect (r.getX() + 2, r.getY() + 0.9f, r.getWidth() - 4, 0.9f); }
    g.setColour (Colour (0xff08090a)); g.drawRoundedRectangle (r.reduced (0.4f), round, 0.9f);

    const Colour lamp = ! ledColour.isTransparent() ? ledColour : (on ? c.lit : Colour (0xff0c0e0f));
    const Colour ink = glow ? night : keyInk (on);
    if (led == ledTop)
    {
        g.setColour (lamp); g.fillRect (r.getCentreX() - 8, r.getY() + 3.2f, 16.0f, 2.0f);
        drawText (g, text, r.getCentreX(), r.getCentreY() + 2.0f, size, ink, 0);
    }
    else if (led == ledSide)
    {
        g.setColour (lamp); g.fillRect (r.getX() + 4, r.getCentreY() - 4.5f, 2.0f, 9.0f);
        drawText (g, text, r.getCentreX() + 3.0f, r.getCentreY(), size, ink, 0);
    }
    else drawText (g, text, r.getCentreX(), r.getCentreY(), size, ink, 0);
}

// Hueco oscuro donde se ve un valor
void MeterProEditor::drawWell (juce::Graphics& g, Rect r) const
{
    g.setColour (juce::Colours::white.withAlpha (0.15f)); g.fillRoundedRectangle (r.translated (0, 0.9f), 3);
    g.setColour (well); g.fillRoundedRectangle (r, 3);
    g.setColour (juce::Colours::black); g.drawRoundedRectangle (r.reduced (0.4f), 3, 0.9f);
}

void MeterProEditor::drawKnob (juce::Graphics& g, Rect r) const
{
    const bool alu = proc.skin.load() == 1;
    g.setColour (juce::Colours::black.withAlpha (0.5f)); g.fillRoundedRectangle (r.translated (0, 1.8f), 2);
    juce::ColourGradient fill (Colour (alu ? 0xffa5a39e : 0xff232527), r.getX(), 0, Colour (alu ? 0xffa5a39e : 0xff232527), r.getRight(), 0, false);
    fill.addColour (0.3, Colour (alu ? 0xfff3f2ee : 0xff6a6e72)); fill.addColour (0.7, Colour (alu ? 0xffcbc9c4 : 0xff43474a));
    g.setGradientFill (fill); g.fillRoundedRectangle (r, 2);
    g.setColour (Colour (0xff08090a)); g.drawRoundedRectangle (r.reduced (0.4f), 2, 0.9f);
    g.setColour (alu ? Colour (0xff1c1b19) : Colour (0xfff4f4f0)); g.fillRect (r.getCentreX() - 0.7f, r.getY() + 2, 1.4f, r.getHeight() - 4);
}

// Datos de la placa o del host: solo para mirar
void MeterProEditor::drawInfo (juce::Graphics& g) const
{
    if (view() == viewFFT) return;
    const auto& c = tintOf (proc);
    const double rate = proc.ring.rate.load();
    const int buffer = audio != nullptr ? audio->bufferSize() : proc.getBlockSize(), bits = audio != nullptr ? audio->bits() : 0;
    if (rate <= 0 || buffer <= 0 || (audio != nullptr && ! audio->working())) return;
    juce::StringArray parts { trim (rate / 1000.0, 1) + " kHz" };
    if (bits > 0) parts.add (String (bits) + " BIT");
    const float right = 634.0f + extra();
    for (bool word : { true, false })
    {
        float w = 16.0f + 15.0f * (float) parts.size() + (word ? textWidth ("BUFFER ", 9) + 3.0f : 0.0f) + textWidth (String (buffer), 9);
        for (auto& p : parts) w += textWidth (p, 9);
        if (right - w < tagsEnd + 6.0f) continue;
        float x = right - w;
        drawWell (g, { x, 14, w, 20 });
        x += 8;
        for (auto& p : parts)
        {
            drawText (g, p, x, 24, 9, amber, -1);
            x += textWidth (p, 9) + 7;
            g.setColour (c.line); g.fillRect (x, 19.0f, 1.0f, 10.0f);
            x += 8;
        }
        if (word) { drawText (g, "BUFFER", x, 24, 9, c.text, -1); x += textWidth ("BUFFER ", 9) + 3; }
        drawText (g, String (buffer), x, 24, 9, amber, -1);
        return;
    }
}

//==============================================================================
const char* MeterProEditor::unitName (int u)
{
    static const char* n[] { "dBFS", "dBu", "dBm", "dBW", "dB SPL", "LUFS" };
    return n[juce::jlimit (0, 5, u)];
}

String MeterProEditor::unitNote (int u, bool tight) const
{
    switch (u)
    {
        case unitFS:   return "DIGITAL";
        case unitU:    return "0 FS = +" + trim (proc.value ("lcal"), 1);
        case unitM:
        case unitW:    return trim (proc.value ("lohms"), 0) + " ohm";
        case unitSPL:  return "MIC " + trim (proc.value ("lmic"), 1) + (tight ? "" : " dB");
        default:       return tight ? "INTEG." : "INTEGRADO";
    }
}

String MeterProEditor::inputTag() const
{
    if (audio == nullptr) return {};
    juce::StringArray on;
    for (int i = 0; i < audio->inputs(); ++i) if (audio->strip (i).on.load()) on.add (String (i + 1));
    if (on.isEmpty()) return "SIN ENTRADA";
    return on.size() > 3 ? String (on.size()) + " IN" : "IN " + on.joinIntoString ("+");
}

juce::Rectangle<float> MeterProEditor::unitKey (int i) const
{
    const float w = (moduleW() - 30.0f) / 6.0f;
    return { left + (float) i * (w + 6.0f), unitsY(), w, unitsH() };
}

juce::Rectangle<float> MeterProEditor::clockArea() const { return { 112, transportY() + 2, 136, 28 }; }

void MeterProEditor::layoutTransport()
{
    auto button = [this] (Rect area, const String& text, const char* id, bool on, std::function<void()> action, const String& tip = {})
    {
        Hit h; h.area = area; h.id = id; h.text = text; h.on = on; h.action = std::move (action); h.tip = tip;
        hits.push_back (h);
    };
    const float y = transportY() + 3, end = left + moduleW();
    button ({ end - 58, y, 58, 26 }, "RESET", "tkey", false, [this] { proc.loudness.reset(); }, "Pone en cero el tiempo y los LUFS");
    button ({ end - 103, y, 40, 26 }, {}, "pause", proc.paused.load(), [this] { proc.paused.store (! proc.paused.load()); }, "Pausa el tiempo y los LUFS");
    if (audio != nullptr) button ({ end - 180, y, 72, 26 }, "CONSOLA", "tkey", view() == viewConsole, [this] { openConsole (view() != viewConsole); });
    if (! menuOpen)
    {
        Hit n; n.type = Hit::number; n.id = "lthr"; n.text = format ("lthr"); n.tip = utf ("Desde qué nivel cuenta. AUTO se adapta al ruido de fondo");
        const float w = textWidth (n.text, 9) + 4, from = end - (audio != nullptr ? 192.0f : 115.0f);
        n.area = { from - w, transportY() + 8, w, 16 };
        hits.push_back (n);
    }
    for (int i = 0; i < numUnits; ++i)
        button (unitKey (i), unitName (i), "unit", proc.choice ("lunit") == i, [this, i] { setParam ("lunit", (float) i); consoleOpen = false; });
}

void MeterProEditor::levelRows (std::vector<Row>& rows)
{
    auto slide = [&rows] (const char* id) { Row r; r.sliderId = id; rows.push_back (r); };
    auto set = [this] (const char* id, int v) { setParam (id, (float) v); };
    if (view() == viewConsole)
    {
        Row a; a.title = "Entradas que se miden"; a.names = { "TODAS", "NINGUNA" }; a.pick = [this] (int i) { allInputs (i == 0); };
        Row b; b.title = "Volver a como estaba"; b.names = { "FADERS A 0 dB" };
        b.pick = [this] (int) { for (int i = 0; i < audio->inputs(); ++i) audio->strip (i).gain = 0.0f; audio->stripsChanged(); };
        Row d; d.names = { "SACAR SOLO", "SACAR MUTE" };
        d.pick = [this] (int k) { for (int i = 0; i < audio->inputs(); ++i) (k == 0 ? audio->strip (i).solo : audio->strip (i).mute) = false; audio->stripsChanged(); };
        rows.push_back (a); rows.push_back (b); rows.push_back (d); slide ("lthr");
        return;
    }
    if (calTab)
    {
        slide ("lcal"); slide ("lohms");
        static const int ohms[] { 600, 50, 8, 4 };
        Row r; for (int i = 0; i < 4; ++i) { r.names.add (String (ohms[i])); if (std::abs (proc.value ("lohms") - (float) ohms[i]) < 0.05f) r.on = i; }
        r.pick = [set] (int i) { set ("lohms", ohms[i]); };
        rows.push_back (r); slide ("lmic");
        Row m; m.title = utf ("Micrófono con calibrador"); m.names = { "94 dB", "114 dB" };
        // Con el calibrador sonando: lo que se mide ahora pasa a valer 94 o 114
        m.pick = [this] (int i) { const float now = proc.levelOf (proc.level.total); if (now > -100.0f) setParam ("lmic", (i == 0 ? 94.0f : 114.0f) - now); };
        rows.push_back (m);
        Row b; b.names = { "VOLVER" }; b.pick = [this] (int) { calTab = false; };
        rows.push_back (b);
        return;
    }
    const bool ice = proc.choice ("freeze") == 1;
    if (proc.choice ("lunit") == unitLUFS)
    {
        slide ("lgoal");
        static const int goals[] { -14, -16, -23 };
        Row r; for (int i = 0; i < 3; ++i) { r.names.add (String (goals[i])); if (std::abs (proc.value ("lgoal") - (float) goals[i]) < 0.05f) r.on = i; }
        r.pick = [set] (int i) { set ("lgoal", goals[i]); };
        Row t; t.title = "Historial"; t.names = { "1 MIN", "5 MIN" }; t.on = proc.choice ("lhist"); t.pick = [set] (int i) { set ("lhist", i); };
        rows.push_back (r); rows.push_back (t); slide ("lthr");
        Row f; f.names = { "FREEZE" }; f.on = ice ? 0 : -1; f.pick = [set, ice] (int) { set ("freeze", ice ? 0 : 1); };
        rows.push_back (f);
        return;
    }
    Row a; a.title = utf ("Bandas y ponderación"); a.names = { "4", "10", "31", "Z", "A", "C" };
    a.on = 100 + (1 << proc.choice ("lbands")) + (8 << proc.choice ("lweight"));
    a.pick = [set] (int i) { if (i < 3) set ("lbands", i); else set ("lweight", i - 3); };
    Row b; b.title = "Respuesta"; b.names = { utf ("RÁPIDA"), "LENTA", "PICO" }; b.on = proc.choice ("lresp"); b.pick = [set] (int i) { set ("lresp", i); };
    Row d; d.names = { "60 dB", "90 dB", "120 dB" }; d.on = proc.choice ("lrange"); d.pick = [set] (int i) { set ("lrange", i); };
    Row e; e.names = { "L", "R", "L+R", "FREEZE" }; e.on = 100 + (1 << proc.choice ("lchannel")) + (ice ? 8 : 0);
    e.pick = [set, ice] (int i) { if (i < 3) set ("lchannel", i); else set ("freeze", ice ? 0 : 1); };
    Row f; f.names = { utf ("CALIBRACIÓN") }; f.pick = [this] (int) { calTab = true; };
    rows.push_back (a); rows.push_back (b); rows.push_back (d); rows.push_back (e); slide ("lthr"); rows.push_back (f);
}

//==============================================================================
void MeterProEditor::drawTransportStatic (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const float mid = transportY() + 16;
    g.setColour (c.line.withAlpha (0.6f));
    g.fillRect (left - 6, transportY() - 5, moduleW() + 12, 1.0f);
    drawText (g, "SIGNAL", 57, mid, 9, c.text, -1);
    const auto clock = clockArea();
    drawWell (g, clock);
    drawDigits (g, clock.getX() + 12, clock.getY() + 4, 20, "88:88:88", false, red, redOff);

    for (auto& h : hits)
    {
        if (h.id == "tkey") drawKey (g, h.area, h.text, h.on, 9, h.text == "CONSOLA" ? ledTop : ledNone);
        else if (h.id == "pause")
        {
            drawKey (g, h.area, {}, h.on, 9, ledNone);
            const auto m = h.area.getCentre();
            juce::Path p;
            if (h.on) p.addTriangle (m.x - 4, m.y - 5.5f, m.x - 4, m.y + 5.5f, m.x + 6, m.y);
            else { p.addRectangle (m.x - 5, m.y - 5, 3.5f, 10); p.addRectangle (m.x + 1.5f, m.y - 5, 3.5f, 10); }
            g.setColour (keyInk (h.on)); g.fillPath (p);
        }
        else if (h.id == "lthr" && h.type == Hit::number && ! menuOpen)
        {
            drawText (g, h.text, h.area.getRight(), mid, 9, amber, 1);
            g.setColour (amber.withAlpha (0.45f));
            for (float x = h.area.getX() + 4; x < h.area.getRight(); x += 4) g.fillRect (x, mid + 7, 2.0f, 0.8f);
            drawText (g, "UMBRAL", h.area.getX() - 2, mid, 9, c.text, 1);
            if (view() == viewLevel && (audio == nullptr || extra() > 40)) drawText (g, "TIEMPO", clock.getRight() + 9, mid, 9, c.text, -1);
        }
        else if (h.id == "unit")
        {
            const bool low = unitsH() < 60;
            drawKey (g, h.area, {}, h.on, 9, low ? ledNone : ledTop);
            const auto ink = keyInk (h.on);
            drawText (g, h.text, h.area.getCentreX(), h.area.getY() + (low ? 10.0f : 16.0f), low ? 9.0f : (menuOpen ? 9.5f : 11.0f), ink, 0);
            const Rect win (h.area.getX() + 5, h.area.getY() + (low ? 18.0f : 27.0f), h.area.getWidth() - 10, low ? 26.0f : 36.0f);
            drawWell (g, win);
            const float dh = juce::jmin (win.getHeight() - 11, (win.getWidth() - 8) / 3.91f);
            drawDigits (g, win.getRight() - 3 - dh * 3.85f, win.getCentreY() - dh / 2, dh, "-888.8", false);
            if (! low)
                for (int i = 0; i < numUnits; ++i)
                    if (h.text == unitName (i)) drawText (g, fitted (unitNote (i, menuOpen), menuOpen ? 7.5f : 8.5f, h.area.getWidth() - 6), h.area.getCentreX(), h.area.getBottom() - 13, menuOpen ? 7.5f : 8.5f, ink, 0);
        }
    }
}

void MeterProEditor::drawTransport (juce::Graphics& g) const
{
    const float mid = transportY() + 16;
    const bool on = proc.loudness.signal.load() && idleTicks <= 15, held = proc.paused.load();
    const Colour lamp = ! on ? Colour (0xff0d2413) : Colour (0xff4dff6e);
    if (on) { g.setColour (lamp.withAlpha (0.25f)); g.fillEllipse (40.5f, mid - 7.5f, 15, 15); }
    g.setColour (lamp); g.fillEllipse (43.5f, mid - 4.5f, 9, 9);

    // En pausa el tiempo titila
    if (! held || juce::Time::getMillisecondCounter() % 1000 < 650)
    {
        const auto s = (juce::int64) proc.loudness.seconds.load();
        auto two = [] (juce::int64 v) { return String (v).paddedLeft ('0', 2); };
        const auto clock = clockArea();
        drawDigits (g, clock.getX() + 12, clock.getY() + 4, 20, two ((s / 3600) % 100) + ":" + two (s / 60 % 60) + ":" + two (s % 60), true, red);
    }

    for (int i = 0; i < numUnits; ++i)
    {
        const auto k = unitKey (i);
        const bool low = unitsH() < 60;
        const Rect win (k.getX() + 5, k.getY() + (low ? 18.0f : 27.0f), k.getWidth() - 10, low ? 26.0f : 36.0f);
        const float dh = juce::jmin (win.getHeight() - 11, (win.getWidth() - 8) / 3.91f);
        const auto& t = unitText[i];
        float w = 0;
        for (auto ch = t.getCharPointer(); ! ch.isEmpty(); ++ch) w += *ch == '.' ? 0.06f : 0.77f;
        drawDigits (g, win.getRight() - 3 - dh * w, win.getCentreY() - dh / 2, dh, t, true);
    }
}

//==============================================================================
juce::Rectangle<float> MeterProEditor::sideArea (int side) const
{
    const float w = menuOpen ? 18.0f : 26.0f, end = left + moduleW();
    return { end - w * (side == 0 ? 2.0f : 1.0f) - (side == 0 ? 5.0f : 0.0f), barTop, w, barH };
}

juce::Rectangle<float> MeterProEditor::barArea (int i, int n) const
{
    const float x0 = 78, span = left + moduleW() - x0 - (menuOpen ? 62.0f : 84.0f), step = span / (float) n, w = std::floor (step * 0.74f);
    return { x0 + step * ((float) i + 0.5f) - w / 2, barTop, w, barH };
}

juce::Rectangle<float> MeterProEditor::loudGraph() const { return Rect::leftTopRightBottom (78, barTop, (menuOpen ? 282.0f : 474.0f) + extra(), barBottom); }

juce::Rectangle<float> MeterProEditor::loudBar (int i) const
{
    const float w = menuOpen ? 22.0f : 28.0f;
    return { loudGraph().getRight() + (menuOpen ? 13.0f : 14.0f) + (float) i * (menuOpen ? 31.0f : 38.0f), barTop, w, barH };
}

void MeterProEditor::drawLevelStatic (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const int unit = proc.choice ("lunit");
    const bool loud = unit == unitLUFS;
    const float range = loud ? loudRange : 60.0f + 30.0f * (float) proc.choice ("lrange"), offset = proc.unitOffset (unit);
    const float end = loud ? loudBar (2).getRight() : left + moduleW();
    const int step = range > 100 ? 20 : 10;
    for (int v = (int) std::floor (offset / (float) step) * step; (float) v >= offset - range; v -= step)
    {
        const float y = barTop + (offset - (float) v) * barH / range;
        g.setColour (c.line.withAlpha (0.45f)); g.fillRect (76.0f, y - 0.5f, end - 76.0f, 1.0f);
        drawText (g, String (v), 70, y, 9, c.text, 1);
    }
    auto cage = [&] (Rect r, bool hot)
    {
        cells (g, r, true, c.dim);
        if (! hot) return;
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (r.withHeight (barH * 6.0f / range).getSmallestIntegerContainer());
        g.setColour (night); g.fillRect (r.expanded (0.5f)); cells (g, r, true, redOff);
    };

    if (loud)
    {
        const auto w = loudGraph();
        g.setColour (c.dim.withAlpha (0.35f)); g.fillRect (w);
        static const char* names[] { "M", "S", "I" };
        for (int i = 0; i < 3; ++i) { const auto r = loudBar (i); cage (r, false); drawText (g, names[i], r.getCentreX(), 264, 10, c.text, 0); }
        drawText (g, proc.choice ("lhist") == 0 ? "-1 MIN" : "-5 MIN", w.getX(), 264, 9, c.text, -1);
        drawText (g, "AHORA", w.getRight(), 264, 9, c.text, 1);
        const char* figures[] { "INTEGRADO", "CORTO PLAZO", "MOMENTÁNEO", "RANGO", "PICO REAL" };
        for (int i = 0; i < 5; ++i) drawText (g, utf (figures[i]), loudBar (2).getRight() + (menuOpen ? 10.0f : 16.0f), 57.0f + 42.0f * (float) i, 8, c.text, -1);
        return;
    }
    const int n = proc.levelBands();
    for (int i = 0; i < n; ++i)
    {
        const auto r = barArea (i, n);
        cage (r, true);
        static const char* four[] { "LOW", "LO MID", "HI MID", "HIGH" };
        static const char* octaves[] { "31", "63", "125", "250", "500", "1k", "2k", "4k", "8k", "16k" };
        const String t = n == 4 ? four[i] : (n == 10 ? octaves[i] : (i % 3 == 2 ? octaves[i / 3] : ""));
        drawText (g, t, r.getCentreX(), 264, menuOpen && n == 10 ? 8.0f : 9.0f, c.text, 0);
    }
    for (int s = 0; s < 2; ++s)
    {
        const auto r = sideArea (s);
        cage (r, true);
        drawText (g, s == 0 ? "L" : "R", r.getCentreX(), 264, 10, (proc.choice ("lchannel") == 2 || proc.choice ("lchannel") == s) ? c.lit : c.text.withAlpha (0.5f), 0);
    }
}

// Barra de LEDs encendida desde abajo, con la linea de pico
void MeterProEditor::drawMeter (juce::Graphics& g, Rect r, float level, float peakLevel, float range) const
{
    const auto& c = tintOf (proc);
    const float unit = r.getHeight() / range;
    auto snap = [&] (float v) { return r.getBottom() - (float) juce::jlimit (0, (int) (r.getHeight() / 5), juce::roundToInt ((v + range) * unit / 5.0f)) * 5.0f; };
    const float y = snap (level);
    if (y < r.getBottom() - 1)
    {
        g.setColour (c.lit.withAlpha (0.12f)); g.fillRoundedRectangle (r.withTop (y).expanded (3, 2), 2);
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (r.withTop (y).expanded (1, 0).toNearestInt());
        cells (g, r, true, c.lit);
        const float hot = r.getY() + 6.0f * unit;
        if (y < hot && range >= 55.0f)
        {
            g.reduceClipRegion (r.withBottom (hot).expanded (1, 0).toNearestInt());
            g.setColour (night); g.fillRect (r); cells (g, r, true, red);
        }
    }
    if (peakLevel > -range) { g.setColour (c.second); g.fillRect (r.getX(), snap (peakLevel) - 2.3f, r.getWidth(), 2.3f); }
}

void MeterProEditor::drawLevel (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const int unit = proc.choice ("lunit");
    if (unit == unitLUFS)
    {
        const auto w = loudGraph();
        auto yFor = [&] (float v) { return juce::jlimit (w.getY(), w.getBottom(), w.getY() - v * barH / loudRange); };
        juce::Path line, area;
        bool drawing = false;
        float lastX = 0;
        const int n = (int) loudTrace.size();
        for (int i = 0; i < n; ++i)
        {
            const float v = loudTrace[(size_t) i], x = w.getX() + w.getWidth() * (float) i / (float) juce::jmax (1, n - 1);
            if (v < -150.0f) { if (drawing) { area.lineTo (lastX, w.getBottom()); area.closeSubPath(); drawing = false; } continue; }
            const float y = yFor (v);
            if (! drawing) { line.startNewSubPath (x, y); area.startNewSubPath (x, w.getBottom()); area.lineTo (x, y); drawing = true; }
            else { line.lineTo (x, y); area.lineTo (x, y); }
            lastX = x;
        }
        if (drawing) { area.lineTo (lastX, w.getBottom()); area.closeSubPath(); }
        g.setColour (c.lit.withAlpha (0.16f)); g.fillPath (area);
        g.setColour (c.lit.withAlpha (0.13f)); g.strokePath (line, juce::PathStrokeType (5, juce::PathStrokeType::curved));
        g.setColour (c.lit); g.strokePath (line, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved));

        for (int i = 0; i < 3; ++i) drawMeter (g, loudBar (i), loudNow[i], i == 2 ? silence : barPeak[(size_t) i], loudRange);

        const float goal = yFor (proc.value ("lgoal"));
        const float dashes[] { 4, 3 };
        g.setColour (amber); g.drawDashedLine ({ w.getX(), goal, loudBar (2).getRight(), goal }, dashes, 2, 1.4f);
        const String t = trim (proc.value ("lgoal"), 1) + " LUFS";
        g.setColour (night.withAlpha (0.75f)); g.fillRoundedRectangle (w.getX() + 2, goal - 14, textWidth (t, 9) + 6, 12, 2);
        drawText (g, t, w.getX() + 5, goal - 8, 9, amber, -1);

        const float fx = loudBar (2).getRight() + (menuOpen ? 10.0f : 16.0f);
        for (int i = 0; i < 5; ++i) drawText (g, loudText[i], fx, 74.0f + 42.0f * (float) i, i == 0 ? 16.0f : 13.0f, i == 4 && proc.loudness.truePeak.load() > 0.0f ? red : amber, -1);
        return;
    }

    const float range = 60.0f + 30.0f * (float) proc.choice ("lrange");
    const int n = proc.levelBands();
    const bool room = n == 4 || (n == 10 && ! menuOpen);
    for (int i = 0; i < n; ++i)
    {
        const auto r = barArea (i, n);
        drawMeter (g, r, barValue[(size_t) i], barPeak[(size_t) i], range);
        const bool over = r.expanded (2, 0).contains (mouse);
        if (room || over) drawText (g, barText[(size_t) i], r.getCentreX(), 48, 9, amber, 0);
        if (over && n == 31) drawText (g, hertz (bandCentre (i), true), left + 30, 48, 9, amber, 0);
    }
    for (int s = 0; s < 2; ++s) drawMeter (g, sideArea (s), barValue[(size_t) (numBands + s)], barPeak[(size_t) (numBands + s)], range);
}

void MeterProEditor::updateLevel (float dt, bool idle)
{
    const int unit = proc.choice ("lunit"), n = proc.levelBands();
    const auto& loud = proc.loudness;
    auto hold = [&] (size_t i, float v)
    {
        if (v >= barPeak[i]) { barPeak[i] = v; barHold[i] = 1.5f; }
        else if ((barHold[i] -= dt) < 0) barPeak[i] = juce::jmax (v, barPeak[i] - 20.0f * dt);
    };
    if (unit == unitLUFS)
    {
        const float now[] { loud.momentary.load(), loud.shortTerm.load(), loud.integrated.load() };
        for (int i = 0; i < 3; ++i) { loudNow[i] = idle && i < 2 ? silence : now[i]; hold ((size_t) i, loudNow[i]); }
    }
    else
    {
        for (int i = 0; i < n; ++i) { barValue[(size_t) i] = idle ? silence : proc.levelOf (proc.level.band[(size_t) i]); hold ((size_t) i, barValue[(size_t) i]); }
        for (size_t s = 0; s < 2; ++s) { barValue[numBands + s] = idle ? silence : proc.level.total[s].load(); hold (numBands + s, barValue[numBands + s]); }
    }

    if ((levelWait -= dt) > 0) return;
    levelWait = 0.2f;
    const float now = idle ? silence : proc.levelOf (proc.level.total);
    for (int u = 0; u < numUnits; ++u)
        unitText[u] = number (u == unitLUFS ? loud.integrated.load() : (now <= -150.0f ? silence : now + proc.unitOffset (u)));
    for (int i = 0; i < n; ++i) barText[(size_t) i] = barValue[(size_t) i] <= -150.0f ? String ("---") : number (barValue[(size_t) i] + proc.unitOffset (unit));
    loudText[0] = number (loud.integrated.load()); loudText[1] = number (idle ? silence : loud.shortTerm.load()); loudText[2] = number (idle ? silence : loud.momentary.load());
    loudText[3] = String (loud.range.load(), 1) + " LU"; loudText[4] = number (loud.truePeak.load()) + " dBTP";
    if (unit != unitLUFS) return;

    // Historial: cada punto es el maximo de su tramo
    const int span = proc.choice ("lhist") == 0 ? 600 : Loudness::history, points = 300, per = span / points;
    const int at = loud.traceAt.load();
    const int whole = at - at % per;            // los tramos no se corren entre cuadros
    loudTrace.assign ((size_t) points, silence);
    for (int i = 0; i < points; ++i)
        for (int k = 0; k < per; ++k)
        {
            const int back = whole - (points - 1 - i) * per + k;
            if (back > at) continue;
            const int slot = (back % Loudness::history + Loudness::history) % Loudness::history;
            loudTrace[(size_t) i] = juce::jmax (loudTrace[(size_t) i], loud.trace[(size_t) slot].load());
        }
}

//==============================================================================
float MeterProEditor::faderY (float gain)
{
    float pos = 1;
    for (int i = 1; i < taperPoints; ++i)
        if (gain >= taper[i][0]) { pos = taper[i - 1][1] + (taper[i][1] - taper[i - 1][1]) * (taper[i - 1][0] - gain) / (taper[i - 1][0] - taper[i][0]); break; }
    return plateTop + 13.0f + 128.0f * juce::jlimit (0.0f, 1.0f, pos);
}

float MeterProEditor::faderGain (float y)
{
    const float pos = juce::jlimit (0.0f, 1.0f, (y - plateTop - 13.0f) / 128.0f);
    if (std::abs (pos - taper[2][1]) < 0.012f) return 0.0f;            // el 0 es facil de encontrar
    for (int i = 1; i < taperPoints; ++i)
        if (pos <= taper[i][1]) return std::round (2.0f * (taper[i - 1][0] + (taper[i][0] - taper[i - 1][0]) * (pos - taper[i - 1][1]) / (taper[i][1] - taper[i - 1][1]))) * 0.5f;
    return AudioControl::minGain;
}

void MeterProEditor::setGain (int i, float v)
{
    if (audio == nullptr || i < 0 || i >= audio->inputs()) return;
    audio->strip (i).gain = v;
    const int other = i ^ 1;
    if (audio->linked (i / 2) && other < audio->inputs()) audio->strip (other).gain = v;
}

void MeterProEditor::allInputs (bool on)
{
    for (int i = 0; i < audio->inputs(); ++i) audio->strip (i).on = on;
    audio->stripsChanged();
}

MeterProEditor::Strips MeterProEditor::strips() const
{
    const int all = audio != nullptr ? (audio->inputs() + 1) / 2 : 0;
    const float gap = menuOpen ? 6.0f : 10.0f, least = menuOpen ? 138.0f : 160.0f;
    const int fit = juce::jmax (1, (int) ((moduleW() + gap) / (least + gap))), pages = juce::jmax (1, (all + fit - 1) / fit);
    const int page = juce::jlimit (0, pages - 1, consolePage), count = juce::jlimit (1, fit, all - page * fit);
    // Con pocas entradas las tiras no se estiran de mas
    const float pair = juce::jmin (280.0f, (moduleW() - gap * (float) (juce::jmin (fit, all) - 1)) / (float) juce::jmax (1, juce::jmin (fit, all)));
    return { left, (pair - 4.0f) * 0.5f, gap, pair, page * fit * 2, juce::jmin (count * 2, (audio != nullptr ? audio->inputs() : 0) - page * fit * 2) };
}

juce::Rectangle<float> MeterProEditor::stripArea (int slot) const
{
    const auto s = strips();
    return { s.x + (float) (slot / 2) * (s.pair + s.gap) + (float) (slot % 2) * (s.w + 4.0f), stripTop, s.w, 244 };
}

juce::Rectangle<float> MeterProEditor::plateArea (int slot) const
{
    const auto r = stripArea (slot);
    const float w = r.getWidth() < 96 ? 47.0f : 68.0f;
    return { r.getRight() - w - (r.getWidth() < 74 ? 4.0f : 7.0f), plateTop, w, plateH };
}

float MeterProEditor::faderX (int slot) const { const auto p = plateArea (slot); return p.getX() + (p.getWidth() < 60 ? 30.0f : 41.0f); }

void MeterProEditor::consoleTags (float& x)
{
    const int n = audio->inputs();
    int on = 0;
    for (int i = 0; i < n; ++i) on += audio->strip (i).on.load() ? 1 : 0;
    auto key = [&] (const String& text, float w, bool lit, std::function<void()> go, const String& tip)
    {
        Hit h; h.area = { x, 14, w, 20 }; h.id = "key"; h.text = text; h.on = lit; h.action = std::move (go); h.tip = tip;
        hits.push_back (h);
        x += w + 5;
    };
    key ("TODAS", 64, n > 0 && on == n, [this] { allInputs (true); }, "Medir todas las entradas de la placa");
    key ("NINGUNA", 82, on == 0, [this] { allInputs (false); }, "Sacar todas, para elegir solo las que quieras");
    addTag (x, "MIDE " + String (on) + " DE " + String (n), nullptr);
    const auto s = strips();
    if (n > s.count)
    {
        auto turn = [this, n] (int d) { const auto t = strips(); const int per = juce::jmax (1, t.first > 0 ? t.first / juce::jmax (1, consolePage) : t.count), pages = (n + per - 1) / per; consolePage = juce::jlimit (0, pages - 1, consolePage + d); };
        key ("<", 24, false, [turn] { turn (-1); }, "Canales anteriores");
        key (">", 24, false, [turn] { turn (1); }, "Canales siguientes");
    }
}

void MeterProEditor::layoutConsole()
{
    const auto s = strips();
    auto button = [this] (Rect area, const String& text, const char* id, bool on, int index, std::function<void()> action, const String& tip)
    {
        Hit h; h.area = area; h.id = id; h.text = text; h.on = on; h.index = index; h.action = std::move (action); h.tip = tip;
        hits.push_back (h);
    };
    // En un par unido, los dos canales hacen lo mismo
    auto both = [this] (int i, std::function<void (AudioControl::Strip&)> f)
    {
        f (audio->strip (i));
        const int other = i ^ 1;
        if (audio->linked (i / 2) && other < audio->inputs()) f (audio->strip (other));
        audio->stripsChanged();
    };
    for (int k = 0; k < s.count; ++k)
    {
        const int i = s.first + k;
        const auto r = stripArea (k);
        const float pad = r.getWidth() < 74 ? 4.0f : 7.0f, w = r.getWidth() - 2 * pad, x = r.getX() + pad, kw = (w - 6) / 3;
        auto& t = audio->strip (i);
        const bool on = t.on.load(), mute = t.mute.load(), solo = t.solo.load();
        const int side = t.side.load();
        button ({ x, 47, w, 19 }, audio->inputName (i), "name", on, i, [both, i, on] { both (i, [on] (auto& q) { q.on = ! on; }); }, audio->inputName (i) + utf (on ? ": se mide. Clic para sacarla" : ": no se mide. Clic para sumarla"));
        button ({ x, 71, kw, 23 }, "S", "solo", solo, i, [both, i, solo] { both (i, [solo] (auto& q) { q.solo = ! solo; if (! solo) q.on = true; }); }, "Solo: mide solamente este canal");
        button ({ x + kw + 3, 71, kw, 23 }, "M", "mute", mute, i, [both, i, mute] { both (i, [mute] (auto& q) { q.mute = ! mute; }); }, "Mute: lo saca de la medida sin cortar el sonido");
        const bool tied = audio->linked (i / 2);
        button ({ x + 2 * kw + 6, 71, kw, 23 }, side == 1 ? "L" : (side == 2 ? "R" : "L+R"), "send", false, i,
                [this, i, side] { audio->strip (i).side = side == 1 ? 2 : (side == 2 ? 3 : 1); audio->stripsChanged(); }, tied ? utf ("Lado al que va. En un par estéreo, impar a L y par a R") : "Lado al que va: L, R o los dos");
        Hit f; f.type = Hit::fader; f.id = "fader" + String (i); f.index = i; f.area = plateArea (k); f.tip = "Ganancia de lo que se mide. Doble clic: 0 dB";
        hits.push_back (f);
        Hit n; n.type = Hit::number; n.id = "gain" + String (i); n.index = i; n.area = { r.getRight() - pad - 36, 262, 36, 15 }; n.text = format (n.id); n.tip = "Clic para escribir la ganancia";
        hits.push_back (n);

        if (k % 2 == 0 && i + 1 < audio->inputs())
        {
            const String pair = String (i + 1) + "-" + String (i + 2);
            button ({ r.getX(), 291, s.pair, 24 }, tied ? "STEREO " + pair : (s.pair < 170 ? "UNIR " : "UNIR EN STEREO ") + pair, "link", tied, i, [this, i, tied] { audio->setLinked (i / 2, ! tied); }, tied ? "Separar en dos canales mono" : "Unir como par stereo");
        }
    }
}

void MeterProEditor::drawConsoleStatic (juce::Graphics& g) const
{
    const auto& c = tintOf (proc);
    const auto s = strips();
    if (audio == nullptr || audio->inputs() == 0)
    {
        drawText (g, "NO HAY ENTRADAS", left + moduleW() / 2, 160, 14, c.text, 0);
        drawText (g, "Elegi la placa en MENU - AUDIO", left + moduleW() / 2, 184, 10, c.text, 0);
        return;
    }
    for (int k = 0; k < s.count; ++k)
    {
        const auto r = stripArea (k), p = plateArea (k);
        const bool on = audio->strip (s.first + k).on.load();
        g.setColour (well.withAlpha (0.45f)); g.fillRoundedRectangle (r, 4);
        g.setColour (on ? c.lit.withAlpha (0.8f) : c.line.withAlpha (0.55f)); g.drawRoundedRectangle (r.reduced (0.6f), 4, 1.2f);

        const float pad = r.getWidth() < 74 ? 4.0f : 7.0f;
        cells (g, Rect::leftTopRightBottom (r.getX() + pad, plateTop, p.getX() - 5, plateTop + plateH), true, c.dim);

        // Chapa del fader
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillRoundedRectangle (p.translated (0, 1.2f).expanded (0.6f), 2.5f);
        juce::ColourGradient beige (Colour (0xffd3ccbf), 0, p.getY(), Colour (0xffb9b2a4), 0, p.getBottom(), false);
        beige.addColour (0.6, Colour (0xffc6bfb1));
        g.setGradientFill (beige); g.fillRoundedRectangle (p, 2);
        juce::ColourGradient sheen (juce::Colours::white.withAlpha (0.22f), p.getX(), 0, juce::Colours::black.withAlpha (0.2f), p.getRight(), 0, false);
        sheen.addColour (0.12, juce::Colours::transparentWhite); sheen.addColour (0.88, juce::Colours::transparentBlack);
        g.setGradientFill (sheen); g.fillRoundedRectangle (p, 2);
        const float x = faderX (k);
        for (auto& t : taper)
        {
            const float y = faderY (t[0]);
            const bool zero = t[0] == 0.0f;
            g.setColour (zero ? Colour (0xff1d1a16) : Colour (0xff4b463e));
            g.fillRect (x - 10, y - (zero ? 0.75f : 0.35f), 20.0f, zero ? 1.5f : 0.7f);
            const String mark = t[0] <= AudioControl::minGain ? utf ("∞") : String (std::abs (juce::roundToInt (t[0])));
            if (t[0] <= AudioControl::minGain)
            {
                g.setColour (plateInk); g.drawEllipse (x - 21.5f, y - 1.8f, 3.6f, 3.6f, 0.8f); g.drawEllipse (x - 17.9f, y - 1.8f, 3.6f, 3.6f, 0.8f);
            }
            else if (t[0] != -60.0f) drawText (g, (t[0] > 0 ? "+" : "") + mark, x - 12, y, 6.3f, plateInk, 1);
        }
        const Rect slot (x - 1.8f, faderY (10) - 4, 3.6f, faderY (-90) - faderY (10) + 8);
        g.setColour (Colour (0xfff0eadd).withAlpha (0.7f)); g.fillRoundedRectangle (slot.expanded (0.4f).translated (0.7f, 0.7f), 2.2f);
        g.setColour (Colour (0xff0b0b0b)); g.fillRoundedRectangle (slot, 1.8f);
    }

    static const Colour soloLight (0xffff9a1c), muteLight (0xffff3c26);
    for (auto& h : hits)
    {
        if (h.id == "name") drawKey (g, h.area, fitted (h.text, h.area.getWidth() < 70 ? 7.5f : 9.0f, h.area.getWidth() - 14), h.on, h.area.getWidth() < 70 ? 7.5f : 9.0f, ledSide);
        else if (h.id == "solo") drawKey (g, h.area, h.text, h.on, 9, ledNone, &soloLight);
        else if (h.id == "mute") drawKey (g, h.area, h.text, h.on, 9, ledNone, &muteLight);
        else if (h.id == "send") drawKey (g, h.area, h.text, h.on, h.area.getWidth() < 22 ? 6.5f : 8.0f, ledNone);
        else if (h.id == "link") drawKey (g, h.area, h.text, h.on, 9, ledTop);
    }
}

void MeterProEditor::drawConsole (juce::Graphics& g)
{
    if (audio == nullptr || audio->inputs() == 0) return;
    const auto& c = tintOf (proc);
    const auto s = strips();
    const int iw = juce::jmax (8, juce::roundToInt (34.0f * cacheScale * scale())), ih = juce::roundToInt ((float) iw * 46.0f / 34.0f);
    if (capScaled.getWidth() != iw)
    {
        auto im = capImage;
        while (im.getWidth() / 2 >= iw) im = im.rescaled (im.getWidth() / 2, im.getHeight() / 2, juce::Graphics::highResamplingQuality);
        capScaled = im.rescaled (iw, ih, juce::Graphics::highResamplingQuality);
    }
    for (int k = 0; k < s.count; ++k)
    {
        const int i = s.first + k;
        const auto r = stripArea (k), p = plateArea (k);
        const auto& t = audio->strip (i);
        const float pad = r.getWidth() < 74 ? 4.0f : 7.0f, level = idleTicks > 15 ? silence : t.level.load(), top = idleTicks > 15 ? silence : t.peak.load(), gain = t.gain.load();
        {
            juce::Graphics::ScopedSaveState save (g);
            const bool live = audio->audible (i);
            if (! live) g.beginTransparencyLayer (0.4f);
            drawMeter (g, Rect::leftTopRightBottom (r.getX() + pad, plateTop, p.getX() - 5, plateTop + plateH), level, top, 60);
            if (! live) g.endTransparencyLayer();
        }
        g.drawImage (capScaled, Rect (faderX (k) - 15, faderY (gain) - 21, 34, 46));
        const float size = r.getWidth() < 74 ? 7.0f : 9.0f;
        drawText (g, level <= -150.0f ? String ("---") : String (level, 1), r.getX() + pad, 270, size, amber, -1);
        drawText (g, format ("gain" + String (i)), r.getRight() - pad, 270, size, std::abs (gain) > 0.04f ? c.lit : c.text, 1);
    }

    // Con un fader fuera de 0 dB, los dBu ya no son los de la placa
    bool moved = false;
    for (int i = 0; i < audio->inputs(); ++i) moved = moved || (audio->audible (i) && std::abs (audio->strip (i).gain.load()) > 0.04f);
    if (moved && ! menuOpen)
    {
        const float y = transportY() + 16;
        drawText (g, "GAIN", clockArea().getRight() + 10, y, 9, amber, -1);
    }
}
