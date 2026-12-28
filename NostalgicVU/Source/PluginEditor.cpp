#include "PluginEditor.h"
#include <BinaryData.h>

using juce::String;

namespace
{
    const juce::Colour ink { 0xff321706 }, red { 0xffb8260a }, cream { 0xffc9b083 }, amber { 0xffffab52 };
    constexpr float dialW = 1000.0f, dialH = 514.0f, pivotX = 500.0f, pivotY = 575.0f, radius = 440.0f;
    constexpr float knobZ = -2.08f, rowZ = -2.10f, pixelsPerInch = 60.0f;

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
      back2 (juce::ImageFileFormat::loadFrom (BinaryData::fondo2_jpg, (size_t) BinaryData::fondo2_jpgSize))
{
    setLookAndFeel (&look);
    setOpaque (true);
    syncScale();
    for (auto& a : angle) a = scale.angle (-140.0f);

    setResizable (true, true);
    applySize();
    if (resizableCorner != nullptr) resizableCorner->setAlpha (0.35f);
    startTimerHz (60);
}

NostalgicVUEditor::~NostalgicVUEditor()
{
    stopTimer();
    if (dragId != nullptr) proc.state.getParameter (dragId)->endChangeGesture();
    setLookAndFeel (nullptr);
}

// La ventana se ajusta sola: angosta con un medidor, ancha con dos
void NostalgicVUEditor::applySize()
{
    shownMeters = numMeters();
    const float w = frontW() * pixelsPerInch, h = frontH * pixelsPerInch, z = proc.zoom.load();
    auto* c = getConstrainer();
    c->setFixedAspectRatio (0.0);
    setResizeLimits (juce::roundToInt (w * 0.5f), juce::roundToInt (h * 0.5f), juce::roundToInt (w * 2.2f), juce::roundToInt (h * 2.2f));
    c->setFixedAspectRatio ((double) (w / h));
    setSize (juce::roundToInt (w * z), juce::roundToInt (h * z));
}

bool NostalgicVUEditor::fits() const
{
    return std::abs ((float) getWidth() / (float) juce::jmax (1, getHeight()) - frontW() / frontH) < 0.06f;
}

void NostalgicVUEditor::resized()
{
    // Si se cambia rápido entre uno y dos medidores, el host puede contestar tarde con el tamaño anterior.
    // Ese tamaño no se toma como una elección del usuario.
    if (shownMeters == numMeters() && fits()) proc.zoom.store (juce::jlimit (0.5f, 2.2f, unit() / pixelsPerInch));
    cacheKey = -1;
    resizedAt = juce::Time::getMillisecondCounter();
}

juce::Rectangle<float> NostalgicVUEditor::box (float x, float z, float w, float h) const
{
    return juce::Rectangle<float> (w * unit(), h * unit()).withCentre (at (x, z));
}

juce::Rectangle<float> NostalgicVUEditor::window (int m) const
{
    return box (numMeters() == 2 ? (m == 0 ? -3.97f : 3.97f) : 0.0f, 0.575f, 7.0f, 3.598f);
}

const char* NostalgicVUEditor::calId() const
{
    switch (proc.choice ("mode"))
    {
        case modeDBFS: return nullptr;      // 0 dBFS es un valor absoluto: no se calibra
        case modeSPL:  return "splcal";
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
    if (weight > 0) g.strokePath (p, juce::PathStrokeType (weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
    drawText (g, "Nostalgic", numMeters() == 2 ? 104.0f : 122.0f, 468, numMeters() == 2 ? 17.0f : 23.0f, ink.withAlpha (0.85f), 0.4f);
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
    g.drawLine ({ c + d * (0.07f * u), c + d * (0.235f * u) }, 0.04f * u);
}

// La carátula se elige acá y en ningún otro lado, para que nunca quede la del modo anterior
void NostalgicVUEditor::syncScale()
{
    if (scaleKey == viewKey()) return;
    scaleKey = viewKey();
    scale = makeScale (proc.choice ("mode"), proc.choice ("range"));
}

// Junta en una imagen todo lo que no se mueve. Los fondos se ajustan al tamaño de la ventana una sola
// vez; cambiar de modo o de cantidad de medidores solo dibuja la carátula nueva encima.
void NostalgicVUEditor::rebuild (float ps)
{
    const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * ps)), h = juce::jmax (1, juce::roundToInt ((float) getHeight() * ps));
    const bool moving = juce::Time::getMillisecondCounter() - resizedAt < 250;   // vista rápida mientras se arrastra

    if (scaled1.getWidth() != w || scaled1.getHeight() != h || (draft && ! moving))
    {
        draft = moving;
        auto fit = [w, h, moving] (const juce::Image& src)
        {
            juce::Image out (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
            juce::Graphics g (out);
            g.setImageResamplingQuality (moving ? juce::Graphics::lowResamplingQuality : juce::Graphics::highResamplingQuality);
            g.drawImage (src, juce::Rectangle<int> (w, h).toFloat());
            return out;
        };
        scaled1 = fit (back1);
        scaled2 = fit (back2);
    }

    juce::Image canvas = (numMeters() == 2 ? scaled2 : scaled1).createCopy();
    {
        juce::Graphics g (canvas);
        g.addTransform (juce::AffineTransform::scale (ps));
        for (int m = 0; m < numMeters(); ++m) drawDial (g, m);
    }

    cache = juce::NativeImageType().convert (canvas);   // queda lista en el formato de la pantalla
    cacheScale = ps;
    cacheKey = viewKey();
}

void NostalgicVUEditor::paint (juce::Graphics& g)
{
    const float ps = g.getInternalContext().getPhysicalPixelScaleFactor();
    syncScale();
    if (cacheKey != viewKey() || ! juce::approximatelyEqual (ps, cacheScale)) rebuild (ps);

    g.drawImageTransformed (cache, juce::AffineTransform::scale ((float) getWidth() / (float) cache.getWidth(),
                                                                 (float) getHeight() / (float) cache.getHeight()));

    for (int m = 0; m < numMeters(); ++m)
    {
        const auto led = window (m).getCentre().translated (2.835f * unit(), 0.616f * unit());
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

    // Pantalla: a la izquierda el modo, a la derecha el valor. Un clic abre el menú
    const float u = unit();
    const auto mid = at (displayX(), rowZ), cap = at (displayX(), -2.67f);
    const String name (modeName (proc.choice ("mode")));
    const float big = 0.30f * u;
    auto glow = [&] (const String& t, float x, float size)
    {
        drawText (g, t, x, mid.y, size, amber.withAlpha (0.12f), 0.10f * u);
        drawText (g, t, x, mid.y, size, amber, 0.0f);
    };
    if (showRangeTicks > 0)
        glow (name + "  " + shownText, mid.x - 0.08f * u, big * 0.82f);   // mientras se gira RANGE: modo y escala
    else
    {
        glow (name, mid.x - (name.length() > 3 ? 0.79f : (name.length() > 2 ? 0.88f : 1.0f)) * u, big);
    glow (shownText, mid.x + 0.44f * u, shownText.length() > 6 ? big * 0.72f : big);
    }
    juce::Path arrow;
    arrow.addTriangle (-0.085f * u, -0.045f * u, 0.085f * u, -0.045f * u, 0.0f, 0.065f * u);
    g.setColour (amber.withAlpha (0.85f));
    g.fillPath (arrow, juce::AffineTransform::translation (mid.x + 1.24f * u, mid.y));
    drawText (g, shownCaption, cap.x, cap.y, 0.155f * u, cream, 0.005f * u);

    const auto* id = calId();
    drawKnobPointer (g, calX(), knobZ, id != nullptr ? proc.state.getParameter (id)->getValue() : 0.5f);
    drawKnobPointer (g, rangeX(), knobZ, (float) proc.choice ("range") / 3.0f);
}

const char* NostalgicVUEditor::modeName (int m)
{
    static const char* names[] { "VU", "PPM", "dBFS", "SPL" };
    return names[juce::jlimit (0, 3, m)];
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
        default:      return num (proc.value ("cal"));
    }
}

String NostalgicVUEditor::lcdCaption() const
{
    if (showRangeTicks > 0) return "SCALE";
    switch (proc.choice ("mode"))
    {
        case modeDBFS: return "MAX  dBFS";
        case modeSPL:  return showCalTicks > 0 ? "REF  dB SPL" : "dB SPL";
        case modePPM:  return "PPM 4 = dBFS";
        default:       return "0 VU = dBFS";
    }
}

void NostalgicVUEditor::timerCallback()
{
    if (shownMeters != numMeters()) { misfitTicks = 0; applySize(); }
    else if (fits()) misfitTicks = 0;
    else if (++misfitTicks == 15 || misfitTicks == 60) applySize();   // insiste si el host quedó con otro tamaño

    const bool changed = scaleKey != viewKey();
    syncScale();
    if (changed || cacheKey != viewKey() || (draft && juce::Time::getMillisecondCounter() - resizedAt >= 250))
    {
        if (draft) cacheKey = -1;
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
        else v = juce::jmax (proc.reading (0), proc.reading (1));
        if (idle) v = -140.0f;

        const float target = scale.angle (v);
        // Con carátula nueva la aguja va directo a su lugar: el recorrido desde la escala anterior no significa nada
        angle[m] = changed ? target : angle[m] + (target - angle[m]) * (idle ? 0.10f : 0.65f);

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
        repaint (box (displayX(), -2.3f, 3.2f, 1.1f).toNearestInt());
        repaint (box (calX(), knobZ, 0.9f, 0.9f).toNearestInt());
    }
}

//==============================================================================
NostalgicVUEditor::Zone NostalgicVUEditor::zoneAt (juce::Point<float> p) const
{
    for (int m = 0; m < numMeters(); ++m) if (window (m).contains (p)) return dial;
    if (box (displayX(), -2.25f, 3.0f, 1.1f).contains (p)) return display;
    if (p.getDistanceFrom (at (calX(), knobZ)) < 0.6f * unit()) return calKnob;
    if (p.getDistanceFrom (at (rangeX(), knobZ)) < 0.6f * unit()) return rangeKnob;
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
    if (e.mods.isPopupMenu() || z == display) { showMenu(); return; }

    if (z == dial)
    {
        for (auto& m : proc.meters) m.maxPeak.store (0.0f);
        for (auto& l : ledTicks) l = 0;
    }
    else if (z == calKnob && calId() != nullptr)
    {
        dragging = z;
        dragId = calId();   // se recuerda por si el modo cambia por automatización mientras se arrastra
        dragStart = e.position.y;
        dragValue = proc.value (dragId);
        proc.state.getParameter (dragId)->beginChangeGesture();
        showCalTicks = 120;
    }
    else if (z == rangeKnob)
    {
        dragging = z;
        dragStart = e.position.y;
        dragValue = (float) proc.choice ("range");
        rangeTurned = false;
        showRangeTicks = 90;
    }
}

void NostalgicVUEditor::mouseDrag (const juce::MouseEvent& e)
{
    const float d = (dragStart - e.position.y) / unit();
    if (dragging == calKnob && dragId != nullptr)
    {
        const auto r = proc.state.getParameterRange (dragId);
        auto* p = proc.state.getParameter (dragId);
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (r.start, r.end, dragValue + d * (e.mods.isShiftDown() ? 1.0f : 6.0f))));
        showCalTicks = 120;
    }
    else if (dragging == rangeKnob)
    {
        // Avanza de a una posición. Pide pasar bien la mitad del recorrido para no quedar temblando entre dos
        const float wanted = juce::jlimit (0.0f, 3.0f, dragValue + d * 1.6f);
        const int now = proc.choice ("range");
        if (std::abs (wanted - (float) now) > 0.65f)
        {
            rangeTurned = true;
            setParam ("range", (float) juce::roundToInt (wanted));
        }
        showRangeTicks = 90;
    }
}

void NostalgicVUEditor::mouseUp (const juce::MouseEvent& e)
{
    if (dragging == calKnob && dragId != nullptr) proc.state.getParameter (dragId)->endChangeGesture();
    if (dragging == rangeKnob && ! rangeTurned && std::abs (e.getDistanceFromDragStartY()) < 8)
    {
        setParam ("range", (float) ((proc.choice ("range") + 1) % 4));
        showRangeTicks = 90;
    }
    dragging = none;
    dragId = nullptr;
}

void NostalgicVUEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto z = zoneAt (e.position);
    setMouseCursor (z == none || z == dial ? juce::MouseCursor::NormalCursor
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
    if (z == calKnob && calId() != nullptr)
    {
        nudge (calId(), dir * (e.mods.isShiftDown() ? 0.1f : 0.5f));
        showCalTicks = 90;
    }
    else if (z == rangeKnob && ! w.isInertial)
    {
        // Los touchpads y las ruedas suaves mandan muchos avisos chiquitos: se juntan hasta completar un paso
        const auto now = juce::Time::getMillisecondCounter();
        if (now - wheelAt > 300 || wheelSum * dir < 0.0f) wheelSum = 0.0f;
        wheelAt = now;
        wheelSum += juce::jlimit (-0.25f, 0.25f, w.deltaY);
        if (std::abs (wheelSum) >= 0.24f)
        {
            nudge ("range", dir);
            wheelSum = 0.0f;
        }
        showRangeTicks = 90;
    }
}

void NostalgicVUEditor::showMenu()
{
    const int mode = proc.choice ("mode"), meters = numMeters();
    juce::PopupMenu m, size;
    m.setLookAndFeel (&look);

    m.addSectionHeader (utf ("Medición"));
    const char* names[] { "VU  -  volumen promedio", "PPM  -  picos, estilo broadcast", "dBFS  -  nivel digital",
                          "SPL  -  presión sonora" };
    for (int i = 0; i < 4; ++i) m.addItem (10 + i, utf (names[i]), true, mode == i);

    m.addSectionHeader ("Medidores");
    m.addItem (20, "Uno", true, meters == 1);
    m.addItem (21, "Dos (L y R)", true, meters == 2);

    m.addSeparator();
    for (int pc : { 50, 75, 100, 125, 150, 200 })
        size.addItem (200 + pc, String (pc) + " %", true, std::abs (proc.zoom.load() * 100.0f - (float) pc) < 1.0f);
    m.addSubMenu (utf ("Tamaño"), size);
    m.addSeparator();
    m.addItem (1, "Nostalgic VU " JucePlugin_VersionString, false);

    m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this).withTargetScreenArea (localAreaToGlobal (box (displayX(), rowZ, 3.0f, 0.74f).toNearestInt())),
        [safe = juce::Component::SafePointer<NostalgicVUEditor> (this)] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r >= 200)      { safe->proc.zoom.store ((float) (r - 200) / 100.0f); safe->applySize(); }
            else if (r >= 20)  safe->setParam ("meters", (float) (r - 20));
            else if (r >= 10)  safe->setParam ("mode", (float) (r - 10));
        });
}

String NostalgicVUEditor::getTooltip()
{
    switch (zoneAt (getMouseXYRelative().toFloat()))
    {
        case display:   return utf ("Clic: elegir medición, medidores y tamaño");
        case calKnob:   return proc.choice ("mode") == modeDBFS ? utf ("0 dBFS es fijo: no se calibra")
                                                               : utf ("Calibración. Shift: ajuste fino. Doble clic: valor original");
        case rangeKnob: return utf ("Escala: normal, amplia, fina o mínima");
        case dial: case none: default: return {};
    }
}
