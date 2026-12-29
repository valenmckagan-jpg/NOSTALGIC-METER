// Pruebas de nivel, LUFS, contador y consola. Se incluye desde Pruebas.cpp
static void feed (MeterProProcessor& p, double sr, double f, double dbL, double dbR, double seconds, double* phase = nullptr)
{
    Tone g { sr, f, dbL < -190 ? 0 : std::pow (10.0, dbL / 20), dbR < -190 ? 0 : std::pow (10.0, dbR / 20) };
    if (phase != nullptr) g.ph = *phase;
    Buffer b (2, 512);
    for (double t = 0; t < seconds; t += 512 / sr) { g.fill (b); p.processBlock (b, midi); }
    if (phase != nullptr) *phase = std::fmod (g.ph, juce::MathConstants<double>::twoPi);
}

static void testLevel()
{
    std::cout << "--- Nivel\n";
    {
        MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (48000, 512); set (p, "view", viewLevel); set (p, "lresp", 0);
        feed (p, 48000, 1000, -18, -18, 2);
        const float v = p.levelOf (p.level.total);
        check ("Senoide a -18 dBFS", v, -18, 0.05); check ("   dBu con +18", v + p.unitOffset (unitU), 0, 0.05); check ("   dBm en 600 ohm", v + p.unitOffset (unitM), 0, 0.05); check ("   dBW en 600 ohm", v + p.unitOffset (unitW), -30, 0.05); check ("   dB SPL", v + p.unitOffset (unitSPL), 82, 0.05);
        set (p, "lohms", 8); check ("   dBm en 8 ohm (0,775 V)", v + p.unitOffset (unitM), 18.75, 0.06);
        feed (p, 48000, 1000, -18, -200, 2); check ("Solo L: promedio de los dos lados", p.levelOf (p.level.total), -21.01, 0.06);
        p.fed = 1; check ("   con R sin entrada usa L", p.levelOf (p.level.total), -18, 0.05); p.fed = 3; set (p, "lchannel", 0); check ("   canal L", p.levelOf (p.level.total), -18, 0.05);
        set (p, "lresp", 2); feed (p, 48000, 1000, -6, -6, 1); check ("Pico de una senoide a -6 dBFS", p.levelOf (p.level.total), -6, 0.05);
    }
    for (int bands : { 0, 1, 2 })
        for (double f : { 80.0, 1000.0, 8000.0, 16000.0 })
        {
            MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (48000, 512); set (p, "view", viewLevel); set (p, "lbands", (float) bands); set (p, "lresp", 0); set (p, "x1", 200); set (p, "x2", 2000); set (p, "x3", 6000);
            feed (p, 48000, f, -20, -20, 2);
            float best = -999, sum = 0; for (int i = 0; i < p.levelBands(); ++i) { const float v = p.level.band[(size_t) i][0].load(); best = std::max (best, v); sum += std::pow (10.0f, v / 10); }
            check (juce::String (p.levelBands()) + " bandas, " + juce::String (f, 0) + " Hz: suma", 10 * std::log10 (sum), -20, bands == 0 ? 3.1 : 0.8);      // en un corte LR4 cada lado baja 6 dB
            if (bands != 0) check ("   su banda", best, -20, 0.8);
        }
    std::cout << "--- Ponderacion A y C (IEC 61672)\n";
    struct { double f, a, c; } norm[] { { 31.62, -39.4, -3.0 }, { 100, -19.1, -0.3 }, { 1000, 0, 0 }, { 3981, 1.0, -0.8 }, { 7943, -1.1, -3.0 }, { 10000, -2.5, -4.4 }, { 15849, -6.6, -8.5 } };
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
        for (int w : { 1, 2 })
        {
            double worst = 0, at = 0;
            for (auto& n : norm)
            {
                MeterProProcessor p; p.editorsOpen = 1; p.prepareToPlay (sr, 512); set (p, "view", viewLevel); set (p, "lweight", (float) w); set (p, "lresp", 0);
                feed (p, sr, n.f, 0, 0, 2); const double e = p.level.total[0].load() - (w == 1 ? n.a : n.c);
                if (std::abs (e) > std::abs (worst)) { worst = e; at = n.f; }
            }
            check (juce::String (w == 1 ? "A" : "C") + " a " + juce::String (sr / 1000, 1) + " kHz: peor error (en " + juce::String (at, 0) + " Hz)", worst, 0, 0.7);
        }

    std::cout << "--- LUFS (senales de EBU 3341 y 3342)\n";
    auto run = [] (double sr, std::vector<std::pair<double, double>> parts) { auto p = std::make_unique<MeterProProcessor>(); p->prepareToPlay (sr, 512); double ph = 0; for (auto& x : parts) feed (*p, sr, 1000, x.first, x.first, x.second, &ph); return p; };
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        auto p = run (sr, { { -23, 20 } });
        check ("1 kHz a -23 dBFS, " + juce::String (sr / 1000, 1) + " kHz", p->loudness.integrated.load(), -23, 0.1); check ("   momentaneo", p->loudness.momentary.load(), -23, 0.1); check ("   corto plazo", p->loudness.shortTerm.load(), -23, 0.1); check ("   pico real", p->loudness.truePeak.load(), -23, 0.2);
    }
    check ("Caso 3: -36 / -23 / -36", run (48000, { { -36, 10 }, { -23, 60 }, { -36, 10 } })->loudness.integrated.load(), -23, 0.1);
    check ("Caso 4: con tramos a -72", run (48000, { { -72, 10 }, { -36, 10 }, { -23, 60 }, { -36, 10 }, { -72, 10 } })->loudness.integrated.load(), -23, 0.1);
    check ("Caso 5: -26 / -20 / -26", run (48000, { { -26, 20 }, { -20, 20.1 }, { -26, 20 } })->loudness.integrated.load(), -23, 0.1);
    check ("Rango 10 LU", run (48000, { { -20, 20 }, { -30, 20 } })->loudness.range.load(), 10, 1); check ("Rango 5 LU", run (48000, { { -20, 20 }, { -15, 20 } })->loudness.range.load(), 5, 1);
    check ("Rango 20 LU", run (48000, { { -40, 20 }, { -20, 20 } })->loudness.range.load(), 20, 1); check ("Rango 15 LU", run (48000, { { -50, 20 }, { -35, 20 }, { -20, 20 }, { -35, 20 }, { -50, 20 } })->loudness.range.load(), 15, 1);
    for (double sr : { 48000.0, 96000.0 })
    {
        MeterProProcessor p; p.prepareToPlay (sr, 512); double ph = juce::MathConstants<double>::pi / 4; feed (p, sr, sr / 4, -6.02, -6.02, 2, &ph);
        check ("Pico entre muestras a " + juce::String (sr / 1000) + " kHz (las muestras dan -9)", p.loudness.truePeak.load(), -6.0, 0.4);
    }

    std::cout << "--- Contador de tiempo\n";
    auto noise = [] (MeterProProcessor& p, double seconds, double floorDb, double toneDb) { juce::Random r (3); Buffer b (2, 512); const double amp = std::pow (10.0, floorDb / 20) * 1.225; double ph = 0; for (double t = 0; t < seconds; t += 512 / 48000.0) { for (int i = 0; i < 512; ++i) { ph += 0.0576; const float v = (float) ((floorDb > -190 ? amp * (2 * r.nextDouble() - 1) : 0) + (toneDb > -190 ? std::pow (10.0, toneDb / 20) * std::sin (ph) : 0)); b.setSample (0, i, v); b.setSample (1, i, v); } p.processBlock (b, midi); } return p.loudness.seconds.load(); };
    { MeterProProcessor p; p.prepareToPlay (48000, 512); check ("Silencio digital no cuenta", noise (p, 5, -200, -200), 0, 0); check ("Tono a -60 dBFS cuenta", noise (p, 10, -200, -60), 10, 0.4); }
    {
        MeterProProcessor p; p.prepareToPlay (48000, 512); const double a = noise (p, 6, -95, -200); check ("Ruido de placa a -95 dBFS no cuenta", a, 0, 0.1); std::cout << "      umbral que eligio: " << p.loudness.usedThreshold.load() << " dBFS\n";
        const double b = noise (p, 10, -95, -80); check ("   sonido muy bajito a -80 dBFS si cuenta", b - a, 10, 0.4); const double c = noise (p, 5, -95, -200); check ("   al parar deja de contar", c - b, 0.3, 0.2); const double d = noise (p, 10, -95, -20); check ("   sigue donde quedo", d - c, 10, 0.4);
        p.paused = true; check ("Pausa", noise (p, 3, -95, -20) - d, 0, 0); p.paused = false; p.loudness.reset(); noise (p, 0.02, -95, -200); check ("RESET", p.loudness.seconds.load(), 0, 0.05); check ("   borra el integrado", p.loudness.integrated.load(), silence, 0);
    }
    { MeterProProcessor p; p.prepareToPlay (48000, 512); noise (p, 6, -58, -200); check ("Ruido de ambiente a -58: el umbral no pasa de -60", p.loudness.usedThreshold.load(), -60, 0.01); set (p, "lthr", -40); const double a = p.loudness.seconds.load(); check ("Umbral a mano en -40", noise (p, 5, -58, -200) - a, 0, 0.35); }
}

