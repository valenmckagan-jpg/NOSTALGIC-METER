// Nostalgic Meter Pro como programa independiente: el mismo medidor, escuchando directo la placa de audio
#include "AudioHost.h"
#include "../Source/PluginEditor.h"

class MeterWindow final : public juce::DocumentWindow
{
public:
    MeterWindow (MeterProProcessor& p, AudioControl& audio, bool showAudio)
        : DocumentWindow ("Nostalgic Meter Pro", juce::Colour (0xff101214), minimiseButton | closeButton)
    {
        setUsingNativeTitleBar (true);
        auto* editor = new MeterProEditor (p);
        editor->setAudio (&audio);
        if (showAudio) editor->openAudio();
        setContentOwned (editor, true);
        setResizable (false, false);        // el tamano se cambia desde la esquina del medidor o desde el menu
    }
    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }
};

class MeterApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "Nostalgic Meter Pro"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override          { return false; }
    void anotherInstanceStarted (const juce::String&) override { if (window != nullptr) { window->setMinimised (false); window->toFront (true); } }

    void initialise (const juce::String&) override
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Nostalgic Meter Pro"; o.filenameSuffix = "settings"; o.folderName = "Nostalgic Plugins"; o.osxLibrarySubFolder = "Application Support";
        settings = std::make_unique<juce::PropertiesFile> (o);

        proc = std::make_unique<MeterProProcessor>();
        proc->prepareToPlay (48000, 2048);
        juce::MemoryBlock state;
        if (state.fromBase64Encoding (settings->getValue ("meter"))) proc->setStateInformation (state.getData(), (int) state.getSize());

        audio = std::make_unique<AudioHost> (*proc, *settings, AudioHost::systemTypes());
        const bool ready = audio->start();
        window = std::make_unique<MeterWindow> (*proc, *audio, ! ready);
        window->centreWithSize (window->getWidth(), window->getHeight());
        const juce::Point<int> last (settings->getIntValue ("windowX", -99999), settings->getIntValue ("windowY", -99999));
        for (auto& d : juce::Desktop::getInstance().getDisplays().displays)       // solo si ese monitor sigue conectado
            if (d.userArea.contains (last.translated (60, 10))) { window->setTopLeftPosition (last); break; }
        window->setVisible (true);
    }

    void shutdown() override
    {
        if (window != nullptr) { settings->setValue ("windowX", window->getX()); settings->setValue ("windowY", window->getY()); }
        window.reset();
        if (audio != nullptr) audio->save();
        audio.reset();
        if (proc != nullptr)
        {
            juce::MemoryBlock state;
            proc->getStateInformation (state);
            settings->setValue ("meter", state.toBase64Encoding());
            settings->saveIfNeeded();
        }
        proc.reset();
    }
    void systemRequestedQuit() override { quit(); }

private:
    std::unique_ptr<juce::PropertiesFile> settings;
    std::unique_ptr<MeterProProcessor> proc;
    std::unique_ptr<AudioHost> audio;
    std::unique_ptr<MeterWindow> window;
};

START_JUCE_APPLICATION (MeterApp)
