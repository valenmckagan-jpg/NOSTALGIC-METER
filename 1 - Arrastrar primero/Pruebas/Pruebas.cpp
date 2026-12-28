// Pruebas del motor y capturas de la interfaz. No forma parte del plugin.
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
static void set (NostalgicVUProcessor& p, const char* id, float v)
{
    auto* q = p.state.getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (v));
}

struct Gen
{
    double ph = 0, sr;
    void fill (juce::AudioBuffer<float>& b, double amp, double f = 1000.0)
    {
        for (int i = 0; i < b.getNumSamples(); ++i, ph += juce::MathConstants<double>::twoPi * f / sr)
            for (int c = 0; c < b.getNumChannels(); ++c) b.setSample (c, i, (float) (amp * std::sin (ph)));
    }
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::MidiBuffer midi;

    if (argc > 1 && juce::String (argv[1]) == "ventana")   // abre la interfaz con audio de prueba
    {
        NostalgicVUProcessor p;
        p.prepareToPlay (48000, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        ed->addToDesktop (0); ed->setTopLeftPosition (20, 20); ed->setVisible (true);
        Gen g { 0, 48000 };
        juce::AudioBuffer<float> b (2, 512);
        const auto end = juce::Time::getMillisecondCounter() + 30000;
        while (juce::Time::getMillisecondCounter() < end)
        {
            g.fill (b, 0.12); p.processBlock (b, midi);
            juce::MessageManager::getInstance()->runDispatchLoopUntil (10);
        }
        return 0;
    }

    const double a18 = std::pow (10.0, -18.0 / 20.0);

    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::cout << "--- " << sr << " Hz\n";
        NostalgicVUProcessor p;
        const int bs = 64;
        p.prepareToPlay (sr, bs);
        Gen g { 0, sr };
        juce::AudioBuffer<float> b (2, bs);
        double t = 0, t99 = -1, top = -99;
        while (t < 3.0)
        {
            g.fill (b, a18);
            p.processBlock (b, midi);
            t += bs / sr;
            const double v = std::pow (10.0, p.reading (0) / 20.0);
            if (t99 < 0 && v >= 0.99) t99 = t;
            top = std::max (top, v);
        }
        check ("VU con senoide a -18 dBFS = 0 VU", p.reading (0), 0.0, 0.1);
        check ("VU llega al 99 % en 300 ms", t99 * 1000, 300, 15);
        check ("VU sobrepaso (1 a 1,5 %)", (top - 1) * 100, 1.25, 0.6);
        set (p, "mode", modePPM);
        check ("PPM con senoide a -18 dBFS = marca 4", p.reading (0), 0.0, 0.35);
        const double before = p.meters[0].ppmDb.load();
        b.clear();
        for (t = 0; t < 2.8; t += bs / sr) p.processBlock (b, midi);
        check ("PPM cae 24 dB en 2,8 s", before - p.meters[0].ppmDb.load(), 24.0, 0.3);
        set (p, "mode", modeDBFS);
        for (t = 0; t < 1; t += bs / sr) { g.fill (b, 0.5); p.processBlock (b, midi); }
        check ("dBFS con pico 0,5", p.reading (0), -6.02, 0.1);
        set (p, "mode", modeSPL);
        for (t = 0; t < 2; t += bs / sr) { g.fill (b, std::pow (10.0, (-20 + 3.0103) / 20)); p.processBlock (b, midi); }
        check ("SPL con -20 dBFS RMS = referencia 83", p.reading (0), 83.0, 0.1);

        // ráfaga de 10 ms a 5 kHz: un PPM tipo II marca unos 2,5 dB menos
        NostalgicVUProcessor q;
        q.prepareToPlay (sr, 16);
        juce::AudioBuffer<float> s (2, 16);
        Gen g5 { 0, sr };
        double peak = -200;
        for (int i = 0; i < (int) (0.010 * sr / 16); ++i) { g5.fill (s, 0.5, 5000.0); q.processBlock (s, midi); peak = std::max (peak, (double) q.meters[0].ppmDb.load()); }
        check ("PPM con rafaga de 10 ms", peak - 20 * std::log10 (0.5), -2.5, 0.6);
    }

