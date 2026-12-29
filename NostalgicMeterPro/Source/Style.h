#pragma once
#include "PluginProcessor.h"

// Colores, medidas y formatos que comparten los archivos de la ventana
using juce::String;
using juce::Colour;

namespace style
{
    inline const Colour red { 0xffff3420 }, redOff { 0xff270c0b }, amber { 0xffffa22c }, amberOff { 0xff1c1005 }, panelInk { 0xffd2dde4 }, panelDark { 0xff14181c }, night { 0xff0b1116 };
    inline const Colour ink { 0xff321706 }, dialRed { 0xffb8260a };
    inline const Colour captureInk[] { Colour (0xffff5fa8), Colour (0xffffe14d), Colour (0xffb78cff), Colour (0xffffffff) };

    struct Tint { const char* name; Colour lit, dim, text, tag, line, core, dark, second; };
    inline const Tint tints[] {
        { "Celeste", Colour (0xff58c4ff), Colour (0xff0b1a25), Colour (0xffc4e4f8), Colour (0xff142a38), Colour (0xff28546e), Colour (0xffd8f0ff), Colour (0xff1f3440), amber },
        { "Verde",   Colour (0xff4dff6e), Colour (0xff0a2010), Colour (0xffc6f5cd), Colour (0xff123420), Colour (0xff24633a), Colour (0xffdcffe2), Colour (0xff1c3a24), amber },
        { "Naranja", Colour (0xffff9a26), Colour (0xff241505), Colour (0xffffdcae), Colour (0xff3a240c), Colour (0xff70481a), Colour (0xfffff0d8), Colour (0xff3a2912), Colour (0xfffff0d8) } };
    inline const Tint& tintOf (const MeterProProcessor& p) { return tints[juce::jlimit (0, 2, p.tint.load())]; }

    constexpr float left = 40.0f, top = 40.0f, moduleH = 268.0f, plotX = 38.0f, plotH = 252.0f;
    constexpr float pivotX = 500.0f, pivotY = 575.0f, radius = 440.0f;

    inline String utf (const char* s) { return String::fromUTF8 (s); }
    inline juce::Point<float> polar (float degrees, float r)
    {
        const float a = juce::degreesToRadians (degrees);
        return { pivotX + r * std::sin (a), pivotY - r * std::cos (a) };
    }

    // Numero corto, sin ceros de mas
    inline String trim (double v, int decimals)
    {
        String s = decimals > 0 ? String (v, decimals) : String (juce::roundToInt (v));   // con 0 decimales JUCE los muestra todos
        if (s.containsChar ('.')) s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
        return s == "-0" ? "0" : s;
    }
    inline String hertz (double f, bool unit)
    {
        if (f < 1000.0) return trim (f, f < 10 ? 2 : (f < 100 ? 1 : 0)) + (unit ? " Hz" : "");
        return trim (f / 1000.0, f < 10000 ? 2 : 1) + (unit ? " kHz" : "k");
    }
    inline String signedNumber (float v, int decimals)
    {
        const String s (std::abs (v) < 0.5f * std::pow (10.0f, (float) -decimals) ? 0.0f : v, decimals);
        return (v > 0 && ! s.startsWithChar ('-') ? "+" : "") + s;
    }
    inline const char* viewName (int v)
    {
        static const char* n[] { "VU METER", "GONIOMETER", "OSCILLOSCOPE", "CORRELATOR", "FFT ANALYZER", "LEVEL METER", "CONSOLA" };
        return n[v];
    }
    inline const char* channelName (int c)
    {
        static const char* n[] { "L", "R", "L+R", "MID", "SIDE" };
        return n[juce::jlimit (0, 4, c)];
    }
    inline const char* modeName (int m)
    {
        static const char* n[] { "VU", "PPM", "dBFS", "SPL" };
        return n[juce::jlimit (0, 3, m)];
    }
    inline const char* controlName (const String& id)
    {
        static const std::pair<const char*, const char*> names[] {
            { "cal", "Calibración 0 VU" }, { "splcal", "Calibración SPL" }, { "persist", "Persistencia" },
            { "zh", "Zoom horizontal" }, { "zv", "Zoom vertical" }, { "pos", "Posición" }, { "trig", "Trigger" },
            { "resp", "Respuesta" }, { "x1", "Corte LOW / LO MID" }, { "x2", "Corte LO MID / HI MID" }, { "x3", "Corte HI MID / HIGH" },
            { "tilt", "Curva" }, { "flo", "Graves: desde" }, { "fhi", "Agudos: hasta" }, { "block", "Block size" },
            { "lcal", "0 dBFS de la placa" }, { "lohms", "Impedancia" }, { "lmic", "0 dBFS del mic" }, { "lgoal", "Objetivo" }, { "lthr", "Umbral" } };
        for (auto& n : names) if (id == n.first) return n.second;
        return "";
    }
}
