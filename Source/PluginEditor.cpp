#include "PluginEditor.h"
#include <BinaryData.h>

using juce::String;

namespace
{
    const juce::Colour ink { 0xff321706 }, red { 0xffb8260a }, cream { 0xffc9b083 }, amber { 0xffffab52 };
    constexpr float dialW = 1000.0f, dialH = 514.0f, pivotX = 500.0f, pivotY = 575.0f, radius = 440.0f;
    constexpr float knobZ = -2.16f, calX = 4.42f, rangeX = 6.02f, lcdX = 2.35f, rowZ = -2.22f;

    juce::Point<float> polar (float degrees, float r)
    {
        const float a = juce::degreesToRadians (degrees);
        return { pivotX + r * std::sin (a), pivotY - r * std::cos (a) };
    }
    String utf (const char* s) { return String::fromUTF8 (s); }
}

NostalgicVUEditor::NostalgicVUEditor (NostalgicVUProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      face (juce::Typeface::createSystemTypefaceFor (BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize)),
      back1 (juce::ImageFileFormat::loadFrom (BinaryData::fondo1_jpg, (size_t) BinaryData::fondo1_jpgSize)),
      back2 (juce::ImageFileFormat::loadFrom (BinaryData::fondo2_jpg, (size_t) BinaryData::fondo2_jpgSize)),
      lit   (juce::ImageFileFormat::loadFrom (BinaryData::encendido_jpg, (size_t) BinaryData::encendido_jpgSize))
{
    setOpaque (true);
    scale = makeScale (proc.choice ("mode"), proc.choice ("range"));
    for (auto& a : angle) a = scale.angle (proc.choice ("mode") == modeGR ? 0.0f : -140.0f);

    const int w = proc.editorWidth.load();
    setResizable (true, true);
    setResizeLimits (760, 280, 1900, 700);
    getConstrainer()->setFixedAspectRatio (19.0 / 7.0);
    setSize (w, juce::roundToInt ((float) w * 7.0f / 19.0f));
    if (resizableCorner != nullptr) resizableCorner->setAlpha (0.35f);
    startTimerHz (60);
}

NostalgicVUEditor::~NostalgicVUEditor() { stopTimer(); }

void NostalgicVUEditor::resized()
{
    proc.editorWidth.store (getWidth());
    cacheKey = -1;
}

juce::Rectangle<float> NostalgicVUEditor::box (float x, float z, float w, float h) const
{
    return juce::Rectangle<float> (w * unit(), h * unit()).withCentre (at (x, z));
}

juce::Rectangle<float> NostalgicVUEditor::window (int m) const
{
    return box (numMeters() == 2 ? (m == 0 ? -4.04f : 4.04f) : 0.0f, 1.02f, 7.0f, 3.598f);
}

const char* NostalgicVUEditor::calId() const
{
    switch (proc.choice ("mode"))
    {
        case modeDBFS: return nullptr;      // 0 dBFS es un valor absoluto: no se calibra
        case modeSPL:  return "splcal";
        case modeGR:   return "grtrim";
        default:       return "cal";
    }
}

//==============================================================================
void NostalgicVUEditor::drawText (juce::Graphics& g, const String& t, float x, float y, float height,
                                  juce::Colour c, float weight, float degrees) const
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::Font (juce::FontOptions (face).withPointHeight (height)), t, 0, 0);
    juce::Path p;
    ga.createPath (p);
    const float w = ga.getBoundingBox (0, -1, true).getWidth();
    p.applyTransform (juce::AffineTransform::translation (-w * 0.5f, height * 0.36f)
                          .rotated (juce::degreesToRadians (degrees)).translated (x, y));
    g.setColour (c);
    g.fillPath (p);
    if (weight > 0) g.strokePath (p, juce::PathStrokeType (weight));
}

