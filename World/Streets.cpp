#include "District.h"

#include <algorithm>
#include <stdexcept>

namespace gp::world
{
namespace
{
using namespace dg;
constexpr RGB iron=0x2d4446, granite=0xf2b399, white=0xe4e4d8, grass=0x648350;
constexpr double pi=Tau/2;
Point horizontal(Point p) { return {p.x,p.y,0}; }
double distance(Point a, Point b) { return horizontal(a-b).length(); }
double noise(Point p)
{
    double f = std::sin(p.x*2.917+p.y*1.823)*7624.75;
    return f-std::floor(f);
}
Frame face(Point p, Point d)
{
    auto f = horizontal(d).unit();
    return {p,f,Up.cross(f),Up};
}
void ribbon(Mesh& m, Frame a, Frame b, double u, double v, double z, RGB color)
{
    m.quad(a.at(0,u,z),b.at(0,u,z),b.at(0,v,z),a.at(0,v,z),color);
}
void wall(Mesh& m, Frame a, Frame b, double y, double bottom, double top, RGB color)
{
    m.quad(a.at(0,y,bottom),b.at(0,y,bottom),b.at(0,y,top),a.at(0,y,top),color);
}

// Even-odd scan bands fill the actual concave footprint, including courtyards
// and islands. No triangle fan across a bay or a hole in a building.
template<class Draw> void fill(const Polygon& polygon, Draw draw)
{
    std::vector<double> levels;
    for (const auto& ring : polygon.rings)
        for (auto p : ring) levels.push_back(p.x);
    std::sort(levels.begin(),levels.end());
    levels.erase(std::unique(levels.begin(),levels.end()),levels.end());
    if (levels.size()>4096) throw std::runtime_error("Complex polygon. Try another district.");
    std::vector<std::pair<double,double>> spans;
    for (size_t i=1; i<levels.size(); ++i)
    {
        double x=levels[i-1], y=levels[i], mid=(x+y)*0.5;
        if (y-x<0.00001) continue;
        spans.clear();
        for (const auto& ring : polygon.rings)
        {
            auto a = ring.back();
            for (auto b : ring)
            {
                if ((a.x>mid)!=(b.x>mid))
                {
                    double slope = (b.y-a.y)/(b.x-a.x);
                    spans.push_back({a.y+(x-a.x)*slope,a.y+(y-a.x)*slope});
                }
                a=b;
            }
        }
        std::sort(spans.begin(),spans.end(),[](auto a,auto b){ return a.first+a.second < b.first+b.second; });
        for (size_t k=1; k<spans.size(); k+=2)
            draw(Point{x,spans[k-1].first},Point{y,spans[k-1].second},Point{y,spans[k].second},Point{x,spans[k].first});
    }
}

struct SceneLimit : std::runtime_error
{
    SceneLimit() : std::runtime_error("Too much street detail for this route. Move B closer and retry.") {}
};

struct City
{
    const District& map;
    const Route& run;
    const Track& track;
    Landscape& scene;
    Mesh& detail;
    Mesh& canopy;
    std::vector<Board>& signs;
    std::vector<bool> active;
    std::vector<double> crossings;
    static constexpr int N=96;
    std::vector<float> range;
    const Point dome;
    bool austin, london, compact = false;
    explicit City(const District& map, const Route& run, Landscape& scene, std::vector<Board>& signs)
        : map(map),run(run),track(run.track),scene(scene),detail(scene.sections.emplace_back()),
          canopy(scene.leaves),signs(signs),active(map.roads.size()),range(N*N,9000),
          dome(map.grid.project(30.27467,-97.74035)),austin(map.grid.contains(dome)),
          london(map.grid.contains(map.grid.project(51.50073,-0.12462)))
    {
        for (auto& leg : run.legs) active[leg.road]=true;
        // Store corridor distances once instead of comparing every building
        // against thousands of track samples.
        const double cell = 2*map.grid.half/N;
        for (int x=0;x<N;++x) for (int y=0;y<N;++y)
        {
            Point p{(x-0.5*N+0.5)*cell,(y-0.5*N+0.5)*cell,0};
            double d=1e9;
            for (size_t i=0;i<track.line.size();i+=18)
            {
                auto q=horizontal(track.line[i]-p);
                d=std::min(d,q.dot(q));
            }
            range[x*N+y]=std::sqrt(d);
        }
    }
    double near(Point p) const
    {
        auto index = [&](double t) { return std::clamp(int((1+t/map.grid.half)*(N/2)),0,N-1); };
        return range[index(p.x)*N+index(p.y)];
    }
    void budget() const
    {
        auto size = [](const Mesh& mesh){return mesh.vertices.size();};
        if (size(detail)+size(canopy)+size(scene.buildings)+size(scene.asphalt)+size(scene.water)+
            size(scene.stone)+size(scene.signs)>2900000)
            throw SceneLimit();
    }

