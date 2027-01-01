#pragma once
#include "CoreMinimal.h"
#include "Components/BoxComponent.h"
#include "WoodAxis.h"
#include "WoodPivotKit.generated.h"

class APlayerTimber;
class UBodySetup;

struct FBearingBar
{
    FBox Bounds;
    uint32 Color=0;
    FQuat Rotation=FQuat::Identity;
    bool Spherical=false;
};

// The builder and ledger keep their UBoxComponent interface and original
// dimensions. The solver receives one compound body, including every collar
// wall. The visual mesh and number of timber entries stay unchanged.
UCLASS(NotBlueprintable,Transient)
class UBearingTimberBox final : public UBoxComponent
{
    GENERATED_BODY()
public:
    void Relieve(int Axis,int Face,double Depth);
    void ConfigureCompound(const FBox& Board,const TArray<FBearingBar>& Additions);
    virtual UBodySetup* GetBodySetup() override;
    virtual FBoxSphereBounds CalcBounds(const FTransform& LocalToWorld) const override;
private:
    UPROPERTY(Transient) TObjectPtr<UBodySetup> Compound;
    FBox Extended=FBox(ForceInit);
};

// Fitting geometry in world UU at installation. All sizes are derived from
// this particular pair of original pieces and their overlapping height.
struct FWoodBearingKit
{
    TArray<FBearingBar> Moving,Seats;
    FVector Low=FVector::ZeroVector,High=FVector::ZeroVector,Pin=FVector::ZeroVector,Reference=FVector::ZeroVector;
    double Radius=0.,Play=0.,SleeveHalf=0.,ShaftHalf=0.;
    bool Layout(const FWoodAxis& Spec,const FBox& Post,const FBox& Board);
    bool Clear(UWorld* World,AActor* Old,UBoxComponent* Post,UBoxComponent* Board)const;
    bool Install(APlayerTimber* Actor,const FWoodAxis& Spec,const FVector& Center)const;
    int Engaged(const FWoodAxis& Spec,const FTransform& Body,const FVector& Center)const;
    static void Grip(UBoxComponent* Body,const FVector& LocalGrip,const FVector& Normal,double Depth,double Width,double Length);
};
