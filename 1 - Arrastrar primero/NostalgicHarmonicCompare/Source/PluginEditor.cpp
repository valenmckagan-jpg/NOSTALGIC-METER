#include "PluginEditor.h"
#include <BinaryData.h>

using juce::Colour; using juce::String;

namespace
{
    const Colour lit (0xff58c4ff), soft (0xffc4e4f8), amber (0xffffa22c), white (0xffffffff), off (0xff9fb6c4), red (0xffff5a45), night (0xff0b1116), line (0xff28546e), pit (0xff05080a), green (0xff4dff6e);
    const Colour inks[] { Colour (0xff58c4ff), Colour (0xffffa22c), Colour (0xffff5fa8), Colour (0xff4dff6e) };
    String u (const char* s) { return String::fromUTF8 (s); }
    String letter (int i) { return String::charToString ((juce::juce_wchar) ('A' + i)); }
    String db (double v) { return v < -290.0 ? String ("---") : String (std::abs (v) < 0.05 ? 0.0 : v, 1); }
    String plain (double v) { return std::abs (v - std::round (v)) < 0.05 ? String (juce::roundToInt (v)) : String (v, 1); }
    bool isEven (int n) { return n % 2 == 0; }
    String kind (int n) { return "H" + String (n) + (isEven (n) ? " PAR" : " IMPAR"); }
    const int blocks[] { 512, 1024, 2048, 4096, 8192, 16384, 32768, 65536 };
    const juce::StringArray overlaps { "0%", "50%", "75%", "87.5%" }, tilts { "0", "3", "4.5", "6" };
    juce::StringArray averages() { return { "SIN AVG", u ("RÁPIDA"), "MEDIA", "LENTA", "INFINITO" }; }
    enum { left, centre, right };
}

HarmonicCompareEditor::HarmonicCompareEditor (HarmonicCompareProcessor& p) : AudioProcessorEditor (p), proc (p),
    face (juce::Typeface::createSystemTypefaceFor (BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize))
{
    setLookAndFeel (&look);
    skins[0] = juce::ImageCache::getFromMemory (BinaryData::negro_jpg, BinaryData::negro_jpgSize);
    skins[1] = juce::ImageCache::getFromMemory (BinaryData::aluminio_jpg, BinaryData::aluminio_jpgSize);
    setOpaque (true);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio (1120.0 / 753.0);
    setResizeLimits (672, 452, 2240, 1506);
    applySize();
    seenLoads = proc.loads.load();
    proc.engine.active.store (true);
    proc.engine.start();
    startTimerHz (30);
}

HarmonicCompareEditor::~HarmonicCompareEditor()
{
    stopTimer(); editor.reset();
    proc.engine.active.store (false);
    proc.engine.cancelCapture();
    proc.engine.stop();
    setLookAndFeel (nullptr);
}

void HarmonicCompareEditor::applySize()
{
    float z = proc.zoom.load();
    if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())      // que siempre entre en la pantalla
        z = juce::jmin (z, (float) d->userArea.getWidth() * 0.95f / 1120.0f, (float) d->userArea.getHeight() * 0.86f / 753.0f);
    z = juce::jmax (0.6f, z);
    if (std::abs (z - scale()) > 0.01f) setSize (juce::roundToInt (1120.0f * z), juce::roundToInt (753.0f * z));
}

void HarmonicCompareEditor::resized() { editor.reset(); panelSkin = -1; if (getWidth() > 600) proc.zoom.store (juce::jlimit (0.6f, 2.0f, scale())); }

//======================================================================= estado
double HarmonicCompareEditor::toneNow() const { return HarmonicCompareProcessor::link().connected() ? proc.exactTone() : external; }

void HarmonicCompareEditor::timerCallback()
{
    if (seenLoads != proc.loads.load()) { seenLoads = proc.loads.load(); zoom = {}; ++edits; applySize(); repaint(); }

    Spectrum captured;
    if (proc.engine.takeCapture (captured) && capturingSlot >= 0)
    {
        auto& c = proc.captures[(size_t) capturingMode][(size_t) capturingSlot];
        c = {}; c.used = true; c.data = std::move (captured); c.tone = capturingTone; c.offset = proc.config.offset;
        c.noiseFrom = proc.config.from; c.noiseTo = proc.config.to;
        if (zoom.on) { c.from = zoom.from; c.to = zoom.to; }
        c.measure();
        selected = target = capturingSlot;
        for (int i = 1; i < HarmonicCompareProcessor::slots; ++i)      // la próxima captura va al siguiente lugar libre
            if (const int s = (capturingSlot + i) % HarmonicCompareProcessor::slots; ! capture (s).used) { target = s; break; }
        capturingSlot = -1; ++edits; proc.changed(); repaint();
    }

    const bool fresh = proc.engine.latest (live, liveVersion);
    if (fresh)
    {
        liveAt = juce::Time::getMillisecondCounter();
        auto& l = HarmonicCompareProcessor::link();
        external = 0.0;
        if (! l.connected() && live.valid())         // tono de otra fuente: se busca el pico más alto
        {
            int best = 0; for (int k = 2; k < (int) live.main.size() - 1; ++k) if (live.main[(size_t) k] > live.main[(size_t) best]) best = k;
            if (best > 0 && toDb (live.main[(size_t) best]) > -90.0)
            {
                double s = 0.0, m = 0.0; for (int k = juce::jmax (1, best - 2); k <= juce::jmin ((int) live.main.size() - 1, best + 2); ++k) { s += live.main[(size_t) k]; m += k * (double) live.main[(size_t) k]; }
                external = m / s * live.binWidth();
            }
        }
        measureLive();
    }
    const bool connected = HarmonicCompareProcessor::link().connected();
    if (fresh || proc.engine.isCapturing() || connected != wasConnected) repaint();
    wasConnected = connected;
}

void HarmonicCompareEditor::measureLive()
{
    liveHarmonics = harmonicMode() ? measureHarmonics (live, toneNow()) : Harmonics();
    liveNoise = harmonicMode() ? Noise() : measureNoise (live, proc.config.from, proc.config.to);
}

double HarmonicCompareEditor::referenceTone() const
{
    const auto& c = capture (selected);
    const double t = c.used && c.tone > 0.0 && ! showGenerator ? c.tone : toneNow();
    return t > 0.0 ? t : 1000.0;
}

HarmonicCompareEditor::Axis HarmonicCompareEditor::matched (Axis a, double tone) const
{
    if (byOrder() && tone > 0.0) { const double k = tone / referenceTone(); a.from *= k; a.to *= k; }
    return a;
}

HarmonicCompareEditor::Axis HarmonicCompareEditor::fullAxis() const
{
    Axis a; const auto& c = proc.config; a.top = c.top; a.bottom = c.bottom;
    if (byOrder()) { a.from = 0.0; a.to = 12.0 * referenceTone(); }
    else { a.log = true; a.from = c.from; a.to = juce::jmax (a.from * 1.5, juce::jmin (c.to, nyquist())); a.y1 = 426.0f; }
    return a;
}

HarmonicCompareEditor::Axis HarmonicCompareEditor::axis() const
{
    auto a = fullAxis();
    if (zoom.on) { a.from = zoom.from; a.to = zoom.to; a.top = zoom.top; a.bottom = zoom.bottom; a.y0 = 158.0f; a.y1 = 440.0f; if (a.log && a.from <= 0.0) a.from = 1.0; }
    return a;
}

void HarmonicCompareEditor::setTone (double f)
{
    if (f <= 0.0) return;
    HarmonicCompareProcessor::link().tone.store (juce::jlimit (1.0, nyquist() * 0.9999, f));
    if (byOrder()) zoom.on = false;
    live = {}; measureLive(); saved();
}

void HarmonicCompareEditor::setMode (int m) { if (m == proc.config.mode) return; proc.engine.cancelCapture(); capturingSlot = -1; proc.config.mode = m; zoom.on = false; live = {}; measureLive(); saved(); }

void HarmonicCompareEditor::startCapture()
{
    if (proc.engine.isCapturing()) { proc.engine.cancelCapture(); capturingSlot = -1; repaint(); return; }
    capturingSlot = target; capturingMode = proc.config.mode; capturingTone = harmonicMode() ? toneNow() : 0.0;
    // Ruido y tonos muy graves necesitan promediar más la banda de graves
    const bool deep = ! harmonicMode() || Grid::usesLow (capturingTone, juce::jmax (8000.0, proc.sampleRate()), proc.config.fft.block);
    proc.engine.capture (deep ? 8 : 1); repaint();
}

void HarmonicCompareEditor::calibrate()
{
    auto& c = proc.config;
    if (c.offset != 0.0) c.offset = 0.0;
    else if (liveHarmonics.seen[0]) c.offset = (double) HarmonicCompareProcessor::link().level.load() - liveHarmonics.level[0];
    saved();
}

