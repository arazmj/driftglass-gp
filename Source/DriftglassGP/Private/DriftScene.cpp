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
enum Master { Solid, Paint, Glass, Asphalt, Water, SkyDome, GhostSurface, Structure, Rock, Canopy, TrackPanel,
              Facade, Particles, Trim };
constexpr const TCHAR* Masters[] = {TEXT("Solid"),TEXT("Paint"),TEXT("Glass"),TEXT("Asphalt"),
                                    TEXT("Water"),TEXT("Sky"),TEXT("Ghost"),TEXT("Structure"),TEXT("Rock"),
                                    TEXT("Canopy"),TEXT("Panel"),TEXT("Facade"),TEXT("Particles"),TEXT("Trim")};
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
    const int32 Corners = Data.indices.empty() ? Count : static_cast<int32>(Data.indices.size());
    Positions.Reserve(Count);
    Normals.Reserve(Count);
    Indices.Reserve(Corners);
    UV.Reserve(Count);
    Colors.Reserve(Count);
    Tangents.Reserve(Count);
    auto AddVertex = [&](const dg::Vertex& Vertex, dg::Point Face)
    {
        const FVector N = Direction(Vertex.normal.dot(Vertex.normal) > 0.1 ? Vertex.normal : Face);
        Positions.Add(Cm(Vertex.pos));
        Normals.Add(N);
        const FVector T = Vertex.tangent.dot(Vertex.tangent) > 0.1 ? Direction(Vertex.tangent) :
            FVector::CrossProduct(FMath::Abs(N.Y) < 0.95 ? FVector::RightVector : FVector::UpVector,N);
        Tangents.Emplace(T.GetSafeNormal(),false);
        if (Material == Structure)
        {
            const auto P = Vertex.pos;
            UV.Emplace((FMath::Abs(N.X) > 0.72 ? P.y : P.x)/3.2,(FMath::Abs(N.Z) > 0.72 ? P.y : P.z)/3.2);
        }
        else if (Material == Trim || Material == Paint || Material == Glass)
            UV.Emplace(Vertex.pos.y-Vertex.pos.x*0.68,Vertex.pos.z+Vertex.pos.x*0.39);
        else UV.Emplace(Vertex.u,Vertex.v);
        auto Color = Linear(Vertex.color);
        if (Material == Paint)
            Color *= FMath::Clamp(0.64f+0.45f*static_cast<float>(Vertex.pos.z),0.64f,1.0f);
        Colors.Add(Color);
    };
    if (!Data.indices.empty())
        for (const auto& Vertex : Data.vertices) AddVertex(Vertex,Vertex.normal);
    for (int32 I = 0; I < Corners; I += 3)
    {
        const int32 A = Data.indices.empty() ? I : Data.indices[I];
        const int32 B = Data.indices.empty() ? I+1 : Data.indices[I+1];
        const int32 C = Data.indices.empty() ? I+2 : Data.indices[I+2];
        const auto& V = Data.vertices;
        const auto Face = (V[B].pos-V[A].pos).cross(V[C].pos-V[A].pos).unit();
        if (Data.indices.empty())
            for (int32 J = I; J < I+3; ++J) AddVertex(V[J],Face);
        // OBJ faces are counterclockwise from outside. Unreal fronts wind clockwise.
        const bool Reverse = Face.dot(V[A].normal) >= 0;
        Indices.Add(A);
        Indices.Add(Reverse ? C : B);
        Indices.Add(Reverse ? B : C);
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
    if (Material != SkyDome && Material != GhostSurface && Material != Particles)
    {
        Dynamic->SetScalarParameterValue(TEXT("Metal"),Metallic);
        Dynamic->SetScalarParameterValue(TEXT("Roughness"),Roughness);
    }
    if (Material == Asphalt || Material == Paint || Material == Glass)
        Dynamic->SetScalarParameterValue(TEXT("Rain"),Sky == 1 ? 1.0f : 0.0f);
    if (Material == SkyDome || Material == Glass)
        Dynamic->SetTextureParameterValue(TEXT("Panorama"),Skies[Course].Get());
    if (Material == SkyDome)
    {
        Dynamic->SetVectorParameterValue(TEXT("Sun"),FLinearColor(1+dg::SunYaw/360,0.5-dg::SunElevation[Course]/180,
                                                                  Course == 2 ? 0 : Sky ? 0.17f : 1.0f));
        Dynamic->SetScalarParameterValue(TEXT("Haze"),Sky == 1 ? 0.47f : Sky == 2 ? 0.32f : 0.0f);
        Dynamic->SetVectorParameterValue(TEXT("Overcast"),Linear(Course == 2 ? 0x354159 : Sky == 1 ? 0x717983 : 0xb3bac0));
    }
    if (Material == GhostSurface || Material == Particles) Dynamic->SetScalarParameterValue(TEXT("Opacity"),Opacity);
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
                Material = Paint; Tint = dg::Paints[PaintIndex]; Metal = 0.42f; Rough = 0.25f; break;
            case dg::Finish::Glass:
                Material = Glass; Rough = 0.082f; Metal = 0.18f;
                Light = Course == 2 ? 1.15f : Sky ? 0.21f : 0.43f;
                break;
            case dg::Finish::Metal: Metal = 0.88f; Rough = 0.245f; break;
            case dg::Finish::Chrome: Metal = 1.0f; Rough = 0.092f; break;
            case dg::Finish::Rubber: Metal = 0.0f; Rough = 0.86f; break;
            case dg::Finish::Carbon: Material = Trim; Metal = 0.29f; Rough = 0.34f; break;
            case dg::Finish::Lamps:
                if (Owner == Garage) Material = Trim;
                Light = Course == 2 || Sky == 1 ? 3.4f : 1.45f;
                Rough = 0.17f;
                break;
            case dg::Finish::Brake: Material = Trim; Light = 0.72f; Rough = 0.18f; break;
            case dg::Finish::Solid: break;
        }
        if (IsGhost) { Material = GhostSurface; Tint = dg::Aqua; Light = 2.2f; }
        Surface(Component,Pair.second,Section,Material,Tint,Metal,Rough,Light,IsGhost ? 0.27f : 1.0f);
        if (Kind == dg::Finish::Brake && !IsGhost)
            Brake = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(Section));
        ++Section;
    }
    Component->SetCastShadow(!IsGhost);
    Component->SetCastContactShadow(!IsGhost);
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
    auto Draw = [&](const dg::Mesh& Data, int32 Mat, float Rough, float Glow, bool Shadows, float Opacity = 1.0f) {
        if (Data.vertices.empty()) return;
        auto* Mesh = Attach<UProceduralMeshComponent>(Background);
        Mesh->SetCastShadow(Shadows);
        if (Mat == SkyDome)
        {
            Mesh->bVisibleInReflectionCaptures = true;
            Mesh->bVisibleInRealTimeSkyCaptures = true;
        }
        Surface(Mesh,Data,0,Mat,0xffffff,Mat == Structure ? 0.18f : 0.0f,Rough,Glow,Opacity);
    };
    Draw(Landscape.horizon,SkyDome,1,Night ? 0.92f : 1.28f,false);
    Draw(Landscape.water,Course == 1 ? Rock : Water,Course == 1 ? 0.86f : 0.16f,0,false);
    Draw(Landscape.asphalt,Asphalt,Night ? 0.68f : 0.92f,0,true);
    Draw(Landscape.signs,Solid,0.32f,Night ? 3.7f : 0.72f,false);
    Draw(Landscape.panels,TrackPanel,0.47f,Night ? 0.55f : 0.13f,false);
    Draw(Landscape.leaves,Canopy,0.76f,0.11f,true);
    Draw(Landscape.stone,Rock,0.89f,0,true);
    Draw(Landscape.buildings,Facade,0.21f,1.97f,false);
    Draw(Landscape.fence,Particles,1,0.68f,false,0.64f);
    auto* Gantry = Attach<UProceduralMeshComponent>(Background);
    Gantry->SetCastShadow(false);
    for (int32 I = 0; I < 3; ++I)
    {
        Surface(Gantry,Landscape.signals[I],I,Solid,0x24333a,0.1f,0.25f,0);
        Signals[I] = CastChecked<UMaterialInstanceDynamic>(Gantry->GetMaterial(I));
    }
    for (const auto& Section : Landscape.sections) Draw(Section,Structure,Sky == 1 ? 0.34f : 0.61f,0,true);
    for (const auto& Place : Places)
    {
        UMaterialInstanceDynamic* Unused = nullptr;
        auto* Prop = Part(Background,nullptr,Props[Place.model].parts[0],0,false,Unused);
        Prop->SetWorldTransform(Pose(Place.frame));
    }
    const dg::RGB Sunlight[] = {0xffe9cb,0xffc189,0xb9d1ff};
    Sun = Attach<UDirectionalLightComponent>(Background);
    Sun->ContactShadowLength = 0.022f;
    Sun->ContactShadowCastingIntensity = 0.72f;
    Sun->SetWorldRotation(FRotator(-dg::SunElevation[Course],180.0+dg::SunYaw,0));
    Sun->SetLightColor(Linear(Sky == 1 && !Night ? 0xe7f1ff : Sunlight[Course]));
    Sun->SetIntensity((Night ? 1.1f : 5.7f) * (Sky == 1 ? 0.41f : 1.0f));
    Sun->SetLightSourceAngle(Sky ? 4.1f : 0.62f);
    SplitBudget(false);
    Sun->SetCascadeTransitionFraction(0.17f);
    Sun->SetShadowBias(0.34f);
    Sun->SetShadowSlopeBias(0.39f);
    Sun->SetCastShadows(true);
    // Broad indirect fill for the procedural meshes, which have no baked lightmaps.
    auto* Bounce = Attach<UDirectionalLightComponent>(Background);
    Bounce->SetWorldRotation(FRotator(-38,dg::SunYaw+39,0));
    Bounce->SetLightColor(Linear(Night ? 0x91bdff : 0xd7eaff));
    Bounce->SetIntensity(Night ? 0.86f : Course == 1 ? 1.27f : 0.81f);
    Bounce->SetLightSourceAngle(28.0f);
    Bounce->SetSpecularScale(0.32f);
    Bounce->SetCastShadows(false);
    auto* SkyLight = Attach<USkyLightComponent>(Background);
    SkyLight->CubemapResolution = 256;
    SkyLight->SkyDistanceThreshold = 11500;
    SkyLight->SetWorldLocation(Cm(Track.frame(0).at(0,0,8)));
    SkyLight->SetLowerHemisphereColor(Linear(Night ? 0x414c62 : Course == 1 ? 0x80665a : 0x777973));
    SkyLight->SetIntensity(Night ? 1.92f : Course == 1 ? 1.46f : 1.25f);
    SkyLight->RecaptureSky();
    auto* Fog = Attach<UExponentialHeightFogComponent>(Background);
    Fog->SetFogDensity(Sky == 2 ? 0.084f : Sky == 1 ? 0.034f : 0.02f);
    Fog->SetStartDistance(Sky == 2 ? 1000 : 2400);
    Fog->SetFogHeightFalloff(0.029f);
    Fog->SetFogMaxOpacity(Sky ? 0.97f : 0.88f);
    Fog->SetFogInscatteringColor(Linear(Night ? 0x35415b : Course == 1 ? 0xb78263 : 0x86adbe));
    Fog->SetDirectionalInscatteringColor(Linear(Night ? 0x311e36 : Sky ? 0x363d45 : 0x8a6c4b));
    Fog->SetDirectionalInscatteringExponent(9.5f);
    Fog->SetDirectionalInscatteringStartDistance(3400);
    Fog->SetFogCutoffDistance(240000);
    for (const auto& Fixture : Landscape.lights)
    {
        auto* Lamp = Attach<UPointLightComponent>(Background);
        Lamp->SetWorldLocation(Cm(Fixture.position));
        Lamp->SetLightColor(Linear(Fixture.color));
        Lamp->SetIntensityUnits(ELightUnits::Candelas);
        Lamp->SetIntensity(134.0f);
        Lamp->SetAttenuationRadius(2420.0f);
        Lamp->SetSourceRadius(14.0f);
        Lamp->SetSoftSourceRadius(41.0f);
        Lamp->SetSourceLength(135.0f);
        Lamp->SetMaxDrawDistance(15000.0f);
        Lamp->SetMaxDistanceFadeRange(3900.0f);
        Lamp->SetCastShadows(false);
    }
}

