#include "StudyBuilder.h"
#include "StudyCharacter.h"
#include "StudyUnits.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"

namespace
{
    constexpr double PerMM = StudyUnits::UUPerCm / 10.;
    bool TraceWood()
    {
#if UE_BUILD_SHIPPING
        return false;
#else
        static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("WorldTrace"));
        return bEnabled;
#endif
    }

    FString Triple(const FVector& V)
    {
        return FString::Printf(TEXT("%.6f,%.6f,%.6f"), V.X / PerMM, V.Y / PerMM, V.Z / PerMM);
    }
}

int64 FStudyBuilder::Measure() const
{
    int64 Used = AwayMM3;
    for (const auto& Entry : Parts)
    {
        const FPart& Part = Entry.Value;
        check(Part.Body.IsValid() && Part.Body->IsRegistered());
        check(Part.VolumeMM3 == int64(Part.Size.X) * Part.Size.Y * Part.Size.Z);
        Used += Part.VolumeMM3;
    }
    return Used;
}

void FStudyBuilder::Close(AStudyCharacter& Player, const TCHAR* Why)
{
    ClearScenePreview();
    bWholeChair=false;
    CloseNumber(Why);
    ClearMeasure();
    DropEdges();
    EndPlan(Player, Why);
    CancelDesign(Player, Why);
    LeaveSelection(Player, Why);
    DesignMessage.Reset();
    DesignDetail.Reset();
    bActive = bCanPlace = bCanRecycle = false;
    Notice.Reset();
    Target.Reset();
    TargetId = 0;
    Preview = FBox(ForceInit);
    HitDistanceMM = AnchorDistanceMM = -1.;
    Record(Player, Why, TEXT("Mode"), 0, SizeMM, Preview, BalanceMM3, Count);
}

void FStudyBuilder::Record(const AStudyCharacter& Player, const TCHAR* Action, const FString& Result,
                           int32 Id, FIntVector Size, const FBox& Bounds, int64 Before, int32 PriorCount)
{
    if (!TraceWood()) return;
    Audit();
    ++Serial;
    UE_LOG(LogTemp, Display, TEXT("WoodEvent n=%d action=%s result=%s id=%d size=%d,%d,%d pos=%s volume=%lld edit=%d,%d,%d target=%d scale=%.9f before=%lld after=%lld used=%lld oldcount=%d count=%d snap=%d active=%d hit=%.6f anchor=%.6f reach=%.6f nearpoint=%s contact=%s align=%d,%d,%d face=%d eye=%s lo=%s hi=%s"),
        Serial, Action, *Result, Id, Size.X, Size.Y, Size.Z, Bounds.IsValid ? *Triple(Bounds.GetCenter()) : TEXT("none"),
        int64(Size.X) * Size.Y * Size.Z, SizeMM.X, SizeMM.Y, SizeMM.Z, TargetId, Player.GetBodyScale(),
        Before, BalanceMM3, Measure(), PriorCount, Count, int(bSnap), int(bActive), HitDistanceMM, AnchorDistanceMM,
        3500. * Player.GetBodyScale(), HitDistanceMM >= 0 ? *Triple(HitPoint) : TEXT("none"),
        AnchorDistanceMM >= 0 ? *Triple(AnchorPoint) : TEXT("none"),
        Flush.X, Flush.Y, Flush.Z, (Face+1)*FaceSign, *Triple(Player.GetPawnViewLocation()),
        Bounds.IsValid ? *Triple(Bounds.Min) : TEXT("none"), Bounds.IsValid ? *Triple(Bounds.Max) : TEXT("none"));
    TraceState(Player, TEXT("Action"));
}

void FStudyBuilder::TraceState(const AStudyCharacter& Player, const TCHAR* Event) const
{
    if (!TraceWood()) return;
    if (bActive && !bSelecting && !PlanSlot)
        UE_LOG(LogTemp, Display, TEXT("Joint n=%d tag=%s face=%d align=%d,%d,%d hit=%s joint=%s lo=%s hi=%s"),
            Serial, Event, (Face+1)*FaceSign, Flush.X, Flush.Y, Flush.Z, *Triple(HitPoint), *Triple(AnchorPoint),
            Preview.IsValid ? *Triple(Preview.Min) : TEXT("none"), Preview.IsValid ? *Triple(Preview.Max) : TEXT("none"));
    const FVector Feet = Player.GetActorLocation() - FVector::UpVector * Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const int32 Standing = Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Cast<UPrimitiveComponent>(Player.GetMovementBaseObject())));
    UE_LOG(LogTemp, Display, TEXT("WoodState n=%d tag=%s active=%d axis=%d step=%d edit=%d,%d,%d snap=%d scale=%.9f stock=%lld count=%d base=%d feet=%s grounded=%d eye=%s aim=%d ok=%d recycle=%d reason=%s preview=%s hit=%.6f anchor=%.6f reach=%.6f mode=%s sel=%s group=%d offset=%d,%d,%d valid=%d why=%s seq=%lld nextgroup=%d moveaxis=%d movestep=%d next=%d plan=%d planok=%d planreason=%s plansnap=%d planseq=%lld"),
        Serial, Event, int(bActive), Axis+1, StepMM, SizeMM.X, SizeMM.Y, SizeMM.Z, int(bSnap),
        Player.GetBodyScale(), BalanceMM3, Count, Standing, *Triple(Feet),
        int(Player.GetCharacterMovement()->IsMovingOnGround()), *Triple(Player.GetPawnViewLocation()),
        TargetId, int(bCanPlace), int(bCanRecycle), bActive && !Reason.IsEmpty() ? *Reason : TEXT("Off"),
        Preview.IsValid ? *Triple(Preview.GetCenter()) : TEXT("none"), HitDistanceMM, AnchorDistanceMM, 3500.*Player.GetBodyScale(),
        ModeName(), *SelectionText(), SelectedGroup(), Offset.X, Offset.Y, Offset.Z, int(bValidMove),
        bMoving ? *MoveReason : TEXT("Off"), Sequence, NextGroup, MoveAxis+1, MoveStep, NextId,
        PlanSlot, int(PlanSlot && bCanPlace), PlanSlot ? *Reason : TEXT("Off"), int(bPlanSnap), Plans.Sequence);
    if (FCString::Strcmp(Event, TEXT("State")) == 0) return;
    for (const auto& Entry : Parts)
    {
        const FPart& P = Entry.Value;
        const UBoxComponent* Body = P.Body.Get();
        if (!Body) continue;
        FString Neighbours;
        for (const int32 Other : P.Neighbours)
        {
            if (!Neighbours.IsEmpty()) Neighbours += TEXT(",");
            Neighbours += FString::FromInt(Other);
        }
        UE_LOG(LogTemp, Display, TEXT("WoodPart n=%d tag=%s id=%d serial=%u size=%d,%d,%d pos=%s physical=%s volume=%lld root=%d links=%s scale=%.9f group=%d"),
            Serial, Event, Entry.Key, Body->GetUniqueID(), P.Size.X, P.Size.Y, P.Size.Z, *Triple(Body->GetComponentLocation()),
            *Triple(2.*Body->GetScaledBoxExtent()), P.VolumeMM3, int(P.bFoundation),
            Neighbours.IsEmpty() ? TEXT("none") : *Neighbours, Player.GetBodyScale(), P.Group);
    }
}
