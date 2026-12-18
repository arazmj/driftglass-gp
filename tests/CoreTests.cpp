#include "Test.h"
#include "Ghost.h"
#include "Model.h"
#include "Replay.h"
#include "Synth.h"
#include <algorithm>
#include <fstream>
#include <set>

using namespace dg;

static void raceTests()
{
    const Driver pilot{"Jet", 0, 0};
    const Driver rival{"Ace", 1, 2};
    for (int course = 0; course < CourseCount; ++course)
    {
        Race race({course, 3, 1}, Mode::Circuit, {pilot});
        const Track& track = race.track;
        REQUIRE(std::abs(track.length - std::array{1985,2200,2196}[course]) < 1.0);
        REQUIRE((track.frame(-8).center - track.frame(track.length-8).center).length() < 1e-6);
        for (int i = 0; i < 300; ++i)
        {
            const Frame f = track.frame(track.length * i / 300);
            REQUIRE(std::abs(f.forward.dot(f.right)) < 0.00001);
            REQUIRE(f.up.z > 0.97);
        }
        REQUIRE(race.cars.size() == 8 && race.firstHuman == 4);
        Car& car = race.cars[race.firstHuman];
        Replay tape;
        car.input.throttle = 1;
        const double start = car.distance;
        for (int i = 0; i < 180; ++i) race.step();
        REQUIRE(car.distance == start && car.speed == 0);
        int gates = 0, hits = 0;
        double total = 0;
        for (int i = 0; i < 200*60 && !race.complete; ++i)
        {
            car.input = race.autopilot(car);
            race.step();
            tape.record(race);
            if (car.impact > 0.47) ++hits;
            if (car.nextGate - 1 != gates)
            {
                ++gates;
                REQUIRE(car.nextGate == gates + 1);
                REQUIRE(car.distance >= gates * track.length / Sectors);
                if (gates % Sectors == 0) total += car.lastLap;
            }
        }
        REQUIRE(race.complete && gates == 18 && hits <= 3);
        REQUIRE(std::abs(total - car.finish) < 1e-6 && car.best > 20.0);
        REQUIRE(race.cars[race.standings().front()].finish > 0);
        REQUIRE(tape.duration() > 80 && tape.duration() <= total + Step);
        std::vector<Car> scene;
        tape.sample(tape.duration(), scene);
        REQUIRE(scene.size() == race.cars.size() && scene[4].finish == car.finish);
        tape.sample(12.429,scene);
        REQUIRE(scene[4].distance > 0 && scene[4].distance < track.length);
        const auto d = scene[4].distance;
        tape.sample(12.44,scene);
        REQUIRE(scene[4].distance > d && scene[4].distance < d + 1.2);
        REQUIRE(car.lapsDone() == 3 && race.complete);
        for (double t = 0; t < 16; t += 0.25)
        {
            View v = t < 6 ? introduction(track,car,t) : broadcast(track,scene[4],t);
            REQUIRE((v.target-v.position).length() > 2);
            REQUIRE((v.target-v.position).cross(v.up).length() > 1);
        }
        std::printf("%s: %.1f m, three laps %.3f s, %d impacts\n", CourseNames[course], track.length, car.finish, hits);
    }

    Race split({0, 1, 1}, Mode::Split, {pilot, rival});
    std::set<int> paints;
    for (const auto& car : split.cars) paints.insert(car.driver.paint);
    REQUIRE(paints.size() == 8);
    Car& left = split.cars[split.firstHuman];
    Car& right = split.cars[split.firstHuman + 1];
    for (int i = 0; i < 120 * 60 && !split.complete; ++i)
    {
        left.input = split.autopilot(left);
        split.step();
    }
    REQUIRE(split.complete && left.finish > 0 && right.finish == 0 && split.grace == 0);
    REQUIRE(std::abs(split.clock - left.finish - Grace) <= Step * 2);
    double previous = 90;
    for (int level = 0; level < 3; ++level)
    {
        Race session({1, 1, level}, Mode::Trial, {pilot});
        for (int i = 0; i < 90*60 && !session.complete; ++i)
        {
            session.cars[0].input = session.autopilot(session.cars[0]);
            session.step();
        }
        REQUIRE(session.complete && session.clock < previous);
        previous = session.clock;
    }
}

