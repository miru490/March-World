#pragma once

#include "CoreMinimal.h"
#include "SceneRates.inl"

class UCameraComponent;
class UPrimitiveComponent;
class UStaticMeshComponent;
class UWorld;

// One registry per GameMode. The cooked scene, never an actor name or hit index,
// owns its mesh components. The registry maps source IDs in both directions.
class FDormScene final
{
public:
    static FDormScene* Get(UWorld* World);
    static void Camera(UCameraComponent* Eye);

    bool Init(UWorld* World);
    const SceneRates::FPart* Find(const UPrimitiveComponent* Component) const;
    UStaticMeshComponent* Component(const SceneRates::FPart& Part) const;
    bool Apply(uint64 Removed);
    void Highlight(uint64 Selected);

    bool InstallFinish(UWorld* World);
    void Lighting(int Environment,int Stage,float Reveal=1.f,float Veil=1.f);
    UStaticMeshComponent* Lookup(FName Id) const;
    class USkyLightComponent* Sky=nullptr;
    class UDirectionalLightComponent* Sun=nullptr;
    class UExponentialHeightFogComponent* Air=nullptr;
    TArray<class UPointLightComponent*> Lamps;
    TArray<class URectLightComponent*> TubeLights;
    class URectLightComponent* DeskReturn=nullptr;
    class URectLightComponent* WindowReturn=nullptr;
    class UPointLightComponent* Monitor=nullptr;
    class UPointLightComponent* Wash=nullptr;
    class UMaterialInstanceDynamic* Panel=nullptr;
    TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Caps;
    float CurrentBounce=.025f;
    int CurrentSky=-1,DisplayStage=-1;
    bool bReady = false;
    uint64 Gone = 0;

private:
    struct FSurface
    {
        TWeakObjectPtr<UStaticMeshComponent> Mesh;
        const SceneRates::FPart* Part = nullptr;
        FLinearColor Original;
        bool bShadow = false;
    };

    TSharedPtr<struct FDormStyle> Finishes;
    TMap<FName, FSurface> Surfaces;
    TMap<const UPrimitiveComponent*, const SceneRates::FPart*> ByComponent;
    uint64 Highlighted = 0;

    bool Paint(UWorld* World);
public:
    bool Intact() const;
};
