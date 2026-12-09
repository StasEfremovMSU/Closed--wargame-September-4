#pragma once

#include <cmath>
#include <cstdint>

namespace RegimentIdle
{
struct FSample
{
    double Sway = 0.0;
    double Breath = 0.0;
};

inline constexpr double HeightScale(double Breath, double Amplitude)
{
    return 1.0 + Breath * Amplitude;
}

inline constexpr std::uint64_t ProxyTick(std::uint64_t Tick)
{
    constexpr std::uint64_t FramesPerSample = 3;
    return Tick - Tick % FramesPerSample;
}

inline double BreathAt(double Seconds, float Phase)
{
    return std::sin(Seconds * 2.43 + Phase);
}

inline FSample Sample(double Seconds, float Phase, double Weight)
{
    return Weight > 0.0 ? FSample{Weight * std::sin(Seconds * 1.37 + Phase), Weight * BreathAt(Seconds, Phase)}
        : FSample{};
}
}
