#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MechBench.generated.h"

class AStudyCharacter;
class UPhysicsConstraintComponent;
class UProceduralMeshComponent;
struct FMinimalViewInfo;
struct FRoomDraw;

// Contact events describe what the physics solver actually hit. The component
// and this actor are used by both the pinned and the free rigid body.
UCLASS(NotBlueprintable,Transient)
class AMechLeaf final : public AActor
{
    GENERATED_BODY()
public:
    virtual void NotifyHit(UPrimitiveComponent* Mine,AActor* Other,UPrimitiveComponent* Peer,
        bool SelfMoved,FVector Location,FVector Normal,FVector Impulse,const FHitResult& Hit) override;
    uint32 Touches=0;
    uint32 HitCounts[6]{};
    double Recent[6]{};
    FVector LastPoint=FVector::ZeroVector;
    FVector HitPoints[6]{};
    // Same local millimetre boxes from which the solver hulls were cooked.
    // Only the independent coverage check reads this list.
    TArray<FBox> AuditBoxes;
    TWeakObjectPtr<UProceduralMeshComponent> Hull;
    TWeakObjectPtr<UPhysicsConstraintComponent> Hinge;
};

// Millimetres in the real dorm, signed yaw in degrees. Snapshot only:
// possible future sensor users never need to take ownership of a body.
struct FMechReading
{
    FVector CenterMM=FVector::ZeroVector;
    FVector AxisMM=FVector::ZeroVector;
    FVector ContactMM=FVector::ZeroVector;
    FVector LowerMM=FVector::ZeroVector,UpperMM=FVector::ZeroVector;
    FVector PinMM=FVector::ZeroVector,BlockMM=FVector::ZeroVector;
    FVector ContactByKindMM[6]{};
    FQuat LeafRotation=FQuat::Identity;
    double Swing=0.,Rate=0.,Runout=0.,Tilt=0.;
    // Contacts is the latest 0.12 s event window. SinceJig is the full
    // event history. Index order is axle, wood, pawn, end stop, seat, other.
    uint32 Contacts=0,SinceJig=0;
    int Side=0,PinSide=0,LowerSide=0,UpperSide=0;
    // Engaged bits describe the measured lower (1) and upper (2) bore fit.
    // They never install a joint or drive the simulation.
    int Engaged=0;
    bool Paired=false,Mechanical=false,Released=false,LiveJoint=false,Blocked=false,HasBlock=false,Open=false;
    bool Hatch=false,Passed=false,ThroughHatch=false;
};

struct FMechBench
{
    explicit FMechBench(AStudyCharacter& Character);
    bool Press(FKey Key);
    bool Filter(const FString& Action) const;
    void Step(float Dt);
    void Camera(FMinimalViewInfo& Camera) const;
    void Paint(FRoomDraw& D) const;
    void Shutdown();
    bool Active()const{return Running;}
    const FMechReading& Reading() const {return Values;}
    AStudyCharacter& Player;
private:
    bool Running=false,Physical=false,Live=false,FramePicked=false,LeafPicked=false;
    bool SideChosen=false,Hatch=false,Trace=false,HasCrossed=false,Separated=false;
    bool Crossing=false,HatchCross=false,ViaHatch=false;
    int Cursor=-1,Side=-1,Lower=0,Upper=0,Pin=0,View=0,StopIndex=1,KickCount=0;
    uint32 BlockStart=0;
    double LastKick=-5.,ToastUntil=0.,PeakAngle=0.,PeakRunout=0.,KickPeak=0.;
    int64 StartStock=0;
    int StartCount=0;
    uint64 StartRemoved=0;
    FVector PreviousFeet=FVector::ZeroVector;
    FTransform PreviousPanel=FTransform::Identity;
    double PreviousRadius=0.,PreviousHalf=0.;
    int SweepSamples=0;
    double WorstBlock=0.,WorstPawn=0.;
    bool SampleValid=false;
    FMechReading Values;
    FString Message;
    TWeakObjectPtr<AActor> Frame;
    TWeakObjectPtr<UPrimitiveComponent> Post;
    TWeakObjectPtr<AMechLeaf> Leaf;
    TWeakObjectPtr<AActor> Shaft,Obstruction;
    bool Enter();
    bool ToStart();
    void Leave();
    void ClearKit();
    bool FitSite() const;
    bool Rebuild(bool WithBlock);
    bool Fixtures();
    bool MakeLeaf();
    bool FitPin();
    bool Release();
    bool FreeOfPlayer(const FVector& Center,const FVector& Dimensions)const;
    bool AddStop();
    void RemoveStop();
    void Push(bool Opening);
    void Detach();
    void Note(const FString& Text,float For=1.65f);
    void Log(const TCHAR* Why) const;
    void ReadState();
    void AuditSweeps();
};
