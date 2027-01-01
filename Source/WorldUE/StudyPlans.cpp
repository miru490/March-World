#include "StudyBuilder.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "StudyWood.h"
#include "StudyUnits.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"

namespace
{
    constexpr double PlanMM = StudyUnits::UUPerCm/10.;
    FString PlanPoint(const FVector& V)
    {
        return FString::Printf(TEXT("%.9f,%.9f,%.9f"), V.X/PlanMM,V.Y/PlanMM,V.Z/PlanMM);
    }

}

FStudyPlanPart FStudyBuilder::PlanMember(int32 Id) const
{
    const FPart& Part = Parts.FindChecked(Id);
    const FVector At = Part.Box.GetCenter();
    return {Part.Size,StudyUnits::ToNanometres(At.X),StudyUnits::ToNanometres(At.Y),StudyUnits::ToNanometres(At.Z)};
}

int32 FStudyBuilder::FootId() const
{
    int32 Best = 0;
    for (int32 Id : Selection)
        if (!Best || FStudyPlanStore::Less(PlanMember(Id),PlanMember(Best))) Best = Id;
    return Best;
}

void FStudyBuilder::PlanLog(AStudyCharacter& Player, int32 Slot, const TCHAR* Action, const FString& Result,
    double Start, int64 Before, int32 OldId, int32 OldGroup)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))) return;
    const FStudyPlan* Plan = Slot==Temporary?&Clipboard:Slot >= 7 && Slot <= 9 ? &Plans.Slots[Slot-7] : nullptr;
    ++Serial;
    UE_LOG(LogTemp,Display,TEXT("PlanEvent n=%d action=%s result=%s slot=%d seq=%lld worldseq=%lld digest=%s cost=%lld pieces=%d before=%lld stock=%lld count=%d oldnext=%d next=%d oldgroup=%d nextgroup=%d sel=%s group=%d foot=%d scale=%.9f eye=%s aim=%d hit=%.9f nearpoint=%s anchor=%.9f contact=%s reach=%.9f snap=%d ms=%.6f %s"),
        Serial,Action,*Result,Slot,Plans.Sequence,Sequence, Plan && !Plan->Digest.IsEmpty()?*Plan->Digest:TEXT("none"),
        Plan?Plan->Cost:0LL,Plan?Plan->Parts.Num():0,Before,BalanceMM3,Count,OldId,NextId,OldGroup,NextGroup,
        *SelectionText(),SelectedGroup(),FootId(),Player.GetBodyScale(),*PlanPoint(Player.GetPawnViewLocation()),TargetId,
        HitDistanceMM,*PlanPoint(HitPoint),AnchorDistanceMM,*PlanPoint(AnchorPoint),ReachMM,int(bPlanSnap),
        (FPlatformTime::Seconds()-Start)*1000.,*TransformInfo());
    TraceState(Player,TEXT("Action"));
}

void FStudyBuilder::EndPlan(AStudyCharacter& Player, const TCHAR* Why)
{
    if (!PlanSlot) return;
    const int32 Slot = PlanSlot;
    PlanSlot = 0;
    bPlanFresh = bCanPlace = false;
    Candidate.Reset();
    PlanBoxes.Reset();
    PlanExtent.Reset();
    DesignMessage.Reset();
    Notice.Reset();
    UE_LOG(LogTemp,Display,TEXT("PlanEnd slot=%d reason=%s"), Slot,Why);
    PlanLog(Player,Slot,TEXT("Cancel"),TEXT("Cancelled"),FPlatformTime::Seconds(),BalanceMM3,NextId,NextGroup);
    Clipboard={};
    ResetTransform();
}

