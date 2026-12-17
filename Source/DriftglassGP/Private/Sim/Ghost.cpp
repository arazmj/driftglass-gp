#include "Ghost.h"

#include <algorithm>

namespace dg
{
constexpr std::uint32_t GhostFormat = 0x01474744; // DGG, version 1
constexpr int GhostRate = 20;
constexpr int MaxSeconds = 3600;

bool Ghost::update(const Race& race)
{
    if (race.mode != Mode::Trial || race.clock <= 0) return false;
    const auto& car = race.cars.front();
    bool changed = false;
    if (lap != car.lapsDone())
    {
        if (!current.empty() && car.lastLap <= MaxSeconds && (best == 0 || car.lastLap < best))
        {
            current.push_back({race.track.length, car.offset, car.visualYaw()});
            reference.swap(current);
            best = car.lastLap;
            model = car.driver.model;
            course = race.track.id;
            changed = improved = true;
        }
        lap = car.lapsDone();
        ticks = 0;
        current.clear();
    }
    if (ticks % 3 == 0 && ticks < 60*MaxSeconds)
        current.push_back({car.distance - lap*race.track.length, car.offset, car.visualYaw()});
    ++ticks;
    return changed;
}

Pose Ghost::sample(double seconds) const
{
    if (reference.size() < 2) return {};
    const double t = std::clamp(seconds, 0.0, best)*GhostRate;
    const std::size_t i = std::min(static_cast<std::size_t>(t), reference.size() - 2);
    const auto& a = reference[i];
    const auto& b = reference[i+1];
    const double f = std::clamp(t - static_cast<double>(i), 0.0, 1.0);
    return {a.distance + (b.distance - a.distance)*f, a.lane + (b.lane - a.lane)*f, a.yaw + (b.yaw - a.yaw)*f};
}

Bytes Ghost::encode() const
{
    Writer out;
    out.word(GhostFormat);
    out.byte(course);
    out.byte(model);
    out.number(best);
    for (const auto& pose : reference)
    {
        out.number(pose.distance);
        out.number(pose.lane);
        out.number(pose.yaw);
    }
    return out.bytes;
}

bool Ghost::load(std::span<const std::uint8_t> data, const Track& track)
{
    Reader in{data};
    if (in.word() != GhostFormat || in.byte() != track.id) return false;
    Ghost decoded;
    decoded.course = track.id;
    decoded.model = in.byte();
    decoded.best = in.number(1, MaxSeconds);
    const auto count = in.bytes.size() / 12;
    if (!in.valid || decoded.model >= Models || count < 2 || count > MaxSeconds*GhostRate + 1 ||
        std::abs(static_cast<double>(count) - decoded.best * GhostRate) > 3.0) return false;
    for (std::size_t i = 0; i < count; ++i)
    {
        const Pose pose{in.number(0, track.length + 0.01), in.number(-10, 10), in.number(-1, 1)};
        if (!in.valid || (i && pose.distance < decoded.reference.back().distance)) return false;
        decoded.reference.push_back(pose);
    }
    if (!in.done() || std::abs(decoded.reference.back().distance - track.length) > 0.01) return false;
    *this = std::move(decoded);
    return true;
}
}
