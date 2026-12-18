#pragma once

#include "CoreMinimal.h"
#include "DriftScene.h"
#include "Sim/Ghost.h"
#include "Sim/Lan.h"
#include "Sim/Replay.h"

class APlayerController;
class FSocket;

enum class EGridPage { Home, Setup, Garage, Settings, Guide, Lan, Joining, Lobby, Race, Pause, Results, Replay, Error };
enum class EGridAction
{
    Solo, Trial, Split, Lan, Garage, Settings, Guide, Exit,
    Start, Track, Laps, Difficulty, Weather, Car, Paint, Car2, Paint2, Name,
    Music, Effects, Automatic, View, Motion, Fullscreen, Resolution, Host, Join, IP, Launch,
    Leave, Resume, Restart, Rematch, Watch, Change, Menu, Back
};

struct FDriverPrefs
{
    dg::Driver Driver;
    dg::Driver Second{"Player 2",1,1};
    int32 Camera[2]{}, Music = 4, Effects = 7, Automatic = 0, Motion = 1, Resolution = 0;
    void Config(bool Write);
    void ApplyResolution(bool Split = false) const;
};

class FDriftSession
{
public:
    explicit FDriftSession(UWorld* InWorld) : World(InWorld) {}
    void Start();
    void Tick(float DeltaSeconds);
    void Shutdown();
    const dg::Race* Active() const;
    int32 Seat(int32 Index) const;
    FString Value(EGridAction Item) const;
    FVector2D Row(int32 Index) const;
    bool Split() const { return SecondPlayer != nullptr; }

    UWorld* World;
    EGridPage Page = EGridPage::Home;
    TArray<EGridAction> Rows;
    int32 Cursor = 0;
    FDriverPrefs Prefs;
    dg::Setup Options;
    dg::Mode Mode = dg::Mode::Circuit;
    dg::Track Preview{0};
    dg::Driver DisplayCar;
    double Records[dg::CourseCount]{};
    dg::Ghost Ghost;
    dg::Lan Net;
    dg::Replay Tape;
    std::vector<dg::Car> Playback;
    double Playhead = 0, PlaybackRate = 1, Seconds = 0, PageTime = 0;
    int32 Follow = 0;
    bool SkipIntro = false, ReplayPaused = false, Editing = false;
    FString Address, LocalIP, Buffer, Notice;
    double NoticeTime = 0;

private:
    FDriftScene Scene;
    FSocket* Socket = nullptr;
    APlayerController* SecondPlayer = nullptr;
    dg::Phase LastPhase = dg::Phase::Offline;
    std::optional<dg::Race> Local;
    std::vector<dg::Car> Showroom;
    double Accumulator = 0;
    FVector2D Mouse{-1,-1};
    bool Recover[2]{}, JoinAfterEdit = false, Diagnostic = false;
    int32 Cue = -1, PreviewWeather = -1;

    void Open(EGridPage Next, int32 Focus = 0);
    void PreviewCar();
    void Back();
    void Choose(int32 Direction = 0);
    void Select(int32 Index);
    void Notify(const FString& Text);
    void MenuInput(APlayerController& PC);
    void Type(APlayerController& PC);
    dg::Controls Drive(int32 Index, APlayerController& Keyboard);
    void LocalStart();
    void Grid(const dg::Race& Race);
    void Finish();
    void Render(float DeltaSeconds);
    void SaveGhost();
    void SoloView();
    void BeginLan(bool Host);
    void Disconnect();
    void Pump();
    void Flush();
    void Sync();
};