//======================================================================= dibujo
void HarmonicCompareEditor::text (const String& s, float x, float baseline, float size, Colour c, int align)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::Font (juce::FontOptions (face)).withPointHeight (size), s, x, baseline);
    if (align != left) ga.moveRangeOfGlyphs (0, -1, -width (s, size) * (align == right ? 1.0f : 0.5f), 0.0f);
    g->setColour (c); ga.draw (*g);
}

float HarmonicCompareEditor::width (const String& s, float size) const
{
    return juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (face)).withPointHeight (size), s);
}

void HarmonicCompareEditor::rounded (Rect r, float radius, Colour fill, Colour edge, float thickness)
{
    if (! fill.isTransparent()) { g->setColour (fill); g->fillRoundedRectangle (r, radius); }
    if (! edge.isTransparent()) { g->setColour (edge); g->drawRoundedRectangle (r.reduced (thickness * 0.5f), radius, thickness); }
}

void HarmonicCompareEditor::button (Rect r, const String& s, std::function<void()> f, const String& tip, float size, Colour ring)
{
    const bool over = r.contains (mouse);
    g->setGradientFill (juce::ColourGradient (Colour (over ? 0xff646a6e : 0xff54585c), 0, r.getY(), Colour (0xff2b2e31), 0, r.getBottom(), false));
    g->fillRoundedRectangle (r, 5.0f);
    rounded (r, 5.0f, {}, ring.isTransparent() ? Colour (0xff101112) : ring);
    text (s, r.getCentreX(), r.getCentreY() + size * 0.36f, size, Colour (0xffe8edf0), centre);
    hit (r, std::move (f), tip);
}

float HarmonicCompareEditor::field (float x, float baseline, const String& label, const String& value, std::function<void()> f, const String& tip, float size)
{
    text (label, x, baseline, size, soft);
    const float a = x + width (label, size) + 7.0f, w = width (value, size);
    text (value, a, baseline, size, amber);
    g->setColour (amber.withAlpha (0.6f)); const float dash[] { 3.0f, 2.5f }; g->drawDashedLine ({ a, baseline + 4.0f, a + w, baseline + 4.0f }, dash, 2);
    hit (Rect (x - 4.0f, baseline - 16.0f, a + w - x + 8.0f, 26.0f), std::move (f), tip);
    return a + w + 15.0f;
}

void HarmonicCompareEditor::paint (juce::Graphics& graphics)
{
    if (panelSkin != proc.config.skin)
    {
        panelSkin = proc.config.skin;
        const float px = juce::jmax (1.0f, (float) graphics.getInternalContext().getPhysicalPixelScaleFactor());
        panel = juce::Image (juce::Image::RGB, juce::roundToInt ((float) getWidth() * px), juce::roundToInt ((float) getHeight() * px), false);
        juce::Graphics p (panel); p.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
        p.drawImage (skins[panelSkin], panel.getBounds().toFloat());
    }
    graphics.drawImage (panel, getLocalBounds().toFloat());

    g = &graphics; hits.clear();
    graphics.addTransform (juce::AffineTransform::scale (scale()));
    const bool dark = proc.config.skin == 0;
    text ("HARMONIC COMPARE", 1072, 700, 15, dark ? Colour (0xffa9a8a4) : Colour (0xff1c1b19), right);
    drawHeader();
    if (proc.generator.load()) drawRole();
    else
    {
        drawPlot();
        if (showGenerator && ! zoom.on) drawGenerator(); else drawCards();
        if (showConfig) drawConfig();
    }
    g = nullptr;
}

void HarmonicCompareEditor::drawHeader()
{
    auto& c = proc.config; auto& l = HarmonicCompareProcessor::link();
    const bool gen = proc.generator.load();
    text ("FFT", 62, 43, 17, Colour (0xffe8f4fb));
    auto tab = [&] (Rect r, const String& s, bool on, std::function<void()> f, const String& tip)
    {
        rounded (r, 4, on ? Colour (0xff142a38) : night, on ? lit : line);
        text (s, r.getCentreX(), 41.5f, 12, on ? lit : Colour (0xffa9c0ce), centre); hit (r, std::move (f), tip);
    };
    if (! gen)
    {
        tab ({ 127, 23, 139, 28 }, u ("ARMÓNICOS"), c.mode == 0, [this] { setMode (0); }, u ("Mide la distorsión armónica con el tono"));
        tab ({ 272, 23, 86, 28 }, "RUIDO", c.mode == 1, [this] { setMode (1); }, u ("Mide el ruido que agrega el plugin, con el generador en silencio"));
        tab ({ 364, 23, 102, 28 }, "EN VIVO", showLive, [this] { showLive = ! showLive; repaint(); }, u ("Muestra u oculta la señal de este momento, en blanco"));
    }
    tab ({ gen ? 127.0f : 472.0f, 23, 146, 28 }, gen ? "GENERADOR" : "ANALIZADOR", gen, [this]
    {
        proc.generator.store (! proc.generator.load()); showConfig = false; HarmonicCompareProcessor::link().on.store (false); saved();
    }, u ("Función de esta copia: GENERADOR va antes del plugin a medir, ANALIZADOR va después"));

    const bool there = l.connected(), sameRate = std::abs (l.generatorRate.load() - proc.sampleRate()) < 1.0;
    String s; Colour lamp;
    if (gen) { s = l.on.load() ? (l.silence.load() ? "SILENCIO" : "SONANDO") : "APAGADO"; lamp = l.on.load() ? green : Colour (0xff5a4a20); }
    else if (! there) { s = external > 0.0 && c.mode == 0 ? "TONO EXTERNO" : "SIN GENERADOR"; lamp = external > 0.0 ? amber : red; }
    else if (! l.on.load()) { s = "GENERADOR OFF"; lamp = amber; }
    else if (! sameRate) { s = "OTRO MUESTREO"; lamp = red; }
    else { s = "CALIBRADO"; lamp = green; }
    g->setColour (lamp.withAlpha (0.25f)); g->fillEllipse (629, 28, 18, 18); g->setColour (lamp); g->fillEllipse (632.5f, 31.5f, 11, 11);
    text (s, 651, 41.5f, 11, soft);
    rounded ({ 806, 22, 150, 30 }, 5, pit, Colour (0xff2a2c2e));
    const double fs = proc.sampleRate();
    text (fs > 0 ? plain (fs / 1000.0) + " kHz" : String ("---"), 816, 41.5f, 11.5f, amber);
    text ("|", 889, 41.5f, 11.5f, lit, centre); text ("CH " + String (c.channel == 0 ? "L" : (c.channel == 1 ? "R" : "L+R")), 946, 41.5f, 11.5f, amber, right);
    if (! gen) hit ({ 806, 22, 150, 30 }, [this] { proc.config.channel = (proc.config.channel + 1) % 3; saved(); }, u ("Canal que se analiza: L, R o L+R"));
    if (gen) { button ({ 964, 22, 94, 30 }, "MENU", [this] { mainMenu(); }); return; }
    button ({ 964, 22, 94, 30 }, "CONFIG", [this] { showConfig = ! showConfig; repaint(); }, u ("Bloque, overlap, AVG, ventana, curva y escala"), 12, showConfig ? lit : Colour());

    // Segunda fila
    const auto ring = inks[target];
    const bool busy = proc.engine.isCapturing();
    const Rect cap (889, 62, 169, 32);
    if (zoom.on)
    {
        text ("ZOOM", 62, 83, 13, lit);
        float x = 130;
        auto z = [&] (const char* label, double v, bool hz, std::function<void (double)> set)
        {
            const float at = x; const auto value = hz ? hertz (v) : plain (v) + " dBFS";
            x = field (x, 82, u (label), value, [this, at, value, set] { editNumber ({ at, 64, 130, 26 }, value, set); }, u ("Clic para escribir el valor"), 10.5f) - 3.0f;
        };
        z ("DESDE", zoom.from, true, [this] (double v) { if (v >= 0 && v < zoom.to * 0.999) zoom.from = v; });
        z ("HASTA", zoom.to, true, [this] (double v) { if (v > zoom.from) zoom.to = juce::jmin (v, fullAxis().to); });
        z ("MÁX", zoom.top, false, [this] (double v) { if (v > zoom.bottom + 2) zoom.top = juce::jmin (v, 40.0); });
        z ("MÍN", zoom.bottom, false, [this] (double v) { if (v < zoom.top - 2) zoom.bottom = juce::jmax (v, -300.0); });
        button ({ 762, 62, 98, 32 }, "VER TODO", [this] { zoom.on = false; repaint(); }, u ("Vuelve al gráfico completo (también con doble clic)"), 11.5f);
        const Rect zone (866, 62, 192, 32);
        button (zone, busy ? "CANCELAR  " + String (juce::roundToInt (proc.engine.captureProgress() * 100)) + "%" : "CAPTURAR ZONA EN " + letter (target), [this] { startCapture(); }, u ("Captura solo la zona que se ve"), 11, ring);
        return;
    }
    float x = 62;
    if (harmonicMode()) x = field (x, 82, "TONO", there ? (l.on.load() ? hertz (proc.exactTone()) : hertz (proc.exactTone())) : (external > 0 ? hertz (external) : String ("---")), [this] { showGenerator = ! showGenerator; repaint(); }, u ("Abre o cierra el generador de tono"));
    else x = field (x, 82, "TONO", "OFF", [this] { showGenerator = ! showGenerator; repaint(); }, u ("En modo Ruido el generador entrega silencio. Clic para abrirlo"));
    const float bx = x;
    x = field (x, 82, "BLOQUE", String (c.fft.block), [this, bx] { juce::StringArray o; int at = 0; for (int i = 0; i < 8; ++i) { o.add (String (blocks[i])); if (blocks[i] == proc.config.fft.block) at = i; } menu (o, at, [this] (int i) { proc.config.fft.block = blocks[i]; saved(); }, { bx, 64, 120, 26 }); }, u ("Tamaño de bloque del FFT"));
    const float ox = x;
    x = field (x, 82, "OVERLAP", overlaps[c.fft.overlap], [this, ox] { menu (overlaps, proc.config.fft.overlap, [this] (int i) { proc.config.fft.overlap = i; saved(); }, { ox, 64, 120, 26 }); }, u ("Más overlap: imagen más fluida, más uso de procesador"));
    const float ax = x;
    x = field (x, 82, "AVG", averages()[c.fft.average], [this, ax] { menu (averages(), proc.config.fft.average, [this] (int i) { proc.config.fft.average = i; saved(); }, { ax, 64, 110, 26 }); }, u ("Velocidad de respuesta del análisis"));
    const float cx = x;
    x = field (x, 82, "CURVA", tilts[c.tilt] + " dB/OCT", [this, cx] { menu (tilts, proc.config.tilt, [this] (int i) { proc.config.tilt = i; proc.changed(); repaint(); }, { cx, 64, 130, 26 }); }, u ("Inclina el dibujo. No cambia los valores medidos"));
    if (harmonicMode()) field (x, 82, "VISTA", c.view == 0 ? "H1 A H10" : "COMPLETA", [this] { proc.config.view ^= 1; zoom.on = false; proc.changed(); repaint(); }, u ("H1 a H10, o todo el rango de frecuencias"));
    else field (x, 82, "RANGO", hertz (c.from) + " A " + hertz (juce::jmin (c.to, nyquist())), [this] { showConfig = true; repaint(); }, u ("Se cambia en CONFIG, con DESDE y HASTA"), x > 640 ? 10.0f : 11.0f);
    button (cap, busy ? "CANCELAR  " + String (juce::roundToInt (proc.engine.captureProgress() * 100)) + "%" : "CAPTURAR EN " + letter (target), [this] { startCapture(); }, u ("Mide y guarda. Toca una tarjeta para elegir dónde"), 12, ring);
    if (busy) { g->setColour (ring.withAlpha (0.35f)); g->fillRoundedRectangle (cap.reduced (2).withWidth (juce::jmax (4.0f, 165.0f * proc.engine.captureProgress())), 4); }
}

