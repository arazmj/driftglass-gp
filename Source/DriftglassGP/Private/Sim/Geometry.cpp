#include "Geometry.h"

#include <algorithm>

namespace dg
{
RGB mix(RGB a, RGB b, double t)
{
    RGB result = 0;
    for (int i : {0, 8, 16})
    {
        const double x = (a >> i) & 255, y = (b >> i) & 255;
        result |= static_cast<RGB>(x + (y-x)*t) << i;
    }
    return result;
}

void Mesh::tri(Point a, Point b, Point c, RGB color)
{
    vertices.insert(vertices.end(), {{a, color}, {b, color}, {c, color}});
}

void Mesh::quad(Point a, Point b, Point c, Point d, RGB color)
{
    fade(a,b,c,d,color,color);
}

void Mesh::fade(Point a, Point b, Point c, Point d, RGB first, RGB last)
{
    patch({a,first},{b,first},{c,last},{d,last});
}

void Mesh::patch(Vertex a, Vertex b, Vertex c, Vertex d)
{
    vertices.insert(vertices.end(), {a,b,c,a,c,d});
}

void Mesh::card(Point a, Point b, Point c, Point d, RGB color, double u, double v, double width, double height)
{
    patch({a,color,{},u,v},{b,color,{},u+width,v},{c,color,{},u+width,v+height},{d,color,{},u,v+height});
}

void Mesh::box(Point p, Point size, RGB color, Frame basis)
{
    const Point x = basis.forward*(size.x*0.5), y = basis.right*(size.y*0.5), z = basis.up*(size.z*0.5);
    const Point a = p-x-y, b = p+x-y, c = p+x+y, d = p-x+y;
    quad(a-z, b-z, b+z, a+z, mix(color, Ink, 0.11));
    quad(b-z, c-z, c+z, b+z, color);
    quad(c-z, d-z, d+z, c+z, mix(color, Ink, 0.08));
    quad(d-z, a-z, a+z, d+z, color);
    quad(a+z, b+z, c+z, d+z, mix(color, White, 0.04));
    quad(a-z, d-z, c-z, b-z, mix(color, Ink, 0.25));
}

void Mesh::rod(Point a, Point b, double r, RGB color, int sides, double endRadius)
{
    const auto axis = (b-a).unit();
    const auto side = axis.cross(std::abs(axis.z) < 0.9 ? Up : Right).unit();
    const auto normal = axis.cross(side);
    if (endRadius < 0) endRadius = r;
    Point prev = side;
    for (int i = 1; i <= sides; ++i)
    {
        const double angle = Tau*i/sides;
        const Point next = side*std::cos(angle) + normal*std::sin(angle);
        if (endRadius == 0) tri(a+prev*r, a+next*r, b, color);
        else
        {
            quad(a+prev*r, a+next*r, b+next*endRadius, b+prev*endRadius, color);
            tri(b, b+prev*endRadius, b+next*endRadius, color);
        }
        tri(a, a+next*r, a+prev*r, color);
        prev = next;
    }
}

Mesh plate(int model)
{
    constexpr double mount[]{-2.373,-2.437,-2.238};
    const double x = mount[model];
    Mesh m;
    m.card({x,-0.21,0.443},{x,0.21,0.443},{x,0.21,0.338},{x,-0.21,0.338},
           0xffffff,1538./2048,(514.+84*model)/1024,332./2048,80./1024);
    return m;
}

Mesh jets(int model)
{
    Mesh m;
    constexpr Point pipes[]{{-2.345,0.758,0.285},{-2.425,0.640,0.285},{-2.226,0.637,0.295}};
    for (double sign : {-1.0, 1.0})
    for (int pipe = 0; pipe < (model ? 2 : 1); ++pipe)
    {
        Point p = pipes[model];
        p.y = sign*(p.y+pipe*0.151);
        p.x += pipe*0.022;
        for (int i = 0; i < 3; ++i)
        {
            const Point edge = (Right*std::cos(Tau*i/6) + Up*std::sin(Tau*i/6))*(model ? 0.097 : 0.149);
            const Point tip = p - Forward*(i == 1 ? 0.26 : 0.72-0.16*pipe);
            m.card(p+edge,tip+edge*1.45,tip-edge*1.45,p-edge,i == 1 ? 0xffbb79 : 0x72aaff,0.002,0.502,0.496,0.496);
        }
    }
    return m;
}

Mesh wake(double axle, double side)
{
    Mesh m;
    for (double sign : {-1.0,1.0})
    {
        const Point contact{axle-0.18,sign*side,0.01};
        for (int i = 0; i < 3; ++i)
        {
            const Point from = contact-Forward*(i*0.84);
            const Point to = from-Forward*(2.6+1.2*i)+Right*(sign*(0.42+i*0.28));
            const Point spread = Right*(0.64+0.21*i);
            m.card(from-spread*0.24,to-spread+Up*(1.26+i*0.26),to+spread+Up*(0.34+i*0.07),
                   from+spread*0.24,White,0.502,0.002,0.496,0.496);
            m.card(from+Up*0.32,to+Up*(1.52+0.23*i),to,from,White,0.502,0.002,0.496,0.496);
        }
    }
    return m;
}

Frame carFrame(const Track& track, double distance, double offset, double yaw)
{
    Frame f = track.frame(distance);
    f.center = f.at(0, offset, 0.016);
    return f.turned(yaw);
}

View camera(const Track& track, const Car& car, int style, bool split, bool motion)
{
    const Frame pivot = track.frame(car.distance);
    const double yaw = car.visualYaw() * (style == 2 ? 0.55 : 0.25);
    const Frame pose = carFrame(track, car.distance, car.offset, yaw);
    const double extra = split && style != 2 ? 1 : 0;
    const double height = std::array{2.46, 4.97, 1.55}[style] + 0.57*extra;
    const double rear = std::array{6.92, 8.99, -0.83}[style] + 1.52*extra;
    const double look = std::array{8.4, 7.2, 15.0}[style];
    const double speed = std::min(car.speed/74.0, 1.18);
    Point eye = pose.at(-rear, 0, height);
    Point up = pivot.up;
    double fov = std::array{51.5,54.0,68.0}[style] + (split ? 9.0 : 0.0);
    if (motion)
    {
        fov += speed*7 + (car.boosting ? 5 : 0);
        up = (up + pose.right*(car.steer * speed * 0.024)).unit();
        if (car.impact > 0.26) eye.z += std::sin(car.impact*114)*(car.impact-0.26)*0.53;
    }
    const Point target = track.frame(car.distance+look).at(0, car.offset*0.95, style == 0 ? 0.43-0.43*extra : 0.59);
    return {eye, target + pivot.right*(yaw*look), up, fov};
}

View showroom(const Frame& pose, double time, bool garage)
{
    const double angle = garage ? time*0.37 + 0.68 : 0.69 + 0.22*std::sin(time*0.25);
    const Point eye = pose.at(-std::cos(angle)*8.45, std::sin(angle)*8.45, 1.68 + std::sin(time*0.51)*0.20);
    const Point aim = pose.at(0,0,0.83);
    return {eye, aim - Up.cross(aim-eye).unit()*1.88, Up, 36.0};
}

View introduction(const Track& track, const Car& car, double elapsed, bool split)
{
    const auto f = carFrame(track, car.distance, car.offset, 0);
    const double side = car.slot % 2 ? -1.0 : 1.0;
    const double wide = split ? 15 : 0;
    if (elapsed < 2)
        return {track.frame(-62 + elapsed*11).at(0,-10 + 6*elapsed,16 - 4*elapsed),
                track.frame(-3).center, Up, 43.0+wide};
    if (elapsed < 4)
    {
        const double a = (elapsed-2)*0.43 + 0.23;
        return {f.at(4.9*std::cos(a),side*4.9*std::sin(a),0.61 + a*0.55),f.at(0.5,0,0.75),Up,33+wide};
    }
    const double t = (elapsed-4)/(IntroDuration-4);
    const auto chase = camera(track,car,0,split,false);
    return {f.at(-4.6,side*2.8,1.09).lerp(chase.position,t),f.at(0,0,0.72).lerp(chase.target,t),
            Up.lerp(chase.up,t).unit(),std::lerp(39+wide,chase.verticalFov,t)};
}

View broadcast(const Track& track, const Car& car, double elapsed)
{
    const auto f = carFrame(track, car.distance, car.offset, 0);
    // Hold a side for an entire camera cycle, including centerline crossings.
    const double side = (car.slot + static_cast<int>(elapsed/16))%2 ? -1.0 : 1.0;
    const double t = std::fmod(elapsed, 16.0);
    if (t < 4)
        return {track.frame(car.distance + 20 - t*3.6).at(0,side*8.7,1.2+t*0.54),
                f.at(0,0,0.76),Up,27 + 2.8*t};
    if (t < 8)
    {
        // Lift over the car as the rail takes away lateral clearance. Blend the
        // camera up vector toward the track axis to avoid a vertical look-at flip.
        const double outward = car.offset*side;
        const double lift = std::clamp((outward - 2.7)/6.0,0.0,1.0);
        const double lane = std::clamp(car.offset + side*6.18,-9.34,9.34);
        const double ahead = -4.3 + (t-4)*2;
        const auto eye = track.frame(car.distance+ahead).at(0,lane,1.08 + (t-4)*0.15 + lift*6.26);
        return {eye,f.at(0,0,0.79),(Up - f.right*(side*lift)).unit(),40 + lift*9};
    }
    if (t < 12)
        return {track.frame(car.distance-21+(t-8)*2).at(0,-side*6.8,8.15),f.at(3,0,0.61),Up,38};
    const double lane = std::clamp(car.offset + side*1.81,-9.18,9.18);
    return {track.frame(car.distance-7.6).at(0,lane,1.62),f.at(0.75,0,0.91),Up,44};
}
}
