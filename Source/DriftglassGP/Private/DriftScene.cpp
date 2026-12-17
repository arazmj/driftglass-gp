#include "DriftScene.h"

#include "DriftGame.h"
#include "Audio.h"
#include "Camera/CameraComponent.h"
#include "Components/AudioComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/Scene.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundWave.h"
#include "Sound/SoundWaveProcedural.h"
#include <algorithm>

namespace
{
enum Master { Solid, Paint, Glass, Asphalt, Water, SkyDome, GhostSurface };
constexpr const TCHAR* Masters[] = {TEXT("Solid"),TEXT("Paint"),TEXT("Glass"),TEXT("Asphalt"),
                                    TEXT("Water"),TEXT("Sky"),TEXT("Ghost")};
constexpr const TCHAR* Songs[] = {TEXT("Saltlight"),TEXT("MirageRun"),TEXT("TidalCircuit")};
constexpr const TCHAR* Panoramas[] = {TEXT("SkyKey"),TEXT("SkyRidge"),TEXT("SkyHarbor")};

FVector Direction(dg::Point P) { return FVector(P.x, P.y, P.z); }
FVector Cm(dg::Point P) { return Direction(P)*100.0; }
FLinearColor Linear(dg::RGB C)
{
    return FLinearColor::FromSRGBColor(FColor(static_cast<uint8>(C>>16), static_cast<uint8>(C>>8),
                                              static_cast<uint8>(C),255));
}

FTransform Pose(const dg::Frame& Frame)
{
    const auto R = FRotationMatrix::MakeFromXZ(Direction(Frame.forward),Direction(Frame.up));
    return FTransform(R.ToQuat(),Cm(Frame.center));
}

AActor* Group(UWorld* World)
{
    auto* Actor = World->SpawnActor<AActor>();
    auto* Root = NewObject<USceneComponent>(Actor);
    Actor->AddInstanceComponent(Root);
    Actor->SetRootComponent(Root);
    Root->SetMobility(EComponentMobility::Movable);
    Root->RegisterComponent();
    return Actor;
}

template<typename T>
T* Attach(AActor* Owner, USceneComponent* Parent = nullptr)
{
    auto* Child = NewObject<T>(Owner);
    Owner->AddInstanceComponent(Child);
    Child->SetMobility(EComponentMobility::Movable);
    Child->SetupAttachment(Parent ? Parent : Owner->GetRootComponent());
    Child->RegisterComponent();
    return Child;
}

bool ReadModel(dg::Model& Model, const char* Asset, bool Car, FString& Error)
{
    const FString Path = FPaths::ProjectContentDir() / TEXT("Models") / (FString(UTF8_TO_TCHAR(Asset))+TEXT(".obj"));
    TArray<uint8> Data;
    if (!FFileHelper::LoadFileToArray(Data,*Path) || Data.IsEmpty())
    {
        Error = TEXT("Missing model: ") + FPaths::GetCleanFilename(Path);
        return false;
    }
    std::string Why;
    if (!Model.load({reinterpret_cast<const char*>(Data.GetData()),static_cast<size_t>(Data.Num())},Car,Why))
    {
        Error = FPaths::GetCleanFilename(Path) + TEXT(": ") + UTF8_TO_TCHAR(Why.c_str());
        return false;
    }
    return true;
}

FString AssetPath(const TCHAR* Name)
{
    return FString::Printf(TEXT("/Game/Generated/%s.%s"),Name,Name);
}
}

bool FDriftScene::Load(UWorld* World, FString& Error)
{
    for (int32 I = 0; I < 3; ++I)
        if (!ReadModel(Models[I],dg::ModelNames[I],true,Error)) return false;
    for (int32 I = 0; I < 4; ++I)
        if (!ReadModel(Props[I],dg::Props[I],false,Error)) return false;
    for (const auto* Name : Masters)
    {
        auto* Material = LoadObject<UMaterialInterface>(nullptr,*AssetPath(Name));
        if (!Material)
        {
            Error = FString::Printf(TEXT("Missing %s material. Run the editor preparation step."),Name);
            return false;
        }
        Materials.Emplace(Material);
    }
    for (const auto* Name : Songs)
    {
        auto* Wave = LoadObject<USoundWave>(nullptr,*AssetPath(Name));
        if (!Wave)
        {
            Error = FString::Printf(TEXT("Missing soundtrack: %s"),Name);
            return false;
        }
        Tracks.Emplace(Wave);
    }
    for (const auto* Name : Panoramas)
    {
        auto* Panorama = LoadObject<UTexture2D>(nullptr,*AssetPath(Name));
        if (!Panorama)
        {
            Error = FString::Printf(TEXT("Missing sky panorama: %s"),Name);
            return false;
        }
        Skies.Emplace(Panorama);
    }
    Speakers = Group(World);
    Music = Attach<UAudioComponent>(Speakers);
    Effects = Attach<UAudioComponent>(Speakers);
    for (auto* Channel : {Music,Effects})
    {
        Channel->bAllowSpatialization = false;
        Channel->SetUISound(true);
    }
    Stream = NewObject<USoundWaveProcedural>(Speakers);
    Stream->NumChannels = 1;
    Stream->SetSampleRate(dg::Synth::Rate,false);
    Stream->Duration = INDEFINITELY_LOOPING_DURATION;
    Effects->SetSound(Stream);
    return true;
}

