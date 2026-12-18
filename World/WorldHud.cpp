#include "Overlay.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace gp
{
namespace
{
using namespace world;
constexpr dg::RGB Night=0x0c1629, Slate=0x24334b, Blue=0x7193ba;
std::string caps(std::string value)
{
    for (char& c:value) c=char(std::toupper(static_cast<unsigned char>(c)));
    return value;
}
std::string position(const Place& p)
{
    char text[64];
    snprintf(text,sizeof text,"%.5f, %.5f",p.lat,p.lon);
    return text;
}
}

void Overlay::credit(float x,float y,float maxWidth,float alignment)
{
    // The last slot in the system-font atlas holds the copyright symbol.
    text("OpenFreeMap   /   \x7f OpenMapTiles   /   \x7f OpenStreetMap contributors   /   ODbL",
         x,y,14,Ice,maxWidth,alignment);
}

void Overlay::roadMap(const Game& game,PanelRect r,const dg::Car* car)
{
    const auto& drive=*game.world;
    const auto& city=*drive.map;
    const auto& route=drive.route;
    const auto half=city.grid.half;
    double s=drive.scale(r);
    Point center=drive.pointAt(r,r.x+r.w/2,r.y+r.h/2);
    if (car)
    {
        double radius=std::min(half,156.+car->speed*1.84);
        center=dg::carFrame(route->track,car->distance,car->offset,0).center;
        center.x=std::clamp(center.x,radius-half,half-radius);
        center.y=std::clamp(center.y,radius-half,half-radius);
        s=r.w/(radius*2);
    }
    const float x=r.x, y=r.y, width=r.w, height=r.h;
    auto project=[&](Point p) {
        return float2{float(x+width/2+(p.y-center.y)*s),float(y+height/2-(p.x-center.x)*s)};
    };
    const float mapWidth=std::min(width,float(2*half*s)),mapHeight=std::min(height,float(2*half*s));
    const float left=x+(width-mapWidth)*0.5f,top=y+(height-mapHeight)*0.5f;
    float2 extent{float(mapWidth/(2*half*s)),float(mapHeight/(2*half*s))};
    float2 uv{float(0.5+center.y/(2*half)),float(0.5-center.x/(2*half))};
    box(x,y,width,height,0x101e32);
    quad({left,top},{left+mapWidth,top},{left+mapWidth,top+mapHeight},{left,top+mapHeight},
         0xffffffff,3,uv-extent*0.5f,extent);
    auto within=[&](float2 p,float edge) {
        return p.x>x+edge && p.y>y+edge && p.x<x+width-edge && p.y<y+height-edge;
    };
    auto disc=[&](float2 p,float radius,unsigned color) {
        for(int i=0;i<18;++i)
        {
            auto at=[&](int j){
                double a=dg::Tau*j/18;
                return p+float2{float(std::cos(a)),float(std::sin(a))}*radius;
            };
            quad(p,at(i),at(i+1),p,color|0xff000000);
        }
    };
    if (route)
    {
        const auto& track=route->track;
        const int stride=std::clamp(int(3.8/s),1,9);
        for (bool outline:{true,false})
        {
            auto first=project(track.line.front());
            for(int i=0;i<int(track.line.size())-1;i+=stride)
            {
                int k=std::min(int(track.line.size())-1,i+stride);
                auto next=project(track.line[k]);
                if (within(first,3) && within(next,3))
                {
                    bool past=car && k*(track.length/(track.line.size()-1))<car->distance;
                    line(first,next,outline?(car?7:11):(car?4.5f:6.5f),outline?Ink:past?Mint:Lime);
                }
                first=next;
            }
        }
    }
    if (car)
    {
        float2 p=project(dg::carFrame(route->track,car->distance,car->offset,0).center);
        Point f=route->track.frame(car->distance).forward;
        float2 aim{float(f.y),float(-f.x)},side{-aim.y,aim.x};
        disc(p,12,Ink);
        quad(p+aim*11,p-aim*7+side*7,p-aim*4,p-aim*7-side*7,0xffffffff);
        auto finish=project(route->track.line.back());
        if(within(finish,10)) { disc(finish,8,Ink); disc(finish,5,Lime); }
        return;
    }

    std::vector<PanelRect> occupied;
    std::set<std::string> drawn;
    auto reserve=[&](float2 p,double width,double height) {
        occupied.push_back({p.x-width/2,p.y-height/2,width,height});
    };
    for(Pin pin:{drive.a,drive.b}) if(pin) reserve(project(city.at(pin)),78,83);
    auto place=[&](Point at,std::string label,unsigned color,bool bold) {
        if (drawn.count(label)) return;
        float2 p=project(at);
        float wide=std::clamp(float(label.size())*(bold?9.1f:7.9f)+22,61.f,182.f);
        if (p.x<left+wide/2+13 || p.y<top+62 || p.x>left+mapWidth-wide/2-13 || p.y>top+mapHeight-44) return;
        for(auto box:occupied)
            if (box.x<p.x+wide/2+12 && box.y<p.y+24 && box.x+box.w>p.x-wide/2-12 && box.y+box.h>p.y-24) return;
        reserve(p,wide,bold?48:44);
        drawn.insert(label);
        box(p.x-wide/2,p.y-12,wide,24,Ink,bold?0.91:0.77);
        if (bold) box(p.x-wide/2,p.y-12,3,24,color);
        text(label,p.x,p.y,bold?15:14,color,wide-11,0.5);
    };
    if (city.grid.austin())
    {
        place(city.grid.project(30.27467,-97.74035),"Texas State Capitol",Orange,true);
        place(city.grid.project(30.2621,-97.7504),"Lady Bird Lake",Mint,true);
        place(city.grid.project(30.26123,-97.742),"Congress Ave Bridge",Mint,true);
    }
    for (auto& landmark:city.labels)
    {
        if (drawn.size()>=7) break;
        if (landmark.rank!=2 && landmark.name.size()<28)
            place(landmark.p,landmark.name,landmark.rank==0?Mint:0xa1c8c0,true);
    }
    for (auto kind:{Kind::Primary,Kind::Secondary,Kind::Tertiary,Kind::Minor})
        for (auto& street:city.roads)
        {
            if (drawn.size()>18) break;
            if (!street.routable || street.kind!=kind || street.street.empty() ||
                (street.a-street.b).length()*s<19) continue;
            auto p=street.a.lerp(street.b,0.5);
            if (route)
            {
                bool close=false;
                for(size_t i=0;i<route->track.line.size();i+=14)
                {
                    auto d=p-route->track.line[i];
                    if (std::abs(d.y*s)<74 && std::abs(d.x*s)<16) { close=true; break; }
                }
                if (close) continue;
            }
            place(p,street.street,Ice,false);
        }
    for(int i=0;i<2;++i)
    {
        const auto pin=i?drive.b:drive.a;
        if (!pin) continue;
        auto p=project(city.at(pin));
        if (!within(p,3)) continue;
        const unsigned color=i?Lime:Mint;
        float2 center=p+float2{0,p.y<y+47 ? 23.f : -23.f};
        center.x=std::clamp(center.x,x+20,x+width-20);
        disc(p,6,Ink); disc(p,3,color);
        line(p,center,4,color);
        disc(center,20,Ink); disc(center,17,color);
        text(i?"B":"A",center.x,center.y,21,Ink,28,0.5);
    }
    box(x+15,y+16,39,49,Ink,0.94);
    text("N",x+35,y+30,14,Ice,30,0.5);
    line({x+28,y+55},{x+35,y+42},3,Mint);
    line({x+42,y+55},{x+35,y+42},3,Mint);
    double step=500;
    for (double value:{500.,250.,100.,50.,25.,10.,5.,2.,1.})
        if (value*s<=145) { step=value;break; }
    box(x+13,y+height-46,float(step*s)+86,33,Ink,0.89);
    box(x+25,y+height-30,float(step*s),3,Ice);
    text(meters(step),x+36+float(step*s),y+height-29,14,Ice);
}

void Overlay::worldMenu(const Game& game)
{
    using B=Button;
    const auto& drive=*game.world;
    const auto& city=drive.map;
    const auto& run=drive.route;
    bool street=game.street();
    float top=(h-810)/2;
    auto row=[&](int i,float x,float y,float width,float height,
                 const std::string& key,const std::string& value="",unsigned accent=Mint) {
        bool active=game.cursor==i;
        bool choice=game.rows[i]==B::Weather;
        targets.push_back({x,y,width,height,choice});
        box(x,y,width,height,active?Lime:Card,0.99);
        if (active) box(x-9,y,4,height,Lime);
        const unsigned fg=active ? Ink : Ice;
        float mid=y+height/2;
        const float label=key.size()>2 ? 0.46f*width : 45;
        text(key,x+18,mid,19,key.size()==1 && !active?accent:fg,value.empty()?width-76:label);
        if (!value.empty())
            text(value,x+width-(choice?48:19),mid,18,active?Ink:accent,width-label-(choice?91:46),1);
        if (choice)
        {
            text("<",x+width*0.475,mid,19,fg);
            text(">",x+width-31,mid,19,fg);
        }
        else if (value.empty()) text(active?">>":">",x+width-19,mid,17,active?Ink:Blue,40,1);
    };
    if (street)
    {
        bool finish=game.page==Page::Results;
        box(0,0,w,h,Ink,0.47);
        box(0,0,560,h,Ink,0.94);
        for (int i=0;i<42;++i) box(560+i*4,0,4,h,Ink,(42-i)*0.022f);
        text("WORLD DRIVE     /     "+caps(city->place.label()),62,top+78,19,Mint,450);
        text(finish?"FINISH":"PAUSED",58,top+156,72,finish?Lime:Ice,463,0,true);
        text(city->street(run->a)+"   >   "+city->street(run->b),63,top+231,20,Ice,447);
        text(meters(run->track.length)+"     /     "+caps(dg::WeatherNames[game.options.weather])+
             "     /     "+caps(dg::ModelNames[game.driver[0].model]),63,top+273,17,Muted,442);
        const auto& race=*game.race();
        text(timecode(finish?race.cars.front().finish:std::max(0.,race.clock)),59,top+359,61,Ice,440,0,true);
        text(finish?"SESSION BEST     "+timecode(run->best):"TIME STOPPED     /     SOLO",63,top+420,18,Mint);
        float y=top+482;
        for(int i=0;i<int(game.rows.size());++i)
        {
            auto action=game.rows[i];
            row(i,63,y,421,53,action==B::Restart?"DRIVE AGAIN":action==B::Change?"CHANGE ROUTE":caps(caption(action)));
            y+=63;
        }
        box(0,h-43,w,43,Ink,0.95);
        credit(w-31,h-22,w-128,1);
        return;
    }

    box(0,0,w,h,Night);
    box(0,0,w,78,Ink);
    for (int j=0;j<3;++j) slant(42+j*13,25,11,26,Lime);
    text("WORLD DRIVE",99,39,33,Ice,309,0,true);
    text("SOLO    /    POINT TO POINT",501,40,16,Mint);
    text("DRIFTGLASS GP     /     ALPHA 4",w-44,40,15,Muted,320,1);
    if (drive.panel==Panel::Planner)
    {
        auto layout=Layout::fit(w,h);
        const auto r=layout.area;
        roadMap(game,r,nullptr);
        auto control=[&](PanelRect boxArea,const char* label) {
            box(boxArea.x,boxArea.y,boxArea.w,boxArea.h,Ink,0.96);
            text(label,boxArea.x+boxArea.w/2,boxArea.y+boxArea.h/2,boxArea.w>44?15:23,Ice,boxArea.w-8,0.5);
        };
        control(layout.minus,"-"); control(layout.plus,"+"); control(layout.reset,"FIT");
        text(caps(city->place.city),41,top+122,41,Ice,416,0,true);
        std::string state=city->bundled?"OFFLINE SAMPLE":city->cached?"SAVED MAP":city->saved?"LIVE   /   SAVED":"LIVE   /   NOT SAVED";
        text((city->place.region.empty()?position(city->place):city->place.region)+"    /    "+state+
             (city->dem.empty()?"    /    FLAT":"    /    TERRAIN"),45,top+163,14,Muted,415);
        float y=top+197;
        for(int i=0;i<int(game.rows.size());++i)
        {
            auto action=game.rows[i];
            std::string name,value;
            unsigned accent=Mint;
            switch(action)
            {
                case B::Start: name="DRIVE ROUTE"; value=run ? meters(run->track.length) : "Set A + B"; break;
                case B::FindCity: name="CHANGE LOCATION"; break;
                case B::PointA: name="A"; value=city->street(drive.a); break;
                case B::PointB: name="B"; value=city->street(drive.b); accent=Lime; break;
                case B::Swap: name="SWAP START AND FINISH"; break;
                case B::Weather: name="WEATHER"; value=dg::WeatherNames[game.options.weather]; break;
                case B::Sample: name="AUSTIN BRIDGE RUN"; break;
                case B::Credits: name="MAP DATA AND CREDITS"; break;
                default: name="MAIN MENU"; break;
            }
            row(i,44,y,412,46,name,value,accent);
            y+=54;
        }
        text("Bright streets are drivable. Drag to pan, scroll to zoom.",44,top+707,15,Muted,418);
        text("Arcade course, not navigation. 120 m to 7 km.",44,top+732,15,Muted,417);
        std::string prompt=drive.picking==0?"Click the start on a bright road.":
            drive.picking==1?"Click the finish on a bright road.":"Click two new points or edit A and B separately.";
        if (!drive.problem.empty()) prompt=drive.problem;
        float px=r.x+r.w-16, py=r.y+r.h-28;
        box(px-488,py-17,488,34,Ink,0.94);
        text(prompt,px-14,py,16,drive.problem.empty()?Lime:Orange,457,1);
    }
    else if (drive.panel==Panel::Search)
    {
        float x=68, y=top+115;
        text("CHANGE LOCATION",x,y+18,42,Ice,605,0,true);
#ifdef _WIN32
        constexpr auto selectHint="Click a city below or use Up / Down and Enter";
        constexpr auto clearHint="Search results   /   Hold Backspace to see the city list";
        constexpr auto pasteHint="Type another city or paste latitude, longitude (Ctrl-V)";
#else
        constexpr auto selectHint="Click a city below or use Up / Down and Return";
        constexpr auto clearHint="Search results   /   Hold Delete to see the city list";
        constexpr auto pasteHint="Type another city or paste latitude, longitude (Cmd-V)";
#endif
        text(drive.query.empty()?selectHint:clearHint,
             x,y+71,20,Ice,709);
        box(x,y+99,709,61,Slate);
        box(x,y+99,5,61,Mint);
        text(drive.query.empty()?pasteHint:drive.query+"|",
             x+21,y+129,22,drive.query.empty()?Muted:Ice,666);
        for(int i=0;i<int(game.rows.size());++i)
        {
            auto b=game.rows[i];
            if (b==B::Location)
            {
                auto& p=drive.matches[i];
                row(i,x,y+178+i*44,709,38,pickerLabel(p),(Grid(p).austin()?"OFFLINE   /   ":"")+position(p));
            }
            else row(i,x,y+178+i*44,709,38,b==B::Reload?"RELOAD FIRST RESULT ONLINE":"BACK");
        }
        auto rx=838.f, rw=w-rx-62;
        box(rx,y+98,rw,372,Card);
        box(rx,y+98,rw,5,Mint);
        auto note=[&](float line,std::string message,unsigned col=Muted) {
            text(message,rx+24,y+137+line*34,18,col,rw-48);
        };
        note(0,"LOCAL SEARCH    /    GEONAMES",Mint);
        note(1,"Start typing to search. No click needed.");
        note(2,"Use Latin spelling or paste coordinates.");
        note(3,"No map loads until you choose a location.",Ice);
        note(4,"Austin is included. Other areas need");
        note(5,"internet access the first time you load them.");
        note(6,"Search stays on your device. No GPS is used.",Ice);
        note(7,"Providers see tile IDs and your network IP.");
        note(8,"Six recent areas are saved locally.");
        note(9,"Esc cancels a load or returns to the map.",Mint);
        if (!drive.problem.empty() || drive.matches.empty())
        {
            std::string issue=drive.problem.empty()?"No results. Check the city or coordinates.":drive.problem;
            text(issue,rx,y+518,20,Orange,rw);
            text("Try another area or go back to the previous map.",rx,y+563,17,Ice,rw);
        }
    }
    else if (drive.panel==Panel::Credits)
    {
        text("THE MAP BEHIND THE DRIVE",69,top+151,46,Ice,1080,0,true);
        auto note=[&](float x,float y,std::string label,std::string a,std::string b,std::string url) {
            float width=(w-166)/2;
            box(x,top+y,width,166,Card);
            text(label,x+24,top+y+31,21,Mint,width-47);
            text(a,x+24,top+y+72,17,Ice,width-47);
            text(b,x+24,top+y+103,17,Muted,width-47);
            text(url,x+24,top+y+137,15,Lime,width-47);
        };
        note(69,221,"OPENFREEMAP   /   \x7f OPENMAPTILES","Real vector geometry from the free public map service.",
             "Original street and footprint data are bundled for Austin.","openfreemap.org    /    openmaptiles.org");
        note(w/2+14,221,"\x7f OPENSTREETMAP CONTRIBUTORS","Map data: Open Database License 1.0 (ODbL).",
             "The app builds a temporary driving graph and scene.","openstreetmap.org/copyright    /    opendatacommons.org/licenses/odbl/1-0/");
        note(69,403,"GEONAMES   /   CC BY 4.0","Local city names, regions and coordinates.",
             "Selected fields, romanized names, ordered by population.","geonames.org    /    creativecommons.org/licenses/by/4.0/");
        note(w/2+14,403,"TERRAIN TILES   /   MAPZEN","Mapzen Terrarium and regional sources, including USGS 3DEP.",
             "See MAP-DATA.txt for all credits, terms and source locations.","registry.opendata.aws/terrain-tiles/");
        text("Buildings, trees and street details are generated. Not a navigation service or a photographic street view.",
             70,top+613,18,Muted,w-144);
        row(0,70,top+665,324,57,"BACK TO MAP");
    }
    else
    {
        if (city) { roadMap(game,{0,78,w,h-110},nullptr); box(0,78,w,h-110,Ink,0.83); }
        float x=w/2-337;
        box(x,top+238,674,326,Card);
        text(caps(drive.panel==Panel::Preparing?city->place.label():drive.requested.label()),x+38,top+285,20,Mint,595);
        text(drive.status(),x+36,top+360,34,Ice,596,0,true);
        box(x+38,top+418,598,6,Slate);
        int step=drive.job?int(drive.job->step):0;
        box(x+38,top+418,598*(step+1)/(drive.panel==Panel::Preparing?5.f:9.f),6,Lime);
        row(0,x+38,top+466,278,55,"CANCEL");
    }
    box(0,h-51,w,51,Ink);
    text("ARROWS   NAVIGATE     /     RETURN   SELECT     /     ESC   BACK",42,h-25,14,Mint,w*0.4);
    credit(w-42,h-25,w*0.5,1);
}

void Overlay::worldHud(const Game& game,const dg::Car& car,const gpu::Frame& frame)
{
    const auto& drive=*game.world;
    const auto& route=*drive.route;
    const auto& race=*game.race();
    auto pos=std::clamp(car.distance,0.,route.track.length);
    const auto& turns=route.instructions;
    size_t step=0;
    while(step+1<turns.size() && turns[step+1].distance<=pos+1.5) ++step;
    size_t next=step+1;
    while(next<turns.size() && !turns[next].direction) ++next;
    const bool finish=next==turns.size();
    const double distance=(finish?route.track.length:turns[next].distance)-pos;
    const auto& city=*drive.map;
    for (const auto& board:drive.signs)
    {
        double gap=board.distance-pos;
        if (gap<0 || gap>52) continue;
        Point p=board.center;
        auto clip=frame.projection*float4{float(p.x),float(p.y),float(p.z),1};
        if (clip.w<4) continue;
        float px=w*(1+clip.x/clip.w)*0.5f,py=h*(1-clip.y/clip.w)*0.5f;
        float scale=h*0.5f/(clip.w*std::sqrt(frame.up.x*frame.up.x+frame.up.y*frame.up.y+frame.up.z*frame.up.z));
        if (scale>15 && px>0 && py>7 && px<w && py<h*0.63)
            text(board.name,px,py,scale*0.39f,Ice,scale*3.44f,0.5);
    }
    slant(27,25,218,58,Lime);
    text(timecode(std::max(0.,race.clock)),134,54,30,Ink,174,0.5,true);
    slant(243,25,190,58,Ink,0.94);
    text(meters(route.track.length-pos)+"  LEFT",338,54,20,Ice,154,0.5);
    box(31,91,393,6,Ink);
    box(31,91,393*pos/route.track.length,6,Mint);
    box(31,106,325,42,Ink,0.9);
    text(turns[step].name,46,127,18,Ice,294);
    box(w-255,25,228,258,Ink,0.96);
    roadMap(game,{w-246,34,210,210},&car);
    text(caps(city.place.city)+"     /     N",w-141,263,16,Mint,196,0.5);
    if (distance < (finish?260:380))
    {
        bool urgent=!finish && distance<std::max(42.,car.speed*1.85);
        unsigned accent=finish ? Lime : urgent ? Orange : Mint;
        float x=w/2-198;
        slant(x,25,396,77,Ink,0.94);
        slant(x+2,25,84,77,accent);
        text(finish?"B":turns[next].direction<0?"<":">",x+45,63,41,Ink,52,0.5,true);
        text(finish?"FINISH":turns[next].name,x+101,49,21,Ice,255);
        text((urgent && car.speed>12?"BRAKE    /    ":"")+meters(distance),x+101,79,18,accent,253);
    }
    if (race.clock<0.72)
    {
        bool go=race.clock>=0;
        float top=(h-810)/2;
        slant(w/2-79,top+214,158,94,go?Lime:Ink,0.96);
        text(go?"GO":std::to_string(std::min(3,int(std::ceil(-race.clock)))),w/2,top+261,
             68,go?Ink:Ice,125,0.5,true);
        if (!go)
        {
            slant(w/2-266,top+327,532,43,Ink,0.94);
            text("WASD   DRIVE    /    SPACE   DRIFT    /    SHIFT   BOOST",w/2,top+348,18,Lime,495,0.5);
        }
    }
    else if (std::abs(race.track.bend(pos))>0.055 && car.speed<5)
    {
        slant(w/2-160,h-98,320,48,Ink,0.94);
        text(race.track.bend(pos)<0?"STEER LEFT    /    A":"STEER RIGHT    /    D",w/2,h-74,20,Lime,285,0.5);
    }
    else if (car.impact>0 || car.drift>0.1 || car.boosting)
    {
        auto hint=car.impact>0?"CURB HIT":car.drift>0.1?(car.drift>0.48?"DRIFT   /   RELEASE":"DRIFT"):"OVERDRIVE";
        slant(w/2-114,h-92,228,40,Ink,0.91);
        text(hint,w/2,h-72,17,car.impact>0?Orange:Mint,199,0.5);
    }
    box(24,h-62,643,37,Ink,0.92);
    credit(37,h-43,616);
}
}
