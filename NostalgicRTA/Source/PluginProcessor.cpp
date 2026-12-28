#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout p;
    p.add (std::make_unique<AudioParameterChoice> (ParameterID { "bands", 1 }, "Bandas", StringArray { "31", "10" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "response", 1 }, "Respuesta", StringArray { "Rapida", "Lenta" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "hold", 1 }, "Retener picos", StringArray { "No", "Si" }, 1),
           std::make_unique<AudioParameterChoice> (ParameterID { "holdtime", 1 }, "Tiempo de retencion", StringArray { "2 s", "Sin limite" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "freeze", 1 }, "Congelar", StringArray { "No", "Si" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "source", 1 }, "Canal", StringArray { "L+R", "L", "R" }, 0),
           std::make_unique<AudioParameterChoice> (ParameterID { "range", 1 }, "Escala", StringArray { "80 dB", "60 dB", "40 dB", "20 dB" }, 1),
           std::make_unique<AudioParameterFloat> (ParameterID { "gain", 1 }, "Ganancia visual", NormalisableRange<float> (-20.0f, 40.0f, 1.0f), 0.0f,
                                                  AudioParameterFloatAttributes().withLabel ("dB")));
    return p;
}

NostalgicRTAProcessor::NostalgicRTAProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "NostalgicRTA", createLayout())
{
}

bool NostalgicRTAProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto in = l.getMainInputChannelSet();
    return in == l.getMainOutputChannelSet()
        && (in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo());
}

void NostalgicRTAProcessor::prepareToPlay (double sr, int maxBlock)
{
    scratch.setSize (2, juce::jlimit (16, 4096, maxBlock));
    analyzer.prepare (sr, scratch.getNumSamples());
}

template <typename T>
void NostalgicRTAProcessor::measure (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(), channels = buffer.getNumChannels(), chunk = scratch.getNumSamples();
    blocks.fetch_add (1);
    if (total == 0 || channels == 0 || chunk == 0) return;

    const bool slow = choice ("response") == 1, active = editorsOpen.load() > 0;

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
                d[i] = std::abs (x) < 1000.0f ? x : 0.0f;   // descarta valores inválidos para no arruinar los filtros
            }
        }
        analyzer.process (scratch.getArrayOfReadPointers(), n, slow, active);
    }
}

// El audio sale exactamente igual que como entró
void NostalgicRTAProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)  { measure (b); }
void NostalgicRTAProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) { measure (b); }

void NostalgicRTAProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto tree = state.copyState();
    tree.setProperty ("zoom", zoom.load(), nullptr);
    tree.setProperty ("skin", skin.load(), nullptr);
    tree.setProperty ("color", tint.load(), nullptr);
    if (auto xml = tree.createXml()) copyXmlToBinary (*xml, dest);
}

void NostalgicRTAProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (state.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            zoom.store (juce::jlimit (0.6f, 2.0f, (float) tree.getProperty ("zoom", 1.0f)));
            skin.store (juce::jlimit (0, 1, (int) tree.getProperty ("skin", 0)));
            tint.store (juce::jlimit (0, 2, (int) tree.getProperty ("color", 0)));

            auto frozen = tree.getChildWithProperty ("id", "freeze");   // un proyecto nunca abre congelado
            if (frozen.isValid()) frozen.setProperty ("value", 0.0f, nullptr);
            state.replaceState (tree);
        }
}

juce::AudioProcessorEditor* NostalgicRTAProcessor::createEditor() { return new NostalgicRTAEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()          { return new NostalgicRTAProcessor(); }
