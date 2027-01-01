#pragma once

#include "CoreMinimal.h"

class UBoxComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UTextRenderComponent;
class UWorld;

// Local logical mm are measured forward and right from the unpressed M cap.
namespace DormKeys
{
    bool TravelBox(const FBox& BoxUU);
    constexpr double Pitch=19., Top=753., Stroke=1.4;
    inline FVector At(double DX,double DY,double DZ)
    {
        return FVector(-2129.-DX,-978.-DY,Top+DZ);
    }
    inline FBox ShellMM()
    {
        return FBox::BuildAABB(At(1.75*Pitch,2.75*Pitch,-5.5),FVector(64.,225.5,.5));
    }
}

// Coordinates are world mm. Center always describes the unpressed pose.
// Registered components are owned by the scene actor for the life of the room.
struct FKeyCap
{
    FString Id, Label;
    FVector Center = FVector::ZeroVector, Size = FVector::ZeroVector;
    UBoxComponent* Box = nullptr;

    UMaterialInstanceDynamic* Skin = nullptr;
    uint32 Finish = 0;
    bool bLit = false;
    bool bDark = false;
    int32 Row = 0;
};

struct FKeyDesign
{
    TArray<FKeyCap> Keys;
    void Build(UWorld* World, UStaticMesh* Cube, UMaterialInterface* Paint, bool Full);
    void Travel(int32 Index, double DepthMM, bool Lit);
    void Power(bool On);

private:
    UMaterialInstanceDynamic* Lamp = nullptr;
    bool bLightGreen = false;
};
