#include "AudioHost.h"

using juce::String;

AudioHost::Types AudioHost::systemTypes()
{
    Types t;
    auto add = [&t] (juce::AudioIODeviceType* p) { if (p != nullptr) t.emplace_back (p); };
    add (juce::AudioIODeviceType::createAudioIODeviceType_ASIO());
    add (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::shared));
    add (juce::AudioIODeviceType::createAudioIODeviceType_WASAPI (juce::WASAPIDeviceMode::exclusive));
    add (juce::AudioIODeviceType::createAudioIODeviceType_ALSA());
    return t;
}

AudioHost::AudioHost (MeterProProcessor& p, juce::PropertiesFile& s, Types t) : proc (p), settings (s), types (std::move (t))
{
    for (auto& k : types) { k->scanForDevices(); k->addListener (this); }
}

AudioHost::~AudioHost()
{
    stopTimer();
    for (auto& k : types) k->removeListener (this);
    cancelPendingUpdate();
    close();
}

bool AudioHost::start()
{
    startTimer (1000);
    if (types.empty()) { error = "Windows no tiene drivers de audio"; return false; }

    input[0] = juce::jmax (0, settings.getIntValue ("inputL", 0));
    input[1] = juce::jmax (0, settings.getIntValue ("inputR", 1));
    const auto wanted = settings.getValue ("driver");
    int found = -1;
    for (size_t i = 0; i < types.size(); ++i) if (types[i]->getTypeName() == wanted) found = (int) i;
    if (found >= 0)
    {
        type = found;
        deviceName = settings.getValue ("device");
        open (0, 0);
        return device != nullptr;
    }

    // Primera vez: la entrada que Windows tiene como predeterminada. No se prueba ningun driver ASIO sin que lo elijan
    for (size_t i = 0; i < types.size(); ++i)
    {
        if (types[i]->getTypeName() == "ASIO") continue;
        type = (int) i;
        const auto names = types[i]->getDeviceNames (true);
        if (names.isEmpty()) continue;
        deviceName = names[juce::jlimit (0, names.size() - 1, types[i]->getDefaultDeviceIndex (true))];
        open (0, 0);
        break;
    }
    return false;     // que la ventana muestre las opciones de audio
}

void AudioHost::save()
{
    if (types.empty()) return;
    settings.setValue ("driver", types[(size_t) type]->getTypeName());
    settings.setValue ("device", deviceName);
    settings.setValue ("device " + types[(size_t) type]->getTypeName(), deviceName);
    settings.setValue ("inputL", input[0].load());
    settings.setValue ("inputR", input[1].load());
}

void AudioHost::close()
{
    if (device != nullptr) { device->stop(); device->close(); device.reset(); }
    running = false;
}

// rate y buffer en 0 = los que la placa ya esta usando, para no cambiarle nada a otro programa
void AudioHost::open (double rate, int size)
{
    close();
    ++changes;
    error = {};
    silentSeconds = 0;
    auto& t = *types[(size_t) type];
    if (deviceName.isEmpty()) { error = t.getDeviceNames (true).isEmpty() ? "Este driver no tiene placas" : "Elige la placa"; return; }
    if (! t.getDeviceNames (true).contains (deviceName)) { error = "Placa desconectada"; return; }

    device.reset (t.createDevice ({}, deviceName));
    if (device == nullptr) { error = "No se pudo abrir la placa"; return; }
    if (device->getLastError().isNotEmpty() && device->getInputChannelNames().isEmpty()) { error = device->getLastError(); device.reset(); return; }

    const int channels = device->getInputChannelNames().size();
    if (channels == 0) { error = "La placa no tiene entradas"; device.reset(); return; }

    const auto rates = device->getAvailableSampleRates();
    if (rate <= 0) rate = device->getCurrentSampleRate();
    if (! rates.isEmpty() && ! rates.contains (rate)) rate = rates.contains (48000.0) ? 48000.0 : rates[0];
    if (size <= 0) size = device->getCurrentBufferSizeSamples();
    if (size <= 0) size = device->getDefaultBufferSize();

    juce::BigInteger ins, outs;
    ins.setRange (0, channels, true);
    auto problem = device->open (ins, outs, rate, size);
    if (problem.isNotEmpty() || ! device->isOpen())       // algunos drivers solo abren si tambien se usan salidas; van en silencio
    {
        outs.setRange (0, juce::jmin (2, device->getOutputChannelNames().size()), true);
        problem = device->open (ins, outs, rate, size);
    }
    if (problem.isNotEmpty() || ! device->isOpen())
    {
        error = problem.isNotEmpty() ? problem : String ("No se pudo abrir la placa");
        device.reset();
        return;
    }
    for (int c = 0; c < 2; ++c) if (input[c] >= channels) input[c] = juce::jmin (c, channels - 1);
    device->start (this);
    save();
}

