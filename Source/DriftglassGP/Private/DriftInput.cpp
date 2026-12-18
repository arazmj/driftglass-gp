#include "DriftSession.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Interfaces/IPv4/IPv4Address.h"
#include "Kismet/KismetSystemLibrary.h"
#include <algorithm>

namespace
{
using PageId = EGridPage;
using Action = EGridAction;
int32 Cycle(int32 Current, int32 Count, int32 Step) { return (Current + Count + Step) % Count; }

bool Full()
{
    return GEngine->GetGameUserSettings()->GetFullscreenMode() != EWindowMode::Windowed;
}
}

void FDriftSession::Open(EGridPage Next, int32 Focus)
{
    Page = Next;
    PageTime = 0;
    Editing = false;
    Rows.Reset();
    const bool IsMenu = Page != PageId::Race && Page != PageId::Replay;
    if (auto* PC = World->GetFirstPlayerController())
    {
        PC->SetShowMouseCursor(IsMenu);
        if (IsMenu)
        {
            FInputModeGameAndUI Input;
            Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
            Input.SetHideCursorDuringCapture(false);
            PC->SetInputMode(Input);
        }
        else PC->SetInputMode(FInputModeGameOnly());
    }
    switch (Next)
    {
        case PageId::Home:
            Rows = {Action::Solo,Action::Trial,Action::Split,Action::Lan,Action::Garage,Action::Settings,Action::Guide,Action::Exit};
            break;
        case PageId::Setup:
            Rows = {Action::Start,Action::Track,Action::Laps,Action::Weather};
            if (Mode != dg::Mode::Trial) Rows.Add(Action::Difficulty);
            if (Mode == dg::Mode::Split) { Rows.Add(Action::Car2); Rows.Add(Action::Paint2); }
            Rows.Add(Action::Back);
            break;
        case PageId::Garage: Rows = {Action::Car,Action::Paint,Action::Name,Action::Back}; break;
        case PageId::Settings:
            Rows = {Action::Music,Action::Effects,Action::Automatic,Action::View,Action::Motion,
                    Action::Fullscreen,Action::Resolution,Action::Back};
            break;
        case PageId::Guide: Rows.Add(Action::Back); break;
        case PageId::Lan: Rows = {Action::Host,Action::Join,Action::IP,Action::Name,Action::Back}; break;
        case PageId::Joining: Rows.Add(Action::Leave); break;
        case PageId::Lobby:
            if (Net.hosting) Rows = {Action::Launch,Action::Track,Action::Laps,Action::Weather};
            Rows.Add(Action::Leave);
            break;
        case PageId::Pause:
            Rows.Add(Action::Resume);
            if (!Socket) Rows.Add(Action::Restart);
            Rows.Add(Socket ? Action::Leave : Action::Menu);
            break;
        case PageId::Results:
            if (Tape.duration() > 0) Rows.Add(Action::Watch);
            if (Net.hosting) Rows.Add(Action::Rematch);
            if (!Socket) { Rows.Add(Action::Restart); Rows.Add(Action::Change); }
            Rows.Add(Socket ? Action::Leave : Action::Menu);
            break;
        case PageId::Error: Rows.Add(Action::Exit); break;
        case PageId::Race:
        case PageId::Replay: break;
    }
    Cursor = FMath::Clamp(Focus,0,FMath::Max(0,Rows.Num()-1));
    if (IsMenu && Page != PageId::Error && Page != PageId::Pause && Page != PageId::Results)
    {
        SoloView();
        Local.reset();
        Tape = {};
        Playback.clear();
        PreviewCar();
    }
}

