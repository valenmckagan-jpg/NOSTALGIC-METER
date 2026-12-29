#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Processing.h"

class LowEndProcessor : public juce::AudioProcessor, private juce::AudioProcessorValueTreeState::Listener, private juce::AsyncUpdater
{
public:
    LowEndProcessor();
    ~LowEndProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    void reset() override { pendingReset.store (true); }
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override  { process (b); }
    void processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) override { process (b); }
    bool supportsDoublePrecisionProcessing() const override { return true; }
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter ("bypass"); }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Nostalgic Low End Master"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    enum Solo { all, lowEnd, band1, band2, band3, mono, stereo, rest, difference };
    enum Tap { inL, inR, outL, outR, lowM, lowS, restM, taps };
    static constexpr int ringSize = 1 << 17, columns = 474, dots = 1024;

    static juce::String id (const char* name, int band) { return juce::String (name) + juce::String (band + 1); }
    float value (const juce::String& name) const { return state.getRawParameterValue (name)->load(); }
    Separator::Settings crossover() const;

    juce::AudioProcessorValueTreeState state;

    // Mediciones que lee la ventana
    std::atomic<int> solo { 0 };
    std::atomic<float> inPeak[2] {}, outPeak[2] {}, inHold { 0.0f }, outHold { 0.0f }, loudness { -100.0f }, matchDb { 0.0f }, correlation { 0.0f };
    std::atomic<bool> inClip[2] {}, outClip[2] {}, lowSilent { true };
    std::atomic<float> bandMono[3] {}, bandSide[3] {}, bandAdded[3] {}, bandReduction[3] {};
    std::vector<std::atomic<float>> ring[taps]; std::atomic<juce::uint32> ringAt { 0 };
    std::array<std::atomic<float>, columns> before {}, after {}, withoutAttack {}; std::atomic<int> column { 0 }, beats { 0 };
    std::array<std::atomic<float>, dots> dotL {}, dotR {}; std::atomic<int> dotAt { 0 };
    std::atomic<double> rate { 0.0 };
    std::atomic<int> skin { 0 }, view { 0 }, loads { 0 }; std::atomic<float> zoom { 1.0f };
    void clearPeaks() { for (int c = 0; c < 2; ++c) { inClip[c].store (false); outClip[c].store (false); } inHold.store (0.0f); outHold.store (0.0f); clear.store (true); }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout layout();
    void parameterChanged (const juce::String&, float) override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override { if (rate.load() > 0.0) setLatencySamples (separator.latencyFor (crossover().linear)); }
    template <typename T> void process (juce::AudioBuffer<T>&);
    void readSettings (bool now);

    struct Raw { std::atomic<float>*mono, *comp, *width, *side, *harm, *attack, *clean, *onM, *onS, *onD; };
    Raw raw[3]; std::atomic<float> *bandsP, *edgeP[4], *slopeP, *phaseP, *outP, *matchP, *bypassP;

    Separator separator; BandProcessor band[3];
    TruePeak truePeak[2]; Loudness loudIn, loudOut, loudFinal;
    Separator::Settings active; int activeSolo = 0;
    double gate = 1.0, wet = 1.0, gain = 1.0, match = 1.0, held[4] {}, levels[3][3] {}, ll = 0, rr = 0, lr = 0, columnPeak[3] {};
    int quiet = 0, columnNow = -1, dotCount = 0; juce::int64 clock = 0;
    std::atomic<bool> pendingReset { false }, clear { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LowEndProcessor)
};
