#include "PluginEditor.h"
#include <BinaryData.h>

using juce::String;
using juce::Colour;

namespace
{
    const Colour red { 0xffff3420 }, redOff { 0xff270c0b }, amber { 0xffffa22c }, amberOff { 0xff1c1005 };

    // Colores del tubo: encendido, apagado, textos, etiquetas apagadas, líneas finas y centro de los LEDs
    struct Tint { const char* name; Colour lit, dim, text, tag, line, core; };
    const Tint tints[] {
        { "Celeste", Colour (0xff58c4ff), Colour (0xff0b1a25), Colour (0xffc4e4f8), Colour (0xff142a38), Colour (0xff28546e), Colour (0xffd8f0ff) },
        { "Verde",   Colour (0xff4dff6e), Colour (0xff0a2010), Colour (0xffc6f5cd), Colour (0xff123420), Colour (0xff24633a), Colour (0xffdcffe2) },
        { "Naranja", Colour (0xffff9a26), Colour (0xff241505), Colour (0xffffdcae), Colour (0xff3a240c), Colour (0xff70481a), Colour (0xfffff0d8) } };

    // Cuadrícula de la pantalla
    constexpr float sx0 = 140, sx1 = 2210, sy0 = 100, sy1 = 560;       // espectro
    constexpr float mx0 = 140, mx1 = 1500, my = 738, mh = 62, mStep = 82;   // master
    constexpr int segments = 30, cells = 96;
    constexpr float pixelsPerInch = 75.0f, buttonZ = -2.48f, knobZ = -2.32f, gainX = 4.32f, rangeX = 5.42f;

    const Tint& ledTint (const NostalgicRTAProcessor& p) { return tints[juce::jlimit (0, 2, p.tint.load())]; }
    float buttonX (int i) { return -2.2f + 1.17f * (float) i; }
    float cellDb (int k) { return -60.0f + 60.0f * ((float) k + 0.5f) / (float) cells; }
    int cellFor (float db) { return juce::jlimit (0, cells, juce::roundToInt ((db + 60.0f) / 60.0f * (float) cells)); }
    String utf (const char* s) { return String::fromUTF8 (s); }

    String decibels (float v)
    {
        if (v < -99.0f) return "--.-";
        if (std::abs (v) < 0.05f) v = 0.0f;
        return String (v, 1);
    }

    // Desenfoque rápido para el resplandor del tubo fluorescente
    void blur (juce::Image& img, int radius)
    {
        juce::Image::BitmapData d (img, juce::Image::BitmapData::readWrite);
        const int w = d.width, h = d.height;
        std::vector<juce::uint8> line ((size_t) juce::jmax (w, h) * 4);

        auto pass = [&line, radius] (juce::uint8* p, int count, int stride)
        {
            for (int c = 0; c < 4; ++c)
            {
                int sum = 0;
                const int full = 2 * radius + 1;
                auto get = [&] (int i) { return i < 0 || i >= count ? 0 : (int) p[i * stride + c]; };
                for (int i = -radius; i <= radius; ++i) sum += get (i);
                for (int i = 0; i < count; ++i)
                {
                    line[(size_t) (i * 4 + c)] = (juce::uint8) (sum / full);
                    sum += get (i + radius + 1) - get (i - radius);
                }
            }
            for (int i = 0; i < count; ++i) for (int c = 0; c < 4; ++c) p[i * stride + c] = line[(size_t) (i * 4 + c)];
        };

        for (int n = 0; n < 2; ++n)
        {
            for (int y = 0; y < h; ++y) pass (d.getLinePointer (y), w, d.pixelStride);
            for (int x = 0; x < w; ++x) pass (d.getPixelPointer (x, 0), h, d.lineStride);
        }
    }
}

