#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

class FSchoolMotorTone
{
public:
    static constexpr int SampleRate = 32000;

    void Render(std::int16_t* Output, int Count, float TargetRPM, float TargetLoad)
    {
        TargetRPM = std::clamp(TargetRPM, 420.f, 6800.f);
        TargetLoad = std::clamp(TargetLoad, 0.f, 1.f);
        constexpr double Tau = 6.283185307179586;
        // за два оборота каждый из восьми цилиндров даёт один толчок
        constexpr float ExhaustBank[8] = {1.f, -.8f, -1.f, .9f, -.9f, 1.f, .8f, -1.f};
        for (int I = 0; I < Count; ++I)
        {
            RPM += (TargetRPM - RPM) * .001f;
            Load += (TargetLoad - Load) * .00065f;
            Seed = 1664525u * Seed + 1013904223u;
            const float White = static_cast<float>(Seed >> 9) / 4194304.f - 1.f;
            BreathLow += .075f * (White - BreathLow);
            BreathBody += .010f * (BreathLow - BreathBody);
            Wander += .00065f * (White - Wander);
            Cycle += RPM * (1.0 + .045 * Wander) / (120.0 * SampleRate);
            if (Cycle >= 1.0)
                Cycle -= 1.0;
            const double Firing = 8.0 * Cycle;
            const int Cylinder = static_cast<int>(Firing);
            const double Within = Firing - Cylinder;
            const double Angle = Tau * Cycle;
            const float Pulse = static_cast<float>(std::sin(Tau * Within) +
                                                   .20 * std::sin(2.0 * Tau * Within));
            const float Bank = ExhaustBank[Cylinder];

            // с ростом оборотов приглушаем звон выхлопа и оставляем низкий рокот
            const float High = std::clamp((RPM - 1500.f) / 4500.f, 0.f, 1.f);
            const float Exhaust = (.146f - .074f * High + .018f * Load) *
                                  (1.f + .19f * Bank) * Pulse;
            const float Crank = (.065f + .043f * High) * static_cast<float>(std::sin(2.0 * Angle + .34));
            const float Body = (.048f + .020f * Load) * static_cast<float>(std::sin(4.0 * Angle - .71));
            const float Air = (.065f + .17f * Load) * (BreathLow - BreathBody) *
                              (1.f + .28f * Pulse);
            const float Sample = Exhaust + Crank + Body + Air;
            Muffler += (.105f + .035f * Load) * (Sample - Muffler);
            Output[I] = static_cast<std::int16_t>(std::clamp(Muffler, -.95f, .95f) * 32767.f);
        }
    }

private:
    double Cycle = 0.0;
    float RPM = 850.f;
    float Load = 0.f;
    float BreathLow = 0.f;
    float BreathBody = 0.f;
    float Wander = 0.f;
    float Muffler = 0.f;
    std::uint32_t Seed = 74213u;
};
