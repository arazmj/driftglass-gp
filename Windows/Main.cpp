#include "Platform.h"
#include "Checks.h"

#include <dxgi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <xinput.h>
#include <algorithm>
#include <chrono>
#include <stdexcept>

#if !defined(_M_X64) && !defined(__x86_64__)
#error The Windows edition requires x64.
#endif

namespace gp
{
namespace
{
constexpr wchar_t title[] = L"Driftglass GP  /  World Drive  /  Direct3D 11";
constexpr DWORD windowed = WS_OVERLAPPEDWINDOW;
using Clock = std::chrono::steady_clock;

class Window
{
    Game game;
    Renderer& renderer;
    HWND handle{};
    WINDOWPLACEMENT placement{};
    std::array<bool,256> held{};
    WORD buttons[2]{};
    ULONGLONG probe[XUSER_MAX_COUNT]{};
    std::exception_ptr error;
    bool active = false;

    void searchText(const wchar_t* value,int length)
    {
        char text[400];
        int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value,length,text,sizeof text,nullptr,nullptr);
        if (size) game.world->text(game,world::latin({text,size_t(size)}));
        else game.notify("Use a short city name or decimal latitude, longitude.");
    }

    void pasteLocation()
    {
        if (!OpenClipboard(handle)) { game.notify("Clipboard unavailable."); return; }
        HANDLE clip=GetClipboardData(CF_UNICODETEXT);
        wchar_t value[101]{};
        int length=0;
        if (clip)
        {
            auto data=static_cast<const wchar_t*>(GlobalLock(clip));
            if (data)
            {
                size_t limit=std::min<size_t>(101,GlobalSize(clip)/sizeof(wchar_t));
                length=int(wcsnlen(data,limit));
                if (length<=100) std::copy_n(data,length,value);
                GlobalUnlock(clip);
            }
        }
        CloseClipboard();
        if (length && length<=100) searchText(value,length);
        else game.notify("Paste a short city name or latitude, longitude.");
    }

    void key(UINT code, bool repeat)
    {
        if (game.searching())
        {
            if (code==VK_BACK) game.key(Key::Delete);
            else if (code==VK_UP) game.key(Key::Up);
            else if (code==VK_DOWN) game.key(Key::Down);
            else if (code==VK_ESCAPE && !repeat) game.key(Key::Back);
            else if (code==VK_RETURN && !repeat) game.key(Key::Enter);
            else if (code=='V' && !repeat && (GetKeyState(VK_CONTROL)&0x8000)) pasteLocation();
            return;
        }
        if (game.editing())
        {
            if (code == VK_BACK) game.key(Key::Delete);
            if (code == VK_ESCAPE) game.key(Key::Back);
            if (code == VK_RETURN) game.key(Key::Enter);
            return;
        }
        if (code < held.size()) held[code] = true;
        if (repeat) return;
        switch (code)
        {
            case VK_F11: game.toggleFullscreen = true; break;
            case VK_RETURN: case VK_SPACE: game.key(Key::Enter); break;
            case VK_ESCAPE: game.key(Key::Back); break;
            case 'P': game.key(Key::Pause); break;
            case 'W': case VK_UP: game.key(Key::Up); break;
            case 'S': case VK_DOWN: game.key(Key::Down); break;
            case 'A': case VK_LEFT: game.key(Key::Left); break;
            case 'D': case VK_RIGHT: game.key(Key::Right); break;
            case 'C': game.key(Key::Camera); break;
            case 'M': game.key(Key::Camera2); break;
            case 'R': game.key(Key::Recover); break;
            case VK_OEM_2: game.key(Key::Recover2); break;
        }
    }

    bool mapPoint(world::Pointer action,LPARAM data,bool screen=false)
    {
        if (game.page!=Page::World) return false;
        POINT p{GET_X_LPARAM(data),GET_Y_LPARAM(data)};
        RECT bounds{};
        if ((screen && !ScreenToClient(handle,&p)) || !GetClientRect(handle,&bounds) ||
            !bounds.right || !bounds.bottom) return false;
        return game.world->pointer(game,action,p.x,p.y,bounds.right,bounds.bottom);
    }

