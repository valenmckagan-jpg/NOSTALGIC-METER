#include <tuple>
// Pruebas del motor y de la interfaz. No forma parte del plugin.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../App/AudioHost.h"
#include <iostream>
#include <thread>

static int fails = 0;
static void check (const juce::String& what, double got, double want, double tol)
{
    const bool ok = std::abs (got - want) <= tol;
    if (! ok) ++fails;
    std::cout << (ok ? "OK    " : "FALLA ") << what << ": " << juce::String (got, 3) << "  (esperado " << want << " +/- " << tol << ")\n";
}
static void set (MeterProProcessor& p, const char* id, float v) { auto* q = p.state.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
using Buffer = juce::AudioBuffer<float>;
static juce::MidiBuffer midi;

struct Tone   // un tono con fase y nivel propios en cada canal
{
    double sr, f, aL = 0.5, aR = 0.5, phR = 0, ph = 0;
    void fill (Buffer& b) { for (int i = 0; i < b.getNumSamples(); ++i, ph += juce::MathConstants<double>::twoPi * f / sr) { b.setSample (0, i, (float) (aL * std::sin (ph))); if (b.getNumChannels() > 1) b.setSample (1, i, (float) (aR * std::sin (ph + phR))); } }
};
struct Music
{
    juce::Random r { 4 }; double sr = 48000, t = 0, lp = 0, last = 0;
    void fill (Buffer& b)
    {
        const double P = 6.283185307;
        for (int i = 0; i < b.getNumSamples(); ++i, t += 1 / sr)
        {
            const double k = std::fmod (t, 1.2), s = std::fmod (t + 0.6, 1.2), h = std::fmod (t, 0.3), n8 = std::fmod (t, 0.3), n = r.nextDouble() * 2 - 1;
            const double kick = 0.75 * std::exp (-k * 13) * std::sin (P * (48 * k + 5.5 * (1 - std::exp (-k * 32)))), snare = 0.32 * std::exp (-s * 24) * n + 0.28 * std::exp (-s * 28) * std::sin (P * 190 * s);
            const double hat = 0.16 * std::exp (-h * 60) * (n - last), f = ((int) (t / 1.2) % 2) ? 65.4 : 55.0, bass = 0.28 * std::exp (-n8 * 3) * (std::sin (P * f * t) + 0.42 * std::sin (P * 2 * f * t) + 0.2 * std::sin (P * 3 * f * t));
            double padL = 0, padR = 0;
            for (double q : { 220.0, 261.6, 329.6 }) { padL += 0.05 * std::sin (P * q * 1.003 * t); padR += 0.05 * std::sin (P * q * 0.997 * t + 1); }
            const double lead = 0.14 * std::exp (-std::fmod (t, 0.45) * 7) * std::sin (P * 880 * t); last = n;
            b.setSample (0, i, (float) std::tanh (kick + snare + bass + padL + 0.5 * hat + 1.2 * lead)); if (b.getNumChannels() > 1) b.setSample (1, i, (float) std::tanh (kick + snare + bass + padR + 1.3 * hat + 0.6 * lead));
        }
    }
};
static void save (const juce::Image& img, const juce::File& f) { juce::FileOutputStream os (f); os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (img, os); }
static juce::Image snap (juce::Component& c, float s = 1.0f) { return c.createComponentSnapshot (c.getLocalBounds(), true, s); }
static void wait (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

// Placa de mentira con 6 entradas y driver propio, para probar el programa independiente
struct FakeDevice final : juce::AudioIODevice, juce::Thread
{
    FakeDevice (const juce::String& n, const juce::String& t) : AudioIODevice (n, t), Thread ("placa") {}
    ~FakeDevice() override { close(); }
    juce::StringArray getOutputChannelNames() override { return { "Out 1", "Out 2" }; }
    juce::StringArray getInputChannelNames() override { return { "Mic/Guitar 1", "Mic/Guitar 2", "Mic 3", "Mic 4", "SPDIF L", "SPDIF R" }; }
    juce::Array<double> getAvailableSampleRates() override { return { 44100, 48000, 88200, 96000 }; }
    juce::Array<int> getAvailableBufferSizes() override { return { 64, 128, 256, 512, 1024 }; }
    int getDefaultBufferSize() override { return 256; }
    juce::String open (const juce::BigInteger& i, const juce::BigInteger& o, double r, int b) override { if (needsOutputs && o.isZero()) return "sin salidas no abre"; in = i; out = o; rate = r; size = b; opened = true; return {}; }
    void close() override { stop(); opened = false; }
    bool isOpen() override { return opened; }
    void start (juce::AudioIODeviceCallback* c) override { cb = c; cb->audioDeviceAboutToStart (this); startThread(); }
    void stop() override { stopThread (2000); if (cb != nullptr) { auto* c = cb; cb = nullptr; c->audioDeviceStopped(); } }
    bool isPlaying() override { return cb != nullptr; }
    juce::String getLastError() override { return {}; }
    int getCurrentBufferSizeSamples() override { return size; }
    double getCurrentSampleRate() override { return rate; }
    int getCurrentBitDepth() override { return 24; }
    juce::BigInteger getActiveOutputChannels() const override { return out; }
    juce::BigInteger getActiveInputChannels() const override { return in; }
    int getOutputLatencyInSamples() override { return 0; }
    int getInputLatencyInSamples() override { return 0; }
    bool hasControlPanel() const override { return true; }
    void run() override      // entrada n = tono de 1 kHz a -10 n dBFS
    {
        juce::AudioBuffer<float> a (6, size), b (2, size); double ph = 0;
        while (! threadShouldExit())
        {
            for (int i = 0; i < size; ++i, ph += 6.283185307 * 1000 / rate) for (int c = 0; c < 6; ++c) a.setSample (c, i, (float) (std::pow (10.0, -(c + 1) / 2.0) * std::sin (ph)));
            for (int c = 0; c < 2; ++c) for (int i = 0; i < size; ++i) b.setSample (c, i, 9.0f);
            cb->audioDeviceIOCallbackWithContext (a.getArrayOfReadPointers(), 6, b.getArrayOfWritePointers(), out.countNumberOfSetBits(), size, {});
            if (! out.isZero()) outputPeak = std::max (outputPeak.load(), b.getMagnitude (0, size));
            sleep ((int) (1000.0 * size / rate));
        }
    }
    juce::BigInteger in, out; double rate = 96000; int size = 256; bool opened = false; juce::AudioIODeviceCallback* cb = nullptr;
    static inline bool needsOutputs = false; static inline std::atomic<float> outputPeak { 0 };
};
struct FakeType final : juce::AudioIODeviceType
{
    FakeType (const juce::String& t, juce::StringArray n) : AudioIODeviceType (t), names (n) {}
    void scanForDevices() override {}
    juce::StringArray getDeviceNames (bool) const override { return names; }
    int getDefaultDeviceIndex (bool) const override { return 0; }
    int getIndexOfDevice (juce::AudioIODevice* d, bool) const override { return d != nullptr ? names.indexOf (d->getName()) : -1; }
    bool hasSeparateInputsAndOutputs() const override { return false; }
    juce::AudioIODevice* createDevice (const juce::String& o, const juce::String& i) override { ++created; return new FakeDevice (o.isNotEmpty() ? o : i, getTypeName()); }
    void change (juce::StringArray n) { names = n; callDeviceChangeListeners(); }
    juce::StringArray names; int created = 0;
};

#include "Nivel.h"

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String what = argc > 1 ? argv[1] : "todo";

    if (what == "fotos")
    {
        const juce::File dir (argv[2]);
        MeterProProcessor p; p.prepareToPlay (48000, 512);
        std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor()));
        ed->addToDesktop (0); ed->setVisible (true);
        Music g; Buffer b (2, 480);
        auto run = [&] (int ms) { for (int k = 0; k < ms / 10; ++k) { g.fill (b); p.processBlock (b, midi); wait (10); } };
        auto shot = [&] (const char* name, int ms = 500) { run (ms); save (snap (*ed), dir.getChildFile (juce::String (name) + ".png")); };
        run (5500);
        const char* names[] { "vu", "gonio", "scope", "corr", "fft" };
        for (int v = 0; v < 5; ++v) { set (p, "view", (float) v); ed->openMenu (false); shot (names[v], v == 4 ? 2500 : 900); ed->openMenu (true); shot ((juce::String (names[v]) + "_menu").toRawUTF8()); }
        ed->capture (0); set (p, "fchannel", 4); run (2500); ed->capture (1); set (p, "fchannel", 2); set (p, "peaks", 0); ed->openMenu (false); shot ("fft_capturas", 1500);
        set (p, "peaks", 1); set (p, "fchannel", 4); ed->typeValue ("tilt", "4,55"); ed->typeValue ("block", "512"); ed->openMenu (true); shot ("fft_512", 1500); ed->typeValue ("block", "64k"); shot ("fft_65536", 2500); set (p, "fchannel", 2); ed->typeValue ("tilt", "3"); ed->typeValue ("block", "auto");
        ed->typeValue ("flo", "30"); ed->typeValue ("fhi", "0,5k"); set (p, "bits", 1); ed->openMenu (true); shot ("fft_rango");
        set (p, "view", 3); set (p, "bands", 2); ed->openMenu (false); shot ("corr31", 1200); set (p, "bands", 1); p.skin = 1; p.tint = 1; ed->openMenu (true); shot ("corr10_alu", 1200);
        set (p, "view", 2); set (p, "zh", 480); ed->openMenu (false); shot ("scope_lejos"); set (p, "zh", 3); set (p, "channel", 3); p.tint = 2; shot ("scope_cerca"); set (p, "channel", 2); set (p, "zv", 4); set (p, "zh", 40); ed->openMenu (true, true); shot ("scope_skin");
        set (p, "view", 0); set (p, "vumeters", 0); set (p, "vumode", 1); p.skin = 0; ed->openMenu (false); shot ("vu_uno"); set (p, "vumode", 2); ed->openMenu (true); shot ("vu_dbfs_menu");
        set (p, "view", 1); set (p, "dots", 1); set (p, "persist", 90); ed->openMenu (false); shot ("gonio_puntos", 1500);
        ed.reset(); photosLevel (dir); return 0;
    }

    if (what == "placa")     // ventana con la placa simulada, para probar las listas con el mouse
    {
        const auto file = juce::File::createTempFile (".settings"); juce::PropertiesFile::Options o; juce::PropertiesFile cfg (file, o); MeterProProcessor p; AudioHost::Types t; t.emplace_back (new FakeType ("ASIO", { "MOTU Audio ASIO" })); t.emplace_back (new FakeType ("Windows Audio", { "Mic" }));
        AudioHost h (p, cfg, std::move (t)); h.start(); std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor())); ed->setAudio (&h); ed->openAudio(); ed->addToDesktop (0); ed->setTopLeftPosition (0, 0); ed->setVisible (true);
        wait (juce::String (argv[2]).getIntValue()); std::cout << "driver=" << h.rows()[0].on << " rate=" << h.rows()[2].on << std::endl; ed.reset(); file.deleteFile(); return 0;
    }

    if (what == "ventana")   // para probar con mouse y teclado de verdad
    {
        MeterProProcessor p; p.prepareToPlay (48000, 512); set (p, "view", (float) juce::String (argv[3]).getIntValue());
        std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor())); ed->openMenu (true); ed->addToDesktop (0); ed->setTopLeftPosition (0, 0); ed->setVisible (true);
        for (auto* id : { "zh", "tilt", "flo", "fhi", "menu", "capA", "FFT ANALYZER", "24 BIT" }) { const auto c = ed->centreOf (id); std::cout << id << " " << c.x << " " << c.y << std::endl; }
        Music g; Buffer b (2, 480); const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) juce::String (argv[2]).getIntValue();
        while (juce::Time::getMillisecondCounter() < end) { g.fill (b); p.processBlock (b, midi); wait (10); }
        std::cout << "FINAL"; for (auto* id : { "view", "zh", "zv", "tilt", "flo", "fhi", "bits" }) std::cout << " " << id << "=" << p.value (id); std::cout << " capA=" << (int) p.captures[0].used() << (int) p.captures[0].visible << std::endl;
        return 0;
    }

    if (what == "nivel") { testLevel(); testConsole (argc > 2 ? argv[2] : nullptr); std::cout << (fails == 0 ? "TODO BIEN\n" : "FALLAS: ") << fails << std::endl; return fails; }
    testLevel(); testConsole (nullptr);

    std::cout << "--- Programa independiente\n";
    {
        const auto file = juce::File::createTempFile (".settings"); juce::PropertiesFile::Options o; juce::PropertiesFile cfg (file, o);
        FakeType* asio = nullptr; FakeType* win = nullptr;
        auto types = [&] { AudioHost::Types t; asio = new FakeType ("ASIO", { "MOTU Audio ASIO", "ASIO4ALL v2" }); win = new FakeType ("Windows Audio", { juce::String::fromUTF8 ("Micrófono (MOTU 4pre)") }); t.emplace_back (asio); t.emplace_back (win); return t; };
        MeterProProcessor p; set (p, "vumode", 2);
        {
            AudioHost h (p, cfg, types());
            check ("Primera vez: muestra el panel de audio", h.start() ? 1 : 0, 0, 0); check ("   no toca los drivers ASIO", asio->created, 0, 0); check ("   mide con la entrada de Windows", h.working() ? 1 : 0, 1, 0);
            h.rows()[0].pick (0); check ("ASIO con dos placas: pide elegir", h.working() ? 1 : 0, 0, 0); std::cout << "      " << h.status() << "\n";
            h.rows()[1].pick (0); wait (1200); check ("MOTU abierta", h.working() ? 1 : 0, 1, 0); check ("   respeta los 96 kHz de la placa", p.getSampleRate() > 0 ? 0 : p.ring.rate.load(), 96000, 0);
            check ("   entrada 1 en L (dBFS)", p.reading (0), -10, 0.2); check ("   entrada 2 en R (dBFS)", p.reading (1), -20, 0.2);
            for (int i = 0; i < 6; ++i) { h.setLinked (i / 2, false); h.strip (i).on = i == 2 || i == 3; } h.strip (3).side = 1; h.strip (2).side = 2; h.stripsChanged(); wait (4000); check ("   entrada 4 en L", p.reading (0), -40, 0.3); check ("   entrada 3 en R", p.reading (1), -30, 0.3);
            h.rows()[2].pick (1); h.rows()[3].pick (0); check ("Cambio a 48 kHz", p.ring.rate.load(), 48000, 0); check ("   buffer 64", h.rows()[3].on, 0, 0);
            asio->change ({ "ASIO4ALL v2" }); wait (100); check ("Placa desenchufada", h.working() ? 1 : 0, 0, 0); std::cout << "      " << h.status() << "\n";
            asio->change ({ "MOTU Audio ASIO", "ASIO4ALL v2" }); wait (100); check ("   vuelve sola al enchufarla", h.working() ? 1 : 0, 1, 0);

            std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor())); ed->setAudio (&h); ed->addToDesktop (0); ed->setVisible (true); ed->openAudio(); wait (600); if (argc > 2) save (snap (*ed), juce::File (argv[2]).getChildFile ("audio.png")); set (p, "view", 4); ed->openMenu (true); wait (600); if (argc > 2) save (snap (*ed), juce::File (argv[2]).getChildFile ("audio_fft.png")); set (p, "view", 1);
            h.save();
        }
        FakeDevice::needsOutputs = true;
        {
            AudioHost h (p, cfg, types()); check ("Al volver a abrir recuerda la placa", h.start() ? 1 : 0, 1, 0); wait (300); check ("   y las entradas", (h.strip (3).on.load() ? h.strip (3).side.load() : 0) * 10 + (h.strip (0).on.load() ? 1 : 0), 10, 0); check ("Driver que exige salidas: van en silencio", FakeDevice::outputPeak.load(), 0, 0);
        }
        file.deleteFile();
    }

    std::cout << "--- FFT\n";
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (double f : { 3.0, 31.0, 1000.0, 15000.0 })
        {
            MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (sr, 512);
            Tone g { sr, f, 1.0, 0.5 }; Buffer b (2, 512);
            for (double t = 0; t < 3.0; t += 512 / sr) { g.fill (b); p.processBlock (b, midi); }
            Spectrum s; s.compute (p.ring, Spectrum::chL);
            auto top = [&] { std::vector<float> db; for (auto v : s.power) db.push_back ((float) (10 * std::log10 (v + 1e-32))); float best = -999; for (double q = f * 0.9; q < f * 1.1; q *= 1.0005) best = std::max (best, readSpectrum (db.data(), s.highCount, s.highBin, s.deepBin, q * 0.9999, q, q * 1.0001)); return best; };
            check ("L " + juce::String (f, 0) + " Hz a " + juce::String (sr / 1000, 1) + " kHz (dBFS)", top(), -0.9, 1.0);
            if (f == 1000.0) { s.compute (p.ring, Spectrum::chR); check ("   R", top(), -6.72, 0.75); s.compute (p.ring, Spectrum::chMid); check ("   Mid", top(), -3.2, 0.75); s.compute (p.ring, Spectrum::chSide); check ("   Side", top(), -12.74, 0.75);
                std::vector<double> q = s.power; double floor = 0; for (int i = (int) (8000 / s.highBin); i < s.highCount; ++i) floor = std::max (floor, q[(size_t) i]); check ("   piso lejos del tono, por debajo de -140", std::max (0.0, 10 * std::log10 (floor + 1e-32) + 140), 0, 0); }
        }

    for (double sr : { 48000.0, 192000.0 })
        for (int block = 1; block <= 8; ++block)
        {
            MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (sr, 512); const int n = Spectrum::blockSize (block); const double f = std::round (3000.0 * n / sr) * sr / n;
            Tone g { sr, f, 0.5, 0.5 }; Buffer b (2, 512); for (int i = 0; i < 300; ++i) { g.fill (b); p.processBlock (b, midi); }
            Spectrum s; s.compute (p.ring, Spectrum::chL, block); size_t best = 0; for (size_t i = 0; i < s.power.size(); ++i) if (s.power[i] > s.power[best]) best = i;
            check ("Block " + juce::String (n) + " a " + juce::String (sr / 1000) + " kHz: nivel", 10 * std::log10 (s.power[best]), -6.02, 0.02); check ("   frecuencia", (double) best * s.highBin, f, 0.01);
        }

    std::cout << "--- Correlacion y balance\n";
    for (int bands : { 0, 1, 2 })
        for (auto test : { std::pair<double, double> { 0, 1 }, { juce::MathConstants<double>::pi, -1 }, { juce::MathConstants<double>::halfPi, 0 }, { juce::MathConstants<double>::pi / 3, 0.5 } })
            for (double f : { 80.0, 1000.0, 10000.0 })
            {
                MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (48000, 512); set (p, "view", 3); set (p, "bands", (float) bands); set (p, "resp", 200);
                Tone g { 48000, f, 0.5, 0.25, test.first }; Buffer b (2, 512);
                for (int i = 0; i < 280; ++i) { g.fill (b); p.processBlock (b, midi); }
                int k = 0; const int n = p.bandCount();
                if (n == 4) k = f < 200 ? 0 : (f < 2000 ? 1 : 3); else { double best = 1e9; for (int i = 0; i < n; ++i) { const double d = std::abs (std::log (bandNominal[(size_t) (n == 10 ? 2 + 3 * i : i)] / f)); if (d < best) { best = d; k = i; } } }
                const double got = p.phase.band[(size_t) k].load();
                if (std::abs (got - test.second) > 0.02 || std::abs (p.phase.total.load() - test.second) > 0.02) check (juce::String (n) + " bandas, " + juce::String (f, 0) + " Hz", got, test.second, 0.02);
                if (bands == 0 && f == 1000.0) { check ("Fase total", p.phase.total.load(), test.second, 0.01); check ("   4 bandas", got, test.second, 0.02); check ("   L % (el doble de nivel)", p.phase.balance.load() * 100, 66.67, 0.2); }
            }
    { MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (48000, 512); set (p, "view", 3); Buffer b (2, 512); b.clear(); for (int i = 0; i < 20; ++i) p.processBlock (b, midi); check ("Silencio: sin lectura de fase", p.phase.total.load(), noSignal, 0); check ("Silencio: sin balance", p.phase.balance.load(), -1, 0); }

    std::cout << "--- VU\n";
    { MeterProProcessor p; p.prepareToPlay (48000, 256); Tone g { 48000, 1000, 0.12589, 0.0631 }; Buffer b (2, 256); for (int i = 0; i < 800; ++i) { g.fill (b); p.processBlock (b, midi); }
      check ("Senoide a -18 dBFS = 0 VU", p.reading (0), 0, 0.1); check ("R a -24 dBFS = -6 VU", p.reading (1), -6, 0.1); set (p, "vumode", 2); check ("dBFS", p.reading (0), -18, 0.1); set (p, "vumode", 0); set (p, "cal", -14); check ("Calibrado a -14", p.reading (0), -4, 0.1); }

    std::cout << "--- Audio intacto y senales rotas\n";
    {
        MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (48000, 512); set (p, "view", 3); set (p, "bands", 2);
        juce::Random r (7); Buffer b (2, 5000), c (2, 5000); for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 5000; ++i) b.setSample (ch, i, r.nextFloat() * 2 - 1);
        c.makeCopyOf (b); p.processBlock (b, midi); double diff = 0; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 5000; ++i) diff = std::max (diff, (double) std::abs (b.getSample (ch, i) - c.getSample (ch, i)));
        check ("Diferencia entre entrada y salida", diff, 0, 0);
        const float bad[] { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0e30f, 1.0e-40f }; for (int i = 0; i < 5000; ++i) { b.setSample (0, i, bad[i % 4]); b.setSample (1, i, bad[(i + 1) % 4]); }
        p.processBlock (b, midi); Tone g { 48000, 1000 }; Buffer d (2, 512); for (int i = 0; i < 600; ++i) { g.fill (d); p.processBlock (d, midi); }
        check ("Se recupera despues de NaN e infinitos", p.phase.total.load(), 1, 0.01); Buffer empty (2, 0); p.processBlock (empty, midi); juce::AudioBuffer<double> dbl (2, 512); dbl.clear(); p.processBlock (dbl, midi); std::cout << "OK    Bloque vacio y doble precision\n";
    }

    std::cout << "--- Valores escritos\n";
    {
        MeterProProcessor p; p.prepareToPlay (48000, 512); std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor()));
        struct { const char* id; const char* text; double want; } list[] { { "zh", "25", 25 }, { "zh", "0,5 ms/div", 0.5 }, { "zv", "x3.5", 3.5 }, { "flo", "35 Hz", 35 }, { "fhi", "12,5k", 12500 }, { "fhi", "15 kHz", 15000 }, { "tilt", "4,5", 4.5 }, { "cal", "-14.5", -14.5 }, { "cal", "20", -20 }, { "x1", "150", 150 }, { "x3", "6k", 6000 }, { "resp", "1.2 s", 1200 }, { "persist", "80 %", 80 }, { "trig", "-25", -25 }, { "tilt", "99", 12 }, { "block", "4096", 4 }, { "block", "5000", 4 }, { "block", "16k", 6 }, { "block", "999999", 8 }, { "block", "auto", 0 }, { "lgoal", "16", -16 }, { "lthr", "auto", -111 }, { "lthr", "-75", -75 } };
        for (auto& t : list) { ed->typeValue (t.id, t.text); check (juce::String (t.id) + " <- \"" + t.text + "\"", p.value (t.id), t.want, std::abs (t.want) * 0.0005 + 0.001); }
        check ("Texto sin numero se ignora", ed->typeValue ("tilt", "hola") ? 1 : 0, 0, 0);
        ed->typeValue ("flo", "14000"); check ("Graves empuja a Agudos una octava", p.value ("fhi"), 28000, 30);
        for (auto* id : { "zh", "zv", "flo", "fhi", "x1", "x2", "x3", "resp" }) { auto* q = p.state.getParameter (id); for (float v : { 0.0f, 0.3f, 1.0f }) { const float back = q->convertTo0to1 (q->convertFrom0to1 (v)); if (std::abs (back - v) > 1e-3f) check (juce::String (id) + " ida y vuelta", back, v, 1e-3); } }
    }

    std::cout << "--- Proyecto guardado\n";
    {
        MeterProProcessor p; p.prepareToPlay (48000, 512); std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor())); ed->addToDesktop (0); ed->setVisible (true); set (p, "view", 4);
        Music g; Buffer b (2, 512); for (int i = 0; i < 120; ++i) { g.fill (b); p.processBlock (b, midi); wait (6); }
        ed->capture (2); p.skin = 1; p.tint = 2; set (p, "tilt", 4.5f); set (p, "freeze", 0); set (p, "block", 8); for (int i = 0; i < 120; ++i) { g.fill (b); p.processBlock (b, midi); wait (6); } ed->capture (3); set (p, "freeze", 1); juce::MemoryBlock mb; p.getStateInformation (mb); std::cout << "      tamano " << mb.getSize() / 1024 << " KB\n";
        MeterProProcessor q; q.setStateInformation (mb.getData(), (int) mb.getSize()); check ("Curva", q.value ("tilt"), 4.5, 0.01); check ("Aspecto y color", q.skin * 10 + q.tint, 12, 0); check ("No abre congelado", q.choice ("freeze"), 0, 0); check ("Pantalla", q.choice ("view"), 4, 0);
        check ("Captura C guardada", q.captures[2].used() && q.captures[2].visible ? 1 : 0, 1, 0); double worst = 0; for (size_t i = 0; i < p.captures[2].db.size(); ++i) worst = std::max (worst, (double) std::abs (p.captures[2].db[i] - q.captures[2].db[i])); check ("   diferencia (dB)", worst, 0, 0.006); check ("Captura D con block 65536", q.captures[3].highCount, 32769, 0); check ("   sin FFT fina", q.captures[3].deepBin, 0, 0); check ("Block size guardado", q.choice ("block"), 8, 0);
    }

    std::cout << "--- Proyectos de la version 2.0\n";
    for (auto [unit, resp, want] : { std::tuple (5, 1, (int) unitLUFS), std::tuple (1, 2, (int) unitPeak), std::tuple (4, 0, (int) unitRMS) })
    {
        MeterProProcessor p; auto t = p.state.copyState(); auto c = t.getChildWithProperty ("id", "lshow"); t.removeChild (c, nullptr);
        for (auto [id, v] : { std::pair<const char*, float> ("lunit", (float) unit), std::pair<const char*, float> ("lcal", 22.0f) }) { juce::ValueTree q ("PARAM"); q.setProperty ("id", id, nullptr); q.setProperty ("value", v, nullptr); t.appendChild (q, nullptr); }
        t.getChildWithProperty ("id", "lresp").setProperty ("value", (float) resp, nullptr); juce::MemoryBlock mb; juce::AudioProcessor::copyXmlToBinary (*t.createXml(), mb); p.setStateInformation (mb.getData(), (int) mb.getSize());
        { auto m = p.state.copyState(); m.getChildWithProperty ("id", "vumode").setProperty ("value", 3.0f, nullptr); m.getChildWithProperty ("id", "vurange").setProperty ("value", 3.0f, nullptr); juce::MemoryBlock k; juce::AudioProcessor::copyXmlToBinary (*m.createXml(), k); MeterProProcessor q; q.setStateInformation (k.getData(), (int) k.getSize()); check ("VU en SPL pasa a dBFS", q.choice ("vumode") * 10 + q.choice ("vurange"), 20, 0); }
        check ("Unidad " + juce::String (unit) + ", respuesta " + juce::String (resp), p.choice ("lshow"), want, 0);
    }

    std::cout << "--- Procesador\n";
    for (double sr : { 48000.0, 192000.0 })
        for (int v : { 4, 3, 5 })
        {
            MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (sr, 512); set (p, "view", (float) v); set (p, "bands", 2); set (p, "lbands", 2); set (p, "lweight", 1); Music g; Buffer b (2, 512); g.fill (b);
            const double t0 = juce::Time::getMillisecondCounterHiRes(); const int n = (int) (10 * sr / 512); for (int i = 0; i < n; ++i) p.processBlock (b, midi);
            check (juce::String (v == 3 ? "Correlador 31 bandas" : (v == 5 ? "Nivel A 31 bandas y LUFS" : "FFT")) + " a " + juce::String (sr / 1000, 0) + " kHz (% de un nucleo)", (juce::Time::getMillisecondCounterHiRes() - t0) / 100, 0, sr > 100000 ? 16 : 5);
        }
    {
        MeterProProcessor p; p.prepareToPlay (48000, 512); std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor())); Music g; Buffer b (2, 512); for (int i = 0; i < 500; ++i) { g.fill (b); p.processBlock (b, midi); }
        const char* names[] { "VU", "Goniometro", "Osciloscopio", "Correlador", "FFT", "Nivel" };
        for (int v = 0; v < 6; ++v) { set (p, "view", (float) v); set (p, "zh", 480); for (int i = 0; i < 4; ++i) { wait (40); snap (*ed); } const double t0 = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 20; ++i) snap (*ed); check (juce::String ("Dibujar un cuadro: ") + names[v] + " (ms)", (juce::Time::getMillisecondCounterHiRes() - t0) / 20, 0, 25); }
    }

    std::cout << "--- 3000 cambios rapidos con audio y automatizacion en otros hilos\n";
    {
        MeterProProcessor p; p.prepareToPlay (48000, 128); std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor())); ed->addToDesktop (0); ed->setVisible (true);
        std::atomic<bool> run { true };
        std::thread audio ([&] { juce::MidiBuffer mm; Music g; Buffer b (2, 128); while (run) { g.fill (b); p.processBlock (b, mm); std::this_thread::sleep_for (std::chrono::microseconds (400)); } });
        std::thread host ([&] { juce::Random r (5); while (run) { set (p, "bands", (float) r.nextInt (3)); set (p, "x1", 30 + (float) r.nextInt (1900)); set (p, "view", (float) r.nextInt (6)); set (p, "lbands", (float) r.nextInt (3)); set (p, "lweight", (float) r.nextInt (3)); set (p, "lshow", (float) r.nextInt (3)); juce::MemoryBlock mb; p.getStateInformation (mb); std::this_thread::sleep_for (std::chrono::milliseconds (3)); } });
        juce::Random r (9);
        for (int k = 0; k < 3000; ++k)
        {
            switch (r.nextInt (10))
            {
                case 0: p.skin = r.nextInt (2); p.tint = r.nextInt (3); break;
                case 1: set (p, "freeze", (float) r.nextInt (2)); break;
                case 2: ed->openMenu (r.nextBool(), r.nextBool()); break;
                case 3: ed->capture (r.nextInt (4)); break;
                case 4: { static const char* ids[] { "zh", "zv", "flo", "fhi", "tilt", "persist", "pos", "trig", "resp", "cal" }; p.state.getParameter (ids[r.nextInt (10)])->setValueNotifyingHost (r.nextFloat()); break; }
                case 5: { static const char* ids[] { "channel", "fchannel", "bits", "vumode", "vurange", "vumeters", "dots", "peaks", "block", "lhist", "lresp", "lrange", "lgoal" }; p.state.getParameter (ids[r.nextInt (13)])->setValueNotifyingHost (r.nextFloat()); break; }
                case 6: ed->setSize (560 + r.nextInt (900), 380 + r.nextInt (600)); break;
                case 7: { juce::MemoryBlock mb; p.getStateInformation (mb); p.setStateInformation (mb.getData(), (int) mb.getSize()); break; }
                default: snap (*ed); break;
            }
            if (k % 3 == 0) wait (2);
            if (k % 300 == 0) { ed.reset(); ed.reset (dynamic_cast<MeterProEditor*> (p.createEditor())); ed->addToDesktop (0); ed->setVisible (true); }
        }
        run = false; audio.join(); host.join(); ed.reset(); check ("Ventanas abiertas al cerrar", p.editorsOpen.load(), 0, 0);
    }
    std::cout << (fails == 0 ? "\nTODO BIEN\n" : "\nFALLAS: " + juce::String (fails).toStdString() + "\n");
    return fails;
}