void FDriftScene::Release()
{
    if (Music) Music->Stop();
    if (Effects) Effects->Stop();
    for (auto* GroupActor : {Speakers, Garage, Background})
        if (IsValid(GroupActor)) GroupActor->Destroy();
    Materials.Reset();
    Tracks.Reset();
    Skies.Reset();
}

void FDriftScene::Surface(UProceduralMeshComponent* Component, const dg::Mesh& Data, int32 Index,
                          int32 Material, dg::RGB Tint, float Metallic, float Roughness, float Light, float Opacity)
{
    if (Data.vertices.empty()) return;
    TArray<FVector> Positions, Normals;
    TArray<int32> Indices;
    TArray<FVector2D> UV;
    TArray<FLinearColor> Colors;
    TArray<FProcMeshTangent> Tangents;
    const int32 Count = static_cast<int32>(Data.vertices.size());
    Positions.Reserve(Count);
    Normals.Reserve(Count);
    Indices.Reserve(Count);
    UV.Reserve(Count);
    Colors.Reserve(Count);
    Tangents.Reserve(Count);
    for (int32 I = 0; I < Count; I += 3)
    {
        const auto* V = Data.vertices.data()+I;
        const dg::Point Face = (V[1].pos-V[0].pos).cross(V[2].pos-V[0].pos).unit();
        dg::Point Normal = V[0].normal;
        if (Normal.dot(Normal) < 0.1) Normal = Face;
        // OBJ faces are counterclockwise from outside. Unreal fronts wind clockwise.
        const bool Reverse = Face.dot(Normal) >= 0;
        Indices.Add(I);
        Indices.Add(I+(Reverse ? 2 : 1));
        Indices.Add(I+(Reverse ? 1 : 2));
        for (int32 J = 0; J < 3; ++J)
        {
            const auto& Vertex = V[J];
            const FVector N = Direction(Vertex.normal.dot(Vertex.normal) > 0.1 ? Vertex.normal : Normal);
            Positions.Add(Cm(Vertex.pos));
            Normals.Add(N);
            const FVector T = Vertex.tangent.dot(Vertex.tangent) > 0.1 ? Direction(Vertex.tangent) :
                FVector::CrossProduct(FMath::Abs(N.Y) < 0.95 ? FVector::RightVector : FVector::UpVector,N);
            Tangents.Emplace(T.GetSafeNormal(),false);
            UV.Emplace(Vertex.u,Vertex.v);
            Colors.Add(Linear(Vertex.color));
        }
    }
    if (Index == 0)
    {
        Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Component->SetCanEverAffectNavigation(false);
    }
    Component->CreateMeshSection_LinearColor(Index,Positions,Indices,Normals,UV,Colors,Tangents,false,false);
    auto* Dynamic = UMaterialInstanceDynamic::Create(Materials[Material].Get(),Component);
    Dynamic->SetVectorParameterValue(TEXT("Tint"),Linear(Tint));
    Dynamic->SetScalarParameterValue(TEXT("Light"),Light);
    if (Material != SkyDome && Material != GhostSurface)
    {
        Dynamic->SetScalarParameterValue(TEXT("Metal"),Metallic);
        Dynamic->SetScalarParameterValue(TEXT("Roughness"),Roughness);
    }
    if (Material == Asphalt) Dynamic->SetScalarParameterValue(TEXT("Rain"),Sky == 1 ? 1.0f : 0.0f);
    if (Material == SkyDome)
    {
        Dynamic->SetTextureParameterValue(TEXT("Panorama"),Skies[Course].Get());
        Dynamic->SetScalarParameterValue(TEXT("Haze"),Sky == 1 ? 0.29f : Sky == 2 ? 0.45f : 0.0f);
        Dynamic->SetVectorParameterValue(TEXT("Overcast"),Linear(Course == 2 ? 0x48536c : 0x969ba3));
    }
    if (Material == GhostSurface) Dynamic->SetScalarParameterValue(TEXT("Opacity"),Opacity);
    Component->SetMaterial(Index,Dynamic);
}

