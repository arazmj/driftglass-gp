#include "DriftGame.h"

#include "DriftSession.h"
#include "Camera/CameraComponent.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include <algorithm>

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, DriftglassGP, "DriftglassGP");

ADriftViewPawn::ADriftViewPawn()
{
    Lens = CreateDefaultSubobject<UCameraComponent>(TEXT("DriveCamera"));
    SetRootComponent(Lens);
    Lens->SetConstraintAspectRatio(false);
    Lens->bOverrideAspectRatioAxisConstraint = true;
    Lens->SetAspectRatioAxisConstraint(AspectRatio_MaintainXFOV);
    Lens->bUsePawnControlRotation = false;
    SetActorEnableCollision(false);
}

ADriftGameMode::ADriftGameMode()
{
    DefaultPawnClass = ADriftViewPawn::StaticClass();
    HUDClass = ADriftHUD::StaticClass();
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void ADriftGameMode::BeginPlay()
{
    Super::BeginPlay();
    Session = MakeShared<FDriftSession>(GetWorld());
    Session->Start();
}

void ADriftGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (Session) Session->Tick(DeltaSeconds);
}

void ADriftGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (Session) Session->Shutdown();
    Session.Reset();
    Super::EndPlay(EndPlayReason);
}

namespace
{
FString RecordPath(int32 Course)
{
    return FPaths::ProjectSavedDir() / FString::Printf(TEXT("Trial-%d.dgg"),Course);
}
}

void FDriverPrefs::Config(bool Write)
{
    const TCHAR* Key = TEXT("Driftglass.Driver");
    auto Option = [&](const TCHAR* Name, int32& Value, int32 Max) {
        if (Write) GConfig->SetInt(Key,Name,Value,GGameUserSettingsIni);
        else
        {
            GConfig->GetInt(Key,Name,Value,GGameUserSettingsIni);
            Value = FMath::Clamp(Value,0,Max);
        }
    };
    Option(TEXT("Camera"),Camera[0],2);
    Option(TEXT("Camera2"),Camera[1],2);
    Option(TEXT("Car"),Driver.model,2);
    Option(TEXT("Car2"),Second.model,2);
    Option(TEXT("Color"),Driver.paint,7);
    Option(TEXT("Color2"),Second.paint,7);
    Option(TEXT("Music"),Music,10);
    Option(TEXT("Effects"),Effects,10);
    Option(TEXT("AutoThrottle"),Automatic,1);
    Option(TEXT("Motion"),Motion,1);
    Option(TEXT("Resolution"),Resolution,2);
    if (Write)
    {
        GConfig->SetString(Key,TEXT("Callsign"),UTF8_TO_TCHAR(Driver.name.c_str()),GGameUserSettingsIni);
        GConfig->Flush(false,GGameUserSettingsIni);
    }
    else
    {
        FString Name;
        if (GConfig->GetString(Key,TEXT("Callsign"),Name,GGameUserSettingsIni))
        {
            Driver.name = TCHAR_TO_UTF8(*Name);
            if (!Driver.valid()) Driver.name = "Racer";
        }
    }
}

void FDriverPrefs::ApplyResolution(bool Split) const
{
    // Zero selects UE's display-size curve. The split budget applies to the
    // combined 3D views, never to the HUD or the explicit native option.
    constexpr float Scale[]{0,100,50};
    auto* Percentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
    auto* Budget = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage.MaxResolution"));
    if (ensure(Percentage)) Percentage->Set(Scale[Resolution],ECVF_SetByGameSetting);
    if (ensure(Budget)) Budget->Set(Split && Resolution == 0 ? 870.0f : 0.0f,ECVF_SetByGameSetting);
}

void FDriftSession::Start()
{
#if !UE_BUILD_SHIPPING
    Diagnostic = FParse::Param(FCommandLine::Get(),TEXT("DGPTestRace"));
#endif
    if (!Scene.Load(World,Notice))
    {
        UE_LOG(LogTemp,Error,TEXT("Driftglass: %s"),*Notice);
        Open(EGridPage::Error);
        if (Diagnostic) FPlatformMisc::RequestExitWithStatus(false,1,TEXT("Driftglass missing assets"));
        return;
    }
    if (Diagnostic)
    {
        Options.laps = 1;
        Prefs.Motion = 0;
        LocalStart();
        return;
    }
    Prefs.Config(false);
    Prefs.ApplyResolution();
    for (int32 I = 0; I < dg::CourseCount; ++I)
    {
        const FString Path = RecordPath(I);
        if (!FPaths::FileExists(Path)) continue;
        TArray<uint8> Bytes;
        dg::Ghost Saved;
        if (IFileManager::Get().FileSize(*Path) > 1000000 || !FFileHelper::LoadFileToArray(Bytes,*Path)
            || !Saved.load({Bytes.GetData(),static_cast<size_t>(Bytes.Num())},dg::Track(I)))
        {
            Notify(TEXT("A time-trial record is unreadable."));
            continue;
        }
        Records[I] = Saved.best;
    }
    Open(EGridPage::Home);
}