static void testConsole (const char* dir)
{
    std::cout << "--- Consola\n";
    const auto file = juce::File::createTempFile (".settings"); juce::PropertiesFile::Options o; juce::PropertiesFile cfg (file, o);
    auto types = [] { AudioHost::Types t; t.emplace_back (new FakeType ("ASIO", { "MOTU Audio ASIO" })); return t; };
    MeterProProcessor p; set (p, "view", viewLevel); set (p, "vumode", 2); set (p, "lresp", 0); set (p, "lunit", 0);
    auto L = [&] { return p.level.total[0].load(); }; auto R = [&] { return p.level.total[1].load(); };
    {
        AudioHost h (p, cfg, types()); h.start(); h.rows()[0].pick (0); std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor())); ed->setAudio (&h); ed->addToDesktop (0); ed->setVisible (true); wait (1500);
        auto click = [&] (const juce::String& id, int index) { const auto c = ed->centreOf (id, index); auto src = juce::Desktop::getInstance().getMainMouseSource(); const auto t = juce::Time::getCurrentTime(); const juce::MouseEvent e (src, c.toFloat(), juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, ed.get(), ed.get(), t, c.toFloat(), t, 1, false); ed->mouseDown (e); ed->mouseUp (e); };
        check ("Detecta las 6 entradas", h.inputs(), 6, 0); check ("Entrada 1 en L", L(), -10, 0.1); check ("Entrada 2 en R", R(), -20, 0.1); check ("Medidor de la entrada 5 aunque no se mida", h.strip (4).level.load(), -50, 0.2);
        ed->openConsole (true); wait (200);
        click ("mute", 0); wait (3000); check ("Mute en un par: calla los dos", std::max (L(), R()) < -90 ? 1 : 0, 1, 0); click ("mute", 0);
        click ("link", 0); check ("Separar: mono al centro", h.strip (0).side.load(), 3, 0); click ("mute", 1); wait (1500); check ("   entrada 1 en L y R", R(), -10, 0.1); click ("mute", 1);
        click ("name", 2); click ("solo", 2); wait (3200); check ("Solo en la entrada 3 (L)", L(), -30, 0.1); check ("   su par en R", R(), -40, 0.15); click ("solo", 2);
        ed->allInputs (false); wait (2500); check ("NINGUNA: silencio", std::max (L(), R()) < -90 ? 1 : 0, 1, 0); click ("name", 5); wait (3000); check ("Elegir SPDIF: L", L(), -50, 0.2); check ("   R", R(), -60, 0.4);
        ed->typeValue ("gain4", "6"); wait (1500); check ("Fader a +6 dB", L(), -44, 0.2); check ("   y su par", h.strip (5).gain.load(), 6, 0); ed->typeValue ("gain4", "off"); wait (1500); check ("Fader abajo del todo", L() < -90 ? 1 : 0, 1, 0);
        double worst = 0; for (float g = -90; g <= 10; g += 0.5f) worst = std::max (worst, (double) std::abs (MeterProEditor::faderGain (MeterProEditor::faderY (g)) - g)); check ("Recorrido del fader, ida y vuelta (dB)", worst, 0, 0.5);
        for (int i = 0; i < 4; ++i) { h.strip (i).on = true; } ed->typeValue ("gain4", "0"); ed->typeValue ("gain2", "4.5"); h.strip (4).mute = h.strip (5).mute = true; h.setLinked (0, true); h.stripsChanged(); wait (1000);
        check ("   datos de la placa: bits", h.bits(), 24, 0); check ("   buffer", h.bufferSize(), 256, 0);
        if (dir != nullptr)
        {
            const juce::File d (dir); auto shot = [&] (const char* n, float s = 1.0f) { wait (500); save (snap (*ed, s), d.getChildFile (juce::String (n) + ".png")); };
            ed->onFullScreen = [&] (bool on) { ed->setFull (on); if (on) ed->setSize (1920, 1080); };
            h.strip (2).solo = h.strip (3).solo = true; h.stripsChanged(); shot ("consola"); h.strip (2).solo = h.strip (3).solo = false; ed->openMenu (true); shot ("consola_menu"); p.skin = 1; ed->openMenu (false); shot ("consola_alu"); p.skin = 0; ed->openAudio(); shot ("audio_menu");
            ed->openMenu (false); ed->setFull (true); ed->setSize (1920, 1080); shot ("completa_consola"); ed->openConsole (false); shot ("completa_nivel"); set (p, "view", viewCorr); shot ("completa_corr"); set (p, "view", viewVU); shot ("completa_vu"); set (p, "view", viewFFT); ed->openMenu (true); shot ("completa_fft"); ed->setFull (false); check ("Al salir de pantalla completa vuelve el tamano", ed->getWidth(), 1021, 1); set (p, "view", viewLevel);
        }
        h.setLinked (1, false); h.strip (1).mute = true; h.stripsChanged(); h.save();
    }
    { AudioHost h (p, cfg, types()); h.start(); check ("Recuerda los faders", h.strip (2).gain.load(), 4.5, 0); check ("   los mute", h.strip (1).mute.load() ? 1 : 0, 1, 0); check ("   los pares", (h.linked (0) ? 1 : 0) + (h.linked (1) ? 2 : 0) + (h.linked (2) ? 4 : 0), 5, 0); check ("   las entradas elegidas", h.strip (3).on.load() ? 1 : 0, 1, 0); }
    file.deleteFile();
}

