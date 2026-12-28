#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "MeterEngine.h"
#include "Scales.h"

class NostalgicVUProcessor : public juce::AudioProcessor
{
public:
    NostalgicVUProcessor();

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Nostalgic VU"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    int choice (const char* id) const { return juce::roundToInt (state.getRawParameterValue (id)->load()); }
    float value (const char* id) const { return state.getRawParameterValue (id)->load(); }

    // Lectura en las unidades de la carátula actual
    float reading (int channel) const;

    juce::AudioProcessorValueTreeState state;
    ChannelMeter meters[2];
    std::atomic<juce::uint32> blocks { 0 };
    std::atomic<float> zoom { 1.0f };

private:
    template <typename T> void measure (juce::AudioBuffer<T>&);

    juce::AudioBuffer<float> scratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NostalgicVUProcessor)
};