void FDriftScene::SplitBudget(bool Split)
{
    const bool NearShadows = Split || Course == 2;
    Sun->SetDynamicShadowCascades(NearShadows ? 2 : 4);
    Sun->SetDynamicShadowDistanceMovableLight(NearShadows ? 11500 : 20500);
    Sun->SetCascadeDistributionExponent(NearShadows ? 2.65f : 3.7f);
}

void FDriftScene::StartLights(int32 Count)
{
    for (int32 I = 0; I < 3; ++I)
    {
        const bool Active = I < 4-Count;
        Signals[I]->SetVectorParameterValue(TEXT("Tint"),Linear(!Active ? 0x24333a : Count ? 0xff1a09 : 0x24ff6f));
        Signals[I]->SetScalarParameterValue(TEXT("Light"),Active ? 6.5f : 0.0f);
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
    Surface(Visual.Body,dg::plate(ModelIndex),Visual.Body->GetNumSections(),TrackPanel,0xffffff,0.12f,0.39f,0.26f);
    auto Layer = [&](USceneComponent* Parent, const dg::Mesh& Mesh, float Light, float Opacity, bool Moving) {
        auto* Effect = Attach<UProceduralMeshComponent>(Garage,Parent);
        Effect->SetCastShadow(false);
        Effect->SetTranslucentSortPriority(Moving ? 1 : -1);
        Surface(Effect,Mesh,0,Particles,0xffffff,0,0,Light,Opacity);
        if (Moving) CastChecked<UMaterialInstanceDynamic>(Effect->GetMaterial(0))->SetScalarParameterValue(TEXT("Flow"),1);
        return Effect;
    };
    Layer(Visual.Pivot,Model.contactPatch(),0.25f,0.84f,false);
    const auto Rear = Model.parts[4].pivot;
    Visual.Spray = Layer(Visual.Pivot,dg::wake(Rear.x,Rear.y),Course == 2 ? 0.19f : 0.51f,0,true);
    Visual.Spray->SetVisibility(false);
    Visual.Boost = Layer(Visual.Body,dg::jets(ModelIndex),4.9f,0.84f,true);
    Visual.Boost->SetVisibility(false);
    if (Course == 2 || Sky != 0)
    {
        Visual.Tail = Attach<UPointLightComponent>(Garage,Visual.Body);
        Visual.Tail->SetRelativeLocation({-276,0,42});
        Visual.Tail->SetLightColor(Linear(0xff1b0d));
        Visual.Tail->SetAttenuationRadius(255.0f);
        Visual.Tail->SetSourceRadius(11);
        Visual.Tail->SetSoftSourceRadius(28);
        Visual.Tail->SetSpecularScale(0.16f);
        Visual.Tail->SetCastShadows(false);
        for (float Side : {-1.0f,1.0f})
        {
            auto* Lamp = Attach<USpotLightComponent>(Garage,Visual.Body);
            Lamp->SetRelativeLocationAndRotation({Model.high.x*100+3,Side*72,61},FRotator(-7.8,Side*4,0));
            Lamp->SetIntensity(3900.0f);
            Lamp->SetSourceRadius(6);
            Lamp->SetSoftSourceRadius(12);
            Lamp->SetSpecularScale(0.19f);
            Lamp->SetAttenuationRadius(3570.0f);
            Lamp->SetInnerConeAngle(11.0f);
            Lamp->SetOuterConeAngle(25.0f);
            Lamp->SetLightColor(Linear(0xd3ecff));
            Lamp->SetCastShadows(false);
        }
    }
    return Visual;
}

void FDriftScene::SetCars(const std::vector<dg::Car>& Cars)
{
    StartLights(4);
    if (Garage) Garage->Destroy();
    Garage = Group(Speakers->GetWorld());
    Fleet.Reset();
    Phantom = {};
    GhostModel = -1;
    for (const auto& State : Cars)
        Fleet.Add(Car(State.driver.model,State.driver.paint,false));
}

void FDriftScene::Move(const std::vector<dg::Car>& Cars, const dg::Track& Track, float Dt, double Prediction, bool Motion)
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
        if (Visual.Brake) Visual.Brake->SetScalarParameterValue(TEXT("Light"),State.braking ? 9.7f : 0.42f);
        if (Visual.Tail) Visual.Tail->SetIntensity(State.braking ? 255.0f : 48.0f);
        Visual.Boost->SetVisibility(State.boosting && State.speed > 2);
        const bool Sliding = State.drift > 0.06 || State.impact > 0.23;
        const bool Spray = Motion && State.speed > 10 && (Sky == 1 || Sliding);
        Visual.Spray->SetVisibility(Spray);
        if (Spray)
        {
            const float Pressure = FMath::Clamp(static_cast<float>(State.speed-10)/46,0.0f,1.0f);
            auto* Mist = CastChecked<UMaterialInstanceDynamic>(Visual.Spray->GetMaterial(0));
            Mist->SetScalarParameterValue(TEXT("Opacity"),Pressure*(Sliding ? 0.47f : 0.18f));
        }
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

void FDriftScene::Camera(ADriftViewPawn& Pawn, const dg::View& View, bool Split, bool Motion, float Dt, int32 ChaseSlot)
{
    const auto Basis = FRotationMatrix::MakeFromXZ(Direction(View.target-View.position),Direction(View.up));
    Pawn.SetActorLocationAndRotation(Cm(View.position),Basis.ToQuat());
    int32 X = 0, Y = 0;
    if (auto* PC = Cast<APlayerController>(Pawn.GetController()))
    {
        PC->GetViewportSize(X,Y);
        // Keep a tailgater's bonnet out of this chase lens, not the other player's view.
        PC->HiddenPrimitiveComponents.RemoveAll([this](const TWeakObjectPtr<UPrimitiveComponent>& Component) {
            return !Component.IsValid() || Component->GetOwner() == Garage;
        });
        if (ChaseSlot >= 0)
        {
            for (int32 I = 0; I < Fleet.Num(); ++I)
            {
                if (I == ChaseSlot) continue;
                const auto* Pivot = Fleet[I].Pivot;
                const FVector Local = Basis.InverseTransformVector(Pivot->GetComponentLocation()-Pawn.GetActorLocation());
                if (Local.X < -270 || Local.X > 375 || FMath::Abs(Local.Y) > 156) continue;
                TArray<USceneComponent*> Parts;
                Pivot->GetChildrenComponents(true,Parts);
                for (auto* Item : Parts)
                    if (auto* Mesh = Cast<UProceduralMeshComponent>(Item)) PC->HiddenPrimitiveComponents.Add(Mesh);
            }
        }
    }
    const double Aspect = (Y > 0 && X > 0 ? static_cast<double>(X)/Y : 16.0/9.0) * (Split ? 0.5 : 1);
    const float Fov = static_cast<float>(std::atan(std::tan(View.verticalFov*dg::Tau/720.0) * Aspect)*720.0/dg::Tau);
    Pawn.Lens->SetFieldOfView(Dt > 0 ? FMath::FInterpTo(Pawn.Lens->FieldOfView,Fov,Dt,8.0f) : Fov);
    auto& Grade = Pawn.Lens->PostProcessSettings;
    const bool Night = Course == 2;
    Grade.bOverride_AutoExposureMethod = true;
    Grade.AutoExposureMethod = AEM_Manual;
    Grade.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
    Grade.AutoExposureApplyPhysicalCameraExposure = false;
    Grade.bOverride_AutoExposureBias = true;
    Grade.AutoExposureBias = Night ? 0.69f : Sky == 1 ? 0.25f : 0.02f;
    Grade.bOverride_ColorSaturation = true;
    Grade.ColorSaturation = FVector4(1,1,1,Night ? 0.87 : Sky ? 0.79 : 0.91);
    Grade.bOverride_ColorContrast = true;
    Grade.ColorContrast = FVector4(1,1,1,0.99);
    Grade.bOverride_ColorGamma = true;
    Grade.ColorGamma = FVector4(1,1,1,Night ? 1.085 : 1.045);
    Grade.bOverride_AmbientOcclusionIntensity = true;
    Grade.AmbientOcclusionIntensity = 0.79f;
    Grade.bOverride_AmbientOcclusionRadiusInWS = true;
    Grade.AmbientOcclusionRadiusInWS = true;
    Grade.bOverride_AmbientOcclusionRadius = true;
    Grade.AmbientOcclusionRadius = 92;
    Grade.bOverride_Sharpen = true;
    Grade.Sharpen = 0.34f;
    Grade.bOverride_MotionBlurAmount = true;
    Grade.MotionBlurAmount = Motion ? 0.21f : 0.0f;
    Grade.bOverride_BloomIntensity = true;
    Grade.BloomIntensity = Night ? 0.51f : 0.34f;
    Grade.bOverride_BloomThreshold = true;
    Grade.BloomThreshold = Night ? 0.62f : 1.21f;
    Grade.bOverride_VignetteIntensity = true;
    Grade.VignetteIntensity = 0.24f;
    Grade.bOverride_ScreenSpaceReflectionIntensity = true;
    Grade.ScreenSpaceReflectionIntensity = 100.0f;
    Grade.bOverride_ScreenSpaceReflectionQuality = true;
    Grade.ScreenSpaceReflectionQuality = Split ? 48.0f : 83.0f;
    Grade.bOverride_ScreenSpaceReflectionMaxRoughness = true;
    Grade.ScreenSpaceReflectionMaxRoughness = 0.58f;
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
