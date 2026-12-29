// Pruebas del procesamiento: transparencia, bandas, mono, armónicos, medidores y guardado
#include "PluginEditor.h"
#include <iostream>
#include <random>

static int failures = 0;
static void check (const juce::String& what, double got, double want, double tolerance) { const bool ok = std::abs (got - want) <= tolerance; if (! ok) ++failures; std::cout << (ok ? "  bien   " : "  FALLA  ") << what << ": " << got << "  (esperado " << want << ")" << std::endl; }

struct Rig
{
    LowEndProcessor p; double fs; juce::MidiBuffer m; juce::AudioBuffer<double> b;
    explicit Rig (double rate) : fs (rate) { p.setProcessingPrecision (juce::AudioProcessor::doublePrecision); p.setPlayConfigDetails (2, 2, fs, 512); p.prepareToPlay (fs, 512); }
    void set (const juce::String& id, float v) { auto* q = p.state.getParameter (id); jassert (q != nullptr); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
    template <typename F> std::vector<std::array<double, 2>> run (double seconds, F&& f, juce::int64& t)
    {
        std::vector<std::array<double, 2>> out; const auto n = (juce::int64) (seconds * fs);
        for (juce::int64 i = 0; i < n; i += 512) { b.setSize (2, 512, false, false, true); for (int k = 0; k < 512; ++k) { const auto x = f (t++); b.setSample (0, k, x[0]); b.setSample (1, k, x[1]); } p.processBlock (b, m); for (int k = 0; k < 512; ++k) out.push_back ({ b.getSample (0, k), b.getSample (1, k) }); }
        return out;
    }
};
using Pair = std::array<double, 2>;
static double level (const std::vector<Pair>& v, double f, double fs, int channel, double from = 0.5)
{
    double re = 0, im = 0, w = 0; const auto a = (size_t) ((double) v.size() * from); for (size_t i = a; i < v.size(); ++i) { const double k = 0.5 - 0.5 * std::cos (2 * kPi * (double) (i - a) / (double) (v.size() - a)), x = channel == 0 ? 0.5 * (v[i][0] + v[i][1]) : (channel == 1 ? 0.5 * (v[i][0] - v[i][1]) : v[i][0]); re += k * x * std::cos (2 * kPi * f * (double) i / fs); im += k * x * std::sin (2 * kPi * f * (double) i / fs); w += k; } return dbOf (2 * std::hypot (re, im) / w);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; std::mt19937_64 rng (3); std::normal_distribution<double> normal;
    for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        std::cout << "\n" << fs << " Hz" << std::endl; Rig r (fs); juce::int64 t = 0; std::vector<Pair> in; auto noise = [&] (juce::int64) { Pair x { 0.2 * normal (rng), 0.2 * normal (rng) }; in.push_back (x); return x; };
        const auto out = r.run (1.0, noise, t); const int d = r.p.getLatencySamples(); double worst = 0; for (size_t i = (size_t) d; i < out.size(); ++i) for (int c = 0; c < 2; ++c) worst = std::max (worst, std::abs (out[i][(size_t) c] - in[i - (size_t) d][(size_t) c]));
        check ("fase lineal, todo en cero: diferencia con el original", worst, 0, 1.0e-12); check ("latencia, ms", d * 1000.0 / fs, 114, 11);
    }
    const double fs = 48000; auto tone = [&] (double f, double m, double s) { return [=] (juce::int64 i) { const double a = std::sin (2 * kPi * f * (double) i / fs); return Pair { a * (m + s), a * (m - s) }; }; };