    void tree(Point root, double radius, bool close)
    {
        double seed = noise(root);
        double trunk = radius*(1.34+seed*0.66);
        Point top = root+Up*trunk;
        detail.rod(root-Up*0.85,top,0.10*radius,0x665441,5,radius*0.053);
        int lobes=close ? (compact?5:9) : (compact?1:2);
        for (int j=0;j<lobes;++j)
        {
            double angle=Tau*(j*0.384+seed);
            auto p=top+Point{j?0.64*std::cos(angle):0.,j?0.65*std::sin(angle):0.,
                             j?0.23+0.49*std::sin(6*angle):0.61}*radius;
            const double r=radius*(j?0.4+0.36*noise(p):0.83);
            if (j>0 && close) detail.rod(top-Up*radius*0.59,p,0.052*radius,0x5c5341,4,r*0.021);
            int sides=close ? (compact?7:9) : 5;
            RGB tint=mix(0x174837,0x779450,0.67*seed+0.33*noise(p));
            auto vertex = [&](int i,int h) {
                double a=Tau*(i%sides)/sides+seed*Tau+0.25*h;
                double z=std::array{-0.78,-0.27,0.43,0.85}[h]+0.13*std::sin(a*4.1+j);
                Point normal{std::cos(a),std::sin(a),z};
                double spread=std::array{0.39,0.97,0.93,0.46}[h]*(0.96+0.25*std::sin(5*a+h*1.72));
                auto q = p+Point{normal.x*spread,normal.y*spread,z*0.96}*r;
                RGB color=mix(0x163d32,tint,0.27+h*0.24);
                return Vertex{q,color,Point{normal.x*spread,normal.y*spread,z}.unit(),(q.y+q.x*0.77)/4.,(q.z+q.x*0.4)/4.};
            };
            for (int i=0;i<sides;++i)
            {
                for (int h=0;h<3;++h)
                    canopy.patch(vertex(i,h),vertex(i+1,h),vertex(i+1,h+1),vertex(i,h+1));
                canopy.tri(vertex(i,3).pos,vertex(i+1,3).pos,p+Up*r*1.04,tint);
                canopy.tri(vertex(i,0).pos,vertex(i+1,0).pos,p-Up*r*0.9,0x254b2b);
            }
        }
    }

    void landscape()
    {
        const double block=map.grid.half/112;
        auto ground=[&](int x,int y) {
            Point p{block*x,block*y,0};
            p.z=map.elevation(p)-0.65;
            return p;
        };
        for (int x=-112;x<112;++x) for (int y=-112;y<112;++y)
        {
            auto a=ground(x,y);
            if (near(a)>1600) continue;
            scene.stone.quad(a,ground(x+1,y),ground(x+1,y+1),ground(x,y+1),0x9b9d8d);
        }
        for (const auto& shape : map.polygons)
        {
            if (shape.type==Cover::Building) continue;
            Point mid=(shape.low+shape.high)*0.5;
            const bool lake=shape.type==Cover::Water;
            const double d=near(mid)-(shape.high-shape.low).length()*0.5;
            if (d>(lake?1350:570)) continue;
            RGB tint = lake ? 0x256e79 : shape.type==Cover::Lawn ? grass : shape.type==Cover::Trees ? 0x476842 :
                       shape.type==Cover::Sand ? 0xc4b792 : shape.type==Cover::Civic ? 0x8c9874 : 0xc1b298;
            auto vertex=[&](Point p) {
                p.z=map.elevation(p)-(lake?0.13:0.42);
                return Vertex{p,tint,Up,p.x/22,p.y/22,Forward};
            };
            fill(shape,[&](Point a,Point b,Point c,Point d) {
                const int steps = int(std::ceil(std::max(distance(a,d),distance(b,c))/38));
                auto& mesh=lake ? scene.water : scene.stone;
                for (int i=0; i<steps; ++i)
                {
                    double u=double(i)/steps,v=double(i+1)/steps;
                    mesh.patch(vertex(a.lerp(d,u)),vertex(b.lerp(c,u)),vertex(b.lerp(c,v)),vertex(a.lerp(d,v)));
                }
            });
            if (d<300 && (shape.type==Cover::Trees || shape.type==Cover::Lawn))
            {
                const double pitch=(shape.type==Cover::Trees ? 16 : 29)*(compact?1.5:1.);
                for (double x=shape.low.x+7; x<shape.high.x; x+=pitch)
                    for (double y=shape.low.y+6; y<shape.high.y; y+=pitch)
                    {
                        Point p{x+5*std::sin(y),y+5*std::cos(x),0};
                        if (near(p)>280 || !shape.contains(p) || map.blocked(p,false,2)) continue;
                        auto pin=map.snap(p,14);
                        if (pin && distance(map.at(pin),p)<map.roads[pin.road].width+3) continue;
                        p.z=map.elevation(p)-0.25;
                        tree(p,2.3+noise(p)*2,near(p)<66);
                    }
            }
            budget();
        }
    }

