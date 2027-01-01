#include "StudyBuilder.h"
#include "WoodPivot.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "StudyUnits.h"
#include "StudyWood.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"

namespace
{
    constexpr double ShiftUnits = StudyUnits::UUPerCm / 10.;
    FString OperationPoint(const FVector& V)
    {
        return FString::Printf(TEXT("%.6f,%.6f,%.6f"), V.X / ShiftUnits, V.Y / ShiftUnits, V.Z / ShiftUnits);
    }

    FString MoveText(const FString& Code)
    {
        if (Code == TEXT("Ready")) return TEXT("可以变换   /   左键确认");
        if (Code == TEXT("Reference")) return TEXT("参照已失效，请解除齐边");
        if (Code == TEXT("Zero")) return TEXT("原位不变   /   Z 转向或调整位移");
        if (Code == TEXT("Home")) return TEXT("请留出出生位置");
        if (Code == TEXT("Bounds")) return TEXT("超出当前房间边界");
        if (Code == TEXT("Passage")) return TEXT("请留出入口与圆座");
        if (Code == TEXT("RoomOverlap")) return TEXT("目标与房间设施重叠");
        if (Code == TEXT("Overlap")) return TEXT("目标与其他木块重叠");
        if (Code == TEXT("Standing")) return TEXT("正站在要搬的木块上，请先走开");
        if (Code == TEXT("Player")) return TEXT("目标碰到自己，请走开");
        if (Code == TEXT("NoSupport")) return TEXT("移动后有木块失去支撑");
        if (Code == TEXT("SourceFar")) return TEXT("原操作点太远，请走近");
        if (Code == TEXT("DestinationFar")) return TEXT("目标操作点超出触及距离");
        if (Code == TEXT("SourceHidden")) return TEXT("原操作点被遮挡");
        if (Code == TEXT("DestinationHidden")) return TEXT("目标操作点被遮挡");
        return TEXT("变换失败，已保留原件");
    }
}

const TCHAR* FStudyBuilder::ModeName() const
{
    return bMoving ? TEXT("Move") : bSelecting ? TEXT("Select") : TEXT("Build");
}

int32 FStudyBuilder::GroupOf(int32 Id) const
{
    const FPart* P = Parts.Find(Id);
    return P ? P->Group : 0;
}

int32 FStudyBuilder::SelectedGroup() const
{
    for (int32 Id : Selection) return GroupOf(Id);
    return 0;
}

int64 FStudyBuilder::SelectedVolume() const
{
    int64 Sum = 0;
    for (int32 Id : Selection) Sum += Parts.FindChecked(Id).VolumeMM3;
    return Sum;
}

FString FStudyBuilder::SelectionText() const
{
    if (Selection.IsEmpty()) return TEXT("none");
    auto Sorted = Selection.Array();
    Sorted.Sort();
    return FString::JoinBy(Sorted, TEXT(","), [](int32 Id){ return FString::FromInt(Id); });
}

void FStudyBuilder::EndPreview()
{
    Candidate.Reset();
    ResetTransform();
    bMoving = bValidMove = bPreviewFresh = false;
    AnchorId = 0;
    Origin = FVector::ZeroVector;
    FromMM = ToMM = -1;
    MoveReason.Reset();
    MoveHint.Reset();
}

void FStudyBuilder::TraceFocus(const TCHAR* Phase, FKey Key, int32 Edge) const
{
#if !UE_BUILD_SHIPPING
    if (!FParse::Param(FCommandLine::Get(), TEXT("WorldTrace"))) return;
    UE_LOG(LogTemp, Display, TEXT("FocusTrace phase=%s frame=%llu key=%s event=%d mode=%s sel=%s protected=%d count=%d stock=%lld seq=%lld cursor=%d depth=%d next=%d group=%d dirty=%d prompt=%d loose=%d held=%d offset=%d,%d,%d edit=%d,%d,%d"),
        Phase,GFrameCounter,Key.IsValid()?*Key.ToString():TEXT("-"),Edge,bActive?ModeName():TEXT("Off"),
        *SelectionText(),int(bSelectionResumed),Count,BalanceMM3,Sequence,Cursor,FMath::Max(0,Journal.Num()-1),NextId,NextGroup,
        int(bDirty),int(bExitPrompt),LooseId,int(IsHolding()),Offset.X,Offset.Y,Offset.Z,SizeMM.X,SizeMM.Y,SizeMM.Z);
#endif
}

