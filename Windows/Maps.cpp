#include "Platform.h"

#include <winhttp.h>
#include <objidl.h>
#include <gdiplus.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <condition_variable>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <utility>

namespace gp::world
{
using Microsoft::WRL::ComPtr;
using Bytes=std::vector<uint8_t>;

std::string latin(std::string_view utf8)
{
    if (std::all_of(utf8.begin(),utf8.end(),[](unsigned char c){return c>=32 && c<127;}))
        return std::string(utf8);
    if (utf8.empty() || utf8.size()>512) return {};
    wchar_t wide[512], folded[1536];
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),wide,512);
    if (!n) return {};
    int count=FoldStringW(MAP_COMPOSITE,wide,n,folded,1536);
    std::string result;
    for (int i=0;i<count;++i)
        if (folded[i]>=32 && folded[i]<127) result+=char(folded[i]);
    return result;
}

namespace
{
// Only one district can be active. Cancelled requests cannot overlap a
// replacement download, and closing the game joins the worker.
class MapWorker
{
    std::mutex lock;
    std::condition_variable changed;
    std::function<void()> pending;
    bool closing=false;
    std::thread thread{[this] {
        for (;;)
        {
            std::unique_lock guard(lock);
            changed.wait(guard,[&]{return closing || pending;});
            if (closing) return;
            auto next=std::exchange(pending,{});
            guard.unlock();
            next();
        }
    }};
public:
    ~MapWorker()
    {
        {
            std::lock_guard guard(lock);
            closing=true;
        }
        changed.notify_one();
        thread.join();
    }

    std::shared_ptr<Job> queue(std::function<void(Job&)> task)
    {
        auto job=std::make_shared<Job>();
        std::lock_guard guard(lock);
        pending=[job,task=std::move(task)] {
            try { job->check(); task(*job); }
            catch (const std::exception& error) { job->error=error.what(); }
            job->done=true;
        };
        changed.notify_one();
        return job;
    }
};

MapWorker& worker()
{
    static MapWorker instance;
    return instance;
}

struct Http
{
    HINTERNET handle;
    ~Http() { if (handle) WinHttpCloseHandle(handle); }
};

Bytes fetch(const wchar_t* host,const std::string& path,size_t limit,Job& job)
{
    job.check();
    Http session{WinHttpOpen(L"DriftglassGP-WorldDrive/2.0-alpha4 (Windows; github.com/arazmj/driftglass-gp)",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0)};
    if (!session.handle || !WinHttpSetTimeouts(session.handle,6500,6500,9000,9000)) return {};
    Http site{WinHttpConnect(session.handle,host,INTERNET_DEFAULT_HTTPS_PORT,0)};
    if (!site.handle) return {};
    std::wstring url(path.begin(),path.end());
    Http request{WinHttpOpenRequest(site.handle,L"GET",url.c_str(),nullptr,WINHTTP_NO_REFERER,
                                    WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE)};
    DWORD disable=WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_REDIRECTS;
    DWORD compression=WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
    if (!request.handle ||
        !WinHttpSetOption(request.handle,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable) ||
        !WinHttpSetOption(request.handle,WINHTTP_OPTION_DECOMPRESSION,&compression,sizeof compression) ||
        !WinHttpSendRequest(request.handle,WINHTTP_NO_ADDITIONAL_HEADERS,0,WINHTTP_NO_REQUEST_DATA,0,0,0) ||
        !WinHttpReceiveResponse(request.handle,nullptr)) return {};
    DWORD status=0,size=sizeof status;
    if (!WinHttpQueryHeaders(request.handle,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX,&status,&size,WINHTTP_NO_HEADER_INDEX) || status!=200) return {};
    Bytes bytes;
    const auto deadline=GetTickCount64()+16000;
    for (;;)
    {
        job.check();
        uint8_t chunk[16384];
        DWORD count=0;
        if (GetTickCount64()>deadline || !WinHttpReadData(request.handle,chunk,sizeof chunk,&count) ||
            bytes.size()+count>limit) return {};
        if (!count) return bytes;
        bytes.insert(bytes.end(),chunk,chunk+count);
    }
}

constexpr auto provider=L"tiles.openfreemap.org";
std::string planet(Job& job)
{
    const auto data=fetch(provider,"/planet",262144,job);
    if (data.empty()) throw std::runtime_error("OpenFreeMap unavailable. Check your Internet connection or use Austin.");
    // Accept only the version component from TileJSON. Both hosts and all
    // remaining parts of the request path are fixed by the game.
    const std::string json(data.begin(),data.end());
    constexpr std::string_view prefix="https://tiles.openfreemap.org/planet/";
    auto tiles=json.find("\"tiles\"");
    auto start=json.find(prefix,tiles);
    if (start!=std::string::npos)
    {
        start+=prefix.size();
        auto end=json.find("/{z}/{x}/{y}.pbf\"",start);
        if (end!=std::string::npos && end>start && end-start<=100)
        {
            auto version=json.substr(start,end-start);
            if (version.find_first_not_of("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-")==std::string::npos)
                return "/planet/"+version+"/14/";
        }
    }
    throw std::runtime_error("Unrecognized map service response. Austin is available offline.");
}

bool heightTile(District& map,Bytes& data,int x,int y)
{
    if (data.empty() || data.size()>MaxHeight) return false;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> image;
    ComPtr<IWICFormatConverter> colors;
    UINT w=0,h=0;
    Bytes pixels(256*256*4);
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory(data.data(),DWORD(data.size()))) ||
        FAILED(wic->CreateDecoder(GUID_ContainerFormatPng,nullptr,&decoder)) ||
        FAILED(decoder->Initialize(stream.Get(),WICDecodeMetadataCacheOnLoad)) ||
        FAILED(decoder->GetFrame(0,&image)) || FAILED(image->GetSize(&w,&h)) || w!=256 || h!=256 ||
        FAILED(wic->CreateFormatConverter(&colors)) ||
        FAILED(colors->Initialize(image.Get(),GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,
                                   WICBitmapPaletteTypeCustom)) ||
        FAILED(colors->CopyPixels(nullptr,1024,UINT(pixels.size()),pixels.data()))) return false;
    terrain(map,x,y,pixels.data());
    return true;
}

