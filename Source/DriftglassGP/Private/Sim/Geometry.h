#pragma once

#include "Race.h"

namespace dg
{
using RGB = std::uint32_t;
constexpr RGB Paints[] = {0xd9ff42, 0xfc493e, 0x30e8eb, 0xae82ff, 0xff9436, 0xeff9ff, 0xf74eaa, 0x448aff};
constexpr RGB Ink = 0x10162e, White = 0xfff9ef, Volt = 0xddff50, Aqua = 0x47ffe5;
constexpr Point Up{0,0,1}, Right{0,1,0}, Forward{1,0,0};
constexpr double SunElevation[]{28,16,22};
constexpr double SunYaw = -14;
RGB mix(RGB a, RGB b, double t);

struct Vertex
{
    Point pos;
    RGB color;
    Point normal{};
    double u = 0, v = 0;
    Point tangent{};
};

struct Mesh
{
    std::vector<Vertex> vertices;
    std::vector<int> indices;
    void tri(Point a, Point b, Point c, RGB color);
    void quad(Point a, Point b, Point c, Point d, RGB color);
    void patch(Vertex a, Vertex b, Vertex c, Vertex d);
    void card(Point a, Point b, Point c, Point d, RGB color, double u, double v, double width, double height);
    void fade(Point a, Point b, Point c, Point d, RGB first, RGB last);
    void box(Point center, Point size, RGB color, Frame basis = {});
    void rod(Point start, Point end, double radius, RGB color, int sides = 6, double endRadius = -1);
};

struct Fixture
{
    Point position;
    RGB color;
};

struct Landscape
{
    Mesh horizon, water, asphalt, signs, panels, stone, leaves, buildings, fence;
    std::array<Mesh, 3> signals;
    std::vector<Mesh> sections;
    std::vector<Fixture> lights;
};

struct Landmark
{
    int model;
    Frame frame;
    double footprint;
};

Mesh skyDome(const Track& track, int weather);
Landscape buildTrack(const Track& track, int weather, const std::vector<Landmark>& props);
Mesh plate(int model);
Mesh jets(int model);
Mesh wake(double axle, double side);
Frame carFrame(const Track& track, double distance, double offset, double yaw);

struct View
{
    Point position, target, up;
    double verticalFov;
};

View camera(const Track& track, const Car& car, int style, bool split, bool motion);
View showroom(const Frame& pose, double time, bool garage);
View introduction(const Track& track, const Car& car, double elapsed, bool split = false);
View broadcast(const Track& track, const Car& car, double elapsed);
}