    void ring(Point base, double z, double h, double r, double r2, RGB color, int n=24)
    {
        auto rim=[&](int i,double radius,double level) {
            double angle=Tau*i/n;
            return base+Point{radius*std::cos(angle),radius*std::sin(angle),level};
        };
        for (int i=0;i<n;++i)
        {
            auto a=rim(i,r,z), b=rim(i+1,r,z), c=rim(i+1,r2,z+h), d=rim(i,r2,z+h);
            detail.quad(a,b,c,d,color);
            if (r!=r2) detail.tri(a,b,base+Up*z,color);
        }
    }

    void capitol()
    {
        // Shape the mapped 92 m drum into the stepped pink granite rotunda.
        Point base=dome+Up*map.elevation(dome);
        Frame f=face(base,map.grid.project(30.27274,-97.74109)-dome);
        for (int sign : {-1,1})
        {
            auto wing=f.at(0,sign*38,15);
            detail.box(wing,{38,57,30},0xc78c74,f);
            detail.box(wing+Up*15.4,{40,59,1.45},granite,f);
            detail.box(wing+Up*17.5,{35,55,3.4},0x8e5d54,f);
            for (int i=0;i<11;++i)
            {
                double y=sign*(14+i*4.84);
                detail.box(f.at(19.4,y,14),{1.25,1.15,28},0xeab299,f);
                for (double z:{7.,15.,23.}) detail.box(f.at(19.2,y+sign*2.25,z),{0.5,2.1,4.55},0x3e454b,f);
            }
        }
        detail.box(f.at(14,0,16),{36,34,32},0xd7967e,f);
        detail.box(f.at(36,0,18),{11,23,21},0x5e4945,f);
        detail.box(f.at(36,0,30),{15,29,2},granite,f);
        for (int i=-3;i<=3;++i) detail.rod(f.at(42.6,i*3.9,6),f.at(42.6,i*3.9,29),1.05,0xf4bba4,8);
        detail.tri(f.at(43.65,-14,31),f.at(43.65,14,31),f.at(43.65,0,37),0xffc7a3);
        ring(base,28,8,18,16,0xdf9278);
        ring(base,36,17,13.55,13.55,0x755454);
        for (int i=0;i<28;++i)
        {
            auto p=base+Point{std::cos(Tau*i/28)*14.4,std::sin(Tau*i/28)*14.4,0};
            detail.rod(p+Up*36,p+Up*53,0.85,0xffbda1,6);
        }
        for (double level:{35.,37.,52.,54.}) ring(base,level,1.4,16.4,16.2,granite);
        ring(base,55,5,14,13.4,0xd88f79);
        for (int i=0;i<8;++i)
        {
            double a=i*1.31/8,b=(i+1)*1.31/8;
            ring(base,60+17*std::sin(a),17*(std::sin(b)-std::sin(a)),13.5*std::cos(a),13.5*std::cos(b),0xf0a48a,36);
        }
        ring(base,76,2,5.1,4.7,0xffc8a5);
        ring(base,78,5,3.6,3.6,0xa96e60);
        ring(base,83,3,4.1,1.1,granite);
        detail.rod(base+Up*86,base+Up*92,0.9,0x9d7153,8,0.34);
    }