static void handlingAndGhost()
{
    Race race({0, 3, 1}, Mode::Trial, {{"Jet", 2, 0}});
    Car& car = race.cars[0];
    Ghost ghost;
    auto step = [&](int n, Controls cmd) {
        for (int i = 0; i < n; ++i)
        {
            car.input = cmd;
            race.step();
            ghost.update(race);
        }
    };
    step(276, {0, 1, false, true});
    REQUIRE(car.speed > 28 && car.boost < 0.13);
    step(34, {0.8, 1, true});
    REQUIRE(car.drift >= 0.48 && car.offset > 0.5);
    step(1, {});
    REQUIRE(car.turbo > 0.0 && car.boost > 0.2);
    const double before = car.distance;
    step(1, {0, 0, false, false, true});
    REQUIRE(std::abs(car.distance - before) < 0.26 && car.speed <= 15);
    step(35, {});
    REQUIRE(std::abs(car.offset) < 0.001);
    for (int i = 0; i < 180*60 && !race.complete; ++i)
        step(1, race.autopilot(car));
    REQUIRE(race.complete && ghost.improved && ghost.best == car.best);
    const Bytes data = ghost.encode();
    Ghost playback;
    REQUIRE(playback.load(data, race.track) && playback.model == car.driver.model);
    REQUIRE(std::abs(playback.sample(15).distance - ghost.sample(15).distance) < 0.001);
    REQUIRE(playback.sample(15).distance > playback.sample(14).distance);
    REQUIRE(!playback.load(data, Track(1)));
    REQUIRE(!playback.load(std::span(data).first(11), race.track));
    REQUIRE(!playback.load(std::span(data).first(data.size()-1), race.track));
    Bytes bad = data;
    std::fill(bad.begin()+10, bad.begin()+14, 255);
    REQUIRE(!playback.load(bad, race.track));
    REQUIRE(std::abs(playback.best - car.best) < 0.001);

    Race pad({2, 1, 1}, Mode::Trial, {{"Lap", 1, 2}});
    Car& driver = pad.cars.front();
    pad.tick = 210;
    driver.speed = 40;
    driver.distance = pad.track.pad(0) - 0.1;
    driver.offset = pad.track.padLane(0);
    pad.step();
    REQUIRE(driver.flash > 0.9 && driver.boost > 0.75 && driver.nextPad == 1);
    std::puts("Split finish window, AI pace, drift, pad, recovery and ghost round-trip passed");
}