static void photosLevel (const juce::File& dir)
{
    MeterProProcessor p; p.prepareToPlay (48000, 512); std::unique_ptr<MeterProEditor> ed (dynamic_cast<MeterProEditor*> (p.createEditor())); ed->addToDesktop (0); ed->setVisible (true);
    Music g; Buffer b (2, 480); auto run = [&] (int ms) { for (int k = 0; k < ms / 10; ++k) { g.fill (b); p.processBlock (b, midi); wait (10); } };
    auto shot = [&] (const char* name, int ms = 900) { run (ms); save (snap (*ed), dir.getChildFile (juce::String (name) + ".png")); };
    for (int k = 0; k < 7000; ++k) { g.fill (b); if (k / 700 % 2 == 1) b.applyGain (0.45f); p.processBlock (b, midi); }
    set (p, "view", viewLevel); shot ("nivel"); ed->openMenu (true); shot ("nivel_menu"); ed->openCalibration(); shot ("nivel_cal"); set (p, "lbands", 2); ed->openMenu (false); set (p, "lunit", 4); set (p, "lweight", 1); shot ("nivel_31"); set (p, "lbands", 0); set (p, "lunit", 0); set (p, "lrange", 2); p.skin = 1; p.tint = 1; shot ("nivel_4_alu"); p.skin = 0; p.tint = 0;
    set (p, "lunit", unitLUFS); shot ("lufs"); ed->openMenu (true); shot ("lufs_menu"); p.skin = 1; p.tint = 2; set (p, "lhist", 1); ed->openMenu (false); shot ("lufs_alu");
}
