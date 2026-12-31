#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Scales.h"

static juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi,
             [] (float a, float b, float p) { return a * std::pow (b / a, p); },
             [] (float a, float b, float v) { return std::log (juce::jmax (a, v) / a) / std::log (b / a); },
             [] (float a, float b, float v) { return juce::jlimit (a, b, v); } };
}

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout p;
    auto pick = [&p] (const char* id, const char* name, StringArray options, int def) { p.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, options, def)); };
    auto number = [&p] (const char* id, const char* name, NormalisableRange<float> range, float def, const char* unit)
    {
        p.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, def, AudioParameterFloatAttributes().withLabel (unit)));
    };
    const StringArray channels { "L", "R", "L+R", "Mid", "Side" }, no { "No", "Si" };

    pick ("view", "Pantalla", { "VU", "Goniometro", "Osciloscopio", "Correlador", "FFT", "Nivel" }, viewGonio);
    pick ("freeze", "Congelar", no, 0);

    pick ("vumode", "VU: medicion", { "VU", "PPM", "dBFS" }, 0);
    pick ("vurange", "VU: escala", { "Normal", "Amplia", "Fina", "Minima" }, 0);
    pick ("vumeters", "VU: medidores", { "1", "2" }, 1);
    number ("cal", "VU: calibracion", { -30.0f, 0.0f }, -18.0f, "dBFS");

    number ("persist", "Goniometro: persistencia", { 0.0f, 100.0f }, 55.0f, "%");
    pick ("dots", "Goniometro: trazo", { "Lineas", "Puntos" }, 0);

    number ("zh", "Osciloscopio: zoom horizontal", logRange (0.1f, 480.0f), 40.0f, "ms/div");
    number ("zv", "Osciloscopio: zoom vertical", logRange (0.25f, 64.0f), 1.0f, "x");
    number ("pos", "Osciloscopio: posicion", { -100.0f, 100.0f }, 0.0f, "%");
    number ("trig", "Osciloscopio: trigger", { -100.0f, 100.0f }, 0.0f, "%");
    pick ("channel", "Osciloscopio: canal", channels, 2);

    pick ("bands", "Correlador: bandas", { "4", "10", "31" }, 0);
    number ("resp", "Correlador: respuesta", logRange (50.0f, 5000.0f), 500.0f, "ms");
    number ("x1", "Correlador: corte 1", logRange (30.0f, 2000.0f), 200.0f, "Hz");
    number ("x2", "Correlador: corte 2", logRange (100.0f, 10000.0f), 2000.0f, "Hz");
    number ("x3", "Correlador: corte 3", logRange (1000.0f, 20000.0f), 8000.0f, "Hz");

    number ("tilt", "FFT: curva", { 0.0f, 12.0f }, 3.0f, "dB/oct");
    number ("flo", "FFT: desde", logRange (1.0f, 40000.0f), 1.0f, "Hz");
    number ("fhi", "FFT: hasta", logRange (4.0f, 96000.0f), 96000.0f, "Hz");
    pick ("bits", "FFT: escala", { "16 bit", "24 bit", "32 bit" }, 0);
    pick ("block", "FFT: block size", { "Auto", "512", "1024", "2048", "4096", "8192", "16384", "32768", "65536" }, 0);
    pick ("fchannel", "FFT: canal", channels, 2);
    pick ("peaks", "FFT: picos", no, 1);

    pick ("lshow", "Nivel: medicion", { "RMS", "Pico", "LUFS" }, unitRMS);
    pick ("lbands", "Nivel: bandas", { "4", "10", "31" }, 1);
    pick ("lweight", "Nivel: ponderacion", { "Z", "A", "C" }, 0);
    pick ("lresp", "Nivel: respuesta", { "Rapida", "Lenta" }, 1);
    pick ("lchannel", "Nivel: canal", { "L", "R", "L+R" }, 2);
    pick ("lrange", "Nivel: rango", { "60 dB", "90 dB", "120 dB" }, 0);
    number ("lgoal", "LUFS: objetivo", { -40.0f, -5.0f }, -14.0f, "LUFS");
    pick ("lhist", "LUFS: historial", { "1 min", "5 min" }, 0);
    number ("lthr", "Contador: umbral", { -111.0f, -20.0f }, -111.0f, "dBFS");
    return p;
}