    void westminster()
    {
        auto base=map.grid.project(51.50073,-0.12462);
        base.z=map.elevation(base);
        Frame f=face(base,{0.97,0.23,0});
        detail.box(f.at(0,0,30),{12,12,62},0xc9a275,f);
        for (int side=0;side<4;++side)
        {
            auto front=f.turned(side*pi/2);
            for (int i=-3;i<=3;++i) detail.box(front.at(6.1,1.6*i,28),{0.4,0.36,53},0x916d45,front);
            auto dial=front.at(6.5,0,55);
            detail.rod(dial,dial+front.forward*0.17,4.4,0x453c36,20);
            scene.signs.rod(dial+front.forward*0.32,dial+front.forward*0.48,3.75,0xffebb6,32);
            Point pivot=dial+front.forward*0.71;
            for(int mark=0;mark<12;++mark)
            {
                auto dir=front.right*std::sin(Tau*mark/12)+Up*std::cos(Tau*mark/12);
                detail.rod(pivot+dir*3.05,pivot+dir*3.62,0.14,0x252220,4);
            }
            detail.rod(pivot,pivot+Up*1.89+front.right*2.25,0.15,0x181b27,5);
            detail.rod(pivot,pivot+Up*1.32-front.right*1.69,0.21,0x181b27,5);
            for (int i=-2;i<=2;++i)
                detail.box(front.at(6.2,i*2.12,65.8),{0.34,1.3,4.8},0x292e33,front);
            auto spire=front.at(5.8,5.8,61);
            detail.rod(spire,spire+Up*8.1,0.83,0xc29959,5,0.06);
        }
        for (double h:{42.,48.,61.,63.,75.}) detail.box(f.at(0,0,h),{14,14,1.2},0xe7be65,f);
        ring(base,63,12,9,5.8,0x465056,4);
        ring(base,75,6,5.8,5.8,0xae8d52,8);
        ring(base,81,15,6.35,0.36,0x465562,4);
        detail.rod(base+Up*92.5,base+Up*97,0.27,0xdbb471,5,0.12);
        // The Palace riverfront is a repeated sequence of pointed bays,
        // buttresses and spires. Keep it beside the river, west of the bridge.
        auto palace=map.grid.project(51.49963,-0.12343);
        palace.z=map.elevation(palace);
        auto front=face(palace,{0.886,-0.462,0});
        for(int i=-19;i<=19;++i)
        {
            double u=i*5.04;
            bool tower=i%6==0;
            double h=tower?33:25.5;
            detail.box(front.at(u,-4,h*0.5),{5.1,8,h},0xbb9771,front);
            detail.box(front.at(u,0.2,14),{3.4,0.55,17.2},0x394344,front);
            detail.box(front.at(u,0.58,14),{0.22,0.25,17.5},0xc5a97b,front);
            for(double z:{8.,15.,21.,h})
                detail.box(front.at(u,0.52,z),{5.11,0.9,0.58},0xd7b885,front);
            for(double sign:{-1.,1.})
            {
                auto post=front.at(u+sign*2.15,0.6,0);
                detail.rod(post,post+Up*(h+0.6),0.56,0xc39a69,4);
                detail.rod(post+Up*(h+0.6),post+Up*(h+(tower?8:3.25)),0.63,0xcfad74,4,0.04);
            }
        }
        auto eye=map.grid.project(51.50332,-0.11954);
        if (!map.grid.contains(eye)) return;
        eye.z=map.elevation(eye)+72;
        auto rim=[&](double a){return eye+f.forward*(60*std::cos(a))+Up*(60*std::sin(a));};
        for(int i=0;i<64;++i)
        {
            Point p=rim(Tau*i/64);
            detail.rod(p,rim(Tau*(i+1)/64),0.72,0xe2e8e5,5);
            if (i%2==0)
            {
                detail.rod(eye,p,0.16,0xbebec8,3);
                detail.box(p,{3.2,6.6,3.4},0xadb8be,f);
            }
        }
        for(double sign:{-1.,1.}) detail.rod(eye,eye-Up*72+f.right*19+f.forward*(sign*21),1.72,0xeeeeef,6);
    }