UProceduralMeshComponent* FDriftScene::Part(AActor* Owner, USceneComponent* Parent, const dg::Part& Data,
                                            int32 PaintIndex, bool IsGhost, UMaterialInstanceDynamic*& Brake)
{
    auto* Component = Attach<UProceduralMeshComponent>(Owner,Parent);
    int32 Section = 0;
    for (const auto& Pair : Data.surfaces)
    {
        const auto Kind = Pair.first;
        int32 Material = Solid;
        dg::RGB Tint = 0xffffff;
        float Metal = 0.06f, Rough = 0.58f, Light = 0.0f;
        switch (Kind)
        {
            case dg::Finish::Paint:
                Material = Paint; Tint = dg::Paints[PaintIndex]; Metal = 0.49f; Rough = 0.21f; break;
            case dg::Finish::Glass: Material = Glass; Rough = 0.075f; Metal = 0.16f; break;
            case dg::Finish::Metal: Metal = 0.88f; Rough = 0.245f; break;
            case dg::Finish::Chrome: Metal = 1.0f; Rough = 0.092f; break;
            case dg::Finish::Rubber: Metal = 0.0f; Rough = 0.86f; break;
            case dg::Finish::Carbon: Metal = 0.27f; Rough = 0.34f; break;
            case dg::Finish::Lamps: Light = Course == 2 || Sky == 1 ? 6.4f : 2.5f; Rough = 0.13f; break;
            case dg::Finish::Brake: Light = 0.72f; Rough = 0.13f; break;
            case dg::Finish::Solid: break;
        }
        if (IsGhost) { Material = GhostSurface; Tint = dg::Aqua; Light = 2.2f; }
        Surface(Component,Pair.second,Section,Material,Tint,Metal,Rough,Light,IsGhost ? 0.27f : 1.0f);
        if (Kind == dg::Finish::Brake && !IsGhost)
            Brake = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(Section));
        ++Section;
    }
    Component->SetCastShadow(!IsGhost);
    return Component;
}

void FDriftScene::SetTrack(const dg::Track& Track, int32 Weather)
{
    if (Course == Track.id && Sky == Weather) return;
    if (Background) Background->Destroy();
    Background = Group(Speakers->GetWorld());
    Course = Track.id;
    Sky = Weather;
    const bool Night = Course == 2;
    const auto Places = dg::placeProps(Track, Props[Course], Props[3]);
    const auto Landscape = dg::buildTrack(Track,Sky,Places);
    auto Draw = [&](const dg::Mesh& Data, int32 Mat, float Rough, float Glow, bool Shadows) {
        if (Data.vertices.empty()) return;
        auto* Mesh = Attach<UProceduralMeshComponent>(Background);
        Mesh->SetCastShadow(Shadows);
        if (Mat == SkyDome)
        {
            Mesh->bVisibleInReflectionCaptures = true;
            Mesh->bVisibleInRealTimeSkyCaptures = true;
        }
        Surface(Mesh,Data,0,Mat,0xffffff,0.04f,Rough,Glow);
    };
    Draw(Landscape.horizon,SkyDome,1,Night ? 0.82f : 1.74f,false);
    Draw(Landscape.water,Course == 1 ? Solid : Water,Course == 1 ? 0.86f : 0.106f,0,false);
    Draw(Landscape.asphalt,Asphalt,0.74f,0,true);
    Draw(Landscape.signs,Solid,0.31f,Night ? 5.1f : 1.38f,false);
    for (const auto& Section : Landscape.sections) Draw(Section,Solid,0.61f,0,true);
    for (const auto& Place : Places)
    {
        UMaterialInstanceDynamic* Unused = nullptr;
        auto* Prop = Part(Background,nullptr,Props[Place.model].parts[0],0,false,Unused);
        Prop->SetWorldTransform(Pose(Place.frame));
    }
    const dg::RGB Sunlight[] = {0xffeed4,0xffbb7e,0x9daeff};
    auto* Sun = Attach<UDirectionalLightComponent>(Background);
    Sun->SetWorldRotation(FRotator(-dg::SunElevation[Course],180.0+dg::SunYaw,0));
    Sun->SetLightColor(Linear(Sunlight[Course]));
    Sun->SetIntensity((Night ? 1.43f : 6.42f) * (Sky == 1 ? 0.57f : 1.0f));
    Sun->SetLightSourceAngle(Sky ? 3.2f : 1.18f);
    Sun->SetDynamicShadowDistanceMovableLight(16000.0f);
    Sun->SetCastShadows(true);
    auto* SkyLight = Attach<USkyLightComponent>(Background);
    SkyLight->SetWorldLocation(Cm((Track.low+Track.high)*0.5));
    SkyLight->SetLowerHemisphereColor(Linear(Night ? 0x303460 : 0x585871));
    SkyLight->SetIntensity(Night ? 1.57f : 0.88f);
    SkyLight->RecaptureSky();
    auto* Fog = Attach<UExponentialHeightFogComponent>(Background);
    Fog->SetFogDensity(Sky == 2 ? 0.105f : Sky == 1 ? 0.048f : 0.019f);
    Fog->SetStartDistance(Sky == 2 ? 1500 : 3600);
    Fog->SetFogHeightFalloff(0.075f);
    Fog->SetFogMaxOpacity(Sky ? 0.92f : 0.67f);
    Fog->SetFogInscatteringColor(Linear(Night ? 0x844b9d : Course == 1 ? 0xe39770 : 0x9dd5ed));
    if (Night || Course == 1)
    {
        const double Start = Night ? 276.0 : 942.0;
        for (int32 I = 0; I < (Night ? 9 : 6); ++I)
        {
            auto* Lamp = Attach<UPointLightComponent>(Background);
            Lamp->SetWorldLocation(Cm(Track.frame(Start + I*21).at(0,I%2 ? 4.0 : -4.0,7.48)));
            Lamp->SetLightColor(Linear(Night ? (I%2 ? 0xff369b : dg::Aqua) : 0xffc680));
            Lamp->SetIntensity(5500.0f);
            Lamp->SetAttenuationRadius(1650.0f);
            Lamp->SetCastShadows(false);
        }
    }
}

