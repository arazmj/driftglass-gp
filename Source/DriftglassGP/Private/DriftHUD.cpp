#include "DriftGame.h"

#include "DriftSession.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "EngineFontServices.h"
#include "Fonts/FontMeasure.h"
#include "Fonts/SlateFontInfo.h"
#include "GameFramework/PlayerController.h"
#include "GlobalRenderResources.h"
#include "Kismet/GameplayStatics.h"
#include <algorithm>

namespace
{
using Panel = EGridPage;
using Button = EGridAction;
constexpr dg::RGB Dark = 0x080e24, Card = 0x111d39, Muted = 0xa9bed6, Signal = 0xff764f;
constexpr dg::RGB Ice = 0xf6fbff, Green = 0xddff50, Teal = 0x51f8dc;

FLinearColor Color(dg::RGB C, float Alpha = 1)
{
    auto Result = FLinearColor::FromSRGBColor(FColor(static_cast<uint8>(C>>16),static_cast<uint8>(C>>8),
                                                     static_cast<uint8>(C),255));
    Result.A = Alpha;
    return Result;
}

FString Timecode(double T)
{
    if (T < 0) return TEXT("--:--.---");
    const int32 Ms = FMath::RoundToInt32(T*1000);
    return FString::Printf(TEXT("%d:%02d.%03d"),Ms/60000,(Ms/1000)%60,Ms%1000);
}

FString Text8(const char* Value) { return FString(UTF8_TO_TCHAR(Value)); }
FString Upper(const char* Value) { return Text8(Value).ToUpper(); }

const TCHAR* Caption(Button Item)
{
    constexpr const TCHAR* Labels[]{
        TEXT("Circuit race"),TEXT("Time trial"),TEXT("Split screen"),TEXT("LAN multiplayer"),
        TEXT("Garage"),TEXT("Settings"),TEXT("Controls"),TEXT("Quit game"),
        TEXT("Start race"),TEXT("Circuit"),TEXT("Laps"),TEXT("Rivals"),TEXT("Weather"),
        TEXT("Car"),TEXT("Paint"),TEXT("P2 car"),TEXT("P2 paint"),TEXT("Callsign"),
        TEXT("Music"),TEXT("Sound FX"),TEXT("Auto throttle"),TEXT("Camera"),TEXT("Motion FX"),TEXT("Fullscreen"),TEXT("3D resolution"),
        TEXT("Host a race"),TEXT("Join by IP"),TEXT("Host IP"),TEXT("Start race"),
        TEXT("Leave session"),TEXT("Resume"),TEXT("Race again"),TEXT("Back to lobby"),
        TEXT("Watch replay"),TEXT("Race setup"),TEXT("Main menu"),TEXT("Back")
    };
    static_assert(UE_ARRAY_COUNT(Labels) == static_cast<int32>(Button::Back)+1);
    return Labels[static_cast<int32>(Item)];
}

// Canvas coordinates are relative to the local player's viewport, including split screen.
struct FOverlay
{
    AHUD& Hud;
    UCanvas& Output;
    const FSlateFontMeasure& Metrics;
    FDriftSession& Game;
    float W, SX, SY;
    int32 Driver;

