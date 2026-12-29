#pragma once
#include "../Source/PluginProcessor.h"
#include "../Source/AudioControl.h"

// Entrada de audio del programa independiente. Abre solo la placa que se elige, escucha sus entradas y no manda sonido a las salidas.
class AudioHost final : public AudioControl,
                        private juce::AudioIODeviceCallback,
                        private juce::AudioIODeviceType::Listener,
                        private juce::AsyncUpdater,
                        private juce::Timer
{
public:
    using Types = std::vector<std::unique_ptr<juce::AudioIODeviceType>>;
    static Types systemTypes();

    AudioHost (MeterProProcessor&, juce::PropertiesFile&, Types);
    ~AudioHost() override;

    bool start();        // abre lo ultimo que se uso; false = no quedo ninguna placa abierta
    void save();

    std::vector<Row> rows() override;
    juce::String status() const override;
    bool working() const override { return device != nullptr && running.load(); }
    bool hasPanel() const override { return device != nullptr && device->hasControlPanel(); }
    void showPanel() override;
    int revision() const override { return changes; }

private:
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override;
    void audioDeviceError (const juce::String&) override;
    void audioDeviceListChanged() override { triggerAsyncUpdate(); }
    void handleAsyncUpdate() override;
    void timerCallback() override;

    void pickType (int index);
    void pickDevice (const juce::String& name);
    void open (double rate, int buffer);
    void close();

    MeterProProcessor& proc;
    juce::PropertiesFile& settings;
    Types types;
    int type = 0;
    juce::String deviceName, error;
    std::unique_ptr<juce::AudioIODevice> device;
    std::atomic<int> input[2] { { 0 }, { 1 } };
    std::atomic<bool> running { false };
    std::atomic<juce::uint32> calls { 0 };
    juce::uint32 lastCalls = 0;
    int silentSeconds = 0, changes = 0;
    juce::AudioBuffer<float> buffer { 2, 2048 };
    juce::MidiBuffer midi;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioHost)
};
