#pragma once

#include "Race.h"
#include <span>

namespace dg
{
struct Sound
{
    double effects = 0.7, music = 0.4, speed = 0;
    bool driving = false, sliding = false, boost = false, rain = false, menu = false;
};

class Synth
{
public:
    static constexpr int Rate = 24000;
    void beep(double frequency, double decay);
    void render(std::span<std::int16_t> samples, const Sound& state);
private:
    double revs = 44, phase = 0, wind = 0, time = 0, note = 0, gain = 0, drop = 0;
    std::uint32_t noise = 51;
};
}