void AudioHost::pickType (int index)
{
    if (index == type && device != nullptr) return;
    close();
    type = juce::jlimit (0, (int) types.size() - 1, index);
    auto& t = *types[(size_t) type];
    t.scanForDevices();
    const auto names = t.getDeviceNames (true);
    deviceName = settings.getValue ("device " + t.getTypeName());
    if (! names.contains (deviceName))
        deviceName = names.size() == 1 ? names[0] : (t.getTypeName() == "ASIO" || names.isEmpty() ? String() : names[juce::jlimit (0, names.size() - 1, t.getDefaultDeviceIndex (true))]);
    open (0, 0);
}

void AudioHost::pickDevice (const String& name)
{
    deviceName = name;
    open (0, 0);
}

std::vector<AudioControl::Row> AudioHost::rows()
{
    std::vector<Row> r;
    if (types.empty()) return r;

    Row a; a.title = "Driver"; a.on = type;
    for (auto& t : types) a.names.add (t->getTypeName().replace ("Windows Audio (Exclusive Mode)", "Windows (exclusivo)").replace ("Windows Audio", "Windows"));
    a.pick = [this] (int i) { pickType (i); };
    r.push_back (a);

    Row b; b.title = "Placa"; b.names = types[(size_t) type]->getDeviceNames (true); b.on = b.names.indexOf (deviceName);
    b.pick = [this, names = b.names] (int i) { pickDevice (names[i]); };
    r.push_back (b);

    juce::StringArray inputs;
    if (device != nullptr)
    {
        const auto names = device->getInputChannelNames();
        for (int i = 0; i < names.size(); ++i) inputs.add (String (i + 1) + "  " + names[i].trim());
    }
    for (int c = 0; c < 2; ++c)
    {
        Row e; e.title = c == 0 ? "Entrada L" : "Entrada R"; e.names = inputs; e.on = inputs.isEmpty() ? -1 : input[c].load();
        e.pick = [this, c] (int i) { input[c] = i; ++changes; save(); };
        r.push_back (e);
    }

    Row f; f.title = "Frecuencia";
    Row g; g.title = "Buffer";
    if (device != nullptr)
    {
        const auto rates = device->getAvailableSampleRates();
        for (auto q : rates) f.names.add (String (q / 1000.0, 1).replace (".0", "") + " kHz");
        f.on = rates.indexOf (device->getCurrentSampleRate());
        f.pick = [this, rates] (int i) { if (device != nullptr) open (rates[i], device->getCurrentBufferSizeSamples()); };
        const auto sizes = device->getAvailableBufferSizes();
        for (auto q : sizes) g.names.add (String (q));
        g.on = sizes.indexOf (device->getCurrentBufferSizeSamples());
        g.pick = [this, sizes] (int i) { if (device != nullptr) open (device->getCurrentSampleRate(), sizes[i]); };
        if (g.on < 0) { g.names.add (String (device->getCurrentBufferSizeSamples())); g.on = g.names.size() - 1; g.pick = [this, sizes] (int i) { if (device != nullptr && i < sizes.size()) open (device->getCurrentSampleRate(), sizes[i]); }; }
    }
    r.push_back (f); r.push_back (g);
    return r;
}

String AudioHost::status() const
{
    if (error.isNotEmpty()) return error;
    if (device == nullptr) return "Sin placa";
    return silentSeconds >= 2 ? "La placa no manda audio" : "Midiendo";
}

void AudioHost::showPanel()
{
    if (! hasPanel()) return;
    if (device->showControlPanel()) open (0, 0);      // el driver pide reabrir si se cambio algo
}

// Placa conectada o desconectada, o driver reiniciado
void AudioHost::handleAsyncUpdate()
{
    ++changes;
    if (types.empty() || deviceName.isEmpty()) return;
    const bool there = types[(size_t) type]->getDeviceNames (true).contains (deviceName);
    if (device != nullptr && ! there) { close(); error = "Placa desconectada"; }
    else if (device == nullptr && there) open (0, 0);
}

void AudioHost::timerCallback()
{
    const auto now = calls.load();
    const int before = silentSeconds;
    silentSeconds = device == nullptr || now != lastCalls ? 0 : juce::jmin (100, silentSeconds + 1);
    lastCalls = now;
    if ((before >= 2) != (silentSeconds >= 2)) ++changes;
}

void AudioHost::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    proc.prepareToPlay (d->getCurrentSampleRate(), buffer.getNumSamples());
    running = true;
}

void AudioHost::audioDeviceStopped()                { running = false; }
void AudioHost::audioDeviceError (const String&)    { triggerAsyncUpdate(); }

void AudioHost::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut, int samples, const juce::AudioIODeviceCallbackContext&)
{
    for (int c = 0; c < numOut; ++c) if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], samples);
    calls.fetch_add (1);
    for (int at = 0; at < samples;)
    {
        const int n = juce::jmin (samples - at, buffer.getNumSamples());
        for (int c = 0; c < 2; ++c)
        {
            const int k = input[c].load();
            if (k < numIn && in[k] != nullptr) juce::FloatVectorOperations::copy (buffer.getWritePointer (c), in[k] + at, n);
            else juce::FloatVectorOperations::clear (buffer.getWritePointer (c), n);
        }
        juce::AudioBuffer<float> part (buffer.getArrayOfWritePointers(), 2, n);
        proc.processBlock (part, midi);
        at += n;
    }
}