void FStudyBuilder::PauseSelection(AStudyCharacter& Player)
{
    if (!bSelecting) return;
    const FString Prior=SelectionText();
    const double Begin=FPlatformTime::Seconds();
    Selection.Reset();
    EndPreview();
    bSelectionResumed=true;
    Message(TEXT("仍在选择模式    按 C 返回空手"));
    MoveRecord(Player,TEXT("Focus"),TEXT("Cancel"),TEXT("Cancelled"),Prior,TargetId,Begin);
}

void FStudyBuilder::LeaveSelection(AStudyCharacter& Player, const TCHAR* Why)
{
    bSelectionResumed=false;
    if (!bSelecting) return;
    const FString Prior = SelectionText();
    const double Start = FPlatformTime::Seconds();
    Selection.Reset();
    bSelecting = false;
    bMoving = false;
    Notice.Reset();
    MoveRecord(Player, Why, TEXT("Cancel"), TEXT("Cancelled"), Prior, TargetId, Start);
    EndPreview();
}

void FStudyBuilder::MoveRecord(AStudyCharacter& Player, const FString& Key, const TCHAR* Action,
    const FString& Result, const FString& Prior, int32 Aim, double Start)
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("WorldTrace"))) return;
    ++Serial;
    UE_LOG(LogTemp, Display, TEXT("MoveEvent n=%d key=%s action=%s result=%s aim=%d prior=%s sel=%s group=%d mode=%s origin=%s dest=%s frommm=%.6f tomm=%.6f reach=%.6f offset=%d,%d,%d stock=%lld count=%d next=%d nextgroup=%d seq=%lld ms=%.6f scale=%.9f anchorid=%d hit=%.6f axis=%d step=%d volume=%lld eye=%s nearpoint=%s %s"),
        Serial, *Key, Action, *Result, Aim, *Prior, *SelectionText(), SelectedGroup(), ModeName(),
        *OperationPoint(Origin), *OperationPoint(Destination), FromMM, ToMM,
        3500.*Player.GetBodyScale(), Offset.X, Offset.Y, Offset.Z, BalanceMM3, Count, NextId, NextGroup,
        Sequence, (FPlatformTime::Seconds()-Start)*1000., Player.GetBodyScale(), AnchorId, HitDistanceMM,
        MoveAxis+1, MoveStep, SelectedVolume(), *OperationPoint(Eye), *OperationPoint(HitPoint), *TransformInfo());
    TraceState(Player, TEXT("Action"));
}

