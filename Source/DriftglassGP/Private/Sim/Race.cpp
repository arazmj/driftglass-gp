#include "Race.h"

#include <algorithm>
#include <numeric>

namespace dg
{
namespace
{
double approach(double value, double goal, double amount)
{
    return value + std::clamp(goal - value, -amount, amount);
}

double power(const Car& c)
{
    return Agility[c.driver.model] * std::min(1.0, c.speed / 12.0) * (1.56 - c.speed * 0.005);
}
}

bool Setup::valid() const
{
    return course >= 0 && course < CourseCount && (laps == 1 || laps == 3 || laps == 5)
        && level >= 0 && level < 3 && weather >= 0 && weather < 3;
}

bool Driver::valid() const
{
    if (model < 0 || model >= Models || paint < 0 || paint >= MaxDrivers ||
        name.empty() || name.size() > 12 || name.find_first_not_of(' ') == std::string::npos)
        return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char c) { return c >= 32 && c < 127; });
}

double Car::visualYaw() const
{
    return angle + steer * (0.045 + std::min(1.0, drift*3.0) * 0.28);
}

Race::Race(Setup options, Mode kind, const std::vector<Driver>& drivers)
    : setup(options), mode(kind), track(options.course)
{
    auto add = [&](const Driver& driver, bool bot) {
        Car car;
        car.driver = driver;
        car.slot = static_cast<int>(cars.size());
        car.bot = bot;
        if (mode != Mode::Trial)
        {
            car.distance = -5.0 - 5.5*car.slot;
            car.offset = (car.slot % 2 == 0) ? -2.6 : 2.6;
        }
        cars.push_back(car);
    };
    const bool field = mode == Mode::Circuit || mode == Mode::Split;
    std::vector<int> paints;
    for (int i = 0; i < MaxDrivers; ++i)
    {
        if (std::none_of(drivers.begin(), drivers.end(), [i](const Driver& d) { return d.paint == i; }))
            paints.push_back(i);
    }
    int next = 0;
    auto rival = [&] {
        constexpr const char* names[] = {"Sol", "Kai", "Nova", "Lou", "Rio", "Ash", "Skye"};
        add({names[next], (next+1) % Models, paints[(next+2) % paints.size()]}, true);
        ++next;
    };
    if (field) for (int i = 0; i < 4; ++i) rival();
    firstHuman = static_cast<int>(cars.size());
    for (const Driver& driver : drivers) add(driver, false);
    if (field) while (cars.size() < MaxDrivers) rival();
}

Race::Race(const Track& route, const Driver& driver, int weather)
    : setup{0,1,1,weather}, mode(Mode::Trial), track(route), cars(1)
{
    cars.front().driver = driver;
}

std::vector<int> Race::standings() const
{
    std::vector<int> order(cars.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int i, int j) {
        const Car& a = cars[i];
        const Car& b = cars[j];
        if (a.retired != b.retired) return b.retired;
        if (a.finish && b.finish) return a.finish < b.finish;
        if (a.finish || b.finish) return a.finish > 0;
        return a.distance > b.distance;
    });
    return order;
}

void Race::step()
{
    if (complete) return;
    if (intro > 0)
    {
        intro = std::max(0.0, intro - Step);
        return;
    }
    clock = static_cast<double>(++tick) * Step - Countdown;
    if (clock <= 0) return;
    int remaining = 0;
    for (Car& car : cars)
    {
        if (car.running())
        {
            if (car.bot) car.input = autopilot(car);
            drive(car);
            if (!car.bot)
            {
                if (car.running()) ++remaining;
                else if (grace < 0) grace = Grace;
            }
        }
        else if (!car.retired)
        {
            car.speed = approach(car.speed, 0, Step*20);
            car.angle = approach(car.angle, 0, Step);
            car.distance += car.speed * Step;
            car.boosting = false;
            car.drift = car.steer = 0;
        }
    }
    contacts();
    if (grace >= 0) grace = std::max(0.0, grace - Step);
    complete = remaining == 0 || grace == 0;
}

