#pragma once
#include "CoreMinimal.h"
#include "InputCoreTypes.h"

struct FRoomUI;
struct FRoomDraw;
struct FMinimalViewInfo;
struct FDeskSession;
class UBoxComponent;
class UPrimitiveComponent;

// Integration contract for a moving conductor. Public IDs are one-based,
// matching the HUD. SampleMM is the actual world centre of the metal core.
struct FWireContact
{
    int32 PartId=0;
    FVector SampleMM=FVector::ZeroVector,ExtentMM=FVector::ZeroVector;
    FVector Axis=FVector::ZeroVector;
    double TravelMM=0.;
};

// An observer can read the present value on subscribe. One edge per actual
// change, including lift, cancel, history, restore, packing and teardown.
struct FDeskSignal
{
    bool Present=false, Dual=false, Protected=false, A=false, B=false;
    bool operator==(const FDeskSignal&) const = default;
};
DECLARE_MULTICAST_DELEGATE_OneParam(FOnDeskSignal,FDeskSignal);

// Dorm-only. No permanent world actors, wood IDs, room collision, or pawn moves.
struct FDeskPower
{
    TSharedPtr<FDeskSession> Session;
    FOnDeskSignal OnSignal;
    FOnDeskSignal OnWireSignal;
    FDeskSignal WireSignal() const {return RoomSignal;}
    bool ReadWireContact(FWireContact& Sample) const;
    bool PushFromContact(int32 PartId,const UBoxComponent* Driver,double DeltaMM);
    // Only the live timber actor's Chaos contact notification can offer an impact.
    void RecordImpact(int32 Wood,UBoxComponent* Driver,UPrimitiveComponent* Peer,
        const FVector& PointUU,const FVector& Normal,const FVector& Impulse);
    bool OnTimber(const FBox& Box) const;
    void BindRig(int Id,bool Free);
    void ExcludeCarried(const TSet<int>& Members,struct FCollisionQueryParams& Query)const;
    bool Equipped(int Id)const;
    bool MotorOn(int Id)const;
    bool Wiring() const;
    bool Zooming() const;
    void OpenWiring(FRoomUI& UI);
    bool WireKey(FKey K,bool Ctrl,bool Shift);
    void ReleaseGuide(FKey K);
    void CloseWiring();
    void ZoomView(FMinimalViewInfo& View) const;
    FDeskSignal Signal() const {return Last;}
    bool Editing() const;
    bool Unsaved() const;
    void Flush();
    void Retry();
    void Tick(FRoomUI& UI);
    void Open(FRoomUI& UI);
    void Close();
    void Stop();
    void Blur();
    void Camera(FMinimalViewInfo& View) const;
    void Paint(FRoomDraw& D) const;
    void Key(FKey K,bool Ctrl,bool Shift);
private:
    friend struct FDeskSession;
    friend struct FRoomWire;
    FDeskSignal Last;
    FDeskSignal RoomSignal;
    void Publish(FDeskSignal Next);
};
