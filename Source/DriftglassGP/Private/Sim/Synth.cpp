#include "Synth.h"
#include <algorithm>

namespace dg
{
void Synth::beep(double frequency, double decay)
{
    note = frequency;
    gain = 0.38;
    drop = std::exp(-decay / Rate);
}

void Synth::render(std::span<std::int16_t> samples, const Sound& state)
{
    const double speed = std::min(state.speed / 71.0, 1.28);
    const double target = 47 + speed*95 + std::fmod(speed*5.2,1.0)*56;
    for (auto& sample : samples)
    {
        time += 1.0/Rate;
        const double v = time*Tau;
        double value = std::sin(v*note)*gain;
        gain *= drop;
        noise = noise*1664525u + 1013904223u;
        const double hiss = (noise>>8)/8388608.0 - 1;
        wind += (hiss-wind)*0.085;
        if (state.driving)
        {
            revs += (target-revs)*0.00055;
            phase = std::fmod(phase + Tau*revs/Rate,Tau);
            const double motor = std::sin(phase) + 0.49*std::sin(2*phase) + 0.21*std::sin(4*phase);
            value += motor*(0.104 + 0.092*speed) + wind*(speed*0.39 + (state.boost ? 0.52 : 0));
            if (state.sliding) value += 0.09*hiss + 0.047*std::sin(1030*v + 19*std::sin(8*v));
            if (state.rain) value += hiss*0.037;
        }
        value *= state.effects;
        if (state.menu)
        {
            constexpr double bass[]{73.416,58.27,87.307,65.406};
            constexpr double motif[]{2,3,4,3,4.7568,4,3,2.9966};
            const double beat = time*111/60;
            const double t = std::fmod(beat,1.0);
            const double root = bass[static_cast<int>(beat / 4)%4];
            const double lead = root*motif[static_cast<int>(beat*2)%8];
            const double eighth = std::fmod(t,0.5);
            const double pluck = std::sin(lead*Tau*eighth*60/111)*std::exp(-9*eighth);
            const double kick = std::sin(147*t + 23*(1-std::exp(-16*t)))*std::exp(-9*t);
            value += (0.39*std::sin(root*Tau*t*60/111)*std::exp(-5*t) + 0.25*pluck + 0.21*kick)*state.music;
        }
        sample = static_cast<std::int16_t>(std::clamp(value,-0.98,0.98)*32000.0);
    }
}
}
