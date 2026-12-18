#include "Model.h"

#include <algorithm>
#include <charconv>
#include <locale>
#include <sstream>

namespace dg
{
namespace
{
bool material(const std::string& name, Finish& kind, RGB& color)
{
    struct Slot { const char* name; Finish kind; RGB color; };
    constexpr Slot slots[] = {
        {"Paint",Finish::Paint,0xffffff}, {"Stripe",Finish::Solid,0x0d1324},
        {"Glass",Finish::Glass,0x0c1828}, {"Rubber",Finish::Rubber,0x151723},
        {"Rim",Finish::Metal,0xb0bccb}, {"Chrome",Finish::Chrome,0xd7e6f2},
        {"Carbon",Finish::Carbon,0x1c2231}, {"Headlight",Finish::Lamps,0xc5faff},
        {"Taillight",Finish::Lamps,0xfa1435}, {"Brake",Finish::Brake,0xff192d},
        {"Amber",Finish::Lamps,0xff8c13}
    };
    for (const Slot& slot : slots)
    {
        if (name == slot.name) { kind = slot.kind; color = slot.color; return true; }
    }
    const auto split = name.find('_');
    if (split == std::string::npos || name.size() != split+7) return false;
    const auto prefix = name.substr(0,split);
    if (prefix == "C") kind = Finish::Solid;
    else if (prefix == "Metal") kind = Finish::Metal;
    else if (prefix == "Glow") kind = Finish::Lamps;
    else return false;
    const auto end = name.data() + name.size();
    const auto result = std::from_chars(name.data()+split+1, end, color, 16);
    return result.ptr == end && result.ec == std::errc{};
}

bool indexOf(std::string_view token, std::size_t count, std::size_t& index)
{
    int value = 0;
    const char* end = token.data() + token.size();
    const auto parsed = std::from_chars(token.data(), end, value);
    if (parsed.ec != std::errc{} || parsed.ptr != end || value == 0) return false;
    if (value < 0) value += static_cast<int>(count) + 1;
    if (value <= 0 || value > static_cast<int>(count)) return false;
    index = static_cast<std::size_t>(value-1);
    return true;
}

void extend(Point& low, Point& high, Point p)
{
    low = {std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};
    high = {std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};
}
}

bool Model::load(std::string_view source, bool car, std::string& error)
{
    // Reuse adjacent OBJ corners, never welding a hard edge or a material seam.
    struct Corner { Mesh* mesh; std::size_t normal; RGB color; int index; };
    std::vector<Corner> previous;
    std::vector<Point> positions, normals;
    Model model;
    std::size_t part = 0;
    Finish finish = Finish::Solid;
    RGB color = White;
    int line = 0;
    auto fail = [&](const std::string& why) {
        error = "OBJ line " + std::to_string(line) + ": " + why;
        return false;
    };
    std::istringstream file{std::string(source)};
    std::istringstream row;
    row.imbue(std::locale::classic());
    std::string text, cmd, name;
    while (std::getline(file,text))
    {
        ++line;
        row.clear();
        row.str(text);
        if (!(row >> cmd) || cmd.front() == '#') continue;
        if (cmd == "v" || cmd == "vn")
        {
            Point p;
            if (!(row >> p.x >> p.y >> p.z) || !std::isfinite(p.length())) return fail("invalid vector");
            if (cmd == "v")
            {
                positions.push_back(p*0.01);
                previous.push_back({});
            }
            else
            {
                if (p.length() < 1e-5) return fail("zero normal");
                normals.push_back(p.unit());
            }
        }
        else if (cmd == "o" || cmd == "g")
        {
            if (!(row >> name)) return fail("missing group");
            constexpr std::array<std::string_view,5> names{"Body","Wheel_FL","Wheel_FR","Wheel_RL","Wheel_RR"};
            const auto it = std::find(names.begin(), names.end(), name);
            if (it == names.end()) return fail("unknown part " + name);
            part = static_cast<std::size_t>(it-names.begin());
        }
        else if (cmd == "usemtl")
        {
            if (!(row >> name) || !material(name, finish, color)) return fail("unknown material " + name);
        }
        else if (cmd == "f")
        {
            auto& mesh = model.parts[part].surfaces[finish];
            for (int i = 0; i < 3; ++i)
            {
                if (!(row >> name)) return fail("missing triangle vertex");
                const auto first = name.find('/'), last = name.rfind('/');
                std::size_t p = 0, n = 0;
                const std::string_view ref{name};
                if (first == last || !indexOf(ref.substr(0,first),positions.size(),p)
                    || !indexOf(ref.substr(last+1),normals.size(),n))
                    return fail("expected v//vn or v/vt/vn");
                auto& corner = previous[p];
                if (corner.mesh != &mesh || corner.normal != n || corner.color != color)
                {
                    corner = {&mesh,n,color,static_cast<int>(mesh.vertices.size())};
                    mesh.vertices.push_back({positions[p],color,normals[n]});
                }
                mesh.indices.push_back(corner.index);
            }
            if (row >> name && name.front() != '#') return fail("triangulate faces first");
        }
    }
    if (positions.empty() || model.parts[0].surfaces.empty()) return fail("empty body");
    model.low = model.high = positions[0];
    for (const auto& p : positions) extend(model.low,model.high,p);
    if (car)
    {
        if (!model.parts[0].surfaces.contains(Finish::Paint)) return fail("no paint surface");
        for (int i = 1; i < 5; ++i)
        {
            auto& wheel = model.parts[i];
            if (wheel.surfaces.empty()) return fail("missing wheel");
            Point lo = wheel.surfaces.begin()->second.vertices.front().pos, hi = lo;
            for (const auto& surface : wheel.surfaces)
                for (const auto& vertex : surface.second.vertices) extend(lo,hi,vertex.pos);
            wheel.pivot = (lo+hi)*0.5;
            for (auto& surface : wheel.surfaces)
                for (auto& vertex : surface.second.vertices) vertex.pos = vertex.pos - wheel.pivot;
        }
    }
    *this = std::move(model);
    error.clear();
    return true;
}

Mesh Model::contactPatch() const
{
    Mesh result;
    auto contact = [&](Point p, double length, double width) {
        const Point x = Forward*length, y = Right*width;
        p.z = 0.012;
        result.card(p-x-y,p+x-y,p+x+y,p-x+y,0x030508,0.002,0.002,0.496,0.496);
    };
    contact((low+high)*0.5,(high.x-low.x)*0.62,(high.y-low.y)*0.65);
    for (int i = 1; i <= 4; ++i) contact(parts[i].pivot,0.52,0.33);
    return result;
}

std::vector<Landmark> placeProps(const Track& track, const Model& local, const Model& stand)
{
    std::vector<Landmark> result;
    for (int j = 0; j < 11; ++j)
    {
        const bool pits = j < 2;
        const Model& prop = pits ? stand : local;
        const double depth = std::max(std::abs(prop.low.x),std::abs(prop.high.x));
        const double width = std::max(std::abs(prop.low.y),std::abs(prop.high.y));
        const double radius = std::sqrt(depth*depth + width*width);
        const double d = pits ? -20.0 - 41*j : track.length*(j-1)/10.0;
        const auto road = track.frame(d);
        const double sign = pits || j % 2 == 0 ? 1.0 : -1.0;
        Frame f;
        f.forward = (road.right * -sign).unit();
        f.right = Up.cross(f.forward);
        f.center = road.at(0, sign*(radius + 17.0), -1.2);
        bool clear = true;
        for (const Point p : track.line)
            if (std::hypot(p.x-f.center.x,p.y-f.center.y) < radius + 14.0) { clear = false; break; }
        for (const auto& other : result)
            if ((other.frame.center-f.center).length() < radius + other.footprint + 2) clear = false;
        if (clear) result.push_back({pits ? 3 : track.id,f,radius});
    }
    return result;
}
}
