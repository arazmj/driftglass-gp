#include "Track.h"

#include <algorithm>

namespace dg
{
namespace
{
// Original control points, converted from (right, height, back) at the boundary.
const std::vector<Point> Routes[] = {
    {{0,3,0}, {0,5,-145}, {8,7,-290}, {99,10,-394}, {250,9,-410},
     {372,3,-359}, {396,1,-249}, {335,2,-149}, {356,6,-54}, {452,13,46},
     {450,12,151}, {358,7,231}, {225,3,221}, {113,1,249}, {22,2,194}, {0,2,104}},
    {{0,4,0}, {0,11,-125}, {-38,19,-231}, {-10,22,-324}, {115,24,-363},
     {184,29,-456}, {299,35,-493}, {364,37,-418}, {312,31,-317}, {338,24,-234},
     {490,17,-181}, {548,10,-82}, {480,5,13}, {353,1,96}, {324,2,200},
     {203,5,268}, {95,8,189}, {12,5,129}},
    {{0,8,0}, {0,8,-154}, {54,6,-246}, {197,3,-257}, {255,1,-347}, {360,2,-368},
     {427,4,-304}, {438,8,-173}, {399,11,-83}, {273,15,-65}, {205,15,10},
     {230,12,95}, {374,9,140}, {412,6,219}, {340,3,301}, {206,4,307},
     {150,8,233}, {38,9,192}, {0,8,112}}
};

Point spline(Point a, Point b, Point c, Point d, double t)
{
    return b + ((c - a) + ((a*2 - b*5 + c*4 - d) + (b*3 - a - c*3 + d)*t)*t) * (0.5*t);
}
}

Track::Track(int index) : id(index)
{
    const auto& route = Routes[id];
    const int count = static_cast<int>(route.size());
    auto point = [&](int i) {
        const Point p = route[(i + count) % count];
        return Point{-p.z, p.x, p.y};
    };
    std::vector<Point> path{point(0)};
    std::vector<double> distances{0};
    for (int i = 0; i < count; ++i)
    {
        for (int j = 1; j <= 80; ++j)
        {
            const Point p = spline(point(i-1), point(i), point(i+1), point(i+2), j / 80.0);
            length += (p - path.back()).length();
            path.push_back(p);
            distances.push_back(length);
        }
    }
    // Integrating in arc length keeps gate timing independent of spline density.
    const int samples = static_cast<int>(std::ceil(length / 1.8));
    scale = samples / length;
    low = high = path.front();
    std::size_t cursor = 1;
    for (int i = 0; i < samples; ++i)
    {
        const double d = i / scale;
        while (distances[cursor] < d) ++cursor;
        const double t = (d - distances[cursor-1]) / (distances[cursor] - distances[cursor-1]);
        const Point p = path[cursor-1].lerp(path[cursor], t);
        line.push_back(p);
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    for (int i = 0; i < samples; ++i)
        directions.push_back((line[(i+1)%samples] - line[(i+samples-1)%samples]).unit());
    for (int i = 0; i < samples; ++i)
    {
        const Point delta = directions[(i+4)%samples] - directions[(i+samples-4)%samples];
        curves.push_back(delta.dot(Point{0,0,1}.cross(directions[i])) * scale / 8.0);
    }
}

Track::Track(const std::vector<Point>& path, const std::vector<double>& halfWidths) : id(0)
{
    // Preserve both end samples. The grid, camera and car must never read a
    // tangent or a curvature across an invented connection from B back to A.
    std::vector<double> arc(path.size());
    for (std::size_t i = 1; i < path.size(); ++i)
        arc[i] = arc[i-1]+(path[i]-path[i-1]).length();
    length = arc.back();
    const int n = int(std::ceil(length/0.8));
    scale = n/length;
    low = high = path.front();
    std::size_t j = 1;
    for (int i = 0; i <= n; ++i)
    {
        double d = i == n ? length : i/scale;
        while (j+1 < arc.size() && arc[j] < d) ++j;
        double t = (d-arc[j-1]) / (arc[j]-arc[j-1]);
        Point p = path[j-1].lerp(path[j],t);
        line.push_back(p);
        widths.push_back(std::lerp(halfWidths[j-1],halfWidths[j],t));
        low = {std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
        high = {std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
    }
    for (int i = 0; i <= n; ++i)
        directions.push_back((line[std::min(n,i+3)]-line[std::max(0,i-3)]).unit());
    for (int i = 0; i <= n; ++i)
    {
        int a = std::max(0,i-5), b = std::min(n,i+5);
        Point delta = directions[b]-directions[a];
        curves.push_back(delta.dot(Point{0,0,1}.cross(directions[i]))*scale/(b-a));
    }
}

double Track::width(double d) const
{
    if (!open()) return RoadWidth;
    const double sample = wrap(d)*scale;
    std::size_t i = std::min(std::size_t(sample),widths.size()-2);
    return std::lerp(widths[i],widths[i+1],sample-i);
}

double Track::bend(double d) const
{
    return curves[static_cast<std::size_t>(wrap(d)*scale) % curves.size()];
}

Frame Track::frame(double d) const
{
    const double sample = wrap(d) * scale;
    const auto i = static_cast<std::size_t>(sample) % line.size();
    const auto j = open() ? std::min(i+1,line.size()-1) : (i+1)%line.size();
    const double t = sample - std::floor(sample);
    const Point forward = directions[i].lerp(directions[j], t).unit();
    const Point right = Point{0,0,1}.cross(forward).unit();
    return {line[i].lerp(line[j], t), forward, right, forward.cross(right)};
}
}
