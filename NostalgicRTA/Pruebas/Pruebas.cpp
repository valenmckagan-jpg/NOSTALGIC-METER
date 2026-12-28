// Pruebas del motor y de la interfaz. No forma parte del plugin.
#include "../Source/PluginProcessor.h"
#include <iostream>
#include <thread>

static int fails = 0;
static void check (const juce::String& what, double got, double want, double tol)
{
    const bool ok = std::abs (got - want) <= tol;
    if (! ok) ++fails;
    std::cout << (ok ? "OK    " : "FALLA ") << what << ": " << juce::String (got, 3) << "  (esperado " << want << " +/- " << tol << ")\n";
}
static void set (NostalgicRTAProcessor& p, const char* id, float v)
{
    auto* q = p.state.getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (v));
}
using Buffer = juce::AudioBuffer<float>;
struct Sine
{
    double sr, ph = 0;
    void fill (Buffer& b, double amp, double f)
    {
        for (int i = 0; i < b.getNumSamples(); ++i, ph += juce::MathConstants<double>::twoPi * f / sr)
            for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, (float) (amp * std::sin (ph)));
    }
};
struct Music   // graves con golpe, medios y brillo, distinto en L y R
{
    juce::Random r { 4 }; double t = 0, lp = 0, hp = 0;
    void fill (Buffer& b)
    {
        for (int i = 0; i < b.getNumSamples(); ++i, t += 1 / 48000.0)
        {
            const double beat = std::fmod (t, 0.5), env = std::exp (-beat / 0.12), n = r.nextDouble() * 2 - 1;
            lp += (n - lp) * 0.08; hp = n - lp;
            const double x = 0.5 * env * std::sin (t * 390) + 0.16 * std::sin (t * 1380) + 0.10 * std::sin (t * 3450) + 0.25 * lp + 0.05 * hp * (0.4 + std::exp (-std::fmod (t, 0.25) / 0.05));
            b.setSample (0, i, (float) (0.8 * x)); b.setSample (1, i, (float) (0.7 * x + 0.03 * n));
        }
    }
};
static int differ (const juce::Image& x, const juce::Image& y)
{
    if (x.getWidth() != y.getWidth() || x.getHeight() != y.getHeight()) return 999999;
    int diff = 0;
    for (int yy = 0; yy < x.getHeight(); yy += 2) for (int xx = 0; xx < x.getWidth() - 20; xx += 2)
        if (std::abs (x.getPixelAt (xx, yy).getBrightness() - y.getPixelAt (xx, yy).getBrightness()) > 0.08f) ++diff;
    return diff;
}
static void save (const juce::Image& img, const juce::File& f)
{
    juce::FileOutputStream os (f); os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (img, os);
}
static juce::Image snap (juce::Component& c) { return c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f); }
static void wait (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::MidiBuffer midi;

    if (argc > 1 && juce::String (argv[1]) == "ventana")
    {
        NostalgicRTAProcessor p; p.prepareToPlay (48000, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        ed->addToDesktop (0); ed->setTopLeftPosition (0, 0); ed->setVisible (true);
        Music g; Buffer b (2, 512);
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) juce::String (argv[2]).getIntValue();
        while (juce::Time::getMillisecondCounter() < end) { g.fill (b); p.processBlock (b, midi); wait (8); }
        std::cout << "FINAL skin " << p.skin << " color " << p.tint << " bandas " << p.choice ("bands") << " resp " << p.choice ("response") << " hold " << p.choice ("hold") << " freeze " << p.choice ("freeze")
                  << " range " << p.choice ("range") << " gain " << p.value ("gain") << " canal " << p.choice ("source") << " zoom " << p.zoom << " tam " << ed->getWidth() << "x" << ed->getHeight() << "\n";
        return 0;
    }

    for (double sr : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
    {
        std::cout << "--- Bandas a " << sr << " Hz\n";
        double worst = 0, leak = -200, far = -200;
        for (int band = 0; band < numBands; ++band)
        {
            NostalgicRTAProcessor p; p.editorsOpen = 1; p.prepareToPlay (sr, 512);
            Sine g { sr }; Buffer b (2, 512);
            const double secs = band < 8 ? 2.5 : 1.2, f = bandCentre (band);
            if (f > sr * 0.47) continue;
            for (double t = 0; t < secs; t += 512 / sr) { g.fill (b, 0.5, f); p.processBlock (b, midi); }
            const double want = 20 * std::log10 (0.5) - 3.0103;
            worst = std::max (worst, std::abs (powerToDb (p.analyzer.power (band, 0)) - want));
            for (int o = 0; o < numBands; ++o)
            {
                const double rel = powerToDb (p.analyzer.power (o, 0)) - want;
                if (std::abs (o - band) == 1) leak = std::max (leak, rel);
                if (std::abs (o - band) == 3) far = std::max (far, rel);
            }
        }
        check ("Error maximo en el centro de cada banda (dB)", worst, 0, sr < 48000 ? 0.6 : 0.3);
        check ("Banda vecina mas alta (dB)", leak, -18, 6);
        check ("A tres bandas, por debajo de -40 dB", std::max (0.0, far + 40), 0, 0);
    }

    {
        std::cout << "--- Ruido rosa: tiene que verse plano\n";
        NostalgicRTAProcessor p; p.editorsOpen = 1; p.prepareToPlay (48000, 512); set (p, "response", 1);
        juce::Random r (3); Buffer b (2, 512);
        double s[7] {}; std::array<double, numBands> acc {}; int count = 0; double total = 0;
        for (int k = 0; k < 48000 * 60 / 512; ++k)
        {
            for (int i = 0; i < 512; ++i)
            {
                const double w = r.nextDouble() * 2 - 1;   // filtro de Paul Kellet
                s[0] = 0.99886 * s[0] + w * 0.0555179; s[1] = 0.99332 * s[1] + w * 0.0750759; s[2] = 0.96900 * s[2] + w * 0.1538520; s[3] = 0.86650 * s[3] + w * 0.3104856;
                s[4] = 0.55000 * s[4] + w * 0.5329522; s[5] = -0.7616 * s[5] - w * 0.0168980;
                const double x = 0.11 * (s[0] + s[1] + s[2] + s[3] + s[4] + s[5] + s[6] + w * 0.5362); s[6] = w * 0.115926;
                b.setSample (0, i, (float) x); b.setSample (1, i, (float) x); if (k > 400) total += x * x;
            }
            p.processBlock (b, midi);
            if (k > 400) { for (int i = 0; i < numBands; ++i) acc[(size_t) i] += p.analyzer.power (i, 0); ++count; }
        }
        double lo = 99, hi = -99, sum = 0;
        for (int i = 2; i < 30; ++i) { const double d = powerToDb (acc[(size_t) i] / count); lo = std::min (lo, d); hi = std::max (hi, d); }
        for (auto a : acc) sum += a / count;
        check ("Diferencia entre bandas (dB)", hi - lo, 0, 2.0);
        check ("La suma de las bandas da el total (dB)", powerToDb (sum) - powerToDb (total / (count * 512.0)), -0.8, 0.6)   /* falta lo que hay debajo de 18 Hz */;
    }

    {
        std::cout << "--- Master\n";
        NostalgicRTAProcessor p; p.prepareToPlay (48000, 256);
        Sine g { 48000 }; Buffer b (2, 256);
        for (int i = 0; i < 800; ++i) { g.fill (b, 0.5, 997); b.applyGain (1, 0, 256, 0.5f); p.processBlock (b, midi); }
        check ("Pico L", p.analyzer.peakDb[0], -6.02, 0.1); check ("Pico R", p.analyzer.peakDb[1], -12.04, 0.1);
        check ("RMS L", p.analyzer.rmsDb[0], -9.03, 0.1); check ("RMS R", p.analyzer.rmsDb[1], -15.05, 0.1);
        check ("Con la ventana cerrada no gasta en bandas", p.analyzer.power (17, 0), 0, 0);
        b.clear();
        for (int i = 0; i < 319; ++i) p.processBlock (b, midi);
        check ("El pico cae 20 dB en 1,7 s", p.analyzer.peakDb[0], -26.02, 0.2);
        check ("El maximo queda guardado", 20 * std::log10 (p.analyzer.maxPeak[0].load()), -6.02, 0.1);
    }

    {
        std::cout << "--- Audio intacto y senales rotas\n";
        NostalgicRTAProcessor p; p.editorsOpen = 1; p.prepareToPlay (48000, 512);
        juce::Random r (7); Buffer b (2, 5000), c (2, 5000);
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 5000; ++i) b.setSample (ch, i, r.nextFloat() * 2 - 1);
        c.makeCopyOf (b); p.processBlock (b, midi);
        double diff = 0; for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 5000; ++i) diff = std::max (diff, (double) std::abs (b.getSample (ch, i) - c.getSample (ch, i)));
        check ("Diferencia entre entrada y salida", diff, 0, 0);
        const float bad[] { std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -1.0e30f, 1.0e-40f };
        for (int i = 0; i < 5000; ++i) { b.setSample (0, i, bad[i % 4]); b.setSample (1, i, bad[(i + 1) % 4]); }
        p.processBlock (b, midi);
        Sine g { 48000 }; Buffer d (2, 512);
        for (int i = 0; i < 300; ++i) { g.fill (d, 0.5, 1000); p.processBlock (d, midi); }
        check ("Se recupera despues de NaN e infinitos", powerToDb (p.analyzer.power (17, 0)), -9.03, 0.2);
        Buffer empty (2, 0); p.processBlock (empty, midi); Buffer mono (1, 512); mono.clear(); p.processBlock (mono, midi);
        juce::AudioBuffer<double> dbl (2, 512); dbl.clear(); p.processBlock (dbl, midi);
        std::cout << "OK    Bloque vacio, mono y doble precision\n";
    }

    {
        std::cout << "--- Procesador\n";
        for (double sr : { 48000.0, 192000.0 })
        {
            NostalgicRTAProcessor p; p.editorsOpen = 1; p.prepareToPlay (sr, 512); Music g; Buffer b (2, 512); g.fill (b);
            const double t0 = juce::Time::getMillisecondCounterHiRes(); const int n = (int) (10 * sr / 512);
            for (int i = 0; i < n; ++i) p.processBlock (b, midi);
            const double pc = (juce::Time::getMillisecondCounterHiRes() - t0) / 10000 * 100;
            check ("Uso de un nucleo a " + juce::String (sr / 1000, 0) + " kHz (%)", pc, 0, sr > 100000 ? 14 : 4);
        }
    }

    {
        std::cout << "--- Cambios de vista\n";
        NostalgicRTAProcessor p; p.prepareToPlay (48000, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor()); snap (*ed);
        juce::Random r (11); double worst = 0, sum = 0;
        for (int k = 0; k < 80; ++k)
        {
            set (p, "bands", (float) r.nextInt (2)); set (p, "range", (float) r.nextInt (4)); set (p, "gain", (float) (r.nextInt (60) - 20)); p.skin = r.nextInt (2); p.tint = r.nextInt (3);
            const double t0 = juce::Time::getMillisecondCounterHiRes(); snap (*ed);
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0; worst = std::max (worst, ms); sum += ms;
        }
        std::cout << "      media " << sum / 80 << " ms\n"; check ("Cambio mas lento (ms)", worst, 0, 70);
        Music g; Buffer b (2, 512); for (int i = 0; i < 100; ++i) { g.fill (b); p.processBlock (b, midi); } wait (60);
        const double t0 = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 40; ++i) snap (*ed);
        check ("Un cuadro normal (ms)", (juce::Time::getMillisecondCounterHiRes() - t0) / 40, 0, 14);
    }

    {
        std::cout << "--- 4000 cambios muy rapidos con audio y automatizacion en otros hilos\n";
        NostalgicRTAProcessor p; p.prepareToPlay (48000, 128);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor()); ed->addToDesktop (0); ed->setVisible (true);
        std::atomic<bool> run { true }; std::atomic<int> count { 0 };
        std::thread audio ([&] { juce::MidiBuffer mm; Music g; Buffer b (2, 128); while (run) { g.fill (b); p.processBlock (b, mm); ++count; std::this_thread::sleep_for (std::chrono::microseconds (400)); } });
        std::thread host ([&] { juce::Random r (5); while (run) { set (p, "range", (float) r.nextInt (4)); set (p, "bands", (float) r.nextInt (2)); std::this_thread::sleep_for (std::chrono::milliseconds (3)); } });
        juce::Random r (9);
        for (int k = 0; k < 4000; ++k)
        {
            switch (r.nextInt (9))
            {
                case 0: p.skin = r.nextInt (2); p.tint = r.nextInt (3); break;
                case 1: set (p, "gain", (float) (r.nextInt (60) - 20)); break;
                case 2: set (p, "freeze", (float) r.nextInt (2)); break;
                case 3: set (p, "hold", (float) r.nextInt (2)); break;
                case 4: set (p, "source", (float) r.nextInt (3)); break;
                case 5: set (p, "response", (float) r.nextInt (2)); break;
                case 6: ed->setSize (567 + r.nextInt (500), 300 + r.nextInt (250)); break;
                case 7: { juce::MemoryBlock mb; p.getStateInformation (mb); p.setStateInformation (mb.getData(), (int) mb.getSize()); break; }
                default: set (p, "bands", (float) r.nextInt (2)); break;
            }
            if (k % 3 == 0) wait (2);
            if (k % 250 == 0) { ed.reset(); ed.reset (p.createEditor()); ed->addToDesktop (0); ed->setVisible (true); }
        }
        run = false; audio.join(); host.join();
        for (auto* id : { "bands", "freeze", "source", "response", "gain", "holdtime" }) set (p, id, 0);
        set (p, "hold", 1); set (p, "range", 1); p.skin = 0; p.tint = 0; p.zoom = 1.0f;
        ed.reset(); check ("Ventanas abiertas al cerrar", p.editorsOpen.load(), 0, 0); ed.reset (p.createEditor());
        NostalgicRTAProcessor q; q.prepareToPlay (48000, 128); p.prepareToPlay (48000, 128);
        std::unique_ptr<juce::AudioProcessorEditor> fresh (q.createEditor());
        Sine g1 { 48000 }, g2 { 48000 }; Buffer b (2, 128);
        for (int i = 0; i < 260; ++i) { for (int k = 0; k < 4; ++k) { g1.fill (b, 0.3, 500); p.processBlock (b, midi); g2.fill (b, 0.3, 500); q.processBlock (b, midi); } wait (4); }
        check ("Puntos distintos contra una ventana nueva", differ (snap (*ed), snap (*fresh)), 0, 150);
        check ("Lectura de 500 Hz despues", powerToDb (p.analyzer.power (14, 0)), 20 * std::log10 (0.3) - 3.01, 0.2);
        std::cout << "      bloques de audio: " << count.load() << "\n";
    }

    {
        std::cout << "--- Congelar, guardar y recuperar\n";
        NostalgicRTAProcessor p, q; p.prepareToPlay (48000, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor()); Music g; Buffer b (2, 512);
        for (int i = 0; i < 60; ++i) { g.fill (b); p.processBlock (b, midi); wait (4); }
        set (p, "freeze", 1); wait (60); auto a = snap (*ed);
        for (int i = 0; i < 60; ++i) { g.fill (b); p.processBlock (b, midi); wait (4); }
        check ("Congelado no se mueve", differ (a, snap (*ed)), 0, 0);
        p.skin = 1; p.tint = 2; p.zoom = 1.25f; set (p, "range", 2); set (p, "gain", 12);
        juce::MemoryBlock mb; p.getStateInformation (mb); q.setStateInformation (mb.getData(), (int) mb.getSize());
        check ("Skin", q.skin.load(), 1, 0); check ("Color", q.tint.load(), 2, 0); check ("Tamano", q.zoom.load(), 1.25, 0.001); check ("Escala", q.choice ("range"), 2, 0); check ("Ganancia", q.value ("gain"), 12, 0.01);
        check ("No abre congelado", q.choice ("freeze"), 0, 0);
        q.setStateInformation ("basura", 6); check ("Ignora datos rotos", q.skin.load(), 1, 0);
    }

    if (argc > 1)
    {
        const juce::File dir (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])); dir.createDirectory();
        struct Shot { const char* name; int skin, bands, range, gain, tint; };
        for (auto s : { Shot { "negro31", 0, 0, 1, 0, 0 }, { "alu31", 1, 0, 1, 0, 0 }, { "verde", 0, 0, 1, 0, 1 }, { "naranja", 0, 0, 1, 0, 2 }, { "aluverde", 1, 1, 2, 10, 1 }, { "alunaranja", 1, 0, 0, 0, 2 }, { "r80", 0, 0, 0, 0, 0 }, { "r20", 0, 0, 3, 20, 0 } })
        {
            NostalgicRTAProcessor p; p.prepareToPlay (48000, 512); p.skin = s.skin; p.tint = s.tint;
            set (p, "bands", (float) s.bands); set (p, "range", (float) s.range); set (p, "gain", (float) s.gain);
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor()); Music g; Buffer b (2, 512);
            for (int i = 0; i < 200; ++i) { g.fill (b); p.processBlock (b, midi); wait (4); }
            save (snap (*ed), dir.getChildFile (juce::String (s.name) + ".png"));
        }
        std::cout << "Capturas listas\n";
    }
    std::cout << (fails == 0 ? "TODO BIEN\n" : "HAY FALLAS: " + std::to_string (fails) + "\n");
    return fails;
}