    for (int phase = 0; phase < 2; ++phase)
    {
        std::cout << "\nFase " << (phase ? "minima" : "lineal") << std::endl;
        auto rig = [&] { auto r = std::make_unique<Rig> (fs); r->set ("phase", (float) phase); juce::int64 t = 0; r->run (0.5, tone (50, 0, 0), t); return r; };
        for (double f : { 25.0, 60.0, 100.0, 150.0, 1000.0 }) { auto r = rig(); juce::int64 t = 0; const auto v = r->run (1.6, tone (f, 0.3, 0.1), t); check ("neutro a " + juce::String (f) + " Hz", level (v, f, fs, 0), dbOf (0.3), 0.002); }
        { auto r = rig(); r->set ("width1", 0); r->set ("slope", 2); juce::int64 t = 0; auto v = r->run (2, tone (40, 0.3, 0.3), t); check ("sub en mono: costado a 40 Hz", std::max (-45.0, level (v, 40, fs, 1) - dbOf (0.3)), -45, 25); check ("sub en mono: centro intacto", level (v, 40, fs, 0), dbOf (0.3), 0.02); v = r->run (2, tone (300, 0.3, 0.3), t); check ("sub en mono: costado a 300 Hz intacto", level (v, 300, fs, 1), dbOf (0.3), 0.02); }
        { auto r = rig(); r->set ("mono2", 6); juce::int64 t = 0; auto v = r->run (2, tone (95, 0.1, 0.1), t); const double g = level (v, 95, fs, 0) - dbOf (0.1); check ("bajo +6 dB: centro a 95 Hz sube", g, 5.0, 1.0); check ("bajo +6 dB: costado no cambia", level (v, 95, fs, 1), dbOf (0.1), 0.02); v = r->run (2, tone (1000, 0.1, 0.1), t); check ("bajo +6 dB: 1 kHz no cambia", level (v, 1000, fs, 0), dbOf (0.1), 0.02); }
        { auto r = rig(); r->set ("harm1", 100); r->set ("harm2", 100); juce::int64 t = 0; const auto v = r->run (2, tone (45, 0.25, 0), t); const double h1 = level (v, 45, fs, 0); std::cout << "  armonicos al 100 %: H2 " << level (v, 90, fs, 0) - h1 << " dB, H3 " << level (v, 135, fs, 0) - h1 << " dB, H4 " << level (v, 180, fs, 0) - h1 << " dB" << std::endl; check ("H2 presente", level (v, 90, fs, 0) - h1, -8, 5); check ("los armonicos quedan en mono", std::max (-100.0, level (v, 90, fs, 1)), -100, 0.1); }
        for (int solo : { LowEndProcessor::lowEnd, LowEndProcessor::mono, LowEndProcessor::stereo, LowEndProcessor::rest, LowEndProcessor::difference })
        { auto r = rig(); r->p.solo.store (solo); juce::int64 t = 0; auto v = r->run (2, tone (60, 0.2, 0.1), t); const double m = level (v, 60, fs, 0), s = level (v, 60, fs, 1); auto close = [] (double a, double b) { return std::abs (a - b) < 1.5; }; const bool ok = solo == LowEndProcessor::lowEnd ? close (m, dbOf (0.2)) && close (s, dbOf (0.1)) : (solo == LowEndProcessor::mono ? close (m, dbOf (0.2)) && s < -150 : (solo == LowEndProcessor::stereo ? close (s, dbOf (0.1)) && m < -150 : (solo == LowEndProcessor::rest ? m < dbOf (0.2) - 20 : m < -150))); check ("escuchar " + juce::String (solo), ok, 1, 0); }
        { auto r = rig(); r->set ("bypass", 1); r->set ("mono1", 12); juce::int64 t = 0; const auto v = r->run (2, tone (50, 0.2, 0.1), t); check ("bypass", level (v, 50, fs, 0), dbOf (0.2), 0.001); }
    }