juce::Path HarmonicCompareEditor::trace (const Spectrum& s, double offset, const Axis& a, bool lowOnly, double from, double to) const
{
    juce::Path p; if (! s.valid()) return p;
    const double nyq = lowOnly ? Grid::lowLimit (s.fs) : s.fs * 0.5, tilt = proc.config.tiltDb();
    const int weighting = harmonicMode() ? 0 : proc.config.weighting;
    bool started = false;
    for (float x = 104.0f; x <= 1052.0f; x += 1.0f)
    {
        const double f0 = juce::jmax (0.0, a.f (x - 0.5f)), f1 = a.f (x + 0.5f), f = 0.5 * (f0 + f1);
        if (byOrder() && ! lowOnly && f1 < Window::lobe (s.window) * s.binWidth()) continue;      // la continua no es un armónico
        if (f1 > nyq || (to > from && (f < from || f > to))) { if (started) break; continue; }
        double d = toDb (s.column (f0, f1, lowOnly)) + offset;
        if (tilt > 0.0 && f > 0.0) d += tilt * std::log2 (f / 1000.0);
        if (weighting && f > 0.0) d += toDb (weighting == 1 ? Weighting::a (f) : Weighting::itu (f));
        const float y = juce::jlimit (a.y0 - 6.0f, a.y1 + 6.0f, a.y (d));
        if (started) p.lineTo (x, y); else { p.startNewSubPath (x, y); started = true; }
    }
    return p;
}

const juce::Path& HarmonicCompareEditor::cached (int id, const Spectrum& s, double offset, const Axis& a, bool lowOnly, double from, double to)
{
    auto& c = traces[(size_t) id];
    const std::array<double, 16> key { a.from, a.to, a.top, a.bottom, a.y0, a.y1, a.log ? 1.0 : 0.0, offset, lowOnly ? 1.0 : 0.0, from, to, (double) proc.config.tilt,
                                       (double) (proc.config.mode * 100 + proc.config.view * 10 + proc.config.weighting), id % 5 == 4 ? (double) liveVersion : 0.0, (double) edits, s.fs + s.size };
    if (key != c.key) { c.key = key; c.path = trace (s, offset, a, lowOnly, from, to); }
    return c.path;
}

