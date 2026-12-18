#pragma once

#include "District.h"

namespace gp
{
class Game;
enum class Key;
namespace world
{
std::string pickerLabel(const Place& place);
enum class Panel { Planner, Search, Credits, Loading, Preparing };
enum class Pointer { Down, Drag, Up, In, Out };
struct PanelRect
{
    double x, y, w, h;
    bool contains(double u, double v) const { return u>=x && v>=y && u<x+w && v<y+h; }
};
struct Layout
{
    static Layout fit(double width, double height);
    PanelRect area, minus, plus, reset;
};
struct Drive
{
    explicit Drive(const fs::path& folder);
    ~Drive();
    void enter(Game& game);
    void key(Game& game, Key input);
    void choose(Game& game, int direction);
    void text(Game& game, const std::string& value);
    void update(Game& game);
    void zoomBy(double factor);
    bool pointer(Game& game, Pointer action, double x, double y, double width, double height);
    void request(Game& game, const Place& next, bool refresh = false);
    void fit();
    double scale(const PanelRect& area) const;
    Point pointAt(const PanelRect& area, double x, double y) const;
    std::string status() const;

    std::shared_ptr<District> map;
    std::shared_ptr<Route> route;
    std::unique_ptr<dg::Landscape> scene;
    std::vector<Board> signs;
    Panel panel = Panel::Planner;
    int picking = -1;
    Pin a, b;
    Point center;
    double zoom = 1;
    std::vector<Place> matches;
    std::string query, problem;
    Place requested;
    std::shared_ptr<Job> job;
    fs::path cache;
private:
    std::vector<Place> index;
    Point last;
    bool touched = false, dragging = false;
    void show(Game& game, Panel screen, int focus = 0);
    void select(Game& game, Point p);
    void connect(Game& game);
    void constrain(const PanelRect& area);
    void cancel();
};
dg::View camera(const dg::Track& track, const dg::Car& car, int style, bool motion);
}
}