    void point(LPARAM pos, bool click)
    {
        if (game.editing() || game.driving()) return;
        RECT bounds{};
        if (!GetClientRect(handle,&bounds) || !bounds.right || !bounds.bottom) return;
        auto hit = renderer.hit(float(GET_X_LPARAM(pos))/bounds.right,float(GET_Y_LPARAM(pos))/bounds.bottom);
        if (hit.row < 0 || hit.row >= int(game.rows.size())) return;
        game.select(hit.row);
        if (click) game.choose(hit.direction);
    }

    void fullscreen()
    {
        game.toggleFullscreen = false;
        if (!game.fullscreen)
        {
            MONITORINFO monitor{};
            monitor.cbSize = sizeof monitor;
            placement.length = sizeof placement;
            require(GetWindowPlacement(handle,&placement) &&
                    GetMonitorInfoW(MonitorFromWindow(handle,MONITOR_DEFAULTTONEAREST),&monitor),
                    "Cannot determine fullscreen dimensions");
            auto rect = monitor.rcMonitor;
            SetWindowLongPtrW(handle,GWL_STYLE,WS_POPUP | WS_VISIBLE);
            require(SetWindowPos(handle,HWND_TOP,rect.left,rect.top,rect.right-rect.left,rect.bottom-rect.top,
                                 SWP_FRAMECHANGED),"Cannot enter fullscreen");
        }
        else
        {
            SetWindowLongPtrW(handle,GWL_STYLE,windowed | WS_VISIBLE);
            require(SetWindowPlacement(handle,&placement) &&
                    SetWindowPos(handle,nullptr,0,0,0,0,SWP_FRAMECHANGED | SWP_NOSIZE | SWP_NOMOVE | SWP_NOZORDER),
                    "Cannot restore the game window");
        }
        game.fullscreen = !game.fullscreen;
    }

    LRESULT message(UINT msg, WPARAM keycode, LPARAM data)
    {
        switch (msg)
        {
            case WM_CLOSE: game.quit = true; return 0;
            case WM_ERASEBKGND: return 1;
            case WM_PAINT: ValidateRect(handle,nullptr); return 0;
            case WM_GETMINMAXINFO:
                reinterpret_cast<MINMAXINFO*>(data)->ptMinTrackSize = {940,560};
                return 0;
            case WM_DPICHANGED:
                if (!game.fullscreen)
                {
                    auto r = reinterpret_cast<RECT*>(data);
                    SetWindowPos(handle,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,
                                 SWP_NOZORDER | SWP_NOACTIVATE);
                }
                return 0;
            case WM_SETFOCUS: active = true; return 0;
            case WM_KILLFOCUS:
                active = false;
                held.fill(false);
                if (game.page == Page::Race && game.mode != dg::Mode::Lan) game.key(Key::Pause);
                return 0;
            case WM_CHAR:
                if (game.searching() && keycode>=32 && keycode<0x10000)
                {
                    wchar_t ch=wchar_t(keycode);
                    searchText(&ch,1);
                }
                else if (game.editing() && keycode>=32 && keycode<127) game.type(char(keycode));
                return 0;
            case WM_KEYDOWN: key(UINT(keycode),data & (1L<<30)); return 0;
            case WM_KEYUP:
                if (keycode < held.size()) held[keycode] = false;
                return 0;
            case WM_SYSKEYDOWN:
                if (keycode != VK_RETURN) break;
                if (!(data & (1L<<30))) game.toggleFullscreen = true;
                return 0;
            case WM_LBUTTONDOWN:
                if (mapPoint(world::Pointer::Down,data)) SetCapture(handle);
                else point(data,true);
                return 0;
            case WM_MOUSEMOVE:
                if (!(keycode&MK_LBUTTON) || !mapPoint(world::Pointer::Drag,data)) point(data,false);
                return 0;
            case WM_LBUTTONUP:
                mapPoint(world::Pointer::Up,data);
                if (GetCapture()==handle) ReleaseCapture();
                return 0;
            case WM_MOUSEWHEEL:
                mapPoint(GET_WHEEL_DELTA_WPARAM(keycode)>0 ? world::Pointer::In : world::Pointer::Out,data,true);
                return 0;
            case WM_RBUTTONDOWN: game.key(Key::Back); return 0;
        }
        return DefWindowProcW(handle,msg,keycode,data);
    }