void HarmonicCompareEditor::drawPlot()
{
    const auto a = axis(); const bool h = harmonicMode(), columns = h && proc.config.view == 0 && ! zoom.on;
    const auto& link = HarmonicCompareProcessor::link();

    // Cuadrícula
    const double range = a.top - a.bottom; double step = 24.0;
    for (double q : { 1.0, 2.0, 3.0, 6.0, 10.0, 12.0, 20.0, 24.0, 30.0, 48.0 }) if (range / q <= (zoom.on ? 11.5 : 9.0)) { step = q; break; }
    if (! zoom.on && std::fmod (range + 0.01, 24.0) < 0.1) step = range > 100.0 ? 24.0 : 12.0;
    g->setColour (line.withAlpha (0.65f));
    const double firstDb = std::floor (a.top / step + 1.0e-6) * step;
    for (double d = firstDb; d >= a.bottom - 0.01; d -= step) g->fillRect (Rect (104, a.y (d) - 0.5f, 948, 1));
    juce::Array<std::pair<double, String>> marks;
    if (columns) for (int k = 0; k <= 12; ++k) g->fillRect (Rect (a.x (k * a.to / 12.0) - 0.5f, a.y0, 1, a.y1 - a.y0));
    else if (a.log && a.to / a.from > 8.0)
    {
        for (double dec = std::pow (10.0, std::floor (std::log10 (a.from))); dec < a.to; dec *= 10.0)
            for (int k = 1; k < 10; ++k)
            {
                const double f = dec * k; if (f < a.from * 0.999 || f > a.to) continue;
                g->setColour (line.withAlpha (k == 1 ? 0.75f : 0.28f)); g->fillRect (Rect (a.x (f) - 0.5f, a.y0, 1, a.y1 - a.y0));
                if (k == 1 || (a.to / a.from < 300.0 && (k == 2 || k == 5))) marks.add ({ f, hertz (f) });
            }
        if (marks.isEmpty() || a.x (marks.getLast().first) < 990.0f) marks.add ({ a.to, hertz (a.to) });
    }
    else
    {
        double s = std::pow (10.0, std::floor (std::log10 ((a.to - a.from) / 4.0)));
        while ((a.to - a.from) / s > 9.0) s *= (std::fmod (std::log10 (s) + 100.0001, 1.0) < 0.05 ? 2.0 : (std::fmod (std::log10 (s) + 100.0001, 1.0) < 0.4 ? 2.5 : 2.0));
        for (double f = std::ceil (a.from / s) * s; f <= a.to; f += s) { g->setColour (line.withAlpha (0.6f)); g->fillRect (Rect (a.x (f) - 0.5f, a.y0, 1, a.y1 - a.y0)); marks.add ({ f, hertz (f) }); }
    }
    g->setColour (line); g->drawRect (Rect (104, a.y0, 948, a.y1 - a.y0), 1.0f);
    for (double d = firstDb; d >= a.bottom - 0.01; d -= step) text (String (juce::roundToInt (d)), 97, a.y (d) + 4, 10.5f, std::abs (d) < 0.01 ? red : soft, right);
    for (auto& m : marks) { const float x = a.x (m.first), w = width (m.second, 10.5f) * 0.5f; text (m.second, juce::jlimit (104.0f + w - 6.0f, 1058.0f - w, x), a.y1 + 18.0f, 10.5f, soft, centre); }

    // Curvas
    {
        juce::Graphics::ScopedSaveState keep (*g);
        g->reduceClipRegion (Rect (104, a.y0 - 4, 949, a.y1 - a.y0 + 4).toNearestInt());
        const bool playing = ! h || (link.connected() ? link.on.load() : external > 0.0);
        auto lowOnly = [&] (const Spectrum& s, double tone) { return h && proc.config.view == 0 && tone > 0.0 && s.valid() && Grid::usesLow (tone, s.fs, s.size); };
        auto draw = [&] (int i, bool main)
        {
            const auto& c = capture (i); if (! c.used || ! c.visible) return;
            const auto& p = cached (i, c.data, c.offset, matched (a, c.tone), lowOnly (c.data, c.tone), c.from, c.to);
            if (main && ! p.isEmpty())
            {
                auto area = p; const auto b = p.getBounds(); area.lineTo (b.getRight(), a.y1 + 7); area.lineTo (b.getX(), a.y1 + 7); area.closeSubPath();
                g->setColour (inks[i].withAlpha (0.12f)); g->fillPath (area);
            }
            g->setColour (inks[i].withAlpha (main ? 1.0f : 0.65f)); g->strokePath (p, juce::PathStrokeType (main ? 1.8f : 1.3f, juce::PathStrokeType::curved));
        };
        for (int i = 0; i < HarmonicCompareProcessor::slots; ++i) if (i != selected) draw (i, false);
        draw (selected, true);
        if (showLive && live.valid() && (playing || ! h || proc.config.view == 1))
        {
            g->setColour (white.withAlpha (capture (selected).used && capture (selected).visible ? 0.55f : 0.9f));
            g->strokePath (cached (4, live, proc.config.offset, matched (a, toneNow()), lowOnly (live, toneNow())), juce::PathStrokeType (1.2f, juce::PathStrokeType::curved));
        }

        if (h)      // puntos de los armónicos
        {
            auto dots = [&] (const Harmonics& m, double offset, Colour c, double from, double to)
            {
                const auto axis = matched (a, m.tone);
                for (int n = 2; n <= m.inside; ++n)
                {
                    const double f = m.tone * n; if (! m.seen[(size_t) n - 1] || f < axis.from || f > axis.to || (to > from && (f < from || f > to))) continue;
                    const double d = m.level[(size_t) n - 1] + offset + proc.config.tiltDb() * std::log2 (f / 1000.0);
                    if (d < a.bottom || d > a.top) continue;
                    const Rect r = Rect (10, 10).withCentre ({ axis.x (f), a.y (d) });
                    g->setColour (c); g->fillEllipse (r); g->setColour (Colour (0xff101214)); g->drawEllipse (r, 1.5f);
                }
            };
            for (int i = 0; i < HarmonicCompareProcessor::slots; ++i) if (i != selected && capture (i).used && capture (i).visible) dots (capture (i).harmonics, capture (i).offset, inks[i], capture (i).from, capture (i).to);
            if (capture (selected).used) { if (capture (selected).visible) dots (capture (selected).harmonics, capture (selected).offset, inks[selected], capture (selected).from, capture (selected).to); }
            else if (showLive && playing) dots (liveHarmonics, proc.config.offset, white, 0, 0);
        }
    }

    if (! h && ! zoom.on)      // referencia de 16 y 24 bits
        for (auto [d, s] : { std::pair<double, const char*> { -98.1, "16 BIT" }, { -146.2, "24 BIT" } })
            if (d < a.top && d > a.bottom + 6)
            {
                const float dash[] { 6, 5 }; g->setColour (white.withAlpha (0.5f)); g->drawDashedLine ({ 104, a.y (d), 1052, a.y (d) }, dash, 2);
                rounded ({ 980, a.y (d) - 9, 68, 18 }, 3, night); text (s, 1014, a.y (d) + 4, 11, white, centre);
            }

    if (h)      // lo que no entra en el muestreo
    {
        const auto& shown = capture (selected);
        const double limit = shown.used && ! showGenerator ? shown.data.fs * 0.5 : nyquist();
        if (limit < a.to * 0.999)
        {
            const float x = juce::jmax (104.0f, a.x (limit));
            g->setColour (Colour (0x73a01c10).withAlpha (0.28f)); g->fillRect (Rect (x, a.y0, 1052 - x, a.y1 - a.y0));
            const float dash[] { 6, 5 }; g->setColour (red); g->drawDashedLine ({ x, a.y0, x, a.y1 }, dash, 2, 1.5f);
            if (1052 - x > 200) text ("FUERA DEL MUESTREO", 1046, a.y0 + 18, 11, Colour (0xffff8a78), right);
        }
        if (columns) drawHarmonicLabels (a);
        if (liveHarmonics.tone > 0.0 && ! liveHarmonics.valid() && liveHarmonics.inside == 0 && live.valid())
            text (u ("BLOQUE CHICO PARA ESTE TONO: SÚBELO EN CONFIG"), 578, a.y0 + 24, 11.5f, amber, centre);
    }
    if (zoom.on) drawZoomExtras (a);
    else if (! showConfig)      // ayuda para armar la medición
    {
        const float y = a.y0 + 150;
        if (! link.connected() && (! h || external <= 0.0))
        {
            rounded ({ 268, y - 34, 620, 84 }, 7, night.withAlpha (0.94f), amber);
            text ("FALTA EL GENERADOR", 578, y - 8, 14, amber, centre);
            text (u ("Agrega otra copia de este plugin antes del que quieres medir,"), 578, y + 14, 11, soft, centre);
            text (u ("y en esa copia toca ANALIZADOR para que pase a GENERADOR."), 578, y + 34, 11, soft, centre);
        }
        else if (link.connected() && ! link.on.load() && ! showGenerator)
        {
            const Rect r (398, y - 26, 360, 56); rounded (r, 7, night.withAlpha (0.94f), amber);
            text ("GENERADOR APAGADO", 578, y - 3, 13, amber, centre); text (u ("Clic aquí para abrirlo y encenderlo"), 578, y + 17, 11, soft, centre);
            hit (r, [this] { showGenerator = true; repaint(); });
        }
    }

    // Zona que se está marcando y lectura del cursor
    if (drag == Drag::area)
    {
        const auto r = Rect (dragFrom, dragTo).getIntersection ({ 104, a.y0, 948, a.y1 - a.y0 });
        g->setColour (lit.withAlpha (0.15f)); g->fillRect (r); g->setColour (white); g->drawRect (r, 1.3f);
    }
    if (inPlot (mouse) && ! showConfig && drag != Drag::slider)
    {
        const auto s = hertz (a.f (mouse.x)) + "   " + String (a.d (mouse.y), 1) + " dBFS";
        const float w = width (s, 10.5f) + 14.0f, y = a.y0 + (zoom.on ? 26.0f : 6.0f);
        rounded ({ 1046 - w, y, w, 19 }, 3, night.withAlpha (0.9f)); text (s, 1039, y + 13.5f, 10.5f, white, right);
    }
}

void HarmonicCompareEditor::drawHarmonicLabels (const Axis& a)
{
    const auto& c = capture (selected); const bool useLive = ! c.used;
    const auto& m = useLive ? liveHarmonics : c.harmonics; const double offset = useLive ? proc.config.offset : c.offset;
    const Colour ink = useLive ? white : inks[selected];
    const double tone = referenceTone(), limit = useLive || showGenerator ? nyquist() : c.data.fs * 0.5;
    const bool same = m.tone > 0.0 && (useLive || c.visible);
    for (int n = 1; n <= Harmonics::count; ++n)
    {
        const float x = a.x (tone * n); const bool enters = tone * n < limit, e = isEven (n);
        text (n == 1 ? String ("TONO") : "H" + String (n), x, 419, 11.5f, Colour (0xffe8f4fb), centre);
        if (! enters) { rounded ({ x - 39, 425, 78, 16 }, 3, {}, Colour (0xff8a3a30), 1); text ("NO ENTRA", x, 437, 10, Colour (0xffff8a78), centre); continue; }
        if (n == 1) text ("FUND.", x, 437, 10, soft, centre);
        else { rounded ({ x - 29, 425, 58, 16 }, 3, e ? Colour (0xff9ccfee) : Colour(), e ? Colour (0xff9ccfee) : Colour (0xff5f8ba5), 1); text (e ? "PAR" : "IMPAR", x, 437, 10, e ? night : Colour (0xffd8f0ff), centre); }
        text (hertz (tone * n), x, 456, tone * 10 >= 10000 ? 9.5f : 10.0f, soft, centre);
        if (! same || n > m.inside) continue;
        const double d = m.level[(size_t) n - 1] + offset;
        if (! m.seen[(size_t) n - 1]) continue;
        const float y = juce::jlimit (a.y0 + 12.0f, a.y1 - 3.0f, a.y (d + proc.config.tiltDb() * std::log2 (tone * n / 1000.0)) + 4.0f);
        const auto s = db (d); const float w = width (s, 11.5f);
        g->setColour (night.withAlpha (0.72f)); g->fillRoundedRectangle (x + 7, y - 12, w + 5, 15, 3);
        text (s, x + 9, y, 11.5f, ink);
    }
}

