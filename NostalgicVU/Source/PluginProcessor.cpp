#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    auto db = AudioParameterFloatAttributes().withLabel ("dB")
                  .withStringFromValueFunction ([] (float v, int) { return String (v, 1); });
    AudioProcessorValueTreeState::ParameterLayout p;
    p.add (std::make_unique<AudioParameterChoice> (ParameterID { "mode", 1 }, "Modo", StringArray { "VU", "PPM", "dBFS", "SPL" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "range", 1 }, "Escala", StringArray { "Normal", "Amplia", "Fina", "Minima" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "meters", 1 }, "Medidores", StringArray { "1", "2" }, 0),
           std::make_unique<AudioParameterFloat> (ParameterID { "cal", 1 }, "Calibracion 0 VU", NormalisableRange<float> (-30.0f, 0.0f, 0.1f), -18.0f, db),
           std::make_unique<AudioParameterFloat> (ParameterID { "splcal", 1 }, "Calibracion SPL", NormalisableRange<float> (50.0f, 110.0f, 0.1f), 83.0f, db));
    return p;
}

NostalgicVUProcessor::NostalgicVUProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "NostalgicVU", createLayout())
{
}

bool NostalgicVUProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return in == l.getMainOutputChannelSet()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void NostalgicVUProcessor::prepareToPlay (double sr, int maxBlock)
{
    scratch.setSize (2, juce::jmax (1, maxBlock));
    for (auto& m : meters) m.prepare (sr > 0 ? sr : 48000.0);
}

template <typename T>
void NostalgicVUProcessor::measure (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), channels = buffer.getNumChannels();
    blocks.fetch_add (1);
    if (total == 0 || channels == 0) return;

    // El host puede mandar bloques más grandes que lo anunciado: se mide por partes
    const int maxChunk = juce::jmax (1, scratch.getNumSamples());

    for (int c = 0; c < 2; ++c)
    {
        const T* src = buffer.getReadPointer (juce::jmin (c, channels - 1));
        float* d = scratch.getWritePointer (c);

        for (int start = 0; start < total; start += maxChunk)
        {
            const int n = juce::jmin (maxChunk, total - start);
            for (int i = 0; i < n; ++i) d[i] = (float) src[start + i];
            meters[c].process (d, n);
        }
    }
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
        default:       return meters[c].splDb.load() + 20.0f + value ("splcal");   // SPL. Referencia: ruido a -20 dBFS RMS
    }
}

void NostalgicVUProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto tree = state.copyState();
    tree.setProperty ("zoom", zoom.load(), nullptr);
    if (auto xml = tree.createXml()) copyXmlToBinary (*xml, dest);
}

void NostalgicVUProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (state.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            zoom.store (juce::jlimit (0.5f, 2.2f, (float) tree.getProperty ("zoom", 1.0f)));

            // Las versiones 1.0 y 1.1 tenían un modo GR: esos proyectos abren en VU
            auto saved = tree.getChildWithProperty ("id", "mode");
            if (saved.isValid() && (float) saved.getProperty ("value") > (float) modeSPL + 0.5f)
                saved.setProperty ("value", 0.0f, nullptr);
            state.replaceState (tree);
        }
}

juce::AudioProcessorEditor* NostalgicVUProcessor::createEditor() { return new NostalgicVUEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()          { return new NostalgicVUProcessor(); }