    static LRESULT CALLBACK dispatch(HWND hwnd, UINT msg, WPARAM keycode, LPARAM data)
    {
        auto self = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
        if (msg == WM_NCCREATE)
        {
            self = static_cast<Window*>(reinterpret_cast<CREATESTRUCTW*>(data)->lpCreateParams);
            self->handle = hwnd;
            SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(hwnd,msg,keycode,data);
        try { return self->message(msg,keycode,data); }
        catch (const std::exception&)
        {
            // Do not unwind through USER32. Surface the exception in the game loop.
            self->error = std::current_exception();
            return 0;
        }
    }

    dg::Controls controls(int i, const XINPUT_GAMEPAD& pad)
    {
        const WORD now = pad.wButtons;
        const WORD pressed = now & ~buttons[i];
        buttons[i] = now;
        if (!i || game.split())
        {
            if (pressed & XINPUT_GAMEPAD_DPAD_UP) game.key(Key::Up);
            if (pressed & XINPUT_GAMEPAD_DPAD_DOWN) game.key(Key::Down);
            if (pressed & XINPUT_GAMEPAD_DPAD_LEFT) game.key(Key::Left);
            if (pressed & XINPUT_GAMEPAD_DPAD_RIGHT) game.key(Key::Right);
            if (pressed & XINPUT_GAMEPAD_A) game.key(Key::Enter);
            if (pressed & XINPUT_GAMEPAD_B)
                game.key(game.page == Page::Race ? (i ? Key::Recover2 : Key::Recover) : Key::Back);
            if (pressed & XINPUT_GAMEPAD_Y) game.key(i ? Key::Camera2 : Key::Camera);
            if (pressed & XINPUT_GAMEPAD_START) game.key(Key::Pause);
        }
        const bool arrows = i || !game.split();
        const bool left = (!i && held['A']) || (arrows && held[VK_LEFT]);
        const bool right = (!i && held['D']) || (arrows && held[VK_RIGHT]);
        const bool gas = (!i && held['W']) || (arrows && held[VK_UP]);
        const bool brake = (!i && held['S']) || (arrows && held[VK_DOWN]);
        dg::Controls input;
        input.steering = int(right)-int(left);
        double stick = std::max(-1.0,pad.sThumbLX/32767.0);
        if (!left && !right && std::abs(stick) > 0.14)
            input.steering = std::copysign((std::abs(stick)-0.14)/0.86,stick);
        double stop = brake ? 1 : pad.bLeftTrigger/255.0;
        input.throttle = stop > 0.08 ? -stop : gas ? 1 : pad.bRightTrigger/255.0;
        input.drift = held[i ? VK_OEM_COMMA : VK_SPACE] || (now & XINPUT_GAMEPAD_A);
        input.boost = held[i ? VK_OEM_PERIOD : VK_SHIFT] || (now & XINPUT_GAMEPAD_X);
        return input;
    }

    Inputs poll()
    {
        if (!active) return {};
        XINPUT_GAMEPAD pads[2]{};
        const auto now = GetTickCount64();
        int count = 0;
        for (DWORD i = 0; i < XUSER_MAX_COUNT && count < 2; ++i)
        {
            if (now < probe[i]) continue;
            XINPUT_STATE state{};
            if (XInputGetState(i,&state) == ERROR_SUCCESS) pads[count++] = state.Gamepad;
            else probe[i] = now+1200;
        }
        return {controls(0,pads[0]),controls(1,pads[1])};
    }

public:
    Window(Renderer& gpu, fs::path profile) : game(std::move(profile)), renderer(gpu)
    {
        WNDCLASSW cls{};
        cls.lpfnWndProc = dispatch;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hIcon = LoadIconW(cls.hInstance,MAKEINTRESOURCEW(101));
        cls.hCursor = LoadCursorW(nullptr,IDC_ARROW);
        cls.lpszClassName = L"DriftglassGP";
        require(cls.hIcon && RegisterClassW(&cls),"Cannot register the game window");
        RECT screen{};
        require(SystemParametersInfoW(SPI_GETWORKAREA,0,&screen,0),"Cannot determine the work area");
        const int w = std::min({1520,int((screen.right-screen.left)*0.92),int((screen.bottom-screen.top)*1.51)});
        RECT frame{0,0,w,w*9/16};
        require(AdjustWindowRectEx(&frame,windowed,FALSE,0),"Cannot calculate the window frame");
        const int width = frame.right-frame.left, height = frame.bottom-frame.top;
        auto hwnd = CreateWindowExW(0,cls.lpszClassName,title,windowed,(screen.left+screen.right-width)/2,
                                    (screen.top+screen.bottom-height)/2,width,height,nullptr,nullptr,cls.hInstance,this);
        require(hwnd != nullptr,"Cannot create the game window");
    }

    ~Window() { if (handle) DestroyWindow(handle); }

    void play()
    {
        std::unique_ptr<Audio> audio;
        try { audio = std::make_unique<Audio>(); }
        catch (const std::runtime_error& ex) { game.notify(ex.what()); }
        ShowWindow(handle,SW_SHOWNORMAL);
        auto last = Clock::now();
        while (!game.quit)
        {
            MSG msg{};
            while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE))
            {
                if (msg.message == WM_QUIT) return;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (error) std::rethrow_exception(error);
            if (game.toggleFullscreen) fullscreen();
            const auto now = Clock::now();
            game.advance(std::chrono::duration<double>(now-last).count(),poll());
            last = now;
            if (audio)
            {
                try { audio->update(game,active); }
                catch (const std::runtime_error& ex) { game.notify(ex.what()); audio.reset(); }
            }
            if (IsIconic(handle) || renderer.present(game,handle) == DXGI_STATUS_OCCLUDED || !active)
                MsgWaitForMultipleObjects(0,nullptr,FALSE,30,QS_ALLINPUT);
        }
    }

