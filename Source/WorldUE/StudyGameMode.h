#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "KeyDeck.h"
#include "DormScene.h"
#include "StudyGameMode.generated.h"

UCLASS()
class AStudyController final : public APlayerController
{
    GENERATED_BODY()
public:
    virtual bool InputKey(const FInputKeyEventArgs& P) override;
    TSet<FKey> Swallowed,ControlKeys,EngineHeld;
};

UCLASS()
class AStudyGameMode final : public AGameModeBase
{
    GENERATED_BODY()

public:
    bool bHarbor=false;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> ContactShape;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> ContactInk;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> TimberFinish;
    UPROPERTY(Transient) TObjectPtr<UStaticMesh> TimberForm;
    FDormScene Scene;
    AStudyGameMode();
    FKeyDeck Deck;
    virtual void Tick(float Dt) override;
    virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
    virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;

    UStaticMesh* WoodMesh() const { return bHarbor?Cube.Get():TimberForm.Get(); }
    UMaterialInterface* WoodMaterial() const { return TimberFinish.Get(); }
    static const FVector SpawnPoint;
    static const FRotator InitialView;

private:
    // Hard references let the cooker include only the shapes used in the room.
    UPROPERTY()
    TObjectPtr<UStaticMesh> Cube;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> Paint;

    UPROPERTY(Transient)
    TObjectPtr<class APlayerStart> Start;
};

UCLASS()
class AStudyHUD final : public AHUD
{
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;
};