static void artwork()
{
    Model model;
    std::string error;
    REQUIRE(!model.load("o Body\nusemtl Glass\nf 1//1 2//2 3//3",false,error));
    REQUIRE(model.load("o Body\nusemtl C_FF7654\nv 100 0 0\nv 0 100 0\nv 0 0 0\nvn 0 0 1\nf 1//1 2//1 3//1\n",false,error));
    REQUIRE(model.high.x == 1 && model.high.y == 1);
    REQUIRE(model.load("o Body\nv 0 0 0\nv 100 0 0\nv 0 100 0\nv 0 0 100\nvn 0 0 1\nvn 0 1 0\n"
                       "usemtl C_123456\nf 1//1 2//1 3//1\nf 1//2 4//2 2//2\n"
                       "usemtl C_ABCDEF\nf 1//2 4//2 2//2\n",false,error));
    const auto& faces = model.parts[0].surfaces.at(Finish::Solid);
    REQUIRE(faces.vertices[faces.indices[0]].normal.z == 1 && faces.vertices[faces.indices[3]].normal.y == 1);
    REQUIRE(faces.vertices[faces.indices[3]].color == 0x123456 && faces.vertices[faces.indices[6]].color == 0xabcdef);
    auto load = [&](Model& dest, const char* name, bool car) {
        const std::string path = "../Content/Models/" + std::string(name) + ".obj";
        std::ifstream file(path);
        REQUIRE(file.good());
        const std::string data{std::istreambuf_iterator<char>{file},{}};
        if (!dest.load(data,car,error))
        {
            std::fprintf(stderr,"%s: %s\n",path.c_str(),error.c_str());
            std::exit(1);
        }
        std::size_t triangles = 0, corners = 0;
        for (const auto& part : dest.parts) for (const auto& mesh : part.surfaces)
        {
            const auto& surface = mesh.second;
            REQUIRE(surface.indices.size()%3 == 0);
            for (int index : surface.indices)
                REQUIRE(index >= 0 && static_cast<std::size_t>(index) < surface.vertices.size());
            triangles += surface.indices.size()/3;
            corners += surface.vertices.size();
        }
        std::size_t expected = 0;
        for (auto pos = data.find("\nf "); pos != std::string::npos; pos = data.find("\nf ",pos+1)) ++expected;
        REQUIRE(triangles == expected && corners < triangles*3);
        std::printf("%s: %zu authored triangles, %zu shared vertices\n",name,triangles,corners);
        if (car)
        {
            REQUIRE(dest.high.x - dest.low.x > 3.6 && dest.high.x - dest.low.x < 5.3);
            const auto contact = dest.contactPatch();
            for (int i = 1; i < 5; ++i)
            {
                const auto pivot = dest.parts[i].pivot;
                REQUIRE((i < 3 ? pivot.x : -pivot.x) > 0.5 && (i%2 ? -pivot.y : pivot.y) > 0.6);
                REQUIRE(pivot.z > 0.22 && pivot.z < 0.65);
                const auto center = contact.vertices.at(i*6).pos.lerp(contact.vertices.at(i*6+2).pos,0.5);
                REQUIRE(std::hypot(center.x-pivot.x,center.y-pivot.y) < 1e-6 && center.z < 0.03);
            }
        }
    };
    Model stand;
    load(stand,Props[3],false);
    for (int i = 0; i < CourseCount; ++i)
    {
        Track track(i);
        load(model,ModelNames[i],true);
        load(model,Props[i],false);
        const auto props = placeProps(track,model,stand);
        REQUIRE(props.size() >= 4);
        for (const Landmark& p : props)
            for (Point line : track.line)
                REQUIRE(std::hypot(p.frame.center.x-line.x,p.frame.center.y-line.y) > 12 + p.footprint);
        const Landscape landscape = buildTrack(track,i,props);
        std::size_t triangles = 0;
        auto inspect = [&](const Mesh& mesh) {
            REQUIRE(mesh.vertices.size()%3 == 0);
            for (const auto& v : mesh.vertices) REQUIRE(std::isfinite(v.pos.length()+v.u+v.v));
            triangles += mesh.vertices.size()/3;
        };
        for (auto& mesh : landscape.sections) inspect(mesh);
        inspect(landscape.asphalt);
        const auto& seam = landscape.asphalt.vertices[landscape.asphalt.vertices.size()-2];
        REQUIRE(std::abs(seam.u-std::round(seam.u)) < 1e-6);
        REQUIRE(seam.u > 1);
        for (const auto& vertex : landscape.asphalt.vertices)
        {
            const auto frame = track.frame(vertex.u*track.length/seam.u);
            REQUIRE(vertex.tangent.dot(frame.forward) > 0.9999);
            REQUIRE(std::abs(vertex.normal.dot(vertex.tangent)) < 0.0001);
            REQUIRE(vertex.normal.cross(vertex.tangent).dot(frame.right) > 0.9999);
            REQUIRE(std::abs((vertex.pos-frame.center).dot(frame.right)-(vertex.v-0.5)*20) < 1e-5);
        }
        inspect(landscape.water);
        inspect(landscape.signs);
        for (const auto& pair : landscape.signals)
        {
            REQUIRE(!pair.vertices.empty());
            inspect(pair);
            for (const auto& v : pair.vertices) REQUIRE((v.pos-track.frame(0).center).dot(track.frame(0).up) > 6);
        }
        inspect(landscape.stone);
        inspect(landscape.buildings);
        REQUIRE(!landscape.panels.vertices.empty() && !landscape.fence.vertices.empty());
        REQUIRE((i == 0) == !landscape.leaves.vertices.empty());
        REQUIRE((i == 2) == !landscape.buildings.vertices.empty());
        for (const auto* atlas : {&landscape.panels,&landscape.leaves,&landscape.fence})
        {
            inspect(*atlas);
            for (const auto& v : atlas->vertices)
                REQUIRE(v.u >= 0 && v.u <= 1 && v.v >= 0 && v.v <= 1);
        }
        for (const auto& corner : landscape.fence.vertices) REQUIRE(corner.u >= 0.5 && corner.v >= 0.5);
        inspect(landscape.horizon);
        const Point center = (track.high+track.low)*0.5;
        const auto clear = skyDome(track,0);
        const auto overcast = skyDome(track,1);
        bool front = false, skySeam = false, right = false, top = false;
        for (std::size_t j = 0; j < clear.vertices.size(); ++j)
        {
            const Vertex& v = clear.vertices[j];
            const Point ray = (v.pos-center).unit();
            REQUIRE(ray.dot(v.normal) < -0.999);
            REQUIRE(v.u >= 0 && v.u <= 1 && v.v >= 0 && v.v <= 1);
            REQUIRE(std::abs(clear.vertices[j-j%3].u - v.u) < 0.03);
            REQUIRE(overcast.vertices[j].color != v.color);
            if (v.v == 0) top = ray.z > 0.99999;
            if (v.v == 0.5 && v.u == 0) front = ray.x > 0.99999;
            if (v.v == 0.5 && v.u == 1) skySeam = ray.x > 0.99999;
            if (v.v == 0.5 && v.u == 0.25) right = ray.y > 0.99999;
        }
        REQUIRE(front && skySeam && right && top);
        std::printf("%s: %zu scenery triangles, %zu prop placements\n",CourseNames[i],triangles,props.size());
    }
    Synth synth;
    Sound sound;
    sound.menu = true;
    std::array<std::int16_t,4096> samples{};
    synth.render(samples,sound);
    REQUIRE(*std::max_element(samples.begin(),samples.end()) > 500);
    sound.menu = false;
    sound.driving = true;
    sound.speed = 56;
    sound.boost = true;
    synth.render(samples,sound);
    REQUIRE(*std::max_element(samples.begin(),samples.end()) > 2000);
    sound.effects = 0;
    synth.render(samples,sound);
    REQUIRE(std::all_of(samples.begin(),samples.end(),[](int s){ return s == 0; }));
}