    void test()
    {
        // Only dispatch to this invisible window; never inject global input.
        require(!IsWindowVisible(handle),"The diagnostic window must stay hidden");
        const auto initial = renderer.present(game,handle);
        auto press = [&](WPARAM vk) {
            SendMessageW(handle,WM_KEYDOWN,vk,0);
            SendMessageW(handle,WM_KEYUP,vk,0);
        };
        press(VK_DOWN);
        require(game.cursor == 1,"Win32 menu key failed");
        RECT area{};
        require(GetClientRect(handle,&area),"Cannot read the diagnostic window");
        const double scale = std::min(area.right/1440.,area.bottom/810.);
        auto click=[&](double x,double y) {
            auto data=MAKELPARAM(int(scale*x),int(area.bottom/2+scale*(y-405)));
            SendMessageW(handle,WM_LBUTTONDOWN,MK_LBUTTON,data);
            SendMessageW(handle,WM_LBUTTONUP,0,data);
        };
        click(166,212);
        require(game.page==Page::World,"Win32 World Drive menu click failed");
        auto start=Clock::now();
        while (game.world->job)
        {
            require(Clock::now()-start<std::chrono::seconds(60),"Win32 map did not load");
            Sleep(10);
            game.advance(dg::Step,{});
        }
        require(bool(game.world->route),"Win32 offline map missing");
        renderer.present(game,handle);
        click(185,274);
        require(game.searching() && game.world->matches.size()==8,"Win32 city picker missing");
        for (wchar_t ch:std::wstring(L"London")) SendMessageW(handle,WM_CHAR,ch,0);
        require(!game.world->matches.empty() && game.world->matches.front().region=="ENG, GB" &&
                !game.world->job,"Win32 city typing failed");
        press(VK_ESCAPE);
        press(VK_ESCAPE);
        renderer.present(game,handle);
        click(166,268);
        require(game.page == Page::Setup && game.mode == dg::Mode::Circuit,"Win32 mouse selection failed");
        press(VK_RETURN);
        press(VK_RETURN);
        SendMessageW(handle,WM_KEYDOWN,'W',0);
        for (int i = 0; i < 278; ++i) game.advance(dg::Step,{controls(0,{}),{}});
        SendMessageW(handle,WM_KEYUP,'W',0);
        require(game.race() && game.race()->cars[game.seat()].speed > 2 && controls(0,{}).throttle == 0,
                "Win32 throttle or key release failed");
        XINPUT_GAMEPAD pad{};
        pad.sThumbLX = -25000;
        pad.bRightTrigger = 213;
        pad.wButtons = XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y;
        const auto cmd = controls(0,pad);
        require(cmd.steering < -0.5 && cmd.throttle > 0.8 && cmd.boost && game.camera[0] == 1,
                "XInput control mapping failed");
        require(SetWindowPos(handle,nullptr,0,0,area.right+166,area.bottom+128,
                             SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE),"Win32 resize failed");
        const auto resized = renderer.present(game,handle);
        SendMessageW(handle,WM_KILLFOCUS,0,0);
        if (error) std::rethrow_exception(error);
        require(game.page == Page::Pause && !IsWindowVisible(handle),"Focus-loss pause or hidden window failed");
        printf("Win32 menu, mouse, driving, pad mapping, focus and resize passed; hidden DXGI Present: %ld, %ld\n",
               initial,resized);
    }
};

void diagnostics(const fs::path& root,bool live)
{
    auto frames = root / L"Frames", profile = root / L"Profile";
    require(fs::create_directories(root) && fs::create_directory(frames) && fs::create_directory(profile),
            "Select a new diagnostics directory");
    checkAudio();
    cpuChecks(profile,checkSong);
    worldCpuChecks();
    puts("DGP WINDOWS CPU CHECK PASSED: x64, 7 models, 3 circuits, 3 stereo soundtracks");
    Renderer renderer(true);
    renderedLap("WINDOWS WARP",[&](const Game& game,int w,int h,const char* file) {
        renderer.offscreen(game,w,h,file ? frames / file : fs::path{});
        if (game.page == Page::Home) require(renderer.hit(0.16f,0.263f).row == 0,"Menu hit test failed");
    },18);
    renderedDrives(frames,[&](const Game& game,int w,int h,const char* file) {
        // The original circuit check has already captured this same home page.
        renderer.offscreen(game,w,h,file && game.page!=Page::Home ? frames / file : fs::path{});
    },[&](float x,float y){return renderer.hit(x,y).row;},live);
    Window(renderer,{}).test();
    puts("DGP WINDOWS CHECK PASSED");
}
}
}

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int)
{
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(),&argc);
    if (!argv) return 2;
    const bool testing = argc > 1;
    const bool live=testing && !wcscmp(argv[1],L"--world-live");
    if (testing && (argc!=3 || (!live && wcscmp(argv[1],L"--check"))))
    {
        fprintf(stderr,"Use --check followed by a new diagnostics directory.\n");
        LocalFree(argv);
        return 2;
    }
    int status = 0;
    WSADATA sockets{};
    const bool network = WSAStartup(MAKEWORD(2,2),&sockets) == 0;
    const auto com = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    try
    {
        gp::check(com,"Cannot initialize Windows components");
        gp::require(network,"Cannot initialize Windows networking");
        if (testing) gp::diagnostics(argv[2],live);
        else
        {
            gp::Renderer renderer(false);
            gp::Window(renderer,gp::profilePath()).play();
        }
    }
    catch (const std::exception& error)
    {
        if (testing) fprintf(stderr,"Driftglass check failed: %s\n",error.what());
        else MessageBoxA(nullptr,error.what(),"Driftglass GP",MB_OK | MB_ICONERROR);
        status = 1;
    }
    if (SUCCEEDED(com)) CoUninitialize();
    if (network) WSACleanup();
    LocalFree(argv);
    return status;
}
