#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/Pawn.h"
#include "DriftGame.generated.h"

class FDriftSession;
class UCameraComponent;

UCLASS()
class DRIFTGLASSGP_API ADriftViewPawn final : public APawn
{
    GENERATED_BODY()
public:
    ADriftViewPawn();

    UPROPERTY(VisibleAnywhere, Category="Driving")
    TObjectPtr<UCameraComponent> Lens;
};

UCLASS()
class DRIFTGLASSGP_API ADriftGameMode final : public AGameModeBase
{
    GENERATED_BODY()
public:
    ADriftGameMode();
    void BeginPlay() override;
    void Tick(float DeltaSeconds) override;
    void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    TSharedPtr<FDriftSession> Session;
};

UCLASS()
class DRIFTGLASSGP_API ADriftHUD final : public AHUD
{
    GENERATED_BODY()
public:
    void DrawHUD() override;
};
