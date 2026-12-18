#include "Platform.h"

#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <shlobj.h>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace gp
{
void check(HRESULT result, const char* operation)
{
    if (SUCCEEDED(result)) return;
    char code[24];
    snprintf(code,sizeof code," (0x%08lX)",static_cast<unsigned long>(result));
    throw std::runtime_error(std::string(operation)+code);
}

fs::path resourcePath(const std::string& file)
{
    static const auto root = [] {
        std::wstring path(32768,L'\0');
        const auto count = GetModuleFileNameW(nullptr,path.data(),DWORD(path.size()));
        if (!count || count >= path.size()) throw std::runtime_error("Cannot locate the game folder.");
        path.resize(count);
        return fs::path(path).parent_path() / L"Data";
    }();
    return root / file;
}

fs::path profilePath()
{
    PWSTR folder = nullptr;
    check(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&folder),"Cannot find Local AppData");
    fs::path base(folder);
    CoTaskMemFree(folder);
    auto profile = base / L"Driftglass GP";
    fs::create_directories(profile);
    return profile;
}

void Game::config(bool write)
{
    if (profile.empty()) return;
    const auto file = profile / L"Driver.txt";
    if (write)
    {
        const auto temp = profile / L"Driver.tmp";
        std::ofstream out(temp);
        out << "DGP1 " << std::quoted(driver[0].name);
        for (int i = 0; i < 2; ++i) out << ' ' << driver[i].model << ' ' << driver[i].paint << ' ' << camera[i];
        out << ' ' << music << ' ' << effects << ' ' << automatic << ' ' << motion << ' ' << detail << '\n';
        out.close();
        std::error_code error;
        if (out) fs::rename(temp,file,error);
        if (!out || error) notify("Could not save your driver settings.");
        return;
    }
    if (!fs::exists(file)) return;
    std::ifstream in(file);
    std::string version;
    dg::Driver drivers[2]{driver[0],driver[1]};
    int views[2]{}, score = 0, volume = 0, quality = 0;
    bool assist = false, movement = false;
    if (fs::file_size(file) <= 256)
    {
        in >> version >> std::quoted(drivers[0].name);
        for (int i = 0; i < 2; ++i) in >> drivers[i].model >> drivers[i].paint >> views[i];
        in >> score >> volume >> assist >> movement >> quality;
    }
    if (!in || version != "DGP1" || !drivers[0].valid() || !drivers[1].valid() ||
        unsigned(views[0]) > 2 || unsigned(views[1]) > 2 || unsigned(score) > 10 ||
        unsigned(volume) > 10 || unsigned(quality) > 2)
    {
        notify("Driver settings unreadable. Using defaults.");
        return;
    }
    for (int i = 0; i < 2; ++i) { driver[i] = drivers[i]; camera[i] = views[i]; }
    music = score;
    effects = volume;
    automatic = assist;
    motion = movement;
    detail = quality;
}

std::string lanIP()
{
    ULONG bytes = 15000;
    std::vector<unsigned char> storage(bytes);
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER | GAA_FLAG_INCLUDE_GATEWAYS;
    std::string address = "Use the host's LAN IPv4 address";
    for (int tries = 0; tries < 3; ++tries)
    {
        storage.resize(bytes);
        auto* list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(storage.data());
        ULONG status = GetAdaptersAddresses(AF_INET,flags,nullptr,list,&bytes);
        if (status == ERROR_BUFFER_OVERFLOW) continue;
        if (status != NO_ERROR) break;
        for (auto* link = list; link; link = link->Next)
        {
            if (link->OperStatus != IfOperStatusUp ||
                (link->IfType != IF_TYPE_ETHERNET_CSMACD && link->IfType != IF_TYPE_IEEE80211)) continue;
            for (auto* ip = link->FirstUnicastAddress; ip; ip = ip->Next)
            {
                auto* local = reinterpret_cast<sockaddr_in*>(ip->Address.lpSockaddr);
                char text[INET_ADDRSTRLEN];
                if (local && local->sin_family == AF_INET &&
                    inet_ntop(AF_INET,&local->sin_addr,text,sizeof text))
                {
                    address = text;
                    if (link->FirstGatewayAddress) return address;
                }
            }
        }
        break;
    }
    return address;
}

std::vector<uint8_t> Overlay::buildAtlas()
{
    // White glyphs on a top-down DIB give us grayscale coverage without
    // ClearType's display-dependent subpixels. Keep the HUD at output resolution.
    struct Context
    {
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bitmap{};
        HFONT font{};
        ~Context() { DeleteDC(dc); DeleteObject(bitmap); DeleteObject(font); }
    } ctx;
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER),atlasSize,-atlasSize,1,32,BI_RGB,0,0,0,0,0};
    void* dib = nullptr;
    ctx.bitmap = CreateDIBSection(ctx.dc,&info,DIB_RGB_COLORS,&dib,nullptr,0);
    if (!ctx.dc || !ctx.bitmap || !SelectObject(ctx.dc,ctx.bitmap))
        throw std::runtime_error("Could not create the HUD font atlas.");
    memset(dib,0,atlasSize*atlasSize*4);
    SetBkMode(ctx.dc,TRANSPARENT);
    SetTextAlign(ctx.dc,TA_LEFT | TA_BASELINE);
    SetTextColor(ctx.dc,RGB(255,255,255));
    int y = 0;
    for (int face = 0; face < 2; ++face)
    {
        int x = 0, size = int(sizes[face]), height = int(std::ceil(rowHeight(sizes[face])));
        ctx.font = CreateFontW(-size,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_TT_PRECIS,
                               CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        auto previous = SelectObject(ctx.dc,ctx.font);
        if (!ctx.font || !previous) throw std::runtime_error("Cannot load a Windows font.");
        for (wchar_t code = 32; code <= 127; ++code)
        {
            const wchar_t ch=code==127 ? 0x00a9 : code;
            SIZE cell{};
            if (!GetTextExtentPoint32W(ctx.dc,&ch,1,&cell) || !cell.cx)
                throw std::runtime_error("Cannot measure the HUD font.");
            int width = cell.cx+14;
            if (x+width > atlasSize) { x = 0; y += height; }
            if (y+height > atlasSize || !TextOutW(ctx.dc,x+7,y+size,&ch,1))
                throw std::runtime_error("Incomplete HUD font atlas.");
            glyphs[face][code-32] = {float(x),float(y),float(width),float(cell.cx)};
            x += width;
        }
        SelectObject(ctx.dc,previous);
        DeleteObject(ctx.font);
        ctx.font = nullptr;
        y += height;
    }
    GdiFlush();
    std::vector<uint8_t> pixels(atlasSize*atlasSize);
    for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<uint8_t*>(dib)[i*4+1];
    return pixels;
}
}
