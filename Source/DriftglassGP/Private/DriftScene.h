#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtrTemplates.h"
#include "Sim/Model.h"
#include "Sim/Synth.h"

class AActor;
class ADriftViewPawn;
class USceneComponent;
class UAudioComponent;
class UDirectionalLightComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class UProceduralMeshComponent;
class USoundWave;
class USoundWaveProcedural;
class UTexture2D;
class UWorld;

struct FDriftCar
{
    USceneComponent* Pivot = nullptr;
    UProceduralMeshComponent* Body = nullptr;
    USceneComponent* Wheels[4]{};
    UMaterialInstanceDynamic* Brake = nullptr;
    UProceduralMeshComponent* Boost = nullptr;
    UProceduralMeshComponent* Spray = nullptr;
    UPointLightComponent* Tail = nullptr;
    double Roll = 0;
};

class FDriftScene
{
public:
    bool Load(UWorld* World, FString& Error);
    void Release();
    void SetTrack(const dg::Track& Track, int32 Weather);
    void StartLights(int32 Count);
    void SplitBudget(bool Split);
    void SetCars(const std::vector<dg::Car>& Cars);
    void Move(const std::vector<dg::Car>& Cars, const dg::Track& Track, float DeltaSeconds, double Prediction, bool Motion);
    void Ghost(const dg::Track& Track, int32 Model, double Distance, double Offset, double Yaw, bool Visible);
    void Camera(ADriftViewPawn& Pawn, const dg::View& View, bool Split, bool Motion, float DeltaSeconds, int32 ChaseSlot);
    void Sound(const dg::Sound& Mix, int32 Song, bool Paused);
    dg::Synth Synth;

private:
    // Each component is owned and kept alive by its level actor. Assets loaded
    // outside those component graphs are rooted via TStrongObjectPtr.
    AActor* Background = nullptr;
    AActor* Garage = nullptr;
    AActor* Speakers = nullptr;
    UDirectionalLightComponent* Sun = nullptr;
    UAudioComponent* Music = nullptr;
    UAudioComponent* Effects = nullptr;
    USoundWaveProcedural* Stream = nullptr;
    TArray<TStrongObjectPtr<UMaterialInterface>> Materials;
    TArray<TStrongObjectPtr<USoundWave>> Tracks;
    TArray<TStrongObjectPtr<UTexture2D>> Skies;
    std::array<dg::Model, 3> Models;
    std::array<dg::Model, 4> Props;
    TArray<FDriftCar> Fleet;
    UMaterialInstanceDynamic* Signals[3]{};
    FDriftCar Phantom;
    int32 Course = -1, Sky = -1, CurrentSong = -1, GhostModel = -1;

    FDriftCar Car(int32 Model, int32 Paint, bool IsGhost);
    UProceduralMeshComponent* Part(AActor* Owner, USceneComponent* Parent, const dg::Part& Data,
        int32 Paint, bool Ghost, UMaterialInstanceDynamic*& Brake);
    void Surface(UProceduralMeshComponent* Component, const dg::Mesh& Data, int32 Index,
        int32 Material, dg::RGB Tint, float Metallic, float Roughness, float Light, float Opacity = 1.0f);
};