    void building(const Polygon& shape)
    {
        Point mid=(shape.low+shape.high)*0.5;
        double d=near(mid), height=shape.top;
        if (d>std::clamp((compact?115:300)+height*7,compact?155.:340.,2200.)) return;
        const double span=(shape.high-shape.low).length();
        if (span<1.5 || (d>200 && span<7)) return;
        if (austin && distance(mid,dome)<78) return;
        if (london && distance(mid,map.grid.project(51.50073,-0.12462))<12) return;
        bool frost = austin && height>145 && distance(mid,map.grid.project(30.26646,-97.74266))<32;
        bool glass = frost || (height>35 && noise(mid)>0.22);
        double base=map.elevation(mid);
        double top=base+height;
        double bottom=base+shape.bottom;
        RGB tint=shape.color;
        if (frost) { top-=27; tint=0x7699b6; }
        if (!tint)
        {
            constexpr RGB masonry[]{0xcab6a4,0xe2dac8,0xb97755,0xe7d4b4,0xa8998e,0x996655,0xe4e2dc,0xa08678};
            constexpr RGB towers[]{0x728ca6,0x71858e,0xabc1c7,0x374653,0x476387,0x9cb3c9,0x364355,0x296269};
            int n=int(noise(mid+Right*98.3)*8);
            tint=glass?towers[n]:masonry[n];
            if (london && height<43) tint=mix(tint,0xb69983,0.28);
        }
        double floor=height>36?3.68:3.28;
        for(const auto& ring:shape.rings)
        {
            Point a=ring.back();
            for(Point b:ring)
            {
                double len=(b-a).length();
                if(len>0.05)
                {
                    Point p=a+Up*(shape.bottom>0.1?bottom:std::min(base,map.elevation(a))-2.6);
                    Point q=b+Up*(shape.bottom>0.1?bottom:std::min(base,map.elevation(b))-2.6);
                    Point r=b+Up*top, s=a+Up*top;
                    double n=std::max(1.,std::round(len/((glass?1.7:2.91)+noise(mid)*0.93)));
                    auto give = [&](Point v, double x) {
                        return Vertex{v,tint,{},x,(v.z-base)/floor};
                    };
                    if (height>3.7 && len>1.2)
                        scene.buildings.patch(give(p,0),give(q,n),give(r,n),give(s,0));
                    else detail.quad(p,q,r,s,tint);
                    if (d<(compact?52:165) && height>=5 && len>3)
                    {
                        Frame f=face((a+b)*0.5,b-a);
                        detail.box(f.at(0,0,top-0.21),{len+0.16,0.46,0.52},mix(tint,white,0.45),f);
                        if (shape.bottom==0 && len>6 && height>6)
                        {
                            detail.box(f.at(0,0,base+3.82),{len,0.85,0.38},mix(tint,iron,0.43),f);
                            if(d<92)
                            {
                                for(int j=1;j<=int(len/4.6);++j)
                                    detail.box(f.at(4.6*j-len/2-2,0,base+1.65),{0.27,0.76,4.18},0x494e54,f);
                                detail.box(f.at(0,0,base+0.14),{len,0.7,0.43},0x574d47,f);
                                if (height>25)
                                {
                                    for(double j=-len/2+4.5;j<len/2;j+=9.3)
                                        detail.box(f.at(j,0,(top+base)*0.5),{0.32,0.71,height},mix(tint,iron,0.39),f);
                                }
                            }
                            if (d<65 && noise(a)>0.54)
                                detail.box(f.at(0,0,base+3.42),{len*0.8,2.3,0.25},
                                           noise(b)>0.53 ? 0x7c352e : 0x234d52,f);
                        }
                    }
                }
                a=b;
            }
        }
        if (d<500 || height>30)
        {
            fill(shape,[&](Point a,Point b,Point c,Point d) {
                auto roof=Up*top;
                detail.quad(a+roof,b+roof,c+roof,d+roof,mix(tint,iron,0.53));
            });
            if (shape.contains(mid) && height>=8 && span>=15 && !frost)
            {
                auto size=shape.high-shape.low;
                detail.box(mid+Up*(top+0.8),{size.x*0.2,size.y*0.2,1.7},0x8b9597);
            }
        }
        if (frost)
        {
            Point p=mid+Up*top;
            Frame base=face(p,{0.954,0.301,0});
            detail.box(p+Up*4.5,{24,24,10},0x6386a0,base);
            for(int i=0;i<8;++i)
            {
                Frame side=base.turned(Tau*i/8);
                Point q=side.at(12,0,3);
                auto peak=side.at(8,0,i%2?21:26.5);
                for (int sign:{-1,1})
                {
                    auto corner=q+side.right*(sign*6.4);
                    detail.tri(q,corner,peak,sign>0?0x78a2bf:0xb7d1db);
                    detail.rod(corner,peak,0.24,0xf0eee8,4);
                    for(double h:{0.30,0.54,0.78})
                        detail.rod(corner.lerp(peak,h),q.lerp(peak,h),0.11,0x415569,4);
                }
                detail.rod(q,peak,0.24,0xcfe2eb,4);
            }
        }
    }

    void lamp(const Frame& f,double side,bool bridge)
    {
        const RGB metal=bridge?0x205348:0x535957;
        auto p=f.center;
        detail.rod(p-Up*0.4,p+Up*6.5,0.12,metal,6,0.066);
        detail.rod(p,p+Up*0.7,0.23,metal,6,0.14);
        if (bridge && london)
        {
            detail.rod(p+Up*0.65,p+Up*1.62,0.19,iron,8,0.12);
            detail.rod(p+Up*5.1,p+Up*5.54,0.23,iron,7,0.11);
            for(double dist:{-0.78,0.,0.78})
            {
                auto lamp=f.at(dist,0,dist?6.08:6.71);
                detail.rod(p+Up*5.3,lamp,0.07,iron,4);
                detail.rod(lamp-Up*0.04,lamp+Up*0.16,0.23,iron,6,0.15);
                scene.signs.rod(lamp+Up*0.16,lamp+Up*0.68,0.15,0xf2ead4,8,0.27);
                detail.rod(lamp+Up*0.68,lamp+Up*1.08,0.31,iron,6,0.02);
            }
            return;
        }
        Point arm=f.at(0,-side*1.3,6.79);
        detail.rod(p+Up*6.16,arm,0.054,metal,5);
        detail.rod(p+Up*5.79,arm-Up*0.19,0.044,metal,5);
        detail.box(arm,{0.34,0.74,0.19},metal,f);
        scene.signs.box(arm-Up*0.119,{0.27,0.61,0.052},0xfde4ae,f);
        if (bridge)
        {
            detail.rod(p+Up*6.48,p+Up*6.83,0.20,metal,6,0.04);
            detail.box(f.at(0,side*0.46,4.67),{0.04,0.7,1.68},0x177b88,f);
            detail.box(f.at(0,side*0.46,4.11),{0.05,0.7,0.36},0xeca153,f);
        }
    }

