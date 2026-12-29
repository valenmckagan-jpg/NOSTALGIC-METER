#include "PluginProcessor.h"
#include "PluginEditor.h"

using Param = juce::AudioParameterFloat; using Toggle = juce::AudioParameterBool; using Choice = juce::AudioParameterChoice;

juce::AudioProcessorValueTreeState::ParameterLayout LowEndProcessor::layout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    auto pid = [] (const juce::String& s) { return juce::ParameterID (s, 1); };
    auto number = [&] (const juce::String& id, const juce::String& name, float a, float b, float step, float d, const char* unit, bool frequency = false)
    {
        juce::NormalisableRange<float> r (a, b, step);
        if (frequency) r = { a, b, [] (float lo, float hi, float t) { return lo * std::pow (hi / lo, t); }, [] (float lo, float hi, float v) { return std::log (v / lo) / std::log (hi / lo); }, [] (float lo, float hi, float v) { return juce::jlimit (lo, hi, std::round (v * 10.0f) * 0.1f); } };
        l.add (std::make_unique<Param> (pid (id), name, r, d, juce::AudioParameterFloatAttributes().withLabel (unit)));
    };
    l.add (std::make_unique<Choice> (pid ("bands"), "Bandas", juce::StringArray { "1", "2", "3" }, 1));
    number ("edge0", "Desde", 20, 500, 0, 20, "Hz", true); number ("edge1", "Corte 1", 20, 500, 0, 60, "Hz", true);
    number ("edge2", "Corte 2", 20, 500, 0, 110, "Hz", true); number ("edge3", "Hasta", 20, 500, 0, 150, "Hz", true);
    l.add (std::make_unique<Choice> (pid ("slope"), "Pendiente", juce::StringArray { "12", "24", "48" }, 1));
    l.add (std::make_unique<Choice> (pid ("phase"), "Fase", juce::StringArray { "Lineal", juce::String::fromUTF8 ("Mínima") }, 0));
    const char* names[] { "Sub", "Bajo", "Cuerpo" };
    for (int i = 0; i < 3; ++i)
    {
        const juce::String n = juce::String (names[i]) + " ";
        number (id ("mono", i), n + "Mono nivel", -12, 12, 0.1f, 0, "dB"); number (id ("comp", i), n + juce::String::fromUTF8 ("Compresión"), 0, 10, 0.1f, 0, "dB");
        number (id ("width", i), n + "Ancho", 0, 200, 1, 100, "%"); number (id ("side", i), n + juce::String::fromUTF8 ("Estéreo nivel"), -12, 12, 0.1f, 0, "dB");
        number (id ("harm", i), n + juce::String::fromUTF8 ("Armónicos"), 0, 100, 1, 0, "%"); number (id ("attack", i), n + "Ataque", 0, 10, 0.1f, 0, "dB"); number (id ("clean", i), n + "Limpieza", 0, 10, 0.1f, 0, "dB");
        l.add (std::make_unique<Toggle> (pid (id ("onM", i)), n + "Mono activo", true)); l.add (std::make_unique<Toggle> (pid (id ("onS", i)), n + juce::String::fromUTF8 ("Estéreo activo"), true)); l.add (std::make_unique<Toggle> (pid (id ("onD", i)), n + juce::String::fromUTF8 ("Definición activa"), true));
    }
    number ("out", "Ganancia de salida", -24, 12, 0.1f, 0, "dB");
    l.add (std::make_unique<Toggle> (pid ("match"), "Igualar volumen", false)); l.add (std::make_unique<Toggle> (pid ("bypass"), "Bypass", false));
    return l;
}

LowEndProcessor::LowEndProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true).withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "LowEnd", layout())
{
    for (auto& r : ring) { std::vector<std::atomic<float>> v (ringSize); r.swap (v); }
    auto get = [this] (const juce::String& s) { return state.getRawParameterValue (s); };
    for (int i = 0; i < 3; ++i) raw[i] = { get (id ("mono", i)), get (id ("comp", i)), get (id ("width", i)), get (id ("side", i)), get (id ("harm", i)), get (id ("attack", i)), get (id ("clean", i)), get (id ("onM", i)), get (id ("onS", i)), get (id ("onD", i)) };
    bandsP = get ("bands"); slopeP = get ("slope"); phaseP = get ("phase"); outP = get ("out"); matchP = get ("match"); bypassP = get ("bypass");
    for (int i = 0; i < 4; ++i) edgeP[i] = get ("edge" + juce::String (i));
    state.addParameterListener ("phase", this);
}

LowEndProcessor::~LowEndProcessor() { state.removeParameterListener ("phase", this); cancelPendingUpdate(); }

