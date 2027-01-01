#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "AmberContact.generated.h"

// Owns no collision. It lives and dies with the matching timber actor.
UCLASS()
class UAmberContact final : public UActorComponent
{
    GENERATED_BODY()
public:
    UAmberContact();
    bool Start(class UBoxComponent* InBody,bool Moving);
    void Refresh(bool Force=false);
    void TickComponent(float Dt,ELevelTick Type,FActorComponentTickFunction* Tick) override;
private:
    UPROPERTY() TObjectPtr<class UBoxComponent> Body;
    UPROPERTY() TObjectPtr<class UStaticMeshComponent> Mark;
    UPROPERTY() TObjectPtr<class UMaterialInstanceDynamic> Tint;
    UPROPERTY() TArray<TObjectPtr<class UMaterialInstanceDynamic>> Sides;
    FTransform Last;
    bool HadTransform=false;
    double LastReport=0;
};
