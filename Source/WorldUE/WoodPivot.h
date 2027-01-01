#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "WoodAxis.h"
#include "WoodPivotKit.h"
#include "WoodPivot.generated.h"

class AStudyCharacter;
class UBoxComponent;
class UPhysicsConstraintComponent;
struct FRoomDraw;
struct FStudyBuilder;
struct FWoodPivot;

UCLASS(NotBlueprintable,Transient)
class APlayerTimber final : public AActor
{
    GENERATED_BODY()
public:
    TWeakPtr<FWoodPivot> Mechanism;
    TWeakObjectPtr<UBoxComponent> Plank;
    TWeakObjectPtr<UPhysicsConstraintComponent> Hinge;
    TWeakObjectPtr<AActor> Rack,Spindle;
    virtual void Destroyed() override;
    virtual void NotifyHit(UPrimitiveComponent* Mine,AActor* Other,UPrimitiveComponent* Peer,
        bool SelfMoved,FVector Location,FVector Normal,FVector Impulse,const FHitResult& Hit) override;
};

struct FWoodPivot
{
    explicit FWoodPivot(AStudyCharacter& Owner);
    static bool Enabled();
    FWoodAxis Installed;
    TWeakObjectPtr<UPhysicsConstraintComponent> Bearing;
    void Snapshot(const TCHAR* Op)const;
    void NewDraft(){Pick();}
    bool NearReference(int32 Id)const;
    bool ConfirmRemoval=false;
    bool Drafting()const{return Draft.Post!=0;}
    bool Act(const FString& Id);
    bool Cancel();
    bool Reconnect();
    bool AttachSet(const FWoodAxis& Spec,FString& Why);
    double BalanceAxis(double Coil=0.,double Diameter=0.,double Ring=0.);
    double Inertia=0.;
    FVector HubUU()const{return Actual.Center;}
    FVector RootUU()const{return Actual.Base;}
    FQuat Stator()const{return Actual.Bind;}
    bool Paused()const{return BoundedSlow();}
    bool BoundedSlow()const;
    int32 OffsetAxis=0;
    bool Restore(const FWoodAxis& Spec,FString& Why);
    void Tick();
    bool Paint(FRoomDraw& D,FString& Title,FString& Guide,bool& Warn);
    void Hit(APlayerTimber*,UPrimitiveComponent* Other,const FVector& Location,const FVector& Normal,const FVector& Impulse);
    const FWoodAxisReading& Reading()const{return Values;}
    bool Active()const;
    bool Member(int Id)const;
    bool Panel(int Id)const;
    bool ClearFor(const FBox& Box)const;
    void Log(const TCHAR* Name,const TCHAR* Reason=TEXT("OK"))const;
private:
    struct FGeometry
    {
        FVector Center=FVector::ZeroVector,Pin=FVector::ZeroVector,Free=FVector::ZeroVector;
        FVector Base=FVector::ZeroVector;
        FVector Direction=FVector::ZeroVector,Line=FVector::UpVector,Hand=FVector::ZeroVector;
        bool FullTurn=false;
        FQuat Bind=FQuat::Identity;
        double Span=0.,Length=0.,Depth=0.;
    };
    AStudyCharacter& P;
    FStudyBuilder& B;
    TWeakObjectPtr<APlayerTimber> Leaf;
    FWoodAxisReading Values;
    FWoodAxis Draft;
    FGeometry Actual;
    FWoodBearingKit Kit;
    int Cursor=-1;
    uint32 SeatHits=0,PadHits=0;
    FVector LastSeat=FVector::ZeroVector,LastPad=FVector::ZeroVector;
    void SelectKind();
    void FitPart(int Which);
    void Withdraw();
    FString Toast;
    uint64 DraftSeq=0,ContactFrame=0;
    int32 FirstPick=0;
    double Until=0.,LastKick=-60.,LastHit=-60.,Peak=0.,MaxDrift=0.;
    bool Alert=false,Trace=false;
    void Say(const FString&,bool Error=false,double Duration=2.);
    void ResetDraft();
    void Pick();
    bool Pickable(int Id,bool AsBoard);
    bool Check(const FWoodAxis& Spec,FString& Why,bool CheckPlayer=true) const;
    bool Ready(const FWoodAxis& Spec,FString& Why) const;
    void SelectEdge();
    FGeometry Geometry(const FWoodAxis& Spec)const;
    bool Build(const FWoodAxis& Spec,FString& Why);
    bool Fix(FString& Why);
    void Push(int Sign,bool Light);
    void ReadState();
    UPhysicsConstraintComponent* MakeJoint(APlayerTimber* Actor,UBoxComponent* Body,UBoxComponent* Fixed,const FGeometry& G);
    void RegisterLink(const FWoodAxis& A,APlayerTimber* Actor,const FGeometry& G,UPhysicsConstraintComponent* Joint);
    void MoveStation(int Sign);
    bool CanReach(const FVector& Point)const;
};