void NostalgicVUEditor::drawDial (juce::Graphics& g, int m) const
{
    juce::Graphics::ScopedSaveState save (g);
    const auto w = window (m);
    g.reduceClipRegion (w.toNearestInt());
    g.addTransform (juce::AffineTransform::scale (w.getWidth() / dialW).translated (w.getX(), w.getY()));

    const float last = scale.angle (scale.major.back().value);
    const float redA = juce::jmin (last, std::isfinite (scale.red) ? scale.angle (scale.red) : last);
    auto isRed = [this] (float v) { return v > scale.red + 0.001f; };
    auto arc = [&g] (float from, float to, float r, float thick, juce::Colour c)
    {
        juce::Path p;
        p.addCentredArc (pivotX, pivotY, r, r, 0, juce::degreesToRadians (from), juce::degreesToRadians (to), true);
        g.setColour (c);
        g.strokePath (p, juce::PathStrokeType (thick));
    };
    auto tick = [&g] (float a, float r1, float r2, float thick, juce::Colour c)
    {
        g.setColour (c);
        g.drawLine ({ polar (a, r1), polar (a, r2) }, thick);
    };

    arc (-Scale::maxAngle, redA, radius, 5.0f, ink);
    if (last > redA) arc (redA - 0.2f, last + 0.25f, radius + 8.0f, 21.0f, red);

    for (auto v : scale.minor)
    {
        bool taken = false;
        for (auto& k : scale.major) taken = taken || std::abs (k.value - v) < 0.01f;
        if (! taken) tick (scale.angle (v), radius - 2, radius + 19, 2.8f, isRed (v) ? red : ink);
    }

    for (auto& k : scale.major)
    {
        const float a = scale.angle (k.value);
        const auto c = isRed (k.value) ? red : ink;
        const auto p = polar (a, radius + 60);
        tick (a, radius - 2, radius + 32, 6.0f, c);
        drawText (g, k.label, p.x, p.y, 36.0f, c, 1.4f, a * 0.55f);
    }

    if (scale.voltage)   // porcentaje de modulación bajo el arco
        for (int pc = 0; pc <= 100; pc += 10)
        {
            const float a = -48.0f + 96.0f * (float) pc / 100.0f / std::pow (10.0f, scale.hi / 20.0f);
            const auto p = polar (a, radius - 17);
            const float r = pc % 20 == 0 ? 4.2f : 2.6f;
            g.setColour (ink);
            g.fillEllipse (juce::Rectangle<float> (2 * r, 2 * r).withCentre (p));
            if (pc % 20 == 0)
            {
                const auto q = polar (a, radius - 42);
                drawText (g, String (pc), q.x, q.y, 18.0f, ink, 0.8f, a * 0.55f);
            }
        }

    if (scale.signs)
    {
        g.setColour (ink);
        g.fillRect (80.0f, 100.0f, 26.0f, 4.5f);
        g.setColour (red);
        g.fillRect (892.0f, 100.0f, 26.0f, 4.5f);
        g.fillRect (902.75f, 89.25f, 4.5f, 26.0f);
    }

    const String unitName (scale.unit);
    drawText (g, unitName, 500, 335, unitName.length() < 4 ? 64.0f : 48.0f, ink, 1.6f);
    drawText (g, "PEAK", 905, 394, 22.0f, ink, 0.8f);
    drawText (g, "Nostalgic", 104, 472, 17.0f, ink.withAlpha (0.8f), 0.3f);
    if (numMeters() == 2) drawText (g, m == 0 ? "L" : "R", 905, 468, 22.0f, ink, 0.8f);
}