static void cameraContinuity()
{
    Race race({1,1,1}, Mode::Trial, {{"Driver",0,0}});
    auto& c = race.cars[0];
    const auto& track = race.track;
    c.distance = 119;
    for (bool split : {false,true})
    {
        const auto intro = introduction(track,c,IntroDuration,split);
        const auto chase = camera(track,c,0,split,false);
        REQUIRE((intro.position-chase.position).length() < 0.001);
        REQUIRE((intro.target-chase.target).length() < 0.001);
        REQUIRE(std::abs(intro.verticalFov-chase.verticalFov) < 0.01);
    }
    for (double t : {1.0,3.0,5.0,6.15,9.0,13.0,18.0,22.0,26.0,30.0})
    {
        c.offset = -0.01;
        const auto before = broadcast(track,c,t);
        const auto start = introduction(track,c,std::min(5.5,t));
        c.offset = 0.01;
        const auto after = broadcast(track,c,t);
        REQUIRE((before.position-after.position).length() < 0.04);
        REQUIRE((before.target-after.target).length() < 0.04);
        REQUIRE((introduction(track,c,std::min(5.5,t)).position-start.position).length() < 0.04);
    }
    for (double t : {2.0,5.0,6.15,7.75,9.0,14.0,22.15})
    {
        for (int lane = -98; lane < 98; ++lane)
        {
            c.offset = lane*0.1;
            const auto a = broadcast(track,c,t);
            c.offset += 0.1;
            const auto b = broadcast(track,c,t);
            REQUIRE((b.position-a.position).length() < 0.20);
            REQUIRE((a.target-a.position).cross(a.up).length() > 0.85);
            REQUIRE((a.target-a.position).length() > 3.7);
        }
    }
    race.tick = 400;
    c.offset = 9.75;
    c.angle = 0.34;
    c.speed = 67.0;
    c.input.recover = true;
    auto previous = camera(track,c,0,false,true);
    auto replay = broadcast(track,c,6);
    for (int i = 1; i <= 36; ++i)
    {
        race.step();
        const auto view = camera(track,c,0,false,true);
        const auto shot = broadcast(track,c,6+i*Step);
        REQUIRE((previous.position-view.position).length() < 0.61);
        REQUIRE((replay.position-shot.position).length() < 0.75);
        previous = view;
        replay = shot;
    }
    REQUIRE(std::abs(c.offset) < 0.001);
    std::puts("Intro and replay center crossings, both rails and recovery continuity passed");
}

int main()
{
    raceTests();
    cameraContinuity();
    handlingAndGhost();
    lanTests();
    artwork();
    std::puts("Driftglass portable runtime checks passed (no Unreal editor or executable involved)");
}