FString FDriftSession::Value(EGridAction Item) const
{
    constexpr const TCHAR* Cameras[] = {TEXT("Chase"),TEXT("High"),TEXT("Bonnet")};
    constexpr const TCHAR* Quality[] = {TEXT("Auto"),TEXT("Native 100%"),TEXT("Fast 50%")};
    switch (Item)
    {
        case Action::Track: return UTF8_TO_TCHAR(dg::CourseNames[Options.course]);
        case Action::Weather: return UTF8_TO_TCHAR(dg::WeatherNames[Options.weather]);
        case Action::Difficulty: return UTF8_TO_TCHAR(dg::Levels[Options.level]);
        case Action::Laps: return FString::FromInt(Options.laps);
        case Action::Music: return FString::Printf(TEXT("%d%%"),Prefs.Music*10);
        case Action::Effects: return FString::Printf(TEXT("%d%%"),Prefs.Effects*10);
        case Action::View: return Cameras[Prefs.Camera[0]];
        case Action::Automatic: return Prefs.Automatic ? TEXT("On") : TEXT("Off");
        case Action::Motion: return Prefs.Motion ? TEXT("Full") : TEXT("Reduced");
        case Action::Fullscreen: return Full() ? TEXT("On") : TEXT("Off");
        case Action::Resolution: return Quality[Prefs.Resolution];
        case Action::Car: return UTF8_TO_TCHAR(dg::ModelNames[Prefs.Driver.model]);
        case Action::Paint: return UTF8_TO_TCHAR(dg::PaintNames[Prefs.Driver.paint]);
        case Action::Car2: return UTF8_TO_TCHAR(dg::ModelNames[Prefs.Second.model]);
        case Action::Paint2: return UTF8_TO_TCHAR(dg::PaintNames[Prefs.Second.paint]);
        case Action::Name: return Editing ? Buffer+TEXT("|") : FString(UTF8_TO_TCHAR(Prefs.Driver.name.c_str()));
        case Action::IP: return Editing ? Buffer+TEXT("|") : Address.IsEmpty() ? FString(TEXT("Set IPv4")) : Address;
        default: return {};
    }
}

void FDriftSession::Select(int32 Index)
{
    if (!Rows.IsValidIndex(Index) || Cursor == Index) return;
    Cursor = Index;
    Scene.Synth.beep(600 + Index*33,49);
    if (Page == PageId::Setup && Mode == dg::Mode::Split) PreviewCar();
}

