#include "PluginProcessor.h"
#include "PluginEditor.h"

HarmonicCompareProcessor::HarmonicCompareProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    for (int i = 0; i < slots; ++i) names[(size_t) i] = juce::String ("CAPTURA ") + juce::String::charToString ((juce::juce_wchar) ('A' + i));
    apply();
}

HarmonicCompareProcessor::~HarmonicCompareProcessor() { engine.stop(); }

bool HarmonicCompareProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return in == l.getMainOutputChannelSet()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void HarmonicCompareProcessor::prepareToPlay (double sr, int maxBlock)
{
    rate.store (sr);
    modulus = Grid::modulus (sr); phase = 0; gain = wet = 0.0;
    mono.resize ((size_t) juce::jmax (64, maxBlock));
    engine.prepare (sr);
}

template <typename T>
void HarmonicCompareProcessor::process (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), channels = buffer.getNumChannels();
    const double sr = rate.load();
    if (total == 0 || channels == 0 || sr <= 0.0) return;
    auto& l = link();

    if (generator.load())
    {
        l.stamp.store (juce::jmax (1u, juce::Time::getMillisecondCounter())); l.generatorRate.store (sr);
        const bool on = l.on.load();
        const double target = on && ! l.silence.load() ? juce::Decibels::decibelsToGain ((double) l.level.load(), -200.0) : 0.0;
        const auto step = Grid::snap (l.tone.load(), sr, l.block.load());
        const double slew = 1.0 / (0.02 * sr), w = 2.0 * RealFft::pi / (double) modulus;
        const bool audible = target > 0.0 || gain > 0.0;
        for (int i = 0; i < total; ++i)
        {
            // Las subidas y bajadas son graduales para no golpear los parlantes
            gain = gain < target ? juce::jmin (target, gain + slew) : juce::jmax (target, gain - slew);
            wet = on ? juce::jmin (1.0, wet + slew) : juce::jmax (0.0, wet - slew);
            const double tone = audible ? gain * std::sin (w * (double) phase) : 0.0;
            phase += step; if (phase >= modulus) phase -= modulus;
            for (int c = 0; c < channels; ++c) { auto* d = buffer.getWritePointer (c); d[i] = (T) (wet < 1.0 ? tone + (double) d[i] * (1.0 - wet) : tone); }
        }
        return;
    }

    const int pick = channelChoice.load();
    for (int start = 0; start < total;)
    {
        const int n = juce::jmin (total - start, (int) mono.size());
        const T* a = buffer.getReadPointer (0, start);
        const T* b = buffer.getReadPointer (channels > 1 ? 1 : 0, start);
        for (int i = 0; i < n; ++i)
        {
            const double x = pick == 0 ? (double) a[i] : (pick == 1 ? (double) b[i] : 0.5 * ((double) a[i] + (double) b[i]));
            mono[(size_t) i] = std::abs (x) < 1000.0 ? x : 0.0;      // descarta valores inválidos
        }
        engine.push (mono.data(), n);
        start += n;
    }

    // Mientras suena el tono, el analizador corta la salida para que no moleste
    const double open = l.on.load() && l.connected() && ! l.listen.load() ? 0.0 : 1.0, slew = 1.0 / (0.02 * sr);
    if (open < 1.0 || wet < 1.0)
        for (int i = 0; i < total; ++i)
        {
            wet = wet < open ? juce::jmin (open, wet + slew) : juce::jmax (open, wet - slew);
            for (int c = 0; c < channels; ++c) buffer.getWritePointer (c)[i] *= (T) wet;
        }
}

void HarmonicCompareProcessor::apply()
{
    config.fft.block = juce::nextPowerOfTwo (juce::jlimit (512, 65536, config.fft.block));
    engine.configure (config.fft);
    if (channelChoice.exchange (config.channel) != config.channel) engine.restart();
    if (! generator.load()) { link().block.store (config.fft.block); link().silence.store (config.mode == 1); }
}