void NostalgicVUEditor::drawNeedle (juce::Graphics& g, int m) const
{
    juce::Graphics::ScopedSaveState save (g);
    const auto w = window (m);
    g.reduceClipRegion (w.toNearestInt());
    g.addTransform (juce::AffineTransform::scale (w.getWidth() / dialW).translated (w.getX(), w.getY()));

    auto blade = [this, m] (float base, float tip, float from, float to)
    {
        juce::Path p;
        p.startNewSubPath (-base, -from); p.lineTo (-tip, -to); p.lineTo (tip, -to); p.lineTo (base, -from); p.closeSubPath();
        p.applyTransform (juce::AffineTransform::rotation (juce::degreesToRadians (angle[m])).translated (pivotX, pivotY));
        return p;
    };

    for (int i = 4; i >= 1; --i)   // sombra suave sobre el papel
    {
        auto s = blade (2.0f + 1.8f * (float) i, 1.0f + 1.8f * (float) i, 128.0f, 464.0f);
        s.applyTransform (juce::AffineTransform::translation (17.0f, 15.0f));
        g.setColour (juce::Colour (0xff3a1502).withAlpha (0.055f));
        g.fillPath (s);
    }

    g.setColour (juce::Colour (0xff1a0c05));
    g.fillPath (blade (3.6f, 1.5f, 111.0f, 466.0f));
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.strokePath (blade (0.5f, 0.3f, 114.0f, 460.0f), juce::PathStrokeType (0.6f));
}

void NostalgicVUEditor::drawKnobPointer (juce::Graphics& g, float x, float z, float prop) const
{
    const float a = juce::degreesToRadians (-140.0f + 280.0f * prop), u = unit();
    const auto c = at (x, z);
    const juce::Point<float> d (std::sin (a), -std::cos (a));
    g.setColour (juce::Colour (0xff1d1007));
    g.drawLine ({ c + d * (0.08f * u), c + d * (0.30f * u) }, 0.045f * u);
}

// Dibuja todo lo que no se mueve en una sola imagen, a la resolución real de la pantalla
void NostalgicVUEditor::rebuild (float ps)
{
    cacheScale = ps;
    cacheKey = proc.choice ("mode") * 100 + proc.choice ("range") * 10 + proc.choice ("meters");
    const int w = juce::roundToInt ((float) getWidth() * ps), h = juce::roundToInt ((float) getHeight() * ps);
    cache = (numMeters() == 2 ? back2 : back1).rescaled (w, h, juce::Graphics::highResamplingQuality)
                .convertedToFormat (juce::Image::RGB);
    if (cacheLit.getWidth() != w)
        cacheLit = lit.rescaled (w, h, juce::Graphics::highResamplingQuality).convertedToFormat (juce::Image::RGB);

    // convertedToFormat puede devolver la imagen original compartida: nunca se pinta encima de ella
    cache.duplicateIfShared();

    juce::Graphics g (cache);
    g.addTransform (juce::AffineTransform::scale (ps));
    {
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (box (-3.72f + (float) proc.choice ("mode"), rowZ, 0.98f, 0.66f).toNearestInt());
        g.drawImage (cacheLit, getLocalBounds().toFloat());
    }
    for (int m = 0; m < numMeters(); ++m) drawDial (g, m);
}

void NostalgicVUEditor::paint (juce::Graphics& g)
{
    const float ps = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int key = proc.choice ("mode") * 100 + proc.choice ("range") * 10 + proc.choice ("meters");
    if (cacheKey != key || ! juce::approximatelyEqual (ps, cacheScale)) rebuild (ps);

    g.drawImageTransformed (cache, juce::AffineTransform::scale ((float) getWidth() / (float) cache.getWidth(),
                                                                 (float) getHeight() / (float) cache.getHeight()));

    for (int m = 0; m < numMeters(); ++m)
    {
        const auto led = at (window (m).getCentreX() / unit() - 9.5f + 2.835f, 0.404f);
        if (ledTicks[m] > 0)
        {
            auto disc = [&g, led] (float d, juce::Colour in, juce::Colour out)
            {
                g.setGradientFill ({ in, led, out, led.translated (d * 0.5f, 0), true });
                g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (led));
            };
            disc (1.0f * unit(), juce::Colour (0xaaff3408), juce::Colour (0x00ff3408));   // resplandor
            disc (0.25f * unit(), juce::Colour (0xffffb27a), juce::Colour (0xfff01c04));
        }
        drawNeedle (g, m);
    }

    const float u = unit();
    const auto lcdPos = at (lcdX, rowZ), capPos = at (lcdX, -2.85f);
    float size = 0.36f * u;
    if (shownText.length() > 6) size *= 0.68f;
    drawText (g, shownText, lcdPos.x, lcdPos.y, size, amber.withAlpha (0.13f), 0.13f * u);
    drawText (g, shownText, lcdPos.x, lcdPos.y, size, amber, 0.0f);
    drawText (g, shownCaption, capPos.x, capPos.y, 0.185f * u, cream, 0.006f * u);

    if (const auto* id = calId())
        drawKnobPointer (g, calX, knobZ, proc.state.getParameter (id)->getValue());
    else
        drawKnobPointer (g, calX, knobZ, 0.5f);
    drawKnobPointer (g, rangeX, knobZ, (float) proc.choice ("range") * 0.5f);
}