void drawing(Gdiplus::Status status)
{
    if (status!=Gdiplus::Ok) throw std::runtime_error("Windows could not draw the area map.");
}

void paint(District& map)
{
    constexpr int n=MapPixels;
    map.pixels.resize(n*n*4);
    Gdiplus::Bitmap bitmap(n,n,n*4,PixelFormat32bppARGB,map.pixels.data());
    drawing(bitmap.GetLastStatus());
    Gdiplus::Graphics gfx(&bitmap);
    drawing(gfx.Clear(Gdiplus::Color(0xff19283a)));
    drawing(gfx.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias));
    const double scale=n/(2*map.grid.half);
    auto point=[&](Point p){return Gdiplus::PointF(float(n/2+p.y*scale),float(n/2-p.x*scale));};
    std::vector<Gdiplus::PointF> vertices;
    mapLayers(map,[&](const Polygon& shape,dg::RGB color) {
        Gdiplus::GraphicsPath path(Gdiplus::FillModeAlternate);
        for (const auto& ring:shape.rings)
        {
            vertices.clear();
            for (auto p:ring) vertices.push_back(point(p));
            drawing(path.AddPolygon(vertices.data(),int(vertices.size())));
        }
        Gdiplus::SolidBrush brush(Gdiplus::Color(color|0xff000000));
        drawing(gfx.FillPath(&brush,&path));
    },[&](const Road& road,dg::RGB color,double width) {
        Gdiplus::Pen pen(Gdiplus::Color(color|0xff000000),float(width*scale));
        drawing(pen.SetLineCap(Gdiplus::LineCapRound,Gdiplus::LineCapRound,Gdiplus::DashCapFlat));
        drawing(gfx.DrawLine(&pen,point(road.a),point(road.b)));
    });
}