FDriftCar FDriftScene::Car(int32 ModelIndex, int32 PaintIndex, bool IsGhost)
{
    FDriftCar Visual;
    const auto& Model = Models[ModelIndex];
    Visual.Pivot = Attach<USceneComponent>(Garage);
    Visual.Body = Part(Garage,Visual.Pivot,Model.parts[0],PaintIndex,IsGhost,Visual.Brake);
    for (int32 I = 0; I < 4; ++I)
    {
        const auto& Wheel = Model.parts[I+1];
        Visual.Wheels[I] = Part(Garage,Visual.Pivot,Wheel,PaintIndex,IsGhost,Visual.Brake);
        Visual.Wheels[I]->SetRelativeLocation(Cm(Wheel.pivot));
    }
    if (IsGhost) return Visual;
    Visual.Boost = Attach<UProceduralMeshComponent>(Garage,Visual.Body);
    Surface(Visual.Boost,dg::jets(),0,Solid,0xffffff,0,0.23f,6);
    Visual.Boost->SetCastShadow(false);
    Visual.Boost->SetVisibility(false);
    if (Course == 2 || Sky != 0)
    {
        for (float Side : {-1.0f,1.0f})
        {
            auto* Lamp = Attach<USpotLightComponent>(Garage,Visual.Body);
            Lamp->SetRelativeLocationAndRotation({231,Side*73,61},FRotator(-6,Side*4,0));
            Lamp->SetIntensity(7300.0f);
            Lamp->SetAttenuationRadius(3570.0f);
            Lamp->SetInnerConeAngle(16.0f);
            Lamp->SetOuterConeAngle(29.0f);
            Lamp->SetLightColor(Linear(0xd3ecff));
            Lamp->SetCastShadows(false);
        }
    }
    return Visual;
}

void FDriftScene::SetCars(const std::vector<dg::Car>& Cars)
{
    if (Garage) Garage->Destroy();
    Garage = Group(Speakers->GetWorld());
    Fleet.Reset();
    Phantom = {};
    GhostModel = -1;
    for (const auto& State : Cars)
        Fleet.Add(Car(State.driver.model,State.driver.paint,false));
}