    void bridge(const Frame& a, const Frame& b, const Road& road, bool major, int i)
    {
        double width=road.width;
        for (double side : {-1.,1.})
        {
            if (side==road.median) continue;
            double y=side*(width+(major?3.3:1.35));
            RGB rail=major?0x356655:0x6d777a;
            wall(detail,a,b,y,-1.5,0.27,0xb6ac98);
            wall(detail,a,b,width*side,-0.15,0.14,0xa19d91);
            ribbon(detail,a,b,width*side,y,0.14,0xbab4a3);
            wall(detail,a,b,y,1.11,1.24,rail);
            wall(detail,a,b,y,0.42,0.49,rail);
            wall(detail,a,b,y,0.84,0.9,rail);
            detail.box(a.at(0,y,0.65),{0.18,0.19,1.23},rail,a);
            if (london && major)
            {
                double span=distance(a.center,b.center);
                for (double t=0.24;t<span;t+=0.39)
                    detail.box(a.at(t,y,0.73),{0.068,0.08,0.94},rail,a);
            }
            if (i%8==0 && major) lamp(face(a.at(0,side*(width+0.49),0.14),a.forward),side,true);
            if (i%10==0) detail.box(a.at(0,y*0.76,-8.3),{2.12,2.8,14.3},0xa9aa99,a);
        }
    }

    void street(const Road& s,bool along)
    {
        Point mid=(s.a+s.b)*0.5,d=s.b-s.a;
        double length=d.length(), far=near(mid)-length*0.5;
        if (!along && far>(s.bridge ? 820 : s.kind==Kind::Service ? 140 : 440)) return;
        bool close=along || far<(compact?36:105);
        double w=s.width;
        int count=std::max(1,int(std::ceil(length/(close?3.2:14))));
        Frame a=face(map.surface(s,0),d);
        double start=s.u>=0 && map.nodes[s.u].degree>2 ? 9 : 0;
        double end=s.v>=0 && map.nodes[s.v].degree>2 ? 9 : 0;
        bool boulevard=along && w>6;
        bool congress=map.grid.austin() && s.street.find("Congress Avenue")!=std::string::npos;
        for (int j=0;j<count;++j)
        {
            Frame b=face(map.surface(s,double(j+1)/count),d);
            double u=length*j/count, v=length*(j+1)/count;
            double h=along?-0.067:s.kind==Kind::Service?-0.24:-0.095;
            if (close || s.bridge)
            {
                auto asphalt=[&](const Frame& f, double x, double y) {
                    return Vertex{f.at(0,y,h),0x555553,Up,x/53.,0.5+y/20.,f.forward};
                };
                scene.asphalt.patch(asphalt(a,u,-w),asphalt(b,v,-w),asphalt(b,v,w),asphalt(a,u,w));
                for (double side:{-w,w}) wall(detail,a,b,side,-1.4,h,0x555554);
            }
            else ribbon(detail,a,b,-w,w,h,0x41464c);
            if (s.bridge && close) bridge(a,b,s,congress || along,j);
            else if (close && s.kind!=Kind::Service && u>=start && v<=length-end)
            {
                for(double side:{-1.,1.})
                {
                    if (side==s.median) continue;
                    double y=w*side;
                    double outer=y+side*(boulevard?4.15:1.95);
                    ribbon(detail,a,b,y,outer,0.115,0xab9e8d);
                    wall(detail,a,b,y,-0.85,0.138,0x938e80);
                    ribbon(detail,a,b,y,y+0.22*side,0.14,0xd4ceba);
                    wall(detail,a,b,outer,-2.4,0.115,0x817566);
                    // Cap only the two exposed ends, not both sides of every
                    // internal seam along the same continuous sidewalk.
                    if (j==0 || length*(j-1)/count<start)
                        detail.quad(a.at(0,y,0.12),a.at(0,outer,0.12),a.at(0,outer,-1.6),a.at(0,y,-1.6),0x877d72);
                    if (j+1==count || length*(j+2)/count>length-end)
                        detail.quad(b.at(0,y,0.12),b.at(0,outer,0.12),b.at(0,outer,-1.6),b.at(0,y,-1.6),0x877d72);
                    if (along && j%8==(side<0?0:3)) lamp(face(a.at(0,y+0.61*side,0),d),side,false);
                    if (along && j%6==(side<0?2:4))
                    {
                        auto p=a.at(0,y+side*(boulevard?2.6:1.54),0);
                        if(!map.blocked(p,false,1.45) && noise(p)>0.14)
                            tree(p,(boulevard?2.74:1.85)*(0.83+noise(p+Right)*0.42),true);
                    }
                }
            }
            if (along && s.bridge && congress)
            {
                for (double side:{-1.,1.})
                {
                    ribbon(detail,a,b,side*(w-1.52),side*(w-0.12),0.015,0x4b8071);
                    ribbon(detail,a,b,side*(w-1.69),side*(w-1.55),0.027,white);
                    if (j%3==0) detail.rod(a.at(0,side*(w-1.61),0),a.at(0,side*(w-1.61),0.58),0.047,white,4);
                }
            }
            a=b;
        }
    }

