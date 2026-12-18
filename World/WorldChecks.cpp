#include "Checks.h"

#include <algorithm>
#include <chrono>
#include <set>
#include <thread>
#include <stdexcept>

namespace gp
{
namespace
{
using namespace world;
using B=Button;
using Clock=std::chrono::steady_clock;

void press(Game& game,B choice,int direction=0)
{
    auto item=std::find(game.rows.begin(),game.rows.end(),choice);
    require(item!=game.rows.end(),"World Drive menu action missing");
    game.select(int(item-game.rows.begin()));
    if (direction) game.key(direction>0 ? Key::Right : Key::Left);
    else game.key(Key::Enter);
}

void wait(Game& game)
{
    auto start=Clock::now();
    while (game.world->job)
    {
        require(Clock::now()-start<std::chrono::seconds(175),"Map job timeout");
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        game.advance(dg::Step,{});
    }
    if(!game.world->problem.empty()) throw std::runtime_error(game.world->problem);
}
void tap(Game& game,Point p)
{
    auto& drive=*game.world;
    auto r=Layout::fit(1440,810).area;
    auto center=drive.pointAt(r,r.x+r.w/2,r.y+r.h/2);
    double x=r.x+r.w/2+(p.y-center.y)*drive.scale(r),y=r.y+r.h/2-(p.x-center.x)*drive.scale(r);
    require(r.contains(x,y),"Selected point outside the visible district");
    require(drive.pointer(game,Pointer::Down,x,y,1440,810) && drive.pointer(game,Pointer::Up,x,y,1440,810),
            "Route pin interaction failed");
}

template<class F> void refused(F action,const char* reason)
{
    try { action(); }
    catch(const std::runtime_error&) { return; }
    throw std::runtime_error(reason);
}

void graphChecks()
{
    District crossing(Austin);
    crossing.lines={{{-260,0},{260,0},Kind::Primary,true,false,true,0,true,true,"One way"},
                    {{0,-260},{0,260},Kind::Secondary,false,true,true,1,true,true,"Overpass"}};
    crossing.link();
    Pin a=crossing.snap({-235,0}),b=crossing.snap({235,0}),c=crossing.snap({0,235});
    require(std::abs(crossing.route(a,b)->track.length-470)<0.02,"Directed edge length failed");
    refused([&]{crossing.route(b,a);},"One way traversed backwards");
    refused([&]{crossing.route(a,c);},"False turn up to an overpass");
    refused([&]{crossing.route(a,a);},"Zero-length drive was accepted");
    refused([&]{District blank(Austin); blank.link();},"Empty district was accepted");
    refused([&]{const uint8_t malformed[]{26,135,75,22};crossing.decode(malformed,0,0);},"Truncated map was accepted");
    for (auto type:{Cover::Building,Cover::Water})
    {
        District cut(Austin);
        cut.lines={crossing.roads.front()};
        cut.polygons={{type,{{{-20,-15},{20,-15},{20,15},{-20,15}}},{-20,-15},{20,15}}};
        refused([&]{cut.link();},"A street was routed through water or a building");
    }
    District pair(Austin);
    pair.lines={{{-240,3.5},{240,3.5},Kind::Primary,true,true,true,1,true,true,"East"},
                {{240,-3.5},{0,-3.5},Kind::Primary,true,true,true,1,true,false,"West"},
                {{0,-3.5},{-240,-3.5},Kind::Primary,true,true,true,1,false,true,"West"}};
    pair.link();
    auto out=pair.snap({-200,3.5}),back=pair.snap({200,-3.5});
    refused([&]{pair.route(out,back);},"Parallel bridge directions were connected");
    require(pair.roads[out.road].median==-1 && pair.roads[back.road].median==-1 &&
            pair.roads[out.road].width+pair.roads[back.road].width<=7,
            "Parallel carriageways overlap");
    for(double x=-210; x<=210; x+=30)
        require(std::abs(pair.at(pair.snap({x,3.5})).z-pair.at(pair.snap({x,-3.5})).z)<0.01,
                "Divided bridge heights depend on intermediate vertices");
    puts("Direction, interior-edge pins, level separation, divided decks, water, footprint and malformed map checks passed");
}

void validateRoute(const District& map,const Route& route)
{
    auto& track=route.track;
    require(track.open() && track.length>MinRun && track.length<=MaxRun,"Invalid open course");
    require((track.frame(-120).center-map.at(route.a)).length()<0.03 &&
            (track.frame(track.length+120).center-map.at(route.b)).length()<0.03,"The drive wrapped at an endpoint");
    auto last=map.at(route.a);
    double deck=0;
    for (const auto& leg:route.legs)
    {
        auto& s=map.roads.at(leg.road);
        require(s.routable && (!s.oneWay || leg.from<=leg.to),"Directed street restriction lost");
        auto a=map.surface(s,leg.from),b=map.surface(s,leg.to);
        require((a-last).length()<0.04,"Street graph has a disconnected join");
        if(s.bridge) deck+=(a-b).length();
        int count=int((a-b).length())+1;
        for(int i=0;i<=count;++i)
        {
            auto p=a.lerp(b,double(i)/count);
            require(!map.blocked(p,s.overWater(p)),"Street center crossed a mapped obstruction");
        }
        last=b;
    }
    for (auto pt:track.line)
    {
        if (!map.blocked(pt,false)) continue;
        bool bridge=false;
        for(const auto& leg:route.legs)
        {
            const auto& s=map.roads[leg.road];
            if (!s.overWater(pt)) continue;
            auto d=s.b-s.a;
            double t=std::clamp((pt-s.a).dot(d)/d.dot(d),0.,1.);
            if ((map.surface(s,t)-pt).length()<3 && !map.blocked(pt,true)) bridge=true;
        }
        require(bridge,"Smoothed route does not respect mapped water or buildings");
    }
    printf("%s: %.1f m, %zu mapped links, %.1f m deck, %zu cues\n",
           map.place.label().c_str(),track.length,route.legs.size(),deck,route.instructions.size());
}

enum class Run { Austin, Alternate, London, Cached };

struct Playtest
{
    const Capture& render;
    const HitTest& hit;
    Game& game;
    void capture(const char* file) { render(game,1920,1080,file); }
    void click(float x,float y)
    {
        int row=hit(x/1440,y/810);
        require(row>=0 && row<int(game.rows.size()),"Visible menu hit test failed");
        game.select(row);
        game.choose();
    }
    void drive(Run run)
    {
        const bool sample=run==Run::Austin, london=run==Run::London, cached=run==Run::Cached;
        require(bool(game.world->route),"No drivable plan selected");
        auto& route=*game.world->route;
        validateRoute(*game.world->map,route);
        press(game,B::Start);
        wait(game);
        require(game.page==Page::Race && game.street(),"Map did not create a drive");
        auto& race=*game.race();
        const auto& track=race.track;
        const auto& car=race.cars.front();
        auto start=Clock::now();
        int renders=0;
        double renderTime=0, peak=0;
        bool bridge=false, downtown=false, end=false, bend=false, right=false;
        if(sample || cached) capture(sample?"Austin-Grid.png":"Route-Grid.png");
#ifdef _WIN32
        constexpr int every=54, width=640, height=360;
#else
        constexpr int every=9, width=1440, height=810;
#endif
        for(int frame=0;frame<36000 && game.page==Page::Race;++frame)
        {
            // A test driver supplies only the regular steering, throttle,
            // brake, drift and boost commands. Never teleport or set time.
            Inputs input{};
            auto& c=input[0];
            double curve=track.bend(car.distance+2.4);
            double upcoming=0;
            for(double d=0;d<car.speed*1.42+10;d+=2)
                upcoming=std::max(upcoming,std::abs(track.bend(car.distance+d)));
            const double desired=std::min(35.,std::sqrt(24/std::max(0.001,upcoming)));
            c.throttle=std::clamp((desired-car.speed+1.1)*0.36,-1.,1.);
            double lane=std::clamp(route.lane,1.95-track.width(car.distance),track.width(car.distance)-1.95);
            c.steering=std::clamp(curve*car.speed*0.34-(car.offset-lane)*0.26-car.angle*1.1,-1.,1.);
            double here=track.bend(car.distance);
            if (std::abs(here)>0.055 && c.steering*here<0.01) c.steering=std::copysign(0.48,here);
            c.boost=upcoming<0.003 && car.speed>24 && car.speed<31;
            game.advance(dg::Step,input);
            peak=std::max(peak,car.speed);
            if (game.page!=Page::Race) break;
            if (frame%every==0)
            {
                auto t=Clock::now();
                render(game,width,height,nullptr);
                renderTime+=std::chrono::duration<double>(Clock::now()-t).count();
                ++renders;
            }
            if (cached)
            {
                if (!downtown && car.distance>track.length*0.48) { capture("Route-Street.png"); downtown=true; }
                if (!bridge && car.distance>track.length*0.86) { capture("Route-Crossing.png"); bridge=true; }
                if (!end && track.length-car.distance<65) { capture("Route-Approach.png"); end=true; }
            }
            else if (sample || london)
            {
                if (!bridge && car.distance>(sample ? 227 : 97))
                {
                    capture(sample?"Austin-Bridge.png":"London-Bridge.png");
                    bridge=true;
                }
                if (!downtown && car.distance>(sample?670:track.length*0.59))
                {
                    capture(sample?"Austin-Congress.png":"London-Street.png");
                    downtown=true;
                }
                if (!end && track.length-car.distance<104)
                {
                    capture(sample?"Austin-Capitol.png":"London-Approach.png");
                    end=true;
                }
            }
            for (auto& turn:route.instructions)
            {
                if (!turn.direction || turn.distance-car.distance>44 || turn.distance<car.distance || race.clock<1) continue;
                if (!right && london && turn.direction>0 && turn.distance-car.distance>40)
                {
                    capture("London-Right.png");
                    right=true;
                }
                if (bend) continue;
                capture(cached?"Route-Turn.png":london?"London-Turn.png":"Austin-Turn.png");
                bend=true;
            }
        }
        require(game.page==Page::Results && race.complete && car.finish>0 && car.distance==track.length &&
                car.lapsDone()==0 && peak>15 && route.best==car.finish,"The timed point-to-point run did not finish");
        if (run==Run::Alternate) require(bend,"Missing turn guidance on non-straight route");
        game.advance(0.25,{}); game.advance(0.25,{});
        require(car.distance==track.length && !game.tape.duration(),"Finished street drive wrapped or recorded as a circuit");
        printf("WORLD DRIVE %s FINISH %.3f s, %.1f km/h peak, %d offscreen frames at %dx%d, %.2f ms/frame, %.2f s wall\n",
               cached?"ROUTE":london?"LONDON":sample?"AUSTIN":"ALTERNATE",car.finish,peak*3.6,renders,width,height,
               1000*renderTime/std::max(renders,1),
               std::chrono::duration<double>(Clock::now()-start).count());
        if (sample || london || cached) capture(cached?"Route-Finish.png":sample?"Austin-Finish.png":"London-Finish.png");
    }
};
}

void worldCpuChecks()
{
    graphChecks();
    auto index=cities(resourcePath("World/Cities.tsv"));
    auto austin=search(index,"Austin");
    require(austin.size()>=2 && austin[0].region=="TX, US" && austin[1].region=="MN, US" &&
            search(index,"Austin, Texas").at(0).region=="TX, US" &&
            search(index,"Austin MN").at(0).region=="MN, US" &&
            search(index,"London, UK").at(0).region=="ENG, GB","City/state search failed");
    auto place=search(index,"51.50853, -0.12574");
    require(place.size()==1 && Grid(place.front()).key()==Grid(search(index,"London").at(0)).key(),"Coordinate search failed");
    require(search(index,"99.4, -192").empty() && search(index,"30.1, -97.6 junk").empty(),"Invalid location accepted");
    auto missing=load(place[0],{},false);
    while (!missing->done) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    require(!missing->error.empty() && !missing->map,"Offline miss did not report an error");
    Game game;
    press(game,B::World);
    wait(game);
    const auto& map=*game.world->map;
    // The long course used to exceed the scene budget. Run this check
    // even on a build host without a GPU or network connection.
    auto longRun=map.route(map.snap(map.grid.project(30.245434,-97.731067)),
                           map.snap(map.grid.project(30.261127,-97.715472)));
    require(longRun->track.length>6500,"Long route fixture no longer crosses the district");
    Job check;
    scenery(map,*longRun,check);
    require(check.scene && !check.scene->asphalt.vertices.empty() && !check.scene->signs.vertices.empty(),
            "Long route has no drivable scene");
    validateRoute(map,*longRun);
    printf("WORLD DRIVE CPU PASSED: %zu cities, long street scene and offline lookup\n",index.size());
}

void renderedDrives(const fs::path& output,const Capture& render,const HitTest& hit,bool live,const char* const* route)
{
    Game game;
    Playtest play{render,hit,game};
    play.capture("Home.png");
    play.click(183,211);
    require(game.page==Page::World,"World Drive missing from the native menu");
    auto& drive=*game.world;
    drive.cache=output.parent_path()/"WorldTestCache";
    game.key(Key::Back);
    require(!drive.job && game.page==Page::Home,"Cancel did not return to the menu");
    game.key(Key::Enter);
    wait(game);
    require(drive.map && drive.map->bundled && drive.route && !drive.map->dem.empty(),"Offline Austin not prepared");
    if (route)
    {
        // Replay local map failures without embedding a player's pins in the
        // project, opening a player profile or requesting any new district.
        press(game,B::FindCity);
        drive.text(game,route[0]);
        require(!drive.matches.empty(),"City not found in the offline index");
        play.capture("Route-Search.png");
        drive.job=load(drive.matches.front(),drive.cache,false);
        wait(game);
        drive.zoomBy(0.01);
        for (int i=1;i<=2;++i)
        {
            auto point=search({},route[i]);
            require(point.size()==1,"Expected a decimal latitude, longitude");
            tap(game,drive.map->grid.project(point[0].lat,point[0].lon));
        }
        if (!drive.problem.empty()) throw std::runtime_error(drive.problem);
        play.capture("Route-Plan.png");
        play.drive(Run::Cached);
        puts("WORLD DRIVE CHECK PASSED");
        return;
    }
    auto& map=*drive.map;
    auto& run=*drive.route;
    require(run.track.length>1580 && run.track.length<1650 && map.street(run.a)=="South Congress Avenue" &&
            map.street(run.b)=="Congress Avenue","Wrong Austin sample corridor");
    auto lake=map.grid.project(30.26143,-97.74527);
    auto deck=map.snap(lake,7);
    require(deck && map.roads[deck.road].bridge && map.at(deck).z-map.elevation(lake)>4 &&
            map.blocked(lake,false) && !map.blocked(lake,true),"Missing raised bridge over Lady Bird Lake");
    printf("Austin: %zu map polygons, %zu graph nodes, %.2f m water, %.2f m deck, %.2f m Capitol grounds\n",
        map.polygons.size(),map.nodes.size(),map.elevation(lake),map.at(deck).z,map.elevation(map.grid.project(30.27467,-97.74035)));
    play.capture("Austin-Plan.png");
    press(game,B::Swap);
    require(drive.route && map.street(drive.a)=="Congress Avenue" && map.street(drive.b)=="South Congress Avenue",
            "Reverse route did not recompute direction");
    validateRoute(map,*drive.route);
    press(game,B::Swap);
    require(drive.route && drive.route->lane>0,"Austin drive did not start in a right-side lane");
    auto planned=drive.route;
    double zoom=drive.zoom;
    drive.pointer(game,Pointer::In,868,384,1440,810);
    require(drive.zoom>zoom,"Map zoom did not respond");
    drive.pointer(game,Pointer::Down,840,340,1440,810);
    drive.pointer(game,Pointer::Drag,925,441,1440,810);
    drive.pointer(game,Pointer::Up,925,441,1440,810);
    require(drive.route==planned,"Panning moved a route pin");
    drive.fit();
    press(game,B::Credits);
    play.capture("Map-Credits.png");
    game.key(Key::Back);
    play.drive(Run::Austin);
    press(game,B::Restart);
    require(game.race()->tick==0 && game.race()->cars.front().distance==0 && planned->best>0,"Restart failed");
    auto tick=[&](int count,dg::Controls input) {
        for (int i=0;i<count;++i) game.advance(dg::Step,{input,{}});
    };
    tick(362,{0,1});
    auto& car=game.race()->cars.front();
    double v=car.speed, firstLane=car.offset;
    tick(28,{1,1,true});
    require(car.drift>0.28 && car.offset>firstLane+0.5 && v>17,"Gas, drift or steering did not move the car");
    double before=car.speed;
    tick(12,{0,-1});
    require(car.braking && car.speed<before-2,"Brake did not reduce speed");
    game.key(Key::Recover);
    for (int i=0;i<40;++i) game.advance(dg::Step,{});
    require(std::abs(car.offset)<0.25,"Recover missed the street");
    game.key(Key::Camera);
    require(game.camera[0]==1,"Street camera did not change");
    game.key(Key::Camera);
    play.capture("Austin-Bonnet.png");
    game.key(Key::Camera);
    game.key(Key::Pause);
    press(game,B::Change);
    const auto a=map.at(planned->a);
    tap(game,a); tap(game,a);
    require(!drive.route && !drive.problem.empty(),"Coincident pins silently started a drive");
    tap(game,map.grid.project(30.267,-97.7504));
    if (!drive.route) throw std::runtime_error(drive.problem);
    puts("Pointer pan/zoom, swapped pins, coincident pin recovery, throttle, steering, drift, brake, camera and restart passed");
    press(game,B::Weather);
    play.capture("Austin-Alternate.png");
    play.drive(Run::Alternate);
    press(game,B::Change);
    press(game,B::Weather,-1);
    play.capture("Austin-Edit.png");
    play.click(175,274);
    require(game.searching() && drive.query.empty() && drive.matches.size()==8 && !drive.job &&
            Grid(drive.matches.front()).austin(),"Opening Change Location did not show offline city choices");
    play.capture("City-Picker.png");
    std::set<std::string> districts;
    for(int i=0;i<int(drive.matches.size());++i)
    {
        auto row=hit(190.f/1440,(312.f+44*i)/810);
        require(row==i && game.rows[i]==B::Location,"A listed city is not clickable");
        districts.insert(Grid(drive.matches[i]).key());
        game.select(row);
        require(!drive.job && game.searching(),"Browsing cities started a map request");
    }
    require(districts.size()==drive.matches.size(),"Duplicate destination district");
    for(char c:std::string("Austin")) game.type(c);
    require(drive.matches.size()>=2 && drive.matches[0].region=="TX, US" &&
            drive.matches[1].region=="MN, US" && !drive.job,"Typed city search lost the region");
    play.capture("Cities.png");
    for (int i=0;i<6;++i) game.key(Key::Delete);
    require(drive.query.empty() && drive.matches.size()==districts.size() && !drive.job,
            "Deleting the search did not restore the city picker");
    game.key(Key::Down);
    require(game.cursor==1 && drive.matches[1].region=="ENG, GB" && !drive.job,"Keyboard browsing loaded the wrong city");
    play.capture("City-Keyboard.png");
    game.key(Key::Up);
    game.key(Key::Enter);
    wait(game);
    require(drive.map->bundled && drive.route,"Keyboard selection did not restore offline Austin");
    press(game,B::FindCity);
    drive.text(game,"51.50853, -0.12574");
    auto place=search({},"51.50853, -0.12574");
    require(drive.matches.size()==1 && Grid(drive.matches.front()).key()==Grid(place.front()).key() &&
            !drive.job,"Entering coordinates loaded a map before selection");
    play.capture("Coordinates.png");
    game.key(Key::Back);
    puts("City picker: 8 distinct hit targets, local browsing, typed and cleared search, keyboard Austin and coordinates passed");
    if (live)
    {
        press(game,B::FindCity);
        for(char c:std::string("London")) game.type(c);
        require(drive.matches.size() && drive.matches[0].region=="ENG, GB","No London match");
        play.capture("Search-London.png");
        game.key(Key::Back);
        press(game,B::FindCity);
        render(game,1920,1080,nullptr);
        play.click(190,356);
        require(drive.query.empty() && drive.panel==Panel::Loading && drive.requested.region=="ENG, GB",
                "Clicking London without typing did not select the UK district");
        wait(game);
        auto& city=*drive.map;
        require(!city.bundled && (city.cached || city.saved) && !drive.route && !drive.a && !drive.b,"Location changed incorrectly");
        printf("London source: %s, %zu polygons, %zu nodes, %s terrain\n",
               city.cached?"cache":"live",city.polygons.size(),city.nodes.size(),city.dem.empty()?"flat":"Terrarium");
        drive.zoomBy(0.1);
        tap(game,city.grid.project(51.50045,-0.11909));
        tap(game,city.grid.project(51.50635,-0.12717));
        if (!drive.route) throw std::runtime_error(drive.problem);
        drive.fit();
        play.capture("London-Plan.png");
        play.drive(Run::London);
        auto saved=load(city.place,drive.cache,false);
        while (!saved->done) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        require(saved->map && saved->map->cached && saved->map->nodes.size()==city.nodes.size(),"Saved area unavailable offline");
        const Pin start=drive.a, finish=drive.b;
        puts("Downloaded area could be opened again offline");
        press(game,B::Change);
        press(game,B::FindCity);
        game.key(Key::Down);
        game.key(Key::Enter);
        wait(game);
        require(drive.map->cached && drive.map->grid.key()==Grid(place.front()).key(),
                "Keyboard selection did not reopen London from the cache");
        press(game,B::FindCity);
        drive.text(game,"51.50853, -0.12574");
        game.key(Key::Enter);
        wait(game);
        require(drive.map->cached && drive.map->place.city=="Coordinates" &&
                drive.map->route(start,finish)->lane<0,"Coordinate selection lost the UK lane or map cache");
        puts("London selected by click without typing, driven to the finish and reopened by keyboard and coordinates");
    }
    game.key(Key::Back);
    require(game.page==Page::Home && !game.race(),"Route did not return to the game");
    press(game,B::Circuit);
    press(game,B::Start);
    game.key(Key::Enter);
    require(!game.street() && game.race()->cars.size()==8,"Failed to restore circuit mode");
    render(game,1280,720,nullptr);
    puts("WORLD DRIVE CHECK PASSED");
}
}