MeterProProcessor::MeterProProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "NostalgicMeterPro", createLayout())
{
}

bool MeterProProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return in == l.getMainOutputChannelSet()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void MeterProProcessor::prepareToPlay (double sr, int maxBlock)
{
    const double fs = sr > 0 ? sr : 48000.0;
    scratch.setSize (2, juce::jlimit (16, 4096, maxBlock));
    for (auto& m : meters) m.prepare (fs);
    phase.prepare (fs, scratch.getNumSamples());
    writer.prepare (fs);
    level.prepare (fs, scratch.getNumSamples());
    loudness.prepare (fs);
}

void MeterProProcessor::crossovers (float* f) const
{
    f[0] = value ("x1");
    f[1] = juce::jmax (value ("x2"), f[0] * 1.25f);
    f[2] = juce::jmax (value ("x3"), f[1] * 1.25f);
}

float MeterProProcessor::levelOf (const std::array<std::atomic<float>, 2>& v, bool peak) const
{
    const int c = choice ("lchannel"), on = fed.load();
    if (c < 2) return v[(size_t) c].load();
    if (on == 1 || on == 2) return v[(size_t) (on - 1)].load();
    const float l = v[0].load(), r = v[1].load();
    if (juce::jmax (l, r) <= silence + 1) return silence;
    if (peak) return juce::jmax (l, r);
    return (float) (10.0 * std::log10 (0.5 * (std::pow (10.0, l * 0.1) + std::pow (10.0, r * 0.1))));
}

float MeterProProcessor::reading (int c) const
{
    switch (choice ("vumode"))
    {
        case modeVU:   return meters[c].vuDb.load() - value ("cal");
        case modePPM:  return meters[c].ppmDb.load() - value ("cal");
        default:       return meters[c].dbfsDb.load();
    }
}

template <typename T>
void MeterProProcessor::measure (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), channels = juce::jmin (buffer.getNumChannels(), getTotalNumInputChannels()), chunk = scratch.getNumSamples();
    blocks.fetch_add (1);
    if (total == 0 || channels == 0 || chunk == 0) return;

    // Con la ventana cerrada solo quedan los medidores basicos, para no gastar procesador
    const bool open = editorsOpen.load() > 0;
    const int mode = open && choice ("view") == viewCorr ? bandCount() : 0;
    float cuts[3];
    crossovers (cuts);

    for (int start = 0; start < total; start += chunk)
    {
        const int n = juce::jmin (chunk, total - start);
        for (int c = 0; c < 2; ++c)
        {
            const T* src = buffer.getReadPointer (juce::jmin (c, channels - 1), start);
            float* d = scratch.getWritePointer (c);
            for (int i = 0; i < n; ++i)
            {
                const float x = (float) src[i];
                d[i] = std::abs (x) < 1000.0f ? x : 0.0f;   // descarta valores invalidos para no arruinar los filtros
            }
            meters[c].process (d, n);
        }
        phase.process (scratch.getArrayOfReadPointers(), n, mode, value ("resp") * 0.001f, cuts);
        loudness.process (scratch.getArrayOfReadPointers(), n, value ("lthr"), paused.load());
        if (open && choice ("view") == viewLevel)
            level.process (scratch.getArrayOfReadPointers(), n, levelBands(), choice ("lweight"), choice ("lshow") == unitPeak ? (int) LevelMeter::peak : choice ("lresp"), cuts);
        if (open) writer.write (scratch.getArrayOfReadPointers(), n);
    }
}

// El audio sale exactamente igual que como entro
void MeterProProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { measure (b); }
void MeterProProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { measure (b); }

void MeterProProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto tree = state.copyState();
    tree.setProperty ("zoom", zoom.load(), nullptr);
    tree.setProperty ("skin", skin.load(), nullptr);
    tree.setProperty ("color", tint.load(), nullptr);
    {
        const juce::ScopedLock sl (captureLock);
        for (int i = 0; i < 4; ++i)
        {
            if (! captures[i].used()) continue;
            juce::MemoryBlock packed;
            {
                juce::MemoryOutputStream out (packed, false);
                juce::GZIPCompressorOutputStream zip (out);
                for (auto v : captures[i].db) zip.writeShort ((short) juce::roundToInt (juce::jlimit (-320.0f, 320.0f, v) * 100.0f));
            }
            juce::ValueTree c ("CAPTURE");
            c.setProperty ("slot", i, nullptr);
            c.setProperty ("visible", captures[i].visible, nullptr);
            c.setProperty ("lines", captures[i].highCount, nullptr);
            c.setProperty ("bin", captures[i].highBin, nullptr);
            c.setProperty ("deep", captures[i].deepBin, nullptr);
            c.setProperty ("data", packed.toBase64Encoding(), nullptr);
            tree.appendChild (c, nullptr);
        }
    }
    if (auto xml = tree.createXml()) copyXmlToBinary (*xml, dest);
}

void MeterProProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType())) return;

    auto tree = juce::ValueTree::fromXml (*xml);
    zoom.store (juce::jlimit (0.5f, 2.0f, (float) tree.getProperty ("zoom", 1.0f)));
    skin.store (juce::jlimit (0, 1, (int) tree.getProperty ("skin", 0)));
    tint.store (juce::jlimit (0, 2, (int) tree.getProperty ("color", 0)));

    Capture loaded[4];
    for (int i = tree.getNumChildren(); --i >= 0;)
    {
        auto c = tree.getChild (i);
        if (! c.hasType ("CAPTURE")) continue;
        const int slot = c.getProperty ("slot"), lines = c.getProperty ("lines");
        juce::MemoryBlock packed;
        if (slot >= 0 && slot < 4 && lines > 1 && lines <= 32769 && packed.fromBase64Encoding (c.getProperty ("data").toString()))
        {
            auto& q = loaded[slot];
            juce::MemoryInputStream in (packed, false);
            juce::GZIPDecompressorInputStream zip (in);
            q.db.resize ((size_t) (lines + Spectrum::deepCount), -320.0f);
            for (auto& v : q.db) v = (float) zip.readShort() * 0.01f;
            q.highCount = lines;
            q.highBin = juce::jmax (0.01, (double) c.getProperty ("bin"));
            q.deepBin = juce::jmax (0.0, (double) c.getProperty ("deep"));
            q.visible = c.getProperty ("visible");
        }
        tree.removeChild (i, nullptr);
    }
    {
        const juce::ScopedLock sl (captureLock);
        for (int i = 0; i < 4; ++i) captures[i] = std::move (loaded[i]);
    }

    // Proyectos de la version 2.0: la unidad y la respuesta pasan a RMS, pico o LUFS
    if (! tree.getChildWithProperty ("id", "lshow").isValid())
    {
        auto old = [&tree] (const char* id, int def) { auto c = tree.getChildWithProperty ("id", id); return c.isValid() ? juce::roundToInt ((float) c.getProperty ("value")) : def; };
        juce::ValueTree show ("PARAM");
        show.setProperty ("id", "lshow", nullptr);
        show.setProperty ("value", old ("lunit", 0) == 5 ? (float) unitLUFS : (old ("lresp", 1) == 2 ? (float) unitPeak : (float) unitRMS), nullptr);
        tree.appendChild (show, nullptr);
    }
    // El medidor VU tenia un modo SPL: pasa a dBFS, con la escala normal
    if (auto mode = tree.getChildWithProperty ("id", "vumode"); juce::roundToInt ((float) mode.getProperty ("value", 0)) >= numModes)
    {
        mode.setProperty ("value", (float) modeDBFS, nullptr);
        if (auto range = tree.getChildWithProperty ("id", "vurange"); range.isValid()) range.setProperty ("value", 0.0f, nullptr);
    }
    for (auto* id : { "lunit", "lcal", "lohms", "lmic", "splcal" }) { auto c = tree.getChildWithProperty ("id", id); if (c.isValid()) tree.removeChild (c, nullptr); }

    auto frozen = tree.getChildWithProperty ("id", "freeze");   // un proyecto nunca abre congelado
    if (frozen.isValid()) frozen.setProperty ("value", 0.0f, nullptr);
    state.replaceState (tree);
}

juce::AudioProcessorEditor* MeterProProcessor::createEditor() { return new MeterProEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()      { return new MeterProProcessor(); }