void HarmonicCompareProcessor::changed()
{
    apply();
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

// Las curvas se guardan en pasos de 0.01 dB y comprimidas
static juce::String pack (const std::vector<float>& v)
{
    juce::MemoryOutputStream raw;
    {
        juce::GZIPCompressorOutputStream z (raw, 6);
        for (float p : v) z.writeShort ((short) juce::roundToInt (juce::jlimit (-32000.0, 12000.0, toDb (p) * 100.0)));
    }
    return raw.getMemoryBlock().toBase64Encoding();
}

static bool unpack (const juce::String& text, std::vector<float>& v, int expected)
{
    juce::MemoryBlock b;
    if (! b.fromBase64Encoding (text)) return false;
    juce::MemoryInputStream in (b, false); juce::GZIPDecompressorInputStream z (in);
    v.resize ((size_t) expected);
    for (auto& p : v) { if (z.isExhausted()) return false; const int d = z.readShort(); p = d <= -29000 ? 0.0f : (float) fromDb (d / 100.0); }
    return true;
}

juce::ValueTree HarmonicCompareProcessor::save (const Capture& c) const
{
    juce::ValueTree t ("Captura");
    t.setProperty ("fs", c.data.fs, nullptr); t.setProperty ("n", c.data.size, nullptr); t.setProperty ("window", c.data.window, nullptr);
    t.setProperty ("tone", c.tone, nullptr); t.setProperty ("offset", c.offset, nullptr);
    t.setProperty ("from", c.from, nullptr); t.setProperty ("to", c.to, nullptr);
    t.setProperty ("visible", c.visible, nullptr);
    t.setProperty ("nfrom", c.noiseFrom, nullptr); t.setProperty ("nto", c.noiseTo, nullptr);
    t.setProperty ("main", pack (c.data.main), nullptr);
    if (c.data.hasLow()) t.setProperty ("low", pack (c.data.low), nullptr);
    return t;
}

bool HarmonicCompareProcessor::load (Capture& c, const juce::ValueTree& t)
{
    c = {};
    c.data.fs = t.getProperty ("fs"); c.data.size = t.getProperty ("n"); c.data.window = juce::jlimit (0, 2, (int) t.getProperty ("window"));
    if (c.data.fs < 8000.0 || c.data.fs > 800000.0 || ! juce::isPowerOfTwo (c.data.size) || c.data.size < 512 || c.data.size > 65536) return false;
    c.tone = t.getProperty ("tone"); c.offset = t.getProperty ("offset"); c.from = t.getProperty ("from"); c.to = t.getProperty ("to");
    c.visible = t.getProperty ("visible", true);
    c.noiseFrom = t.getProperty ("nfrom", 1.0); c.noiseTo = t.getProperty ("nto", 96000.0);
    if (! unpack (t.getProperty ("main").toString(), c.data.main, c.data.size / 2 + 1)) return false;
    if (t.hasProperty ("low") && ! unpack (t.getProperty ("low").toString(), c.data.low, Grid::lowSize / 2 + 1)) c.data.low.clear();
    c.used = true; c.measure();
    return true;
}

void HarmonicCompareProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree t ("HarmonicCompare");
    auto put = [&t] (const char* id, const juce::var& v) { t.setProperty (id, v, nullptr); };
    put ("role", generator.load()); put ("zoom", zoom.load());
    put ("tone", link().tone.load()); put ("level", link().level.load()); put ("listen", link().listen.load());
    put ("block", config.fft.block); put ("overlap", config.fft.overlap); put ("average", config.fft.average); put ("window", config.fft.window);
    put ("mode", config.mode); put ("tilt", config.tilt); put ("weighting", config.weighting); put ("bits", config.bits); put ("channel", config.channel);
    put ("view", config.view); put ("skin", config.skin); put ("top", config.top); put ("bottom", config.bottom); put ("from", config.from); put ("to", config.to); put ("offset", config.offset);
    for (int m = 0; m < 2; ++m)
        for (int i = 0; i < slots; ++i)
        {
            if (m == 0) put (("name" + juce::String (i)).toRawUTF8(), names[(size_t) i]);
            const auto& c = captures[(size_t) m][(size_t) i];
            if (! c.used) continue;
            auto s = save (c); s.setProperty ("mode", m, nullptr); s.setProperty ("slot", i, nullptr); t.appendChild (s, nullptr);
        }
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, dest);
}

void HarmonicCompareProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName ("HarmonicCompare")) return;
    const auto t = juce::ValueTree::fromXml (*xml);
    auto whole = [&t] (const char* id, int fallback, int max) { return juce::jlimit (0, max, (int) t.getProperty (id, fallback)); };
    auto real = [&t] (const char* id, double fallback, double min, double max) { const double v = t.getProperty (id, fallback); return std::isfinite (v) ? juce::jlimit (min, max, v) : fallback; };

    generator.store ((bool) t.getProperty ("role", false));
    zoom.store ((float) real ("zoom", 1.0, 0.6, 2.0));
    Config c;
    c.fft.block = whole ("block", 65536, 65536); c.fft.overlap = whole ("overlap", 2, 3); c.fft.average = whole ("average", 2, 4); c.fft.window = whole ("window", 1, 2);
    c.mode = whole ("mode", 0, 1); c.tilt = whole ("tilt", 0, 3); c.weighting = whole ("weighting", 0, 2); c.bits = whole ("bits", 2, 3); c.channel = whole ("channel", 0, 2);
    c.view = whole ("view", 0, 1); c.skin = whole ("skin", 0, 1);
    c.top = real ("top", 0.0, -190.0, 40.0); c.bottom = real ("bottom", -144.0, -300.0, c.top - 5.0);
    c.from = real ("from", 1.0, 1.0, 90000.0); c.to = real ("to", 96000.0, c.from * 1.5, 400000.0); c.offset = real ("offset", 0.0, -100.0, 100.0);
    config = c;

    // El generador es común a todo el proyecto. Nunca se abre un proyecto con el tono sonando
    link().tone.store (real ("tone", 1000.0, 1.0, 400000.0));
    link().level.store ((float) real ("level", -18.0, -140.0, 0.0));
    link().listen.store ((bool) t.getProperty ("listen", false));

    for (auto& row : captures) for (auto& k : row) k = {};
    for (int i = 0; i < slots; ++i) if (auto n = t.getProperty ("name" + juce::String (i)).toString(); n.isNotEmpty()) names[(size_t) i] = n.substring (0, 24);
    for (const auto& s : t)
        if (s.hasType ("Captura"))
        {
            const int m = juce::jlimit (0, 1, (int) s.getProperty ("mode")), i = juce::jlimit (0, slots - 1, (int) s.getProperty ("slot"));
            load (captures[(size_t) m][(size_t) i], s);
        }
    apply();
    ++loads;
}

juce::AudioProcessorEditor* HarmonicCompareProcessor::createEditor() { return new HarmonicCompareEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()             { return new HarmonicCompareProcessor(); }