void Race::drive(Car& c)
{
    Controls cmd = c.input;
    if (cmd.recover && c.recovery <= 0)
    {
        c.recoveryLane = c.offset;
        c.recoveryYaw = c.visualYaw();
        c.steer = c.turbo = c.drift = 0;
        c.speed = std::min(c.speed, 15.0);
        c.recovery = 2.0;
    }
    const bool centering = c.recovery > 1.4;
    if (centering) cmd = {0,std::min(0.0,cmd.throttle)};
    c.input.recover = false;
    c.steer = approach(c.steer, cmd.steering, Step*(c.bot ? 6.5 : 4.7));
    c.braking = cmd.throttle < -0.1;
    c.drafting = false;
    for (const auto& other : cars)
    {
        if (other.slot == c.slot || !other.running()) continue;
        const double gap = track.wrap(other.distance - c.distance);
        if (gap > 4.6 && gap < 21 && std::abs(c.offset - other.offset) < 1.85 && c.speed > 24)
        {
            c.drafting = true;
            break;
        }
    }
    for (double* timer : {&c.flash, &c.impact, &c.recovery, &c.turbo})
        *timer = std::max(0.0, *timer - Step);
    const bool sliding = cmd.drift && std::abs(c.steer) > 0.26 && c.speed > 17;
    if (sliding) c.drift += Step;
    else
    {
        if (c.drift >= 0.48)
            c.turbo = std::max(c.turbo, std::min(1.3, 0.28 + c.drift * 0.37));
        c.drift = 0;
    }
    const bool spending = cmd.boost && c.boost > 0 && !sliding && !c.braking;
    c.boosting = (spending || c.turbo > 0) && !c.braking;
    if (spending) c.boost = std::max(0.0, c.boost - Step*0.32);
    else if (!cmd.boost || sliding)
        c.boost = std::min(1.0, c.boost + Step*((sliding ? 0.34 : 0.015) + (c.drafting ? 0.11 : 0.0)));

    const bool street = track.open();
    const double edge = street ? std::max(1.4,track.width(c.distance)-1.28) : RoadWidth+0.88;
    double top = TopSpeed[c.driver.model] * (street ? 0.61 : 1.0);
    double accel = cmd.throttle * (17 - c.speed / top * 13.5) * Agility[c.driver.model] - 2;
    if (street) accel *= 0.72;
    if (c.braking) accel = 31 * cmd.throttle;
    else if (c.boosting) { accel = street ? 15 : 26; top += street ? 11 : 22; }
    else if (sliding) accel -= 8;
    if (c.drafting) { top += 3.5; accel += 3; }
    if (std::abs(c.offset) > (street ? edge-0.15 : RoadWidth-0.2)) accel -= 16;
    if (c.speed > top) accel = std::min(accel, -12.0);
    c.speed = std::max(0.0, c.speed + Step * accel);

    // Integrate the heading relative to the road, not a world-space steering axis.
    const double curve = track.bend(c.distance);
    if (street && std::abs(curve)>0.055 && !centering)
    {
        // A mapped 90-degree corner needs deliberate steering. Missing
        // the turn scrubs speed instead of rotating a full-speed car for free.
        const double into = std::copysign(1.,curve)*c.steer;
        const double limit = std::sqrt(19/std::abs(curve));
        if (into<0.12) c.speed=std::max(0.,c.speed-72*Step);
        else if (c.speed>limit) c.speed=std::max(limit,c.speed-42*Step);
    }
    const double yaw = c.steer * power(c) * (sliding ? 1.36 : 1.0) * (street ? 1.25 : 1.0);
    if (centering)
    {
        const double t = std::clamp((c.recovery-1.4)/0.6,0.0,1.0);
        const double easing = t*t*(3-2*t);
        c.angle = c.recoveryYaw*easing;
        c.offset = c.recoveryLane*easing;
    }
    else
    {
        c.angle += Step * (yaw - curve * c.speed * (street ? 0.57 : 0.78) - (sliding ? 3.15 : 4.9)*c.angle);
        c.angle = std::clamp(c.angle, -0.61, 0.61);
        c.offset += c.speed * std::sin(c.angle) * Step;
    }
    if (std::abs(c.offset) >= edge)
    {
        c.offset = std::copysign(edge-0.12, c.offset);
        if (c.impact <= 0)
        {
            c.speed *= street ? 0.51 : 0.72;
            c.impact = 0.48;
        }
        c.angle = -std::copysign(0.15, c.offset);
        c.turbo = 0;
    }
    const double old = c.distance;
    c.distance += c.speed * std::cos(c.angle) * Step / std::clamp(1 - curve*c.offset, 0.74, 1.3);
    if (street)
    {
        if (c.distance >= track.length)
        {
            c.finish = clock - Step*(c.distance-track.length)/(c.distance-old);
            c.distance = track.length;
            c.boosting = false;
            c.speed = 0;
        }
        return;
    }
    if (c.distance >= track.pad(c.nextPad))
    {
        if (std::abs(c.offset - track.padLane(c.nextPad)) < 2.25)
        {
            c.turbo = 0.85;
            c.flash = 1;
            c.boost = std::min(1.0, c.boost + 0.27);
        }
        ++c.nextPad;
    }
    const double gate = c.nextGate * track.length / Sectors;
    if (c.distance >= gate)
    {
        if (c.nextGate++ % Sectors == 0)
        {
            const double crossing = clock - Step * (c.distance - gate) / (c.distance - old);
            c.lastLap = crossing - c.lapStart;
            c.lapStart = crossing;
            if (c.best == 0 || c.lastLap < c.best) c.best = c.lastLap;
            if (c.lapsDone() == setup.laps) c.finish = crossing;
        }
    }
}