void FDriftScene::Move(const std::vector<dg::Car>& Cars, const dg::Track& Track, float Dt, double Prediction)
{
    for (const auto& State : Cars)
    {
        auto& Visual = Fleet[State.slot];
        if (State.retired)
        {
            Visual.Pivot->SetVisibility(false,true);
            continue;
        }
        if (!Visual.Pivot->IsVisible()) Visual.Pivot->SetVisibility(true,true);
        const double Ahead = Prediction * State.speed;
        const auto Transform = Pose(dg::carFrame(Track, State.distance + Ahead*std::cos(State.angle),
                                    State.offset + Ahead*std::sin(State.angle),State.visualYaw()));
        Visual.Pivot->SetWorldTransform(Transform);
        Visual.Body->SetRelativeRotation(FRotator(State.braking ? -1.8 : State.boosting ? 1.15 : 0,0,
                                                  -State.steer*State.speed*0.041));
        if (Visual.Brake) Visual.Brake->SetScalarParameterValue(TEXT("Light"),State.braking ? 11.0f : 0.66f);
        Visual.Boost->SetVisibility(State.boosting && State.speed > 2);
        const double Radius = std::max(0.2,Models[State.driver.model].parts[1].pivot.z);
        Visual.Roll = std::fmod(Visual.Roll - State.speed*Dt/Radius*360/dg::Tau,360.0);
        for (int32 I = 0; I < 4; ++I)
            Visual.Wheels[I]->SetRelativeRotation(FRotator(Visual.Roll,I < 2 ? State.steer*17 : 0,0));
    }
}

void FDriftScene::Ghost(const dg::Track& Track, int32 Model, double Distance, double Offset, double Yaw, bool Visible)
{
    if (Visible && GhostModel != Model)
    {
        if (Phantom.Pivot) Phantom.Pivot->SetVisibility(false,true);
        Phantom = Car(Model,2,true);
        GhostModel = Model;
    }
    if (Phantom.Pivot)
    {
        Phantom.Pivot->SetVisibility(Visible,true);
        if (Visible) Phantom.Pivot->SetWorldTransform(Pose(dg::carFrame(Track,Distance,Offset,Yaw)));
    }
}

void FDriftScene::Camera(ADriftViewPawn& Pawn, const dg::View& View, bool Split, bool Motion, float Dt)
{
    const auto Basis = FRotationMatrix::MakeFromXZ(Direction(View.target-View.position),Direction(View.up));
    Pawn.SetActorLocationAndRotation(Cm(View.position),Basis.ToQuat());
    int32 X = 0, Y = 0;
    if (auto* PC = Cast<APlayerController>(Pawn.GetController())) PC->GetViewportSize(X,Y);
    const double Aspect = (Y > 0 && X > 0 ? static_cast<double>(X)/Y : 16.0/9.0) * (Split ? 0.5 : 1);
    const float Fov = static_cast<float>(std::atan(std::tan(View.verticalFov*dg::Tau/720.0) * Aspect)*720.0/dg::Tau);
    Pawn.Lens->SetFieldOfView(Dt > 0 ? FMath::FInterpTo(Pawn.Lens->FieldOfView,Fov,Dt,8.0f) : Fov);
    auto& Grade = Pawn.Lens->PostProcessSettings;
    Grade.bOverride_MotionBlurAmount = true;
    Grade.MotionBlurAmount = Motion ? 0.17f : 0.0f;
    Grade.bOverride_BloomIntensity = true;
    Grade.BloomIntensity = Course == 2 ? 0.75f : 0.34f;
    Grade.bOverride_VignetteIntensity = true;
    Grade.VignetteIntensity = 0.24f;
    Grade.bOverride_ScreenSpaceReflectionIntensity = true;
    Grade.ScreenSpaceReflectionIntensity = 100.0f;
    Grade.bOverride_ScreenSpaceReflectionQuality = true;
    Grade.ScreenSpaceReflectionQuality = 80.0f;
    Grade.bOverride_ScreenSpaceReflectionMaxRoughness = true;
    Grade.ScreenSpaceReflectionMaxRoughness = 0.74f;
}

void FDriftScene::Sound(const dg::Sound& Mix, int32 Song, bool Paused)
{
    if (Song != CurrentSong)
    {
        Music->Stop();
        CurrentSong = Song;
        if (Song >= 0)
        {
            Music->SetSound(Tracks[Song].Get());
            Music->Play();
        }
    }
    Music->SetVolumeMultiplier(static_cast<float>(Mix.music*0.8));
    Music->SetPaused(Paused);
    if (Stream->GetAvailableAudioByteCount() < dg::Synth::Rate/6)
    {
        std::array<std::int16_t,1440> PCM;
        Synth.render(PCM,Mix);
        Stream->QueueAudio(reinterpret_cast<const uint8*>(PCM.data()),static_cast<int32>(sizeof(PCM)));
    }
    if (!Effects->IsPlaying()) Effects->Play();
}
