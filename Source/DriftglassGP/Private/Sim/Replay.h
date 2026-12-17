#pragma once

#include "Race.h"
#include <deque>

namespace dg
{
// Immutable playback, capped at the last three minutes. Clients record received
// host ticks, not render frames, so slow hardware and lost snapshots don't stretch time.
class Replay
{
public:
    void record(const Race& race);
    double duration() const;
    void sample(double seconds, std::vector<Car>& out) const;

private:
    struct Sample
    {
        std::uint32_t tick;
        std::vector<Car> cars;
    };
    std::deque<Sample> samples;
};
}