    void Rect(float X, float Y, float Width, float Height, dg::RGB Tint, float Alpha = 1)
    {
        Hud.DrawRect(Color(Tint,Alpha),X*SX,Y*SY,Width*SX,Height*SY);
    }
    void Line(float X1, float Y1, float X2, float Y2, dg::RGB Tint, float Thick, float Alpha = 1)
    {
        Hud.DrawLine(X1*SX,Y1*SY,X2*SX,Y2*SY,Color(Tint,Alpha),Thick*FMath::Min(SX,SY));
    }
    void Label(FStringView Text, float X, float Y, float Height, dg::RGB Tint = Ice, float Width = 0, bool Center = false)
    {
        // Request glyphs at the final viewport size. Canvas scaling would magnify
        // Unreal's small legacy glyph atlas, especially on the speedometer.
        static const FName Display(TEXT("Black"));
        static const FName Body(TEXT("Medium"));
        FSlateFontInfo Font(UEngine::GetLargeFont(),48.0f,Height >= 32 ? Display : Body);
        const float LineHeight = FMath::Max(1.0f,static_cast<float>(Metrics.GetMaxCharacterHeight(Font)));
        Font.Size = FMath::Max(1.0f,FMath::RoundToFloat(Font.Size*Height*FMath::Min(SX,SY)/LineHeight));
        if (Width > 0)
        {
            const float Pixels = Metrics.Measure(Text,Font).X;
            if (Pixels > Width*SX)
                Font.Size = FMath::Max(1.0f,FMath::FloorToFloat(Font.Size*Width*SX/Pixels));
        }
        const FVector2D Position(FMath::RoundToFloat(X*SX),FMath::RoundToFloat(Y*SY));
        FCanvasTextStringViewItem Item(Position,Text,Font,Color(Tint));
        Item.bCentreX = Center;
        Item.bCentreY = true;
        Output.DrawItem(Item);
    }
    void Tag(float X, float Y, float Width, const FString& Title, dg::RGB Tint = Green)
    {
        Rect(X,Y,Width,42,Dark,0.89f);
        Rect(X,Y,5,42,Tint);
        Label(Title,X+Width*0.5f,Y+21,22,Tint,Width-24,true);
    }
    void Slashes(float X, float Y, dg::RGB Tint)
    {
        for (int32 I = 0; I < 3; ++I) Line(X+I*12,Y+20,X+7+I*12,Y,Tint,6);
    }
    void Map(const dg::Track& Track, float X, float Y, float Diameter, const dg::Race* Race)
    {
        const auto Mid = (Track.high+Track.low)*0.5;
        const auto Span = Track.high-Track.low;
        const double Scale = Diameter / std::max(Span.x,Span.y);
        auto Project = [&](dg::Point P) {
            return FVector2f(static_cast<float>(X+(P.y-Mid.y)*Scale),static_cast<float>(Y-(P.x-Mid.x)*Scale));
        };
        auto Last = Project(Track.line[0]);
        for (std::size_t I = 8; I < Track.line.size()+8; I += 8)
        {
            const auto P = Project(Track.line[I%Track.line.size()]);
            Line(Last.X,Last.Y,P.X,P.Y,Muted,4);
            Last = P;
        }
        const auto Start = Project(Track.line[0]);
        Rect(Start.X-7,Start.Y-2,14,4,Ice);
        if (!Race) return;
        const auto Slot = Game.Seat(Driver);
        for (const auto& C : Race->cars)
        {
            if (C.slot == Slot || C.retired) continue;
            const auto P = Project(Track.frame(C.distance).center);
            Rect(P.X-4,P.Y-4,8,8,dg::Paints[C.driver.paint]);
        }
        const auto& Car = Race->cars[Slot];
        const auto P = Project(Track.frame(Car.distance).center);
        Rect(P.X-8,P.Y-8,16,16,Ice);
        Rect(P.X-5,P.Y-5,10,10,dg::Paints[Car.driver.paint]);
    }
    void Buttons()
    {
        for (int32 I = 0; I < Game.Rows.Num(); ++I)
        {
            const Button Key = Game.Rows[I];
            const bool Selected = Game.Cursor == I;
            const auto P = Game.Row(I);
            const float X = static_cast<float>(P.X), Y = static_cast<float>(P.Y);
            const float Width = Game.Page == Panel::Results ? 400 : 531;
            const auto FG = Selected ? Dark : Ice;
            Rect(X,Y,Width,54,Selected ? Green : Card,Selected ? 1.0f : 0.93f);
            if (Selected) Rect(X-10,Y,5,54,Green);
            const auto Value = Game.Value(Key);
            FString Title = FString(Caption(Key)).ToUpper();
            if (Game.Page == Panel::Pause && Key == Button::Restart) Title = TEXT("RESTART RACE");
            if (Game.Page == Panel::Joining) Title = TEXT("CANCEL");
            if (Game.Page == Panel::Home)
                Label(FString::Printf(TEXT("%02d"),I+1),X+24,Y+27,18,Selected ? Dark : Muted);
            Label(Title,X+(Game.Page == Panel::Home ? 78 : 25),Y+27,26,FG,Value.IsEmpty() ? Width-134 : 187);
            if (!Value.IsEmpty())
            {
                if (Key != Button::Name && Key != Button::IP)
                {
                    Label(TEXT("<"),X+242,Y+26,23,FG);
                    Label(TEXT(">"),X+490,Y+26,23,FG);
                }
                Label(Value,X+376,Y+26,23,Selected ? Dark : Teal,211,true);
            }
            else if (Selected) Label(TEXT(">>"),X+Width-55,Y+26,23,FG);
        }
    }
    void Menu()
    {
        if (Game.Page == Panel::Error)
        {
            Rect(0,0,W,810,Dark);
            Label(TEXT("UNABLE TO LOAD THE GRID"),720,300,42,Signal,1000,true);
            Label(Game.Notice,720,374,24,Ice,1250,true);
            Buttons();
            return;
        }
        const auto Page = Game.Page;
        if (Page == Panel::Guide) Guide();
        else if (Page == Panel::Results) Results();
        else if (Page == Panel::Pause)
        {
            Rect(0,0,W,810,Dark,0.78f);
            Label(Game.Net.phase == dg::Phase::Offline ? TEXT("PAUSED") : TEXT("RACE MENU"),118,197,61);
            Label(Game.Net.phase == dg::Phase::Offline ? TEXT("The clock is stopped.") : TEXT("Other drivers are still racing."),
                  120,264,24,Teal);
        }
        else
        {
            Rect(0,0,599,810,Dark,0.89f);
            for (int32 I=0; I<60; ++I) Rect(599+I*3,0,3,810,Dark,0.89f*(60-I)/60);
            Slashes(68,45,Green);
            Label(TEXT("DRIFTGLASS    /    GP"),123,55,22,Muted);
            FString Title;
            switch (Page)
            {
                case Panel::Home: Title = TEXT("DRIFTGLASS"); break;
                case Panel::Setup: Title = FString(Caption(static_cast<Button>(Game.Mode))).ToUpper(); break;
                case Panel::Garage: Title = TEXT("GARAGE"); break;
                case Panel::Settings: Title = TEXT("SETTINGS"); break;
                case Panel::Lan: Title = TEXT("LAN MULTIPLAYER"); break;
                case Panel::Joining: Title = TEXT("CONNECTING"); break;
                case Panel::Lobby: Title = TEXT("PADDOCK"); break;
                default: break;
            }
            Label(Title,62,125,70,Ice,Page == Panel::Home ? 420 : 536);
            if (Page == Panel::Home)
            {
                Label(TEXT("GP"),500,125,70,Green,104);
                Tag(1116,38,279,Upper(Game.Prefs.Driver.name.c_str()),dg::Paints[Game.Prefs.Driver.paint]);
                constexpr const TCHAR* Hints[]{
                    TEXT("Seven rivals. Three levels. Cross the line first."),
                    TEXT("Race your best lap on each circuit."),
                    TEXT("Two local drivers. Six computer rivals."),
                    TEXT("Host or join a private race for 2 to 8 drivers."),
                    TEXT("Tune your look, driving style and callsign."),
                    TEXT("Sound, auto throttle, camera and graphics."),
                    TEXT("Keyboard, gamepad and racing techniques."),
                    TEXT("Close Driftglass GP.")
                };
                Label(Hints[Game.Cursor],67,726,20,Muted,525);
            }
            if (Page == Panel::Settings && Game.Rows[Game.Cursor] == Button::Resolution)
            {
                constexpr const TCHAR* Hints[]{
                    TEXT("Adjusts detail to the size of your display."),
                    TEXT("Sharpest image. May reduce frame rate."),
                    TEXT("Faster rendering. Menus stay full resolution.")
                };
                Label(Hints[Game.Prefs.Resolution],67,726,20,Muted,525);
            }
            if (Page == Panel::Setup)
            {
                Rect(782,45,614,172,Dark,0.86f);
                Map(Game.Preview,885,130,134,nullptr);
                Label(Upper(dg::CourseNames[Game.Options.course]),1005,99,33,Ice,354);
                Label(FString::Printf(TEXT("%.2f KM    /    6 SECTORS"),Game.Preview.length/1000),1007,143,20,Teal);
                const auto Best = Game.Records[Game.Options.course];
                Label(TEXT("BEST LAP    ") + Timecode(Best > 0 ? Best : -1),1007,180,19,Muted);
                Label(TEXT("Hold a drift, then release for a burst of speed."),67,726,20,Muted,520);
            }
            if (Page == Panel::Garage)
            {
                for (int32 I=0; I<8; ++I)
                {
                    if (Game.Prefs.Driver.paint == I) Rect(63+I*65,486,61,49,Ice);
                    Rect(67+I*65,490,53,41,dg::Paints[I]);
                }
                Label(TEXT("TOP SPEED"),71,593,19,Muted);
                Label(FString::Printf(TEXT("%.0f KM/H"),3.6*dg::TopSpeed[Game.DisplayCar.model]),70,633,35);
                constexpr const TCHAR* Feel[]{TEXT("NEUTRAL"),TEXT("STABLE"),TEXT("NIMBLE")};
                Label(TEXT("HANDLING"),357,593,19,Muted);
                Label(Feel[Game.DisplayCar.model],356,633,35);
            }
            if (Page == Panel::Lan || Page == Panel::Joining || Page == Panel::Lobby) Lobby();
            else Tag(1071,683,302,Upper(dg::ModelNames[Game.DisplayCar.model])+TEXT("   /   ")+
                     Upper(dg::PaintNames[Game.DisplayCar.paint]),dg::Paints[Game.DisplayCar.paint]);
        }
        Buttons();
        Rect(0,756,W,54,Dark);
        const FString Keys = Game.Editing ? TEXT("ENTER   APPLY      /      ESC   CANCEL      /      BACKSPACE   EDIT") :
            Game.Split() ? TEXT("ARROWS   MOVE      ENTER   SELECT      ESC   BACK") :
            TEXT("ARROWS   NAVIGATE      /      ENTER   SELECT      /      ESC   BACK      /      F11   FULLSCREEN");
        Label(Keys,61,783,17,Teal,W-96);
    }
    void Lobby()
    {
        if (Game.Page == Panel::Joining)
        {
            Label(TEXT("Connecting to ") + Game.Address,68,336,25,Teal,475);
            return;
        }
        if (Game.Page == Panel::Lan)
        {
            Label(TEXT("DIRECT IPv4   /   2 TO 8 DRIVERS   /   UDP 28472"),67,562,21,Teal,515);
            Label(TEXT("Use the same build on a trusted local network."),67,613,21,Ice,503);
            Label(TEXT("Allow network access, then retry if prompted."),67,660,21,Muted,503);
            return;
        }
        Tag(64,507,533,Game.Net.hosting ? Game.LocalIP : Game.Address,Teal);
        Label(Game.Net.hosting ? TEXT("Share your IPv4 address with friends.") : TEXT("Waiting for the host to start."),67,595,22);
        Rect(709,94,641,594,Dark,0.91f);
        Label(TEXT("STARTING GRID"),746,141,32,Green);
        for (int32 I = 0; I < static_cast<int32>(Game.Net.roster.size()); ++I)
        {
            const auto& Player = Game.Net.roster[I];
            const float Y = 208 + I*53;
            Rect(739,Y-21,580,44,Card);
            Rect(756,Y-11,25,23,dg::Paints[Player.paint]);
            Label(Text8(Player.name.c_str()),807,Y,24,Ice,205);
            Label(Text8(dg::ModelNames[Player.model]),1056,Y,20,Muted);
            if (!I || I == Game.Net.seat) Label(I ? TEXT("YOU") : TEXT("HOST"),1231,Y,18,Teal);
        }
        Label(Upper(dg::CourseNames[Game.Options.course]) + TEXT("  /  ") + Upper(dg::WeatherNames[Game.Options.weather]) +
              FString::Printf(TEXT("  /  %d LAPS"),Game.Options.laps),745,638,22,Ice,555);
    }
    void Guide()
    {
        Rect(0,0,W,810,Dark,0.95f);
        Label(TEXT("DRIVING GUIDE"),75,75,48,Ice);
        const TCHAR* Table[][4]{
            {TEXT("ACTION"),TEXT("DRIVER 1"),TEXT("DRIVER 2"),TEXT("PAD")},
            {TEXT("Steer"),TEXT("A / D"),TEXT("Left / Right"),TEXT("Left stick")},
            {TEXT("Throttle / brake"),TEXT("W / S"),TEXT("Up / Down"),TEXT("RT / LT")},
            {TEXT("Drift"),TEXT("Space"),TEXT("Comma"),TEXT("A")},
            {TEXT("Boost"),TEXT("Shift"),TEXT("Period"),TEXT("X")},
            {TEXT("Camera"),TEXT("C"),TEXT("M"),TEXT("Y")},
            {TEXT("Recover"),TEXT("R"),TEXT("Slash"),TEXT("B")},
            {TEXT("Pause / menu"),TEXT("Esc or P"),TEXT("Esc or P"),TEXT("Start")}
        };
        for (int32 I=0; I<8; ++I)
        {
            if (I%2) Rect(76,118+I*49,1281,48,Card);
            for (int32 J=0; J<4; ++J) Label(Table[I][J],97+J*320,142+I*49,23,I ? Ice : Teal);
        }
        Label(TEXT("Hold drift while steering at speed. Release after half a second for a burst."),85,553,23,Green);
        Label(TEXT("Draft behind another car or hit cyan pads to charge. Recover costs speed."),85,596,23);
        Label(TEXT("Enter skips the intro. LAN races do not pause."),85,662,22,Muted);
    }
    void Results()
    {
        const auto& Race = *Game.Active();
        Rect(0,0,W,810,Dark,0.92f);
        Label(Game.Mode == dg::Mode::Trial && Game.Ghost.improved ? TEXT("NEW RECORD") : TEXT("FINISH"),71,80,56,Green);
        Label(Upper(dg::CourseNames[Race.track.id]),948,87,34,Ice,399);
        Label(TEXT("POS     DRIVER"),91,165,21,Teal);
        Label(TEXT("BEST LAP"),506,165,21,Teal);
        Label(TEXT("RACE TIME"),700,165,21,Teal);
        int32 I = 0;
        for (int Slot : Race.standings())
        {
            const auto& C = Race.cars[Slot];
            const bool Own = Slot == Game.Seat(0) || (Game.Mode == dg::Mode::Split && !C.bot);
            const auto FG = Own ? Dark : Ice;
            const float Y = 218 + I*60;
            Rect(73,Y-27,809,54,Own ? Green : Card);
            Label(FString::Printf(TEXT("%02d"),++I),91,Y,25,FG);
            Rect(148,Y-11,23,22,dg::Paints[C.driver.paint]);
            Label(Text8(C.driver.name.c_str()),191,Y,24,FG,240);
            Label(Timecode(C.best ? C.best : -1),505,Y,22,FG);
            const FString Gap = C.retired || Race.grace == 0 ? FString(TEXT("DNF")) :
                FString::Printf(TEXT("+%.0f m"),std::max(1.0,Race.track.length*Race.setup.laps-C.distance));
            Label(C.finish ? Timecode(C.finish) : Gap,700,Y,22,FG);
        }
        Label(TEXT("PODIUM    /    01"),957,193,19,Teal);
        Label(Upper(Race.cars[Race.standings()[0]].driver.name.c_str()),955,251,47,Ice,395);
        if (Game.Mode == dg::Mode::Trial)
        {
            Label(TEXT("PERSONAL BEST"),83,391,22,Muted);
            Label(Timecode(Game.Ghost.best),80,474,64,Teal);
            Label(TEXT("Your ghost follows your best recorded lap."),83,556,23);
        }
        if (Game.Mode == dg::Mode::Lan && !Game.Net.hosting)
            Label(TEXT("The host can return everyone to the lobby."),953,653,18,Muted,403);
    }
    void Weather(double Speed)
    {
        if (Game.Options.weather != 1) return;
        const double Time = Game.Seconds;
        const int32 Count = Game.Split() ? 128 : 256;
        TArray<FCanvasUVTri> Drops;
        Drops.Reserve(Count);
        for (int32 I = 0; I < Count; ++I)
        {
            const double Phase = std::fmod(I*0.61803,1.0);
            const double T = std::fmod(Time*(0.76+Phase*1.34)+I*0.451,1.0);
            const double X = std::fmod(I*719.36 + (1-T)*59.0,double(W));
            const double Y = T*876-33;
            const double Drift = (X-W*0.5)*Speed*0.00031-1.65;
            const double Width = 0.41+0.78*Phase;
            auto& Drop = Drops.AddDefaulted_GetRef();
            Drop.V0_Pos = FVector2D((X-Width)*SX,Y*SY);
            Drop.V1_Pos = FVector2D((X+Width)*SX,Y*SY);
            Drop.V2_Pos = FVector2D((X+Drift)*SX,(Y+8+Phase*21)*SY);
            Drop.V0_Color = Drop.V1_Color = Color(0xc3deee,static_cast<float>(0.06+0.16*Phase));
            Drop.V2_Color = Color(0xc3deee,0);
        }
        FCanvasTriangleItem Rain(Drops,GWhiteTexture);
        Rain.BlendMode = SE_BLEND_Translucent;
        Output.DrawItem(Rain);
    }
    void Nameplates(const dg::Race& Race, const dg::Car& Player)
    {
        auto* PC = Hud.GetOwningPlayerController();
        if (!PC) return;
        TArray<FVector2D> Placed;
        for (const auto& Other : Race.cars)
        {
            const double Gap = Race.track.wrap(Other.distance - Player.distance);
            if (Other.retired || Gap < 1.5 || Gap > 48.0) continue;
            const auto World = Race.track.frame(Other.distance).at(0,Other.offset,2.34);
            FVector2D P;
            if (!PC->ProjectWorldLocationToScreen(FVector(World.x,World.y,World.z)*100.0,P,true)) continue;
            P.X /= SX;
            P.Y = P.Y/SY - 24;
            while (Placed.ContainsByPredicate([&](const FVector2D& OtherPos) {
                return FMath::Abs(OtherPos.X-P.X) < 132 && FMath::Abs(OtherPos.Y-P.Y) < 29;
            })) P.Y -= 30;
            if (P.X < 76 || P.X > W-76 || P.Y < 193) continue;
            Placed.Add(P);
            const float X = static_cast<float>(P.X), Y = static_cast<float>(P.Y);
            Rect(X-64,Y-13,128,26,Dark,0.9f);
            Rect(X-58,Y-7,14,14,dg::Paints[Other.driver.paint]);
            Label(Text8(Other.driver.name.c_str()),X+8,Y,16,Ice,96,true);
        }
    }
    void RaceHUD()
    {
        const auto& Race = *Game.Active();
        const auto& Car = Race.cars[Game.Seat(Driver)];
        const auto Accent = Driver ? Teal : Green;
        if (Game.Prefs.Motion) Weather(Car.speed);
        if (Game.Page == Panel::Replay)
        {
            Rect(0,0,W,61,Dark);
            Rect(0,732,W,78,Dark);
            const auto& Star = Game.Playback[Game.Follow];
            Label(TEXT("REPLAY   /   ") + Upper(Star.driver.name.c_str()),43,32,25,Green);
            Label(FString::Printf(TEXT("%s   %.1fx   %s"),Game.ReplayPaused ? TEXT("PAUSED") : TEXT("PLAY"),
                                  Game.PlaybackRate,*Timecode(Game.Playhead)),1032,32,22);
            Rect(0,727,W*static_cast<float>(Game.Playhead/Game.Tape.duration()),5,Teal);
            Label(TEXT("SPACE   PAUSE     /     LEFT & RIGHT   SEEK     /     UP & DOWN   DRIVER     /     C   SPEED     /     ESC   RESULTS"),
                  W*0.5f,770,20,Ice,W-78,true);
            return;
        }
        if (Race.intro > 0 || Game.Net.phase == dg::Phase::Staging)
        {
            Rect(0,0,W,65,Dark);
            Rect(0,713,W,97,Dark);
            Slashes(38,22,Green);
            Label(Upper(dg::CourseNames[Race.track.id]),93,32,27);
            Label(Upper(dg::WeatherNames[Race.setup.weather]),43,764,22,Teal);
            Label(Game.SkipIntro || Game.Net.phase == dg::Phase::Staging ? TEXT("WAITING FOR THE GRID") : TEXT("ENTER / A    SKIP INTRO"),
                  W-182,762,20,Ice,313,true);
            return;
        }
        const auto Order = Race.standings();
        if (Race.mode == dg::Mode::Lan && Race.clock > 0) Nameplates(Race,Car);
        const int32 Rank = 1 + static_cast<int32>(std::find(Order.begin(),Order.end(),Car.slot)-Order.begin());
        Rect(25,26,137,63,Accent);
        Label(Race.mode == dg::Mode::Trial ? FString(TEXT("TRIAL")) :
              FString::Printf(TEXT("%d / %d"),Rank,static_cast<int32>(Order.size())),92,57,37,Dark,110,true);
        Rect(166,26,155,63,Dark,0.91f);
        Label(FString::Printf(TEXT("LAP  %d / %d"),std::min(Race.setup.laps,Car.lapsDone()+1),Race.setup.laps),
              243,57,25,Ice,136,true);
        Tag(25,96,213,Timecode(std::max(0.0,Race.clock-Car.lapStart)),Ice);
        if (Race.mode == dg::Mode::Trial) Tag(25,145,213,TEXT("BEST  ")+Timecode(Game.Ghost.best ? Game.Ghost.best : -1),Teal);
        const float Size = Game.Split() ? 107 : 141;
        const float X = W-Size*0.5f-53;
        Rect(X-Size*0.5f-27,23,Size+54,Size+51,Dark,0.85f);
        Map(Race.track,X,40+Size*0.5f,Size,&Race);
        Label(FString::Printf(TEXT("SECTOR  %d / 6"),(Car.nextGate-1)%6+1),X,Size+57,14,Muted,130,true);
        Rect(W-288,655,259,123,Dark,0.91f);
        Label(FString::Printf(TEXT("%03d"),FMath::RoundToInt32(Car.speed*3.6)),W-264,697,64,Ice,152);
        Label(TEXT("KM/H"),W-112,708,19,Muted);
        Label(TEXT("BOOST"),W-262,750,16,Car.boosting ? Teal : Accent);
        for (int32 I=0; I<10; ++I) Rect(W-187+I*14,743,11,15,Car.boost*10 > I ? (Car.boosting ? Teal : Accent) : 0x38415b);
        Tag(26,731,Game.Split() ? 121 : 281, Game.Split() ?
            FString::Printf(TEXT("P%d"),Driver+1) : Upper(dg::CourseNames[Race.track.id]),Accent);
        if (Race.clock < 0.75)
        {
            const bool Go = Race.clock >= 0;
            Rect(W*0.5f-79,221,158,106,Go ? Accent : Dark,0.94f);
            Label(Go ? FString(TEXT("GO")) : FString::FromInt(FMath::Min(3,FMath::CeilToInt32(-Race.clock))),
                  W*0.5f,273,83,Go ? Dark : Ice,126,true);
            if (!Go) Tag(W*0.5f-221,346,442,Driver ? TEXT("ARROWS   /   , DRIFT   /   . BOOST") :
                         TEXT("WASD   /   SPACE DRIFT   /   SHIFT BOOST"),Ice);
        }
        else if (Car.finish) Tag(W*0.5f-169,327,338,TEXT("FINISH    ")+Timecode(Car.finish),Accent);
        else if (Car.impact > 0) Tag(W*0.5f-109,161,218,TEXT("RAIL HIT"),Signal);
        else if (Car.drift > 0.1) Tag(W*0.5f-109,161,218,FString::Printf(TEXT("DRIFT  %.1f s"),Car.drift),Teal);
        else if (Car.flash > 0) Tag(W*0.5f-115,161,230,TEXT("CHARGE PAD"),Teal);
        else if (Car.drafting) Tag(W*0.5f-115,161,230,TEXT("SLIPSTREAM"),Ice);
        else if (Car.boosting) Tag(W*0.5f-115,161,230,TEXT("OVERDRIVE"),Teal);
        else if (Car.lastLap > 0 && Race.clock-Car.lapStart < 2.3) Tag(W*0.5f-115,161,230,TEXT("LAP ")+Timecode(Car.lastLap));
        if (Race.grace >= 0) Tag(W*0.5f-100,92,200,FString::Printf(TEXT("FINISH   %.0f s"),Race.grace),Green);
    }
};
}

void ADriftHUD::DrawHUD()
{
    Super::DrawHUD();
    const auto* Mode = GetWorld()->GetAuthGameMode<ADriftGameMode>();
    if (!Mode || !Mode->Session || !Canvas || !Canvas->SizeX || !Canvas->SizeY) return;
    auto& Game = *Mode->Session;
    const int32 Index = GetOwningPlayerController() == UGameplayStatics::GetPlayerController(GetWorld(),0) ? 0 : 1;
    if (Index && !Game.Split()) return;
    const float Width = Game.Split() ? 720.0f : 1440.0f;
    const auto Metrics = FEngineFontServices::Get().GetFontMeasure();
    if (!ensure(Metrics.IsValid())) return;
    FOverlay UI{*this,*Canvas,*Metrics,Game,Width,Canvas->SizeX/Width,Canvas->SizeY/810.0f,Index};
    if (Game.Page == Panel::Race || Game.Page == Panel::Replay) UI.RaceHUD();
    else UI.Menu();
    if (Game.NoticeTime > 0) UI.Tag(Width*0.5f-310,12,620,Game.Notice,Signal);
}
