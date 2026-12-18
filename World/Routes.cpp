#include "District.h"

#include <algorithm>
#include <limits>
#include <map>
#include <queue>
#include <stdexcept>

namespace gp::world
{
namespace
{
constexpr int Cells = 72;
using Index = std::vector<std::vector<int>>;
int cell(double x, double half)
{
    return std::clamp(int((x/half+1)*Cells/2),0,Cells-1);
}

template<class F> void cells(double half, Point a, Point b, double margin, F action)
{
    const int xmin = cell(std::min(a.x,b.x)-margin,half), xmax = cell(std::max(a.x,b.x)+margin,half);
    const int ymin = cell(std::min(a.y,b.y)-margin,half), ymax = cell(std::max(a.y,b.y)+margin,half);
    for (int x=xmin; x<=xmax; ++x)
        for (int y=ymin; y<=ymax; ++y) action(x*Cells+y);
}

double project(Point a, Point b, Point p)
{
    auto d = b-a;
    return std::clamp((p-a).dot(d)/std::max(1e-10,d.dot(d)),0.,1.);
}
double distance(Point a, Point b, Point p) { return (a.lerp(b,project(a,b,p))-p).length(); }
bool boundary(Point p) { return std::abs(p.x)<0.001 || std::abs(p.y)<0.001; }

double halfWidth(const Segment& s,bool austin)
{
    if (austin && (s.street == "Congress Avenue" || s.street == "South Congress Avenue")) return s.bridge ? 9.25 : 9.0;
    constexpr double widths[]{3.75,5.3,6.45,7.7,8,2.6,7.4};
    double w = widths[int(s.kind)];
    return s.oneWay ? std::max(2.85,w*0.7) : w;
}
struct State
{
    double cost = std::numeric_limits<double>::infinity();
    int previous = -1;
    Leg incoming{};
};
}

bool Road::overWater(Point p) const
{
    p.z=0;
    return bridge || (abutA && (p-a).length()<3.5) || (abutB && (p-b).length()<3.5);
}

bool District::blocked(Point p, bool onBridge, double margin) const
{
    p.z = 0;
    if (!grid.contains(p)) return true;
    if (obstacles.empty()) return false;
    for (int i : obstacles[cell(p.x,grid.half)*Cells+cell(p.y,grid.half)])
    {
        const auto& polygon = polygons[i];
        if (onBridge && polygon.type == Cover::Water) continue;
        if (p.x < polygon.low.x-margin || p.x > polygon.high.x+margin ||
            p.y < polygon.low.y-margin || p.y > polygon.high.y+margin) continue;
        if (polygon.contains(p)) return true;
        if (margin <= 0) continue;
        for (const auto& ring : polygon.rings)
        {
            auto a = ring.back();
            for (Point b : ring)
            {
                if (distance(a,b,p) < margin) return true;
                a = b;
            }
        }
    }
    return false;
}

void District::link()
{
    roads.clear(); nodes.clear();
    obstacles.assign(Cells*Cells,{});
    Index labels(Cells*Cells), candidates(Cells*Cells);
    size_t entries = 0;
    auto add = [&](Index& index, int i, Point a, Point b, double margin) {
        cells(grid.half,a,b,margin,[&](int k) {
            if (++entries > 1800000) throw std::runtime_error("Too much map detail. Try a nearby area.");
            index[k].push_back(i);
        });
    };
    for (int i = 0; i < int(polygons.size()); ++i)
    {
        auto& polygon = polygons[i];
        if (polygon.type == Cover::Water || (polygon.type == Cover::Building && polygon.bottom < 3.2))
            add(obstacles,i,polygon.low,polygon.high,10);
    }
    for (int i = 0; i < int(names.size()); ++i) add(labels,i,names[i].a,names[i].b,6);
    // Shorelines and road ends in the independently simplified layers can
    // overlap by a metre. Only an exact, mapped deck end is an abutment.
    auto key = [](Point p) { return std::pair{int(std::round(p.x*8)),int(std::round(p.y*8))}; };
    std::map<std::pair<int,int>,double> deck;
    for (const auto& line:lines)
    {
        if (!line.bridge || !line.routable) continue;
        const Point axis=(line.b-line.a).unit();
        if (line.start && !boundary(line.a))
            deck[key(line.a)]=std::max(elevation(line.a),elevation(line.a-axis*24));
        if (line.end && !boundary(line.b))
            deck[key(line.b)]=std::max(elevation(line.b),elevation(line.b+axis*24));
    }

    // The tile schema merges same-class ways through intersections. Split
    // only at grade. Bridge interiors are deliberately separate networks.
    std::vector<std::vector<double>> cuts(lines.size(),{0,1});
    std::vector<int> seen(lines.size(),-1);
    size_t pairs = 0;
    for (int i = 0; i < int(lines.size()); ++i)
    {
        const Segment& s = lines[i];
        if (!s.routable || s.bridge || s.layer) continue;
        cells(grid.half,s.a,s.b,0.75,[&](int k) {
            for (int j : candidates[k])
            {
                if (seen[j]==i) continue;
                seen[j]=i;
                if (++pairs > 6000000) throw std::runtime_error("Road network too dense. Try another area.");
                const auto& t = lines[j];
                auto d = s.b-s.a, e = t.b-t.a;
                double cross = d.cross(e).z;
                if (std::abs(cross) < d.length()*e.length()*0.12) continue;
                double a = (t.a-s.a).cross(e).z/cross, b = (t.a-s.a).cross(d).z/cross;
                double u = std::clamp(a,0.,1.), v = std::clamp(b,0.,1.);
                if ((s.a.lerp(s.b,u)-t.a.lerp(t.b,v)).length() > 0.77) continue;
                if (u>0 && u<1) cuts[i].push_back(u);
                if (v>0 && v<1) cuts[j].push_back(v);
            }
        });
        add(candidates,i,s.a,s.b,0.75);
    }
    std::map<std::tuple<int,int,int>,std::vector<int>> positions;
    auto node = [&](Point p, int level) {
        int x = int(std::floor(p.x)), y = int(std::floor(p.y));
        for (int dx = -1; dx<=1; ++dx)
            for (int dy = -1; dy<=1; ++dy)
                if (auto cell = positions.find({x+dx,y+dy,level}); cell != positions.end())
                    for (int i : cell->second)
                        if ((nodes[i].position-p).length() <= 0.8) return i;
        int n = int(nodes.size());
        nodes.push_back({p,{}});
        positions[{x,y,level}].push_back(n);
        return n;
    };
    for (int i = 0; i < int(lines.size()); ++i)
    {
        const auto& line = lines[i];
        auto& breaks = cuts[i];
        std::sort(breaks.begin(),breaks.end());
        for (size_t j = 1; j < breaks.size(); ++j)
        {
            auto s = line;
            s.a = line.a.lerp(line.b,breaks[j-1]);
            s.b = line.a.lerp(line.b,breaks[j]);
            auto vector = s.b-s.a;
            double length = vector.length();
            if (length < 0.34) continue;
            auto mid = s.a.lerp(s.b,0.5);
            double score = 5.5;
            for (int n : labels[cell(mid.x,grid.half)*Cells+cell(mid.y,grid.half)])
            {
                const auto& label = names[n];
                if (label.kind != s.kind) continue;
                double match = std::abs(vector.unit().dot((label.b-label.a).unit()));
                if (match < 0.92) continue;
                double d = distance(label.a,label.b,mid)+10*(1-match);
                if (d < score) { score = d; s.street = label.street; }
            }
            int u = -1, v = -1;
            double width = halfWidth(s,grid.austin());
            bool abutA=deck.contains(key(s.a)), abutB=deck.contains(key(s.b));
            Road part{s,-1,-1,width,elevation(s.a),elevation(s.b),abutA,abutB};
            if (s.routable)
            {
                int n = std::max(1,int(std::ceil(length/1.35)));
                for (int k = 0; k<=n; ++k)
                {
                    auto p = s.a.lerp(s.b,double(k)/n);
                    if (blocked(p,part.overWater(p),1.2)) { s.routable = false; break; }
                    if (width > 3.2 && blocked(p,true,width-0.2)) width = std::max(3.2,width-0.6);
                }
            }
            if (s.routable)
            {
                const auto level = [&](Point p,bool end) {
                    return s.bridge && (!end || boundary(p)) ? 10+s.layer : 0;
                };
                u = node(s.a,level(s.a,s.start));
                v = node(s.b,level(s.b,s.end));
                if (u == v) continue;
                s.a = nodes[u].position; s.b = nodes[v].position;
                int road = int(roads.size());
                nodes[u].exits.push_back({road,v});
                if (!s.oneWay) nodes[v].exits.push_back({road,u});
                ++nodes[u].degree; ++nodes[v].degree;
            }
            if (roads.size() > 160000) throw std::runtime_error("Too many road segments. Choose another area.");
            roads.push_back({s,u,v,width,abutA ? deck.at(key(s.a)) : elevation(s.a),
                                        abutB ? deck.at(key(s.b)) : elevation(s.b),abutA,abutB});
        }
    }
    double drivable=0;
    for (const auto& road:roads) if (road.routable) drivable+=(road.a-road.b).length();
    if (nodes.size() < 2 || drivable<MinRun)
        throw std::runtime_error("No connected drivable streets here. Try a town or another point.");
    // Two mapped one-way lines can share a single bridge or boulevard.
    // Fit each half to its actual separation, without joining the graphs.
    for (auto& bin:candidates) bin.clear();
    pairs=0;
    for (int i=0; i<int(roads.size()); ++i)
    {
        const auto& r=roads[i];
        if (r.oneWay && r.kind<=Kind::Trunk) add(candidates,i,r.a,r.b,14);
    }
    for (auto& r:roads)
    {
        if (!r.oneWay || r.kind>Kind::Trunk) continue;
        Point mid=(r.a+r.b)*0.5, axis=(r.b-r.a).unit();
        double nearest=14;
        for (int i:candidates[cell(mid.x,grid.half)*Cells+cell(mid.y,grid.half)])
        {
            if (++pairs > 6000000) throw std::runtime_error("Road network too dense. Try another area.");
            const auto& other=roads[i];
            if (r.layer!=other.layer || r.bridge!=other.bridge) continue;
            const Point delta=other.b-other.a;
            if (axis.dot(delta.unit())>-0.97) continue;
            double t=(mid-other.a).dot(delta)/delta.dot(delta);
            if (t<0 || t>1) continue;
            double gap=dg::Up.cross(axis).dot(other.a.lerp(other.b,t)-mid);
            if (std::abs(gap)<2 || std::abs(gap)>=nearest ||
                std::abs(gap)>r.width+halfWidth(other,grid.austin())+(r.bridge?3.3:1.95)) continue;
            nearest=std::abs(gap);
            r.median=gap<0?-1:1;
        }
        if (r.median) r.width=std::min(r.width,std::max(2.85,nearest*0.5));
    }
    // Interpolate whole bridge chains between banks. Interior shape vertices
    // (or a tile seam mid-span) must not drop down to bare-earth DEM values.
    std::map<int,std::vector<int>> decks;
    for (int i=0; i<int(roads.size()); ++i)
    {
        const auto& r=roads[i];
        if (!r.bridge || !r.routable) continue;
        decks[r.u].push_back(i); decks[r.v].push_back(i);
    }
    std::vector<bool> visited(roads.size());
    for (auto& [node,adjacent]:decks)
    {
        if (adjacent.size()==2) continue;
        for (int first:adjacent)
        {
            if (visited[first]) continue;
            int index=first, u=node;
            double span=0, h0=0, h1=0;
            std::vector<std::pair<int,bool>> chain;
            while(!visited[index])
            {
                visited[index]=true;
                auto& r=roads[index];
                bool forward=r.u==u;
                if (chain.empty()) h0=forward?r.h0:r.h1;
                h1=forward?r.h1:r.h0;
                span+=(r.b-r.a).length();
                chain.emplace_back(index,forward);
                u=forward?r.v:r.u;
                auto& next=decks[u];
                if (next.size()!=2) break;
                index=next[0]==index?next[1]:next[0];
            }
            double offset=0;
            // The two directions of a divided bridge need not have the
            // same intermediate vertices. Use one arch over the whole
            // crossing, not a new hump at every shape vertex.
            const bool divided=std::any_of(chain.begin(),chain.end(),[&](auto link){return roads[link.first].median!=0;});
            const double rise=std::min(2.5,span*0.013);
            auto above=[&](double t) {
                return std::lerp(h0,h1,t)+rise*(divided ? 4*t*(1-t) : std::sin(t*dg::Tau/2));
            };
            for (auto [id,forward]:chain)
            {
                auto& r=roads[id];
                (forward?r.h0:r.h1)=above(offset/span);
                double length=(r.b-r.a).length();
                if (divided) r.crown=rise*(length/span)*(length/span);
                offset+=length;
                (forward?r.h1:r.h0)=above(offset/span);
            }
        }
    }
    std::stable_sort(this->labels.begin(),this->labels.end(),[](const Label& a,const Label& b){ return a.rank < b.rank; });
    lines.clear(); names.clear();
}

Point District::surface(const Road& road, double t) const
{
    Point p = road.a.lerp(road.b,t);
    p.z = elevation(p);
    if (road.bridge)
    {
        // The DEM describes bare earth (and the lake), never the deck.
        double lift=road.crown>0 ? road.crown*4*t*(1-t) :
            std::min(1.4,(road.b-road.a).length()*0.008)*std::sin(t*dg::Tau/2);
        p.z=std::lerp(road.h0,road.h1,t)+lift;
    }
    else if (road.abutA || road.abutB)
    {
        double k=std::min(1.,34./(road.b-road.a).length());
        if (road.abutA && t<=k)
            p.z=std::lerp(road.h0,k==1?road.h1:elevation(road.a.lerp(road.b,k)),t/k);
        if (road.abutB && t>=1-k)
            p.z=std::lerp(road.h1,k==1?road.h0:elevation(road.b.lerp(road.a,k)),(1-t)/k);
    }
    return p;
}
Point District::at(Pin p) const { return surface(roads.at(p.road),p.t); }
std::string District::street(Pin p) const
{
    if (!p) return "Choose on map";
    const auto& s = roads.at(p.road);
    if (!s.street.empty()) return s.street;
    if (s.bridge) return "Bridge";
    return "Local street";
}
Pin District::snap(Point p, double radius) const
{
    p.z = 0;
    Pin best;
    for (int i = 0; i < int(roads.size()); ++i)
    {
        const auto& s = roads[i];
        if (!s.routable) continue;
        const double t = project(s.a,s.b,p);
        double d = (s.a.lerp(s.b,t)-p).length();
        if (d <= radius) { radius = d; best = {i,t}; }
    }
    return best;
}

std::shared_ptr<Route> District::route(Pin a, Pin b) const
{
    if (!a || !b || !roads.at(a.road).routable || !roads.at(b.road).routable)
        throw std::runtime_error("Select both pins on a highlighted street.");
    if ((at(a)-at(b)).length() < 58)
        throw std::runtime_error("Place B farther from A. Runs must cover at least 120 m.");
    // Split only the two selected edges virtually, preserving direction even
    // when both pins land midway along the very same one-way street.
    const int start = int(nodes.size()), goal = start+1;
    std::vector<State> path(goal+1);
    using Visit = std::pair<double,int>;
    std::priority_queue<Visit,std::vector<Visit>,std::greater<Visit>> todo;
    path[start].cost = 0;
    auto visit = [&](int from, int to, int road, double s, double t) {
        const auto& edge = roads[road];
        if (s > t && edge.oneWay) return;
        Point delta = (edge.b-edge.a)*(t-s);
        double cost = path[from].cost + delta.length();
        if (from != start)
        {
            const auto& last = path[from].incoming;
            const auto& prev = roads[last.road];
            Point d = (prev.b-prev.a)*(last.to-last.from);
            double heading = d.unit().dot(delta.unit());
            if (heading < -0.87) return;
            if (heading < 0.86 && delta.length()>0.05 && d.length()>0.05) cost += 9*(1-heading);
        }
        if (cost >= path[to].cost) return;
        path[to] = {cost,from,{road,s,t}};
        todo.push({cost,to});
    };
    const auto& first = roads[a.road];
    if (a.road == b.road) visit(start,goal,b.road,a.t,b.t);
    visit(start,first.u,a.road,a.t,0);
    visit(start,first.v,a.road,a.t,1);
    while (!todo.empty())
    {
        const auto [cost,u] = todo.top(); todo.pop();
        if (cost > path[u].cost) continue;
        if (u == goal) break;
        const auto& last = roads[b.road];
        if (u == last.u) visit(u,goal,b.road,0,b.t);
        if (u == last.v) visit(u,goal,b.road,1,b.t);
        for (auto link : nodes[u].exits)
        {
            bool forward = link.to == roads[link.road].v;
            visit(u,link.to,link.road,forward ? 0 : 1,forward ? 1 : 0);
        }
    }
    if (path[goal].previous < 0)
        throw std::runtime_error("No connected route in that direction. Move a pin or swap A and B.");
    std::vector<Leg> legs;
    for (int i = goal; i!=start; i=path[i].previous)
    {
        auto leg = path[i].incoming;
        if (leg.from != leg.to) legs.push_back(leg);
    }
    std::reverse(legs.begin(),legs.end());
    std::vector<Turn> instructions;
    Path center;
    std::vector<double> widths;
    double length = 0;
    auto append = [&](Point p, double width, bool deck) {
        if (!center.empty())
        {
            double d = (center.back()-p).length();
            if (d < 0.015) return;
            length += d;
        }
        if (length > MaxRun) throw std::runtime_error("Over 7 km. Choose closer streets.");
        if (blocked(p,deck,1.1)) throw std::runtime_error("Not enough clear road at a bend. Try a different street.");
        center.push_back(p); widths.push_back(width);
    };
    double inset = 0;
    for (size_t i=0; i<legs.size(); ++i)
    {
        const auto& leg = legs[i];
        const auto& s = roads[leg.road];
        const bool more = i+1<legs.size();
        const auto& next = more ? legs[i+1] : leg;
        const auto& out = roads[next.road];
        Point d = (s.b-s.a)*(leg.to-leg.from), e = (out.b-out.a)*(next.to-next.from);
        double turn = std::atan2(d.cross(e).z,d.dot(e));
        double cut = more && std::abs(turn) > 0.12 ?
            std::min({1.35*std::min(s.width,out.width),d.length()*0.43,e.length()*0.43,12.0}) : 0.;
        auto p = surface(s,leg.to);
        auto from = [&](double m){return surface(s,std::lerp(leg.from,leg.to,1-m/d.length()));};
        auto to = [&](double m){return surface(out,std::lerp(next.from,next.to,m/e.length()));};
        while (cut > 0.4 && blocked(from(cut).lerp(to(cut),0.5).lerp(p,0.5),s.bridge||out.bridge,1.5))
            cut *= 0.5;
        if (!i) instructions.push_back({0,street({leg.road,leg.from}),0});
        const int count = std::max(1,int(std::ceil(d.length()/1.5)));
        for (int k = 0; k<=count; ++k)
        {
            auto q=from(std::lerp(d.length()-inset,cut,double(k)/count));
            append(q,s.width,s.overWater(q));
        }
        for (int j = 1; j<=16 && cut>0; ++j)
        {
            double t = j/16.;
            Point part = from(cut).lerp(p,t).lerp(p.lerp(to(cut),t),t);
            append(part,std::lerp(s.width,out.width,t),s.overWater(part) || out.overWater(part));
        }
        if (more)
        {
            std::string label = street({next.road,next.from});
            int sign = std::abs(turn) > 0.53 ? (turn > 0 ? 1 : -1) : 0;
            if (sign || (label != instructions.back().name && !out.street.empty()))
                instructions.push_back({std::max(0.,length-cut*0.8),label,sign});
        }
        inset = cut;
    }
    if (length < MinRun) throw std::runtime_error("Run too short. Choose at least 120 m of road.");
    auto result = std::make_shared<Route>(dg::Track(center,widths));
    if (!first.oneWay && first.width>5.7)
    {
        // Start in a driving lane rather than straddling the painted median.
        const bool left = place.region.ends_with(", GB") || place.region.ends_with(", JP") ||
            place.region.ends_with(", NZ") || place.region.ends_with(", AU") ||
            place.region.ends_with(", IE") || place.region.ends_with(", IN") ||
            grid.contains(grid.project(51.50073,-0.12462));
        result->lane=left ? -1.84 : 1.84;
    }
    result->a = a; result->b = b;
    result->legs = std::move(legs);
    result->instructions = std::move(instructions);
    return result;
}

std::shared_ptr<Route> District::sample() const
{
    if (!grid.austin()) throw std::runtime_error("Select the Austin offline district first.");
    Pin a = snap(grid.project(30.25879,-97.74628),15);
    Pin b = snap(grid.project(30.27262,-97.74113),15);
    if (!a || !b) throw std::runtime_error("Congress Avenue unavailable. Select your own two points.");
    return route(a,b);
}
}