bool FStudyBuilder::HandlePlan(AStudyCharacter& Player, FKey Key)
{
    const double Start = FPlatformTime::Seconds();
    const int32 Slot = Key == EKeys::Seven ? 7 : Key == EKeys::Eight ? 8 : Key == EKeys::Nine ? 9 : 0;
    const int64 Before = BalanceMM3;
    const int32 Id = NextId, Group = NextGroup;
    auto Log = [&](const TCHAR* Action,const FString& Response)
    {
        PlanLog(Player,Slot,Action,Response,Start,Before,Id,Group);
        return true;
    };
    if (bMoving) return false;
    if (Key==EKeys::MiddleMouseButton && bSelecting && Prompt==EPrompt::Idle)
    {
        Update(Player,0);
        const auto* Focus=Parts.Find(TargetId);
        if(!Focus){Message(TEXT("请走近并对准自己的木件"));return Log(TEXT("Copy"),TEXT("Sight"));}
        if(!SelectedGroup())
        {
            if(Selection.Num()>1 || (Selection.Num() && !Selection.Contains(TargetId)))
            { Message(TEXT("请先选中一个完整组合，或只对准单件"));return Log(TEXT("Copy"),TEXT("Choose")); }
            LeaveSelection(Player,TEXT("Sample"));
            return HandleDesign(Player,Key);
        }
        if(!Selection.Contains(TargetId)){Message(TEXT("对准所选组合后按中键"));return Log(TEXT("Copy"),TEXT("Sight"));}
        FStudyPlan Copy;
        for (int Member:Selection) Copy.Parts.Add(PlanMember(Member));
        FString Error;
        if(!FStudyPlanStore::Normalize(Copy,Error)){Message(TEXT("请先选中完整组合"));return Log(TEXT("Copy"),TEXT("InvalidGroup"));}
        LeaveSelection(Player,TEXT("Copy"));
        Clipboard=MoveTemp(Copy);
        PlanSlot=Temporary;
        bPlanSnap=bSnap;
        ResetTransform();
        DesignMessage.Reset();
        RefreshPlan(Player,true);
        PlanLog(Player,Temporary,TEXT("Copy"),TEXT("Preview"),Start,Before,Id,Group);
        return true;
    }
    // A confirmation consumes the key that cancels it, including clicks.
    if (Prompt != EPrompt::Idle && (bSelecting || SelectedSlot >= 7 || Slot))
    {
        if (!Slot || (SelectedSlot && SelectedSlot != Slot) || (Prompt == EPrompt::SavePick && !bSelecting))
        {
            CancelDesign(Player,*Key.ToString());
            return Key != EKeys::B;
        }
        const bool Clear = Prompt == EPrompt::ClearPick || Prompt == EPrompt::Clear;
        const bool Confirm = Prompt == EPrompt::Overwrite || Prompt == EPrompt::Clear;
        const TCHAR* Action = Clear ? TEXT("Delete") : TEXT("Save");
        Prompt = EPrompt::Idle;
        SelectedSlot = 0;
        if (Plans.bReadOnly)
        {
            DesignFeedback(TEXT("图纸只读，原文件已保护"),{},true);
            return Log(Action,TEXT("ReadOnly"));
        }
        FStudyPlan Draft;
        FString Error;
        if (!Clear)
        {
            const int32 Selected = SelectedGroup();
            int32 Total = 0;
            for (const auto& Item : Parts)
                if (Item.Value.Group == Selected && Selected) ++Total;
            for (int32 Item : Selection)
                if (Selected && GroupOf(Item)==Selected) Draft.Parts.Add(PlanMember(Item));
            if (!Selected || Draft.Parts.Num()!=Selection.Num() || Total!=Selection.Num() ||
                !FStudyPlanStore::Normalize(Draft,Error))
            {
                DesignFeedback(TEXT("需要选中一个完整组合"),{},true);
                return Log(Action,TEXT("InvalidGroup"));
            }
        }
        const FStudyPlan& Previous = Plans.Slots[Slot-7];
        if (Previous.Parts == Draft.Parts)
        {
            DesignFeedback(Clear ? TEXT("图纸槽已经为空") : TEXT("结构相同，保留原图纸"));
            return Log(Action,TEXT("Unchanged"));
        }
        if (!Confirm && !Previous.Parts.IsEmpty())
        {
            SelectedSlot = Slot;
            Prompt = Clear ? EPrompt::Clear : EPrompt::Overwrite;
            DesignFeedback(FString::Printf(TEXT("再按 %d %s图纸 · 已建作品保留"),Slot,Clear ? TEXT("删除") : TEXT("覆盖")),
                FString::Printf(TEXT("%s mm  ·  %d 件  ·  %lld mm³  ·  Esc 取消"),*Card(Slot).Dims,Previous.Parts.Num(),Previous.Cost));
            return Log(Action,TEXT("Confirm"));
        }
        if (false || !Plans.Save(Slot-7,Draft,Error))
        {
            DesignFeedback(TEXT("图纸未保存 · 原槽位保留"), TEXT("检查写入权限后再试"),true);
            return Log(Action,TEXT("WriteFailed"));
        }
        DesignFeedback(Clear ? FString::Printf(TEXT("已删除图纸 %d · 已建作品保留"),Slot) :
            FString::Printf(TEXT("图纸已保存   /   %d"),Slot),
            Clear ? FString() : FString::Printf(TEXT("%d 件    ·    %s    ·    C 返回建造"), Draft.Parts.Num(),*Volume(Draft.Cost)));
        return Log(Action,Clear ? TEXT("Deleted") : TEXT("Saved"));
    }
    if (bSelecting)
    {
        if (Key == EKeys::P)
        {
            if (!SelectedGroup())
            {
                DesignFeedback(Selection.Num()==1 ? TEXT("单件请在普通建造用 P 存到 4–6") :
                    Selection.IsEmpty() ? TEXT("请先选中组合") : TEXT("先按 X 成组，再按 P 存图"),{},true);
                return Log(TEXT("Save"),TEXT("NeedGroup"));
            }
            Prompt = EPrompt::SavePick;
            DesignFeedback(TEXT("保存图纸   /   选择 7、8 或 9"),TEXT("保留组合与原件    ·    P 取消"));
            return Log(TEXT("Save"),TEXT("Waiting"));
        }
        return false;
    }
    if (Slot)
    {
        const FStudyPlan& Plan = Plans.Slots[Slot-7];
        if (Plan.Parts.IsEmpty())
        {
            EndPlan(Player,TEXT("Empty"));
            DesignFeedback(FString::Printf(TEXT("图纸 %d   /   空槽"),Slot));
            Update(Player,0);
            return Log(TEXT("Call"),TEXT("Empty"));
        }
        if (!PlanSlot) bPlanSnap = bSnap;
        Clipboard={};
        PlanSlot = Slot;
        ResetTransform();
        Notice.Reset();
        DesignMessage.Reset();
        RefreshPlan(Player,true);
        return Log(TEXT("Call"),TEXT("Preview"));
    }
    if (!PlanSlot) return false;
    if (Key == EKeys::RightMouseButton || Key == EKeys::B || Key == EKeys::C)
    {
        EndPlan(Player,*Key.ToString());
        Update(Player,0);
        return Key == EKeys::RightMouseButton;
    }
    if (Key == EKeys::V) return false;
    if (Key==EKeys::G || Key==EKeys::Z || Key==EKeys::H || Key==EKeys::Y)
    {
        Notice.Reset();
        if (Key==EKeys::G) bPlanSnap = !bPlanSnap;
        else if (Key==EKeys::Z) Turn = (Turn+1)%4;
        else
        {
            int32& Side = Align[Key==EKeys::H ? 0 : 1];
            Side = Side==0 ? 1 : Side>0 ? -1 : 0;
        }
        RefreshPlan(Player,true);
        PlanLog(Player,PlanSlot,*Key.ToString(),Reason,Start,Before,Id,Group);
        return true;
    }
    if (Key == EKeys::LeftMouseButton)
    {
        RefreshPlan(Player,true);
        const bool Placed = bCanPlace && InstallPlan(Player);
        const FString Answer = Placed ? FString(TEXT("Placed")) : bCanPlace ? FString(TEXT("CreateFailed")) : Reason;
        if (Placed) Message(FString::Printf(TEXT("已建成组合 %d   ·   %s"),Group,*Volume(Before-BalanceMM3)));
        else Message(bCanPlace ? TEXT("建造失败，未扣料") : Status);
        PlanLog(Player,PlanSlot,TEXT("Place"),Answer,Start,Before,Id,Group);
        if (Placed) Commit(Player,PlanSlot==Temporary?TEXT("复制"):TEXT("图纸"),CurrentPlan().Parts.Num());
        RefreshPlan(Player,true);
    }
    return true;
}