    std::cout << "\nDinamica" << std::endl;
    {   // golpes de 55 Hz cada medio segundo sobre una nota sostenida
        auto kick = [&] (juce::int64 i) { const double x = std::fmod ((double) i / fs, 0.5), a = std::sin (2 * kPi * 52 * x) * (std::exp (-x / 0.09) * 0.5 + 0.02); return Pair { a, a }; };
        auto shape = [&] (float attack, float clean) { Rig r (fs); r.set ("phase", 1); for (int b = 1; b < 3; ++b) { r.set ("attack" + juce::String (b), attack); r.set ("clean" + juce::String (b), clean); } juce::int64 t = 0; const auto v = r.run (4, kick, t); double hit = 0, tail = 0; for (size_t i = (size_t) (2 * fs); i < v.size(); ++i) { const double x = std::fmod ((double) i / fs, 0.5), y = std::abs (v[i][0]); if (x < 0.05) hit = std::max (hit, y); if (x > 0.2 && x < 0.45) tail += y * y; } return Pair { dbOf (hit), 0.5 * dbOf (tail) }; };
        const auto a = shape (0, 0), b = shape (8, 0), c = shape (0, 8); std::cout << "  ataque +8: golpe " << b[0] - a[0] << " dB, cola " << b[1] - a[1] << " dB. limpieza 8: golpe " << c[0] - a[0] << " dB, cola " << c[1] - a[1] << " dB" << std::endl;
        check ("el ataque sube el golpe", b[0] - a[0], 5, 3); check ("el ataque no sube la cola", b[1] - a[1], 0, 0.5); check ("la limpieza baja la cola", c[1] - a[1], -6, 2.5); check ("la limpieza no toca el golpe", c[0] - a[0], 0, 0.3);
    }
    {   // notas parejas y una que sobresale 8 dB
        auto notes = [&] (juce::int64 i) { const double s = (double) i / fs; const int n = (int) (s / 0.4); const double a = std::sin (2 * kPi * 80 * s) * (n % 4 == 3 ? 0.4 : 0.16); return Pair { a, a }; };
        auto spread = [&] (float comp) { Rig r (fs); r.set ("phase", 1); r.set ("comp1", comp); r.set ("comp2", comp); juce::int64 t = 0; const auto v = r.run (8, notes, t); double hi = 0, lo = 0; for (size_t i = (size_t) (4.8 * fs); i < v.size(); ++i) { const double s = (double) i / fs, x = std::fmod (s, 0.4); const int n = (int) (s / 0.4) % 4; if (x > 0.2 && x < 0.38) { if (n == 3) hi += v[i][0] * v[i][0]; if (n == 1) lo += v[i][0] * v[i][0]; } } return 0.5 * dbOf (hi / lo); };
        const double a = spread (0), b = spread (8); check ("compresion: diferencia entre notas, original", a, 7.96, 0.1); check ("compresion 8 dB: la diferencia baja", a - b, 4, 2.5);
    }

    std::cout << "\nMedidores" << std::endl;
    { Rig r (fs); r.set ("phase", 1); juce::int64 t = 0; r.run (4, tone (997, 1.0, 0), t); check ("LUFS de una senoide a 0 dBFS en ambos canales", r.p.loudness.load(), 0.0, 0.1); check ("no marca saturacion en 0 dBFS", r.p.outClip[0].load(), 0, 0); r.set ("out", 1); r.run (0.5, tone (997, 1.0, 0), t); check ("marca saturacion pasada de 0", r.p.outClip[0].load(), 1, 0); check ("la entrada no satura", r.p.inClip[0].load(), 0, 0); check ("pico, dB", dbOf (r.p.outHold.load()), 1.0, 0.05); }
    { Rig r (fs); r.set ("phase", 1); juce::int64 t = 0; r.run (1, [&] (juce::int64 i) { const double a = std::sin (kPi * 0.5 * (double) i + kPi / 4) * 1.35; return Pair { a, a }; }, t); check ("pico real entre muestras, dBTP", dbOf (r.p.outHold.load()), dbOf (1.35), 0.35); check ("lo marca como saturacion", r.p.outClip[0].load(), 1, 0); }
    { Rig r (fs); r.set ("mono1", 6); r.set ("mono2", 6); r.set ("match", 1); juce::int64 t = 0; const auto v = r.run (12, tone (70, 0.2, 0), t); check ("igualar volumen", level (v, 70, fs, 0, 0.8), dbOf (0.2), 0.3); }

    std::cout << "\nMover controles mientras suena" << std::endl;
    for (int phase = 0; phase < 2; ++phase)
    {
        Rig r (fs); r.set ("phase", (float) phase); juce::int64 t = 0; r.run (1, tone (70, 0.3, 0.1), t); double worst = 0, last = 0; bool first = true, bad = false; std::mt19937 k (5);
        for (int i = 0; i < 300; ++i) { r.set ("edge1", 40.0f + (float) (k() % 40)); r.set ("edge3", 120.0f + (float) (k() % 200)); r.set ("mono1", (float) (k() % 12) - 6); r.set ("width2", (float) (k() % 200)); if (i % 30 == 0) { r.set ("bands", (float) (k() % 3)); r.p.solo.store ((int) (k() % 9)); } for (auto& x : r.run (0.02, tone (70, 0.3, 0.1), t)) { if (! std::isfinite (x[0])) bad = true; if (! first) worst = std::max (worst, std::abs (x[0] - last)); last = x[0]; first = false; } }
        check ("sin valores rotos", bad, 0, 0); check ("sin saltos bruscos", std::min (worst, 0.03), 0.015, 0.0149); std::cout << "  mayor salto entre muestras: " << worst << std::endl;
    }

