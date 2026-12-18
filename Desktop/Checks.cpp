#include "Checks.h"

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <thread>

namespace gp
{
void require(bool condition, const char* reason)
{
    if (!condition) throw std::runtime_error(reason);
}

namespace
{
void click(Game& game, Button button, int direction = 0)
{
    auto row = std::find(game.rows.begin(),game.rows.end(),button);
    require(row != game.rows.end(),"Menu action unavailable");
    game.select(int(row-game.rows.begin()));
    game.choose(direction);
}

Inputs drive(const Game& game)
{
    Inputs controls{};
    if (const auto* race = game.race())
        for (int i = 0; i < (game.split() ? 2 : 1); ++i)
            controls[i] = race->autopilot(race->cars[game.seat(i)]);
    return controls;
}

void localChecks(const fs::path& profile)
{
    Game game(profile);
    click(game,Button::Network);
    click(game,Button::IP);
    for (char c : std::string("999.1.1.1")) game.type(c);
    game.key(Key::Enter);
    require(game.editing() && game.page == Page::Network && game.noticeTime > 0,
            "Invalid address accepted");
    game.key(Key::Back);
    game.key(Key::Back);
    click(game,Button::Settings);
    click(game,Button::Detail);
    click(game,Button::Motion);
    game.key(Key::Back);
    game.select(int(std::find(game.rows.begin(),game.rows.end(),Button::Circuit)-game.rows.begin()));
    game.key(Key::Down);
    game.key(Key::Enter);
    require(game.mode == dg::Mode::Trial && game.page == Page::Setup,"Time trial navigation");
    click(game,Button::Laps,-1);
    click(game,Button::Start);
    game.key(Key::Enter);
    game.key(Key::Pause);
    game.advance(0.2,{});
    require(game.page == Page::Pause && game.race()->tick == 0,"Pause changed race time");
    click(game,Button::Resume);
    for (int tick = 0; tick < 5400 && game.driving(); ++tick) game.advance(dg::Step,drive(game));
    require(game.page == Page::Results && game.ghost.improved && game.ghost.best > 20,"Ghost did not finish");
    game.advance(0.2,{});
    game.advance(0.2,{});
    click(game,Button::Watch);
    game.key(Key::Right);
    require(game.page == Page::Replay && game.playhead == 5 && game.displayedCars()[0].distance > 0,"Replay seek failed");
    game.key(Key::Enter);
    game.advance(0.2,{});
    require(game.playhead == 5,"Replay pause failed");
    game.key(Key::Back);
    game.key(Key::Back);
    click(game,Button::Garage);
    click(game,Button::Car,1);
    click(game,Button::Paint,1);
    game.key(Key::Back);
    click(game,Button::Split);
    click(game,Button::Course);
    click(game,Button::Car2);
    click(game,Button::Start);
    game.key(Key::Enter);
    game.key(Key::Camera2);
    Inputs input{};
    input[0].throttle = 1;
    input[1].throttle = 0.62;
    for (int i = 0; i < 296; ++i) game.advance(dg::Step,input);
    const auto cars = game.displayedCars();
    require(game.split() && cars.size() == 8 && cars[game.seat()].speed > cars[game.seat(1)].speed &&
            cars[game.seat(1)].speed > 0 && game.camera[1] == 1 &&
            (game.view(cars,0).position-game.view(cars,1).position).length() > 4,"Split controls or camera failed");
    game.key(Key::Pause);
    click(game,Button::Restart);
    require(game.race()->tick == 0 && game.split(),"Split restart failed");
    Game loaded(profile);
    require(loaded.records[0] > 20 && loaded.driver[0].model == 1 && loaded.driver[0].paint == 1 &&
            loaded.camera[1] == 1 && !loaded.motion && loaded.detail == 1,"Persistent records or preferences lost");
    puts("Time trial, ghost save/load, replay seek/pause, garage, split controls, cameras and restart passed");
}

void networkChecks()
{
    Game host, guest;
    host.options = {1,1,1,1};
    host.startLan(true,0);
    require(host.page == Page::Lobby,"Could not open a loopback host");
    guest.address = "127.0.0.1";
    guest.startLan(false,host.boundPort());
    int ticks = 0;
    auto advance = [&] {
        host.advance(dg::Step,drive(host));
        guest.advance(dg::Step,drive(guest));
        if (++ticks%4 == 0) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    };
    for (int i = 0; i < 100 && guest.page != Page::Lobby; ++i) advance();
    require(guest.page == Page::Lobby && guest.lan.roster.size() == 2 && guest.lan.seat == 1,"Join failed");
    click(host,Button::Launch);
    for (int i = 0; i < 5400 && guest.page != Page::Results; ++i) advance();
    require(host.page == Page::Results && guest.page == Page::Results && guest.options.weather == 1 &&
            host.race()->standings() == guest.race()->standings(),"UDP race results diverged");
    for (int i = 0; i < 2; ++i)
        require(host.race()->cars[i].finish > 20 &&
                std::abs(host.race()->cars[i].finish-guest.race()->cars[i].finish) < 0.001,"UDP finish time mismatch");
    printf("Loopback via game sockets: host %.3f, guest %.3f; standings and times match\n",
           host.race()->cars[0].finish,host.race()->cars[1].finish);
    for (int i = 0; i < 30; ++i) advance();
    click(host,Button::Rematch);
    for (int i = 0; i < 100 && guest.page != Page::Lobby; ++i) advance();
    require(guest.page == Page::Lobby && !guest.race(),"Remote lobby reset failed");
    click(host,Button::Launch);
    for (int i = 0; i < 90; ++i) advance();
    require(guest.lan.round == 2 && guest.page == Page::Race,"Remote rematch failed");
    host.disconnect();
    for (int i = 0; i < 90 && guest.page == Page::Race; ++i) guest.advance(dg::Step,{});
    require(guest.page == Page::Network && guest.lan.phase == dg::Phase::Offline && guest.noticeTime > 0,
            "Host departure did not return the guest to LAN");
    puts("LAN rematch and host disconnect passed");
}
}

void cpuChecks(const fs::path& directory, void (*checkSong)(int))
{
    Assets assets;
    for (int i = 0; i < dg::CourseCount; ++i)
    {
        dg::Track track(i);
        auto props = dg::placeProps(track,assets.props[i],assets.props[3]);
        auto level = dg::buildTrack(track,i,props);
        require(!level.asphalt.vertices.empty() && !level.panels.vertices.empty() && !props.empty(),"Missing environment");
        for (const auto& part : assets.cars[i].parts) require(!part.surfaces.empty(),"Missing car part");
        checkSong(i);
    }
    localChecks(directory);
    networkChecks();
}

void renderedLap(const char* edition, const Capture& render, int every)
{
    Game game;
    auto capture = [&](const char* name) { render(game,1920,1080,name); };
    capture("Menu.png");
    click(game,Button::Circuit);
    click(game,Button::Laps,-1);
    capture("Setup.png");
    click(game,Button::Start);
    game.advance(0.14,{});
    capture("Introduction.png");
    game.key(Key::Enter);
    int frames = 0, samples = 0;
    using Clock = std::chrono::steady_clock;
    auto start = Clock::now();
    while (game.driving() && frames < 2400)
    {
        for (int j = 0; j < 2; ++j) game.advance(dg::Step,drive(game));
        const char* file = nullptr;
        switch (++frames)
        {
            case 60: file = "Grid.png"; break;
            case 130: file = "Start.png"; break;
            case 215: file = "Bridge.png"; break;
            case 406: file = "Glasswater.png"; break;
            case 697: file = "Coast.png"; break;
        }
        if (file || frames%every == 0)
        {
            const bool small = !file && every > 1;
            render(game,small ? 640 : 1440,small ? 360 : 810,file);
            ++samples;
        }
    }
    const double duration = std::chrono::duration<double>(Clock::now()-start).count();
    require(game.page == Page::Results && game.race()->complete && game.race()->cars[game.seat()].lapsDone() == 1 &&
            game.race()->cars[game.seat()].finish > 20 && game.tape.duration() > 20 && samples >= 60,
            "Packaged race did not finish or rendered too few frames");
    printf("DGP %s LAP PASSED: %.3f s, %d offscreen frames, %.2f wall seconds\n",
           edition,game.race()->cars[game.seat()].finish,samples,duration);
    capture("Results.png");
    game.advance(0.2,{});
    game.advance(0.2,{});
    click(game,Button::Watch);
    game.key(Key::Right);
    capture("Replay.png");
    game.key(Key::Back);
    game.key(Key::Back);
    for (int i = 0; i < 3; ++i)
    {
        click(game,i == 2 ? Button::Split : Button::Circuit);
        click(game,Button::Course);
        if (i == 1) click(game,Button::Weather);
        if (i == 2) click(game,Button::Weather,-1);
        click(game,Button::Start);
        game.key(Key::Enter);
        for (int tick = 0; tick < 458; ++tick) game.advance(dg::Step,drive(game));
        capture(std::array{"Saffron.png","Ion-Rain.png","Split.png"}[i]);
        game.key(Key::Pause);
        click(game,Button::Home);
    }
    click(game,Button::Garage);
    click(game,Button::Car);
    capture("Garage.png");
    game.key(Key::Back);
    click(game,Button::Settings);
    click(game,Button::Detail);
    capture("Native.png");
    click(game,Button::Detail);
    game.key(Key::Back);
    click(game,Button::Guide);
    capture("Controls.png");
    game.key(Key::Back);
    click(game,Button::Trial);
    click(game,Button::Weather,-1);
    click(game,Button::Start);
    game.key(Key::Enter);
    for (int tick = 0; tick < 552; ++tick) game.advance(dg::Step,drive(game));
    render(game,2560,1080,"Fast-Mist.png");
    printf("DGP %s CHECK PASSED: all venues, rain, individual split views, replay and garage\n",edition);
}
}
