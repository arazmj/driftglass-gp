#pragma once

#include "Bytes.h"
#include "Race.h"

namespace dg
{
struct Pose
{
    double distance, lane, yaw;
};

class Ghost
{
public:
    int course = 0, model = 0;
    double best = 0;
    bool improved = false;
    bool update(const Race& race);
    Pose sample(double seconds) const;
    Bytes encode() const;
    bool load(std::span<const std::uint8_t> bytes, const Track& track);

private:
    int lap = 0, ticks = 0;
    std::vector<Pose> reference, current;
};
}