void FDriftSession::Shutdown()
{
    if (SecondPlayer) Prefs.ApplyResolution();
    Disconnect();
    Scene.Release();
}

void FDriftSession::Notify(const FString& Text)
{
    Notice = Text;
    NoticeTime = 4.5;
}

const dg::Race* FDriftSession::Active() const
{
    if (Net.race) return &*Net.race;
    return Local ? &*Local : nullptr;
}

int32 FDriftSession::Seat(int32 Index) const
{
    return Net.race ? Net.seat : Local->firstHuman + Index;
}

void FDriftSession::PreviewCar()
{
    const bool Second = Page == EGridPage::Setup && Mode == dg::Mode::Split &&
        (Rows[Cursor] == EGridAction::Car2 || Rows[Cursor] == EGridAction::Paint2);
    const auto& Selected = Second ? Prefs.Second : Prefs.Driver;
    if (!Showroom.empty() && Preview.id == Options.course && PreviewWeather == Options.weather &&
        Selected.paint == DisplayCar.paint && Selected.model == DisplayCar.model) return;
    if (Preview.id != Options.course) Preview = dg::Track(Options.course);
    PreviewWeather = Options.weather;
    Scene.SetTrack(Preview,Options.weather);
    DisplayCar = Selected;
    Showroom.assign(1,dg::Car{});
    Showroom[0].driver = Selected;
    Showroom[0].distance = -24;
    Showroom[0].offset = 0.35;
    Scene.SetCars(Showroom);
    Scene.Move(Showroom,Preview,0,0,false);
}

void FDriftSession::SoloView()
{
    if (!SecondPlayer) return;
    UGameplayStatics::RemovePlayer(SecondPlayer,true);
    SecondPlayer = nullptr;
    Prefs.ApplyResolution();
    Scene.SplitBudget(false);
}

void FDriftSession::LocalStart()
{
    std::vector<dg::Driver> Drivers{Prefs.Driver};
    if (Mode == dg::Mode::Split)
    {
        if (!SecondPlayer) SecondPlayer = UGameplayStatics::CreatePlayer(World,-1,true);
        if (!SecondPlayer)
        {
            Notify(TEXT("Could not open the second local viewport."));
            return;
        }
        Drivers.push_back(Prefs.Second);
    }
    Local.emplace(Options, Mode, Drivers);
    if (Prefs.Motion) Local->intro = dg::IntroDuration;
    Ghost = {};
    if (Mode == dg::Mode::Trial && Records[Options.course] > 0)
    {
        const FString Path = RecordPath(Options.course);
        TArray<uint8> Data;
        if (IFileManager::Get().FileSize(*Path) > 1000000 || !FFileHelper::LoadFileToArray(Data,*Path)
            || !Ghost.load({Data.GetData(),static_cast<size_t>(Data.Num())},Local->track))
            Notify(TEXT("Could not load the ghost replay."));
    }
    Grid(*Local);
}

void FDriftSession::Grid(const dg::Race& Race)
{
    Tape = {};
    Playback.clear();
    SkipIntro = !Prefs.Motion;
    Accumulator = 0;
    Recover[0] = Recover[1] = false;
    Cue = -1;
    Showroom.clear();
    Scene.SetTrack(Race.track, Race.setup.weather);
    if (Split())
    {
        Prefs.ApplyResolution(true);
        Scene.SplitBudget(true);
    }
    Scene.SetCars(Race.cars);
    Open(EGridPage::Race);
}

void FDriftSession::SaveGhost()
{
    const FString Path = RecordPath(Options.course);
    const FString Temp = Path + TEXT(".tmp");
    const auto Bytes = Ghost.encode();
    const TArrayView64<const uint8> View(Bytes.data(),static_cast<int64>(Bytes.size()));
    if (!FFileHelper::SaveArrayToFile(View,*Temp) || !IFileManager::Get().Move(*Path,*Temp,true))
    {
        Notify(TEXT("Could not save your time trial."));
        return;
    }
    Records[Options.course] = Ghost.best;
}

void FDriftSession::Finish()
{
    SoloView();
    Scene.Synth.beep(1046.5,5);
    Open(EGridPage::Results);
    if (Diagnostic)
    {
        const auto& Driver = Local->cars[Seat(0)];
        if (Driver.finish > 0 && Driver.lapsDone() == 1 && Tape.duration() > 10)
        {
            UE_LOG(LogTemp,Display,TEXT("DGP PACKAGED LAP PASSED: %.3f"),Driver.finish);
            FPlatformMisc::RequestExit(false,TEXT("Driftglass packaged lap"));
        }
        else FPlatformMisc::RequestExitWithStatus(false,1,TEXT("Driftglass incomplete lap"));
    }
}