void HarmonicCompareEditor::drawZoomExtras (const Axis& a)
{
    // Vista completa en miniatura
    auto full = fullAxis(); full.y0 = 104; full.y1 = 144;
    rounded ({ 104, 104, 948, 40 }, 3, night, line, 1);
    {
        juce::Graphics::ScopedSaveState keep (*g); g->reduceClipRegion (105, 105, 946, 38);
        const bool h = harmonicMode();
        auto mini = [&] (int id, const Spectrum& s, double offset, double tone, Colour c) { g->setColour (c); g->strokePath (cached (id, s, offset, matched (full, tone), h && proc.config.view == 0 && tone > 0 && s.valid() && Grid::usesLow (tone, s.fs, s.size)), juce::PathStrokeType (1.0f)); };
        for (int i = 0; i < HarmonicCompareProcessor::slots; ++i) if (capture (i).used && capture (i).visible && ! capture (i).zoned()) mini (5 + i, capture (i).data, capture (i).offset, capture (i).tone, inks[i].withAlpha (0.8f));
        if (showLive && live.valid()) mini (9, live, proc.config.offset, toneNow(), white.withAlpha (0.4f));
    }
    const float x0 = juce::jlimit (104.0f, 1052.0f, full.x (juce::jmax (a.from, full.log ? full.from : 0.0))), x1 = juce::jlimit (x0 + 2.0f, 1052.0f, full.x (a.to));
    g->setColour (pit.withAlpha (0.62f)); g->fillRect (Rect (104, 104, x0 - 104, 40)); g->fillRect (Rect (x1, 104, 1052 - x1, 40));
    rounded ({ x0, 103, x1 - x0, 42 }, 3, lit.withAlpha (0.1f), white, 1.6f);
    g->setColour (white); for (float x : { x0, x1 }) g->fillRoundedRectangle (x - 2.5f, 115, 5, 18, 2.5f);
    const float dash[] { 4, 4 }; g->setColour (Colour (0xff5f8ba5)); g->drawDashedLine ({ x0, 146, 104, 158 }, dash, 2); g->drawDashedLine ({ x1, 146, 1052, 158 }, dash, 2);

    if (! harmonicMode()) return;
    // Pico de cada armónico en todas las capturas
    struct Peak { float y; Colour c; String s; bool main; };
    for (int n = 1; n <= Harmonics::count; ++n)
    {
        std::vector<Peak> peaks; float x = 0;
        auto add = [&] (const Harmonics& m, double offset, Colour c, const String& name, bool main, double from, double to)
        {
            const auto axis = matched (a, m.tone);
            const double f = m.tone * n; if (n > m.inside || ! m.seen[(size_t) n - 1] || f < axis.from || f > axis.to || (to > from && (f < from || f > to))) return;
            const double d = m.level[(size_t) n - 1] + offset, shown = d + proc.config.tiltDb() * std::log2 (f / 1000.0);
            if (shown > a.top || shown < a.bottom) return;
            x = axis.x (f); peaks.push_back ({ a.y (shown), c, name + "  " + db (d) + " dB", main });
        };
        bool any = false;
        for (int i = 0; i < HarmonicCompareProcessor::slots; ++i) if (const auto& c = capture (i); c.used && c.visible) { any = true; add (c.harmonics, c.offset, inks[i], letter (i), i == selected, c.from, c.to); }
        if (! any && showLive) add (liveHarmonics, proc.config.offset, white, "", true, 0, 0);
        if (peaks.empty()) continue;
        std::sort (peaks.begin(), peaks.end(), [] (const Peak& p, const Peak& q) { return p.y < q.y; });
        text (n == 1 ? String ("TONO") : kind (n), juce::jlimit (160.0f, 990.0f, x), 176, 12, white, centre);
        const bool flip = x > 920; float last = 164;
        for (auto& p : peaks)
        {
            const float y = juce::jmax (p.y, last + 20.0f), w = width (p.s, 11) + 14.0f, rx = flip ? x - 22 - w : x + 22; last = y;
            g->setColour (p.c.withAlpha (0.7f)); g->drawLine (flip ? x - 5 : x + 5, p.y, flip ? x - 22 : x + 22, y, 1.0f);
            rounded ({ rx, y - 8.5f, w, 17 }, 3, night, p.c.withAlpha (p.main ? 1.0f : 0.45f), 1); text (p.s, rx + 7, y + 4, 11, p.c);
        }
    }
}

void HarmonicCompareEditor::drawCards()
{
    const bool h = harmonicMode();
    for (int i = 0; i < HarmonicCompareProcessor::slots; ++i)
    {
        const auto& c = capture (i); const Rect r (62.0f + (float) i * 251.0f, 470, 243, 142); const float x = r.getX() + 11, e = r.getRight() - 11;
        const bool sel = selected == i, showsLive = ! c.used && i == target && live.valid();
        rounded (r, 6, night, sel ? inks[i] : (i == target ? inks[i].withAlpha (0.5f) : Colour (0xff34566a)), sel ? 2.0f : 1.0f);
        hit (r, [this, i] { selected = target = i; repaint(); }, u ("Clic: elegir. Doble clic: cambiar el nombre. Clic derecho: borrar"), [this, i] { cardMenu (i); });
        rounded ({ x, 479, 24, 24 }, 3, c.used && ! c.visible ? inks[i].withAlpha (0.45f) : inks[i]); text (letter (i), x + 12, 496, 13, night, centre);
        if (! c.used && ! showsLive) { text (u ("VACÍA"), x + 33, 496, 12.5f, Colour (0xff8fa6b4)); if (i == target) text (u ("Toca CAPTURAR"), x, 530, 11, off); continue; }
        auto name = c.used ? proc.names[(size_t) i] : String ("EN VIVO");
        float nameSize = 12.5f; while (nameSize > 9.6f && width (name, nameSize) > (c.used ? 146 : 186)) nameSize -= 0.5f;
        while (name.length() > 3 && width (name, nameSize) > (c.used ? 146 : 186)) name = name.dropLastCharacters (1);
        text (name, x + 33, 496, nameSize, c.used ? inks[i].withAlpha (c.visible ? 1.0f : 0.45f) : white);
        if (c.used)
        {
            const Rect sw (e - 36, 482, 36, 18); const bool on = c.visible;
            rounded (sw, 9, on ? inks[i] : Colour (0xff1b2126), on ? Colour() : Colour (0xff5f7482), 1.2f);
            g->setColour (on ? night : off); g->fillEllipse (on ? sw.getRight() - 16 : sw.getX() + 2, 484, 14, 14);
            hit (sw.expanded (5), [this, i] { auto& k = capture (i); k.visible = ! k.visible; proc.changed(); repaint(); }, on ? u ("Apagar esta captura en el gráfico") : u ("Prender esta captura en el gráfico"), [this, i] { cardMenu (i); });
        }
        rounded ({ x, 507, 168, 36 }, 5, pit, Colour (0xff2a2d30), 1);
        auto row = [&] (const String& l, const String& v, float y) { text (l, x, y, 11, soft); text (v, e, y, 11, white, right); };
        const auto& m = c.used ? c.harmonics : liveHarmonics; const auto& n = c.used ? c.noise : liveNoise;
        const double offset = c.used ? c.offset : proc.config.offset;
        const auto thd = m.valid() ? String (m.thd, m.thd < 0.0995 ? 4 : (m.thd < 9.95 ? 3 : 2)) + " %" : String ("---");
        const auto total = n.silent() ? String ("SILENCIO") : db (n.total + offset);

        const double ratio = zoom.on && byOrder() && m.tone > 0.0 ? m.tone / referenceTone() : 1.0;
        const double z0 = zoom.on ? zoom.from * ratio : c.from, z1 = zoom.on ? zoom.to * ratio : c.to;
        if (z1 > z0)      // datos de la zona: el pico más alto que hay adentro
        {
            const auto& s = c.used ? c.data : live;
            double best = -300, at = 0; int order = 0;
            const bool lowBand = h && m.tone > 0 && Grid::usesLow (m.tone, s.fs, s.size);
            const auto& d = lowBand ? s.low : s.main; const double w = lowBand ? s.lowWidth() : s.binWidth();
            for (int k = juce::jmax (1, (int) std::ceil (z0 / w)); k < (int) d.size() && k * w <= z1; ++k) if (toDb (d[(size_t) k]) > best) { best = toDb (d[(size_t) k]); at = k * w; }
            if (h && m.tone > 0) for (int q = 1; q <= m.inside; ++q) if (std::abs (at - q * m.tone) < 1.6 * w) { order = q; best = m.level[(size_t) q - 1]; at = q * m.tone; }
            text (db (best + offset), x + 9, 533, 23, white); text ("dBFS", e, 530, 12, Colour (0xffe8f4fb), right);
            row ("PICO MAYOR", order == 1 ? String ("TONO") : (order ? kind (order) : String ("SIN ORDEN")), 560); row ("FRECUENCIA", hertz (at), 580);
            if (h) row ("THD TOTAL", thd, 600); else row ("RUIDO TOTAL", total, 600);
            continue;
        }
        if (h)
        {
            text (thd, x + 9, 533, 23, white); text ("THD", e, 530, 13, Colour (0xffe8f4fb), right);
            row ("PRINCIPAL", m.order[0] ? kind (m.order[0]) : String ("NINGUNO"), 559);
            row ("LE SIGUEN", m.order[1] ? "H" + String (m.order[1]) + (m.order[2] ? ", H" + String (m.order[2]) : String()) : String ("---"), 575);
            if (m.valid() && m.thd > 0.0)
            {
                const int ev = juce::roundToInt (m.even * 100); const float w = 221, q = juce::jlimit (3.0f, w - 6.0f, w * (float) m.even); const Colour k = c.used ? inks[i] : white;
                rounded ({ x, 581, q, 7 }, 2, k); rounded ({ x + q + 3, 581, w - q - 3, 7 }, 2, {}, k, 1);
                text ("PARES " + String (ev) + "%", x, 602, 10.5f, ev >= 50 ? white : off); text ("IMPARES " + String (100 - ev) + "%", e, 602, 10.5f, ev >= 50 ? off : white, right);
            }
            else text (u ("SIN DISTORSIÓN MEDIBLE"), x, 602, 10.5f, off);
        }
        else
        {
            text (total, x + 9, n.silent() ? 531 : 533, n.silent() ? 17 : 23, white); text ("dBFS", e, 530, 12, Colour (0xffe8f4fb), right);
            const bool itu = proc.config.weighting == 2;
            row (itu ? "ITU-R 468" : "PONDERADO A", n.silent() ? String ("---") : db ((itu ? n.weightedItu : n.weightedA) + offset) + (itu ? " dBq" : " dBA"), 558);
            row ("ZUMBIDO", n.hum > 0 ? String (juce::roundToInt (n.hum)) + " Hz  " + db (n.humLevel + offset) : String ("NO"), 573.5f);
            row (u ("SEÑAL/RUIDO"), n.silent() ? String ("---") : String ((double) HarmonicCompareProcessor::link().level.load() - n.total - offset, 1) + " dB", 589);
            row ("EQUIVALE A", n.silent() ? String ("---") : String (juce::jmax (0.0, (-n.total - offset - 1.76) / 6.02), 1) + " BITS", 604);
        }
    }
}

