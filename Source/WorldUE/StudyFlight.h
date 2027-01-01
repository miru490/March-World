#pragma once

#include "CoreMinimal.h"

class UWorld;
class UStaticMesh;
class UMaterialInterface;
class UBoxComponent;
class UPrimitiveComponent;

// Builder owns the E01 triangle index. Emit only active, upward, horizontal
// triangles of this exact registered component, in world Unreal units.
void StudyFlightTops(UPrimitiveComponent* Base,
    TFunctionRef<void(const FVector&,const FVector&,const FVector&)> Visit);

// Game thread owner of one transient rigid. The builder retains its original
// immutable logical record. No world transaction is performed by this class.
class FStudyFlight
{
public:
    FStudyFlight();
    ~FStudyFlight();
    FStudyFlight(const FStudyFlight&) = delete;
    FStudyFlight& operator=(const FStudyFlight&) = delete;

    UBoxComponent* Start(UWorld* World, UStaticMesh* Cube, UMaterialInterface* Paint,
        const FBox& OriginalUU, int32 Id, const TMap<int32,UBoxComponent*>& Fixed, const FString& Dir);
    // Neither transition replaces the actor, component, shape or local axes.
    // A failed switch leaves the previous mode usable, including cancellation.
    bool Hold(bool bFail = false);
    bool Drop(bool bFail = false);
    bool Held() const;
    // Conservative estimate for the hand assist. A free release stays physical.
    static bool CoversTop(UPrimitiveComponent* Base, const FBox& FootprintUU, double TopUU);
    void Update();
    void TraceLegacy() const;
    void Stop();
    void YieldBody();
    UBoxComponent* Box() const;
    const FString& Name() const;
    bool Stable() const;
    bool Supported() const;
    int32 SupportId() const; // -1 study, positive wood, zero unknown
    double SupportZ() const; // UU, only defined if Supported()

private:
    struct FData;
    bool StartObserver(bool bFail);
    void StopObserver();
    void TraceSwitch(const TCHAR* Operation, bool bFail, bool bSucceeded) const;
    TUniquePtr<FData> Data;
};
