#include "Geometry.h"
#include <algorithm>

namespace dg
{
Mesh skyDome(const Track& track, int weather)
{
    constexpr int columns = 96, rows = 48;
    const Point center = (track.low+track.high)*0.5;
    const auto direction = [](double yaw, double pitch) {
        return Point{std::cos(yaw)*std::cos(pitch),std::sin(yaw)*std::cos(pitch),std::sin(pitch)};
    };
    const Point disc = direction(SunYaw*Tau/360,SunElevation[track.id]*Tau/360);
    auto vertex = [&](int x, int y) {
        const double u = static_cast<double>(x)/columns, v = static_cast<double>(y)/rows;
        const Point ray = direction(u*Tau,(0.5-v)*Tau*0.5);
        RGB tint = 0xffffff;
        if (weather)
        {
            const double nearDisc = std::clamp((ray.dot(disc)-0.985)*75,0.0,1.0);
            tint = mix(weather == 1 ? 0xb2c0d2 : 0xdbe1e4,0x727b88,nearDisc*0.69);
        }
        return Vertex{center+ray*45000,tint,ray*(-1),u,v};
    };
    Mesh result;
    for (int y = 0; y < rows; ++y)
    {
        for (int x = 0; x < columns; ++x)
        {
            // Duplicate the seam at u=0/1, and avoid degenerate polar triangles.
            const auto a = vertex(x,y), b = vertex(x+1,y), c = vertex(x+1,y+1), d = vertex(x,y+1);
            auto& vertices = result.vertices;
            if (y != 0) vertices.insert(vertices.end(), {a,b,c});
            if (y != rows-1) vertices.insert(vertices.end(), {a,c,d});
        }
    }
    return result;
}

namespace
{
constexpr RGB Coral = 0xc6422b, Rose = 0xfa3976, Gold = 0xf3a436;
constexpr RGB PaintLine = 0xcecdc1, Steel = 0x727c80, Iron = 0x343d42;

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

void strip(Mesh& m, const Frame& a, const Frame& b, double x, double h, double y, double v, RGB col)
{
    m.quad(a.at(0,x,h), b.at(0,x,h), b.at(0,y,v), a.at(0,y,v), col);
}

// The printed panels share a 4-row atlas. Inset the UVs to keep adjacent
// signs out of the mip-filtered edges on fast approaches.
void panel(Mesh& m, Point a, Point b, Point c, Point d, int row, int column = 0, int span = 8)
{
    m.card(a,b,c,d,0xffffff,column*0.125+0.002,row*0.25+0.004,span*0.125-0.004,0.242);
}

void gate(Landscape& scene, Mesh& m, const Track& track, int i)
{
    const Frame f = track.frame(i*track.length/Sectors);
    const RGB hot = i ? Aqua : Volt;
    for (double s : {-1.0,1.0})
    {
        m.box(f.at(0,11.83*s,0.43),{1.77,1.58,2.35},Steel,f);
        for (double x : {-0.52,0.52})
        {
            m.box(f.at(x,11.83*s,4.48),{0.24,0.48,8.21},Iron,f);
            m.rod(f.at(x,11.76*s,4.82),f.at(x,9.5*s,7.3),0.132,Steel);
        }
        for (int j = 0; j < 6; ++j)
            m.rod(f.at(-0.5,11.83*s,j+1.45),f.at(0.5,11.83*s,j+2.45),0.08,Steel);
        scene.signs.box(f.at(-0.65,11.83*s,4.41),{0.048,0.096,5.32},hot,f);
        for (double height : {6.98,8.73})
            m.box(f.at(0,6.19*s,height),{1.41,12.38,0.132},Steel,f);
        for (int j = 0; j < 7; ++j)
            m.rod(f.at(0.47,j*1.72*s,7.0),f.at(0.47,(j+1)*1.72*s,8.7),0.092,Iron);
        panel(scene.panels,f.at(-0.7,9.7*s-1,8.66),f.at(-0.7,9.7*s+1,8.66),
              f.at(-0.7,9.7*s+1,7.04),f.at(-0.7,9.7*s-1,7.04),2,5,1);
    }
    m.box(f.at(-0.45,0,7.85),{0.45,24.61,1.67},0x101621,f);
    panel(scene.panels,f.at(-0.7,-7,8.66),f.at(-0.7,7,8.66),f.at(-0.7,7,7.04),f.at(-0.7,-7,7.04),0);
    m.box(f.at(-0.36,0,6.60),{0.58,4.86,0.68},0x16181d,f);
    for (int j = 0; j < 6; ++j)
    {
        const double lane = (j-2.5)*0.76;
        m.box(f.at(-0.73,lane,6.83),{0.25,0.61,0.082},0x0c1019,f);
        auto& bulbs = i ? scene.signs : scene.signals[j/2];
        bulbs.rod(f.at(-0.64,lane,6.56),f.at(-0.69,lane,6.56),0.207,i ? (j <= i ? hot : 0x283541) : 0xffffff,12);
    }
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
        m.box(p.at(0,lane,0.011),{3.04,4.7,0.012},0x104454,p);
        for (double s : {-1.0,1.0})
        {
            scene.signs.box(p.at(0,lane+2.2*s,0.021),{3.04,0.09,0.005},Aqua,p);
            scene.signs.quad(p.at(1.26,lane,0.024),p.at(-0.05,lane+1.91*s,0.024),
                             p.at(-0.79,lane+1.91*s,0.024),p.at(0.52,lane,0.024),Aqua);
        }
    }
}

void barrier(Landscape& scene, Mesh& m, const Track& track, int i, double step, double side)
{
    const double d = i*step;
    const auto a = track.frame(d), b = track.frame(d+step);
    const bool night = track.id == 2;
    const bool pits = d < 29 || d > track.length-138;
    const bool fenced = pits || (d > 325 && (night || std::abs(track.bend(d)) > 0.005));
    const RGB base = i%11 == 0 ? 0x888785 : 0x777778;
    strip(m,a,b,11.25*side,-1.32,11.25*side,0.65,Iron);
    strip(m,a,b,10.95*side,0,11.07*side,0.43,base);
    strip(m,a,b,11.07*side,0.43,11.07*side,0.98,base);
    strip(m,a,b,11.07*side,0.98,11.35*side,1.03,Steel);
    strip(m,a,b,10.98*side,0.42,10.98*side,0.91,Iron);
    for (double z : {0.42,0.67})
    {
        strip(m,a,b,10.99*side,z,10.90*side,z+0.07,0x60666b);
        strip(m,a,b,10.90*side,z+0.07,10.90*side,z+0.14,0x98a0a3);
        strip(m,a,b,10.90*side,z+0.14,10.99*side,z+0.23,0xb4b6b5);
    }
    if (i%2 == 0)
    {
        m.box(a.at(0,11.11*side,0.64),{0.14,0.21,1.27},Iron,a);
        m.box(a.at(0,10.972*side,1.09),{0.19,0.14,0.28},Steel,a);
        scene.signs.box(a.at(-0.097,10.972*side,1.09),{0.022,0.104,0.14},side > 0 ? 0xff9b32 : White,a);
    }
    if (night)
        strip(scene.signs,a,b,10.99*side,0.94,10.99*side,0.993,(i/18)%2 ? Rose : Aqua);
    if (fenced)
    {
        const double x = 11.32*side;
        m.box(a.at(0,x,2.16),{0.082,0.082,2.54},Iron,a);
        m.rod(a.at(0,x,3.38),a.at(0,x-0.46*side,4.06),0.045,Steel,4);
        for (double z : {1.27,3.36})
            strip(m,a,b,x,z,x,z+0.047,Iron);
        strip(m,a,b,x-0.46*side,4.03,x-0.46*side,4.078,Steel);
        scene.fence.card(a.at(0,x,3.38),b.at(0,x,3.38),b.at(0,x,1.04),a.at(0,x,1.04),
                         0x24292b,0.5,0.5,0.5,0.5);
    }
    if ((pits || (i/24)%4 == 2) && i%3 == 0 && d+step*3 <= track.length)
    {
        const int row = std::array{0,1,3}[(i/3)%3];
        for (int j = 0; j < 3; ++j)
        {
            const int piece = side > 0 ? 2-j : j;
            const Frame left = track.frame(d+step*(side > 0 ? piece+1 : piece));
            const Frame right = track.frame(d+step*(side > 0 ? piece : piece+1));
            const double x = 10.86*side;
            const double top = pits ? 1.21 : 1.02;
            scene.panels.card(left.at(0,x,top),right.at(0,x,top),right.at(0,x,0.16),left.at(0,x,0.16),
                              0xffffff,0.002+j*0.332,0.004+row*0.25,0.332,0.242);
        }
    }
}

void road(Landscape& scene, const Track& track)
{
    const int count = static_cast<int>(std::ceil(track.length/2.8));
    const double step = track.length/count;
    const double tiles = std::round(track.length/56);
    const RGB deck = track.id == 2 ? 0x34363d : 0x4c4b49;
    const RGB accent = std::array<RGB,3>{Coral,Gold,Rose}[track.id];
    const RGB runoff = std::array<RGB,3>{0x245e5c,0x754338,0x303345}[track.id];
    double lastCorner = -200;
    for (int i = 0; i < count; ++i)
    {
        if (i%48 == 0) scene.sections.emplace_back();
        Mesh& m = scene.sections.back();
        const Frame a = track.frame(i*step), b = track.frame((i+1)*step);
        const double bend = track.bend(i*step);
        if (std::abs(bend) > 0.0105 && i*step-lastCorner > 230)
        {
            lastCorner = i*step;
            const double side = bend < 0 ? 1.0 : -1.0;
            for (int j = 0; j < 3; ++j)
            {
                const Frame marker = track.frame(lastCorner-150+50*j);
                const double y = side*11.72;
                m.box(marker.at(0,y,1.62),{0.12,0.12,2.1},Steel,marker);
                m.box(marker.at(0,y,2.25),{0.15,1.54,1.57},Iron,marker);
                panel(scene.panels,marker.at(-0.09,y-0.75,3),marker.at(-0.09,y+0.75,3),
                      marker.at(-0.09,y+0.75,1.5),marker.at(-0.09,y-0.75,1.5),2,j,1);
            }
        }
        for (double side : {-1.0,1.0})
        {
            constexpr double tread[]{0,0.82,1.45,2.5,3.77,4.8,5.3,6.43,7.24,8.13,8.77};
            constexpr double wear[]{0.025,0.18,0.06,0,0.05,0.16,0.07,0.13,0.02,0.13,0.36};
            for (int j = 1; j < 11; ++j)
            {
                const double x = tread[j-1]*side, y = tread[j]*side;
                auto vertex = [&](int k, const Frame& f, double d, double s) {
                    return Vertex{f.at(0,s,0),mix(deck,Iron,wear[k]),f.up,d*tiles/track.length,0.5+s/20,f.forward};
                };
                scene.asphalt.patch(vertex(j-1,a,i*step,x),vertex(j-1,b,(i+1)*step,x),
                                    vertex(j,b,(i+1)*step,y),vertex(j,a,i*step,y));
            }
            strip(m,a,b,8.77*side,0,9*side,0,PaintLine);
            const RGB kerb = i%2 ? accent : PaintLine;
            strip(m,a,b,9*side,0,9.52*side,0.054,kerb);
            strip(m,a,b,9.52*side,0.054,9.76*side,0.01,mix(kerb,Iron,0.22));
            strip(m,a,b,9.76*side,0.01,10.69*side,0,runoff);
            strip(m,a,b,10.69*side,0,11.25*side,0,Iron);
            barrier(scene,m,track,i,step,side);
            if (i%4 == 0) strip(m,a,b,2.92*side,0.009,3.05*side,0.009,0xb5b4aa);
            if (i%8 == 0)
            {
                m.box(a.at(0,8.8*side,-0.7), {3,4,1.3},Steel,a);
                m.rod(a.at(0,8.8*side,-1),a.at(0,8.8*side,-51),1.18,0x3e4962,8);
            }
            if (i%6 == 0 && bend*side < -0.0061)
            {
                const double cx = 12.62*side;
                m.box(a.at(0,cx,2.77), {0.16,1.88,1.91},Iron,a);
                m.box(a.at(0,cx,0.95), {0.15,0.14,2.21},Steel,a);
                panel(scene.panels,a.at(-0.092,cx-0.92,3.69),a.at(-0.092,cx+0.92,3.69),
                      a.at(-0.092,cx+0.92,1.85),a.at(-0.092,cx-0.92,1.85),2,side > 0 ? 4 : 3,1);
            }
        }
        strip(m,a,b,11.25,-1.32,-11.25,-1.32,Iron);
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
    constexpr RGB oxide = 0x973424, vermilion = 0xc15439;
    for (double x : {83.0,248.0})
    {
        const auto f = track.frame(x);
        for (double s : {-1.0,1.0})
        {
            const double y = 13.54*s;
            m.box(f.at(0,y,-6),{8.48,5.36,14.3},0x948d82,f);
            m.box(f.at(0,y,17.44),{3.33,2.48,35.3},oxide,f);
            for (double t : {-1.0,1.0})
            {
                m.box(f.at(0,y+t*1.17,17.49),{3.82,0.33,35.8},vermilion,f);
                m.box(f.at(t*1.69,y,17.49),{0.27,0.27,35.2},Coral,f);
                m.rod(f.at(t*1.19,12.68*s,9.84),f.at(t*1.19,7.92*s,15.1),0.36,oxide,8);
            }
            for (int h = 1; h <= 35; h += 3)
            {
                m.box(f.at(0,y,h),{3.97,2.76,0.134},vermilion,f);
                for (double t : {-1.0,1.0})
                    m.box(f.at(-1.93,y+t*1.14,h+0.27),{0.065,0.28,0.37},0x803122,f);
            }
            m.box(f.at(0,y,35.51),{4.2,2.89,0.69},Steel,f);
            m.box(f.at(0,y,36.09),{2.69,2.03,0.73},Iron,f);
            scene.signs.box(f.at(0,y,36.71),{0.36,0.36,0.53},0xff3212,f);
            m.rod(f.at(0,12.5*s,17),f.at(0,-12.5*s,30.0),0.31,vermilion,8);
        }
        for (double h : {15.4,30.8})
        {
            m.box(f.at(0,0,h),{2.75,26.7,1.74},oxide,f);
            for (double z : {h-0.83,h+0.83})
                m.box(f.at(0,0,z),{3.53,26.79,0.18},vermilion,f);
            for (int j = -8; j <= 8; ++j)
                m.box(f.at(0,j*1.41,h),{3.18,0.122,1.56},Coral,f);
            for (int j = -5; j <= 5; ++j)
                m.box(f.at(-1.49,j*2.3,h+1.46),{0.055,0.055,1.1},Steel,f);
            m.box(f.at(-1.49,0,h+1.96),{0.062,24.1,0.075},Steel,f);
        }
        for (int j = -3; j <= 3; ++j)
            scene.signs.box(f.at(0,j*3.35,14.41),{0.61,1.15,0.12},0xffedd5,f);
    }
    for (double s : {-1.0,1.0})
    {
        Point prev;
        for (int i = -11; i <= 39; ++i)
        {
            const double x = 83 + i*165.0/28;
            const double t = i < 0 ? (i+11)/11.0 : i > 28 ? (39-i)/11.0 : (i-14)/14.0;
            const auto f = track.frame(x);
            const double z = (i < 0 || i > 28) ? 0.61+35.48*t : 6.3+29.8*t*t;
            const Point p = f.at(0,12.53*s,z);
            if (i != -11) m.rod(prev,p,0.242,oxide,8);
            m.rod(p-Up*0.35,p+Up*0.24,0.294,Iron,8);
            for (double x0 : {-0.134,0.134})
                m.rod(p+f.forward*x0,f.at(x0,11.86*s,0),0.044,0x8b564b);
            m.box(f.at(0,11.74*s,-0.29),{0.93,1.68,1.28},oxide,f);
            m.box(f.at(0,11.85*s,0.57),{0.71,0.38,0.54},Steel,f);
            prev = p;
        }
    }
    const Point wheel{164,99,39};
    for (int i = 0; i < 36; ++i)
    {
        auto rim = [&](double a) { return wheel + Right*(32*std::cos(a)) + Up*(32*std::sin(a)); };
        const Point a = rim(Tau*i/36), b = rim(Tau*(i+1)/36);
        for (double x : {-1.2,1.2})
        {
            m.rod(a+Forward*x,b+Forward*x,0.24,0xb3bdc1);
            m.rod(wheel+Forward*(x*2),b+Forward*x,0.084,Steel,4);
            m.rod(a+Forward*x,b-Forward*x,0.086,0xdcddd7,4);
        }
        if (i%2 == 0)
        {
            m.box(b-Up,{2.24,3.18,2.52},0x263b45);
            m.box(b-Up*1.87,{2.39,3.28,0.81},i%4 ? Coral : 0xeee9dc);
            m.box(b+Up*0.17,{2.48,3.37,0.31},0xbfc5bd);
        }
    }
    m.box({164,99,-1.8},{24,48,7.6},0x666968);
    for (double s : {-1.0,1.0}) for (double t : {-1.0,1.0})
        m.rod({164+8*t,99+14*s,2},wheel+Forward*3.7*t,0.86,0xb1bcbd,8,0.52);
    m.rod(wheel-Forward*4,wheel+Forward*4,2,Coral,16);
}

void palm(Landscape& scene, Mesh& m, Point p, Random& rng, double h)
{
    const bool shrub = h < 4;
    const Point lean = radial(rng.range(0,Tau))*(h*rng.range(0.065,0.28));
    const Point top = p + Up*h + lean;
    if (!shrub)
    {
        Point prev = p - Up*0.59;
        for (int i = 1; i <= 8; ++i)
        {
            const double t = i/8.0;
            const Point end = p + Up*(h*t) + lean*(t*(1.74-0.74*t));
            const double radius = 0.185-0.066*t;
            m.rod(prev,end,radius+0.032,mix(0x584031,0x967853,rng.range(0.04,0.81)),6,radius);
            prev = end;
        }
        m.rod(top-Up*0.76,top+Up*0.18,0.31,0x484229,7,0.55);
    }
    const double phase = rng.range(0,Tau);
    const int leaves = shrub ? 8 : 16, pieces = shrub ? 2 : 5;
    for (int i = 0; i < leaves; ++i)
    {
        const Point outward = radial(phase+2.4*i);
        const double crown = static_cast<double>(i)/leaves;
        const double length = (shrub ? 1.44 : 4.68)*rng.range(0.76,1.25);
        const Point side = Up.cross(outward)*(length*(shrub ? 0.33 : 0.197));
        const RGB leaf = mix(0x81744b,0xcad691,crown);
        auto edge = [&](double t, double across) {
            const double rise = (0.37+crown*0.82)*t - (0.93-crown*0.37)*t*t;
            const Point axis = top+outward*(length*t*(1-0.42*crown))+Up*(length*rise);
            return Vertex{axis + side*(across+t*t*0.21),mix(leaf,White,t*0.25),{},t,0.5+across*0.5};
        };
        for (int j = 0; j < pieces; ++j)
        {
            const double a = static_cast<double>(j)/pieces, b = static_cast<double>(j+1)/pieces;
            scene.leaves.patch(edge(a,-1),edge(b,-1),edge(b,1),edge(a,1));
        }
    }
}

void outcrop(Mesh& m, Point p, double radius, double h, bool desert, double seed)
{
    constexpr double elevation[]{0,0.15,0.28,0.38,0.52,0.73,0.79,0.89,0.96,1};
    constexpr double cliff[]{1,0.91,0.71,0.69,0.58,0.5,0.51,0.41,0.43,0.37};
    constexpr double coast[]{1,0.93,0.81,0.79,0.68,0.57,0.54,0.39,0.26,0.14};
    constexpr RGB sandstone[]{0x745444,0xbb805b,0xd39665,0x84462e,0xb56942,0xc1744c,0x8a5037,0xce8756,0x965439,0xe7aa6d};
    constexpr RGB granite[]{0x58554b,0x81725e,0xa3957d,0x635c52,0x948673,0x847a63,0x726b53,0x585f3f,0x50582d,0x525e35};
    const int sides = radius > 10 ? 30 : 15;
    const double repeats = std::max(1.0,std::round(Tau*radius/21));
    const double plateau = desert ? 0.16*std::sin(7.5*seed) : 0;
    const double tilt = std::cos(seed*3.28)*0.082;
    auto vertex = [&](int i, int j) {
        const double angle = Tau*i/sides, t = elevation[j];
        const double a = angle + seed + 0.11*t;
        const double ribs = 0.106*std::sin(5*a) + 0.074*std::sin(9*a+2*t) + 0.088*std::cos(3*a+t);
        const double r = (desert ? cliff[j]+plateau*t : coast[j])*radius*(0.81+ribs);
        const double relief = (desert ? 0.024 : 0.081)*std::sin(4*a)+0.013*std::cos(13*a+j)+tilt*std::sin(a);
        const double z = h*t*(1+relief);
        const auto direction = radial(angle);
        const auto normal = (direction+Up*((desert ? 0.16 : 0.36)+0.36*std::cos(2.3*j))).unit();
        const auto color = mix(desert ? sandstone[j] : granite[j],Iron,std::clamp(0.15-ribs,0.,0.55));
        return Vertex{p+direction*r+Up*z+Forward*(radius*t*tilt),color,normal,
                      i*repeats/sides+seed,z/12+seed,Up.cross(direction)};
    };
    for (int i = 0; i < sides; ++i)
    {
        for (int j = 0; j < 9; ++j)
            m.patch(vertex(i,j),vertex(i+1,j),vertex(i+1,j+1),vertex(i,j+1));
        m.tri(p+Up*h,vertex(i,9).pos,vertex(i+1,9).pos,desert ? 0xb07848 : 0x535e38);
    }
}

void ridges(Mesh& stone, Point mid, bool desert)
{
    constexpr int steps = 1536;
    for (int layer = 0; layer < 3; ++layer)
    {
        const double phase = 1.78*layer;
        const double span = (layer*86+103)*(desert ? 1.05 : 0.84);
        auto crest = [&](double q) {
            const double peaks = 0.19*std::sin(q*7)+0.15*std::cos(q*13)+0.083*std::sin(29*q)
                               +0.049*std::sin(57*q)+0.033*std::cos(107*q)+0.018*std::sin(197*q);
            const double fine = 0.01*std::sin(303*q)+0.006*std::sin(531*q);
            return span*(0.67+peaks+0.25*std::sin(3*q)+fine);
        };
        auto point = [&](int i, int row) {
            const double a = i*Tau/steps, t = row/5.0, q = a+phase;
            const double radius = 604 + layer*307 + (147+40*layer)*t + 31*std::sin(8*q) + 13*std::sin(31*q+t);
            const auto ray = radial(a);
            const double z = -9+crest(q)*t;
            const double fold = 0.47*std::cos(q*29+t)+0.22*std::sin(73*q)+0.23*std::cos(107*q+2*t);
            const RGB tint = mix(desert ? 0xba7653 : 0x425e36,desert ? 0x7c412f : 0x747874,t*0.61+fold*0.13+0.13);
            const auto normal = (Up*0.48 - ray + Up.cross(ray)*fold).unit();
            return Vertex{mid+ray*radius+Up*z,tint,normal,i*80.0/steps,z/47};
        };
        for (int i = 0; i < steps; ++i)
            for (int j = 0; j < 5; ++j)
                stone.patch(point(i,j),point(i,j+1),point(i+1,j+1),point(i+1,j));
    }
}

void tower(Landscape& scene, Mesh& m, Point p, double r, double h, Random& rng)
{
    const RGB tint = std::array<RGB,4>{0x9fb0f2,0x39cecc,0xe35b50,0xe2c187}[static_cast<int>(rng.range(0,4))];
    const Point top = p+Up*h;
    const double width = r*1.43, depth = r*1.23;
    m.box(p+Up*(h*0.5),{depth,width,h},0x191f2e);
    const int floors = static_cast<int>(h/3.9);
    for (int side = 0; side < 4; ++side)
    {
        const auto normal = radial(side*Tau/4);
        const auto face = p+normal*((side%2 ? width : depth)*0.5+0.066);
        const double span = (side%2 ? depth : width)*0.48;
        const auto right = normal.cross(Up)*span;
        const auto roof = face+Up*(floors*3.9);
        const RGB light = mix(0xb3cbe3,White,rng.range(0,1));
        scene.buildings.card(roof-right,roof+right,face+right,face-right,light,rng.range(0,1),0,
                             std::round(span)/16,floors/8.0);
        for (double t : {-1.0,0.0,1.0})
            m.box(face+right*t+Up*(h*0.5),{0.31,0.31,h},0x333a43);
        if (side%2==0 && h > 95)
            scene.signs.box(face+right+Up*(h*0.69),{0.26,0.26,h*0.59},tint);
    }
    for (int i = 7; i < floors; i += 8)
        m.box(p+Up*(i*3.9),{depth+0.94,width+0.94,0.56},Iron);
    m.box(top,{depth*0.76,width*0.66,6.54},0x282b31);
    m.box(top+Up*3.42,{depth*0.54,width*0.43,4.35},0x384051);
    scene.signs.box(top,{depth+0.33,width+0.33,0.29},tint);
    if (h > 117)
    {
        m.rod(top,top+Up*19,0.33,Steel,6,0.096);
        scene.signs.box(top+Up*19.1,{0.47,0.47,0.52},0xff3719);
    }
}

void coast(Landscape& scene, const Track& track)
{
    const bool ridge = track.id == 1;
    const int count = static_cast<int>(std::ceil(track.length/3.8));
    const int tiles = static_cast<int>(std::round(track.length/14));
    for (double side : {-1.0,1.0})
    {
        auto vertex = [&](int i, int j) {
            const double t = static_cast<double>(i)/count, distance = t*track.length;
            const Frame f = track.frame(distance);
            const double a = t*Tau+side;
            const double surf = 0.57*std::sin(a*29)+0.34*std::cos(a*67)+0.18*std::cos(a*167+j);
            const double width = 18+5*std::sin(a*11)+4*surf;
            const double opening = ridge ? 1.0 : std::min(1.0,std::max((40-distance)/29,(distance-305)/31));
            const double bank = std::array{0.,0.16,0.42,0.73,1.}[j];
            Point p = f.at(0,side*(9.52+bank*width),0);
            const double top = p.z - 1.14 + bank*(ridge ? 3.6 : 1.8)*surf;
            p.z = -4.9+(top+4.9)*std::max(0.0,opening)*std::array{1.,1.,0.96,0.66,0.}[j];
            const RGB tint = ridge ? mix(0x9a5b3b,0xe8ad71,bank) : mix(0x585638,0xbab091,bank);
            return Vertex{p,tint,{},t*tiles,bank*side};
        };
        for (int i = 0; i < count; ++i)
            for (int j = 0; j < 4; ++j)
                scene.stone.patch(vertex(i,j),vertex(i+1,j),vertex(i+1,j+1),vertex(i,j+1));
    }
}

void cactus(Mesh& m, Point p, Random& rng)
{
    const double h = rng.range(2.2,6.5);
    const auto axis = radial(rng.range(0,Tau));
    constexpr RGB sage = 0x455636;
    m.rod(p-Up*0.45,p+Up*h,0.24,sage,8,0.174);
    m.rod(p+Up*h,p+Up*(h+0.17),0.174,sage,8,0.036);
    for (double side : {-1.0,1.0})
    {
        Point base = p+Up*(h*rng.range(0.3,0.59)), elbow = base+axis*(0.57*side);
        Point joint = elbow+axis*(0.27*side)+Up*0.34, end = joint+Up*rng.range(0.52,1.84);
        m.rod(base,elbow,0.147,sage);
        m.rod(elbow,joint,0.144,sage);
        m.rod(joint,end,0.144,sage,6,0.111);
        m.rod(end,end+Up*0.11,0.111,sage,6,0.028);
    }
}

void boat(Mesh& m, Point p, Random& rng)
{
    const Frame f = Frame{p}.turned(rng.range(0,Tau));
    m.box(f.at(0,0,0.41),{9.6,3.2,1.05},0x284556,f);
    m.box(f.at(0,0,1.1),{9.73,3.27,0.33},PaintLine,f);
    m.box(f.at(-0.6,0,1.49),{4.3,2.54,0.81},Steel,f);
    m.box(f.at(-0.6,0,1.96),{4.5,2.62,0.19},White,f);
    m.rod(p,f.at(0,0,16.4),0.074,Steel,6,0.044);
    for (double s : {-1.,1.})
    {
        const Point sail = f.at(0,0,s < 0 ? 16.1 : 13.32);
        const Point edge = f.at(s*4.68,0.27,2.29), fold = f.at(s*2.72,0.94,2.25);
        const RGB color = s < 0 ? PaintLine : 0xcc6e42;
        m.tri(sail,f.at(0,0,2.14),fold,color);
        m.tri(sail,fold,edge,mix(color,Iron,0.14));
        m.rod(sail,f.at(4.61*s,0,1.2),0.019,Iron,3);
    }
}
}

Landscape buildTrack(const Track& track, int weather, const std::vector<Landmark>& props)
{
    const int id = track.id;
    Random rng{5891u + static_cast<std::uint32_t>(id)*57u};
    Landscape result;
    result.horizon = skyDome(track,weather);
    road(result,track);
    if (id == 0) bridge(result,track);
    if (id != 2) coast(result,track);
    const RGB ground = std::array<RGB,3>{0x075460,0x9d6841,0x0a1520}[id];
    for (Point point : {Point{-1900,-1900,-4},Point{1900,-1900,-4},Point{1900,1900,-4},
                        Point{-1900,-1900,-4},Point{1900,1900,-4},Point{-1900,1900,-4}})
        result.water.vertices.push_back({point,ground,Up,point.x/31,point.y/14});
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
        auto& base = result.sections.back();
        base.box(f.center-Up*0.54,{prop.footprint*1.35,prop.footprint*2.02,1.16},0x737370,f);
        for (double dx : {-0.53,0.53})
            for (double dy : {-0.83,-0.29,0.29,0.83})
            {
                const Point at = f.at(dx*prop.footprint,dy*prop.footprint,-0.77);
                base.rod(at,at-Up*50,0.82,0x64635e,8);
            }
    }
    for (int i = 0; i * 10.5 < track.length; ++i)
    {
        if (i%18 == 0) result.sections.emplace_back();
        Mesh& m = result.sections.back();
        const double d = i*10.5;
        const Frame f = track.frame(d);
        const bool span = !id && d > 43 && d < 310;
        const bool tunnel = (id == 2 && d > 275 && d < 456) || (id == 1 && d > 942 && d < 1062);
        const RGB light = id == 2 ? (i%4 ? 0xb1ddff : Rose) : 0xffc582;
        if (tunnel)
        {
            m.box(f.at(0,0,10.56),{14.58,30,1.31},0x3b3b42,f);
            m.box(f.at(0,0,9.52),{0.72,26.4,0.82},Iron,f);
            result.signs.box(f.at(0,0,9.09),{0.41,16.3,0.086},light,f);
            if (i%2 == 0) result.lights.push_back({f.at(0,i%4 ? 3.1 : -3.1,8.75),light});
            for (double y : {-8.5,-6.5,6.5,8.5}) m.box(f.at(0,y,9.7),{12.6,0.24,0.42},Steel,f);
        }
        for (double s : {-1.0,1.0})
        {
            if (tunnel)
            {
                m.box(f.at(0,s*14.14,4.22), {14.88,2.0,11.58},0x595956,f);
                m.box(f.at(0,s*12.79,4.5),{0.72,0.68,9.81},Steel,f);
                m.rod(f.at(0,s*12.56,5.89),f.at(0,s*9.51,9.48),0.31,Steel);
                result.signs.box(f.at(0,s*12.32,3.32),{0.23,0.12,5.55},light,f);
                result.signs.box(f.at(0,s*12.34,1.84),{10.54,0.14,0.057},light,f);
                continue;
            }
            if (span) continue;
            if (i%9 == 0)
            {
                m.rod(f.at(0,12.6*s,-1.65),f.at(0,12.6*s,7.81),0.075,Steel,6,0.046);
                panel(result.panels,f.at(0,12.6*s,2.64),f.at(0,12.6*s,7.74),
                      f.at(0.36,13.51*s,7.6),f.at(0.36,13.51*s,2.92),i%2);
            }
            if (id == 2 ? i%3 == 1 : i%4 == 2)
            {
                m.rod(f.at(0,11.74*s,-0.72),f.at(0,11.74*s,7),0.117,Steel,8,0.079);
                m.rod(f.at(0,11.74*s,7),f.at(0,9.85*s,8.2),0.077,Steel);
                m.rod(f.at(0,11.74*s,6.12),f.at(0,10.54*s,7.71),0.043,Steel);
                m.box(f.at(0,9.47*s,8.2),{0.48,1.44,0.18}, Iron,f);
                const RGB bulb = id == 2 ? ((i/12)%2 ? 0xaad9ff : 0xffd1a4) : White;
                result.signs.box(f.at(0,9.47*s,8.07),{0.38,1.27,0.068},bulb,f);
                if (id == 2) result.lights.push_back({f.at(0,9.47*s,7.99),bulb});
            }
            Point p = f.at(0,s*rng.range(19,26),-1.2);
            if (!clear(p,5.9)) continue;
            const Point bottom{p.x,p.y,-5};
            if (id == 0)
            {
                p.z += 0.87*std::sin(4.7*i+2*s);
                outcrop(result.stone,bottom,5.49+1.23*std::sin(1.86*i+s),p.z+5,false,i*1.7+s);
                if (rng.range(0,1) < 0.65) palm(result,m,p,rng,rng.range(6.5,15.5));
                palm(result,m,p-Up*0.7,rng,2.19+0.76*std::sin(i*2.41));
            }
            else if (id == 1)
            {
                outcrop(result.stone,bottom,6.7,p.z+5,true,i*1.7+s);
                if (i%4==0) cactus(m,p,rng);
                for (int j = 0; j < 11; ++j)
                {
                    const Point dir = radial(j*2.4);
                    m.tri(p-Up*0.37,p+dir*0.77+Up*rng.range(0.05,1.12),
                          p+dir.cross(Up)*0.22,0x756839);
                }
            }
            else if (id == 2 && i%3 == 0)
            {
                tower(result,m,bottom,6.1,p.z+7+rng.range(4,21),rng);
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
        if (id == 1)
        {
            const double height = rng.range(0.82,2.56)*radius;
            outcrop(result.stone,p,radius,height,true,i*2.41);
            for (int j = 0; j < 2; ++j)
                outcrop(result.stone,p+radial(i*2.1+j*2.4)*(radius*0.58),radius*0.39,
                        height*(0.48+0.27*std::cos(i*1.61+j*3)),true,i*0.93+j);
        }
        else if (id == 2) tower(result,m,p,radius,rng.range(32,153),rng);
        else if (i%3 == 0) boat(m,p,rng);
        else
        {
            const double h = radius*rng.range(0.23,0.81);
            outcrop(result.stone,p,radius,h,false,i*2.41);
            for (int j = 0; j < 3; ++j)
                palm(result,m,p+Up*(h*0.92)+radial(2.4*j)*(0.11*radius),rng,rng.range(6,12.5));
        }
    }
    Point mid = (track.low+track.high)*0.5;
    mid.z = 0;
    if (id != 2) ridges(result.stone,mid,id==1);
    else for (int i = 0; i < 64; ++i)
    {
        if (i%12 == 0) result.sections.emplace_back();
        Point p = mid + radial(Tau*i/64)*rng.range(634,780);
        p.z = -7;
        tower(result,result.sections.back(),p,34,rng.range(72,235),rng);
    }
    return result;
}
}
