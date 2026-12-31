// Meter Pro V2 como programa independiente: el mismo medidor, escuchando directo la placa de audio
#include "AudioHost.h"
#include "../Source/PluginEditor.h"

class MeterWindow final : public juce::DocumentWindow
{
public:
    MeterWindow (MeterProProcessor& p, AudioControl& audio, bool showAudio)
        : DocumentWindow ("Meter Pro V2", juce::Colour (0xff101214), minimiseButton | closeButton)
    {
        setUsingNativeTitleBar (true);
        auto* editor = new MeterProEditor (p);
        editor->setAudio (&audio);
        if (showAudio) editor->openAudio();
        editor->onFullScreen = [this] (bool on) { fullScreen (on); };
        setContentOwned (editor, true);
        setResizable (false, false);        // el tamano se cambia desde la esquina del medidor o desde el menu
    }
    MeterProEditor* editor() const { return dynamic_cast<MeterProEditor*> (getContentComponent()); }

    void fullScreen (bool on)
    {
        auto* e = editor();
        if (e == nullptr || e->isFull() == on) return;
        auto& desktop = juce::Desktop::getInstance();
        if (on)
        {
            before = getPosition();
            e->setFull (true);
            desktop.setKioskModeComponent (this, false);
        }
        else
        {
            desktop.setKioskModeComponent (nullptr);
            e->setFull (false);
            setTopLeftPosition (before);
        }
        e->grabKeyboardFocus();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::F11Key) { fullScreen (! (editor() != nullptr && editor()->isFull())); return true; }
        if (k == juce::KeyPress::escapeKey && editor() != nullptr && editor()->isFull()) { fullScreen (false); return true; }
        return DocumentWindow::keyPressed (k);
    }

    juce::Point<int> savedPosition() const { return editor() != nullptr && editor()->isFull() ? before : getPosition(); }

    void closeButtonPressed() override { juce::JUCEApplication::getInstance()->systemRequestedQuit(); }

private:
    juce::Point<int> before;
};

class MeterApp final : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "Meter Pro V2"; }
    const juce::String getApplicationVersion() override { return JucePlugin_VersionString; }
    bool moreThanOneInstanceAllowed() override          { return false; }
    void anotherInstanceStarted (const juce::String&) override { if (window != nullptr) { window->setMinimised (false); window->toFront (true); } }

    void initialise (const juce::String&) override
    {
        juce::PropertiesFile::Options o;
        o.applicationName = "Meter Pro V2"; o.filenameSuffix = "settings"; o.folderName = "Nostalgic Plugins"; o.osxLibrarySubFolder = "Application Support";
        // La primera vez sigue con la placa y los ajustes de la version anterior
        const auto file = o.getDefaultFile(), old = file.getSiblingFile ("Nostalgic Meter Pro.settings");
        if (! file.exists() && old.existsAsFile()) old.copyFileTo (file);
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
        if (settings->getBoolValue ("full")) window->fullScreen (true);
    }

    void shutdown() override
    {
        if (window != nullptr) { const auto p = window->savedPosition(); settings->setValue ("windowX", p.x); settings->setValue ("windowY", p.y); settings->setValue ("full", window->editor() != nullptr && window->editor()->isFull()); }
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
