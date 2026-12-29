// Pruebas de medición: señales con distorsión y ruido conocidos contra lo que lee el plugin
#include "PluginEditor.h"
#include <iostream>
#include <random>

static int failures = 0;
static void check (const juce::String& what, double got, double want, double tolerance)
{
    const bool ok = std::abs (got - want) <= tolerance;
    if (! ok) ++failures;
    std::cout << (ok ? "  bien   " : "  FALLA  ") << what << ": " << got << "  (esperado " << want << ")" << std::endl;
}

using Device = std::function<double (double, juce::int64)>;

struct Rig      // generador -> equipo simulado -> analizador, como en Reaper
{
    HarmonicCompareProcessor gen, ana; double fs; juce::AudioBuffer<double> b { 2, 512 }; juce::MidiBuffer m; juce::int64 t = 0;
    explicit Rig (double rate) : fs (rate)
    {
        gen.generator.store (true); HarmonicCompareProcessor::link().on.store (true);
        for (auto* p : { &gen, &ana }) { p->setProcessingPrecision (juce::AudioProcessor::doublePrecision); p->setPlayConfigDetails (2, 2, fs, 512); p->prepareToPlay (fs, 512); }
        ana.engine.active.store (true); ana.engine.start();
    }
    void run (double seconds, const Device& f)
    {
        for (juce::int64 n = 0; n < (juce::int64) (seconds * fs); n += 512)
        {
            b.clear(); gen.processBlock (b, m);
            for (int i = 0; i < 512; ++i) { const double y = f (b.getSample (0, i), t++); b.setSample (0, i, y); b.setSample (1, i, y); }
            ana.processBlock (b, m);
            if ((n / 512) % 64 == 0) juce::Thread::sleep (1);
        }
    }
    bool capture (Spectrum& s, const Device& f)
    {
        run (0.3, f); juce::Thread::sleep (50); ana.engine.capture (8);
        for (int i = 0; i < 600; ++i) { run (0.1, f); juce::Thread::sleep (6); if (ana.engine.takeCapture (s)) return true; }
        ++failures; std::cout << "  FALLA  la captura no termino" << std::endl; return false;
    }
};

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; auto& link = HarmonicCompareProcessor::link();
    std::mt19937_64 rng (7); std::normal_distribution<double> normal;

    // Polinomio con armónicos exactos: x = A cos -> a2 y a3 conocidos
    const double A = juce::Decibels::decibelsToGain (-18.0), k2 = 0.02, k3 = 0.35;
    auto poly = [=] (double x, juce::int64) { return x + k2 * x * x + k3 * x * x * x; };
    const double h1 = A + 0.75 * k3 * A * A * A, h2 = 0.5 * k2 * A * A, h3 = 0.25 * k3 * A * A * A;
    auto dbOf = [] (double a) { return 20.0 * std::log10 (a); };

    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (double tone : { 20.0, 1000.0, 5000.0 })
        {
            std::cout << "\n" << fs << " Hz, tono " << tone << std::endl;
            link.tone.store (tone); Rig r (fs); Spectrum s; if (! r.capture (s, poly)) continue;
            const auto h = measureHarmonics (s, r.ana.exactTone());
            check ("fundamental", h.level[0], dbOf (h1), 0.01);
            check ("H2", h.level[1], dbOf (h2), 0.02); check ("H3", h.level[2], dbOf (h3), 0.02);
            check ("THD %", h.thd, 100 * std::sqrt (h2 * h2 + h3 * h3) / h1, 1.0e-4);
            check ("parte par", h.even, h2 * h2 / (h2 * h2 + h3 * h3), 1.0e-3);
            check ("orden principal", h.order[0], h2 > h3 ? 2 : 3, 0);
            check ("sin armonicos falsos (H4 a H10)", std::count (h.seen.begin() + 3, h.seen.end(), true), 0, 0);
        }

    std::cout << "\nBloques y ventanas a 48 kHz" << std::endl;
    for (int block : { 512, 4096, 16384, 65536 }) for (int w = 0; w < 3; ++w)
    {
        link.tone.store (block == 512 ? 3000.0 : 1000.0); Rig r (48000); r.ana.config.fft.block = block; r.ana.config.fft.window = w; r.ana.apply(); Spectrum s; if (! r.capture (s, poly)) continue;
        const auto h = measureHarmonics (s, r.ana.exactTone());
        if (h.inside == 0) { check ("bloque chico avisado", block, 512, 3584); continue; }
        check ("bloque " + juce::String (block) + " ventana " + juce::String (w) + " THD", h.thd, 100 * std::sqrt (h2 * h2 + h3 * h3) / h1, 2.0e-4);
    }

    std::cout << "\nSin plugin en el medio" << std::endl;
    { link.tone.store (1000); Rig r (48000); Spectrum s; r.capture (s, [] (double x, juce::int64) { return x; }); const auto h = measureHarmonics (s, r.ana.exactTone()); check ("nivel", h.level[0], -18.0, 0.001); check ("THD %", h.thd, 0.0, 1.0e-7); }

    std::cout << "\nArmonico muy debil: -140 dBFS" << std::endl;
    { Rig r (48000); Spectrum s; const double w = 2 * RealFft::pi * 5 * r.ana.exactTone() / 48000.0; r.capture (s, [w] (double x, juce::int64 t) { return x + 1.0e-7 * std::sin (w * (double) t); }); const auto h = measureHarmonics (s, r.ana.exactTone()); check ("H5", h.level[4], -140.0, 0.05); check ("orden", h.order[0], 5, 0); }

    std::cout << "\nRuido" << std::endl;
    link.silence.store (true);
    for (double fs : { 48000.0, 192000.0 })
    {
        Rig r (fs); r.ana.config.mode = 1; r.ana.apply(); Spectrum s; const double rms = juce::Decibels::decibelsToGain (-80.0) / std::sqrt (2.0);
        r.capture (s, [&] (double, juce::int64) { return rms * normal (rng); });
        const auto n = measureNoise (s, 1.0, 96000.0); check ("ruido blanco a " + juce::String (fs) + ", dBFS", n.total, -80.0, 0.25); check ("sin zumbido", n.hum, 0, 0);
        const auto part = measureNoise (s, 20.0, 20000.0); check ("20 Hz a 20 kHz", part.total, -80.0 + 10 * std::log10 (19980.0 / (fs / 2)), 0.25);
        Spectrum z; r.capture (z, [&, fs] (double, juce::int64 t) { return rms * normal (rng) + 1.0e-4 * std::sin (2 * RealFft::pi * 50.0 * (double) t / fs) + 3.0e-5 * std::sin (2 * RealFft::pi * 150.0 * (double) t / fs); });
        const auto h = measureNoise (z, 1.0, 96000.0); check ("zumbido, Hz", h.hum, 50, 0); check ("zumbido, dBFS", h.humLevel, -80.0, 0.3);
        Spectrum q; r.capture (q, [] (double, juce::int64) { return 0.0; }); check ("silencio digital", measureNoise (q, 1, 96000).silent(), 1, 0);
    }
    { Rig r (48000); Spectrum s; std::uniform_real_distribution<double> uni (-0.5, 0.5); const double q = 1.0 / 32768; r.capture (s, [&] (double, juce::int64) { return q * uni (rng); }); const auto n = measureNoise (s, 1, 96000); check ("cuantizacion de 16 bits, bits", n.bits(), 16.0, 0.05); }
    for (double fs : { 48000.0, 192000.0 })      // el dibujo no tiene escalón donde se unen las dos bandas
    {
        Spectrum s; s.fs = fs; s.size = 65536; s.main.assign (32769, 0.0f); s.low.assign (Grid::lowSize / 2 + 1, 0.0f);
        for (auto& v : s.main) v = (float) (1.0e-12 * Window::enbw (s.window) * s.binWidth()); for (auto& v : s.low) v = (float) (1.0e-12 * 1.5 * s.lowWidth());
        const double cross = Window::enbw (s.window) * s.binWidth() / 0.12;
        check ("escalon en el empalme, dB", toDb (s.column (cross * 0.995, cross * 0.997, false)) - toDb (s.column (cross * 1.01, cross * 1.012, false)), 0.0, 0.1);
    }
    check ("ponderacion A en 1 kHz", toDb (Weighting::a (1000)), 0.0, 0.01); check ("ponderacion A en 100 Hz", toDb (Weighting::a (100)), -19.1, 0.1);
    check ("ITU 468 en 1 kHz", toDb (Weighting::itu (1000)), 0.0, 0.05); check ("ITU 468 en 6.3 kHz", toDb (Weighting::itu (6300)), 12.2, 0.1);
    link.silence.store (false);

    std::cout << "\nGenerador" << std::endl;
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 }) for (double f : { 1.0, 20.0, 440.0, 1000.0, 10000.0, fs / 2 })
    { const double g = Grid::frequency (f, fs, 65536); if (std::abs (g - f) > juce::jmax (0.4, fs / 65536 * 1.01) || g >= fs / 2) { ++failures; std::cout << "  FALLA  " << f << " a " << fs << " da " << g << std::endl; } }
    { link.on.store (false); Rig r (48000); link.on.store (false); juce::AudioBuffer<double> b (2, 512); juce::MidiBuffer m; for (int i = 0; i < 4; ++i) { for (int k = 0; k < 512; ++k) { b.setSample (0, k, 0.3); b.setSample (1, k, -0.2); } r.gen.processBlock (b, m); r.ana.processBlock (b, m); } check ("OFF deja pasar el audio", b.getSample (0, 400), 0.3, 0); }

    std::cout << "\nGuardar y abrir el proyecto" << std::endl;
    juce::MemoryBlock state;
    {
        link.on.store (true); link.tone.store (1000); Rig r (48000); r.ana.captures[0][1].used = true; r.capture (r.ana.captures[0][1].data, poly); r.ana.captures[0][1].tone = r.ana.exactTone(); r.ana.captures[0][1].measure(); r.ana.names[1] = "CINTA";
        r.ana.config.fft.block = 8192; r.ana.getStateInformation (state); std::cout << "  tamano: " << state.getSize() / 1024 << " KB" << std::endl;
        HarmonicCompareProcessor p; p.setStateInformation (state.getData(), (int) state.getSize());
        check ("THD recuperado", p.captures[0][1].harmonics.thd, r.ana.captures[0][1].harmonics.thd, 0.002); check ("bloque", p.config.fft.block, 8192, 0); check ("nombre", p.names[1] == "CINTA", 1, 0);
        std::mt19937 junk (3); for (int i = 0; i < 300; ++i) { auto c = state; for (int k = 0; k < 12; ++k) c[(size_t) (junk() % c.getSize())] = (char) junk(); p.setStateInformation (c.getData(), (int) c.getSize()); }
        std::cout << "  datos rotos: no se cuelga" << std::endl;
    }
    check ("escribir 2.4k", HarmonicCompareEditor::parseNumber ("2,4 kHz"), 2400, 1e-9); check ("escribir -18 dB", HarmonicCompareEditor::parseNumber ("-18 dBFS"), -18, 0);

    if (argc > 1)      // imágenes de cada pantalla
    {
        juce::File dir (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])); dir.createDirectory();
        link.on.store (true); link.tone.store (1000); link.block.store (65536); Rig r (192000); auto& p = r.ana; r.ana.engine.stop();
        std::unique_ptr<HarmonicCompareEditor> e (static_cast<HarmonicCompareEditor*> (p.createEditor())); e->setSize (1120, 753);
        auto shot = [&] (HarmonicCompareEditor& w, const char* name) { juce::PNGImageFormat png; auto f = dir.getChildFile (name); f.deleteFile(); juce::FileOutputStream o (f); png.writeImageToStream (w.createComponentSnapshot (w.getLocalBounds()), o); };
        struct Unit { const char* name; double n, a, b, c, hum; }; const Unit units[] { { "COMPRESOR FET", -84, .02, .6, 0, 1.2e-5 }, { "CINTA 15 IPS", -72, .01, 1.3, .0, 0 }, { "SATURADOR", -78, .32, .5, .4, 6e-6 }, { "EQ PASIVO", -112, .01, .02, 0, 0 } };
        auto device = [&] (int i) { return [&, i] (double x, juce::int64 t) { const auto& d = units[i]; const double y = std::tanh (x * 1.0 + d.a * x * x) ; return y * (1 - .0) + d.b * x * x * x + d.c * x * x * x * x * x + juce::Decibels::decibelsToGain (d.n, -200.0) * .7071 * normal (rng) + d.hum * (std::sin (2 * RealFft::pi * 50 * (double) t / 192000) + .4 * std::sin (2 * RealFft::pi * 150 * (double) t / 192000)); }; };
        auto take = [&] (int i) { p.names[(size_t) i] = units[i].name; e->select (i); r.run (.4, device (i)); juce::Thread::sleep (40); e->tick(); e->startCapture(); for (int k = 0; k < 600 && ! p.captures[(size_t) p.config.mode][(size_t) i].used; ++k) { r.run (.1, device (i)); juce::Thread::sleep (6); e->tick(); } };
        link.stamp.store (0); shot (*e, "0_sin_generador.png"); r.run (.05, device (0)); link.on.store (false); shot (*e, "0_apagado.png"); link.on.store (true); take (0); shot (*e, "1_una.png"); for (int i = 1; i < 4; ++i) take (i); e->select (0); r.run (1, device (0)); juce::Thread::sleep (60); e->tick(); shot (*e, "2_armonicos.png");
        e->openConfig (true); shot (*e, "3_config.png"); e->openConfig (false); e->zoomTo (2400, 5600, -40, -150); shot (*e, "4_zoom.png");
        p.captures[0][1].visible = p.captures[0][2].visible = false; e->zoomOff(); shot (*e, "4b_apagadas.png"); p.captures[0][1].visible = p.captures[0][2].visible = true;
        p.config.view = 1; e.reset(); e.reset (static_cast<HarmonicCompareEditor*> (p.createEditor())); e->setSize (1120, 753); r.run (2, device (0)); juce::Thread::sleep (60); e->tick(); shot (*e, "5_completa.png"); p.config.view = 0;
        link.tone.store (10000); e->openGenerator (true); r.run (3, device (0)); juce::Thread::sleep (60); e->tick(); shot (*e, "6_generador.png"); e->openGenerator (false); link.tone.store (1000);
        p.config.mode = 1; p.config.bottom = -192; p.config.bits = 3; p.apply(); for (int i = 0; i < 4; ++i) take (i); e->select (0); shot (*e, "7_ruido.png"); p.config.skin = 1; shot (*e, "8_aluminio.png");
        std::unique_ptr<HarmonicCompareEditor> g (static_cast<HarmonicCompareEditor*> (r.gen.createEditor())); g->setSize (1120, 753); shot (*g, "9_rol_generador.png");
        const auto t0 = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 20; ++i) e->createComponentSnapshot (e->getLocalBounds()); std::cout << "\nDibujar la ventana: " << (juce::Time::getMillisecondCounterHiRes() - t0) / 20 << " ms" << std::endl;
        e->setSize (672, 452); shot (*e, "10_chico.png");
    }
    std::cout << "\n" << (failures ? juce::String (failures) + " fallas" : juce::String ("Todo bien")) << std::endl;
    return failures;
}
