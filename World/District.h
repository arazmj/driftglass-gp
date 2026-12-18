#pragma once

#include "Geometry.h"
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string_view>

namespace gp::world
{
using dg::Point;
namespace fs = std::filesystem;
constexpr int Tiles = 1 << 14;
constexpr int MapPixels = 2048;
constexpr double MinRun = 120, MaxRun = 7000;
struct Place
{
    std::string city, region;
    double lat = 0, lon = 0;
    std::string aliases{};
    std::string label() const { return region.empty() ? city : city + ", " + region; }
};
inline const Place Austin{"Austin","TX, US",30.26715,-97.74306};
std::string latin(std::string_view utf8);
std::string meters(double distance);
std::vector<Place> cities(const fs::path& file);
std::vector<Place> search(const std::vector<Place>& index, std::string query);

// A district is two adjacent z14 tiles on each axis. Local X is north
// and Y is east, in metres at the district's central Mercator latitude.
struct Grid
{
    explicit Grid(const Place& place);
    int x, y;
    double half;
    Point project(double lat, double lon) const;
    Place coordinates(Point p) const;
    bool austin() const { return x == 3743 && y == 6745; }
    std::string key() const;
    bool contains(Point p) const { return std::abs(p.x) <= half && std::abs(p.y) <= half; }
};

using Path = std::vector<Point>;
enum class Cover { Building, Water, Lawn, Trees, Sand, Civic, Paving };
struct Polygon
{
    Cover type;
    std::vector<Path> rings;
    Point low, high;
    double bottom = 0, top = 0;
    dg::RGB color = 0;
    bool contains(Point p) const;
};

enum class Kind { Minor, Tertiary, Secondary, Primary, Trunk, Service, Highway };
struct Segment
{
    Point a, b;
    Kind kind;
    bool oneWay = false, bridge = false, routable = true;
    int layer = 0;
    bool start = false, end = false;
    std::string street;
};
struct Road : Segment
{
    int u, v;
    double width;
    double h0, h1;
    bool abutA = false, abutB = false;
    int median = 0; // Side facing a closely spaced opposing carriageway.
    double crown = 0;
    bool overWater(Point p) const;
};
struct Edge { int road, to; };
struct Junction
{
    Point position;
    std::vector<Edge> exits;
    int degree = 0;
};
struct Label
{
    Point p;
    std::string name;
    int rank;
};
struct Pin
{
    int road = -1;
    double t = 0;
    explicit operator bool() const { return road >= 0; }
};
struct Leg
{
    int road;
    double from, to;
};
struct Turn
{
    double distance;
    std::string name;
    int direction; // -1 left, 0 continue, +1 right
};
struct Board
{
    dg::Point center;
    double distance;
    std::string name;
};
struct Route
{
    Pin a, b;
    std::vector<Leg> legs;
    std::vector<Turn> instructions;
    dg::Track track;
    explicit Route(dg::Track path) : track(std::move(path)) {}
    double best = 0;
    double lane = 0;
};
struct District
{
    explicit District(Place p) : place(std::move(p)), grid(place) {}
    Place place;
    Grid grid;
    std::vector<float> dem;
    std::vector<Polygon> polygons;
    std::vector<Segment> lines, names;
    std::vector<Label> labels;
    std::vector<Road> roads;
    std::vector<Junction> nodes;
    std::vector<uint8_t> pixels;
    bool cached = false, bundled = false, saved = false;
    double elevation(Point p) const;
    void decode(std::span<const uint8_t> bytes, int tileX, int tileY);
    void link();
    Point at(Pin point) const;
    Point surface(const Road& road, double t) const;
    Pin snap(Point p, double radius = 48) const;
    std::string street(Pin pin) const;
    std::shared_ptr<Route> route(Pin start, Pin end) const;
    std::shared_ptr<Route> sample() const;
    bool blocked(Point p, bool onBridge, double margin = 0) const;
private:
    std::vector<std::vector<int>> obstacles;
};

struct Job
{
    std::atomic<bool> cancel{false}, done{false};
    std::atomic<int> step{0};
    std::string error;
    std::shared_ptr<District> map;
    std::unique_ptr<dg::Landscape> scene;
    std::vector<Board> signs;
    void check() const;
};
constexpr size_t MaxTile=4000000, MaxHeight=450000, MaxCache=19000000;
void readDistrict(District& map,Job& job,const std::function<void(int,int,int,int)>& streets,
                  const std::function<bool(int,int)>& heights);
void terrain(District& map,int x,int y,const uint8_t* rgba);
void mapLayers(const District& map,const std::function<void(const Polygon&,dg::RGB)>& fill,
               const std::function<void(const Road&,dg::RGB,double)>& stroke);
bool makeCacheSpace(const fs::path& file);
std::shared_ptr<Job> load(const Place& place, const fs::path& cache, bool allowNetwork, bool refresh = false);
std::shared_ptr<Job> build(const std::shared_ptr<District>& map, const std::shared_ptr<Route>& route);
void scenery(const District& map, const Route& route, Job& job);
}