FString FStudyBuilder::CheckMove(AStudyCharacter& Player)
{
    Conflict = FIntPoint::ZeroValue;
    const auto Anchor = PlanMember(AnchorId);
    auto Ordered = Selection.Array();
    Ordered.Sort();
    TArray<FStudyPlanPart> Relative;
    for (int32 Id : Ordered)
    {
        auto P = PlanMember(Id);
        P.X -= Anchor.X;
        P.Y -= Anchor.Y;
        P.Z -= Anchor.Z;
        Relative.Add(P);
    }
    Orient(Relative);
    FitEnvelope(Pivot);
    FVector Grip = Origin - Pivot;
    for (int32 I=0; I<Turn; ++I) Grip = FVector(-Grip.Y,Grip.X,Grip.Z);
    Destination = Pivot + Grip + FVector(double(Shift[0]),double(Shift[1]),double(Shift[2])) *
        (ShiftUnits / StudyUnits::NanometresPerMM);
    FromMM = FVector::Dist(Origin,Eye)/ShiftUnits;
    ToMM = FVector::Dist(Destination,Eye)/ShiftUnits;
    Candidate = Parts;
    bool Changed = false;
    for (int32 I=0; I<Ordered.Num(); ++I)
    {
        auto& P = Candidate.FindChecked(Ordered[I]);
        P.Box = Transformed(I,Pivot);
        P.Size = Oriented[I].Size;
        Changed |= !(Relative[I] == Oriented[I]);
    }
    for (int32 I=0; I<2; ++I)
        if (Align[I] && (!Parts.Contains(Reference[I]) || !Parts.FindChecked(Reference[I]).Body.IsValid()
            || Selection.Contains(Reference[I]))) return TEXT("Reference");
    if (!Changed && !Shift[0] && !Shift[1] && !Shift[2]) return TEXT("Zero");
    if (Selection.Contains(Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(
        Cast<UPrimitiveComponent>(Player.GetMovementBaseObject()))))) return TEXT("Standing");
    if (FromMM > ReachMM) return TEXT("SourceFar");
    if (ToMM > ReachMM) return TEXT("DestinationFar");

    UWorld* World = Player.GetWorld();
    FCollisionQueryParams Ray(SCENE_QUERY_STAT(MoveSight), false, &Player);
    const UCapsuleComponent* Capsule = Player.GetCapsuleComponent();
    const double Radius = Capsule->GetScaledCapsuleRadius();
    const double Segment = Capsule->GetScaledCapsuleHalfHeight() - Radius;
    const FVector Center = Capsule->GetComponentLocation();
    for (int32 Id : Selection)
    {
        const FPart& Part = Parts.FindChecked(Id);
        if (!Part.Body.IsValid()) return TEXT("Missing");
        Ray.AddIgnoredComponent(Part.Body.Get());
        const FBox& Box = Candidate.FindChecked(Id).Box;
        FVector Delta = (Box.GetClosestPointTo(Center) - Center).GetAbs();
        Delta.Z = FMath::Max(0., Delta.Z - Segment);
        if (Delta.SizeSquared() < FMath::Square(Radius)) { Conflict.X = Id; return TEXT("Player"); }
    }
    auto Blocked = [&](const FVector& Point)
    {
        const FVector End = Point + (Eye-Point).GetSafeNormal() * (.01 * ShiftUnits);
        FHitResult Hit;
        if (!World->LineTraceSingleByChannel(Hit,Eye,End,ECC_Visibility,Ray)) return false;
        Conflict = FIntPoint(AnchorId,Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Hit.GetComponent())));
        return true;
    };
    if (Blocked(Origin)) return TEXT("SourceHidden");
    if (Blocked(Destination)) return TEXT("DestinationHidden");
    FString Error;
    if (!ValidateLayout(Player, Candidate, Error, &Conflict)) return Error;
    for(int32 Id:Selection)
        if(BusyWood(Id)||!ClearLive(Candidate.FindChecked(Id).Box))return TEXT("Overlap");
    return TEXT("Ready");
}

void FStudyBuilder::RefreshMove(AStudyCharacter& Player, bool bForce)
{
    if (!bForce && bPreviewFresh && MoveEye == Eye && LastReach == ReachMM) return;
    const double Start = FPlatformTime::Seconds();
    MoveEye = Eye;
    LastReach = ReachMM;
    bPreviewFresh = true;
    MoveReason = CheckMove(Player);
    bValidMove = MoveReason == TEXT("Ready");
    MoveHint = ConflictLabel() + MoveText(MoveReason);
    if (FParse::Param(FCommandLine::Get(), TEXT("WorldTrace")))
    {
        UE_LOG(LogTemp, Display, TEXT("MovePreview n=%d offset=%d,%d,%d result=%s ms=%.6f frommm=%.6f tomm=%.6f reach=%.6f count=%d selected=%d force=%d pivot=%d center=%s origin=%s dest=%s eye=%s aim=%d %s"),
            Serial, Offset.X,Offset.Y,Offset.Z,*MoveReason,(FPlatformTime::Seconds()-Start)*1000.,FromMM,ToMM,ReachMM,
            Count,Selection.Num(),int(bForce),AnchorId,*OperationPoint(Pivot),*OperationPoint(Origin),
            *OperationPoint(Destination),*OperationPoint(Eye),TargetId,*TransformInfo());
        if (bForce) for (int32 Id : Selection)
        {
            const auto Old = PlanMember(Id);
            const auto& P = Candidate.FindChecked(Id);
            const auto At = P.Box.GetCenter();
            UE_LOG(LogTemp,Display,TEXT("MoveBox n=%d id=%d group=%d oldsize=%d,%d,%d oldnm=%lld,%lld,%lld size=%d,%d,%d nm=%lld,%lld,%lld"),
                Serial,Id,P.Group,Old.Size.X,Old.Size.Y,Old.Size.Z,Old.X,Old.Y,Old.Z,P.Size.X,P.Size.Y,P.Size.Z,
                StudyUnits::ToNanometres(At.X),StudyUnits::ToNanometres(At.Y),StudyUnits::ToNanometres(At.Z));
        }
    }
}