NostalgicRTAEditor::NostalgicRTAEditor (NostalgicRTAProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      face (juce::Typeface::createSystemTypefaceFor (BinaryData::MichromaRegular_ttf, BinaryData::MichromaRegular_ttfSize))
{
    skins[0] = juce::ImageFileFormat::loadFrom (BinaryData::negro_jpg, (size_t) BinaryData::negro_jpgSize);
    skins[1] = juce::ImageFileFormat::loadFrom (BinaryData::aluminio_jpg, (size_t) BinaryData::aluminio_jpgSize);
    levelDb.fill (-140.0f);
    holdDb.fill (-140.0f);
    for (auto& c : masterDb) c[0] = c[1] = -140.0f;
    lastColumns = columns();
    lastSource = proc.choice ("source");

    setLookAndFeel (&look);
    setOpaque (true);
    setResizable (true, true);
    applySize();
    if (resizableCorner != nullptr) resizableCorner->setAlpha (0.35f);
    proc.editorsOpen.fetch_add (1);
    startTimerHz (60);
}

NostalgicRTAEditor::~NostalgicRTAEditor()
{
    stopTimer();
    proc.editorsOpen.fetch_sub (1);
    if (gesture) proc.state.getParameter ("gain")->endChangeGesture();
    setLookAndFeel (nullptr);
}

void NostalgicRTAEditor::applySize()
{
    const float w = frontW * pixelsPerInch, h = frontH * pixelsPerInch, z = proc.zoom.load();
    setResizeLimits (juce::roundToInt (w * 0.6f), juce::roundToInt (h * 0.6f), juce::roundToInt (w * 2.0f), juce::roundToInt (h * 2.0f));
    getConstrainer()->setFixedAspectRatio ((double) (w / h));
    setSize (juce::roundToInt (w * z), juce::roundToInt (h * z));
}

void NostalgicRTAEditor::resized()
{
    if (std::abs ((float) getWidth() / (float) juce::jmax (1, getHeight()) - frontW / frontH) < 0.06f)
        proc.zoom.store (juce::jlimit (0.6f, 2.0f, unit() / pixelsPerInch));
    cacheKey = -1;
    resizedAt = juce::Time::getMillisecondCounter();
}

juce::AffineTransform NostalgicRTAEditor::screen() const
{
    const auto a = screenArea();
    return juce::AffineTransform::scale (a.getWidth() / 2280.0f).translated (a.getX(), a.getY());
}

juce::int64 NostalgicRTAEditor::viewKey() const
{
    juce::int64 k = juce::roundToInt (proc.value ("gain")) + 100;
    for (auto* id : { "bands", "response", "hold", "freeze", "source", "range" }) k = k * 8 + proc.choice (id);
    return (k * 2 + proc.skin.load()) * 3 + proc.tint.load();
}

//==============================================================================
double NostalgicRTAEditor::columnPower (int c) const
{
    const int source = proc.choice ("source");
    if (columns() == numBands) return proc.analyzer.power (c, source);

    // Una octava son tres tercios: 31,5 Hz junta 25, 31,5 y 40
    double sum = 0.0;
    for (int i = 1 + 3 * c; i < 4 + 3 * c; ++i) if (i < numBands) sum += proc.analyzer.power (i, source);
    return sum;
}

int NostalgicRTAEditor::segmentsFor (float db) const
{
    return juce::jlimit (0, segments, juce::roundToInt ((db - topDb() + rangeDb()) / rangeDb() * (float) segments));
}

void NostalgicRTAEditor::resetPeaks()
{
    holdDb.fill (-140.0f);
    for (auto& m : proc.analyzer.maxPeak) m.store (0.0f);
    numberTicks = 0;
}

//==============================================================================
float NostalgicRTAEditor::textWidth (const String& t, float height) const
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::Font (juce::FontOptions (face).withPointHeight (height)), t, 0, 0);
    return ga.getBoundingBox (0, -1, true).getWidth();
}

// align: -1 desde la izquierda, 0 centrado, 1 hasta la derecha
void NostalgicRTAEditor::drawText (juce::Graphics& g, const String& t, float x, float y, float height, Colour c, int align) const
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::Font (juce::FontOptions (face).withPointHeight (height)), t, 0, 0);
    const float w = ga.getBoundingBox (0, -1, true).getWidth();
    juce::Path p;
    ga.createPath (p);
    g.setColour (c);
    g.fillPath (p, juce::AffineTransform::translation (x - w * 0.5f * (float) (align + 1), y + height * 0.36f));
}