void FDriftSession::Choose(int32 Direction)
{
    if (Rows.IsEmpty() || (Page == PageId::Results && PageTime < 0.48)) return;
    const auto Item = Rows[Cursor];
    if (Direction && (Value(Item).IsEmpty() || Item == Action::Name || Item == Action::IP)) return;
    const int32 Step = Direction ? Direction : 1;
    Scene.Synth.beep(1046,33);
    NoticeTime = 0;
    switch (Item)
    {
        case Action::Solo: Mode = dg::Mode::Circuit; Open(PageId::Setup); return;
        case Action::Trial: Mode = dg::Mode::Trial; Open(PageId::Setup); return;
        case Action::Split: Mode = dg::Mode::Split; Open(PageId::Setup); return;
        case Action::Lan: Mode = dg::Mode::Lan; Open(PageId::Lan); return;
        case Action::Garage: Open(PageId::Garage); return;
        case Action::Settings: Open(PageId::Settings); return;
        case Action::Guide: Open(PageId::Guide); return;
        case Action::Back: Back(); return;
        case Action::Exit: UKismetSystemLibrary::QuitGame(World,nullptr,EQuitPreference::Quit,false); return;
        case Action::Menu: Open(PageId::Home,static_cast<int32>(Mode)); return;
        case Action::Change: Open(PageId::Setup,1); return;
        case Action::Resume: Open(PageId::Race); return;
        case Action::Start:
        case Action::Restart: LocalStart(); return;
        case Action::Watch:
            Follow = Seat(0);
            Playhead = 0;
            ReplayPaused = false;
            PlaybackRate = 1.0;
            Tape.sample(0,Playback);
            Open(PageId::Replay);
            return;
        case Action::Track: Options.course = Cycle(Options.course,dg::CourseCount,Step); break;
        case Action::Weather: Options.weather = Cycle(Options.weather,3,Step); break;
        case Action::Laps: Options.laps = Cycle((Options.laps-1)/2,3,Step)*2 + 1; break;
        case Action::Difficulty: Options.level = Cycle(Options.level,3,Step); return;
        case Action::Car: Prefs.Driver.model = Cycle(Prefs.Driver.model,dg::Models,Step); break;
        case Action::Paint: Prefs.Driver.paint = Cycle(Prefs.Driver.paint,dg::MaxDrivers,Step); break;
        case Action::Car2: Prefs.Second.model = Cycle(Prefs.Second.model,dg::Models,Step); break;
        case Action::Paint2: Prefs.Second.paint = Cycle(Prefs.Second.paint,dg::MaxDrivers,Step); break;
        case Action::Name:
        case Action::IP:
            Buffer = Item == Action::IP ? Address : FString(UTF8_TO_TCHAR(Prefs.Driver.name.c_str()));
            JoinAfterEdit = false;
            Editing = true;
            return;
        case Action::Music: Prefs.Music = FMath::Clamp(Prefs.Music+Step,0,10); break;
        case Action::Effects: Prefs.Effects = FMath::Clamp(Prefs.Effects+Step,0,10); break;
        case Action::Automatic: Prefs.Automatic = !Prefs.Automatic; break;
        case Action::View: Prefs.Camera[0] = Cycle(Prefs.Camera[0],3,Step); break;
        case Action::Motion: Prefs.Motion = !Prefs.Motion; break;
        case Action::Resolution:
            Prefs.Resolution = Cycle(Prefs.Resolution,3,Step);
            Prefs.ApplyResolution();
            break;
        case Action::Fullscreen:
            GEngine->GetGameUserSettings()->SetFullscreenMode(Full() ? EWindowMode::Windowed : EWindowMode::WindowedFullscreen);
            GEngine->GetGameUserSettings()->ApplyResolutionSettings(false);
            GEngine->GetGameUserSettings()->SaveSettings();
            return;
        case Action::Host: BeginLan(true); return;
        case Action::Join: BeginLan(false); return;
        case Action::Launch:
            if (!Net.start()) Notify(TEXT("Wait for at least one friend to join."));
            Sync();
            return;
        case Action::Leave: Disconnect(); Open(PageId::Lan); return;
        case Action::Rematch: Net.lobby(); Sync(); return;
    }
    if (Net.hosting) Net.setup = Options;
    if (Page != PageId::Settings) PreviewCar();
    Prefs.Config(true);
}

void FDriftSession::Back()
{
    switch (Page)
    {
        case PageId::Race: Open(PageId::Pause); break;
        case PageId::Pause: Open(PageId::Race); break;
        case PageId::Replay: Open(PageId::Results); break;
        case PageId::Home: Select(Rows.Num()-1); break;
        case PageId::Error: Choose(); break;
        default:
            if (Socket) { Disconnect(); Open(PageId::Lan,1); }
            else Open(PageId::Home,static_cast<int32>(Mode));
            break;
    }
}