    std::cout << "\nGuardar y abrir" << std::endl;
    { juce::MemoryBlock s; Rig a (fs); a.set ("edge3", 200); a.set ("harm2", 40); a.p.skin.store (1); a.p.getStateInformation (s); Rig b (fs); b.p.setStateInformation (s.getData(), (int) s.getSize()); check ("corte", b.p.value ("edge3"), 200, 0.1); check ("armonicos", b.p.value ("harm2"), 40, 0.01); check ("aspecto", b.p.skin.load(), 1, 0); std::mt19937 k (1); for (int i = 0; i < 300; ++i) { auto c = s; for (int q = 0; q < 10; ++q) c[(size_t) (k() % c.getSize())] = (char) k(); b.p.setStateInformation (c.getData(), (int) c.getSize()); } std::cout << "  datos rotos: no se cuelga" << std::endl; }

    for (double rate : { 48000.0, 192000.0 }) { Rig r (rate); r.set ("bands", 2); for (int b = 1; b < 4; ++b) for (auto* n : { "harm", "attack", "clean", "comp" }) r.set (n + juce::String (b), 5); juce::int64 t = 0; const auto t0 = juce::Time::getMillisecondCounterHiRes(); r.run (4, [&] (juce::int64 i) { return Pair { 0.1 * (double) (i % 7), 0.05 }; }, t); std::cout << "\nProcesador a " << rate / 1000 << " kHz, tres bandas: " << (juce::Time::getMillisecondCounterHiRes() - t0) / 40.0 << " %" << std::endl; }

