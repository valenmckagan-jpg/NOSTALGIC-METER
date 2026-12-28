// Pruebas del motor y capturas de la interfaz. No forma parte del plugin.
#include "../Source/PluginProcessor.h"
#include <iostream>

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
        run (4, 1);  set (out, "grtrim", -out.rawGainChange (0)); check ("Make-up de 4 dB descontado", out.reading (0), 0, 0.06);
        run (-6, 1); check ("6 dB con make-up (4 -10)", out.reading (0), -10, 0.1);
        juce::AudioBuffer<float> solo (2, 256);
        juce::Thread::sleep (450);
        out.processBlock (solo, midi);
        check ("Sin pareja avisa NO LINK", out.linked.load(), 0, 0);
    }

    {
        std::cout << "--- Guardar y recuperar\n";
        NostalgicVUProcessor p, q;
        set (p, "mode", modeSPL); set (p, "cal", -14.0f); set (p, "meters", 0); p.editorWidth = 1400;
        juce::MemoryBlock mb;
        p.getStateInformation (mb); q.setStateInformation (mb.getData(), (int) mb.getSize());
        check ("Modo", q.choice ("mode"), modeSPL, 0); check ("Calibracion", q.value ("cal"), -14, 0.01);
        check ("Medidores", q.choice ("meters"), 0, 0); check ("Ancho", q.editorWidth.load(), 1400, 0);
    }

    if (argc > 1)
    {
        const juce::File dir (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]));
        dir.createDirectory();
        struct Shot { const char* name; int mode, range, meters; double l, r; };
        for (auto s : { Shot { "vu2", 0, 0, 1, -21, -18 }, { "vu1", 0, 0, 0, -21, -18 }, { "ppm", 1, 0, 1, -18, -14 }, { "ppm_ebu", 1, 1, 1, -18, -6 }, { "ppm_fina", 1, 2, 1, -30, -18 },
                        { "dbfs", 2, 0, 1, -14, 0 }, { "dbfs60", 2, 1, 1, -30, -12 }, { "dbfs20", 2, 2, 1, -10, -4 }, { "spl", 3, 0, 1, -20, -10 }, { "spl_amplia", 3, 1, 1, -20, -10 }, { "spl_fina", 3, 2, 1, -20, -10 },
                        { "gr", 4, 0, 1, -5, -7 }, { "vu_amplia", 0, 1, 1, -28, -18 }, { "vu_fina", 0, 2, 1, -21, -18 } })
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