// A local file stores four decoded street payloads, followed by optional PNGs
// in the shared district order. Zero length denotes unavailable elevation.
struct Cache
{
    std::ifstream input;
    Bytes output;
    Bytes read(size_t limit)
    {
        uint32_t size=0;
        if (!input.read(reinterpret_cast<char*>(&size),sizeof size) || size>limit)
            throw std::runtime_error("Bad saved map. Search again and select Reload online.");
        Bytes bytes(size);
        if (size && !input.read(reinterpret_cast<char*>(bytes.data()),size))
            throw std::runtime_error("Incomplete saved map. Select Reload online.");
        return bytes;
    }
    void append(const Bytes& data)
    {
        auto n=uint32_t(data.size());
        auto bytes=reinterpret_cast<const uint8_t*>(&n);
        output.insert(output.end(),bytes,bytes+sizeof n);
        output.insert(output.end(),data.begin(),data.end());
    }
    bool save(const fs::path& file) const
    {
        if (output.size()>MaxCache || !makeCacheSpace(file)) return false;
        auto temp=file;
        temp+=L".tmp";
        std::ofstream out(temp,std::ios::binary);
        out.write(reinterpret_cast<const char*>(output.data()),std::streamsize(output.size()));
        out.close();
        std::error_code error;
        if (out) fs::rename(temp,file,error);
        if (out && !error) return true;
        fs::remove(temp,error);
        return false;
    }
};

void prepare(Job& job,const Place& place,const fs::path& folder,bool network,bool refresh)
{
    auto map=std::make_shared<District>(place);
    const auto file=folder/(map->grid.key()+".wdmap");
    Cache cache;
    map->bundled=map->grid.austin();
    map->cached=!map->bundled && !refresh && !folder.empty() && fs::is_regular_file(file);
    if (map->cached)
    {
        if (fs::file_size(file)>MaxCache) throw std::runtime_error("Saved map too large. Select Reload online.");
        cache.input.open(file,std::ios::binary);
    }
    bool download=!map->bundled && !map->cached;
    if (download && !network) throw std::runtime_error("This area is not saved. Load it online or choose Austin.");
    const auto prefix=download ? planet(job) : std::string{};
    auto source=[&](const std::string& name,const wchar_t* host,const std::string& path,size_t limit) {
        if (map->cached) return cache.read(limit);
        if (map->bundled)
        {
            std::ifstream in(resourcePath("World/Austin/"+name),std::ios::binary|std::ios::ate);
            const std::streamoff size=in.tellg();
            if (size<=0 || size>std::streamoff(limit)) return Bytes{};
            Bytes bytes(static_cast<size_t>(size));
            in.seekg(0);
            if (!in.read(reinterpret_cast<char*>(bytes.data()),size)) return Bytes{};
            return bytes;
        }
        auto data=fetch(host,path,limit,job);
        cache.append(data);
        return data;
    };
    readDistrict(*map,job,[&](int x,int y,int dx,int dy) {
        auto col=std::to_string(x),row=std::to_string(y);
        auto bytes=source(col+"-"+row+".pbf",provider,prefix+col+"/"+row+".pbf",MaxTile);
        if (bytes.empty()) throw std::runtime_error("Street tile missing. Check your connection or choose another location.");
        map->decode(bytes,dx,dy);
    },[&](int x,int y) {
        auto col=std::to_string(x),row=std::to_string(y);
        auto bytes=source("dem-"+col+"-"+row+".png",L"s3.amazonaws.com",
                          "/elevation-tiles-prod/terrarium/13/"+col+"/"+row+".png",MaxHeight);
        return heightTile(*map,bytes,x,y);
    });
    paint(*map);
    job.check();
    if (download && !folder.empty()) map->saved=cache.save(file);
    job.map=std::move(map);
}
}

std::shared_ptr<Job> load(const Place& place,const fs::path& cache,bool network,bool refresh)
{
    return worker().queue([=](Job& job) {
        struct Libraries
        {
            ULONG_PTR graphics=0;
            ~Libraries() { if (graphics) Gdiplus::GdiplusShutdown(graphics); CoUninitialize(); }
        };
        check(CoInitializeEx(nullptr,COINIT_MULTITHREADED),"Cannot initialize the map worker");
        Libraries libs;
        Gdiplus::GdiplusStartupInput options;
        drawing(Gdiplus::GdiplusStartup(&libs.graphics,&options,nullptr));
        prepare(job,place,cache,network,refresh);
    });
}

std::shared_ptr<Job> build(const std::shared_ptr<District>& map,const std::shared_ptr<Route>& route)
{
    return worker().queue([=](Job& job){scenery(*map,*route,job);});
}
}