bool LowEndProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() && l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

Separator::Settings LowEndProcessor::crossover() const
{
    Separator::Settings s; s.bands = juce::roundToInt (bandsP->load()) + 1; s.linear = phaseP->load() < 0.5f;
    s.slope = slopeP->load() < 0.5f ? 12 : (slopeP->load() < 1.5f ? 24 : 48);
    s.edge[0] = edgeP[0]->load();
    if (s.bands >= 2) s.edge[1] = edgeP[1]->load();
    if (s.bands == 3) s.edge[2] = edgeP[2]->load();
    s.edge[(size_t) s.bands] = edgeP[3]->load();
    for (int i = s.bands; i >= 0; --i) s.edge[(size_t) i] = juce::jmin (s.edge[(size_t) i], 500.0 / std::pow (1.25, s.bands - i));      // siempre en orden y con lugar entre cortes
    for (int i = 1; i <= s.bands; ++i) s.edge[(size_t) i] = juce::jmax (s.edge[(size_t) i], s.edge[(size_t) i - 1] * 1.25);
    return s;
}

void LowEndProcessor::readSettings (bool now)
{
    for (int i = 0; i < 3; ++i)
    {
        const auto& r = raw[i]; BandSettings b;
        b.mono = r.mono->load(); b.comp = r.comp->load(); b.width = r.width->load(); b.side = r.side->load(); b.harmonics = r.harm->load(); b.attack = r.attack->load(); b.clean = r.clean->load();
        b.monoOn = r.onM->load() > 0.5f; b.sideOn = r.onS->load() > 0.5f; b.defOn = r.onD->load() > 0.5f;
        band[i].set (b, now);
    }
}

void LowEndProcessor::prepareToPlay (double sr, int)
{
    rate.store (sr);
    active = crossover(); separator.prepare (sr); separator.set (active);
    for (auto& b : band) b.prepare (sr);
    readSettings (true);
    for (auto& t : truePeak) t.prepare (sr);
    loudIn.prepare (sr); loudOut.prepare (sr); loudFinal.prepare (sr);
    gate = 1.0; wet = bypassP->load() > 0.5f ? 0.0 : 1.0; gain = gainOf (outP->load()); match = 1.0; quiet = 0; activeSolo = solo.load();
    for (auto& h : held) h = 0.0; for (auto& row : levels) for (auto& v : row) v = 0.0;
    ll = rr = lr = 0.0; columnNow = -1; clear.store (true); pendingReset.store (false);
    setLatencySamples (separator.latencyFor (active.linear));
}

