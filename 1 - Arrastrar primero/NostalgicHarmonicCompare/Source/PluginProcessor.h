#pragma once
#include "Engine.h"

struct Capture
{
    bool used = false, visible = true;
    Spectrum data;
    double tone = 0.0, offset = 0.0;            // offset: nivelado de CALIBRAR, en dB
    double from = 0.0, to = 0.0;                // zona capturada; to = 0 si es completa
    double noiseFrom = 1.0, noiseTo = 96000.0;
    Harmonics harmonics;                        // calculado
    Noise noise;
    bool zoned() const { return to > from; }
    void measure() { if (tone > 0.0) harmonics = measureHarmonics (data, tone); noise = measureNoise (data, noiseFrom, noiseTo); }
};

struct Config
{
    Settings fft;
    int mode = 0;               // 0 armónicos, 1 ruido
    int tilt = 0;               // 0, 3, 4.5 y 6 dB por octava
    int weighting = 0;          // plana, A, ITU 468
    int bits = 2;               // 16, 20, 24, 32: fija el mínimo
    int channel = 0;            // L, R, L+R
    int view = 0;               // 0 = H1 a H10, 1 = completa
    int skin = 0;
    double top = 0.0, bottom = -144.0;
    double from = 1.0, to = 96000.0;            // rango del modo Ruido
    double offset = 0.0;
    double tiltDb() const { static const double t[] { 0.0, 3.0, 4.5, 6.0 }; return t[juce::jlimit (0, 3, tilt)]; }
    static double bottomFor (int b) { static const double d[] { -96.0, -120.0, -144.0, -192.0 }; return d[juce::jlimit (0, 3, b)]; }
};

class HarmonicCompareProcessor : public juce::AudioProcessor
{
public:
    HarmonicCompareProcessor();
    ~HarmonicCompareProcessor() override;

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&) override  { process (b); }
    void processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer&) override { process (b); }
    bool supportsDoublePrecisionProcessing() const override { return true; }

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Nostalgic Harmonic Compare"; }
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

    // Todo esto se usa desde la ventana
    static Link& link() { static Link l; return l; }
    void changed();                                             // avisa al programa que hay algo para guardar
    void apply();                                               // pasa la configuración al motor y al generador
    double sampleRate() const { return rate.load(); }
    double exactTone() const { return Grid::frequency (link().tone.load(), juce::jmax (8000.0, rate.load()), link().block.load()); }

    static constexpr int slots = 4;
    Config config;
    std::array<std::array<Capture, slots>, 2> captures;         // [modo][lugar]
    std::array<juce::String, slots> names;
    std::atomic<bool> generator { false };                      // rol: generador o analizador
    Engine engine;
    std::atomic<float> zoom { 1.0f };
    std::atomic<int> loads { 0 };

private:
    template <typename T> void process (juce::AudioBuffer<T>&);
    juce::ValueTree save (const Capture&) const;
    static bool load (Capture&, const juce::ValueTree&);

    std::atomic<double> rate { 0.0 };
    std::atomic<int> channelChoice { 0 };
    std::vector<double> mono;
    juce::int64 phase = 0, modulus = 1;
    double gain = 0.0, wet = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (HarmonicCompareProcessor)
};