//==============================================================================
String NostalgicVUEditor::lcdText() const
{
    const int mode = proc.choice ("mode");
    auto num = [] (float v) { return (v > 0.04f ? "+" : "") + String (std::abs (v) < 0.05f ? 0.0f : v, 1); };

    if (showRangeTicks > 0) return scale.name;
    if (showCalTicks > 0 && calId() != nullptr) return mode == modeSPL ? String (proc.value ("splcal"), 1) : num (proc.value (calId()));

    float v = juce::jmax (proc.reading (0), proc.reading (1));
    switch (mode)
    {
        case modeDBFS:
        {
            const float p = gainToDb (juce::jmax (proc.meters[0].maxPeak.load(), proc.meters[1].maxPeak.load()));
            return p < -99.0f ? String ("---") : num (p);
        }
        case modeSPL: return v < 20.0f ? String ("---") : String (v, 1);
        case modeGR:  return proc.linked.load() ? num (juce::jmin (proc.reading (0), proc.reading (1))) : String ("NO LINK");
        default:      return num (proc.value ("cal"));
    }
}

String NostalgicVUEditor::lcdCaption() const
{
    const int link = proc.choice ("link");
    if (showRangeTicks > 0) return "RANGE";
    switch (proc.choice ("mode"))
    {
        case modeDBFS: return "MAX  dBFS";
        case modeSPL:  return showCalTicks > 0 ? "REF  dB SPL" : "dB SPL";
        case modeGR:   return showCalTicks > 0 ? "TRIM  dB" : "LINK  " + (link == 0 ? String ("AUTO") : String (link));
        case modePPM:  return "PPM 4 = dBFS";
        default:       return "0 VU = dBFS";
    }
}

void NostalgicVUEditor::timerCallback()
{
    const int mode = proc.choice ("mode");
    const int key = mode * 100 + proc.choice ("range") * 10 + proc.choice ("meters");
    if (key != cacheKey)
    {
        scale = makeScale (mode, proc.choice ("range"));
        repaint();
    }

    const auto blocks = proc.blocks.load();
    idleTicks = blocks == lastBlocks ? idleTicks + 1 : 0;
    lastBlocks = blocks;
    const bool idle = idleTicks > 15;   // el host dejó de procesar: las agujas vuelven a reposo

    for (int m = 0; m < 2; ++m)
    {
        float v;
        if (numMeters() == 2) v = proc.reading (m);
        else v = mode == modeGR ? juce::jmin (proc.reading (0), proc.reading (1))
                                : juce::jmax (proc.reading (0), proc.reading (1));
        if (idle) v = mode == modeGR ? 0.0f : -140.0f;

        const float target = scale.angle (v);
        angle[m] += (target - angle[m]) * (idle ? 0.10f : 0.65f);

        bool hit = proc.meters[m].peakFlag.exchange (false);
        if (numMeters() == 1 && m == 0) hit = proc.meters[1].peakFlag.exchange (false) || hit;
        ledTicks[m] = hit ? 60 : juce::jmax (0, ledTicks[m] - 1);

        const int on = ledTicks[m] > 0 ? 1 : 0;
        if (m < numMeters() && (std::abs (angle[m] - drawn[m]) > 0.02f || on != ledDrawn[m]))
        {
            drawn[m] = angle[m];
            ledDrawn[m] = on;
            repaint (window (m).toNearestInt());
        }
    }

    showCalTicks = juce::jmax (0, showCalTicks - 1);
    showRangeTicks = juce::jmax (0, showRangeTicks - 1);
    const float cal = calId() != nullptr ? proc.value (calId()) : 0.0f;
    const auto t = lcdText(), c = lcdCaption();
    if (t != shownText || c != shownCaption || ! juce::approximatelyEqual (cal, shownCal))
    {
        shownText = t; shownCaption = c; shownCal = cal;
        repaint (box (lcdX, -2.5f, 2.6f, 1.4f).toNearestInt());
        repaint (box (calX, knobZ, 1.0f, 1.0f).toNearestInt());
    }
}

