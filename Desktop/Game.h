#pragma once

#include "Ghost.h"
#include "Lan.h"
#include "Model.h"
#include "Replay.h"
#include "Synth.h"
#include <array>
#include <filesystem>
#include <string>
#ifdef DGP_WORLD
#include "WorldDrive.h"
#endif

namespace gp
{
using Inputs = std::array<dg::Controls, 2>;
enum class Page { Home, Setup, Garage, Settings, Guide, Network, Connecting, Lobby, Race, Pause, Results, Replay
#ifdef DGP_WORLD
    , World
#endif
};
enum class Button
{
    Circuit, Trial, Split, Network, Garage, Settings, Guide, Quit, Start, Course, Laps, Level, Weather,
    Car, Paint, Car2, Paint2, Name, Music, Sound, Automatic, Camera, Motion, Detail, Fullscreen,
    Host, Join, IP, Launch, Leave, Resume, Restart, Rematch, Watch, Change, Home, Back
#ifdef DGP_WORLD
    , World, FindCity, PointA, PointB, Swap, Sample, Credits, Location, Reload
#endif
};
enum class Key { Up, Down, Left, Right, Enter, Back, Delete, Pause, Camera, Camera2, Recover, Recover2 };

namespace fs = std::filesystem;
fs::path resourcePath(const std::string& file);
std::string lanIP();
std::string timecode(double seconds);
const char* caption(Button action);
struct Assets
{
    std::array<dg::Model, dg::Models> cars;
    std::array<dg::Model, 4> props;
    Assets();
};

class Game
{
public:
    explicit Game(fs::path profile = {});
    ~Game();
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
    void key(Key input);
    void type(char character);
    void select(int row);
    void choose(int direction = 0);
    void advance(double dt, const Inputs& input);
    void notify(std::string text);
    void disconnect();
    void startLan(bool host, uint16_t port = dg::Port);
    uint16_t boundPort() const;
    std::string value(Button action) const;
    dg::Sound sound() const;
    const dg::Race* race() const;
    const dg::Track& track() const;
    const dg::Driver& previewDriver() const;
    std::vector<dg::Car> displayedCars() const;
    dg::View view(const std::vector<dg::Car>& cars, int player) const;
    int seat(int player = 0) const;
    bool split() const;
    bool driving() const { return page == Page::Race || page == Page::Replay; }
    bool editing() const { return edit != Button::Back; }
#ifdef DGP_WORLD
    std::unique_ptr<world::Drive> world;
    bool street() const { return race() && race()->track.open(); }
    bool searching() const { return page == Page::World && world->panel == world::Panel::Search; }
    void startDrive();
    friend struct world::Drive;
#endif

    Page page = Page::Home;
    dg::Mode mode = dg::Mode::Circuit;
    dg::Setup options;
    dg::Driver driver[2]{{}, {"Player 2", 1, 1}};
    dg::Lan lan;
    dg::Replay tape;
    dg::Ghost ghost;
    dg::Track preview{0};
    std::array<double, dg::CourseCount> records{};
    std::vector<Button> rows;
    int cursor = 0, camera[2]{}, music = 4, effects = 7, detail = 0, follow = 0;
    bool automatic = false, motion = true, fullscreen = false, toggleFullscreen = false, quit = false;
    bool replayPaused = false, skipIntro = false;
    double time = 0, pageTime = 0, playhead = 0, playbackRate = 1, noticeTime = 0;
    double beep = 0;
    std::string address, localIP, notice;

private:
    fs::path profile;
    std::optional<dg::Race> local;
    double remainder = 0;
    bool recover[2]{}, joinAfterEdit = false;
    Button edit = Button::Back;
    std::string buffer;
    intptr_t socketFD = -1;
    int cue = 4;
    dg::Phase previous = dg::Phase::Offline;
    void open(Page next, int focus = -1);
    void back();
    void start();
    void grid();
    void finish();
    void config(bool write);
    void receive();
    void flush();
    void sync();
    fs::path recordFile(int course) const;
    bool readGhost(dg::Ghost& record, const dg::Track& course);
};
}