void FDriftSession::Type(APlayerController& PC)
{
    const bool Ip = Rows[Cursor] == Action::IP;
    auto Pressed = [&](const FKey& Key) { return PC.WasInputKeyJustPressed(Key); };
    if (Pressed(EKeys::Escape) || Pressed(EKeys::Gamepad_FaceButton_Right)) { Editing = false; return; }
    if (Pressed(EKeys::BackSpace) && !Buffer.IsEmpty()) Buffer.LeftChopInline(1);
    if (Pressed(EKeys::Enter) || Pressed(EKeys::Gamepad_FaceButton_Bottom))
    {
        Buffer.TrimStartAndEndInline();
        FIPv4Address Parsed;
        if (Ip && (!FIPv4Address::Parse(Buffer,Parsed) || Parsed.Value == 0))
        {
            Notify(TEXT("Enter an IPv4 address such as 192.168.1.42."));
            return;
        }
        if (Buffer.IsEmpty()) { Notify(TEXT("Enter your callsign.")); return; }
        Editing = false;
        NoticeTime = 0;
        if (Ip)
        {
            Address = Buffer;
            Select(Rows.Find(Action::Join));
            if (JoinAfterEdit) BeginLan(false);
        }
        else { Prefs.Driver.name = TCHAR_TO_UTF8(*Buffer); Prefs.Config(true); }
        return;
    }
    const FKey Digits[]{EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,
                        EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight,EKeys::Nine};
    const FKey Pad[]{EKeys::NumPadZero,EKeys::NumPadOne,EKeys::NumPadTwo,EKeys::NumPadThree,EKeys::NumPadFour,
                     EKeys::NumPadFive,EKeys::NumPadSix,EKeys::NumPadSeven,EKeys::NumPadEight,EKeys::NumPadNine};
    for (int32 I = 0; I < 10; ++I)
        if (Pressed(Digits[I]) || Pressed(Pad[I])) Buffer.AppendChar(static_cast<TCHAR>('0'+I));
    if (Pressed(EKeys::Period) || Pressed(EKeys::Decimal)) Buffer.AppendChar('.');
    if (!Ip)
    {
        for (TCHAR C = 'A'; C <= 'Z'; ++C)
            if (Pressed(FKey(FName(*FString::Chr(C))))) Buffer.AppendChar(C);
        if (Pressed(EKeys::SpaceBar)) Buffer.AppendChar(' ');
    }
    Buffer.LeftInline(Ip ? 15 : 12);
}

FVector2D FDriftSession::Row(int32 I) const
{
    switch (Page)
    {
        case PageId::Results: return {955,366.0 + I*66};
        case PageId::Guide: return {846,632};
        case PageId::Error: return {484,454};
        case PageId::Pause: return {118,340.0 + I*70};
        default: return {65,192.0 + I*63};
    }
}

void FDriftSession::MenuInput(APlayerController& PC)
{
    auto Pressed = [&](const FKey& Key) { return PC.WasInputKeyJustPressed(Key); };
    if (Editing) { Type(PC); return; }
    const bool Accept = Pressed(EKeys::Enter) || Pressed(EKeys::SpaceBar) || Pressed(EKeys::Gamepad_FaceButton_Bottom);
    const bool Left = Pressed(EKeys::Left) || Pressed(EKeys::Gamepad_DPad_Left);
    const bool Right = Pressed(EKeys::Right) || Pressed(EKeys::Gamepad_DPad_Right);
    const bool Up = Pressed(EKeys::Up) || Pressed(EKeys::Gamepad_DPad_Up);
    const bool Down = Pressed(EKeys::Down) || Pressed(EKeys::Gamepad_DPad_Down);
    if (Pressed(EKeys::Escape) || (Page != PageId::Race && Pressed(EKeys::Gamepad_FaceButton_Right)) ||
        ((Page == PageId::Race || Page == PageId::Pause) && (Pressed(EKeys::P) || Pressed(EKeys::Gamepad_Special_Right))))
    {
        Back();
        return;
    }
    if (Page == PageId::Replay)
    {
        if (Accept) ReplayPaused = !ReplayPaused;
        if (Left || Right) Playhead = std::clamp(Playhead + (Left ? -5.0 : 5.0),0.0,Tape.duration());
        if (Up || Down) Follow = Cycle(Follow,static_cast<int32>(Playback.size()),Up ? 1 : -1);
        if (Pressed(EKeys::C) || Pressed(EKeys::Gamepad_FaceButton_Top)) PlaybackRate = PlaybackRate == 1 ? 0.5 : 1;
        return;
    }
    if (Page == PageId::Race)
    {
        if (Active()->intro > 0 && Accept)
        {
            SkipIntro = true;
            if (Local) Local->intro = 0;
            if (Net.hosting) Net.race->intro = 0;
        }
        for (int32 I = 0; I < (Split() ? 2 : 1); ++I)
        {
            auto* Pad = I ? SecondPlayer : &PC;
            if (Pressed(I ? EKeys::M : EKeys::C) || Pad->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Top))
            {
                Prefs.Camera[I] = (Prefs.Camera[I]+1)%3;
                Prefs.Config(true);
            }
            if (Pressed(I ? EKeys::Slash : EKeys::R) || Pad->WasInputKeyJustPressed(EKeys::Gamepad_FaceButton_Right))
                Recover[I] = true;
        }
        return;
    }
    if (Rows.IsEmpty()) return;
    if (Accept) { Choose(); return; }
    if (Up || Down || Pressed(EKeys::W) || Pressed(EKeys::S))
        Select(Cycle(Cursor,Rows.Num(),Up || Pressed(EKeys::W) ? -1 : 1));
    if (Left || Right) { Choose(Left ? -1 : 1); return; }
    if (Pressed(EKeys::RightMouseButton)) { Back(); return; }
    FVector2D Pos;
    if (!PC.GetMousePosition(Pos.X,Pos.Y)) return;
    const bool Click = Pressed(EKeys::LeftMouseButton);
    if (Pos.Equals(Mouse) && !Click) return;
    Mouse = Pos;
    int32 X = 0, Y = 0;
    PC.GetViewportSize(X,Y);
    if (X == 0 || Y == 0) return;
    if (Split() && Pos.X > X*0.5) Pos.X -= X*0.5;
    Pos.X *= 1440.0/X;
    Pos.Y *= 810.0/Y;
    for (int32 I = 0; I < Rows.Num(); ++I)
    {
        const FVector2D Delta = Pos - Row(I);
        if (Delta.X < 0 || Delta.X >= (Page == PageId::Results ? 400 : 531) || Delta.Y < 0 || Delta.Y >= 54) continue;
        Select(I);
        if (Click) Choose(Delta.X > 200 && Delta.X < 295 && !Value(Rows[I]).IsEmpty()
                          && Rows[I] != Action::Name && Rows[I] != Action::IP ? -1 : 0);
        break;
    }
}