void HarmonicCompareEditor::drawConfig()
{
    auto& c = proc.config;
    const Rect box (520, 60, 538, 552); g->setColour (juce::Colours::black.withAlpha (0.5f)); g->fillRoundedRectangle (box.expanded (5), 10);
    rounded (box, 7, night, lit); hit (box, [] {});
    text (u ("CONFIGURACIÓN"), 538, 86, 15, lit);
    button ({ 1008, 66, 36, 26 }, "X", [this] { showConfig = false; repaint(); }, "Cerrar");
    float y = 103;
    auto row = [&] (const String& label, const juce::StringArray& o, int current, std::function<void (int)> set)
    {
        text (label, 538, y + 9, 11, soft); const float w = (502.0f - 4.0f * (float) (o.size() - 1)) / (float) o.size();
        for (int i = 0; i < o.size(); ++i)
        {
            const Rect r (538 + (float) i * (w + 4), y + 15, w, 27); const bool on = i == current;
            rounded (r, 4, on ? lit : Colour (r.contains (mouse) ? 0xff1d2f3c : 0xff14202a)); text (o[i], r.getCentreX(), r.getCentreY() + 4, o.size() > 6 ? 10.5f : 11.0f, on ? night : soft, centre);
            hit (r, [set, i] { set (i); });
        }
        y += 51;
    };
    juce::StringArray sizes; int at = 7; for (int i = 0; i < 8; ++i) { sizes.add (String (blocks[i])); if (blocks[i] == c.fft.block) at = i; }
    row (u ("TAMAÑO DE BLOQUE"), sizes, at, [this] (int i) { proc.config.fft.block = blocks[i]; saved(); });
    row ("OVERLAP", overlaps, c.fft.overlap, [this] (int i) { proc.config.fft.overlap = i; saved(); });
    row ("VELOCIDAD DE RESPUESTA, AVG", averages(), c.fft.average, [this] (int i) { proc.config.fft.average = i; saved(); });
    row ("VENTANA", { "HANN", "BLACKMAN-H", "FLAT TOP" }, c.fft.window, [this] (int i) { proc.config.fft.window = i; saved(); });
    row ("CURVA dB/OCT", tilts, c.tilt, [this] (int i) { proc.config.tilt = i; proc.changed(); repaint(); });
    row (u ("PONDERACIÓN DEL RUIDO"), { "PLANA", "A", "ITU 468" }, c.weighting, [this] (int i) { proc.config.weighting = i; proc.changed(); repaint(); });
    row (u ("AMPLITUD MÍNIMA, PROFUNDIDAD DE BITS"), { "16 BIT", "20 BIT", "24 BIT", "32 BIT" }, std::abs (c.bottom - Config::bottomFor (c.bits)) < 0.01 ? c.bits : -1, [this] (int i) { proc.config.bits = i; proc.config.bottom = Config::bottomFor (i); proc.changed(); repaint(); });

    auto number = [&] (int i, const String& label, const String& value, std::function<void (double)> set, const String& tip)
    {
        const float x = 538.0f + (float) (i % 2) * 264, b = 477.0f + (float) (i / 2) * 21; text (label, x, b, 11, soft); text (value, x + 238, b, 11, set ? amber : white, right);
        if (! set) return;
        const float w = width (value, 11), dash[] { 3, 2.5f }; g->setColour (amber.withAlpha (0.6f)); g->drawDashedLine ({ x + 238 - w, b + 4, x + 238, b + 4 }, dash, 2);
        hit ({ x, b - 14, 238, 20 }, [this, x, b, value, set] { editNumber ({ x + 118, b - 15, 122, 22 }, value, set); }, tip);
    };
    const double fs = juce::jmax (8000.0, proc.sampleRate());
    number (0, u ("MÁXIMA"), plain (c.top) + " dBFS", [this] (double v) { proc.config.top = juce::jlimit (proc.config.bottom + 6.0, 40.0, v); proc.changed(); }, u ("Nivel más alto del gráfico"));
    number (1, u ("MÍNIMA"), plain (c.bottom) + " dBFS", [this] (double v) { proc.config.bottom = juce::jlimit (-300.0, proc.config.top - 6.0, v); proc.changed(); }, u ("Nivel más bajo del gráfico"));
    number (2, "DESDE", hertz (c.from), [this] (double v) { proc.config.from = juce::jlimit (1.0, proc.config.to / 1.5, v); proc.changed(); }, u ("Rango en que se mide el ruido"));
    number (3, "HASTA", hertz (juce::jmin (c.to, nyquist())), [this] (double v) { proc.config.to = juce::jlimit (proc.config.from * 1.5, 400000.0, v); proc.changed(); }, u ("El máximo real es la mitad del muestreo del proyecto"));
    const double hop = juce::jmax (5.0, c.fft.block / fs * c.fft.hopFraction() * 1000.0);
    number (4, "REFRESCO", (hop < 10 ? String (hop, 1) : String (juce::roundToInt (hop))) + " ms", nullptr, {});
    number (5, u ("RESOLUCIÓN"), String (fs / c.fft.block, 2) + " Hz", nullptr, {});
    button ({ 538, 536, 247, 30 }, c.offset != 0.0 ? "CALIBRADO " + String (c.offset > 0 ? "+" : "") + String (c.offset, 2) + " dB" : String ("CALIBRAR"), [this] { calibrate(); }, u ("Lleva el tono que llega al nivel del generador, para comparar plugins con distinto volumen. Otro clic lo quita"), 11, c.offset != 0.0 ? green : Colour());
    button ({ 793, 536, 247, 30 }, "VALORES INICIALES", [this] { Config d; d.mode = proc.config.mode; d.skin = proc.config.skin; proc.config = d; zoom.on = false; saved(); }, {}, 11);
    button ({ 538, 573, 247, 30 }, c.skin == 0 ? "ASPECTO: NEGRO" : "ASPECTO: ALUMINIO", [this] { proc.config.skin ^= 1; proc.changed(); repaint(); }, {}, 11);
    button ({ 793, 573, 247, 30 }, "GUARDAR IMAGEN", [this] { showConfig = false; saveImage(); }, u ("Guarda lo que se ve como PNG"), 11);
}