//==============================================================================
NostalgicVUEditor::Zone NostalgicVUEditor::zoneAt (juce::Point<float> p) const
{
    for (int i = 0; i < 5; ++i)
        if (box (-3.72f + (float) i, rowZ, 0.96f, 0.64f).contains (p)) return (Zone) (button0 + i);
    if (box (lcdX, rowZ, 2.1f, 0.8f).contains (p)) return lcd;
    if (box (lcdX, -2.86f, 2.1f, 0.4f).contains (p)) return lcdLabel;
    if (p.getDistanceFrom (at (calX, knobZ)) < 0.6f * unit()) return calKnob;
    if (p.getDistanceFrom (at (rangeX, knobZ)) < 0.6f * unit()) return rangeKnob;
    if (box (7.55f, -2.4f, 1.4f, 1.5f).contains (p)) return metersSwitch;
    return none;
}

void NostalgicVUEditor::setParam (const char* id, float v)
{
    auto* p = proc.state.getParameter (id);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (v));
    p->endChangeGesture();
}

void NostalgicVUEditor::nudge (const char* id, float amount)
{
    const auto r = proc.state.getParameterRange (id);
    setParam (id, juce::jlimit (r.start, r.end, proc.value (id) + amount));
}

void NostalgicVUEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto z = zoneAt (e.position);
    if (e.mods.isPopupMenu() || z == lcdLabel) { showMenu(); return; }

    if (z >= button0 && z <= button4) setParam ("mode", (float) (z - button0));
    else if (z == metersSwitch) setParam ("meters", (float) (1 - proc.choice ("meters")));
    else if (z == lcd)
    {
        if (proc.choice ("mode") == modeGR && proc.linked.load())
        {
            // Pone la aguja en 0: descuenta la ganancia de compensación del compresor
            setParam ("grtrim", juce::jlimit (-24.0f, 24.0f, -0.5f * (proc.rawGainChange (0) + proc.rawGainChange (1))));
            showCalTicks = 90;
        }
        for (auto& m : proc.meters) m.maxPeak.store (0.0f);
        for (auto& l : ledTicks) l = 0;
    }
    else if (z == calKnob && calId() != nullptr)
    {
        dragging = z;
        dragStart = e.position.y;
        dragValue = proc.value (calId());
        proc.state.getParameter (calId())->beginChangeGesture();
        showCalTicks = 120;
    }
    else if (z == rangeKnob) { dragging = z; dragStart = e.position.y; dragValue = (float) proc.choice ("range"); }
}

void NostalgicVUEditor::mouseDrag (const juce::MouseEvent& e)
{
    const float d = (dragStart - e.position.y) / unit();
    if (dragging == calKnob && calId() != nullptr)
    {
        const auto r = proc.state.getParameterRange (calId());
        auto* p = proc.state.getParameter (calId());
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (r.start, r.end, dragValue + d * (e.mods.isShiftDown() ? 1.0f : 6.0f))));
        showCalTicks = 120;
    }
    else if (dragging == rangeKnob)
    {
        const int v = juce::jlimit (0, 2, juce::roundToInt (dragValue + d * 1.4f));
        if (v != proc.choice ("range")) setParam ("range", (float) v);
        showRangeTicks = 90;
    }
}

