#pragma once
#include "CoreMinimal.h"

class FDormScene;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

// A visible finish refers to one immutable registry part. The original
// component remains the only contact surface, item identity and cost owner.
struct FDormStyle
{
    bool Install(FDormScene& Scene);
    void SetLight(int32 Sky,int32 Display,float Bounce);
    bool Signal(int32 Sky,int32 Stage,float RevealState);
    void Toggle(uint64 Mask,uint64 Changed);
    void Select(uint64 Highlighted);
    bool Check(uint64 Removed) const;
private:
    struct FApplied
    {
        FName Id;
        uint64 Mask;
        bool Cast;
        TWeakObjectPtr<UStaticMeshComponent> Original,View;
        TWeakObjectPtr<UMaterialInstanceDynamic> Material;
        FLinearColor Tint;
    };
    TArray<FApplied> All;
    TWeakObjectPtr<UStaticMeshComponent> EntryArt;
    TArray<TWeakObjectPtr<class URectLightComponent>> StudyLamps;
    TWeakObjectPtr<class URectLightComponent> SignalLight;
    TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Reflective;
    float CurrentSignal=-1.f;
    int32 SignalSky=-1;
    uint64 Selection=0;
    float Soft=.02f;
};