void FStudyBuilder::RefreshPlan(AStudyCharacter& Player, bool bForce)
{
    const FVector Camera = Player.GetPawnViewLocation();
    const FVector Look = Player.GetControlRotation().Vector();
    if (!bForce && bPlanFresh && Camera == PlanEye && Look == PlanDir && PlanScale == Player.GetBodyScale()) return;
    PlanEye = Camera;
    PlanDir = Look;
    PlanScale = Player.GetBodyScale();
    const double Begin = FPlatformTime::Seconds();
    Conflict = Reference = FIntPoint::ZeroValue;
    Guides[0] = Guides[1] = FBox(ForceInit);
    RawFoot = FVector::ZeroVector;
    Orient(CurrentPlan().Parts);
    FitEnvelope(RawFoot);
    CheckPlan(Player);
    if (!bCanPlace) Status = ConflictLabel() + Status;
    bPlanFresh = true;
    if (!FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))) return;
    const FStudyPlan& Plan = CurrentPlan();
    UE_LOG(LogTemp,Display,TEXT("PlanPreview n=%d slot=%d digest=%s result=%s ms=%.6f force=%d count=%d pieces=%d scale=%.9f eye=%s aim=%d nearpoint=%s contact=%s hit=%.9f anchor=%.9f reach=%.9f snap=%d raw=%s %s"),
        Serial,PlanSlot,*Plan.Digest,*Reason,(FPlatformTime::Seconds()-Begin)*1000.,int(bForce),Count,Plan.Parts.Num(),
        PlanScale,*PlanPoint(Eye),TargetId,*PlanPoint(HitPoint),*PlanPoint(AnchorPoint),HitDistanceMM,AnchorDistanceMM,ReachMM,int(bPlanSnap),*PlanPoint(RawFoot),*TransformInfo());
    if (!bForce) return;
    for (int32 I=0; I<PlanBoxes.Num(); ++I)
    {
        const auto& P = Oriented[I];
        const int64 Id = int64(NextId)+I;
        const FPart* Found = Id<=MAX_int32 ? Candidate.Find(int32(Id)) : nullptr;
        UE_LOG(LogTemp,Display,TEXT("PlanBox n=%d slot=%d index=%d id=%lld group=%d size=%d,%d,%d nm=%lld,%lld,%lld pos=%s lo=%s hi=%s root=%d edges=%d"),
            Serial,PlanSlot,I,Id,NextGroup,P.Size.X,P.Size.Y,P.Size.Z,P.X,P.Y,P.Z,
            *PlanPoint(PlanBoxes[I].GetCenter()),*PlanPoint(PlanBoxes[I].Min),*PlanPoint(PlanBoxes[I].Max),
            Found ? int(Found->bFoundation) : -1,Found ? Found->Neighbours.Num() : -1);
    }
}

