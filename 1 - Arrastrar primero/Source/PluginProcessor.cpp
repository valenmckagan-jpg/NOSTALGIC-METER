#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    auto db = AudioParameterFloatAttributes().withLabel ("dB")
                  .withStringFromValueFunction ([] (float v, int) { return String (v, 1); });
    AudioProcessorValueTreeState::ParameterLayout p;
    p.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Modo", StringArray { "VU", "PPM", "dBFS", "SPL", "GR" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "range", 1 }, "Escala", StringArray { "Normal", "Amplia", "Fina", "Minima" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "meters", 1 }, "Medidores", StringArray { "1", "2" }, 0),
           std::make_unique<AudioParameterFloat> (ParameterID { "cal", 1 }, "Calibracion 0 VU", NormalisableRange<float> (-30.0f, 0.0f, 0.1f), -18.0f, db),
           std::make_unique<AudioParameterFloat> (ParameterID { "splcal", 1 }, "Calibracion SPL", NormalisableRange<float> (50.0f, 110.0f, 0.1f), 83.0f, db),
           std::make_unique<AudioParameterFloat> (ParameterID { "grtrim", 1 }, "Compensacion GR", NormalisableRange<float> (-24.0f, 24.0f, 0.1f), 0.0f, db),
           std::make_unique<AudioParameterChoice> (ParameterID { "link", 1 }, "Enlace GR", StringArray { "Auto", "1", "2", "3", "4", "5", "6", "7", "8" }, 0));
    return p;
}

NostalgicVUProcessor::NostalgicVUProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "NostalgicVU", createLayout())
{
    own.owner = GainLink::newId();
}

NostalgicVUProcessor::~NostalgicVUProcessor() { GainLink::forget (own.owner); }

bool NostalgicVUProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return in == l.getMainOutputChannelSet()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void NostalgicVUProcessor::prepareToPlay (double sr, int maxBlock)
{
    scratch.setSize (2, juce::jmax (1, maxBlock));
    rate = sr > 0 ? sr : 48000.0;
    traceCoef = 1.0 - std::exp (-1.0 / (0.03 * sr));

    for (int c = 0; c < 2; ++c)
    {
        meters[c].prepare (sr);
        grNeedle[c].prepare (sr);
        grNeedle[c].reset (1.0);
        grDb[c].store (0.0f);
        smooth[c] = 0.0;
    }
    steadyMs = 0;
    grTarget[0] = grTarget[1] = 1.0;
    tickClock = 0;
    finder.reset();
    linked.store (false);
}

