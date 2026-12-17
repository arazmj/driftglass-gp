#include "Lan.h"

#include <algorithm>
#include <cctype>

namespace dg
{
namespace
{
constexpr std::uint32_t Protocol = 0x01554744; // DGU, version 1
constexpr int Deadline = 12 * 60;
enum Type { Join = 1, Input, State, Leave, Closed, Refused };

Writer packet(Type type, std::uint32_t host, std::uint32_t driver, std::uint32_t seq, std::uint32_t round)
{
    Writer out;
    out.word(Protocol);
    out.byte(type);
    for (auto field : {host, driver, seq, round}) out.word(field);
    return out;
}

void writeDriver(Writer& out, const Driver& driver)
{
    out.byte(driver.model);
    out.byte(driver.paint);
    out.byte(static_cast<int>(driver.name.size()));
    for (char c : driver.name) out.byte(c);
}

Driver readDriver(Reader& in)
{
    Driver driver;
    driver.model = in.byte();
    driver.paint = in.byte();
    driver.name.clear();
    const int length = in.byte();
    for (int i = 0; i < length; ++i) driver.name.push_back(static_cast<char>(in.byte()));
    if (!driver.valid()) in.valid = false;
    return driver;
}

void writeCar(Writer& out, const Car& c)
{
    for (double v : {c.distance, c.offset, c.speed, c.angle, c.steer, c.boost, c.drift,
                     c.turbo, c.flash, c.impact, c.recovery, c.lapStart, c.lastLap, c.best, c.finish})
        out.number(v);
    out.byte(c.nextGate);
    out.byte(c.nextPad);
    out.byte(c.braking | (c.boosting << 1) | (c.drafting << 2) | (c.retired << 3));
}

void readCar(Reader& in, Car& c, int laps)
{
    c.distance = in.number(-64, 16000);
    c.offset = in.number(-10, 10);
    c.speed = in.number(0, 160);
    c.angle = in.number(-1, 1);
    c.steer = in.number(-1, 1);
    c.boost = in.number(0, 1);
    c.drift = in.number(0, 86400);
    c.turbo = in.number(0, 2);
    c.flash = in.number(0, 1);
    c.impact = in.number(0, 1);
    c.recovery = in.number(0, 2);
    c.lapStart = in.number(0, 86400);
    c.lastLap = in.number(0, 86400);
    c.best = in.number(0, 86400);
    c.finish = in.number(0, 86400);
    c.nextGate = in.byte();
    c.nextPad = in.byte();
    if (c.nextGate == 0 || c.nextGate > Sectors*laps + 1 || c.nextPad > Sectors*laps) in.valid = false;
    const int flags = in.byte();
    c.braking = (flags & 1) != 0;
    c.boosting = (flags & 2) != 0;
    c.drafting = (flags & 4) != 0;
    c.retired = (flags & 8) != 0;
}

std::string lower(std::string name)
{
    for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return name;
}
}

void Lan::host(const Driver& driver, Setup options, std::uint32_t id)
{
    *this = Lan{};
    phase = Phase::Lobby;
    hosting = true;
    hostId = id;
    setup = options;
    roster.push_back(driver);
    peers.push_back({});
}

void Lan::join(const Driver& driver, Address server, std::uint32_t id)
{
    *this = Lan{};
    hostAddress = server;
    localId = id;
    identity = driver;
    phase = Phase::Connecting;
}

bool Lan::start()
{
    if (!hosting || phase != Phase::Lobby || roster.size() < 2 || !setup.valid()) return false;
    ++round;
    phase = Phase::Staging;
    loading = 0;
    for (auto& peer : peers) peer.ready = false;
    race.emplace(setup, Mode::Lan, roster);
    race->intro = IntroDuration;
    return true;
}

void Lan::lobby()
{
    if (!hosting) return;
    phase = Phase::Lobby;
    race.reset();
    for (int i = static_cast<int>(peers.size()) - 1; i > 0; --i)
        if (peers[i].gone) retire(i);
}

void Lan::retire(int index)
{
    if (race)
    {
        peers[index].gone = true;
        if (race->cars[index].running()) race->cars[index].retired = true;
    }
    else
    {
        peers.erase(peers.begin() + index);
        roster.erase(roster.begin() + index);
    }
}

void Lan::close(const char* reason)
{
    phase = Phase::Offline;
    race.reset();
    message = reason;
    hosting = false;
}

void Lan::leave()
{
    if (phase == Phase::Offline) return;
    for (int repeat = 0; repeat < 3; ++repeat)
    {
        if (!hosting)
            outgoing.push_back({hostAddress, packet(Leave, hostId, localId, ++sequence, round).bytes});
        else for (std::size_t i = 1; i < peers.size(); ++i)
        {
            if (!peers[i].gone)
                outgoing.push_back({peers[i].address, packet(Closed, hostId, peers[i].id, ++sequence, round).bytes});
        }
    }
    close("");
}

void Lan::broadcast()
{
    // Every update is self-contained. A dropped lobby, start or finish is repaired
    // by the next snapshot without requiring reliable delivery or a resend queue.
    for (std::size_t i = 1; i < peers.size(); ++i)
    {
        if (peers[i].gone) continue;
        Writer out = packet(State, hostId, peers[i].id, sequence, round);
        out.byte(static_cast<int>(phase));
        out.byte(setup.course);
        out.byte(setup.laps);
        out.byte(setup.level);
        out.byte(setup.weather);
        out.byte(static_cast<int>(roster.size()));
        out.byte(static_cast<int>(i));
        for (const auto& d : roster) writeDriver(out, d);
        if (race)
        {
            out.word(race->tick);
            out.number(race->intro);
            out.number(race->grace);
            for (const auto& c : race->cars) writeCar(out, c);
        }
        outgoing.push_back({peers[i].address, std::move(out.bytes)});
    }
}

void Lan::step(Controls input)
{
    if (phase == Phase::Offline) return;
    ++sequence;
    if (!hosting)
    {
        if (++silent > Deadline)
        {
            close("No reply. Check LAN permission and the host IP, then retry.");
            return;
        }
        if (phase == Phase::Connecting)
        {
            if (sequence % 18 == 1)
            {
                Writer out = packet(Join, 0, localId, sequence, 0);
                writeDriver(out, identity);
                outgoing.push_back({hostAddress, std::move(out.bytes)});
            }
        }
        else
        {
            if (input.recover) ++recovery;
            if (sequence % 2 == 0)
            {
                Writer out = packet(Input, hostId, localId, sequence, round);
                out.number(input.steering);
                out.number(input.throttle);
                out.byte(input.drift | (input.boost << 1));
                out.word(recovery);
                outgoing.push_back({hostAddress, std::move(out.bytes)});
            }
        }
        return;
    }
    int live = 0, ready = 0;
    for (int i = static_cast<int>(peers.size()) - 1; i > 0; --i)
    {
        Peer& peer = peers[i];
        if (peer.gone) continue;
        if (++peer.quiet > Deadline)
        {
            retire(i);
            continue;
        }
        ++live;
        if (peer.ready) ++ready;
        if (race && peer.quiet > 27) race->cars[i].input = {0, -0.5};
    }
    if (phase == Phase::Staging)
    {
        if (live == 0 || ++loading > Deadline)
        {
            message = "A driver could not load. Check the grid and retry.";
            lobby();
        }
        else if (live == ready) phase = Phase::Racing;
    }
    if (phase == Phase::Racing)
    {
        race->cars[0].input = input;
        race->step();
        if (race->complete) phase = Phase::Results;
    }
    if (sequence % (phase == Phase::Lobby ? 9 : 3) == 0) broadcast();
}

void Lan::receive(Address from, std::span<const std::uint8_t> payload)
{
    if (phase == Phase::Offline || payload.size() > MaxPacket) return;
    Reader in{payload};
    if (in.word() != Protocol) return;
    const int type = in.byte();
    const auto session = in.word(), driver = in.word(), serial = in.word(), game = in.word();
    if (!in.valid || !driver || !serial) return;
    if (hosting)
    {
        if (session == hostId || (type == Join && !session))
            readClient(from, type, driver, serial, game, in);
        return;
    }
    if (from != hostAddress || driver != localId || !session || (hostId && hostId != session) ||
        serial <= latest) return;
    if (type == Closed && in.done()) close("Host disconnected. Join again when ready.");
    if (type == Refused && in.done() && phase == Phase::Connecting) close("Lobby full or race in progress.");
    if (type != State) return;
    readState(in, game);
    if (in.done())
    {
        silent = 0;
        hostId = session;
        latest = serial;
    }
}

void Lan::readClient(Address from, int type, std::uint32_t sender, std::uint32_t number,
                     std::uint32_t game, Reader& in)
{
    if (type == Join)
    {
        auto driver = readDriver(in);
        if (!in.done()) return;
        for (const auto& p : peers)
            if (p.address == from && !p.gone && p.id == sender) return;
        if (phase != Phase::Lobby || roster.size() >= MaxDrivers)
        {
            outgoing.push_back({from, packet(Refused, hostId, sender, sequence + 1, round).bytes});
            return;
        }
        const auto prefix = driver.name.substr(0, 10);
        int suffix = 2;
        while (std::any_of(roster.begin(), roster.end(), [&](const Driver& d) { return lower(d.name) == lower(driver.name); }))
            driver.name = prefix + " " + std::to_string(suffix++);
        while (std::any_of(roster.begin(), roster.end(), [&](const Driver& d) { return d.paint == driver.paint; }))
            driver.paint = (driver.paint + 1) % MaxDrivers;
        roster.push_back(driver);
        peers.push_back({from, sender, number});
        return;
    }
    for (std::size_t i = 1; i < peers.size(); ++i)
    {
        Peer& peer = peers[i];
        if (peer.address != from || peer.id != sender || peer.gone || number <= peer.lastInput) continue;
        if (type == Leave && in.done()) { retire(static_cast<int>(i)); return; }
        if (type != Input || game != round) return;
        Controls input;
        input.steering = in.number(-1, 1);
        input.throttle = in.number(-1, 1);
        const int flags = in.byte();
        const auto reset = in.word();
        if (!in.done() || flags > 3) return;
        input.drift = (flags & 1) != 0;
        input.boost = (flags & 2) != 0;
        peer.lastInput = number;
        peer.quiet = 0;
        peer.ready = true;
        if (race)
        {
            auto& current = race->cars[i].input;
            input.recover = reset != peer.recovery || current.recover;
            current = input;
        }
        peer.recovery = reset;
        return;
    }
}

void Lan::readState(Reader& in, std::uint32_t game)
{
    const auto incoming = static_cast<Phase>(in.byte());
    const Setup options{in.byte(), in.byte(), in.byte(), in.byte()};
    const int count = in.byte(), local = in.byte();
    if (!options.valid() || count < 2 || count > MaxDrivers || local <= 0 || local >= count ||
        incoming < Phase::Lobby || incoming > Phase::Results || game < round)
    {
        in.valid = false;
        return;
    }
    std::vector<Driver> names;
    for (int i = 0; i < count; ++i) names.push_back(readDriver(in));
    if (!in.valid) return;
    if (incoming == Phase::Lobby)
    {
        if (!in.done()) return;
        race.reset();
    }
    else
    {
        const auto tick = in.word();
        const double intro = in.number(0, IntroDuration);
        const double grace = in.number(-1, Grace);
        std::vector<Car> cars(count);
        for (int i = 0; i < count; ++i)
        {
            cars[i].slot = i;
            cars[i].driver = names[i];
            readCar(in, cars[i], options.laps);
        }
        if (!in.done()) return;
        if (!race || game != round) race.emplace(options, Mode::Lan, names);
        else if (race->track.id != options.course || race->setup.laps != options.laps ||
                 race->cars.size() != cars.size() || tick < race->tick || seat != local)
        {
            in.valid = false;
            return;
        }
        race->cars = std::move(cars);
        race->clock = tick * Step - Countdown;
        race->intro = intro;
        race->tick = tick;
        race->grace = grace;
        race->complete = incoming == Phase::Results;
    }
    roster = std::move(names);
    round = game;
    setup = options;
    seat = local;
    phase = incoming;
}
}