bool FStudyBuilder::InstallPlan(AStudyCharacter& Player)
{
    UWorld* World = Player.GetWorld();
    auto* Mode = World->GetAuthGameMode<AStudyGameMode>();
    const FStudyPlan& Plan = CurrentPlan();
    if (!Mode || Candidate.Num()!=Count+Plan.Parts.Num()) return false;
    bool Inject = false;

    TArray<UBoxComponent*> Staged;
    for (int32 I=0; I<Plan.Parts.Num(); ++I)
    {
        FPart& Piece = Candidate.FindChecked(NextId+I);
        const FVector Point = Piece.Box.GetCenter(), Size = Piece.Box.GetSize();
        UBoxComponent* Body = StudyWood::Create(World,Mode->WoodMesh(),Mode->WoodMaterial(),Point,Size,NextId+I);
        if (IsValid(Body)) Staged.Add(Body);
        if (!IsValid(Body) || !Body->IsRegistered() || !Body->IsCollisionEnabled() ||
            Body->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block ||
            Body->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block ||
            !Body->GetComponentLocation().Equals(Point,.0001*PlanMM) ||
            !(2.*Body->GetScaledBoxExtent()).Equals(Size,.001*PlanMM) || (Inject && I==1))
        {
            for (UBoxComponent* StagedBody : Staged)
            {
                AActor* Owner = StagedBody->GetOwner();
                Owner->SetActorEnableCollision(false);
                Owner->SetActorHiddenInGame(true);
                Owner->Destroy();
            }
            UE_LOG(LogTemp,Display,TEXT("PlanRollback injected=%d retired=%d originals=%d ids=%d"),int(Inject),Staged.Num(),Parts.Num(),Ids.Num());
            Candidate.Reset();
            return false;
        }
        Piece.Body = Body;
    }
    for (int32 I=0; I<Staged.Num(); ++I) Ids.Add(TWeakObjectPtr<UPrimitiveComponent>(Staged[I]),NextId+I);
    Parts = MoveTemp(Candidate);
    NextId += Staged.Num();
    ++NextGroup;
    Count = Parts.Num();
    BalanceMM3 -= Plan.Cost;
    Player.SoundEvent(ERoomCue::Place,HitPoint/PlanMM,TEXT("Plan"));
    CheckedId = 0;
    Audit();
    return true;
}