void Race::contacts()
{
    const double half = track.length * 0.5;
    for (Car& a : cars)
    {
        if (!a.running() || a.recovery > 1.4) continue;
        for (Car& b : cars)
        {
            if (b.slot <= a.slot || !b.running() || b.recovery > 1.4) continue;
            const double gap = track.wrap(a.distance - b.distance + half) - half;
            const double overlap = 2.19 - std::abs(a.offset - b.offset);
            if (std::abs(gap) >= 4.52 || overlap <= 0) continue;
            Car& lead = gap >= 0 ? a : b;
            Car& tail = gap >= 0 ? b : a;
            if (std::abs(gap) > 3.3 && tail.speed > lead.speed)
            {
                const double transfer = std::min(7.0, (tail.speed - lead.speed)*0.32);
                tail.speed = std::max(0.0, lead.speed - 1.2);
                lead.speed += transfer;
            }
            const double push = std::min(0.15, overlap*0.51) * (a.offset > b.offset ? 1 : -1);
            a.offset = std::clamp(a.offset + push, -9.84, 9.84);
            b.offset = std::clamp(b.offset - push, -9.84, 9.84);
        }
    }
}

Controls Race::autopilot(const Car& c) const
{
    const double curve = track.bend(c.distance + 4 + c.speed*0.18);
    double worst = 0.001;
    for (double ahead : {12.0, 30.0, 57.0, 80.0})
        worst = std::max(worst, std::abs(track.bend(c.distance + ahead)));
    double lane = ((c.slot*5)%7 - 3)*1.45 + std::sin(c.distance*0.023 + c.slot*3.7)*1.2;
    for (const auto& other : cars)
    {
        const double gap = track.wrap(other.distance - c.distance);
        if (other.slot != c.slot && other.running() && gap > 0 && gap < 19 && std::abs(other.offset - lane) < 2.8)
            lane = other.offset + (other.offset < 0 ? 3.7 : -3.7);
    }
    lane = std::clamp(lane, -6.7, 6.7);
    const double heading = std::clamp((lane - c.offset)/(c.speed*0.44 + 4), -0.32, 0.32);
    const double torque = 4.9*heading + 1.8*(heading - c.angle) + curve*c.speed*0.78;
    const double steering = std::clamp(torque / std::max(0.1, power(c)), -1.0, 1.0);
    const double pace = std::array{0.71, 0.865, 1.0}[setup.level] - 0.012*(c.slot % 4);
    const double target = std::min(TopSpeed[c.driver.model], std::sqrt(66.0/worst)) * pace;
    const bool boost = setup.level > 0 && worst < 0.006 && c.boost > 0.25 && c.speed > 32;
    return {steering, boost ? 1.0 : std::clamp((target - c.speed + 0.8)*0.4, -1.0, 1.0), false, boost};
}
}