    {
        std::cout << "--- Audio sin cambios\n";
        NostalgicVUProcessor p;
        p.prepareToPlay (48000, 512);
        juce::Random r (7);
        juce::AudioBuffer<float> b (2, 700), c (2, 700);   // bloque mayor al anunciado
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 700; ++i) b.setSample (ch, i, r.nextFloat() * 2 - 1);
        c.makeCopyOf (b);
        for (int m = 0; m < 5; ++m) { set (p, "mode", (float) m); p.processBlock (b, midi); }
        double diff = 0;
        for (int ch = 0; ch < 2; ++ch) for (int i = 0; i < 700; ++i) diff = std::max (diff, (double) std::abs (b.getSample (ch, i) - c.getSample (ch, i)));
        check ("Diferencia entre entrada y salida", diff, 0, 0);
    }

    for (int link : { 0, 3 })
    {
        std::cout << "--- Reduccion de ganancia, enlace " << link << "\n";
        NostalgicVUProcessor in, out;
        in.prepareToPlay (48000, 256); out.prepareToPlay (48000, 256);
        set (out, "mode", modeGR); set (in, "link", (float) link); set (out, "link", (float) link);
        Gen g { 0, 48000 };
        juce::AudioBuffer<float> b (2, 256);
        auto run = [&] (double gainDb, double secs)
        {
            for (double t = 0; t < secs; t += 256 / 48000.0)
            {
                g.fill (b, 0.3); in.processBlock (b, midi);
                b.applyGain ((float) std::pow (10.0, gainDb / 20)); out.processBlock (b, midi);
            }
        };
        run (0, 1);  check ("Sin compresion", out.reading (0), 0, 0.05);
        run (-6, 1); check ("Con 6 dB de reduccion", out.reading (0), -6, 0.05);
        run (4, 2);  check ("Make-up de 4 dB descontado solo", out.reading (0), 0, 0.1);
        run (-6, 1); check ("6 dB con make-up (4 -10)", out.reading (0), -10, 0.15);
        juce::AudioBuffer<float> solo (2, 256);
        juce::Thread::sleep (550);
        out.processBlock (solo, midi);
        check ("Sin pareja avisa NO LINK", out.linked.load(), 0, 0);
    }

    struct Case { double makeup; int delay; bool otherThread; };
    for (auto k : { Case { 0, 240, false }, Case { 6, 240, false }, Case { 0, 3000, false }, Case { 24, 1100, false }, Case { 32, 7000, false }, Case { 20, 2100, true } })
    {
        const double makeup = k.makeup;
        std::cout << "--- Compresor con musica, retardo de " << k.delay << " muestras, make-up de " << makeup << " dB" << (k.otherThread ? ", en otro hilo" : "") << "\n";
        NostalgicVUProcessor in, out;
        in.prepareToPlay (48000, 512); out.prepareToPlay (48000, 512);
        set (out, "mode", modeGR);
        juce::Random r (3);
        juce::AudioBuffer<float> b (2, 512);
        std::vector<float> delay ((size_t) k.delay, 0.0f);
        std::vector<double> late;
        double env = 0, over = -99, err = 0, truth = 0; int pos = 0, count = 0; long n = 0;
        while (n < 48000 * 20)
        {
            for (int i = 0; i < 512; ++i, ++n)
            {
                const double t = n / 48000.0, beat = std::fmod (t, 0.5);
                const double x = 0.05 * std::sin (t * 1382.0) + 0.7 * std::exp (-beat / 0.12) * std::sin (t * 691.0) + 0.002 * (r.nextFloat() - 0.5);
                b.setSample (0, i, (float) x); b.setSample (1, i, (float) x);
            }
            if (k.otherThread) { std::thread th ([&] { juce::MidiBuffer mm; in.processBlock (b, mm); }); th.join(); }
            else in.processBlock (b, midi);
            double gr = 0;
            for (int i = 0; i < 512; ++i)
            {
                const float x = b.getSample (0, i);
                const double a = std::abs (x);
                env += (a - env) * (a > env ? 0.004 : 0.0003);
                const double db = 20 * std::log10 (std::max (env, 1e-5));
                gr = db > -20 ? -(db + 20) * 0.75 : 0.0;
                const float y = (float) (x * std::pow (10.0, (gr + makeup) / 20));
                const float d = delay[(size_t) pos]; delay[(size_t) pos] = y; pos = (pos + 1) % k.delay;
                b.setSample (0, i, d); b.setSample (1, i, d);
            }
            out.processBlock (b, midi);
            over = std::max (over, (double) out.reading (0));
            if (n > 48000 * 10) { err += out.reading (0); truth += gr; ++count; }
        }
        check ("La aguja nunca pasa de 0", std::max (0.0, over), 0, 0);
        check ("Make-up descubierto", out.grBase.load(), makeup, 0.8);
        check ("Reduccion media (real " + juce::String (truth / count, 2) + ")", err / count, truth / count, 1.0);
        check ("Retardo encontrado (ms)", out.compressorDelayMs(), k.delay / 48.0, 3.0);
    }

    {
        std::cout << "--- Cambios de vista\n";
        NostalgicVUProcessor p;
        p.prepareToPlay (48000, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
        auto snap = [&] (juce::Component& c) { return c.createComponentSnapshot (c.getLocalBounds(), true, 1.0f); };
        snap (*ed);
        juce::Random r (11);
        double worst = 0, sum = 0; int bad = 0;
        for (int k = 0; k < 60; ++k)
        {
            set (p, "mode", (float) r.nextInt (5)); set (p, "range", (float) r.nextInt (4)); set (p, "meters", (float) r.nextInt (2));
            const double t0 = juce::Time::getMillisecondCounterHiRes();
            auto a = snap (*ed);                       // pinta antes de que pase el temporizador
            const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
            worst = std::max (worst, ms); sum += ms;
            juce::MessageManager::getInstance()->runDispatchLoopUntil (900 / (k < 8 ? 1 : 30));
            if (k < 8)                                 // la vista tiene que ser igual a la de una ventana recien abierta
            {
                auto x = snap (*ed);
                std::unique_ptr<juce::AudioProcessorEditor> fresh (p.createEditor());
                juce::MessageManager::getInstance()->runDispatchLoopUntil (900);
                auto y = snap (*fresh);
                int diff = 0;
                for (int yy = 0; yy < x.getHeight(); yy += 3) for (int xx = 0; xx < x.getWidth(); xx += 3)
                    if (std::abs (x.getPixelAt (xx, yy).getBrightness() - y.getPixelAt (xx, yy).getBrightness()) > 0.08f) ++diff;
                if (diff > 250)
                {
                    ++bad;
                    std::cout << "      vista " << p.choice ("mode") << p.choice ("range") << p.choice ("meters") << ": " << diff << " puntos distintos\n";
                    for (auto* im : { &x, &y })
                    {
                        juce::FileOutputStream os (juce::File::getCurrentWorkingDirectory().getChildFile (im == &x ? "mal_a.png" : "mal_b.png"));
                        os.setPosition (0); os.truncate();
                        juce::PNGImageFormat().writeImageToStream (*im, os);
                    }
                }
            }
        }
        std::cout << "      media " << sum / 60 << " ms, peor " << worst << " ms\n";
        check ("Vistas que quedaron mal", bad, 0, 0);
        check ("Cambio de vista rapido (ms)", worst, 0, 60);
    }

    {
        std::cout << "--- Guardar y recuperar\n";
        NostalgicVUProcessor p, q;
        set (p, "mode", modeSPL); set (p, "cal", -14.0f); set (p, "meters", 1); p.zoom = 1.25f;
        juce::MemoryBlock mb;
        p.getStateInformation (mb); q.setStateInformation (mb.getData(), (int) mb.getSize());
        check ("Modo", q.choice ("mode"), modeSPL, 0); check ("Calibracion", q.value ("cal"), -14, 0.01);
        check ("Medidores", q.choice ("meters"), 1, 0); check ("Tamano", q.zoom.load(), 1.25, 0.001);
    }

    if (argc > 1)
    {
        const juce::File dir (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
        dir.createDirectory();
        struct Shot { const char* name; int mode, range, meters; double l, r; };
        for (auto s : { Shot { "vu_min", 0, 3, 1, -20, -18 }, { "ppm_min", 1, 3, 1, -20, -16 }, { "dbfs_min", 2, 3, 1, -6, -1.5 }, { "spl_min", 3, 3, 1, -20, -16 }, { "chico", 0, 0, 0, -21, -18 }, { "vu1", 0, 2, 0, -21, -18 }, { "dbfs1", 2, 0, 0, -30, -8 }, { "gr1", 4, 0, 0, -5, -5 }, { "spl1", 3, 0, 0, -14, -14 }, { "gr", 4, 0, 1, -5, -7 }, { "gr_makeup", 4, 0, 1, 5, 5 } })
        {
            NostalgicVUProcessor pre, p;
            pre.prepareToPlay (48000, 512); p.prepareToPlay (48000, 512);
            set (p, "mode", (float) s.mode); set (p, "range", (float) s.range); set (p, "meters", (float) s.meters);
            std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
            Gen g { 0, 48000 };
            juce::AudioBuffer<float> b (2, 512);
            auto until = juce::Time::getMillisecondCounter() + 700;
            while (juce::Time::getMillisecondCounter() < until)
            {
                g.fill (b, s.mode == modeGR ? 0.3 : 1.0);
                pre.processBlock (b, midi);
                b.applyGain (0, 0, 512, (float) std::pow (10.0, s.l / 20)); b.applyGain (1, 0, 512, (float) std::pow (10.0, s.r / 20));
                p.processBlock (b, midi);
                juce::MessageManager::getInstance()->runDispatchLoopUntil (3);
            }
            if (s.mode == 0 && s.range == 0) { ed->setSize (252, 173); juce::MessageManager::getInstance()->runDispatchLoopUntil (600); }
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
            juce::FileOutputStream os (dir.getChildFile (juce::String (s.name) + ".png"));
            os.setPosition (0); os.truncate();
            juce::PNGImageFormat().writeImageToStream (img, os);
        }
        std::cout << "Capturas listas\n";
    }

    std::cout << (fails == 0 ? "TODO BIEN\n" : "HAY FALLAS: " + std::to_string (fails) + "\n");
    return fails;
}