dg::Controls FDriftSession::Drive(int32 Index, APlayerController& Keyboard)
{
    auto Held = [&](const FKey& Key) { return Keyboard.IsInputKeyDown(Key); };
    const bool First = Index == 0, Arrows = !First || !Split();
    auto* Pad = First ? &Keyboard : SecondPlayer;
    const bool Left = (First && Held(EKeys::A)) || (Arrows && Held(EKeys::Left));
    const bool Right = (First && Held(EKeys::D)) || (Arrows && Held(EKeys::Right));
    const bool Forward = (First && Held(EKeys::W)) || (Arrows && Held(EKeys::Up));
    const bool Brake = (First && Held(EKeys::S)) || (Arrows && Held(EKeys::Down));
    const double Stick = std::clamp<double>(Pad->GetInputAnalogKeyState(EKeys::Gamepad_LeftX),-1,1);
    const double Gas = Forward || Prefs.Automatic ? 1 : Pad->GetInputAnalogKeyState(EKeys::Gamepad_RightTriggerAxis);
    const double Stop = Brake ? 1 : Pad->GetInputAnalogKeyState(EKeys::Gamepad_LeftTriggerAxis);
    dg::Controls Cmd;
    Cmd.steering = static_cast<int>(Right) - static_cast<int>(Left);
    if (!Left && !Right && std::abs(Stick) > 0.14) Cmd.steering = std::copysign((std::abs(Stick)-0.14)/0.86,Stick);
    Cmd.throttle = std::clamp(Stop > 0.08 ? -Stop : Gas,-1.0,1.0);
    Cmd.drift = Held(First ? EKeys::SpaceBar : EKeys::Comma) || Pad->IsInputKeyDown(EKeys::Gamepad_FaceButton_Bottom);
    Cmd.boost = (First ? Held(EKeys::LeftShift) || Held(EKeys::RightShift) : Held(EKeys::Period))
        || Pad->IsInputKeyDown(EKeys::Gamepad_FaceButton_Left);
    Cmd.recover = Recover[Index];
    Recover[Index] = false;
    return Cmd;
}
