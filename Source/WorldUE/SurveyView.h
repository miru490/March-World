#pragma once
#include "CoreMinimal.h"

class AStudyCharacter;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FMinimalViewInfo;

// Only the render view moves. The logical eyes, control direction, feet and sound
// listener are shared by both perspectives. No alternate input or physics pawn.
struct FSurveyView
{
    TSharedPtr<struct FMarchPlayer> March;
    int32 Gesture=0;
    double GestureTime=0., GestureWeight=0.;
    bool Releasing=false;
    void AdvanceGesture(float Dt,bool Interrupt,bool Trace);
    bool Active=false, Visible=false, Ready=false, Failed=false;
    bool Compressed=false, Corner=false, Obscured=false;
    double LockMM=0, DistanceMM=0, Arm=-1, Shoulder=1., Zoom=0.;
    int32 CloseSteps=0;
    double Framing=0.;
    double FaceYaw=0., LastYaw=0., Phase=0., Speed=0., Air=0., Landing=0.;
    double Lane=1., LockHeightMM=0., Time=0., LastZ=0., Lean=0.;
    double LastRatio=1., HintUntil=0.;
    bool Grounded=true, PoseReady=false, OnKey=false;
    FBox KeySurface=FBox(ForceInit);
    uint64 CameraFrame=0;
    FVector Marker=FVector::ZeroVector, Sole=FVector::ZeroVector, LastFoot=FVector::ZeroVector;
    FString Status;
    void Reset();
    bool Control(AStudyCharacter& P,const FString& Name);
    void Solve(AStudyCharacter& P,float Dt,FMinimalViewInfo& View,bool Trace);
    void Pose(AStudyCharacter& P,float Dt,bool Show,bool Trace);
    void Build(AStudyCharacter& P);
    void Paint(AStudyCharacter& P,struct FRoomDraw& Draw,bool Reticle);
};