void NostalgicVUEditor::mouseUp (const juce::MouseEvent& e)
{
    if (dragging == calKnob && calId() != nullptr) proc.state.getParameter (calId())->endChangeGesture();
    if (dragging == rangeKnob && ! e.mouseWasDraggedSinceMouseDown())
    {
        setParam ("range", (float) ((proc.choice ("range") + 1) % 3));
        showRangeTicks = 90;
    }
    dragging = none;
}

void NostalgicVUEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto z = zoneAt (e.position);
    setMouseCursor (z == none ? juce::MouseCursor::NormalCursor
                              : (z == calKnob || z == rangeKnob ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::PointingHandCursor));
}

void NostalgicVUEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (zoneAt (e.position) == calKnob && calId() != nullptr)
    {
        auto* p = proc.state.getParameter (calId());
        setParam (calId(), p->convertFrom0to1 (p->getDefaultValue()));
        showCalTicks = 90;
    }
}

void NostalgicVUEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto z = zoneAt (e.position);
    if (juce::approximatelyEqual (w.deltaY, 0.0f)) return;
    const float dir = w.deltaY > 0 ? 1.0f : -1.0f;
    if (z == calKnob && calId() != nullptr) { nudge (calId(), dir * (e.mods.isShiftDown() ? 0.1f : 0.5f)); showCalTicks = 90; }
    else if (z == rangeKnob) { nudge ("range", dir); showRangeTicks = 90; }
}

void NostalgicVUEditor::showMenu()
{
    juce::PopupMenu m, link, size;
    const int current = proc.choice ("link");
    link.addItem (100, utf ("Automático"), true, current == 0);
    for (int i = 1; i <= 8; ++i) link.addItem (100 + i, String (i), true, current == i);
    for (int pc : { 75, 100, 125, 150 })
        size.addItem (200 + pc, String (pc) + " %", true, std::abs (getWidth() - 1140 * pc / 100) < 3);
    m.addSubMenu (utf ("Enlace para reducción de ganancia"), link);
    m.addSubMenu (utf ("Tamaño de la ventana"), size);
    m.addSeparator();
    m.addItem (1, "Nostalgic VU 1.0.0", false);

    m.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
        [safe = juce::Component::SafePointer<NostalgicVUEditor> (this)] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r >= 200) safe->setSize (1140 * (r - 200) / 100, juce::roundToInt (420.0f * (float) (r - 200) / 100.0f));
            else if (r >= 100) safe->setParam ("link", (float) (r - 100));
        });
}

String NostalgicVUEditor::getTooltip()
{
    const int mode = proc.choice ("mode");
    switch (zoneAt (getMouseXYRelative().toFloat()))
    {
        case button0: return utf ("VU: volumen promedio, 300 ms");
        case button1: return utf ("PPM: picos, sube rápido y baja lento");
        case button2: return utf ("dBFS: nivel digital, 0 es el máximo");
        case button3: return utf ("SPL: presión sonora. Calíbralo con un sonómetro");
        case button4: return utf ("GR: reducción de ganancia. Pon otro Nostalgic VU antes del compresor");
        case lcd:     return mode == modeGR ? utf ("Clic: pone la aguja en 0 (descuenta el make-up)") : utf ("Clic: borra el pico máximo");
        case lcdLabel: return utf ("Clic: enlace y tamaño");
        case calKnob: return mode == modeDBFS ? utf ("0 dBFS es fijo: no se calibra") : utf ("Calibración. Shift: ajuste fino. Doble clic: valor original");
        case rangeKnob: return utf ("Escala: normal, amplia o fina");
        case metersSwitch: return utf ("Uno o dos medidores");
        case none: default: return {};
    }
}