    void junction(const Frame& approach, double width, bool major, int node, const Road& road, double position)
    {
        Frame a=approach,b=a;
        // Join the curb cuts with a continuous, grade-matched asphalt apron.
        auto strip=[&](double x,double y) {
            Point p=approach.at(x,y,0);
            p.z=map.elevation(p)-0.064;
            return Vertex{p,0x535353,Up,x/55.,0.5+y/20.,approach.forward};
        };
        for (int j=-5;j<5;++j)
            for (int k=-5;k<5;++k)
            {
                double x=j*2.85,y=k*2.85;
                scene.asphalt.patch(strip(x,y),strip(x+2.85,y),strip(x+2.85,y+2.85),strip(x,y+2.85));
            }
        a.center=approach.at(-12.35,0,0);
        b.center=approach.at(-10,0,0);
        for(double i=0.26-width;i<width-0.47;i+=0.93) ribbon(detail,a,b,i,i+0.47,0.042,0xdad8c9);
        if (!major) return;
        Point p=a.at(0,width+0.45,0);
        detail.rod(p-Up*0.35,p+Up*6.18,0.124,iron,6);
        detail.rod(p+Up*6.08,a.at(0,-1.87,6.08),0.089,iron,6,0.062);
        for (double lane:{-1.45,2.64})
        {
            auto light=a.at(0,lane,5.78);
            detail.box(light,{0.37,0.51,1.14},0xb69439,a);
            detail.box(light-a.forward*0.199,{0.06,0.42,1.08},0x28292a,a);
            for(int i=0;i<3;++i)
            {
                auto q=light-a.forward*0.25+Up*(i*0.34-0.34);
                (i?detail:scene.signs).rod(q,q-a.forward*0.07,0.13,i?0x4d392d:0x33e792,7);
            }
        }
        if (width<5.9) return;
        for(auto link:map.nodes[node].exits)
        {
            const auto& crossing=map.roads[link.road];
            if (crossing.street.empty() || crossing.street==road.street) continue;
            auto board=a.at(0,width-1.55,5.58);
            detail.box(board,{0.15,3.67,0.88},0x125643,a);
            detail.box(board+Up*0.43,{0.18,3.72,0.055},0xd7e9d6,a);
            detail.box(board-Up*0.43,{0.18,3.72,0.055},0xd7e9d6,a);
            // A cross street can change its name at the junction (East/West
            // 3rd at Congress). Prefer the side used by the planned turn.
            std::string title=crossing.street;
            for (const auto& cue:run.instructions)
                if (cue.direction && std::abs(cue.distance-position)<7) { title=cue.name; break; }
            signs.push_back({board,position-12.35,title});
            break;
        }
    }
    void course()
    {
        double s=0;
        for (const auto& leg:run.legs)
        {
            const auto& road=map.roads[leg.road];
            const auto endpoint=map.surface(road,leg.to);
            const int node=leg.to==0 ? road.u : leg.to==1 ? road.v : -1;
            if(node<0 || map.nodes[node].degree<3) continue;
            double best=1e10,pick=s;
            for(double d=s;d<=track.length;d+=1)
            {
                double gap=distance(endpoint,track.frame(d).center);
                if (gap<best) { best=gap; pick=d; }
                if (best<13 && gap>best+20) break;
            }
            if (best>15) continue;
            s=pick;
            crossings.push_back(s);
            if (s>25 && (crossings.size()==1 || s-crossings[crossings.size()-2]>34))
            {
                auto f=track.frame(s-11);
                f.center=f.at(11,0,0);
                junction(f,track.width(s-11),road.kind>=Kind::Secondary,node,road,s);
            }
        }
        int steps=int(std::ceil(track.length/1.65));
        auto a=track.frame(0);
        size_t leg=0;
        double covered=0;
        for (int i=0;i<steps;++i)
        {
            double u=track.length*i/steps, v=track.length*(i+1)/steps;
            Frame b=track.frame(v);
            while (leg+1<run.legs.size())
            {
                auto item=run.legs[leg];
                double length=distance(map.at({item.road,item.from}),map.at({item.road,item.to}));
                if (covered+length>u) break;
                covered+=length;
                ++leg;
            }
            const auto& road=map.roads[run.legs[leg].road];
            double w=track.width(u), end=track.width(v);
            auto vertex=[&](Frame f,double t,double y,RGB tint) {
                return Vertex{f.at(0,y,-0.007),tint,f.up,t/55.,0.5+y/20.,f.forward};
            };
            for(double side:{-1.,1.})
            {
                for (int j=0;j<4;++j)
                {
                    constexpr double lanes[]{0,0.26,0.58,0.93,1};
                    constexpr RGB road[]{0x555658,0x4b4b4b,0x505052,0x535454,0x646364};
                    scene.asphalt.patch(vertex(a,u,side*w*lanes[j],road[j]),vertex(b,v,side*end*lanes[j],road[j]),
                        vertex(b,v,side*end*lanes[j+1],road[j+1]),vertex(a,u,side*w*lanes[j+1],road[j+1]));
                }
            }
            bool crossing=std::any_of(crossings.begin(),crossings.end(),[u](double d){return std::abs(u-d)<11.8;});
            if (!crossing && std::abs(track.bend(u))<0.03)
            {
                for(double side:{-1.,1.})
                {
                    if (w>5.3 && !road.oneWay && !london)
                        ribbon(detail,a,b,0.12*side,0.23*side,0.016,0xf6c157);
                    if (side>0 && (london || road.oneWay) && i%5<3 && w>4.8)
                        ribbon(detail,a,b,-0.08,0.08,0.016,white);
                    if (w>6.8 && i%6<2) ribbon(detail,a,b,3.73*side,3.88*side,0.019,white);
                    ribbon(detail,a,b,(w-0.47)*side,(w-0.34)*side,0.024,london?0xd8a051:white);
                }
            }
            if (i%16==0 && u>7 && u<track.length-9)
            {
                double y=(london || run.lane<0?-1:1)*std::min(1.86,w*0.38);
                for (double side : {-1.,1.})
                {
                    Point p=a.at(1.6,y,0.047), q=a.at(0,y+side*0.83,0.047);
                    scene.signs.quad(p,q,q+a.forward*0.44,p+a.forward*0.44,0x37cdb8);
                }
            }
            a=b;
        }
        for(const auto& turn:run.instructions)
        {
            if(!turn.direction || turn.distance<17) continue;
            Frame f=track.frame(turn.distance-12);
            f=face(f.center,f.forward);
            for(int j=0;j<3;++j)
            {
                double y=(j-1)*1.48;
                auto sign=f.at(20,y,1.16);
                sign.z=map.elevation(sign)+1.24;
                if(distance(sign,track.frame(turn.distance+6).center)<track.width(turn.distance)+1) continue;
                detail.box(sign,{0.16,1.45,1.47},0x121923,f);
                detail.box(sign-Up*0.77,{0.09,0.12,0.9},iron,f);
                auto dir=f.right*turn.direction;
                Point plate=sign-f.forward*0.22;
                for(double z:{-0.6,0.6})
                    scene.signs.quad(plate-dir*0.44+Up*z,plate-dir*0.08+Up*z,
                                     plate+dir*0.49,plate+dir*0.13,Volt);
            }
        }
        Frame f=track.frame(track.length);
        double w=track.width(track.length);
        for(int sign:{-1,1})
        {
            double y=(w-0.15)*sign;
            detail.box(f.at(0,y,2.47),{0.52,0.8,5.24},Ink,f);
            scene.signs.box(f.at(-0.31,y,2.47),{0.14,0.36,5.18},Volt,f);
        }
        for(int i=-1;i<=0;++i)
            for(int j=0;j<24;++j)
                detail.box(f.at((i+0.5)*0.58,-w+(j+0.5)*w/12,0.027),{0.58,w/12,0.022},(i+j)%2?white:Ink,f);
    }
};

void generate(const District& map, const Route& route, Job& job, bool compact)
{
    auto scene = std::make_unique<dg::Landscape>();
    std::vector<Board> signs;
    City city(map,route,*scene,signs);
    city.compact=compact;
    job.step=1;
    city.landscape();
    job.check();
    job.step=2;
    size_t count=0;
    for(const auto& shape:map.polygons)
    {
        if (shape.type==Cover::Building) city.building(shape);
        if (++count%128==0) { job.check(); city.budget(); }
    }
    if (city.austin) city.capitol();
    if (city.london) city.westminster();
    job.step=3;
    for(size_t i=0;i<map.roads.size();++i)
    {
        city.street(map.roads[i],city.active[i]);
        if (i%128==0) { job.check(); city.budget(); }
    }
    city.course();
    job.check();
    city.budget();
    job.signs=std::move(signs);
    job.scene=std::move(scene);
}
}

void scenery(const District& map, const Route& route, Job& job)
{
    try { generate(map,route,job,false); }
    catch (const SceneLimit&)
    {
        // Discard the first mesh before rebuilding. Only decoration changes;
        // never shorten the route, alter the drivable surface or lift the cap.
        job.check();
        generate(map,route,job,true);
    }
}
}
