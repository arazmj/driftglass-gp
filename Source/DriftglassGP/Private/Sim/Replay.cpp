#include "Replay.h"

#include <algorithm>

namespace dg
{
void Replay::record(const Race& race)
{
    if (race.clock < 0) return;
    if (!samples.empty() && (race.tick <= samples.back().tick ||
        (!race.complete && race.tick - samples.back().tick < 3))) return;
    samples.push_back({race.tick, race.cars});
    while (race.tick - samples.front().tick > 180*60) samples.pop_front();
}

double Replay::duration() const
{
    return samples.size() < 2 ? 0 : (samples.back().tick - samples.front().tick)*Step;
}

void Replay::sample(double seconds, std::vector<Car>& out) const
{
    if (samples.empty()) { out.clear(); return; }
    const double tick = samples.front().tick + std::clamp(seconds,0.0,duration()) / Step;
    const auto next = std::lower_bound(samples.begin(), samples.end(), tick,
        [](const Sample& s, double t) { return s.tick < t; });
    if (next == samples.end()) { out = samples.back().cars; return; }
    out = next->cars;
    if (next == samples.begin()) return;
    const Sample& prev = *(next-1);
    const double t = (tick-prev.tick)/(next->tick-prev.tick);
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        const Car& a = prev.cars[i];
        Car& b = out[i];
        for (auto member : {&Car::distance, &Car::speed, &Car::offset, &Car::angle, &Car::steer, &Car::drift})
            b.*member = a.*member + (b.*member - a.*member) * t;
    }
}
}