template <typename T>
void NostalgicVUProcessor::measure (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), channels = buffer.getNumChannels();
    blocks.fetch_add (1);
    if (total == 0 || channels == 0) return;

    const int mode = choice ("mode"), link = choice ("link");
    const int maxChunk = scratch.getNumSamples();

    // El host puede mandar bloques más grandes que lo anunciado: se mide por partes
    ++own.serial;
    own.samples = total;
    own.step = juce::jmax (32, (total + LevelTrace::maxPoints - 1) / LevelTrace::maxPoints);
    own.points = (total + own.step - 1) / own.step;
    own.stampMs = juce::Time::getMillisecondCounter();

    for (int c = 0; c < 2; ++c)
    {
        const T* src = buffer.getReadPointer (juce::jmin (c, channels - 1));
        double s = smooth[c];

        for (int start = 0; start < total; start += maxChunk)
        {
            const int n = juce::jmin (maxChunk, total - start);
            float* d = scratch.getWritePointer (c);
            for (int i = 0; i < n; ++i)
            {
                const float x = (float) src[start + i];
                d[i] = x;
                if (std::abs (x) < 1.0e6f) s += ((double) x * x - s) * traceCoef;
                const int abs = start + i + 1;
                if (abs % own.step == 0 || abs == total)
                    own.power[c][(abs - 1) / own.step] = (float) s;
            }
            meters[c].process (d, n);
        }

        smooth[c] = s;
    }

    if (mode != modeGR)
    {
        GainLink::publish (own, link);
        linked.store (false);
        return;
    }

    const bool ok = GainLink::fetch (other, own.stampMs, link);
    if (ok && ! linked.load()) { finder.reset(); tickClock = 0; }
    linked.store (ok);

    const int tick = juce::jmax (1, juce::roundToInt (rate / 1000.0));
    for (int k = 0; k < own.points; ++k)
    {
        const int n = juce::jmin (own.step, total - k * own.step);
        if (ok)
            for (tickClock += n; tickClock >= tick; tickClock -= tick)
            {
                const float before[2] { other.at (0, k, own.points), other.at (1, k, own.points) };
                const float after[2]  { own.power[0][k], own.power[1][k] };
                finder.push (before, after);
                for (int c = 0; c < 2; ++c)
                {
                    const float p = finder.aligned (c);
                    // por debajo de -70 dB se considera silencio y la aguja vuelve a su lugar
                    grTarget[c] = p > 1.0e-7f ? juce::jlimit (0.0001, 300.0, std::sqrt ((double) after[c] / p))
                                              : juce::Decibels::decibelsToGain ((double) grBase.load());
                }
                learnMakeup();
            }
        else
            grTarget[0] = grTarget[1] = 1.0;

        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i) grNeedle[c].step (grTarget[c]);
    }
    for (int c = 0; c < 2; ++c) grDb[c].store (gainToDb (grNeedle[c].get()));
}

// Aprende el make-up: si el compresor entrega de forma sostenida más nivel del que recibe, esa
// diferencia no es reducción. Espera a tener los niveles alineados para no confundirse.
void NostalgicVUProcessor::learnMakeup()
{
    if (! finder.ready() || finder.aligned (0) + finder.aligned (1) < 6.0e-6f) { steadyMs = 0; return; }

    const float now = gainToDb (juce::jmax (grTarget[0], grTarget[1]));
    steadyMin = steadyMs > 0 ? juce::jmin (steadyMin, now) : now;
    if (++steadyMs >= 50)
    {
        if (steadyMin > grBase.load() + 0.01f) grBase.store (juce::jmin (48.0f, steadyMin));
        steadyMs = 0;
    }
}

void NostalgicVUProcessor::zeroGainReduction()
{
    grBase.store (linked.load() ? juce::jlimit (-48.0f, 48.0f, juce::jmax (grDb[0].load(), grDb[1].load())) : 0.0f);
}

// El audio sale exactamente igual que como entró
void NostalgicVUProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { measure (b); }
void NostalgicVUProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { measure (b); }

float NostalgicVUProcessor::reading (int c) const
{
    switch (choice ("mode"))
    {
        case modeVU:   return meters[c].vuDb.load() - value ("cal");
        case modePPM:  return meters[c].ppmDb.load() - value ("cal");
        case modeDBFS: return meters[c].dbfsDb.load();
        case modeSPL:  return meters[c].splDb.load() + 20.0f + value ("splcal");   // referencia: ruido a -20 dBFS RMS
        default:       return linked.load() ? juce::jmin (0.0f, grDb[c].load() - grBase.load() + value ("grtrim")) : 0.0f;
    }
}

void NostalgicVUProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto tree = state.copyState();
    tree.setProperty ("zoom", zoom.load(), nullptr);
    tree.setProperty ("makeup", grBase.load(), nullptr);
    if (auto xml = tree.createXml()) copyXmlToBinary (*xml, dest);
}

void NostalgicVUProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (state.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            zoom.store (juce::jlimit (0.5f, 2.2f, (float) tree.getProperty ("zoom", 1.0f)));
            grBase.store ((float) tree.getProperty ("makeup", 0.0f));
            state.replaceState (tree);
        }
}

juce::AudioProcessorEditor* NostalgicVUProcessor::createEditor() { return new NostalgicVUEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()          { return new NostalgicVUProcessor(); }