template <typename T>
void LowEndProcessor::process (juce::AudioBuffer<T>& buffer)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples(); const double sr = rate.load();
    if (total == 0 || buffer.getNumChannels() < 2 || sr <= 0.0) return;
    T* L = buffer.getWritePointer (0); T* R = buffer.getWritePointer (1);

    readSettings (false);
    const auto wanted = crossover(); const int wantedSolo = solo.load();
    // Cambiar la fase, la cantidad de bandas o la pendiente en fase mínima pide un corte breve, sin clics
    auto rebuild = [&] { return wanted.linear != active.linear || wanted.bands != active.bands || wanted.open() != active.open() || (! wanted.linear && wanted.slope != active.slope); };
    if (! rebuild()) { active = wanted; separator.set (active); }
    if (clear.exchange (false)) { for (int c = 0; c < 2; ++c) { inClip[c].store (false); outClip[c].store (false); } inHold.store (0.0f); outHold.store (0.0f); }

    const double outGain = gainOf (outP->load()), wetTarget = bypassP->load() > 0.5f ? 0.0 : 1.0;
    const double slew = 1.0 / (0.012 * sr), smooth = 1.0 - std::exp (-1.0 / (0.02 * sr)), meter = 1.0 - std::exp (-1.0 / (0.1 * sr)), slowMeter = 1.0 - std::exp (-1.0 / (0.3 * sr)), matchSpeed = 1.0 - std::exp (-1.0 / (0.6 * sr)), fall = std::exp (-1.0 / (0.35 * sr));
    double matchTarget = 1.0;
    if (matchP->load() > 0.5f) matchTarget = loudIn.value > -50.0 && loudOut.value > -50.0 ? gainOf (juce::jlimit (-12.0, 12.0, loudIn.value - loudOut.value)) : match;

    // Vista Definición: un compás del proyecto, o dos segundos si está detenido
    double position = std::fmod ((double) clock, 2.0 * sr) / (2.0 * sr), step = 1.0 / (2.0 * sr); int beatCount = 0;
    if (auto* head = getPlayHead()) if (auto p = head->getPosition()) if (p->getIsPlaying() && p->getPpqPosition() && p->getBpm() && *p->getBpm() > 1.0)
    {
        double quarters = 4.0; beatCount = 4;
        if (auto ts = p->getTimeSignature()) { quarters = ts->numerator * 4.0 / juce::jmax (1, ts->denominator); beatCount = ts->numerator; }
        const double perSample = *p->getBpm() / 60.0 / sr, start = p->getPpqPositionOfLastBarStart() ? *p->getPpqPositionOfLastBarStart() : 0.0;
        step = perSample / juce::jmax (0.25, quarters); position = (*p->getPpqPosition() - start) / juce::jmax (0.25, quarters) - separator.delay() * step; position -= std::floor (position);
    }
    beats.store (beatCount); clock += total;
    const int dotStep = juce::jmax (1, juce::roundToInt (sr / 6000.0));
    auto write = ringAt.load (std::memory_order_relaxed);

    for (int i = 0; i < total; ++i)
    {
        if (pendingReset.exchange (false)) { separator.reset(); separator.set (active); }
        double l = (double) L[i], r = (double) R[i];
        if (! (std::abs (l) < 1.0e4)) l = 0.0;
        if (! (std::abs (r) < 1.0e4)) r = 0.0;

        // Corte breve cuando hay que rearmar los filtros o cambia lo que se escucha
        const bool change = rebuild() || wantedSolo != activeSolo;
        if (quiet > 0) --quiet;
        gate = change || quiet > 0 ? juce::jmax (0.0, gate - slew) : juce::jmin (1.0, gate + slew);
        if (change && gate <= 0.0)
        {
            activeSolo = wantedSolo;
            if (rebuild())
            {
                const bool keep = active.linear && wanted.linear;      // en fase lineal no hace falta vaciar nada
                active = wanted; separator.set (active);
                if (! keep) { separator.reset(); separator.set (active); }
                quiet = keep ? (int) (0.04 * sr) : separator.delay() + (int) (0.01 * sr);
            }
        }

        const double in[2] { 0.5 * (l + r), 0.5 * (l - r) };
        double b[2][3], out[2], restMS[2], dry[2]; separator.run (in, b, restMS, dry);
        double low[2] {}, raw0[2] {}, plain[2] {}, one[3][2];
        for (int k = 0; k < active.bands; ++k)
        {
            const auto o = band[k].run (b[0][k], b[1][k]);
            one[k][0] = o.m; one[k][1] = o.s; low[0] += o.m; low[1] += o.s; raw0[0] += b[0][k]; raw0[1] += b[1][k]; plain[0] += o.noAttackM; plain[1] += o.noAttackS;
            levels[k][0] += meter * (o.m * o.m - levels[k][0]); levels[k][1] += meter * (o.s * o.s - levels[k][1]); levels[k][2] += meter * (o.addedM * o.addedM + o.addedS * o.addedS - levels[k][2]);
        }
        for (int c = 0; c < 2; ++c) out[c] = low[c] + restMS[c];

        loudIn.run (dry[0] + dry[1], dry[0] - dry[1]); loudOut.run (out[0] + out[1], out[0] - out[1]);
        match += matchSpeed * (matchTarget - match); if (std::abs (match - matchTarget) < 1.0e-6) match = matchTarget;
        gain += smooth * (outGain - gain); if (std::abs (gain - outGain) < 1.0e-6) gain = outGain;

        double y[2];
        switch (activeSolo)
        {
            case lowEnd: y[0] = low[0]; y[1] = low[1]; break;
            case band1: case band2: case band3: { const int k = activeSolo - band1; y[0] = k < active.bands ? one[k][0] : 0.0; y[1] = k < active.bands ? one[k][1] : 0.0; break; }
            case mono: y[0] = low[0]; y[1] = 0.0; break;
            case stereo: y[0] = 0.0; y[1] = low[1]; break;
            case rest: y[0] = restMS[0]; y[1] = restMS[1]; break;
            case difference: y[0] = low[0] - raw0[0]; y[1] = low[1] - raw0[1]; break;
            default: y[0] = out[0] * match; y[1] = out[1] * match; break;
        }
        wet += juce::jlimit (-slew, slew, wetTarget - wet);
        const double w = wet, g = gain * gate, mid = w * y[0] * g + (1.0 - w) * dry[0] * gate, side = w * y[1] * g + (1.0 - w) * dry[1] * gate;
        const double yl = mid + side, yr = mid - side;
        L[i] = (T) yl; R[i] = (T) yr;

        // Medidores
        const double peaks[4] { std::abs (l), std::abs (r), truePeak[0].run (yl), truePeak[1].run (yr) };
        for (int c = 0; c < 4; ++c) held[c] = juce::jmax (peaks[c], held[c] * fall);
        for (int c = 0; c < 2; ++c) { if (peaks[c] > 1.0) inClip[c].store (true, std::memory_order_relaxed); if (peaks[c + 2] > 1.001) outClip[c].store (true, std::memory_order_relaxed); }
        const float topIn = (float) juce::jmax (peaks[0], peaks[1]), topOut = (float) juce::jmax (peaks[2], peaks[3]);
        if (topIn > inHold.load (std::memory_order_relaxed)) inHold.store (topIn, std::memory_order_relaxed);
        if (topOut > outHold.load (std::memory_order_relaxed)) outHold.store (topOut, std::memory_order_relaxed);
        loudFinal.run (yl, yr);

        const double lowL = low[0] + low[1], lowR = low[0] - low[1];
        ll += slowMeter * (lowL * lowL - ll); rr += slowMeter * (lowR * lowR - rr); lr += slowMeter * (lowL * lowR - lr);
        const float tap[taps] { (float) (dry[0] + dry[1]), (float) (dry[0] - dry[1]), (float) (out[0] + out[1]), (float) (out[0] - out[1]), (float) low[0], (float) low[1], (float) restMS[0] };
        for (int t = 0; t < taps; ++t) ring[t][(size_t) (write & (ringSize - 1))].store (tap[t], std::memory_order_relaxed);
        ++write;
        if (++dotCount >= dotStep) { dotCount = 0; const int d = dotAt.load (std::memory_order_relaxed); dotL[(size_t) d].store ((float) lowL, std::memory_order_relaxed); dotR[(size_t) d].store ((float) lowR, std::memory_order_relaxed); dotAt.store ((d + 1) % dots, std::memory_order_relaxed); }

        const int c = juce::jlimit (0, columns - 1, (int) (position * columns)); position += step; if (position >= 1.0) position -= 1.0;
        if (c != columnNow) { columnNow = c; for (auto& v : columnPeak) v = 0.0; column.store (c, std::memory_order_relaxed); }
        const double now[3] { std::abs (raw0[0]) + std::abs (raw0[1]), std::abs (low[0]) + std::abs (low[1]), std::abs (plain[0]) + std::abs (plain[1]) };
        for (int k = 0; k < 3; ++k) columnPeak[k] = juce::jmax (columnPeak[k], now[k]);
        before[(size_t) c].store ((float) columnPeak[0], std::memory_order_relaxed); after[(size_t) c].store ((float) columnPeak[1], std::memory_order_relaxed); withoutAttack[(size_t) c].store ((float) columnPeak[2], std::memory_order_relaxed);
    }

    ringAt.store (write, std::memory_order_release);
    for (int c = 0; c < 2; ++c) { inPeak[c].store ((float) held[c]); outPeak[c].store ((float) held[c + 2]); }
    for (int k = 0; k < 3; ++k) { const bool on = k < active.bands; bandMono[k].store (on ? (float) levels[k][0] : 0.0f); bandSide[k].store (on ? (float) levels[k][1] : 0.0f); bandAdded[k].store (on ? (float) levels[k][2] : 0.0f); bandReduction[k].store ((float) band[k].reduction()); }
    loudness.store ((float) loudFinal.value); matchDb.store ((float) dbOf (match));
    lowSilent.store (ll + rr < 1.0e-9); correlation.store (ll * rr > 1.0e-18 ? (float) juce::jlimit (-1.0, 1.0, lr / std::sqrt (ll * rr)) : (ll + rr > 1.0e-9 ? 0.0f : 1.0f));
}

void LowEndProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto t = state.copyState(); t.setProperty ("skin", skin.load(), nullptr); t.setProperty ("view", view.load(), nullptr); t.setProperty ("zoom", zoom.load(), nullptr);
    if (auto xml = t.createXml()) copyXmlToBinary (*xml, dest);
}

void LowEndProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr || ! xml->hasTagName (state.state.getType())) return;
    const auto t = juce::ValueTree::fromXml (*xml);
    skin.store (juce::jlimit (0, 1, (int) t.getProperty ("skin", 0))); view.store (juce::jlimit (0, 2, (int) t.getProperty ("view", 0)));
    const float z = (float) (double) t.getProperty ("zoom", 1.0); zoom.store (std::isfinite (z) ? juce::jlimit (0.6f, 2.0f, z) : 1.0f);
    state.replaceState (t); solo.store (0); ++loads;       // siempre se abre escuchando todo
    triggerAsyncUpdate();
}

juce::AudioProcessorEditor* LowEndProcessor::createEditor() { return new LowEndEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()    { return new LowEndProcessor(); }