void NostalgicRTAEditor::drawNumber (juce::Graphics& g, float x, float y, float h, const String& text, bool lit) const
{
    static const char* shapes[] { "abcdef", "bc", "abged", "abgcd", "fgbc", "afgcd", "afgedc", "abc", "abcdefg", "abcdfg" };
    const float w = h * 0.52f, t = h * 0.115f, gap = t * 0.18f, m = y + h * 0.5f;
    juce::Path out;

    auto digit = [&] (float ox, const char* parts)
    {
        auto add = [&] (std::initializer_list<juce::Point<float>> pts)
        {
            bool first = true;
            for (auto p : pts)
            {
                const juce::Point<float> q (ox + p.x + h * 0.10f * (1.0f - (p.y - y) / h), p.y);   // inclinación de los números
                if (first) out.startNewSubPath (q); else out.lineTo (q);
                first = false;
            }
            out.closeSubPath();
        };
        auto bar = [&] (float yy) { add ({ { t * 0.6f + gap, yy }, { t + gap, yy - t / 2 }, { w - t - gap, yy - t / 2 }, { w - t * 0.6f - gap, yy }, { w - t - gap, yy + t / 2 }, { t + gap, yy + t / 2 } }); };
        auto post = [&] (float xx, float a, float b) { add ({ { xx, a + gap }, { xx + t / 2, a + t / 2 + gap }, { xx + t / 2, b - t / 2 - gap }, { xx, b - gap }, { xx - t / 2, b - t / 2 - gap }, { xx - t / 2, a + t / 2 + gap } }); };
        for (; *parts != 0; ++parts)
            switch (*parts)
            {
                case 'a': bar (y + t / 2); break;
                case 'g': bar (m); break;
                case 'd': bar (y + h - t / 2); break;
                case 'f': post (t / 2, y + t / 2, m); break;
                case 'b': post (w - t / 2, y + t / 2, m); break;
                case 'e': post (t / 2, m, y + h - t / 2); break;
                case 'c': post (w - t / 2, m, y + h - t / 2); break;
                default: break;
            }
    };

    const String s = lit ? text.paddedLeft (' ', 5) : String ("88888");
    for (int i = 0; i < s.length(); ++i)
    {
        const auto ch = s[i];
        if (ch == '.')
        {
            out.addEllipse (x - h * 0.13f, y + h * 0.88f, h * 0.12f, h * 0.12f);
            x += h * 0.05f;
            continue;
        }
        if (! lit && i == 3) { x += h * 0.05f; }
        if (! lit && i == 4) break;
        if (ch == '-') digit (x, "g");
        else if (ch >= '0' && ch <= '9') digit (x, shapes[ch - '0']);
        x += h * 0.77f;
    }

    if (lit)
    {
        g.setColour (amber.withAlpha (0.10f));
        g.strokePath (out, juce::PathStrokeType (16.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.strokePath (out, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    g.setColour (lit ? amber : amberOff);
    g.fillPath (out);
}

void NostalgicRTAEditor::drawSegments (juce::Graphics& g, bool lit) const
{
    const int n = columns();
    const float bw = (sx1 - sx0) / (float) n, margin = n == numBands ? 0.19f : 0.10f, sh = (sy1 - sy0) / (float) segments;
    juce::RectangleList<float> cool, hot;

    for (int k = 0; k < segments; ++k)
    {
        const float level = topDb() - rangeDb() + rangeDb() * ((float) k + 0.5f) / (float) segments;
        auto& list = level > -6.0f ? hot : cool;
        for (int i = 0; i < n; ++i)
            list.addWithoutMerging ({ sx0 + ((float) i + margin) * bw, sy1 - (float) (k + 1) * sh + 3.5f, bw * (1.0f - 2.0f * margin), sh - 5.5f });
    }

    const float cw = (mx1 - mx0) / (float) cells;
    for (int c = 0; c < 2; ++c)
        for (int k = 0; k < cells; ++k)
            (cellDb (k) > -6.0f ? hot : cool).addWithoutMerging ({ mx0 + (float) k * cw + 2.0f, my + mStep * (float) c, cw - 5.0f, mh });

    g.setColour (lit ? ledTint (proc).lit : ledTint (proc).dim);
    g.fillRectList (cool);
    g.setColour (lit ? red : redOff);
    g.fillRectList (hot);
}

void NostalgicRTAEditor::drawPanel (juce::Graphics& g) const
{
    const int n = columns();
    const float bw = (sx1 - sx0) / (float) n;

    for (int i = 0; i < n; ++i)
    {
        const float f = n == numBands ? bandNominal[(size_t) i] : bandNominal[(size_t) (2 + 3 * i)], x = sx0 + ((float) i + 0.5f) * bw;
        if (n != numBands || i % 3 == 2) drawText (g, f >= 1000 ? String ((int) f / 1000) + "k" : String ((int) f), x, sy1 + 28, 24, ledTint (proc).text, 0);
        else { g.setColour (ledTint (proc).line); g.fillRect (x - 2, sy1 + 23, 4.0f, 9.0f); }
    }

    const float step = rangeDb() <= 20.0f ? 5.0f : 10.0f;
    for (float d = 0; d <= rangeDb() + 0.1f; d += step)
    {
        const float db = topDb() - d;
        drawText (g, String (juce::roundToInt (db)), sx0 - 20, sy0 + (sy1 - sy0) * d / rangeDb(), 22, db > -6.0f ? red : ledTint (proc).text, 1);
    }

    drawText (g, "SPECTRUM", sx0, 48, 27, ledTint (proc).text, -1);
    const int source = proc.choice ("source");
    struct Tag { const char* text; bool on; };
    float x = 470;
    for (auto t : { Tag { n == numBands ? "1/3 OCT" : "1/1 OCT", true }, Tag { "FAST", proc.choice ("response") == 0 }, Tag { "SLOW", proc.choice ("response") == 1 },
                    Tag { source == 0 ? "L+R" : (source == 1 ? "LEFT" : "RIGHT"), true }, Tag { "PEAK HOLD", proc.choice ("hold") == 1 }, Tag { "FREEZE", proc.choice ("freeze") == 1 } })
    {
        const float w = textWidth (t.text, 22);
        const bool frozen = t.on && String (t.text) == "FREEZE";
        const auto c = frozen ? amber : (t.on ? ledTint (proc).lit : ledTint (proc).tag);
        g.setColour (c);
        g.drawRoundedRectangle (x - 13, 28, w + 26, 40, 5, 3);
        drawText (g, t.text, x, 48, 22, c, -1);
        x += w + 46;
    }

    const float gain = proc.value ("gain");
    if (std::abs (gain) > 0.5f) drawText (g, "GAIN " + String (gain > 0 ? "+" : "") + String (juce::roundToInt (gain)), x + 6, 48, 22, amber, -1);

    // Botón del menú
    g.setColour (ledTint (proc).lit.withAlpha (0.16f));
    g.fillRoundedRectangle (sx1 - 178, 24, 178, 48, 6);
    drawText (g, "MENU", sx1 - 158, 48, 24, ledTint (proc).text, -1);
    juce::Path arrow;
    arrow.addTriangle (sx1 - 42, 41, sx1 - 18, 41, sx1 - 30, 57);
    g.setColour (ledTint (proc).text);
    g.fillPath (arrow);

    g.setColour (ledTint (proc).line.withAlpha (0.6f));
    g.fillRect (60.0f, 634.0f, 2160.0f, 2.0f);
    drawText (g, "MASTER  dBFS", mx0, 668, 24, ledTint (proc).text, -1);
    for (int db : { -60, -50, -40, -30, -24, -18, -12, -6, -3, 0 })
        drawText (g, String (std::abs (db)), mx0 + (float) (db + 60) / 60.0f * (mx1 - mx0), 712, 20, db > -6 ? red : ledTint (proc).text, 0);
    drawText (g, "L", mx0 - 34, my + 31, 28, ledTint (proc).text, 1);
    drawText (g, "R", mx0 - 34, my + mStep + 31, 28, ledTint (proc).text, 1);
    drawText (g, "PEAK", 1706, 690, 26, amber, 0);
    drawText (g, "RMS", 2056, 690, 26, amber, 0);
    for (int i = 0; i < 4; ++i) drawNumber (g, 1560.0f + 350.0f * (float) (i / 2), my + mStep * (float) (i % 2), mh, {}, false);
}

void NostalgicRTAEditor::drawLed (juce::Graphics& g, int i, bool lit) const
{
    if (! lit) return;
    const auto r = box (buttonX (i), buttonZ, 0.20f, 0.055f);
    const float u = unit();
    for (int k = 3; k >= 1; --k)
    {
        g.setColour (ledTint (proc).lit.withAlpha (0.10f));
        g.fillRoundedRectangle (r.expanded (0.035f * u * (float) k), 0.05f * u * (float) k);
    }
    g.setColour (ledTint (proc).core);
    g.fillRoundedRectangle (r, r.getHeight() * 0.4f);
}

void NostalgicRTAEditor::drawKnobPointer (juce::Graphics& g, float x, float prop) const
{
    const float a = juce::degreesToRadians (-140.0f + 280.0f * prop), u = unit();
    const auto c = at (x, knobZ);
    const juce::Point<float> d (std::sin (a), -std::cos (a));
    g.setColour (proc.skin.load() == 0 ? juce::Colour (0xffd8dcde) : juce::Colour (0xff16181a));
    g.drawLine ({ c + d * (0.06f * u), c + d * (0.225f * u) }, 0.036f * u);
}

//==============================================================================
// Dos imágenes de la ventana entera: una con todo apagado y otra con todo encendido y su resplandor.
// En cada cuadro solo se copian pedacitos de la segunda encima de la primera.
void NostalgicRTAEditor::rebuild (float ps)
{
    const int w = juce::jmax (1, juce::roundToInt ((float) getWidth() * ps)), h = juce::jmax (1, juce::roundToInt ((float) getHeight() * ps));
    const bool moving = juce::Time::getMillisecondCounter() - resizedAt < 250;
    const int skin = proc.skin.load();
    const auto toPixels = juce::AffineTransform::scale (ps);

    if (scaled.getWidth() != w || scaled.getHeight() != h || scaledSkin != skin || (draft && ! moving))
    {
        draft = moving;
        scaledSkin = skin;
        scaled = juce::Image (juce::Image::RGB, w, h, false, juce::SoftwareImageType());
        juce::Graphics g (scaled);
        g.setImageResamplingQuality (moving ? juce::Graphics::lowResamplingQuality : juce::Graphics::highResamplingQuality);
        g.drawImage (skins[skin], juce::Rectangle<int> (w, h).toFloat());
    }

    juce::Image dark = scaled.createCopy();
    {
        juce::Graphics g (dark);
        g.addTransform (toPixels);
        g.addTransform (screen());
        drawPanel (g);
        drawSegments (g, false);
    }

    juce::Image light = dark.createCopy();
    {
        const auto area = (screenArea() * ps).getSmallestIntegerContainer();
        juce::Image halo (juce::Image::ARGB, juce::jmax (1, area.getWidth() / 3), juce::jmax (1, area.getHeight() / 3), true, juce::SoftwareImageType());
        {
            juce::Graphics g (halo);
            g.addTransform (screen().followedBy (toPixels).translated ((float) -area.getX(), (float) -area.getY()).scaled (1.0f / 3.0f));
            drawSegments (g, true);
        }
        blur (halo, juce::jmax (1, juce::roundToInt ((float) area.getWidth() / 420.0f)));

        juce::Graphics g (light);
        g.setOpacity (0.62f);
        g.drawImage (halo, area.toFloat());
        g.setOpacity (1.0f);
        g.addTransform (toPixels);
        g.addTransform (screen());
        drawSegments (g, true);
    }

    off = juce::NativeImageType().convert (dark);
    on = juce::NativeImageType().convert (light);
    cacheScale = ps;
    cacheKey = viewKey();
}

void NostalgicRTAEditor::paint (juce::Graphics& g)
{
    const float ps = juce::jmax (0.1f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (cacheKey != viewKey() || ! juce::approximatelyEqual (ps, cacheScale)) rebuild (ps);

    const auto fit = juce::AffineTransform::scale ((float) getWidth() / (float) off.getWidth(), (float) getHeight() / (float) off.getHeight());
    g.drawImageTransformed (off, fit);

    const auto map = screen();
    auto light = [&] (juce::Rectangle<float> r, float opacity)
    {
        if (r.getWidth() <= 0 || r.getHeight() <= 0) return;
        juce::Graphics::ScopedSaveState save (g);
        g.reduceClipRegion (r.transformedBy (map).toNearestInt());
        g.setOpacity (opacity);
        g.drawImageTransformed (on, fit);
    };

    const int n = columns();
    const float bw = (sx1 - sx0) / (float) n, sh = (sy1 - sy0) / (float) segments;
    const bool hold = proc.choice ("hold") == 1;
    const float cw = (mx1 - mx0) / (float) cells, margin = n == numBands ? 0.19f : 0.10f;

    // Resplandor: se va apagando hacia afuera de cada barra
    {
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (map);
        const auto c = ledTint (proc).lit;
        for (float e : { 16.0f, 11.0f, 7.0f, 3.0f })
        {
            g.setColour (c.withAlpha (0.055f));
            for (int i = 0; i < n; ++i)
                if (frame.level[(size_t) i] > 0)
                {
                    const float h = (float) juce::jmin (segments, frame.level[(size_t) i]) * sh;
                    g.fillRoundedRectangle (juce::Rectangle<float> (sx0 + ((float) i + margin) * bw, sy1 - h, bw * (1 - 2 * margin), h).expanded (e), e);
                }
            for (int i = 0; i < 2; ++i)
                if (frame.rms[i] > 0) g.fillRoundedRectangle (juce::Rectangle<float> (mx0, my + mStep * (float) i, (float) frame.rms[i] * cw, mh).expanded (e), e);
        }
    }

    for (int i = 0; i < n; ++i)
    {
        const float x = sx0 + ((float) i + margin) * bw - 1.0f, w = bw * (1 - 2 * margin) + 2.0f;
        const int lit = juce::jlimit (0, segments, frame.level[(size_t) i]), mark = frame.hold[(size_t) i];
        if (lit > 0) light ({ x, sy1 - (float) lit * sh + 1.0f, w, (float) lit * sh }, 1.0f);
        if (hold && mark > lit && mark <= segments) light ({ x, sy1 - (float) mark * sh + 1.0f, w, sh }, 1.0f);
    }

    for (int c = 0; c < 2; ++c)
    {
        const float y = my + mStep * (float) c, h = mh;
        light ({ mx0, y, (float) frame.rms[c] * cw, h }, 1.0f);
        light ({ mx0 + (float) frame.rms[c] * cw, y, (float) (frame.peak[c] - frame.rms[c]) * cw, h }, 0.42f);
        if (hold && frame.top[c] >= 0) light ({ mx0 + (float) juce::jmin (cells - 1, frame.top[c]) * cw, y, cw, h }, 1.0f);
    }

    {
        juce::Graphics::ScopedSaveState save (g);
        g.addTransform (map);
        for (int i = 0; i < 4; ++i)
            drawNumber (g, 1560.0f + 350.0f * (float) (i / 2), my + mStep * (float) (i % 2), mh, frame.number[i], true);
    }

    drawLed (g, 0, n == numBands);
    drawLed (g, 1, proc.choice ("response") == 1);
    drawLed (g, 2, hold);
    drawLed (g, 3, resetFlash > 0);
    drawLed (g, 4, proc.choice ("freeze") == 1);
    drawKnobPointer (g, gainX, proc.state.getParameter ("gain")->getValue());
    drawKnobPointer (g, rangeX, (float) proc.choice ("range") / 3.0f);
}

void NostalgicRTAEditor::timerCallback()
{
    const auto nowMs = juce::Time::getMillisecondCounter();
    const float dt = lastTick == 0 ? 0.016f : juce::jlimit (0.0f, 0.2f, (float) (nowMs - lastTick) * 0.001f);
    lastTick = nowMs;

    // Si el host quedó con otra proporción de ventana, se le vuelve a pedir la correcta
    if (std::abs ((float) getWidth() / (float) juce::jmax (1, getHeight()) - frontW / frontH) < 0.06f) misfitTicks = 0;
    else if (++misfitTicks == 15 || misfitTicks == 60) applySize();

    const auto blocks = proc.blocks.load();
    idleTicks = blocks == lastBlocks ? idleTicks + 1 : 0;
    lastBlocks = blocks;
    const bool idle = idleTicks > 15, frozen = proc.choice ("freeze") == 1;
    const int n = columns(), source = proc.choice ("source");

    if (n != lastColumns || source != lastSource)   // otras bandas: los picos anteriores ya no corresponden
    {
        lastColumns = n;
        lastSource = source;
        holdDb.fill (-140.0f);
        levelDb.fill (-140.0f);
        if (frozen) setParam ("freeze", 0.0f);
    }

    if (! frozen)
    {
        const bool forever = proc.choice ("holdtime") == 1;
        for (int i = 0; i < n; ++i)
        {
            auto& level = levelDb[(size_t) i];
            level = idle ? juce::jmax (-140.0f, level - 90.0f * dt) : powerToDb (columnPower (i));
            auto& top = holdDb[(size_t) i];
            auto& age = holdAge[(size_t) i];
            if (level >= top) { top = level; age = 0.0f; }
            else if (! forever && (age += dt) > 2.0f) top = juce::jmax (level, top - 25.0f * dt);
        }

        for (int c = 0; c < 2; ++c)
        {
            auto& m = masterDb[c];
            m[0] = idle ? juce::jmax (-140.0f, m[0] - 60.0f * dt) : proc.analyzer.rmsDb[c].load();
            m[1] = idle ? juce::jmax (-140.0f, m[1] - 60.0f * dt) : proc.analyzer.peakDb[c].load();
            const float top = proc.analyzer.maxPeak[c].load(), topValue = powerToDb ((double) top * top);
            frame.rms[c] = cellFor (m[0]);
            frame.peak[c] = juce::jmax (frame.rms[c], cellFor (m[1]));
            frame.top[c] = topValue > -60.0f ? juce::jlimit (0, cells - 1, cellFor (topValue) - 1) : -1;
            if (numberTicks == 0)   // los números se leen mejor si no cambian todo el tiempo
            {
                frame.number[c] = decibels (topValue);
                frame.number[2 + c] = decibels (m[0]);
            }
        }
        numberTicks = (numberTicks + 1) % 7;
    }

    for (int i = 0; i < numBands; ++i)
    {
        frame.level[(size_t) i] = i < n ? segmentsFor (levelDb[(size_t) i]) : 0;
        frame.hold[(size_t) i] = i < n ? segmentsFor (holdDb[(size_t) i]) : 0;
    }

    if (resetFlash > 0 && --resetFlash == 0) repaint();

    const auto key = viewKey();
    if (key != shownKey || cacheKey == -1 || (draft && nowMs - resizedAt >= 250))
    {
        if (draft) cacheKey = -1;
        shownKey = key;
        shown = frame;
        repaint();
    }
    else if (! (frame == shown))
    {
        shown = frame;
        repaint (screenArea().getSmallestIntegerContainer());
    }
}

//==============================================================================
NostalgicRTAEditor::Zone NostalgicRTAEditor::zoneAt (juce::Point<float> p) const
{
    for (int i = 0; i < 5; ++i) if (box (buttonX (i), -2.38f, 1.06f, 0.62f).contains (p)) return (Zone) (bandsButton + i);
    if (p.getDistanceFrom (at (gainX, knobZ)) < 0.5f * unit()) return gainKnob;
    if (p.getDistanceFrom (at (rangeX, knobZ)) < 0.5f * unit()) return rangeKnob;
    if (juce::Rectangle<float> (sx1 - 190, 12, 215, 72).transformedBy (screen()).contains (p)) return menuTag;
    return none;
}

void NostalgicRTAEditor::setParam (const char* id, float v)
{
    auto* p = proc.state.getParameter (id);
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 (v));
    p->endChangeGesture();
}

void NostalgicRTAEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto z = zoneAt (e.position);
    if (e.mods.isPopupMenu() || z == menuTag) { showMenu(); return; }

    auto toggle = [this] (const char* id) { setParam (id, (float) (1 - proc.choice (id))); };
    switch (z)
    {
        case bandsButton:    toggle ("bands"); break;
        case responseButton: toggle ("response"); break;
        case holdButton:     toggle ("hold"); break;
        case freezeButton:   toggle ("freeze"); break;
        case resetButton:    resetPeaks(); resetFlash = 12; repaint(); break;
        case gainKnob:
        case rangeKnob:
            dragging = z;
            turned = false;
            dragStart = e.position.y;
            dragValue = z == gainKnob ? proc.value ("gain") : (float) proc.choice ("range");
            if (z == gainKnob) { gesture = true; proc.state.getParameter ("gain")->beginChangeGesture(); }
            break;
        case menuTag: case none: default: break;
    }
}

void NostalgicRTAEditor::mouseDrag (const juce::MouseEvent& e)
{
    const float d = (dragStart - e.position.y) / unit();
    if (dragging == gainKnob)
    {
        auto* p = proc.state.getParameter ("gain");
        p->setValueNotifyingHost (p->convertTo0to1 (juce::jlimit (-20.0f, 40.0f, std::round (dragValue + d * 16.0f))));
    }
    else if (dragging == rangeKnob)
    {
        const float wanted = juce::jlimit (0.0f, 3.0f, dragValue + d * 2.0f);
        if (std::abs (wanted - (float) proc.choice ("range")) > 0.65f) { turned = true; setParam ("range", (float) juce::roundToInt (wanted)); }
    }
}

void NostalgicRTAEditor::mouseUp (const juce::MouseEvent& e)
{
    if (gesture) { gesture = false; proc.state.getParameter ("gain")->endChangeGesture(); }
    if (dragging == rangeKnob && ! turned && std::abs (e.getDistanceFromDragStartY()) < 8) setParam ("range", (float) ((proc.choice ("range") + 1) % 4));
    dragging = none;
}

void NostalgicRTAEditor::mouseMove (const juce::MouseEvent& e)
{
    const auto z = zoneAt (e.position);
    setMouseCursor (z == none ? juce::MouseCursor::NormalCursor
                              : (z == gainKnob || z == rangeKnob ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::PointingHandCursor));
}

void NostalgicRTAEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (zoneAt (e.position) == gainKnob) setParam ("gain", 0.0f);
}

void NostalgicRTAEditor::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const auto z = zoneAt (e.position);
    if ((z != gainKnob && z != rangeKnob) || w.isInertial || juce::approximatelyEqual (w.deltaY, 0.0f)) return;

    // Los touchpads mandan muchos avisos chiquitos: se juntan hasta completar un paso
    const float dir = w.deltaY > 0 ? 1.0f : -1.0f;
    const auto now = juce::Time::getMillisecondCounter();
    if (now - wheelAt > 300 || wheelSum * dir < 0.0f) wheelSum = 0.0f;
    wheelAt = now;
    wheelSum += juce::jlimit (-0.25f, 0.25f, w.deltaY);
    if (std::abs (wheelSum) < (z == gainKnob ? 0.10f : 0.24f)) return;
    wheelSum = 0.0f;
    if (z == gainKnob) setParam ("gain", juce::jlimit (-20.0f, 40.0f, proc.value ("gain") + dir));
    else               setParam ("range", (float) juce::jlimit (0, 3, proc.choice ("range") + (int) dir));
}

void NostalgicRTAEditor::showMenu()
{
    juce::PopupMenu m, size;
    m.setLookAndFeel (&look);
    auto option = [&] (int id, const String& text, const char* param, int v) { m.addItem (id + v, text, true, proc.choice (param) == v); };

    m.addSectionHeader ("Aspecto");
    m.addItem (10, "Negro", true, proc.skin.load() == 0);
    m.addItem (11, "Aluminio", true, proc.skin.load() == 1);
    m.addSectionHeader ("Color de los LEDs");
    for (int i = 0; i < 3; ++i) m.addItem (50 + i, tints[i].name, true, proc.tint.load() == i);
    m.addSectionHeader ("Bandas");
    option (20, "31 bandas, tercio de octava", "bands", 0);
    option (20, "10 bandas, octava", "bands", 1);
    m.addSectionHeader ("Canal del espectro");
    option (30, "L + R", "source", 0);
    option (30, "Solo L", "source", 1);
    option (30, "Solo R", "source", 2);
    m.addSectionHeader (utf ("Retención de picos"));
    option (40, "2 segundos", "holdtime", 0);
    option (40, "Hasta tocar RESET", "holdtime", 1);
    m.addSeparator();
    for (int pc : { 60, 80, 100, 125, 150, 200 })
        size.addItem (200 + pc, String (pc) + " %", true, std::abs (proc.zoom.load() * 100.0f - (float) pc) < 1.0f);
    m.addSubMenu (utf ("Tamaño"), size);
    m.addItem (1, "Nostalgic RTA " JucePlugin_VersionString, false);

    const auto target = juce::Rectangle<float> (sx1 - 178, 24, 178, 48).transformedBy (screen()).toNearestInt();
    m.showMenuAsync (juce::PopupMenu::Options().withDeletionCheck (*this).withTargetScreenArea (localAreaToGlobal (target)),
        [safe = juce::Component::SafePointer<NostalgicRTAEditor> (this)] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r >= 200)     { safe->proc.zoom.store ((float) (r - 200) / 100.0f); safe->applySize(); }
            else if (r >= 50) { safe->proc.tint.store (r - 50); safe->lookChanged(); }
            else if (r >= 40) safe->setParam ("holdtime", (float) (r - 40));
            else if (r >= 30) safe->setParam ("source", (float) (r - 30));
            else if (r >= 20) safe->setParam ("bands", (float) (r - 20));
            else if (r >= 10) { safe->proc.skin.store (r - 10); safe->lookChanged(); }
        });
}

void NostalgicRTAEditor::lookChanged()
{
    proc.updateHostDisplay (juce::AudioProcessorListener::ChangeDetails().withNonParameterStateChanged (true));
    repaint();
}

String NostalgicRTAEditor::getTooltip()
{
    switch (zoneAt (getMouseXYRelative().toFloat()))
    {
        case bandsButton:    return "31 o 10 bandas";
        case responseButton: return utf ("Respuesta rápida o lenta");
        case holdButton:     return "Retener los picos";
        case resetButton:    return "Borrar los picos";
        case freezeButton:   return "Congelar la pantalla";
        case gainKnob:       return utf ("Sube o baja lo que se ve, no el sonido. Doble clic: 0 dB");
        case rangeKnob:      return "Escala: 80, 60, 40 o 20 dB";
        case menuTag:        return utf ("Aspecto, color, bandas, canal y tamaño");
        case none: default:  return {};
    }
}
