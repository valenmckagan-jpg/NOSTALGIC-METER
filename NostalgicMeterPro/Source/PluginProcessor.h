#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "Bands.h"
#include "MeterEngine.h"
#include "Level.h"
#include "Spectrum.h"

enum View { viewVU = 0, viewGonio, viewScope, viewCorr, viewFFT, viewLevel, numViews, viewConsole = numViews };
enum LevelUnit { unitFS = 0, unitU, unitM, unitW, unitSPL, unitLUFS, numUnits };

class MeterProProcessor : public juce::AudioProcessor
{
public:
    MeterProProcessor();

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Meter Pro V2"; }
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
    int bandCount() const { static const int n[] { 4, 10, 31 }; return n[juce::jlimit (0, 2, choice ("bands"))]; }
    void crossovers (float* f) const;        // siempre en orden, aunque los controles se crucen
    int levelBands() const { static const int n[] { 4, 10, 31 }; return n[juce::jlimit (0, 2, choice ("lbands"))]; }
    float unitOffset (int unit) const;       // cuanto vale 0 dBFS en esa unidad
    float levelOf (const std::array<std::atomic<float>, 2>&) const;   // L, R o el promedio de los que reciben senal
    float reading (int channel) const;       // valor de la aguja segun el modo

    juce::AudioProcessorValueTreeState state;
    ChannelMeter meters[2];
    PhaseMeter phase;
    LevelMeter level;
    Loudness loudness;
    std::atomic<bool> paused { false };
    std::atomic<int> fed { 3 };              // que lados reciben audio: 1 = L, 2 = R, 3 = los dos
    Ring ring;
    std::atomic<juce::uint32> blocks { 0 };
    std::atomic<int> editorsOpen { 0 }, skin { 0 }, tint { 0 };
    std::atomic<float> zoom { 1.0f };

    juce::CriticalSection captureLock;
    Capture captures[4];

private:
    template <typename T> void measure (juce::AudioBuffer<T>&);
    juce::AudioBuffer<float> scratch;
    RingWriter writer { ring };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MeterProProcessor)
};
