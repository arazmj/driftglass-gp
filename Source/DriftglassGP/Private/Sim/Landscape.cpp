#include "Geometry.h"
#include <algorithm>

namespace dg
{
namespace
{
constexpr RGB Coral = 0xff5a49, Rose = 0xff3e97, Gold = 0xffb94a;
constexpr RGB PaintLine = 0xe9e8d6;

struct Random
{
    std::uint32_t state;
    double range(double lo, double hi)
    {
        state = state * 1664525u + 1013904223u;
        return lo + (hi-lo) * (state >> 8) / 16777216.0;
    }
};

Point radial(double a) { return {std::cos(a), std::sin(a), 0}; }

void sky(Mesh& m, const Track& track, int weather, Random& rng)
{
    const int id = track.id;
    RGB rim = std::array<RGB,3>{0xffe9c4,0xffb657,0xf05890}[id];
    RGB middle = std::array<RGB,3>{0x7fcaf8,0xf06e71,0x52338c}[id];
    RGB zenith = std::array<RGB,3>{0x1766bf,0x51419e,0x090e2e}[id];
    if (weather)
    {
        const RGB tint = id == 2 ? 0x384570 : 0x90a3b8;
        rim = mix(rim,tint,0.59);
        middle = mix(middle,tint,0.67);
        zenith = mix(zenith,tint,0.51);
    }
    const Point base = (track.low+track.high)*0.5;
    for (int i = 0; i < 96; ++i)
    {
        const Point a = base + radial(i*Tau/96)*1780, b = base + radial((i+1)*Tau/96)*1780;
        m.fade(a-Up*190,b-Up*190,b+Up*94,a+Up*94,rim,rim);
        m.fade(a+Up*94,b+Up*94,b+Up*411,a+Up*411,rim,middle);
        m.fade(a+Up*411,b+Up*411,b+Up*1300,a+Up*1300,middle,zenith);
        m.tri(a+Up*1300,b+Up*1300,base+Up*1600,zenith);
    }
    const Point sun{1590,-406,287};
    const Point side = Up.cross(sun).unit(), axis = sun.unit().cross(side);
    const RGB disc = id == 2 ? 0xa2eeff : 0xfff0aa;
    const double radius = id == 2 ? 135 : 167;
    auto edge = [&](double a) { return base+sun+side*(radius*std::cos(a))+axis*(radius*std::sin(a)); };
    for (int i = 0; i < 72; ++i) m.tri(base+sun,edge(i*Tau/72),edge((i+1)*Tau/72),disc);
    if (id == 2 && !weather)
    {
        for (int i = 0; i < 840; ++i)
        {
            const double a = rng.range(0,Tau);
            const Point p = base + radial(a)*1660 + Up*rng.range(229,1298);
            const double r = rng.range(0.42,2.5);
            m.tri(p + Up*r, p + radial(a+Tau/4)*r, p-Up*r, White);
        }
    }
    else
    {
        for (int i = 0; i < (weather ? 86 : 36); ++i)
        {
            const double a = rng.range(0,Tau);
            const Point p = base+radial(a)*1350+Up*rng.range(263,1052);
            const Point across = radial(a+Tau/4)*rng.range(68,277);
            const RGB color = mix(middle, weather ? 0x536380 : White, rng.range(0.26,0.61));
            m.tri(p-across,p+across,p+Up*rng.range(21,71),color);
            m.tri(p-across*0.5,p+across*1.45,p+across*0.53+Up*40,color);
        }
    }
}

void strip(Mesh& m, const Frame& a, const Frame& b, double x, double h, double y, double v, RGB col)
{
    m.quad(a.at(0,x,h), b.at(0,x,h), b.at(0,y,v), a.at(0,y,v), col);
}

void gate(Landscape& scene, Mesh& m, const Track& track, int i)
{
    const Frame f = track.frame(i*track.length/Sectors);
    const RGB hot = i ? Aqua : Volt;
    for (double s : {-1.0,1.0})
    {
        m.box(f.at(0,11.72*s,3.91), {1.15,1.12,8.5},Ink,f);
        m.rod(f.at(0,11.6*s,4.45),f.at(0,8.58*s,7.29),0.38,Ink);
        scene.signs.box(f.at(-0.59,11.72*s,4.1),{0.06,0.31,7.82},hot,f);
        for (int j = 0; j < 5; ++j)
        {
            const double x = (7.36+j*0.86)*s;
            scene.signs.quad(f.at(-0.64,x,7.2),f.at(-0.64,x+0.47,7.2),
                             f.at(-0.64,x+0.90,8.44),f.at(-0.64,x+0.43,8.44),hot);
        }
    }
    m.box(f.at(0,0,7.83),{1.23,24.61,1.81},Ink,f);
    scene.signs.box(f.at(0,0,6.92),{1.32,24.61,0.128},hot,f);
    for (int j = 0; j < 6; ++j)
        scene.signs.box(f.at(-0.65,(j-2.5)*1.08,7.86),{0.08,0.81,0.72}, j <= i ? hot : 0x2e4567,f);
    if (i == 0)
    {
        for (int x = 0; x < 32; ++x)
            for (int row = 0; row < 2; ++row)
                m.box(f.at((row-0.5)*0.55, (x-15.5)*0.55,0.022), {0.55,0.55,0.02},
                      (x+row)%2 ? Ink : White, f);
    }
    const double lane = track.padLane(i);
    for (int n = 0; n < 4; ++n)
    {
        const Frame p = track.frame(track.pad(i) + 3.0*(n-1.5));
        m.box(p.at(0,lane,0.04),{3.04,4.7,0.052},0x126884,p);
        for (double s : {-1.0,1.0})
        {
            scene.signs.box(p.at(0,lane+2.2*s,0.086),{3.04,0.128,0.024},Aqua,p);
            scene.signs.quad(p.at(1.26,lane,0.102),p.at(-0.05,lane+1.91*s,0.102),
                             p.at(-1.12,lane+1.91*s,0.102),p.at(0.22,lane,0.102),Aqua);
        }
    }
}

void road(Landscape& scene, const Track& track)
{
    const int count = static_cast<int>(std::ceil(track.length/2.8));
    const double step = track.length/count;
    const double tiles = std::round(track.length/5.5);
    const RGB deck = track.id == 2 ? 0x34344b : 0x525460;
    const RGB accent = std::array<RGB,3>{Coral,Gold,Rose}[track.id];
    const RGB rail = std::array<RGB,3>{0x247a86,0x8e4a40,0x2d275d}[track.id];
    for (int i = 0; i < count; ++i)
    {
        if (i%48 == 0) scene.sections.emplace_back();
        Mesh& m = scene.sections.back();
        const Frame a = track.frame(i*step), b = track.frame((i+1)*step);
        for (double side : {-1.0,1.0})
        {
            constexpr double tread[]{0,0.82,1.45,2.5,3.77,4.8,5.3,6.43,7.24,8.13,8.77};
            constexpr double wear[]{0,0.11,0.03,0,0.01,0.12,0.02,0.07,0.04,0.05,0.18};
            for (int j = 1; j < 11; ++j)
            {
                const double x = tread[j-1]*side, y = tread[j]*side;
                auto vertex = [&](int k, const Frame& f, double d, double s) {
                    return Vertex{f.at(0,s,0),mix(deck,Ink,wear[k]),f.up,d*tiles/track.length,s/5.5,f.forward};
                };
                const auto p = vertex(j-1,a,i*step,x), q = vertex(j-1,b,(i+1)*step,x);
                const auto r = vertex(j,b,(i+1)*step,y), t = vertex(j,a,i*step,y);
                auto& v = scene.asphalt.vertices;
                v.insert(v.end(), {p,q,r,p,r,t});
            }
            strip(m,a,b,8.77*side,0,9*side,0,PaintLine);
            strip(m,a,b,9*side,0,9.7*side,0.062,i%2 ? accent : PaintLine);
            strip(m,a,b,9.7*side,0.062,11.12*side,0,rail);
            strip(m,a,b,11.12*side,0,11.12*side,-1.32,Ink);
            strip(m,a,b,10.99*side,0,10.99*side,0.53,Ink);
            strip(m,a,b,10.95*side,0.53,10.95*side,0.71,rail);
            strip(m,a,b,10.95*side,0.71,11.21*side,0.71,White);
            strip(m,a,b,10.97*side,0.98,10.97*side,1.16,rail);
            strip(m,a,b,10.97*side,1.16,11.19*side,1.16,White);
            if (i%2 == 0) m.box(a.at(0,11.14*side,0.64),{0.198,0.191,1.27},Ink,a);
            if (i%4 == 0)
            {
                strip(m,a,b,2.92*side,0.018,3.07*side,0.018,PaintLine);
                strip(scene.signs,a,b,10.91*side,0.51,10.91*side,0.67,track.id==2 ? Aqua : Volt);
            }
            if (track.id == 2 && i%2 == 0) strip(scene.signs,a,b,10.95*side,0.99,10.95*side,1.13,Rose);
            if (i%8 == 0)
            {
                m.box(a.at(0,8.8*side,-0.7), {3,4,1.3},rail,a);
                m.rod(a.at(0,8.8*side,-1),a.at(0,8.8*side,-51),1.18,0x3e4962,8);
            }
            const double bend = track.bend(i*step);
            if (i%6 == 0 && bend*side < -0.0061)
            {
                const double cx = 12.62*side;
                m.box(a.at(0,cx,2.58), {0.32,3.53,2.16},Ink,a);
                m.box(a.at(0,cx,0.9), {0.21,0.24,1.88},Ink,a);
                for (int j = -1; j <= 1; ++j) for (double s : {-1.0,1.0})
                {
                    const double y = cx+0.99*j+0.48*side;
                    scene.signs.quad(a.at(-0.18,y,2.58+s*0.85),a.at(-0.18,y-0.46*side,2.58+s*0.85),
                                     a.at(-0.18,y-side,2.58),a.at(-0.18,y-0.55*side,2.58),Volt);
                }
            }
        }
        strip(m,a,b,11.12,-1.32,-11.12,-1.32,Ink);
    }
    Mesh& start = scene.sections.emplace_back();
    for (int i = 0; i < Sectors; ++i) gate(scene,start,track,i);
    for (int i = 0; i < MaxDrivers; ++i)
    {
        const Frame f = track.frame(-5-5.5*i);
        const double y = (i%2 ? 2.6 : -2.6);
        start.box(f.at(2.76,y,0.025),{0.18,3.52,0.02},White,f);
        for (double s : {-1.0,1.0}) start.box(f.at(2.32,y+1.7*s,0.025),{0.86,0.113,0.02},White,f);
    }
}

void bridge(Landscape& scene, const Track& track)
{
    Mesh& m = scene.sections.emplace_back();
    for (double x : {83.0,248.0})
    {
        const auto f = track.frame(x);
        for (double s : {-1.0,1.0})
        {
            m.box(f.at(0,s*13.07,10),{3.58,2.35,51},Coral,f);
            m.box(f.at(0,s*13.07,35.27),{3.71,2.60,1.71},White,f);
            scene.signs.box(f.at(0,s*13.07,36.42),{1.5,1.5,0.7},Volt,f);
            m.rod(f.at(0,s*12.58,9),f.at(0,s*6.08,15.06),0.69,Coral);
            m.rod(f.at(0,s*12,15),f.at(0,-s*12,30),0.63,Coral);
        }
        for (double h : {15.0,30.0})
        {
            m.box(f.at(0,0,h),{3.27,26.7,1.97},Coral,f);
            m.box(f.at(0,0,h-1.02),{3.31,24.2,0.16},White,f);
        }
    }
    for (double s : {-1.0,1.0})
    {
        Point prev;
        for (int i = -8; i < 29; ++i)
        {
            const double x = 83 + i*165.0/21;
            const double t = 2.0*((i+21)%21)/21.0 - 1;
            const auto f = track.frame(x);
            const Point p = f.at(0,12.6*s,5+29.7*t*t);
            if (i != -8) m.rod(prev,p,0.32,Coral);
            m.rod(p,f.at(0,11.7*s,0),0.079,Coral);
            prev = p;
        }
    }
    const Point wheel{164,99,39};
    for (int i = 0; i < 36; ++i)
    {
        auto rim = [&](double a) { return wheel + Right*(32*std::cos(a)) + Up*(32*std::sin(a)); };
        const Point a = rim(Tau*i/36), b = rim(Tau*(i+1)/36);
        m.rod(a,b,0.72,Coral);
        m.rod(wheel,b,0.17,White,4);
        if (i%2 == 0)
        {
            m.box(b-Up,{2.81,3.77,2.71},Ink);
            m.box(b-Up*1.66,{2.92,3.8,1.32},i%4 ? Coral : Volt);
        }
    }
    for (double s : {-1.0,1.0}) m.rod({166,99+14*s,-4},wheel,1.42,White);
    m.rod(wheel-Forward*3,wheel+Forward*3,3.42,Coral,16);
}

void palm(Mesh& m, Point p, Random& rng)
{
    const double h = rng.range(7,14);
    const Point top = p+Point{1.87,rng.range(-1.5,1.5),h}, mid = p.lerp(top,0.51)-Forward*0.7;
    m.rod(p,mid,0.31,0x8b5042,7,0.22);
    m.rod(mid,top,0.23,0xae6852,7,0.14);
    for (int i = 0; i < 13; ++i)
    {
        const Point outward = radial(2.41*i), side = outward.cross(Up)*0.67;
        const Point peak = top+outward*(0.25*h)+Up*rng.range(0.13,1.81);
        const Point tip = peak+outward*(0.22*h)-Up*rng.range(1,2.54);
        const RGB leaf = std::array<RGB,3>{0x087768,0x289965,0x63b54a}[i%3];
        m.tri(top,peak+side,peak-side,leaf);
        m.tri(peak-side,peak+side,tip,mix(leaf,Ink,0.16));
    }
}

void mesa(Mesh& m, Point p, double r, double h)
{
    constexpr RGB strata[]{0x994762,0xc46156,0xa74a50,0xdf7956,0xffae64};
    constexpr double height[]{0,0.26,0.36,0.77,0.93,1.0}, radii[]{1,0.718,0.692,0.614,0.582,0.611};
    for (int i = 0; i < 5; ++i)
        m.rod(p + Up*(h*height[i]), p + Up*(h*height[i+1]), r*radii[i],strata[i],9,r*radii[i+1]);
}

void tower(Landscape& scene, Mesh& m, Point p, double r, double h, Random& rng)
{
    const RGB tint = std::array<RGB,4>{0xb2b0ff,Aqua,Rose,Gold}[static_cast<int>(rng.range(0,3.99))];
    const Point top = p+Up*h;
    m.box(p+Up*(h*0.5),{1.23*r,1.43*r,h},0x30284e);
    m.box(top,{0.91*r,1.13*r,8},0x282443);
    for (int i = 1; i < static_cast<int>(h/4.4); ++i)
    {
        auto& windows = i%4 ? m : scene.signs;
        windows.box(top-Up*(i*4.4),{1.23*r+0.22,1.43*r+0.22,1.17},mix(tint,Ink,rng.range(0.19,0.63)));
    }
    scene.signs.box(top,{1.23*r+0.41,1.43*r+0.44,0.79},tint);
    if (h > 117) scene.signs.rod(top,top+Up*19,0.5,tint,5,0.14);
}
}

Landscape buildTrack(const Track& track, int weather, const std::vector<Landmark>& props)
{
    const int id = track.id;
    Random rng{5891u + static_cast<std::uint32_t>(id)*57u};
    Landscape result;
    sky(result.horizon,track,weather,rng);
    road(result,track);
    if (id == 0) bridge(result,track);
    const RGB ground = std::array<RGB,3>{0x067da4,0xc7794d,0x181d52}[id];
    for (Point point : {Point{-1900,-1900,-4},Point{1900,-1900,-4},Point{1900,1900,-4},
                        Point{-1900,-1900,-4},Point{1900,1900,-4},Point{-1900,1900,-4}})
        result.water.vertices.push_back({point,ground,Up,point.x/19.0,point.y/8.0});
    auto clear = [&](Point p, double r) {
        for (const auto& prop : props)
            if (std::hypot(prop.frame.center.x-p.x,prop.frame.center.y-p.y) < r+prop.footprint+1.5) return false;
        if (id == 0 && std::hypot(p.x-164,p.y-99) < 33+r) return false;
        for (std::size_t i = 0; i < track.line.size(); i += 5)
        {
            const Point delta = track.line[i]-p;
            if (delta.x*delta.x + delta.y*delta.y < (r+13)*(r+13)) return false;
        }
        return true;
    };
    for (const auto& prop : props)
    {
        const auto& f = prop.frame;
        result.sections.back().box(f.center-Up*25,{prop.footprint*1.62,prop.footprint*2.02,50},0x314159,f);
        result.signs.box(f.center+f.forward*(prop.footprint*0.8)-Up*0.21,{0.32,prop.footprint*1.98,0.32},id == 2 ? Rose : Aqua,f);
    }
    for (int i = 0; i * 10.5 < track.length; ++i)
    {
        if (i%18 == 0) result.sections.emplace_back();
        Mesh& m = result.sections.back();
        const double d = i*10.5;
        const Frame f = track.frame(d);
        const bool span = !id && d > 43 && d < 310;
        const bool tunnel = (id == 2 && d > 275 && d < 456) || (id == 1 && d > 942 && d < 1062);
        const RGB light = id == 2 ? (i%2 ? Rose : Aqua) : Gold;
        if (tunnel)
        {
            m.box(f.at(0,0,10.56),{14.58,30,1.31},0x2c2345,f);
            result.signs.box(f.at(0,0,9.83),{0.71,26,0.27},light,f);
        }
        for (double s : {-1.0,1.0})
        {
            if (tunnel)
            {
                m.box(f.at(0,s*14.14,4.22), {14.88,2.0,11.58},0x24203b,f);
                result.signs.box(f.at(0,s*12.99,4.55),{0.84,0.38,10.64},light,f);
                result.signs.rod(f.at(0,s*12.9,6.46),f.at(0,s*9.57,9.86),0.34,light);
                continue;
            }
            if (span) continue;
            if (i%7 == 0)
            {
                m.rod(f.at(0,12.6*s,0),f.at(0,12.6*s,8.56),0.11,Ink);
                m.quad(f.at(0,12.6*s,8.45),f.at(0.36,14.14*s,8.21),f.at(0.36,14.14*s,3.64),
                       f.at(0,12.6*s,2.52),i%2 ? Volt : Coral);
                for (int j = 0; j < 3; ++j)
                    m.rod(f.at(-0.09,12.6*s,5.1+j*0.67),f.at(0.27,14.14*s,5.83+j*0.67),0.134,Ink,4);
            }
            else if (i%4 == 2)
            {
                m.rod(f.at(0,11.74*s,-0.72),f.at(0,11.74*s,7),0.13,Ink);
                m.rod(f.at(0,11.74*s,7),f.at(0,9.85*s,8.2),0.15,Ink);
                m.box(f.at(0,9*s,8.2),{0.52,2.36,0.18}, Ink,f);
                result.signs.box(f.at(0,9*s,8.07),{0.48,2.25,0.09}, id == 2 ? Aqua : White,f);
            }
            Point p = f.at(0,s*rng.range(19,26),-1.67);
            if (!clear(p,5.9)) continue;
            const Point bottom{p.x,p.y,-5};
            if (id == 0 && rng.range(0,1) < 0.57)
            {
                m.rod(bottom,p,6.1,0xf4bd85,9,5.6);
                m.rod(p,p+Up*0.82,4.9,0x36946c,9,3.17);
                palm(m,p,rng);
            }
            else if (id == 1)
            {
                mesa(m,bottom,6.7,p.z+5);
                if (i%3)
                {
                    const double h = rng.range(4.1,9.8);
                    m.rod(p,p+Up*h,0.46,0x28796a);
                    for (double side : {-1.0,1.0})
                    {
                        Point arm = p+Up*(h*rng.range(0.33,0.64)), end = arm + Right*(1.39*side);
                        m.rod(arm,end,0.29,0x28796a);
                        m.rod(end-Up*0.31,end+Up*(h*0.26),0.31,0x28796a);
                    }
                }
            }
            else if (id == 2 && i%2 == 0)
            {
                m.box(p-Up*7,{8,7,21},0x222141,f);
                result.signs.box(p+Up*3.46,{8.3,7.3,0.18},light,f);
            }
        }
    }
    for (int i = 0; i < 140; ++i)
    {
        if (i%14 == 0) result.sections.emplace_back();
        Mesh& m = result.sections.back();
        const Frame f = track.frame(rng.range(0,track.length));
        Point p = f.at(0,rng.range(42,225)*(i%2?1:-1),0);
        p.z = -4.25;
        const double radius = rng.range(11, id == 2 ? 26 : 47);
        if (!clear(p,radius+3)) continue;
        if (id == 1) mesa(m,p,radius,rng.range(36,119));
        else if (id == 2) tower(result,m,p,radius,rng.range(32,153),rng);
        else if (i%3 == 0)
        {
            m.box(p,{4,14,2.52},White);
            m.rod(p,p+Up*21,0.13,Ink);
            m.tri(p+Up*2,p+Up*21,p+Point{1.4,6.6,2.4},White);
            m.tri(p+Up*2,p+Up*16,p+Point{-1.1,-5.8,2.4},Coral);
        }
        else
        {
            const Point peak = p+Up*rng.range(9,33);
            m.rod(p,peak,radius,0xe8b484,11,radius*0.77);
            m.rod(peak,peak+Up*3,radius*0.76,0x439c78,11,radius*0.6);
            palm(m,peak+Up*3,rng);
        }
    }
    const Point mid = (track.low+track.high)*0.5;
    for (int i = 0; i < 64; ++i)
    {
        if (i%12 == 0) result.sections.emplace_back();
        Point p = mid + radial(Tau*i/64)*rng.range(634,780);
        p.z = -7;
        if (id == 2) tower(result,result.sections.back(),p,34,rng.range(72,235),rng);
        else result.sections.back().rod(p,p+Up*rng.range(60,178),rng.range(71,162),id ? 0x98414a : 0x486c8a,7,0);
    }
    return result;
}
}
