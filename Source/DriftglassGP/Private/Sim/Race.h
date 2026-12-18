#pragma once

#include "Track.h"
#include <string>

namespace dg
{
constexpr int MaxDrivers = 8;
constexpr int Models = 3;
constexpr double Step = 1.0 / 60.0;
constexpr double Countdown = 3.35;
constexpr double IntroDuration = 6.0;
constexpr double Grace = 30.0;
constexpr const char* WeatherNames[] = {"Clear", "Rain", "Mist"};
constexpr const char* ModelNames[] = {"Vela", "Kestrel", "Pulse"};
constexpr const char* PaintNames[] = {"Volt", "Flare", "Glacier", "Iris", "Mango", "Pearl", "Guava", "Cobalt"};
constexpr const char* Levels[] = {"Cruise", "Sport", "Pro"};
constexpr double TopSpeed[] = {71.0, 75.0, 68.5};
constexpr double Agility[] = {1.0, 0.89, 1.13};

enum class Mode { Circuit, Trial, Split, Lan };

struct Setup
{
    int course = 0, laps = 3, level = 1, weather = 0;
    bool valid() const;
};

struct Driver
{
    std::string name = "Racer";
    int model = 0, paint = 0;
    bool valid() const;
};

struct Controls
{
    double steering = 0, throttle = 0;
    bool drift = false, boost = false, recover = false;
};

struct Car
{
    Driver driver;
    int slot = 0;
    bool bot = false, retired = false;
    double distance = 0, offset = 0, speed = 0, angle = 0, steer = 0;
    double boost = 0.5, drift = 0, turbo = 0, flash = 0, impact = 0, recovery = 0;
    double recoveryLane = 0, recoveryYaw = 0;
    bool braking = false, boosting = false, drafting = false;
    int nextGate = 1, nextPad = 0;
    double lapStart = 0, lastLap = 0, best = 0, finish = 0;
    Controls input;
    int lapsDone() const { return (nextGate - 1) / Sectors; }
    bool running() const { return !retired && finish == 0; }
    double visualYaw() const;
};

class Race
{
public:
    Race(Setup setup, Mode mode, const std::vector<Driver>& drivers);
    Race(const Track& route, const Driver& driver, int weather);
    Setup setup;
    Mode mode;
    Track track;
    std::vector<Car> cars;
    int firstHuman = 0;
    std::uint32_t tick = 0;
    double clock = -Countdown, grace = -1;
    double intro = 0;
    bool complete = false;

    void step();
    Controls autopilot(const Car& car) const;
    std::vector<int> standings() const;

private:
    void drive(Car& car);
    void contacts();
};
}