void FDriftSession::Tick(float DeltaSeconds)
{
    auto* Player = World->GetFirstPlayerController();
    if (!Player) return;
    const double Dt = std::min(0.25,static_cast<double>(DeltaSeconds));
    Seconds += Dt;
    PageTime += Dt;
    NoticeTime -= Dt;
    Pump();
    if (!Diagnostic) MenuInput(*Player);
    if (Page == EGridPage::Error) return;
    Accumulator += Dt;
    while (Accumulator >= dg::Step)
    {
        Accumulator -= dg::Step;
        if (Socket)
        {
            Net.step(Page == EGridPage::Race ? Drive(0,*Player) : dg::Controls{0,-0.42});
            Flush();
            Sync();
            if (Net.phase == dg::Phase::Racing) Tape.record(*Net.race);
        }
        else if (Page == EGridPage::Race && Local)
        {
            for (int32 I = 0; I < (Split() ? 2 : 1); ++I)
            {
                auto& Car = Local->cars[Seat(I)];
                Car.input = Diagnostic ? Local->autopilot(Car) : Drive(I,*Player);
            }
            Local->step();
            Tape.record(*Local);
            if (Mode == dg::Mode::Trial && Ghost.update(*Local)) SaveGhost();
            if (Local->complete) Finish();
        }
    }
    if (Page == EGridPage::Replay)
    {
        if (!ReplayPaused) Playhead += Dt*PlaybackRate;
        if (Playhead >= Tape.duration()) Open(EGridPage::Results);
        else Tape.sample(Playhead,Playback);
    }
    Render(DeltaSeconds);
}

void FDriftSession::Render(float Dt)
{
    const auto* Race = Active();
    const bool Watching = Page == EGridPage::Replay;
    const bool Live = Page == EGridPage::Race || (Page == EGridPage::Pause && Socket);
    const bool Still = Page == EGridPage::Pause && !Socket;
    // Advance just the visuals between fixed ticks, using the same instant for cars and camera.
    const double Predict = Live ? (Socket && !Net.hosting ? std::min(0.115, Net.age()) : Accumulator) : 0.0;
    dg::Sound Mix;
    Mix.effects = Prefs.Effects/10.0;
    Mix.music = Prefs.Music/10.0;
    Mix.menu = !Race || Page == EGridPage::Results;
    Mix.rain = Options.weather == 1;
    if (Race)
    {
        const auto& Cars = Watching ? Playback : Race->cars;
        const auto& Primary = Cars[Watching ? Follow : Seat(0)];
        const float Animation = Still || Page == EGridPage::Results || (Watching && ReplayPaused)
            ? 0.0f : Dt*(Watching ? static_cast<float>(PlaybackRate) : 1.0f);
        Scene.Move(Cars,Race->track,Animation,Predict,Prefs.Motion != 0);
        if (Mode == dg::Mode::Trial && Ghost.best > 0)
        {
            const double Time = Race->clock + Predict - Primary.lapStart;
            const auto P = Ghost.sample(Time);
            const bool Show = !Watching && Time > 0 && Time < Ghost.best &&
                              std::abs(P.distance - Race->track.wrap(Primary.distance)) > 3.0;
            Scene.Ghost(Race->track,Ghost.model,P.distance,P.lane,P.yaw,Show);
        }
        Mix.driving = Live || (Watching && !ReplayPaused);
        for (int32 I = 0; I < (Split() ? 2 : 1); ++I)
        {
            const auto& State = Cars[Watching ? Follow : Seat(I)];
            Mix.speed = std::max(Mix.speed,State.speed);
            Mix.boost |= State.boosting;
            Mix.sliding |= State.drift > 0;
        }
        const int32 Count = Race->clock >= 2.5 ? 4 : FMath::Clamp(FMath::CeilToInt32(-Race->clock),0,4);
        if (Cue != Count)
        {
            Scene.StartLights(Count);
            if (Live && Count < 4) Scene.Synth.beep(Count ? 440.0 : 880.0,8);
            Cue = Count;
        }
    }
    Scene.Sound(Mix,Mix.menu ? -1 : Options.course,Still || (Watching && ReplayPaused));
    for (int32 I = 0; I < (Split() ? 2 : 1); ++I)
    {
        auto* PC = I == 0 ? World->GetFirstPlayerController() : SecondPlayer;
        auto* Pawn = PC ? Cast<ADriftViewPawn>(PC->GetPawn()) : nullptr;
        if (!Pawn) continue;
        dg::View View;
        int32 ChaseSlot = -1;
        if (!Race)
        {
            const auto F = dg::carFrame(Preview,-24,0.35,0);
            View = dg::showroom(F, Prefs.Motion ? Seconds : 0,Page == EGridPage::Garage);
        }
        else if (Watching) View = dg::broadcast(Race->track,Playback[Follow],Playhead);
        else
        {
            dg::Car Car = Race->cars[Seat(I)];
            Car.distance += Predict*Car.speed*std::cos(Car.angle);
            Car.offset += Predict*Car.speed*std::sin(Car.angle);
            if (Race->intro > 0 && !SkipIntro)
                View = dg::introduction(Race->track,Car,dg::IntroDuration-Race->intro,Split());
            else
            {
                View = dg::camera(Race->track,Car,Prefs.Camera[I],Split(),Prefs.Motion != 0);
                if (Prefs.Camera[I] == 0) ChaseSlot = Seat(I);
            }
        }
        Scene.Camera(*Pawn,View,Split(),Prefs.Motion != 0,PageTime < 0.06 || Watching ? 0.0f : Dt,ChaseSlot);
    }
}
