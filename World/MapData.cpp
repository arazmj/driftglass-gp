#include "District.h"

#include <algorithm>
#include <stdexcept>

namespace gp::world
{
void Job::check() const
{
    if (cancel) throw std::runtime_error("Cancelled");
}

void terrain(District& map,int x,int y,const uint8_t* rgba)
{
    // Terrarium encodes metres in unsigned R:G.B, biased by 32768.
    for (int row=0; row<256; ++row)
        for (int col=0; col<256; ++col)
        {
            int a = ((x*2-map.grid.x+Tiles)%Tiles)*128+col;
            if (a >= (Tiles-1)*128) a -= Tiles*128;
            int b = (y*2-map.grid.y)*128+row;
            if (a<0 || a>=256 || b<0 || b>=256) continue;
            auto rgb = rgba+4*(row*256+col);
            map.dem[b*256+a] = rgb[0]*256+rgb[1]+rgb[2]/256.f-32768.f;
        }
}

static void smooth(District& map)
{
    // Remove one-pixel DEM spikes at bridges and retaining walls.
    auto source = map.dem;
    for (int row=0; row<256; ++row)
        for (int col=0; col<256; ++col)
        {
            float sum=0;
            for (int i=-1; i<=1; ++i) for (int j=-1; j<=1; ++j)
                sum += source[std::clamp(row+i,0,255)*256+std::clamp(col+j,0,255)]*(i?1:2)*(j?1:2);
            map.dem[row*256+col] = sum/16;
        }
}

void readDistrict(District& map,Job& job,const std::function<void(int,int,int,int)>& streets,
                  const std::function<bool(int,int)>& heights)
{
    const auto& grid=map.grid;
    for (int dx=0; dx<2; ++dx) for (int dy=0; dy<2; ++dy)
    {
        job.check();
        job.step=1+2*dx+dy;
        streets((grid.x+dx+Tiles)%Tiles,grid.y+dy,dx,dy);
    }
    job.check();
    job.step=5;
    map.dem.resize(256*256);
    for (int col=int(std::floor(grid.x/2.)); col<=(grid.x+1)/2 && !map.dem.empty(); ++col)
        for (int y=grid.y/2; y<=(grid.y+1)/2; ++y)
        {
            job.check();
            if (!heights((col+Tiles/2)%(Tiles/2),y))
            {
                map.dem.clear();
                break;
            }
        }
    if (!map.dem.empty()) smooth(map);
    job.check();
    job.step=6;
    map.link();
    job.check();
    job.step=7;
}

void mapLayers(const District& map,const std::function<void(const Polygon&,dg::RGB)>& fill,
               const std::function<void(const Road&,dg::RGB,double)>& stroke)
{
    const double m=MapPixels/(2*map.grid.half);
    for (Cover type : {Cover::Civic,Cover::Paving,Cover::Lawn,Cover::Trees,Cover::Sand,Cover::Water,Cover::Building})
    {
        constexpr dg::RGB palette[]{0x35495d,0x0b6281,0x1c5049,0x166356,0x887d60,0x333652,0x293b4b};
        for (const auto& shape:map.polygons)
        {
            if (shape.type!=type) continue;
            fill(shape,type==Cover::Building ? dg::mix(0x2b4056,0x63758e,std::min(1.,shape.top/150)) : palette[int(type)]);
        }
    }
    for (int pass=0; pass<5; ++pass)
        for (const auto& road:map.roads)
        {
            if (!road.routable ? pass!=0 : (road.bridge ? pass<3 : pass!=1 && pass!=2)) continue;
            const bool rim=pass==1 || pass==3;
            double width=std::max(2.4/m,road.width*1.48);
            auto color=!road.routable ? 0x394d60 : rim ? 0x0e1a29 : road.kind>=Kind::Secondary ? 0xc2cfda : 0x7992a8;
            stroke(road,color,!road.routable ? 1.8/m : width+(rim?2.4/m:0));
        }
}

bool makeCacheSpace(const fs::path& file)
{
    std::error_code error;
    auto folder=file.parent_path();
    fs::create_directories(folder,error);
    if (error) return false;
    std::vector<std::pair<fs::file_time_type,fs::path>> previous;
    fs::directory_iterator entries(folder,error);
    for (; !error && entries!=fs::directory_iterator{}; entries.increment(error))
    {
        auto& item=*entries;
        if (item.path()==file || item.path().extension()!=".wdmap") continue;
        auto key=item.path().stem().wstring();
        if (key.find_first_not_of(L"0123456789-")!=std::wstring::npos || !item.is_regular_file(error)) continue;
        previous.emplace_back(item.last_write_time(error),item.path());
    }
    if (error) return false;
    std::sort(previous.begin(),previous.end());
    for (size_t i=0; i+6<=previous.size(); ++i)
        if (!fs::remove(previous[i].second,error)) return false;
    return true;
}
}