void HarmonicCompareEditor::drawGenerator()
{
    auto& l = HarmonicCompareProcessor::link(); const Rect r (62, 470, 996, 142);
    rounded (r, 6, night, amber, 2); hit (r, [] {});
    const bool on = l.on.load(), quiet = l.silence.load();
    text ("GENERADOR", 78, 500, 13, amber);
    const Rect sw (226, 481, 70, 28); rounded (sw, 5, on ? amber : Colour (0xff2b2e31), on ? Colour() : Colour (0xff6a6f73)); text (on ? "ON" : "OFF", sw.getCentreX(), 499.5f, 12, on ? night : soft, centre);
    hit (sw, [this] { auto& k = HarmonicCompareProcessor::link(); k.on.store (! k.on.load()); proc.engine.clearAverage(); repaint(); }, u ("Enciende el tono. Baja el volumen la primera vez"));
    const double f = proc.exactTone(); const Rect big (78, 520, 218, 40);
    rounded (big, 5, pit, Colour (0xff2a2d30), 1); text (hertz (f), 90, 548, 21, white);
    hit (big, [this, big] { editNumber (big, hertz (proc.exactTone()), [this] (double v) { setTone (v); }); }, u ("Clic para escribir la frecuencia"));
    text ("NIVEL", 78, 596, 11.5f, soft); const auto lv = String (l.level.load(), 1) + " dBFS"; text (lv, 296, 596, 11.5f, amber, right);
    hit ({ 78, 580, 218, 24 }, [this, lv] { editNumber ({ 176, 580, 122, 24 }, lv, [this] (double v) { HarmonicCompareProcessor::link().level.store ((float) juce::jlimit (-140.0, 0.0, v)); saved(); }); }, u ("Nivel de pico del tono"));

    const double top = nyquist(); auto pos = [top] (double v) { return 318.0f + 724.0f * (float) (std::log (juce::jmax (1.0, v)) / std::log (top)); };
    rounded ({ 318, 489, 724, 8 }, 4, pit, Colour (0xff34566a), 1); rounded ({ 318, 489, juce::jmax (8.0f, pos (f) - 318), 8 }, 4, amber);
    const Rect knob (pos (f) - 8, 481, 16, 24); rounded (knob, 4, Colour (0xffefe4c8)); g->setColour (Colour (0xff321706)); g->fillRect (Rect (pos (f) - 1, 483, 2, 20));
    for (double v = 1; v <= top; v *= 10) if (pos (v) < 960) text (hertz (v), v < 2 ? 318 : pos (v), 520, 10.5f, soft, v < 2 ? left : centre);
    text (hertz (top), 1042, 520, 10.5f, soft, right);
    const double presets[] { 20, 50, 100, 440, 1000, 5000, 10000, 20000, 40000 }; const float w = (724.0f - 8 * 5) / 9.0f;
    for (int i = 0; i < 9; ++i)
    {
        const double p = presets[i]; const Rect b (318 + (float) i * (w + 5), 532, w, 32); const bool here = std::abs (l.tone.load() - p) < p * 0.001, can = p < top;
        rounded (b, 5, here ? amber : Colour (can ? 0xff14202a : 0xff0f1418)); text (hertz (p), b.getCentreX(), 552, 11, here ? night : (can ? soft : Colour (0xff566773)), centre);
        if (can) hit (b, [this, p] { setTone (p); });
    }
    int visible = 0; for (int n = 1; n <= 10; ++n) if (n * f < top) visible = n;
    field (318, 592, "ESCUCHAR", l.listen.load() ? "SI" : "NO", [this] { auto& k = HarmonicCompareProcessor::link(); k.listen.store (! k.listen.load()); proc.changed(); repaint(); }, u ("NO: el analizador corta la salida mientras suena el tono"));
    text (quiet ? String ("MODO RUIDO: ENTREGA SILENCIO") : "TONO DE 1 Hz A " + hertz (top), 640, 592, 11, soft, centre);
    text (visible > 1 ? u ("ARMÓNICOS: HASTA H") + String (visible) : u ("SIN ARMÓNICOS VISIBLES"), 1042, 592, 11, white, right);
}

void HarmonicCompareEditor::drawRole()
{
    text ("ESTA COPIA GENERA EL TONO", 560, 170, 19, white, centre);
    text (u ("Va antes del plugin que quieres medir. Después agrega otra copia como ANALIZADOR."), 560, 200, 12.5f, soft, centre);
    const char* names[] { "1. GENERADOR", "2. PLUGIN A MEDIR", "3. ANALIZADOR" }; const char* sub[] { "Harmonic Compare", "Compresor, EQ, cinta...", "Harmonic Compare" };
    for (int i = 0; i < 3; ++i)
    {
        const Rect r (132 + (float) i * 302, 250, 252, 92); rounded (r, 7, night, i == 0 ? amber : line, i == 0 ? 2.0f : 1.5f);
        text (names[i], r.getCentreX(), 292, 13, i == 0 ? amber : (i == 1 ? white : lit), centre); text (sub[i], r.getCentreX(), 316, 11, off, centre);
        if (i < 2) { juce::Path p; const float x = r.getRight() + 10; p.startNewSubPath (x, 296); p.lineTo (x + 28, 296); g->setColour (off); g->strokePath (p, juce::PathStrokeType (2)); p.clear(); p.addTriangle (x + 24, 289, x + 34, 296, x + 24, 303); g->fillPath (p); }
    }
    text (u ("El tono, el nivel y el encendido también se manejan desde el ANALIZADOR."), 560, 392, 12, soft, centre);
    text (u ("Con el generador en OFF, el audio del canal pasa sin cambios."), 560, 416, 12, soft, centre);
    drawGenerator();
}

//======================================================================= ratón
bool HarmonicCompareEditor::inPlot (juce::Point<float> p) const { if (proc.generator.load()) return false; const auto a = axis(); return Rect (104, a.y0, 948, a.y1 - a.y0).contains (p); }

void HarmonicCompareEditor::slideTone (float x) { setTone (std::exp ((double) juce::jlimit (0.0f, 1.0f, (x - 318.0f) / 724.0f) * std::log (nyquist()))); }

void HarmonicCompareEditor::mouseDown (const juce::MouseEvent& e)
{
    editor.reset();
    const auto p = base (e.position); mouse = p; drag = Drag::none;
    const bool slider = (proc.generator.load() || (showGenerator && ! zoom.on && ! showConfig)) && Rect (308, 476, 744, 34).contains (p);
    if (slider && ! e.mods.isPopupMenu()) { drag = Drag::slider; slideTone (p.x); return; }
    for (auto i = hits.size(); i-- > 0;)
        if (hits[i].area.contains (p))
        {
            const auto h = hits[i];      // copia: la acción puede volver a dibujar
            if (e.mods.isPopupMenu()) { if (h.context) h.context(); else mainMenu(); }
            else if (h.action) h.action();
            return;
        }
    if (e.mods.isPopupMenu()) { mainMenu(); return; }
    if (proc.generator.load()) return;
    if (zoom.on && Rect (100, 100, 956, 48).contains (p))
    {
        auto f = fullAxis(); const float a = f.x (juce::jmax (zoom.from, f.log ? f.from : 0.0)), b = f.x (zoom.to);
        drag = std::abs (p.x - a) < 8 ? Drag::edgeLeft : (std::abs (p.x - b) < 8 ? Drag::edgeRight : Drag::window);
        if (drag == Drag::window && (p.x < a || p.x > b))      // clic afuera: lleva la zona hasta ahí
        {
            const float half = (b - a) * 0.5f, c = juce::jlimit (104.0f + half, 1052.0f - half, p.x); zoom.from = f.f (c - half); zoom.to = f.f (c + half); repaint();
        }
        dragFrom = p; dragZoom = zoom;
    }
    else if (inPlot (p)) { drag = Drag::area; dragFrom = dragTo = p; }
}

void HarmonicCompareEditor::mouseDrag (const juce::MouseEvent& e)
{
    const auto p = base (e.position); mouse = p;
    if (drag == Drag::slider) slideTone (p.x);
    else if (drag == Drag::area) { dragTo = p; repaint(); }
    else if (drag != Drag::none)
    {
        const auto f = fullAxis(); float a = f.x (juce::jmax (dragZoom.from, f.log ? f.from : 0.0)), b = f.x (dragZoom.to); const float d = p.x - dragFrom.x;
        if (drag == Drag::window) { const float m = juce::jlimit (104.0f - a, 1052.0f - b, d); a += m; b += m; }
        else if (drag == Drag::edgeLeft) a = juce::jlimit (104.0f, b - 4.0f, a + d); else b = juce::jlimit (a + 4.0f, 1052.0f, b + d);
        zoom.from = f.f (a); zoom.to = f.f (b); repaint();
    }
}

void HarmonicCompareEditor::mouseUp (const juce::MouseEvent&)
{
    if (drag == Drag::area)
    {
        const auto a = axis(); const auto r = Rect (dragFrom, dragTo).getIntersection ({ 104, a.y0, 948, a.y1 - a.y0 });
        if (r.getWidth() > 8)
        {
            Zoom z { true, a.f (r.getX()), a.f (r.getRight()), a.top, a.bottom };
            if (r.getHeight() > 24) { z.top = std::round (a.d (r.getY())); z.bottom = std::round (a.d (r.getBottom())); if (z.top - z.bottom < 3) z.bottom = z.top - 3; }
            if (z.to - z.from > nyquist() * 1.0e-6) zoom = z;
        }
    }
    drag = Drag::none; repaint();
}

void HarmonicCompareEditor::mouseMove (const juce::MouseEvent& e)
{
    mouse = base (e.position);
    bool over = false; for (auto& h : hits) if (h.area.contains (mouse) && (h.area.getHeight() < 60 || h.context)) over = true;
    setMouseCursor (over ? juce::MouseCursor::PointingHandCursor : (inPlot (mouse) && ! showConfig ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor));
    repaint();
}
void HarmonicCompareEditor::mouseExit (const juce::MouseEvent&) { mouse = { -1, -1 }; repaint(); }

void HarmonicCompareEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const auto p = base (e.position);
    if (proc.generator.load() || showConfig) return;
    if (inPlot (p)) { zoom.on = false; repaint(); return; }
    if (! showGenerator || zoom.on)
        for (int i = 0; i < HarmonicCompareProcessor::slots; ++i)
            if (Rect (62.0f + (float) i * 251.0f, 470, 243, 142).contains (p) && capture (i).used)
                edit ({ 100.0f + (float) i * 251.0f, 478, 196, 26 }, proc.names[(size_t) i], [this, i] (String s) { if (s.trim().isNotEmpty()) proc.names[(size_t) i] = s.trim().substring (0, 24).toUpperCase(); proc.changed(); });
}

void HarmonicCompareEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto p = base (e.position); if (! inPlot (p) || showConfig || std::abs (w.deltaY) < 1.0e-4f) return;
    const auto a = axis(), f = fullAxis(); const double k = std::pow (0.35, juce::jlimit (-0.6, 0.6, (double) w.deltaY));
    const float half0 = (p.x - 104.0f) * (float) k, half1 = (1052.0f - p.x) * (float) k;
    Zoom z = zoom.on ? zoom : Zoom { true, a.from, a.to, a.top, a.bottom }; z.on = true;
    z.from = juce::jmax (f.from, a.f (p.x - half0)); z.to = juce::jmin (f.to, a.f (p.x + half1));
    if (z.from <= f.from * 1.0001 + 1.0e-9 && z.to >= f.to * 0.9999) z.on = false;
    if (z.to - z.from > nyquist() * 1.0e-5) zoom = z;
    repaint();
}

String HarmonicCompareEditor::getTooltip()
{
    const auto p = base (getMouseXYRelative().toFloat());
    for (auto i = hits.size(); i-- > 0;) if (hits[i].area.contains (p)) return hits[i].tip;
    return inPlot (p) ? u ("Arrastra para hacer zoom en una zona, o usá la rueda. Doble clic vuelve a la vista completa") : String();
}

//======================================================================= menús y texto
void HarmonicCompareEditor::menu (const juce::StringArray& o, int current, std::function<void (int)> f, Rect at)
{
    juce::PopupMenu m; m.setLookAndFeel (&look);
    for (int i = 0; i < o.size(); ++i) m.addItem (i + 1, o[i], true, i == current);
    juce::Component::SafePointer<HarmonicCompareEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal ((at * scale()).toNearestInt())), [safe, f] (int r) { if (safe != nullptr && r > 0) f (r - 1); });
}

void HarmonicCompareEditor::cardMenu (int i)
{
    selected = target = i; repaint();
    juce::PopupMenu m; m.setLookAndFeel (&look); const bool used = capture (i).used;
    m.addSectionHeader (used ? proc.names[(size_t) i] : u ("LUGAR ") + letter (i));
    m.addItem (1, u ("Capturar aquí")); m.addItem (2, "Cambiar el nombre", used); m.addItem (3, "Borrar esta captura", used); m.addItem (4, "Borrar todas las de este modo");
    m.addSeparator(); m.addItem (5, "Mostrar solo esta", used); m.addItem (6, "Mostrar todas");
    juce::Component::SafePointer<HarmonicCompareEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe, i] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& s = *safe;
        if (r == 1) s.startCapture();
        if (r == 2) s.edit ({ 100.0f + (float) i * 251.0f, 478, 196, 26 }, s.proc.names[(size_t) i], [&s, i] (String t) { if (t.trim().isNotEmpty()) s.proc.names[(size_t) i] = t.trim().substring (0, 24).toUpperCase(); s.proc.changed(); });
        if (r == 3 || r == 4) ++s.edits;
        if (r == 3) { s.capture (i) = {}; s.proc.changed(); }
        if (r == 4) { for (int k = 0; k < HarmonicCompareProcessor::slots; ++k) s.capture (k) = {}; s.selected = s.target = 0; s.proc.changed(); }
        if (r >= 5) { for (int k = 0; k < HarmonicCompareProcessor::slots; ++k) s.capture (k).visible = r == 6 || k == i; s.proc.changed(); }
        s.repaint();
    });
}

void HarmonicCompareEditor::mainMenu()
{
    juce::PopupMenu m, size; m.setLookAndFeel (&look);
    m.addSectionHeader ("Nostalgic Harmonic Compare " JucePlugin_VersionString);
    const bool gen = proc.generator.load();
    m.addItem (1, "Analizador", true, ! gen); m.addItem (2, "Generador", true, gen); m.addSeparator();
    m.addItem (3, "Aspecto negro", true, proc.config.skin == 0); m.addItem (4, "Aspecto aluminio", true, proc.config.skin == 1);
    const int z[] { 60, 80, 100, 125, 150, 200 }; for (int v : z) size.addItem (100 + v, String (v) + " %", true, std::abs (scale() * 100 - (float) v) < 2);
    m.addSubMenu (u ("Tamaño"), size); m.addSeparator(); m.addItem (5, "Guardar imagen...", ! gen);
    juce::Component::SafePointer<HarmonicCompareEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& s = *safe;
        if (r <= 2) { if (s.proc.generator.load() != (r == 2)) { s.proc.generator.store (r == 2); HarmonicCompareProcessor::link().on.store (false); s.showConfig = false; s.saved(); } }
        else if (r <= 4) { s.proc.config.skin = r - 3; s.proc.changed(); }
        else if (r == 5) s.saveImage();
        else { s.proc.zoom.store ((float) (r - 100) / 100.0f); s.setSize (juce::roundToInt (11.20f * (float) (r - 100)), juce::roundToInt (7.53f * (float) (r - 100))); }
        s.repaint();
    });
}

void HarmonicCompareEditor::saveImage()
{
    mouse = { -1, -1 };
    const auto image = createComponentSnapshot (getLocalBounds(), true, 1.0f);
    auto chooser = std::make_shared<juce::FileChooser> ("Guardar imagen", juce::File::getSpecialLocation (juce::File::userPicturesDirectory).getChildFile ("Harmonic Compare.png"), "*.png");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [chooser, image] (const juce::FileChooser& c)
    {
        auto f = c.getResult(); if (f == juce::File()) return;
        f = f.withFileExtension ("png"); f.deleteFile();
        juce::FileOutputStream out (f); if (out.openedOk()) juce::PNGImageFormat().writeImageToStream (image, out);
    });
}

void HarmonicCompareEditor::edit (Rect r, const String& value, std::function<void (String)> f)
{
    editor = std::make_unique<juce::TextEditor>();
    auto& t = *editor; const float s = scale();
    t.setColour (juce::TextEditor::backgroundColourId, pit); t.setColour (juce::TextEditor::textColourId, white); t.setColour (juce::TextEditor::outlineColourId, amber); t.setColour (juce::TextEditor::focusedOutlineColourId, amber);
    t.setColour (juce::TextEditor::highlightColourId, Colour (0xff1f6d9c)); t.setColour (juce::CaretComponent::caretColourId, white);
    t.setFont (juce::Font (juce::FontOptions (face)).withPointHeight (12.0f * s)); t.setJustification (juce::Justification::centredLeft);
    addAndMakeVisible (t); t.setBounds ((r * s).toNearestInt()); t.setText (value, false); t.selectAll(); t.grabKeyboardFocus();
    juce::Component::SafePointer<HarmonicCompareEditor> safe (this);
    auto close = [safe] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->editor.reset(); safe->repaint(); } }); };
    auto finish = [this, f, close, done = std::make_shared<bool> (false)] { if (*done || editor == nullptr) return; *done = true; f (editor->getText()); close(); };
    t.onReturnKey = finish; t.onFocusLost = finish; t.onEscapeKey = [this, close] { if (editor != nullptr) { editor->onFocusLost = nullptr; editor->onReturnKey = nullptr; } close(); };
}

double HarmonicCompareEditor::parseNumber (String s)
{
    s = s.trim().replaceCharacter (',', '.').toLowerCase();
    const auto digits = s.initialSectionContainingOnly ("+-0123456789. ").removeCharacters (" ");
    if (digits.isEmpty() || ! digits.containsAnyOf ("0123456789")) return std::nan ("");
    const auto unit = s.substring (s.indexOfAnyOf ("abcdefghijklmnopqrstuvwxyz") < 0 ? s.length() : s.indexOfAnyOf ("abcdefghijklmnopqrstuvwxyz"));
    return digits.getDoubleValue() * (unit.startsWith ("k") ? 1000.0 : 1.0);
}

void HarmonicCompareEditor::editNumber (Rect r, const String& value, std::function<void (double)> f)
{
    edit (r, value, [this, f, value] (String s) { if (s == value) return; const double v = parseNumber (s); if (std::isfinite (v)) f (v); repaint(); });
}

String HarmonicCompareEditor::hertz (double f)
{
    auto trim = [] (String s) { return s.containsChar ('.') ? s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".") : s; };
    if (f >= 9999.95 || (f >= 999.9 && std::abs (f / 100.0 - std::round (f / 100.0)) < 1.0e-6)) return trim (String (f / 1000.0, 2)) + " kHz";
    return trim (String (f, f < 100.0 ? 2 : 1)) + " Hz";
}
