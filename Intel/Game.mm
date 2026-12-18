#include "Game.h"

#include <algorithm>
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdexcept>
#include <sys/socket.h>
#include <unistd.h>

namespace gp
{
NSString* resource(const std::string& file)
{
    return [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@(file.c_str())];
}

Assets::Assets()
{
    auto read = [](dg::Model& model, std::string name, bool car) {
        NSData* data = [NSData dataWithContentsOfFile:resource("Models/" + name + ".obj")];
        if (!data.length) throw std::runtime_error("Missing model: " + name);
        std::string error;
        if (!model.load({static_cast<const char*>(data.bytes), data.length}, car, error))
            throw std::runtime_error(name + ": " + error);
    };
    for (int i = 0; i < dg::Models; ++i) read(cars[i], dg::ModelNames[i], true);
    for (int i = 0; i < 4; ++i) read(props[i], dg::Props[i], false);
}

std::string timecode(double t)
{
    if (t < 0) return "--:--.---";
    int ms = static_cast<int>(std::round(t * 1000));
    char text[32];
    snprintf(text, sizeof text, "%d:%02d.%03d", ms / 60000, ms / 1000 % 60, ms % 1000);
    return text;
}

const char* caption(Button action)
{
    static constexpr const char* labels[] = {
        "Circuit race", "Time trial", "Split screen", "LAN multiplayer", "Garage", "Settings", "Controls", "Quit game",
        "Start race", "Circuit", "Laps", "Rivals", "Weather", "Car", "Paint", "P2 car", "P2 paint", "Callsign",
        "Music", "Sound FX", "Auto throttle", "Camera", "Motion FX", "3D detail", "Fullscreen",
        "Host a race", "Join by IP", "Host IP", "Start race", "Leave session", "Resume", "Race again",
        "Back to lobby", "Watch replay", "Race setup", "Main menu", "Back"
    };
    static_assert(std::size(labels) == static_cast<int>(Button::Back) + 1);
    return labels[static_cast<int>(action)];
}

static int cycle(int value, int size, int delta)
{
    return (value + size + delta) % size;
}

Game::Game(NSURL* directory) : profile(directory)
{
    if (profile)
    {
        config(false);
        for (int i = 0; i < dg::CourseCount; ++i)
        {
            dg::Ghost saved;
            if (readGhost(saved, dg::Track(i))) records[i] = saved.best;
        }
    }
    open(Page::Home);
}

Game::~Game() { disconnect(); }

void Game::notify(std::string text)
{
    notice = std::move(text);
    noticeTime = 4.5;
}

void Game::config(bool write)
{
    if (!profile) return;
    NSURL* file = [profile URLByAppendingPathComponent:@"Driver.plist"];
    if (write)
    {
        NSDictionary* values = @{@"name": @(driver[0].name.c_str()), @"model": @(driver[0].model),
            @"paint": @(driver[0].paint), @"model2": @(driver[1].model), @"paint2": @(driver[1].paint),
            @"camera": @(camera[0]), @"camera2": @(camera[1]), @"music": @(music), @"effects": @(effects),
            @"automatic": @(automatic), @"motion": @(motion), @"detail": @(detail)};
        if (![values writeToURL:file error:nil]) notify("Could not save your driver settings.");
        return;
    }
    if (![NSFileManager.defaultManager fileExistsAtPath:file.path]) return;
    NSDictionary* values = [NSDictionary dictionaryWithContentsOfURL:file error:nil];
    if (!values) { notify("Driver settings unreadable. Using defaults."); return; }
    auto option = [&](NSString* name, int initial, int max) {
        id value = values[name];
        return [value isKindOfClass:NSNumber.class] ? std::clamp([value intValue], 0, max) : initial;
    };
    if ([values[@"name"] isKindOfClass:NSString.class])
    {
        driver[0].name = [values[@"name"] UTF8String];
        if (!driver[0].valid()) driver[0].name = "Racer";
    }
    driver[0].model = option(@"model", 0, 2);
    driver[1].model = option(@"model2", 1, 2);
    driver[0].paint = option(@"paint", 0, 7);
    driver[1].paint = option(@"paint2", 1, 7);
    camera[0] = option(@"camera", 0, 2);
    camera[1] = option(@"camera2", 0, 2);
    music = option(@"music", music, 10);
    effects = option(@"effects", effects, 10);
    automatic = option(@"automatic", 0, 1);
    motion = option(@"motion", 1, 1);
    detail = option(@"detail", 0, 2);
}

NSURL* Game::recordFile(int course) const
{
    return [profile URLByAppendingPathComponent:[NSString stringWithFormat:@"Trial-%d.dgg", course]];
}

bool Game::readGhost(dg::Ghost& record, const dg::Track& course)
{
    NSURL* file = recordFile(course.id);
    if (!profile || ![NSFileManager.defaultManager fileExistsAtPath:file.path]) return false;
    NSData* data = [NSData dataWithContentsOfURL:file options:NSDataReadingMappedIfSafe error:nil];
    if (data.length && data.length < 1000000 &&
        record.load({static_cast<const uint8_t*>(data.bytes), data.length}, course)) return true;
    notify("A time-trial record is unreadable.");
    return false;
}

const dg::Race* Game::race() const
{
    if (lan.race) return &*lan.race;
    return local ? &*local : nullptr;
}

const dg::Track& Game::track() const { return race() ? race()->track : preview; }
int Game::seat(int player) const { return lan.race ? lan.seat : local->firstHuman + player; }
bool Game::split() const { return mode == dg::Mode::Split && local && (page == Page::Race || page == Page::Pause); }

const dg::Driver& Game::previewDriver() const
{
    return driver[page == Page::Setup && (rows[cursor] == Button::Car2 || rows[cursor] == Button::Paint2)];
}

void Game::open(Page next, int focus)
{
    using B = Button;
    page = next;
    pageTime = 0;
    edit = B::Back;
    rows.clear();
    switch (next)
    {
        case Page::Home:
            rows = {B::Circuit, B::Trial, B::Split, B::Network, B::Garage, B::Settings, B::Guide, B::Quit};
            break;
        case Page::Setup:
            rows = {B::Start, B::Course, B::Laps, B::Weather};
            if (mode != dg::Mode::Trial) rows.push_back(B::Level);
            if (mode == dg::Mode::Split) rows.insert(rows.end(), {B::Car2, B::Paint2});
            rows.push_back(B::Back);
            break;
        case Page::Garage: rows = {B::Car, B::Paint, B::Name, B::Back}; break;
        case Page::Settings:
            rows = {B::Music, B::Sound, B::Automatic, B::Camera, B::Motion, B::Detail, B::Fullscreen, B::Back};
            break;
        case Page::Guide: rows = {B::Back}; break;
        case Page::Network: rows = {B::Host, B::Join, B::IP, B::Name, B::Back}; break;
        case Page::Connecting: rows = {B::Leave}; break;
        case Page::Lobby:
            if (lan.hosting) rows = {B::Launch, B::Course, B::Laps, B::Weather};
            rows.push_back(B::Leave);
            break;
        case Page::Pause:
            rows.push_back(B::Resume);
            if (local) rows.push_back(B::Restart);
            rows.push_back(local ? B::Home : B::Leave);
            break;
        case Page::Results:
            if (tape.duration() > 0) rows.push_back(B::Watch);
            if (lan.hosting) rows.push_back(B::Rematch);
            if (local) rows.insert(rows.end(), {B::Restart, B::Change});
            rows.push_back(local ? B::Home : B::Leave);
            break;
        case Page::Replay:
        case Page::Race: break;
    }
    cursor = std::clamp(focus, 0, std::max(0, static_cast<int>(rows.size()) - 1));
    if (!driving() && page != Page::Pause && page != Page::Results)
    {
        local.reset();
        tape = {};
        if (preview.id != options.course) preview = dg::Track(options.course);
    }
}

std::string Game::value(Button action) const
{
    if (editing() && action == edit) return buffer + "|";
    using B = Button;
    switch (action)
    {
        case B::Course: return dg::CourseNames[options.course];
        case B::Laps: return std::to_string(options.laps);
        case B::Weather: return dg::WeatherNames[options.weather];
        case B::Level: return dg::Levels[options.level];
        case B::Car: case B::Car2: return dg::ModelNames[driver[action == B::Car2].model];
        case B::Paint: case B::Paint2: return dg::PaintNames[driver[action == B::Paint2].paint];
        case B::Name: return driver[0].name;
        case B::IP: return address.empty() ? "Set IPv4" : address;
        case B::Music: return std::to_string(music * 10) + "%";
        case B::Sound: return std::to_string(effects * 10) + "%";
        case B::Camera: return std::array{"Chase", "High", "Bonnet"}[camera[0]];
        case B::Motion: return motion ? "Full" : "Reduced";
        case B::Detail: return std::array{"Auto", "Native", "Fast"}[detail];
        case B::Automatic: return automatic ? "On" : "Off";
        case B::Fullscreen: return fullscreen ? "On" : "Off";
        default: return {};
    }
}

void Game::select(int row)
{
    if (editing() || row == cursor || row < 0 || row >= static_cast<int>(rows.size())) return;
    cursor = row;
    beep = 600 + 33 * row;
}

void Game::grid()
{
    tape = {};
    cue = 4;
    remainder = 0;
    recover[0] = recover[1] = false;
    skipIntro = !motion;
    open(Page::Race);
}

void Game::start()
{
    std::vector<dg::Driver> drivers{driver[0]};
    if (mode == dg::Mode::Split) drivers.push_back(driver[1]);
    local.emplace(options, mode, drivers);
    if (motion) local->intro = dg::IntroDuration;
    ghost = {};
    if (mode == dg::Mode::Trial) readGhost(ghost, local->track);
    grid();
}

void Game::finish()
{
    beep = 1046;
    open(Page::Results);
}

void Game::back()
{
    switch (page)
    {
        case Page::Home: select(static_cast<int>(rows.size()) - 1); break;
        case Page::Race: open(Page::Pause); break;
        case Page::Pause: open(Page::Race); break;
        case Page::Replay: open(Page::Results); break;
        case Page::Connecting: case Page::Lobby: disconnect(); open(Page::Network, 1); break;
        case Page::Results:
            if (lan.hosting) { lan.lobby(); sync(); break; }
            disconnect();
            open(Page::Home, static_cast<int>(mode));
            break;
        case Page::Garage: open(Page::Home, 4); break;
        case Page::Settings: open(Page::Home, 5); break;
        case Page::Guide: open(Page::Home, 6); break;
        case Page::Network: open(Page::Home, 3); break;
        case Page::Setup: open(Page::Home, static_cast<int>(mode)); break;
    }
}

void Game::choose(int direction)
{
    if (editing() || rows.empty() || (page == Page::Results && pageTime < 0.38)) return;
    using B = Button;
    const Button action = rows[cursor];
    if (direction && (value(action).empty() || action == B::IP || action == B::Name)) return;
    const int step = direction ? direction : 1;
    beep = 1046;
    noticeTime = 0;
    switch (action)
    {
        case B::Circuit: case B::Trial: case B::Split:
            mode = static_cast<dg::Mode>(action);
            open(Page::Setup);
            return;
        case B::Network: open(Page::Network); return;
        case B::Garage: open(Page::Garage); return;
        case B::Settings: open(Page::Settings); return;
        case B::Guide: open(Page::Guide); return;
        case B::Quit: quit = true; return;
        case B::Start: case B::Restart: start(); return;
        case B::Change: open(Page::Setup); return;
        case B::Resume: open(Page::Race); return;
        case B::Back: back(); return;
        case B::Home: open(Page::Home, static_cast<int>(mode)); return;
        case B::Watch:
            follow = seat();
            replayPaused = false;
            playbackRate = 1;
            playhead = 0;
            open(Page::Replay);
            return;
        case B::Host: startLan(true); return;
        case B::Join:
            if (!address.empty()) { startLan(false); return; }
            cursor = 2;
            [[fallthrough]];
        case B::IP: case B::Name:
            joinAfterEdit = action == B::Join;
            edit = action == B::Name ? B::Name : B::IP;
            buffer = edit == B::Name ? driver[0].name : address;
            return;
        case B::Launch:
            if (!lan.start()) notify("Wait for another driver to join.");
            sync();
            return;
        case B::Leave: disconnect(); open(Page::Network, 1); return;
        case B::Rematch: lan.lobby(); sync(); return;
        case B::Course:
            options.course = cycle(options.course, dg::CourseCount, step);
            preview = dg::Track(options.course);
            break;
        case B::Laps: options.laps = 1 + cycle((options.laps - 1) / 2, 3, step) * 2; break;
        case B::Level: options.level = cycle(options.level, 3, step); break;
        case B::Weather: options.weather = cycle(options.weather, 3, step); break;
        case B::Car: case B::Car2: {
            int& model = driver[action == B::Car2].model;
            model = cycle(model, dg::Models, step);
            break;
        }
        case B::Paint: case B::Paint2: {
            int& paint = driver[action == B::Paint2].paint;
            paint = cycle(paint, dg::MaxDrivers, step);
            break;
        }
        case B::Music: music = std::clamp(music + step, 0, 10); break;
        case B::Sound: effects = std::clamp(effects + step, 0, 10); break;
        case B::Automatic: automatic = !automatic; break;
        case B::Motion: motion = !motion; break;
        case B::Detail: detail = cycle(detail, 3, step); break;
        case B::Camera: camera[0] = cycle(camera[0], 3, step); break;
        case B::Fullscreen: toggleFullscreen = true; return;
    }
    if (lan.hosting) lan.setup = options;
    if (action != B::Course && action != B::Laps && action != B::Weather && action != B::Level) config(true);
}

void Game::type(char c)
{
    if (edit == Button::IP)
    {
        if (buffer.size() < 15 && ((c >= '0' && c <= '9') || c == '.')) buffer += c;
    }
    else if (edit == Button::Name && buffer.size() < 12 && c >= 32 && c < 127) buffer += c;
}

void Game::key(Key input)
{
    if (editing())
    {
        if (input == Key::Back) edit = Button::Back;
        else if (input == Key::Delete && !buffer.empty()) buffer.pop_back();
        else if (input == Key::Enter)
        {
            if (edit == Button::IP)
            {
                in_addr host{};
                if (inet_pton(AF_INET, buffer.c_str(), &host) != 1 || !host.s_addr)
                {
                    notify("Enter a valid IPv4 address, e.g. 192.168.1.42");
                    return;
                }
                address = buffer;
                cursor = 1;
            }
            else
            {
                if (buffer.find_first_not_of(' ') == std::string::npos) { notify("Enter a callsign."); return; }
                driver[0].name = buffer;
                config(true);
            }
            edit = Button::Back;
            if (joinAfterEdit) startLan(false);
        }
        return;
    }
    if (input == Key::Back || (input == Key::Pause && (page == Page::Race || page == Page::Pause)))
    {
        back();
        return;
    }
    if (page == Page::Replay)
    {
        if (input == Key::Enter) replayPaused = !replayPaused;
        if (input == Key::Camera) playbackRate = playbackRate == 1 ? 0.5 : 1;
        if (input == Key::Up || input == Key::Down)
            follow = cycle(follow, static_cast<int>(race()->cars.size()), input == Key::Up ? 1 : -1);
        if (input == Key::Left || input == Key::Right)
            playhead = std::clamp(playhead + (input == Key::Right ? 5 : -5), 0.0, tape.duration());
        return;
    }
    if (page == Page::Race)
    {
        if (input == Key::Enter && race()->intro > 0)
        {
            skipIntro = true;
            if (local) local->intro = 0;
            if (lan.hosting) lan.race->intro = 0;
        }
        if (input == Key::Camera || (input == Key::Camera2 && split()))
        {
            auto& modeIndex = camera[input == Key::Camera2];
            modeIndex = cycle(modeIndex, 3, 1);
            config(true);
        }
        if (input == Key::Recover || (input == Key::Recover2 && split())) recover[input == Key::Recover2] = true;
        return;
    }
    if (input == Key::Enter) choose();
    else if (input == Key::Up || input == Key::Down)
        select(cycle(cursor, static_cast<int>(rows.size()), input == Key::Up ? -1 : 1));
    else if (input == Key::Left || input == Key::Right) choose(input == Key::Left ? -1 : 1);
}

void Game::advance(double dt, const Inputs& input)
{
    dt = std::clamp(dt, 0.0, 0.25);
    time += dt;
    pageTime += dt;
    noticeTime -= dt;
    if (socketFD >= 0) receive();
    remainder += dt;
    while (remainder >= dg::Step)
    {
        remainder -= dg::Step;
        auto drive = [&](int i) {
            dg::Controls cmd = input[i];
            if (automatic && cmd.throttle >= 0) cmd.throttle = 1;
            cmd.recover |= recover[i];
            recover[i] = false;
            return cmd;
        };
        if (socketFD >= 0)
        {
            lan.step(page == Page::Race ? drive(0) : dg::Controls{0, -0.42});
            flush();
            sync();
            if (lan.phase == dg::Phase::Racing) tape.record(*lan.race);
        }
        else if (page == Page::Race && local)
        {
            for (int i = 0; i < (split() ? 2 : 1); ++i) local->cars[seat(i)].input = drive(i);
            local->step();
            tape.record(*local);
            if (mode == dg::Mode::Trial && ghost.update(*local))
            {
                records[options.course] = ghost.best;
                const auto bytes = ghost.encode();
                if (profile && ![[NSData dataWithBytes:bytes.data() length:bytes.size()]
                                writeToURL:recordFile(options.course) atomically:YES])
                    notify("Could not save your ghost.");
            }
            if (local->complete) finish();
        }
    }
    if (page == Page::Race)
    {
        int count = std::max(0, static_cast<int>(std::ceil(-race()->clock)));
        if (count < 4 && cue != count) beep = count ? 440 : 880;
        cue = count;
    }
    if (page == Page::Replay && !replayPaused)
    {
        playhead += dt * playbackRate;
        if (playhead >= tape.duration()) open(Page::Results);
    }
}

std::vector<dg::Car> Game::displayedCars() const
{
    if (!race())
    {
        dg::Car previewCar;
        previewCar.driver = previewDriver();
        previewCar.distance = -24;
        previewCar.offset = 0.35;
        return {previewCar};
    }
    std::vector<dg::Car> cars;
    if (page == Page::Replay) tape.sample(playhead, cars);
    else
    {
        cars = race()->cars;
        const double prediction = lan.race && !lan.hosting ? std::min(0.115, lan.age()) : remainder;
        if (page == Page::Race || (page == Page::Pause && lan.race))
            for (auto& car : cars)
            {
                car.distance += prediction * car.speed * std::cos(car.angle);
                car.offset += prediction * car.speed * std::sin(car.angle);
            }
    }
    return cars;
}

dg::View Game::view(const std::vector<dg::Car>& cars, int player) const
{
    if (!race()) return dg::showroom(dg::carFrame(track(), -24, 0.35, 0), motion ? time : 0, page == Page::Garage);
    if (page == Page::Replay) return dg::broadcast(track(), cars[follow], playhead);
    const auto& car = cars[seat(player)];
    if (race()->intro > 0 && !skipIntro)
        return dg::introduction(track(), car, dg::IntroDuration - race()->intro, split());
    return dg::camera(track(), car, camera[player], split(), motion);
}

dg::Sound Game::sound() const
{
    dg::Sound mix;
    mix.effects = effects / 10.0;
    mix.music = music / 10.0;
    mix.menu = !race() || page == Page::Results;
    mix.driving = page == Page::Race || (page == Page::Replay && !replayPaused);
    mix.rain = options.weather == 1;
    if (mix.driving)
    {
        const auto cars = displayedCars();
        for (int i = 0; i < (split() ? 2 : 1); ++i)
        {
            const auto& car = cars[page == Page::Replay ? follow : seat(i)];
            mix.speed = std::max(mix.speed, car.speed);
            mix.boost |= car.boosting;
            mix.sliding |= car.drift > 0;
        }
    }
    return mix;
}

static std::string lanIP()
{
    ifaddrs* list = nullptr;
    std::string ip = "Use the host's LAN IPv4 address";
    if (getifaddrs(&list) < 0) return ip;
    for (auto* adapter = list; adapter; adapter = adapter->ifa_next)
    {
        if (!adapter->ifa_addr || adapter->ifa_addr->sa_family != AF_INET ||
            !(adapter->ifa_flags & IFF_UP) || strncmp(adapter->ifa_name, "en", 2) != 0) continue;
        char text[INET_ADDRSTRLEN];
        auto* addr = reinterpret_cast<sockaddr_in*>(adapter->ifa_addr);
        if (inet_ntop(AF_INET, &addr->sin_addr, text, sizeof text)) { ip = text; break; }
    }
    freeifaddrs(list);
    return ip;
}

void Game::startLan(bool host, uint16_t port)
{
    in_addr remote{};
    if (!host && (inet_pton(AF_INET, address.c_str(), &remote) != 1 || !remote.s_addr))
    {
        notify("Set the host's IPv4 address first.");
        return;
    }
    disconnect();
    sockaddr_in bindTo{};
    bindTo.sin_family = AF_INET;
    bindTo.sin_port = htons(host ? port : 0);
    // An ephemeral test host must never accept traffic from outside loopback.
    bindTo.sin_addr.s_addr = htonl(port == 0 ? INADDR_LOOPBACK : INADDR_ANY);
    socketFD = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (socketFD < 0 || fcntl(socketFD, F_SETFL, O_NONBLOCK) < 0 ||
        bind(socketFD, reinterpret_cast<sockaddr*>(&bindTo), sizeof bindTo) < 0)
    {
        disconnect();
        notify("Cannot open the LAN socket. Check permission and UDP port 28472.");
        return;
    }
    mode = dg::Mode::Lan;
    const auto identifier = arc4random() | 1u;
    if (host)
    {
        localIP = port ? lanIP() : "127.0.0.1";
        lan.host(driver[0], options, identifier);
    }
    else lan.join(driver[0], {ntohl(remote.s_addr), port}, identifier);
    sync();
}

uint16_t Game::boundPort() const
{
    sockaddr_in addr{};
    socklen_t length = sizeof addr;
    if (getsockname(socketFD, reinterpret_cast<sockaddr*>(&addr), &length) < 0)
        throw std::runtime_error("Could not query local UDP port");
    return ntohs(addr.sin_port);
}

void Game::receive()
{
    for (int i = 0; i < 96; ++i)
    {
        uint8_t payload[dg::MaxPacket + 1];
        sockaddr_in from{};
        socklen_t size = sizeof from;
        const auto n = recvfrom(socketFD, payload, sizeof payload, 0, reinterpret_cast<sockaddr*>(&from), &size);
        if (n < 0)
        {
            if (errno != EAGAIN && errno != EWOULDBLOCK) notify("LAN receive failed. Check network access.");
            break;
        }
        lan.receive({ntohl(from.sin_addr.s_addr), ntohs(from.sin_port)}, {payload, static_cast<size_t>(n)});
    }
    sync();
}

void Game::flush()
{
    for (const auto& packet : lan.outgoing)
    {
        sockaddr_in dest{};
        dest.sin_family = AF_INET;
        dest.sin_addr.s_addr = htonl(packet.to.ip);
        dest.sin_port = htons(packet.to.port);
        const auto sent = sendto(socketFD, packet.data.data(), packet.data.size(), 0,
                                 reinterpret_cast<sockaddr*>(&dest), sizeof dest);
        if (sent != static_cast<ssize_t>(packet.data.size())) notify("LAN send failed. Check the host IP and LAN access.");
    }
    lan.outgoing.clear();
}

void Game::disconnect()
{
    if (socketFD < 0) return;
    lan.leave();
    flush();
    close(socketFD);
    socketFD = -1;
    previous = dg::Phase::Offline;
}

void Game::sync()
{
    using Phase = dg::Phase;
    if (!lan.message.empty()) { notify(lan.message); lan.message.clear(); }
    if (lan.phase != Phase::Connecting && lan.phase != Phase::Offline)
    {
        options = lan.setup;
        if (preview.id != options.course) preview = dg::Track(options.course);
    }
    if (lan.phase == previous) return;
    const auto before = previous;
    previous = lan.phase;
    switch (lan.phase)
    {
        case Phase::Offline: disconnect(); open(Page::Network, 1); break;
        case Phase::Connecting: open(Page::Connecting); break;
        case Phase::Lobby: open(Page::Lobby); break;
        case Phase::Staging: grid(); break;
        case Phase::Racing: if (before != Phase::Staging) grid(); break;
        case Phase::Results:
            if (before != Phase::Racing && before != Phase::Staging) grid();
            tape.record(*lan.race);
            finish();
            break;
    }
}
}
