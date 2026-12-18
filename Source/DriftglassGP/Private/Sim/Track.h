#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dg
{
constexpr int CourseCount = 3;
constexpr int Sectors = 6;
constexpr double RoadWidth = 9.0; // Half-width, not including the shoulder.
constexpr double Tau = 6.283185307179586;
constexpr const char* CourseNames[] = {"Glasswater Key", "Saffron Ridge", "Ion Harbor"};

// Unreal axes (X forward, Y right, Z up). The simulation and art use metres.
struct Point
{
    double x = 0, y = 0, z = 0;
    Point operator+(Point p) const { return {x + p.x, y + p.y, z + p.z}; }
    Point operator-(Point p) const { return {x - p.x, y - p.y, z - p.z}; }
    Point operator*(double s) const { return {x * s, y * s, z * s}; }
    double dot(Point p) const { return x * p.x + y * p.y + z * p.z; }
    Point cross(Point p) const { return {y*p.z - z*p.y, z*p.x - x*p.z, x*p.y - y*p.x}; }
    double length() const { return std::sqrt(dot(*this)); }
    Point unit() const { const double n = length(); return n > 1e-8 ? *this * (1.0 / n) : Point{}; }
    Point lerp(Point p, double t) const { return *this + (p - *this) * t; }
};

struct Frame
{
    Point center;
    Point forward{1, 0, 0}, right{0, 1, 0}, up{0, 0, 1};
    Point at(double ahead, double lane, double height) const
    {
        return center + forward * ahead + right * lane + up * height;
    }
    Frame turned(double yaw) const
    {
        const double c = std::cos(yaw), s = std::sin(yaw);
        return {center, forward*c + right*s, right*c - forward*s, up};
    }
};

struct Track
{
    explicit Track(int index);
    Track(const std::vector<Point>& path, const std::vector<double>& halfWidths);
    int id;
    double length = 0;
    Point low, high;
    std::vector<Point> line;
    bool open() const { return !widths.empty(); }
    double wrap(double d) const
    {
        if (open()) return d <= 0 ? 0 : d >= length ? length : d;
        return d - std::floor(d / length) * length;
    }
    double width(double distance) const;
    double bend(double d) const;
    Frame frame(double d) const;
    double pad(int i) const { return (i + 0.48) * length / Sectors; }
    double padLane(int i) const { return std::array{-4.2, 4.2, 0.0}[(i + id) % 3]; }

private:
    double scale = 0;
    std::vector<Point> directions;
    std::vector<double> curves;
    std::vector<double> widths;
};
}
