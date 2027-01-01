#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "DormGlass.generated.h"

class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;
class FDormScene;

// A narrow off-axis frustum for a real plane. One live room only. No viewport
// compositing, no player cloning and no additional contact or selection shape.
UCLASS()
class UDormGlass final : public UActorComponent
{
    GENERATED_BODY()
public:
    UDormGlass();
    bool Start(FDormScene& Scene, int32 Plane);
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* Function) override;
    virtual void EndPlay(const EEndPlayReason::Type Why) override;
private:
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Finish;
    UPROPERTY(Transient) TObjectPtr<USceneCaptureComponent2D> Camera;
    UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Buffer;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Host;
    FVector Normal=FVector::ForwardVector,Across=FVector::RightVector;
    FVector Center=FVector::ZeroVector,LastEye=FVector::ZeroVector;
    double HalfWidth=1.,HalfHeight=1.,End=0.;
    double Next=0.,LastUpdate=0.;
    int32 Code=0,Requests=0;
    float LastMix=0.f;
    bool Trace=false,Visible=false;
};
