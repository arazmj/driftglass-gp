#include "Scene.h"

#include <algorithm>
#include <map>

namespace gp
{
namespace
{
using dg::Point;
using gpu::Surface;
float4 vector(Point p, float w = 0)
{
    return {float(p.x),float(p.y),float(p.z),w};
}

float4 linear(dg::RGB rgb)
{
    float4 value{float(rgb>>16),float((rgb>>8)&255),float(rgb&255),255};
    return value * value / (255*255);
}

float4x4 transform(const dg::Frame& pose)
{
    return {vector(pose.forward),vector(pose.right),vector(pose.up),vector(pose.center,1)};
}

float4 axis(Point direction, Point center)
{
    return vector(direction, -direction.dot(center));
}

float4x4 projection(Point eye, Point forward, Point right, Point up, double sx, double sy)
{
    constexpr double near = 0.10, far = 3800;
    float4 z = axis(forward,eye);
    float4 depthRow = (z - float4{0,0,0,near}) * float(far/(far-near));
    return float4x4{axis(right*(1/sx), eye),axis(up*(1/sy), eye),depthRow,z}.transposed();
}

float4x4 lightProjection(Point focus, Point sun, int resolution)
{
    const Point x = sun.cross(dg::Up).unit(), y = sun.cross(x);
    constexpr double radius = 53;
    auto row = [=](Point dir) {
        auto value = axis(dir*(1/radius),focus);
        // Tie the moving shadow volume to whole texels to avoid crawling at speed.
        value.w = std::round(value.w*resolution/2)*2/resolution;
        return value;
    };
    float4 z = axis(sun*(-1.0/460),focus);
    z.w += 0.5;
    return float4x4{row(x),row(y),z,float4{0,0,0,1}}.transposed();
}

packed_float3 pack(Point p) { return {float(p.x),float(p.y),float(p.z)}; }

gpu::Vertex vertex(const dg::Vertex& source, Point face, Surface material)
{
    Point n = source.normal.dot(source.normal) > 0.1 ? source.normal : face;
    if (n.dot(n) < 0.1) n = dg::Up;
    Point t = source.tangent;
    if (t.dot(t) < 0.1) t = (std::abs(n.y) < 0.95 ? dg::Right : dg::Up).cross(n).unit();
    const auto p = source.pos;
    float2 uv{float(source.u),float(source.v)};
    if (material == Surface::Structure)
        uv = {float(std::abs(n.x) > 0.72 ? p.y : p.x)/3.2f,float(std::abs(n.z) > 0.72 ? p.y : p.z)/3.2f};
    if (material == Surface::Glass || material == Surface::Paint || material == Surface::Carbon)
        uv = {float(p.y - p.x*0.68),float(p.z + p.x*0.39)};
    return {pack(p),pack(n),uv,pack(t),source.color};
}

struct Visibility
{
    Point eye, forward, right, up, focus;
    double sx, sy;
    bool visible(Point center, double radius) const
    {
        Point p = center-eye;
        const double d = p.dot(forward);
        return d > -radius && std::abs(p.dot(right)) <= d*sx+radius*std::sqrt(1+sx*sx) &&
               std::abs(p.dot(up)) <= d*sy+radius*std::sqrt(1+sy*sy);
    }
};

}

void Scene::mesh(const Upload& upload, Group& group, const dg::Mesh& data, Surface kind)
{
    if (data.vertices.empty()) return;
    std::map<std::pair<int,int>,std::vector<gpu::Vertex>> chunks;
    if (!data.indices.empty())
    {
        auto& vertices = chunks[{0,0}];
        vertices.reserve(data.vertices.size());
        for (const auto& source : data.vertices) vertices.push_back(vertex(source,source.normal,kind));
    }
    else
    {
        // Cull the large procedural road and scenery by tile. Keep distant
        // ridgelines together and preserve all per-face normals and UV seams.
        for (size_t i = 0; i < data.vertices.size(); i += 3)
        {
            auto* v = data.vertices.data()+i;
            const Point p = v[0].pos;
            const bool tile = street ? data.vertices.size()>12000 :
                                      data.vertices.size() > 28000 && std::hypot(p.x-100,p.y-200) < 520;
            double cell = street ? 192 : 96;
            auto& vertices = chunks[tile ? std::pair{int(std::floor(p.x/cell)),int(std::floor(p.y/cell))} :
                                            std::pair{-99,-99}];
            const Point face = (v[1].pos-p).cross(v[2].pos-p).unit();
            for (int j = 0; j < 3; ++j) vertices.push_back(vertex(v[j],face,kind));
        }
    }
    for (auto& [cell, vertices] : chunks)
    {
        Point lo{1e8,1e8,1e8}, hi{-1e8,-1e8,-1e8};
        for (const auto& v : vertices)
        {
            const auto p = v.position;
            lo = {std::min(lo.x,double(p.x)),std::min(lo.y,double(p.y)),std::min(lo.z,double(p.z))};
            hi = {std::max(hi.x,double(p.x)),std::max(hi.y,double(p.y)),std::max(hi.z,double(p.z))};
        }
        group.push_back({upload(vertices,data.indices),kind,(lo+hi)*0.5,(hi-lo).length()*0.5});
    }
}

void Scene::part(const Upload& upload, Group& group, const dg::Part& data)
{
    constexpr Surface finishes[]{gpu::Body,gpu::Paint,gpu::Glass,gpu::Rubber,gpu::Carbon,gpu::Alloy,
                                 gpu::Chrome,gpu::Lamp,gpu::Brake};
    static_assert(std::size(finishes) == static_cast<size_t>(dg::Finish::Brake)+1);
    for (const auto& [kind, surface] : data.surfaces)
        mesh(upload,group,surface,finishes[static_cast<int>(kind)]);
}

void Scene::loadModels(const Upload& upload)
{
    for (int i = 0; i < dg::Models; ++i)
    {
        const auto& model = assets.cars[i];
        auto& car = models[i];
        for (int j = 0; j < 5; ++j) part(upload,car.parts[j],model.parts[j]);
        mesh(upload,car.parts[0],dg::plate(i),gpu::Printed);
        mesh(upload,car.contact,model.contactPatch(),gpu::Contact);
        const auto& wheel = model.parts[4].pivot;
        mesh(upload,car.spray,dg::wake(wheel.x,wheel.y),gpu::Spray);
        mesh(upload,car.jets,dg::jets(i),gpu::Exhaust);
    }
    for (int i = 0; i < 4; ++i) part(upload,props[i],assets.props[i].parts[0]);
}

void Scene::loadTrack(const dg::Track& track, const Upload& upload)
{
    if (!street && course == track.id) return;
    street = false;
    terrain.clear();
    for (auto& pair : signals) pair.clear();
    landmarks = dg::placeProps(track,assets.props[track.id],assets.props[3]);
    auto sceneData = dg::buildTrack(track,0,landmarks);
    fixtures = std::move(sceneData.lights);
    mesh(upload,terrain,sceneData.water,track.id == 1 ? gpu::Terrain : gpu::Water);
    mesh(upload,terrain,sceneData.asphalt,gpu::Road);
    mesh(upload,terrain,sceneData.stone,gpu::Terrain);
    mesh(upload,terrain,sceneData.leaves,gpu::Foliage);
    mesh(upload,terrain,sceneData.buildings,gpu::Windows);
    mesh(upload,terrain,sceneData.panels,gpu::Printed);
    mesh(upload,terrain,sceneData.signs,gpu::Sign);
    mesh(upload,terrain,sceneData.fence,gpu::Fence);
    for (auto& section : sceneData.sections) mesh(upload,terrain,section,gpu::Structure);
    for (int i = 0; i < 3; ++i) mesh(upload,signals[i],sceneData.signals[i],gpu::Signal);
    course = track.id;
}

#ifdef DGP_WORLD
void Scene::loadWorld(const dg::Landscape& scene, const Upload& upload)
{
    street = true;
    course = 0;
    terrain.clear();
    fixtures.clear();
    landmarks.clear();
    for (auto& group : signals) group.clear();
    mesh(upload,terrain,scene.water,gpu::Water);
    mesh(upload,terrain,scene.asphalt,gpu::Road);
    mesh(upload,terrain,scene.stone,gpu::Terrain);
    mesh(upload,terrain,scene.leaves,gpu::Canopy);
    mesh(upload,terrain,scene.buildings,gpu::Facade);
    mesh(upload,terrain,scene.panels,gpu::Printed);
    mesh(upload,terrain,scene.signs,gpu::Sign);
    for (const auto& section : scene.sections) mesh(upload,terrain,section,gpu::Structure);
}
#endif

ViewSize viewSize(int w, int h, const Game& game, bool lowPower)
{
    const int views = game.split() ? 2 : 1;
    double scale = 1;
    if (game.detail == 0)
    {
        const double budget = game.split() ? 1180000 : lowPower ? 1440000 : 2073600;
        scale = std::min(1.0,std::sqrt(budget / (double(w)*h)));
    }
    else if (game.detail == 2) scale = std::min(0.72,std::sqrt(930000.0 / (double(w)*h)));
    return {std::max(1,int(std::round(w*scale/views))),std::max(1,int(std::round(h*scale))),
            game.detail == 2 ? 768 : game.split() || lowPower ? 1280 : 2048};
}

std::vector<Draw> Scene::draws(gpu::Frame& f, const Game& game, const std::vector<dg::Car>& cars,
                               int player, ViewSize size)
{
    const auto lens = game.view(cars,player);
    Point front = (lens.target-lens.position).unit();
    Point right = lens.up.cross(front).unit(), up = front.cross(right);
    const double sy = std::tan(lens.verticalFov*dg::Tau/720);
    const double sx = sy * size.width/size.height;
    const Point focus = lens.position + front*23;
    const double yaw = (street ? -131.0 : dg::SunYaw)*dg::Tau/360;
    const double angle = (street ? 40. : dg::SunElevation[course])*dg::Tau/360;
    const Point sun{std::cos(angle)*std::cos(yaw),std::cos(angle)*std::sin(yaw),std::sin(angle)};
    f = {};
    f.projection = projection(lens.position,front,right,up,sx,sy);
    f.eye = vector(lens.position);
    f.forward = vector(front);
    f.right = vector(right*sx);
    f.up = vector(up*sy);
    f.light = lightProjection(focus,sun,size.shadow);
    f.sun = vector(sun);
    f.course = street ? 3 : course;
    f.weather = game.options.weather;
    f.shadows = 1;
    f.time = float(game.time);
    f.motion = game.motion;
    f.speed = game.driving() ? float(cars[game.page == Page::Replay ? game.follow : game.seat(player)].speed) : 0;
    const bool night = course == 2, rain = f.weather == 1;
    f.sunlight = linear(night ? 0xbad4ff : rain ? 0xe2efff : course == 1 ? 0xffbf85 : 0xffe7ca)
                 * (night ? 0.61f : 1.78f) * (rain ? 0.4f : 1.f);
    f.fog = linear(night ? 0x29365e : rain ? 0x82929e : course == 1 ? 0xd09469 : street ? 0x82a2ad : 0x89afbf);
    f.fog.w = f.weather == 2 ? 0.0098 : rain ? 0.0046 : street ? 0.00048 : 0.00143;
    if (!fixtures.empty())
    {
        std::partial_sort(fixtures.begin(),fixtures.begin()+std::min<size_t>(6,fixtures.size()),fixtures.end(),
            [focus](const auto& a, const auto& b) {
                return (a.position-focus).length() < (b.position-focus).length();
            });
        for (const auto& lamp : fixtures)
        {
            if (f.fixtureCount == 6 || (lamp.position-focus).length() > 83) break;
            f.fixture[f.fixtureCount] = vector(lamp.position);
            f.bulb[f.fixtureCount++] = linear(lamp.color);
        }
    }
    if (night || f.weather)
        for (const auto& car : cars)
        {
            const auto pose = dg::carFrame(game.track(),car.distance,car.offset,car.visualYaw());
            if (car.retired || (pose.center-focus).length() > 80) continue;
            f.car[f.carCount] = vector(pose.center,car.braking ? 2.6f : 0);
            f.heading[f.carCount++] = vector(pose.forward);
        }
    const Visibility view{lens.position,front,right,up,focus,sx,sy};
    std::vector<Draw> list;
    list.reserve(480);
    auto add = [&](const Group& group, const dg::Frame& pose, dg::RGB paint = 0xffffff, float energy = 0,
                   float opacity = 1, bool ghost = false) {
        for (const auto& batch : group)
        {
            const auto center = pose.at(batch.center.x,batch.center.y,batch.center.z);
            const auto kind = ghost ? gpu::Ghost : batch.material;
            const bool visible = view.visible(center,batch.radius);
            const bool casts = (kind < gpu::Fence || kind > gpu::Ghost) && kind != gpu::Water && kind != gpu::Windows &&
                               kind != gpu::Road && kind != gpu::Sign && (center-view.focus).length() < 105+batch.radius;
            if (!visible && !casts) continue;
            const dg::RGB tint = kind == gpu::Paint || kind == gpu::Signal ? paint : 0xffffff;
            list.push_back({batch.buffer,{transform(pose),linear(tint),kind,energy,opacity,float(game.time)},visible,casts});
        }
    };
    add(terrain,{});
    for (const auto& place : landmarks) add(props[place.model],place.frame);
    const double clock = game.race() ? game.race()->clock : -5;
    for (int i = 0; i < 3; ++i)
    {
        const bool active = clock >= i-3 && clock < 2.5;
        add(signals[i],{},!active ? 0x24333a : clock >= 0 ? 0x24ff6f : 0xff1a09,active ? 7:0);
    }
    auto vehicle = [&](const dg::Car& car, bool ghost) {
        const auto pose = dg::carFrame(game.track(),car.distance,car.offset,car.visualYaw());
        const Point offset = pose.center-view.eye;
        if (car.retired || offset.length() > 505) return;
        if (!ghost && game.page == Page::Race && !game.camera[player] && game.race()->intro == 0 &&
            car.slot != game.seat(player) && std::abs(offset.dot(view.right)) < 1.56 &&
            std::abs(offset.dot(view.forward)-0.5) < 3.22) return;
        const auto& carModel = models[car.driver.model];
        const auto& parts = assets.cars[car.driver.model].parts;
        if (!ghost) add(carModel.contact,pose,0xffffff,0.26f,0.82f);
        const double pitch = car.braking ? -0.026 : car.boosting ? 0.018 : 0;
        dg::Frame body = pose;
        body.forward = (pose.forward+pose.up*pitch).unit();
        body.right = (pose.right-pose.up*(car.steer*car.speed*0.00067)).unit();
        body.up = body.forward.cross(body.right).unit();
        add(carModel.parts[0],body,dg::Paints[car.driver.paint],car.braking ? 10.f : 0.45f,1,ghost);
        const double spin = car.distance/std::max(0.2,parts[1].pivot.z);
        for (int i = 1; i <= 4; ++i)
        {
            const auto p = parts[i].pivot;
            auto wheel = pose.turned(i < 3 ? car.steer*0.297 : 0);
            wheel.center = pose.at(p.x,p.y,p.z);
            wheel.forward = wheel.forward*std::cos(spin)-pose.up*std::sin(spin);
            wheel.up = wheel.forward.cross(wheel.right);
            add(carModel.parts[i],wheel,0xffffff,0,1,ghost);
        }
        if (!ghost && car.boosting && car.speed > 2) add(carModel.jets,body,0xffffff,4.5,0.83);
        const bool skid = car.drift > 0.06 || car.impact > 0.23;
        if (!ghost && car.speed > 10 && game.motion && (skid || game.options.weather == 1))
            add(carModel.spray,pose,0xffffff,course == 2 ? 0.24 : 0.57,
                std::min(1.,(car.speed-10)/46)*(skid ? 0.52 : 0.26));
    };
    for (const auto& car : cars) vehicle(car,false);
    if (!street && game.mode == dg::Mode::Trial && game.page == Page::Race && game.ghost.best)
    {
        const double t = game.race()->clock-cars[0].lapStart;
        const auto p = game.ghost.sample(t);
        if (t > 0 && t < game.ghost.best && std::abs(p.distance-game.track().wrap(cars[0].distance)) > 3.0)
        {
            dg::Car car;
            car.driver.model = game.ghost.model;
            car.distance = p.distance;
            car.offset = p.lane;
            car.angle = p.yaw;
            vehicle(car,true);
        }
    }
    return list;
}

}
