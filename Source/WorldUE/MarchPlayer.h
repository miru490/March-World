#pragma once
#include "CoreMinimal.h"
class AStudyCharacter;
class UProceduralMeshComponent;
class UMaterialInstanceDynamic;
struct FSurveyView;

// March Full10, scene 01. Skinning consumes the evaluated bind mesh in millimetres.
// The render-only components have no overlaps or physics bodies. The existing ACharacter owns all physical state.
struct FMarchPlayer
{
 struct FPoint { FVector3f Position, Normal; uint8 RGBA[4], Joint[4]; float Weight[4]; };
 TArray<FPoint> Rest;
 TArray<uint8> Volume;
 TArray<FVector> V,N;
 TArray<int32> Indices;
 TWeakObjectPtr<UProceduralMeshComponent> Model;
 TWeakObjectPtr<UProceduralMeshComponent> Attached[16];
 FVector Pivot[16]{};
 FVector Pads[2]{};
 FVector IrisRest=FVector::ZeroVector, EyesWorld=FVector::ZeroVector;
 double ScaleToBody=1.;
 FVector3f Locks[4]{}; // trailing hair, face curls, parka hem, pleats
 FVector3f Drift[4]{};
 double LastTime=-1.;
 bool bProbe=false;
 FVector LastDirection=FVector::ForwardVector;
 static double SideAmount(const FVector& Direction,bool Working)
 {
  return Working?FMath::SmoothStep(.23,.95,FMath::Abs(Direction.Y)):0.;
 }
 static double Cycle(double Side){return 1675.*(1.-.21*Side);}
 double MinX[2]={0,0}, MaxX[2]={0,0};
 bool Start(AStudyCharacter& P,UMaterialInstanceDynamic*& Paint);
 void Show(bool Visible);
 void Apply(AStudyCharacter& P, const FSurveyView& S,const FQuat& Facing,double U,
   const FVector& LocalTravel,double Rise,double Turn,bool UseTool,bool Title,bool Trace);
 bool Covers(FVector From,FVector To,bool Exact) const;
};