bool FStudyBuilder::ReplaceMoved(AStudyCharacter& Player)
{
    UWorld* World = Player.GetWorld();
    auto* Mode = World->GetAuthGameMode<AStudyGameMode>();
    if (!Mode || !bValidMove || Candidate.Num() != Parts.Num()) return false;
    // One synchronous game-thread transaction. Old colliders stay alive throughout staging.
    TArray<UBoxComponent*> Staged;
    auto Retire = [](UBoxComponent* Body)
    {
        AActor* Owner = Body->GetOwner();
        Owner->SetActorEnableCollision(false);
        Owner->SetActorHiddenInGame(true);
        Owner->Destroy();
    };
    bool Inject = false;

    for (int32 Id : Selection)
    {
        FPart& Part = Candidate.FindChecked(Id);
        const FVector Point = Part.Box.GetCenter(), Size = Part.Box.GetSize();
        UBoxComponent* Body = StudyWood::Create(World, Mode->WoodMesh(), Mode->WoodMaterial(), Point, Size, Id);
        if (IsValid(Body)) Staged.Add(Body);
        if (!IsValid(Body) || !Body->IsRegistered() || !Body->IsCollisionEnabled() ||
            Body->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block ||
            Body->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block ||
            !Body->GetComponentLocation().Equals(Point, .0001*ShiftUnits) ||
            !(2.*Body->GetScaledBoxExtent()).Equals(Size, .001*ShiftUnits) ||
            (Inject && Staged.Num()==2))
        {
            for (auto* Created : Staged) Retire(Created);
            UE_LOG(LogTemp, Display, TEXT("MoveRollback injected=%d retired=%d originals=%d ids=%d"),int(Inject),Staged.Num(),Parts.Num(),Ids.Num());
            Candidate.Reset();
            return false;
        }
        Part.Body = Body;
    }
    for (int32 Id : Selection)
    {
        UBoxComponent* Old = Parts.FindChecked(Id).Body.Get();
        Ids.Remove(TWeakObjectPtr<UPrimitiveComponent>(Old));
        WakeNear(Old->Bounds.GetBox(),Id);
        Retire(Old);
        Ids.Add(TWeakObjectPtr<UPrimitiveComponent>(Candidate.FindChecked(Id).Body.Get()), Id);
    }
    Parts = MoveTemp(Candidate);
    CheckedId = TargetId = 0;
    Audit();
    return true;
}

