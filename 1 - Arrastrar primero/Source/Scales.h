#pragma once
#include <cmath>
#include <limits>
#include <string>
#include <vector>

enum Mode { modeVU = 0, modePPM, modeDBFS, modeSPL, modeGR };

// Una carátula: qué números lleva y en qué ángulo cae cada valor.
struct Scale
{
    struct Mark { float value; std::string label; };

    std::string unit, name;
    std::vector<Mark> major;
    std::vector<float> minor;
    float lo = 0, hi = 0, red = std::numeric_limits<float>::infinity();
    bool voltage = false;    // ley de voltaje, como un VU real
    bool signs = false;      // dibuja - y +

    static constexpr float maxAngle = 48.0f;

    float angle (float v) const
    {
        const float p = voltage ? std::pow (10.0f, (v - hi) / 20.0f) : (v - lo) / (hi - lo);
        const float a = -maxAngle + 2.0f * maxAngle * p;
        return a < -maxAngle - 1.0f ? -maxAngle - 1.0f : (a > maxAngle + 1.5f ? maxAngle + 1.5f : a);
    }
};

inline std::string numberLabel (float v)
{
    return std::to_string ((int) std::lround (std::abs (v)));
}

inline Scale makeScale (int mode, int range)
{
    Scale s;
    auto majors = [&s] (std::initializer_list<float> v) { for (auto x : v) s.major.push_back ({ x, numberLabel (x) }); };
    auto minors = [&s] (float from, float to, float inc) { for (float x = from; x <= to + 0.001f; x += inc) s.minor.push_back (x); };

    switch (mode)
    {
        case modePPM:
            s.unit = "PPM"; s.red = 8.0f;
            if (range == 0)
            {
                s.name = "1 - 7"; s.lo = -14.4f; s.hi = 14.4f; minors (-10, 10, 4);
                for (int i = 1; i <= 7; ++i) s.major.push_back ({ (i - 4) * 4.0f, std::to_string (i) });
            }
            else if (range == 3)
            {
                s.name = "-6 +6"; s.lo = -6.6f; s.hi = 6.6f; s.signs = true; s.red = 4.0f;
                majors ({ -6, -4, -2, 0, 2, 4, 6 }); minors (-5.5f, 5.5f, 0.5f);
            }
            else if (range == 2)
            {
                s.name = "EBU 12"; s.lo = -14.4f; s.hi = 14.4f; s.signs = true;
                majors ({ -12, -8, -4, 0, 4, 8, 12 }); minors (-10, 10, 4);
            }
            else
            {
                s.name = "-40 +10"; s.lo = -42; s.hi = 12; s.signs = true; s.red = 5.0f;
                majors ({ -40, -30, -20, -10, 0, 5, 10 }); minors (-35, -15, 10); minors (-8, -2, 2);
            }
            break;

        case modeDBFS:
            s.unit = "dBFS"; s.red = -5.0f;
            if (range == 0)
            {
                s.name = "40 dB"; s.lo = -41; s.hi = 1;
                majors ({ -40, -30, -20, -15, -10, -5, 0 }); minors (-35, -25, 10); minors (-19, -1, 1);
            }
            else if (range == 1)
            {
                s.name = "60 dB"; s.lo = -62; s.hi = 2;
                majors ({ -60, -50, -40, -30, -20, -10, 0 }); minors (-55, -5, 5);
            }
            else if (range == 3)
            {
                s.name = "10 dB"; s.lo = -10.4f; s.hi = 0.4f; s.red = -2.0f;
                majors ({ -10, -8, -6, -4, -2, 0 }); minors (-9.5f, -0.5f, 0.5f);
            }
            else
            {
                s.name = "20 dB"; s.lo = -20.8f; s.hi = 0.8f; s.red = -3.0f;
                majors ({ -20, -15, -10, -7, -5, -3, 0 }); minors (-19, -2, 1);
            }
            break;

        case modeSPL:
            s.unit = "dB SPL"; s.red = 95.0f;
            if (range == 0)
            {
                s.name = "50 - 110"; s.lo = 48; s.hi = 112;
                majors ({ 50, 60, 70, 80, 90, 100, 110 }); minors (52, 108, 2);
            }
            else if (range == 1)
            {
                s.name = "30 - 110"; s.lo = 27; s.hi = 113;
                majors ({ 30, 40, 50, 60, 70, 80, 90, 100, 110 }); minors (35, 105, 5);
            }
            else if (range == 3)
            {
                s.name = "76 - 90"; s.lo = 75.5f; s.hi = 90.5f; s.red = 88.0f;
                majors ({ 76, 78, 80, 82, 84, 86, 88, 90 }); minors (76.5f, 89.5f, 0.5f);
            }
            else
            {
                s.name = "70 - 100"; s.lo = 69; s.hi = 101;
                majors ({ 70, 75, 80, 85, 90, 95, 100 }); minors (71, 99, 1);
            }
            break;

        default:   // VU y GR comparten carátula
            s.unit = "VU"; s.red = 0.0f; s.signs = true;
            if (range == 0)
            {
                s.name = "-20 +3"; s.lo = -20; s.hi = 3; s.voltage = true;
                majors ({ -20, -10, -7, -5, -3, -2, -1, 0, 1, 2, 3 });
                s.minor = { -15, -8, -6, -4, -2.5f, -1.5f, -0.5f, 0.5f, 1.5f, 2.5f };
            }
            else if (range == 1)
            {
                s.name = "-40 +6"; s.lo = -42; s.hi = 7;
                majors ({ -40, -30, -20, -10, -5, 0, 6 }); minors (-35, -15, 10); minors (-9, 5, 1);
            }
            else if (range == 3)
            {
                s.name = "-5 +3"; s.lo = -5.3f; s.hi = 3.3f;
                majors ({ -5, -4, -3, -2, -1, 0, 1, 2, 3 }); minors (-4.75f, 2.75f, 0.25f);
            }
            else
            {
                s.name = "-10 +3"; s.lo = -10.5f; s.hi = 3.5f;
                majors ({ -10, -7, -5, -3, -2, -1, 0, 1, 2, 3 }); minors (-9.5f, 2.5f, 0.5f);
            }
            break;
    }

    return s;
}
