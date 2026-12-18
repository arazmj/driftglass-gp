#include "Game.h"
#include <algorithm>

namespace gp
{
void Game::startDrive()
{
    mode = dg::Mode::Trial;
    local.emplace(world->route->track,driver[0],options.weather);
    local->cars.front().offset=world->route->lane;
    ghost = {};
    grid();
}
}

namespace gp::world
{
namespace
{
struct Destination
{
    std::string_view city, region, title;
    bool operator()(const Place& p) const { return p.city==city && p.region==region; }
};
constexpr Destination destinations[]{
    {"London","ENG, GB","London, United Kingdom"},
    {"Tokyo","40, JP","Tokyo, Japan"},
    {"Sydney","02, AU","Sydney, Australia"},
    {"Paris","11, FR","Paris, France"},
    {"Sao Paulo","27, BR","Sao Paulo, Brazil"},
    {"Cape Town","11, ZA","Cape Town, South Africa"},
    {"Mexico City","09, MX","Mexico City, Mexico"}
};
}

std::string pickerLabel(const Place& place)
{
    for (const auto& destination:destinations)
        if (destination(place)) return std::string(destination.title);
    return place.label();
}

Layout Layout::fit(double w, double h)
{
    const double right = w-42;
    return {{496,96,right-496,h-168},{right-169,112,41,38},{right-124,112,41,38},{right-79,112,63,38}};
}

Drive::Drive(const fs::path& folder)
{
    if (!folder.empty()) cache = folder/"Offline";
}
Drive::~Drive() { cancel(); }
void Drive::cancel()
{
    if (job) job->cancel = true;
    job.reset();
}

void Drive::show(Game& game, Panel screen, int focus)
{
    using B = Button;
    touched = dragging = false;
    panel = screen;
    game.pageTime = 0;
    game.rows.clear();
    switch (screen)
    {
        case Panel::Planner:
            game.rows = {B::Start,B::FindCity,B::PointA,B::PointB,B::Swap,B::Weather,B::Sample,B::Credits,B::Back};
            break;
        case Panel::Search:
            if (query.empty())
            {
                matches = {Austin};
                for (const auto& destination:destinations)
                {
                    auto city = std::find_if(index.begin(),index.end(),destination);
                    if (city!=index.end()) matches.push_back(*city);
                }
            }
            else matches = search(index,query);
            game.rows.assign(matches.size(),B::Location);
            if (!query.empty() && !matches.empty() && !Grid(matches.front()).austin())
                game.rows.push_back(B::Reload);
            game.rows.push_back(B::Back);
            break;
        case Panel::Credits: case Panel::Loading: case Panel::Preparing:
            game.rows = {B::Back};
            break;
    }
    game.cursor = std::clamp(focus,0,int(game.rows.size())-1);
}

void Drive::enter(Game& game)
{
    problem.clear();
    if (map) show(game,Panel::Planner);
    else request(game,Austin);
}

void Drive::request(Game& game, const Place& next, bool refresh)
{
    cancel();
    requested = next;
    problem.clear();
    show(game,Panel::Loading);
    job = load(next,cache,!Grid(next).austin(),refresh);
}

void Drive::update(Game& game)
{
    if (!job || !job->done) return;
    auto result = std::move(job);
    if (!result->error.empty())
    {
        problem = result->error;
        show(game,panel==Panel::Preparing ? Panel::Planner : Panel::Search);
        return;
    }
    if (panel==Panel::Preparing)
    {
        scene = std::move(result->scene);
        signs = std::move(result->signs);
        game.startDrive();
        return;
    }
    map = std::move(result->map);
    signs.clear();
    a = {}; b = {}; route.reset();
    picking = 0;
    problem.clear();
    if (map->grid.austin() && map->place.label() == Austin.label())
    {
        try { route = map->sample(); }
        catch (const std::runtime_error& e) { problem = e.what(); }
        if (route) { a = route->a; b = route->b; picking = -1; }
    }
    fit();
    show(game,Panel::Planner,route ? 0 : 2);
}

void Drive::text(Game& game, const std::string& value)
{
    if (panel != Panel::Search) return;
    for (unsigned char c : value)
        if (c>=32 && c<127 && query.size()<70 && (c!=' ' || !query.empty())) query += char(c);
    problem.clear();
    show(game,Panel::Search);
}

void Drive::key(Game& game, Key key)
{
    if (key == Key::Back)
    {
        const auto old = panel;
        cancel();
        problem.clear();
        if (old == Panel::Loading && map && (!query.empty() || !Grid(requested).austin())) show(game,Panel::Search);
        else if (old == Panel::Planner || !map) game.open(Page::Home);
        else show(game,Panel::Planner,old == Panel::Search ? 1 : 0);
        return;
    }
    if (panel==Panel::Search && key==Key::Delete)
    {
        if (!query.empty()) query.pop_back();
        text(game,"");
    }
    else if (key==Key::Up || key==Key::Down)
    {
        int count = int(game.rows.size());
        game.select((game.cursor+(key==Key::Up ? count-1 : 1))%count);
    }
    else if (key==Key::Enter)
    {
        if (panel==Panel::Search && matches.empty()) problem = "No matching city. Try latitude, longitude.";
        else game.choose();
    }
    else if (key==Key::Left || key==Key::Right)
    {
        if (game.rows[game.cursor]==Button::Weather) choose(game,key==Key::Left ? -1 : 1);
        else if (panel==Panel::Planner) zoomBy(key==Key::Left ? 0.79 : 1.26);
    }
}

void Drive::choose(Game& game, int direction)
{
    using B = Button;
    auto action = game.rows.at(game.cursor);
    switch (action)
    {
        case B::Back: key(game,Key::Back); return;
        case B::Start:
            if (!route) { problem = "Choose a connected start and finish before driving."; return; }
            show(game,Panel::Preparing);
            job = build(map,route);
            return;
        case B::FindCity:
            if (index.empty())
            {
                try { index = cities(resourcePath("World/Cities.tsv")); }
                catch (const std::runtime_error& e) { problem=e.what(); return; }
            }
            query.clear();
            problem.clear();
            show(game,Panel::Search);
            return;
        case B::Location: request(game,matches.at(game.cursor)); return;
        case B::Reload: request(game,matches.front(),true); return;
        case B::PointA: case B::PointB:
            picking = action == B::PointA ? 0 : 1;
            problem.clear();
            return;
        case B::Swap:
            if (!a || !b) { problem = "Choose both pins first."; return; }
            std::swap(a,b);
            connect(game);
            return;
        case B::Sample: query.clear(); request(game,Austin); return;
        case B::Credits: show(game,Panel::Credits); return;
        case B::Weather: game.options.weather = (game.options.weather+(direction<0 ? 2 : 1))%3; return;
        default: throw std::logic_error("Unknown map command");
    }
}

void Drive::connect(Game& game)
{
    route.reset();
    problem.clear();
    if (!a || !b) { picking = a ? 1 : 0; game.select(2+picking); return; }
    try { route = map->route(a,b); }
    catch (const std::runtime_error& e) { problem = e.what(); }
    picking = route ? -1 : 1;
    game.select(route ? 0 : 3);
}

void Drive::select(Game& game, Point p)
{
    auto pin = map->snap(p);
    if (!pin) { problem = "No street within 48 m. Pins unchanged. Try a brighter road."; return; }
    if (picking < 0) { a=pin; b={}; }
    else if (picking==0) a=pin;
    else b=pin;
    connect(game);
}

void Drive::fit()
{
    if (!map) return;
    center = map->grid.project(map->place.lat,map->place.lon);
    zoom = 1.48;
    if (route)
    {
        auto& track = route->track;
        center = (track.high+track.low)*0.5;
        auto d = track.high-track.low;
        zoom = std::clamp(2*map->grid.half/std::max({240.,d.x*1.45,d.y*1.13}),1.,12.);
    }
}

void Drive::zoomBy(double factor) { zoom = std::clamp(zoom*factor,1.,12.); }

double Drive::scale(const PanelRect& area) const
{
    return std::min(area.w,area.h)*zoom/(2*map->grid.half);
}

Point Drive::pointAt(const PanelRect& area, double x, double y) const
{
    double s = scale(area);
    double edgeX = std::max(0.,map->grid.half-area.h/(2*s));
    double edgeY = std::max(0.,map->grid.half-area.w/(2*s));
    return {std::clamp(center.x,-edgeX,edgeX)+(area.y+area.h/2-y)/s,
            std::clamp(center.y,-edgeY,edgeY)+(x-area.x-area.w/2)/s,0};
}

void Drive::constrain(const PanelRect& area)
{
    center = pointAt(area,area.x+area.w/2,area.y+area.h/2);
}

bool Drive::pointer(Game& game, Pointer action, double x, double y, double width, double height)
{
    if (panel!=Panel::Planner || !map) return false;
    const double ratio = std::min(width/1440.,height/810.);
    auto layout = Layout::fit(width/ratio,height/ratio);
    auto area = layout.area;
    x /= ratio; y /= ratio;
    if (action==Pointer::Up)
    {
        if (!touched) return false;
        touched = false;
        if (!dragging && area.contains(x,y)) select(game,pointAt(area,x,y));
        return true;
    }
    if (action==Pointer::Drag)
    {
        if (!touched) return false;
        double dx=x-last.x, dy=y-last.y;
        if (dragging || std::hypot(dx,dy)>3)
        {
            dragging = true;
            constrain(area);
            center = center+Point{dy,-dx,0}*(1/scale(area));
            constrain(area);
            last={x,y,0};
        }
        return true;
    }
    if (!area.contains(x,y)) return false;
    constrain(area);
    if (action==Pointer::Down)
    {
        if (layout.plus.contains(x,y)) zoomBy(1.4);
        else if (layout.minus.contains(x,y)) zoomBy(1/1.4);
        else if (layout.reset.contains(x,y)) fit();
        else { touched = true; dragging = false; last={x,y,0}; }
    }
    else
    {
        Point p = pointAt(area,x,y);
        zoomBy(action==Pointer::In ? 1.13 : 1/1.13);
        center = center+p-pointAt(area,x,y);
    }
    constrain(area);
    return true;
}

std::string Drive::status() const
{
    if (panel==Panel::Preparing) return "Building the street scene";
    int step = job ? int(job->step) : 0;
    if (step==0) return "Opening the district";
    if (step<=4) return "Street data   /   "+std::to_string(step)+" of 4";
    if (step==5) return "Reading elevation";
    if (step==6) return "Linking drivable streets";
    return "Drawing the map";
}

dg::View camera(const dg::Track& track, const dg::Car& car, int style, bool motion)
{
    const double rear = std::array{6.65,8.8,-0.86}[style];
    const double height = std::array{2.37,4.84,1.56}[style];
    const double ahead = std::array{9.6,9.1,14.}[style];
    auto road = [&](double d) {
        auto f = track.frame(d);
        return f.at(d-track.wrap(d),car.offset,0);
    };
    auto pose = dg::carFrame(track,car.distance,car.offset,car.visualYaw()*0.21);
    Point eye = pose.at(-rear,0,height);
    Point target = road(car.distance+ahead)+dg::Up*(style==1 ? 0.22 : 0.93);
    if (rear>0)
    {
        auto back = road(car.distance-rear);
        eye = eye.lerp(back+dg::Up*height,0.55);
        eye.z = std::max(eye.z,back.z+height*0.84);
    }
    double fov = std::array{52.,57.,69.}[style];
    if (motion) fov += std::min(7.,car.speed*0.14)+(car.boosting?4:0);
    return {eye,target+pose.right*(car.visualYaw()*0.5),dg::Up,fov};
}
}