    if (argc > 1)
    {
        juce::File dir (juce::File::getCurrentWorkingDirectory().getChildFile (argv[1])); dir.createDirectory(); Rig r (fs); auto& p = r.p; double pink[2][3] {};
        std::unique_ptr<LowEndEditor> e (static_cast<LowEndEditor*> (p.createEditor())); e->setSize (1120, 753);
        auto shot = [&] (const char* n) { auto f = dir.getChildFile (n); f.deleteFile(); juce::FileOutputStream o (f); juce::PNGImageFormat().writeImageToStream (e->createComponentSnapshot (e->getLocalBounds()), o); };
        auto music = [&] (juce::int64 i) { const double s = (double) i / fs, x = std::fmod (s, 0.5), k = 0.42 * std::sin (2 * kPi * (50 * x + 1.6 * (1 - std::exp (-x / 0.02)))) * std::exp (-x / 0.13); const double notes[] { 55, 55, 65.4, 82.4 }; const double f = notes[(int) (s / 0.5) % 4], ba = 0.13 * std::sin (2 * kPi * f * s) + 0.05 * std::sin (4 * kPi * f * s), w = 0.05 * std::sin (2 * kPi * f * 1.004 * s + 1); double n[2]; for (int c = 0; c < 2; ++c) { const double q = normal (rng); auto* z = pink[c]; z[0] = 0.99765 * z[0] + q * 0.0990460; z[1] = 0.96300 * z[1] + q * 0.2965164; z[2] = 0.57000 * z[2] + q * 1.0526913; n[c] = 0.013 * (z[0] + z[1] + z[2] + q * 0.1848); } const double m = 0.5 * (n[0] + n[1]); return Pair { k + ba + w + 0.7 * n[0] + 0.5 * m, k + ba - w + 0.7 * n[1] + 0.5 * m }; };
        juce::int64 t = 0; auto play = [&] (double s) { for (int i = 0; i < (int) (s * 30); ++i) { r.run (1.0 / 30, music, t); e->tick(); } };
        play (2); shot ("0_neutro.png"); r.set ("width1", 0); r.set ("mono1", 1); r.set ("comp1", 4); r.set ("harm1", 30); r.set ("attack1", 4.6f); r.set ("clean1", 3); r.set ("harm2", 44); r.set ("attack2", 6.4f); r.set ("clean2", 4.6f); r.set ("width2", 110); r.set ("comp2", 2.8f); r.set ("out", -2.5f);
        play (3); shot ("1_espectro.png"); p.view.store (1); e->select (1); play (2.4); shot ("2_definicion.png"); r.set ("out", 6); play (2.2); shot ("3_satura.png"); r.set ("out", -0.4f); p.clearPeaks(); p.view.store (2); p.skin.store (1); play (3); shot ("4_estereo.png");
        p.skin.store (0); p.view.store (0); r.set ("bands", 2); r.set ("edge1", 50); r.set ("edge3", 250); r.set ("onS3", 0); r.set ("match", 1); p.solo.store (4); e->select (2); play (3); shot ("5_tres_bandas.png"); const auto t0 = juce::Time::getMillisecondCounterHiRes(); for (int i = 0; i < 30; ++i) { e->tick(); e->createComponentSnapshot (e->getLocalBounds()); } std::cout << "Dibujar y analizar: " << (juce::Time::getMillisecondCounterHiRes() - t0) / 30 << " ms" << std::endl; e->setSize (672, 452); shot ("6_chico.png");
    }
    if (argc > 1)
    {
        std::cout << "\nRaton" << std::endl; Rig r (fs); auto& p = r.p; std::unique_ptr<LowEndEditor> e (static_cast<LowEndEditor*> (p.createEditor())); e->setSize (1120, 753);
        auto src = juce::Desktop::getInstance().getMainMouseSource(); auto ev = [&] (float x, float y) { return juce::MouseEvent (src, { x, y }, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, e.get(), e.get(), juce::Time(), { x, y }, juce::Time(), 1, false); };
        auto paint = [&] { e->createComponentSnapshot (e->getLocalBounds()); }; auto X = [] (double f) { return 104.0f + 948.0f * (float) (std::log10 (f / 20.0) / 3.0); };
        auto click = [&] (float x, float y) { paint(); e->mouseDown (ev (x, y)); e->mouseUp (ev (x, y)); }; auto drag = [&] (float x, float y, float x2, float y2) { paint(); e->mouseDown (ev (x, y)); e->mouseDrag (ev ((x + x2) / 2, (y + y2) / 2)); e->mouseDrag (ev (x2, y2)); e->mouseUp (ev (x2, y2)); };
        drag (X (150), 150, X (220), 150); check ("arrastrar el final", p.value ("edge3"), 220, 1); drag (X (60), 202, X (90), 202); check ("arrastrar el corte del medio", p.value ("edge1"), 90, 1); drag (X (90), 202, X (400), 202); check ("no se cruza con el final", p.value ("edge1"), 176, 1); drag (104, 150, X (30), 150); check ("arrastrar el inicio", p.value ("edge0"), 30, 0.5);
        drag (125, 475, 125, 435); check ("perilla de nivel sube", p.value ("mono1") > 1, 1, 0); e->mouseDoubleClick (ev (125, 475)); check ("doble clic vuelve a cero", p.value ("mono1"), 0, 0.01); click (X (190), 85); drag (125, 475, 125, 435); check ("elegir la otra banda", p.value ("mono2") > 1, 1, 0); check ("la primera no cambia", p.value ("mono1"), 0, 0.01);
        click (268, 406); check ("apagar un modulo", p.value ("onM2"), 0, 0); click (1020, 360); check ("bypass", p.value ("bypass"), 1, 0); click (920, 360); check ("igualar", p.value ("match"), 1, 0); p.outClip[0] = true; click (1010, 412); check ("borrar la luz de saturacion", p.outClip[0].load(), 0, 0); click (644, 37); check ("tres bandas", p.crossover().bands, 3, 0); drag (1020, 590, 1020, 550); check ("ganancia", p.value ("out") > 1, 1, 0);
    }
    std::cout << "\n" << (failures ? juce::String (failures) + " fallas" : juce::String ("Todo bien")) << std::endl; return failures;
}