void FStudyBuilder::SelectInput(AStudyCharacter& Player, FKey Key)
{
    const double Start = FPlatformTime::Seconds();
    Update(Player,0);
    const int32 Aim = TargetId;
    const FString Prior = SelectionText();
    Notice.Reset();
    auto Log = [&](const TCHAR* Action, const FString& Result)
    {
        MoveRecord(Player,Key.ToString(),Action,Result,Prior,Aim,Start);
    };
    const bool Left = Key == EKeys::LeftMouseButton, RightClick = Key == EKeys::RightMouseButton;
    // T can add an unselected, aimed piece to an existing group. Check
    // that path as well as the explicit selection before altering identity.
    if(!bMoving&&((Key==EKeys::T&&BusyWood(Aim))||
       ((Key==EKeys::T||Key==EKeys::X||Key==EKeys::U||Key==EKeys::M)&&InUseSelection())))
    {Message(TEXT("只可编辑固定且未装轴的木件"));Log(TEXT("Edit"),TEXT("AxisMember"));return;}
    // After a focus loss, repeated cancel clicks must never cascade into recycling.
    if (RightClick && bSelectionResumed && !bMoving && Selection.IsEmpty())
    {
        Message(TEXT("仍在选择模式    按 C 返回空手"));
        Log(TEXT("Cancel"),TEXT("Cleared"));
        return;
    }
    if (Key == EKeys::C || (RightClick && !bMoving && Selection.IsEmpty()))
    {
        if (bSelecting) LeaveSelection(Player,*Key.ToString());
        else
        {
            bSelecting = true;
            DesignMessage.Reset();
            Update(Player,0);
            Log(TEXT("Mode"),TEXT("Select"));
        }
        Update(Player,0);
        return;
    }
    if (RightClick)
    {
        if (bMoving)
        {
            bMoving = false;
            Log(TEXT("Cancel"),TEXT("Cancelled"));
            EndPreview();
            Message(TEXT("已取消移动"));
        }
        else
        {
            Selection.Reset();
            Log(TEXT("Cancel"),TEXT("Cleared"));
        }
        return;
    }
    if (bMoving)
    {
        if (Left)
        {
            RefreshMove(Player,true);
            if (!bValidMove) { Log(TEXT("Move"),MoveReason); return; }
            if (!ReplaceMoved(Player))
            {
                bValidMove = bPreviewFresh = false;
                MoveReason = TEXT("CreateFailed");
                Message(MoveText(MoveReason));
                Log(TEXT("Move"),MoveReason);
                return;
            }
            bMoving = false;
            Log(TEXT("Move"),TEXT("Moved"));
            EndPreview();
            Message(TEXT("已完成变换"));
            Commit(Player,TEXT("变换"),Selection.Num());
            Update(Player,0);
            return;
        }
        if (Key == EKeys::Z)
        {
            Turn = (Turn+1)%4;
            RefreshMove(Player,true);
        }
        else if (Key == EKeys::H || Key == EKeys::Y)
        {
            const int32 I = Key == EKeys::H ? 0 : 1;
            if (Align[I] < 0)
            {
                Align[I] = Reference[I] = 0;
                Guides[I] = FBox(ForceInit);
            }
            else
            {
                if (!Aim || Selection.Contains(Aim))
                {
                    Message(Reason == TEXT("OutOfReach") ? TEXT("参照太远，请走近") : TEXT("请瞄准未选中的木块齐边"));
                    Log(TEXT("Align"),Aim ? TEXT("Selected") : *Reason);
                    return;
                }
                Align[I] = Align[I] && Reference[I]==Aim ? -1 : 1;
                Reference[I] = Aim;
                Guides[I] = Parts.FindChecked(Aim).Box;
            }
            RefreshMove(Player,true);
        }
        else if (Key == EKeys::One || Key == EKeys::Two || Key == EKeys::Three)
            MoveAxis = Key == EKeys::One ? 0 : Key == EKeys::Two ? 1 : 2;
        else if (Key == EKeys::Tab) MoveStep = MoveStep == 100 ? 1 : MoveStep*10;
        else if (Key == EKeys::Up || Key == EKeys::Down || Key == EKeys::MouseScrollUp || Key == EKeys::MouseScrollDown)
        {
            const bool Up = Key == EKeys::Up || Key == EKeys::MouseScrollUp;
            if (MoveAxis<2)
            {
                Align[MoveAxis] = Reference[MoveAxis] = 0;
                Guides[MoveAxis] = FBox(ForceInit);
            }
            constexpr int64 Unit = StudyUnits::NanometresPerMM;
            Manual[MoveAxis] = FMath::Clamp<int64>(Shift[MoveAxis]+(Up?MoveStep:-MoveStep)*Unit,-20000*Unit,20000*Unit);
            RefreshMove(Player,true);
        }
        else { Log(TEXT("Ignored"),TEXT("Moving")); return; }
        Log(TEXT("Adjust"),MoveReason);
        return;
    }
    const int32 Group = SelectedGroup();
    if (Left)
    {
        if (!Aim)
        {
            Message(Reason==TEXT("OutOfReach") ? TEXT("木块太远，请走近") : TEXT("请对准自己的木块"));
            Log(TEXT("Select"),Reason);
            return;
        }
        const int32 HitGroup = GroupOf(Aim);
        if (Selection.Contains(Aim))
        {
            if (HitGroup) Selection.Reset();
            else Selection.Remove(Aim);
            Log(TEXT("Select"),TEXT("Deselected"));
        }
        else
        {
            if (Group || HitGroup) Selection.Reset();
            if (HitGroup)
            {
                for (const auto& P : Parts) if (P.Value.Group==HitGroup) Selection.Add(P.Key);
            }
            else Selection.Add(Aim);
            Log(TEXT("Select"),TEXT("Selected"));
        }
        return;
    }
    if (Key == EKeys::T)
    {
        if (!Group || !Aim || (GroupOf(Aim) && GroupOf(Aim)!=Group))
        {
            Message(!Group ? TEXT("请先选中完整组合") : Aim ? TEXT("属于另一组，不能直接移入") :
                Reason==TEXT("OutOfReach") ? TEXT("目标太远，请走近") : TEXT("请对准自己的木块"));
            Log(TEXT("Member"),!Group ? TEXT("NeedGroup") : Aim ? TEXT("OtherGroup") : *Reason);
            return;
        }
        const bool Remove = Selection.Contains(Aim);
        Parts.FindChecked(Aim).Group = Remove ? 0 : Group;
        if (Remove) Selection.Remove(Aim);
        else Selection.Add(Aim);
        if (Selection.Num()==1)
        {
            for (int32 Id : Selection) Parts.FindChecked(Id).Group = 0;
            Selection.Reset();
            Message(TEXT("已解组，两件均留在原地"));
            Log(TEXT("Member"),TEXT("Dissolved"));
        }
        else
        {
            Message(FString::Printf(TEXT("#%d 已%s   ·   组 %d 现有 %d 件"),Aim,
                Remove ? TEXT("移出并留在原地") : TEXT("加入"),Group,Selection.Num()));
            Log(TEXT("Member"),Remove ? TEXT("Removed") : TEXT("Added"));
        }
        Commit(Player,Remove?TEXT("移出组"):TEXT("加入组"),Selection.IsEmpty()?2:1);
        return;
    }
    if (Key == EKeys::X)
    {
        if (Group) { Message(TEXT("已有组合，请先按 U 解组")); Log(TEXT("Group"),TEXT("AlreadyGrouped")); return; }
        if (Selection.Num()<2) { Message(TEXT("至少选择两件散件")); Log(TEXT("Group"),TEXT("TooFew")); return; }
        if (NextGroup==MAX_int32) { Message(TEXT("组合编号已用完")); Log(TEXT("Group"),TEXT("Capacity")); return; }
        const int32 NewId = NextGroup++;
        for (int32 Id : Selection) Parts.FindChecked(Id).Group = NewId;
        Message(FString::Printf(TEXT("已组成第 %d 组"),NewId));
        Log(TEXT("Group"),TEXT("Grouped"));
        Commit(Player,TEXT("成组"),Selection.Num());
        return;
    }
    if (Key == EKeys::U)
    {
        if (!Group) { Message(TEXT("请选择一个完整组合")); Log(TEXT("Ungroup"),TEXT("NotGrouped")); return; }
        for (int32 Id : Selection) Parts.FindChecked(Id).Group = 0;
        const int32 Was=Selection.Num();
        Selection.Reset();
        Message(TEXT("已解组，木块留在原处"));
        Log(TEXT("Ungroup"),TEXT("Ungrouped"));
        Commit(Player,TEXT("解组"),Was);
        return;
    }
    if (Key == EKeys::M)
    {
        if (Selection.Num()>1 && !Group)
        {
            Message(TEXT("多件散件请先按 X 成组"));
            Log(TEXT("Begin"),TEXT("NeedGroup")); return;
        }
        if (!Selection.Contains(Aim))
        {
            Message(Aim || Reason!=TEXT("OutOfReach") ? TEXT("请对准已选木块") : TEXT("超出触及距离"));
            Log(TEXT("Begin"),Aim ? TEXT("NotSelected") : *Reason); return;
        }
        ResetTransform();
        Pivot = Parts.FindChecked(Aim).Box.GetCenter();
        bMoving = true;
        Origin = HitPoint;
        AnchorId = Aim;
        MoveAxis = 0;
        MoveStep = 100;
        Offset = FIntVector::ZeroValue;
        RefreshMove(Player,true);
        Log(TEXT("Begin"),TEXT("Started")); return;
    }
    Log(TEXT("Ignored"),TEXT("Selecting"));
}
