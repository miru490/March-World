#include "StudyBuilder.h"
#include "WoodPivot.h"
#include "RoomUI.h"
#include "StudyFlight.h"
#include "StudyLift.inl"
#include "Misc/ScopeExit.h"

#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "DormMapK.h"
#include "KeyDesign.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "StudyUnits.h"
#include "StudyWood.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/SecureHash.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
    constexpr double MM = StudyUnits::UUPerCm / 10.;
    constexpr double Epsilon = .01 * MM; // Only for collision queries, never for volume.
    constexpr int32 MaxMM = 2000;

    // Persisted centres have 1 nm precision. A half side is also integral in nm.
    // Only wood / wood tests use this geometry. Room colliders remain UE queries.
    constexpr int64 ContactNm = StudyUnits::NanometresPerMM / 100;
    enum class EWoodJoint : uint8 { Apart, Face, Overlap };
    struct FTimberBounds
    {
        int64 Lo[3], Hi[3];
        FTimberBounds(const FBox& Box, const FIntVector& Size)
        {
            const FVector Center = Box.GetCenter();
            for (int32 I = 0; I < 3; ++I)
            {
                const int64 At = StudyUnits::ToNanometres(Center[I]);
                const int64 Half = int64(Size[I]) * (StudyUnits::NanometresPerMM / 2);
                Lo[I] = At - Half;
                Hi[I] = At + Half;
            }
        }

        int64 Intersection(const FTimberBounds& Other, int32 I) const
        {
            return FMath::Min(Hi[I], Other.Hi[I]) - FMath::Max(Lo[I], Other.Lo[I]);
        }

        EWoodJoint Classify(const FTimberBounds& Other) const
        {
            int32 Faces = 0;
            for (int32 I = 0; I < 3; ++I)
            {
                const int64 D = Intersection(Other, I);
                if (D < -ContactNm) return EWoodJoint::Apart;
                if (D <= ContactNm) ++Faces;
            }
            if (!Faces) return EWoodJoint::Overlap;
            return Faces == 1 ? EWoodJoint::Face : EWoodJoint::Apart;
        }
    };

    const TCHAR* JointName(EWoodJoint Joint)
    {
        return Joint == EWoodJoint::Face ? TEXT("Face") :
            Joint == EWoodJoint::Overlap ? TEXT("Overlap") : TEXT("Apart");
    }

    bool RoomFaceContact(const FBox& A, const FBox& B)
    {
        const FVector Overlap = A.Max.ComponentMin(B.Max) - A.Min.ComponentMax(B.Min);
        int32 Faces = 0;
        for (int32 I = 0; I < 3; ++I)
        {
            if (Overlap[I] < -Epsilon) return false;
            if (Overlap[I] <= Epsilon) ++Faces;
        }
        return Faces == 1;
    }

    // Protect the normal-size footprint from the spawn pose down to the floor.
    bool BlocksHome(const FBox& Box, const FIntVector& SizeMM,bool Study=false)
    {
        // Use the exact centre stored in the snapshot. A side attachment and a
        // decoded AABB can round to opposite sides of a tangent in world units.
        using StudyUnits::ToNanometres;
        constexpr int64 Unit = StudyUnits::NanometresPerMM;
        constexpr int64 Radius = 341 * Unit;
        const FVector Center = Box.GetCenter();
        const FVector Spawn = Study?FVector(-3000,0,866)*MM:AStudyGameMode::SpawnPoint;
        const int64 Bottom = ToNanometres(Center.Z) - int64(SizeMM.Z) * (Unit / 2);
        if (Bottom >= ToNanometres(Spawn.Z) + 865 * Unit) return false;

        const int64 DX = FMath::Max<int64>(0, FMath::Abs(ToNanometres(Center.X) - ToNanometres(Spawn.X))
            - int64(SizeMM.X) * (Unit / 2));
        const int64 DY = FMath::Max<int64>(0, FMath::Abs(ToNanometres(Center.Y) - ToNanometres(Spawn.Y))
            - int64(SizeMM.Y) * (Unit / 2));
        // Bound both axes before squaring. Equality is a legal tangent.
        if (DX >= Radius || DY >= Radius) return false;
        return DX * DX + DY * DY < Radius * Radius;
    }

    int32 FaceAxis(const FVector& N)
    {
        const FVector A = N.GetAbs();
        if (A.Z >= A.X && A.Z >= A.Y) return 2;
        return A.X >= A.Y ? 0 : 1;
    }

    #include "DormSurface.inl"
    #include "HarborSurface.inl"
    bool RoomBox(UPrimitiveComponent* Shape,int32,FBox& Out,const FVector& At)
    {
        if(!Shape || !Shape->IsCollisionEnabled() || Shape->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block)return false;
        if(Shape->GetWorld()->GetMapName().EndsWith(TEXT("SixthRoom")))return HarborSurface::Hit(Shape,At,Out);
        if(Shape->ComponentHasTag(TEXT("KeyCap")))return false;
        if(Shape->ComponentHasTag(TEXT("KeyCase")))
        {
            const FBox Tray=DormKeys::ShellMM();
            Out=FBox(Tray.Min*MM,Tray.Max*MM);
            return true;
        }
        auto* Scene=FDormScene::Get(Shape->GetWorld());
        const auto* P=Scene?Scene->Find(Shape):nullptr;
        return P && DormSurface::HitTop(*P,At,Out);
    }

    bool IntersectsPlayer(const AStudyCharacter& Player, const FBox& Bounds)
    {
        const UCapsuleComponent* Capsule = Player.GetCapsuleComponent();
        const double Radius = Capsule->GetScaledCapsuleRadius();
        const double Segment = Capsule->GetScaledCapsuleHalfHeight() - Radius;
        const FVector Center = Capsule->GetComponentLocation();
        FVector D = (Bounds.GetClosestPointTo(Center) - Center).GetAbs();
        D.Z = FMath::Max(0., D.Z - Segment);
        return D.SizeSquared() < FMath::Square(Radius);
    }
}

bool FStudyBuilder::WireSurface(const FHitResult& Hit,FBox& Surface,int32& Timber) const
{
    if(!Hit.GetComponent()||Hit.bStartPenetrating||Hit.ImpactNormal.Z<.999)return false;
    Timber=Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Hit.GetComponent()));
    if(Timber)
    {
        auto* Part=Parts.Find(Timber);
        if(!Part||Mobile(Timber)||!Part->Body.IsValid())return false;
        Surface=Part->Box;return true;
    }
    return !Hit.GetComponent()->ComponentHasTag(TEXT("KeyCase")) &&
        RoomBox(Hit.GetComponent(),Hit.Item,Surface,Hit.ImpactPoint);
}
const TCHAR* FStudyBuilder::WireSite(const AStudyCharacter& Player,const FBox& Bounds,
    const AActor* Ignore,bool CheckPlayer,bool& Rooted,int32& Timber) const
{
    Rooted=false;Timber=0;
    const FVector D=Bounds.GetSize()/MM;
    const FIntVector Size(FMath::RoundToInt(D.X),FMath::RoundToInt(D.Y),FMath::RoundToInt(D.Z));
    if(Player.bHarbor||!Bounds.IsValid||D.GetMin()<=.02||!HarborSurface::Bounds(Bounds,false)
        ||HarborSurface::Reserved(Bounds,false)||BlocksHome(Bounds,Size)||
        FKeyDeck::InTravel(Player.GetWorld(),Bounds))return TEXT("Reserved");
    if(CheckPlayer&&IntersectsPlayer(Player,Bounds))return TEXT("Player");
    FCollisionQueryParams Query(SCENE_QUERY_STAT(CircuitClear),false,&Player);
    if(Ignore)Query.AddIgnoredActor(Ignore);
    const auto Center=Bounds.GetCenter();
    for(const auto& Entry:Parts)
    {
        if(!Entry.Value.Body.IsValid())continue;
        const auto& B=Entry.Value.Box;
        // The home pose is reserved for reload. Keep the live rotated collider
        // in the world query and never accept either pose as electrical support.
        const bool MovingBoard=Mobile(Entry.Key);
        if(!MovingBoard)Query.AddIgnoredComponent(Entry.Value.Body.Get());
        const FVector Patch=Bounds.Max.ComponentMin(B.Max)-Bounds.Min.ComponentMax(B.Min);
        if(Patch.GetMin()>Epsilon)return TEXT("WoodOverlap");
        if(!MovingBoard&&FMath::Abs(B.Max.Z-Bounds.Min.Z)<Epsilon&&Patch.X>Epsilon&&Patch.Y>Epsilon)
        {
            Rooted=true;Timber=Entry.Key;
        }
    }
    const auto Shell=FCollisionShape::MakeBox(Bounds.GetExtent()-FVector(Epsilon));
    auto* World=Player.GetWorld();
    if(DormSurface::Overlap(Bounds,Removed) ||
       World->OverlapBlockingTestByChannel(Center,FQuat::Identity,ECC_Pawn,Shell,Query) ||
       World->OverlapBlockingTestByChannel(Center,FQuat::Identity,ECC_Visibility,Shell,Query))return TEXT("RoomOverlap");
    if(!Rooted)
        if(const auto* Name=DormSurface::Base(Bounds,Removed))
            Rooted=FCString::Strcmp(Name,TEXT("KeyCase"))!=0;
    return nullptr;
}
void FStudyBuilder::WireObstacles(TArray<FBox>& Fixed) const
{
    Fixed.Reset();
    for(const auto& Entry:Parts)
        if(!Mobile(Entry.Key)&&Entry.Value.Body.IsValid())Fixed.Add(Entry.Value.Box);
}

FString FStudyBuilder::Volume(int64 Value)
{
    if (Value == 0) return TEXT("0 L");
    if (Value < 1000) return FString::Printf(TEXT("%lld mm³"), Value);
    const bool Litres = Value >= 1000000;
    const int64 Div = Litres ? 1000000 : 1000;
    FString Out = FString::Printf(TEXT("%lld"), Value / Div);
    if (Value % Div)
    {
        FString Fraction = FString::Printf(TEXT("%lld"), Div + Value % Div).Mid(1);
        while (Fraction.EndsWith(TEXT("0"))) Fraction.LeftChopInline(1);
        Out += TEXT(".") + Fraction;
    }
    return Out + (Litres ? TEXT(" L") : TEXT(" mL"));
}

void FStudyBuilder::FitToPlayer(double Scale)
{
    const double T = FMath::Clamp((Scale - .008) / .992, 0., 1.);
    SizeMM = FIntVector(FMath::RoundToInt(20. + 80. * T), FMath::RoundToInt(24. + 26. * T),
        FMath::RoundToInt(8. + 2. * T));
    StepMM = Scale < .05 ? 1 : 10;
}

void FStudyBuilder::Message(const FString& Text)
{
    if(!ErrorHit.IsEmpty()) ClearWarning();
    Notice = Text;
    NoticeTime = 1.6f;
}

bool FStudyBuilder::TouchesPlayer(const AStudyCharacter& Player,const FBox& Box) const
{
    return IntersectsPlayer(Player,Box);
}

template <typename TGraph> static bool EveryPartRooted(const TGraph& Parts, int32 Excluded, FIntPoint* Issue = nullptr, int32 Moving=0);

void FStudyBuilder::OnKey(AStudyCharacter& Player, FKey Key)
{
    if (bExitPrompt) return;
    if(BlockSceneEnter && Key==EKeys::Enter){BlockSceneEnter=false;Message(TEXT("取材已取消，请重新预选"));return;}
    BlockSceneEnter=false;
    if (bDirty && Key!=EKeys::B && Key!=EKeys::Escape && !(IsLoose() && Key==EKeys::RightMouseButton))
    {
        Message(TEXT("上次修改未保存，请先按 F5 重试"));
        return;
    }
    const bool PriorWhole=bWholeChair;
    if(ScenePick)
    {
        if(Key==EKeys::Enter){ SceneAction(Player,Key);return; }
        ClearScenePreview();
        if(Key==EKeys::RightMouseButton || Key==EKeys::LeftMouseButton || Key==EKeys::Escape)
        { Message(TEXT("已取消取材"));return; }
    }
    if(Key==EKeys::B || Key==EKeys::C || Key==EKeys::Escape) { bWholeChair=false;WholeIndex=-1;ClearWarning(); }
    if(Key==EKeys::F && bActive && !bSelecting && !IsLoose() && !PlanSlot && !bMeasuring && !bNumber && !bCatalog)
    {
        Update(Player,0);
        if((SceneAim&0xffffff)!=0){ bWholeChair=!PriorWhole;
            WholeIndex=bWholeChair?int32(FMath::CountTrailingZeros64(SceneAim))/4:-1;Update(Player,0); }
        return;
    }
    if ((bMeasuring || Key==EKeys::F3) && MeasureKey(Player,Key)) return;
    if (Key==EKeys::Enter) { ToggleFixed(Player); return; }
    if (IsLoose())
    {
        if (Key==EKeys::RightMouseButton) ReturnLoose(Player);
        else if (Key==EKeys::LeftMouseButton)
        {
            if (bCarryPaused || Player.OnResumeFrame() || FPlatformTime::Seconds()<IgnoreClickUntil)
            {
                ChangeLog(Player,TEXT("Click"),TEXT("Focus"),LooseId);
                Message(TEXT("焦点已切换，请重新点击"));
            }
            else if (IsHolding()) PutDown(Player,TEXT("Click"));
            else PickUp(Player);
        }
        else
        {
            Message(TEXT("先松手，按 C 让散木留场，或右键还原"));
            ChangeLog(Player,*Key.ToString(),TEXT("Busy"),LooseId);
        }
        return;
    }
    ExpireDesign(Player);
    if (Aligning())
    {
        if (Key == EKeys::RightMouseButton)
        {
            DropEdges();
            Message(TEXT("已取消齐边，木块保留"));
            Record(Player, TEXT("Align"), TEXT("Cancelled"), 0, SizeMM, FBox(ForceInit), BalanceMM3, Count);
            return;
        }
        if (Key == EKeys::C || Key == EKeys::P || Key == EKeys::Delete || Key == EKeys::G ||
            Key == EKeys::MiddleMouseButton || Key == EKeys::T || Key == EKeys::Four ||
            Key == EKeys::Five || Key == EKeys::Six || Key == EKeys::Seven || Key == EKeys::Eight || Key == EKeys::Nine)
            DropEdges();
    }
    if (bActive && !bExitPrompt && !bReadOnly)
    {
        if (HandlePlan(Player, Key)) return;
        if (Key == EKeys::C && Prompt != EPrompt::Idle)
        {
            CancelDesign(Player, TEXT("C"));
            return;
        }
        if (Key == EKeys::C || (bSelecting && Key != EKeys::B && Key != EKeys::V))
        {
            SelectInput(Player, Key);
            return;
        }
    }
    if (!PlanSlot && HandleDesign(Player, Key)) return;
    if (bReadOnly || bExitPrompt)
    {
        if (Key == EKeys::LeftMouseButton || Key == EKeys::RightMouseButton)
            Record(Player, Key == EKeys::LeftMouseButton ? TEXT("Place") : TEXT("Recycle"),
                bReadOnly ? TEXT("ReadOnly") : TEXT("ExitPrompt"), 0, SizeMM, FBox(ForceInit), BalanceMM3, Count);
        return;
    }
    const double Scale = Player.GetBodyScale();
    if (Key == EKeys::B)
    {
        if (bActive) { Close(Player, TEXT("Exit")); return; }
        bActive = true;
        Notice.Reset();
        if (bFirst)
        {
            bFirst=false;
        }
        Record(Player, TEXT("Enter"), TEXT("Mode"), 0, SizeMM, FBox(ForceInit), BalanceMM3, Count);
    }
    if (!bActive)
    {
        if (Key == EKeys::LeftMouseButton || Key == EKeys::RightMouseButton)
            Record(Player, Key == EKeys::LeftMouseButton ? TEXT("Place") : TEXT("Recycle"),
                TEXT("Inactive"), 0, SizeMM, FBox(ForceInit), BalanceMM3, Count);
        return;
    }
    if (Key == EKeys::H || Key == EKeys::Y || Key == EKeys::Z)
    {
        const int32 Along = Key == EKeys::H ? 0 : Key == EKeys::Y ? 1 : 2;
        Flush[Along] = Flush[Along] == 0 ? 1 : Flush[Along] > 0 && Along != 2 ? -1 : 0;
        Notice.Reset();
        Update(Player, 0);
        Record(Player, TEXT("Align"), Aligning() ? TEXT("Adjusted") : TEXT("Cancelled"), 0, SizeMM, Preview, BalanceMM3, Count);
        return;
    }
    if (Key == EKeys::One || Key == EKeys::Two || Key == EKeys::Three)
        Axis = Key == EKeys::One ? 0 : (Key == EKeys::Two ? 1 : 2);
    if (Key == EKeys::Tab) StepMM = StepMM == 100 ? 1 : (StepMM == 1 ? 10 : 100);
    if (Key == EKeys::G) bSnap = !bSnap;
    if (Key == EKeys::T) FitToPlayer(Scale);
    if (Key == EKeys::V && Player.GetController())
    {
        const double Pitch = FMath::Lerp(-38., -56., FMath::Clamp((Scale - .008) / .12, 0., 1.));
        Player.GetController()->SetControlRotation(FRotator(Pitch, Player.GetControlRotation().Yaw, 0.));
    }
    const bool Up = Key == EKeys::MouseScrollUp || Key == EKeys::Up;
    if (Up || Key == EKeys::MouseScrollDown || Key == EKeys::Down)
    {
        const int32 Value = SizeMM[Axis] + (Up ? StepMM : -StepMM);
        SizeMM[Axis] = FMath::Clamp(Value, 1, MaxMM);
        if (Value != SizeMM[Axis]) Message(TEXT("单边范围  1 至 2000 mm"));
    }
    if (Key != EKeys::LeftMouseButton && Key != EKeys::RightMouseButton) return;

    // Never spend from the previous rendered frame. Resolve the first hit again at click time.
    Update(Player, 0);
    const int64 Before = BalanceMM3;
    if(Key==EKeys::RightMouseButton && !TargetId && (Reason==TEXT("OutOfReach")||Reason==TEXT("Occluded"))){Message(Status);return;}
    if(Key==EKeys::RightMouseButton && !SceneHit.IsEmpty()){SceneAction(Player,Key);return;}
    const int32 PriorCount = Count;
    int32 Affected=1;
    if (Key == EKeys::LeftMouseButton)
    {
        const int32 Id = bCanPlace ? Place(Player) : 0;
        if (!bCanPlace) Message(Status);
        const FString Result = Id ? TEXT("Placed") : (bCanPlace ? FString(TEXT("CreateFailed")) : Reason);
        Record(Player, TEXT("Place"), Result, Id, SizeMM, Preview, Before, PriorCount);
        if (Id)
        {
            Player.SoundEvent(ERoomCue::Place,HitPoint/MM,FString::FromInt(Id));
            DropEdges();
        }
    }
    else
    {
        const FPart* Selected = Parts.Find(TargetId);
        if(Selected && Selected->Group)
        {
            int32 Members=0;
            for(const auto& Entry:Parts) if(Entry.Value.Group==Selected->Group)++Members;
            if(Members==2)Affected=2;
        }
        const FIntVector Original = Selected ? Selected->Size : FIntVector::ZeroValue;
        const FBox OriginalBox = Selected ? Selected->Box : FBox(ForceInit);
        // The current sight line and the current support graph must both allow removal.
        // This is transient: it must not be cached with the graph. A player can step
        // onto the same part between selection and confirmation.
        const bool Standing = Selected && Selected->Body.Get()==Player.GetMovementBaseObject();
        if(BusyWood(TargetId)){ Message(TEXT("先拆除转轴，再回收连接件"));return; }
        const bool Allowed = Selected && !Standing && bCanRecycle && SupportedWithout(TargetId);
        const bool Done = Allowed && Recycle();
        if (!Allowed)
        {
            FIntPoint Bad(0,0);
            if(Standing) Message(TEXT("请先离开脚下的木件再回收"));
            else if(TargetId && !EveryPartRooted(Parts,TargetId,&Bad))
            {
                Message(FString::Printf(TEXT("木件 #%d 将悬空，请先补支撑"),Bad.X));
                ShowRejected(Bad.X);
                ErrorHit=TEXT("wood");
            }
            else Message(TEXT("请对准近处自己放置的木块"));
        }
        const FString Result = Done ? TEXT("Recycled") : Standing ? TEXT("Standing") : (Allowed ? TEXT("DestroyFailed") :
            (TargetId ? TEXT("Supporting") : (HitDistanceMM >= 0 && HitDistanceMM <= ReachMM ? TEXT("NotOwned") : TEXT("NoTarget"))));
        Record(Player, TEXT("Recycle"), Result, TargetId, Original, OriginalBox, Before, PriorCount);
        // Use the just-confirmed actual point. The next preview may be metres
        // behind a 6 mm post, or have no surface at all.
        if(Done) Player.SoundEvent(ERoomCue::Recover,HitPoint/MM,FString::FromInt(TargetId));
    }
    if (Count != PriorCount) Commit(Player,Count>PriorCount?TEXT("放置"):Affected>1?TEXT("回收及解组"):TEXT("回收"),Affected);
    Update(Player, 0);
}

void FStudyBuilder::Update(AStudyCharacter& Player, float Dt)
{
    SceneAim=0;
    SceneHint.Reset(); SceneHit.Reset();
    ON_SCOPE_EXIT {
        if(ScenePick && (SceneAim!=ScenePick || SceneHit!=PickHit || Sequence!=PickSequence))ClearScenePreview();
        if(!ErrorHit.IsEmpty() && ((SceneHit!=ErrorHit && !(TargetId && ErrorHit==TEXT("wood"))) || !bActive || IsLoose() || bSelecting)) ClearWarning();
        if(bWholeChair && !(SceneAim & 0xffffff)){bWholeChair=false;WholeIndex=-1;}
        ShowLift(Player);
    };
    ExpireDesign(Player);
    FadeNotice(Dt);
    if (bMeasuring) { UpdateMeasure(Player); return; }
    if (IsLoose()) { RefreshLoose(Player); return; }
    PlaceConflict=0;
    if(!PlanSlot) SurfaceAxis=-1;
    Face = -1;
    FaceSign = 0;
    LooseHint.Reset();
    if (PlanSlot) { RefreshPlan(Player, false); return; }
    bCanPlace = bCanRecycle = bFoundation = false;
    TargetId = 0;
    Preview = FBox(ForceInit);
    Target.Reset();

    UWorld* World = Player.GetWorld();
    const double Scale = Player.GetBodyScale();
    Eye = Player.GetPawnViewLocation();
    Forward = Player.GetControlRotation().Vector();
    Near = 20. * MM * Scale;
    const double Reach = 3500. * MM * Scale;
    ReachMM = Reach / MM;
    HitPoint = AnchorPoint = FVector::ZeroVector;
    HitDistanceMM = AnchorDistanceMM = -1.;
    if (bMoving) RefreshMove(Player, false);
    auto Reject = [this](const TCHAR* Why, const TCHAR* Hint)
    {
        Reason = Why;
        Status = Hint;
    };
    FHitResult Hit;
    FCollisionQueryParams Ray(SCENE_QUERY_STAT(WoodAim), false, &Player);
    // Look as far as the opposite corner to distinguish a miss from an
    // unreachable surface. Never expose distant objects to the recycle action.
    if (!World->LineTraceSingleByChannel(Hit, Eye, Eye + Forward * (14000. * MM), ECC_Visibility, Ray))
        return Reject(TEXT("NoSurface"), TEXT("请瞄准近处表面   /   V 看向脚前"));
    HitPoint = Hit.ImpactPoint;
    HitDistanceMM = FVector::Dist(Eye, HitPoint) / MM;
    if (FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")) && GFrameCounter%5==0)
        UE_LOG(LogTemp,Display,TEXT("DeskAim frame=%llu component=%s item=%d hit=%.9f,%.9f,%.9f distance=%.9f reach=%.9f"),
            GFrameCounter,*GetNameSafe(Hit.GetComponent()),Hit.Item,HitPoint.X/MM,HitPoint.Y/MM,HitPoint.Z/MM,HitDistanceMM,ReachMM);
    if (Hit.bStartPenetrating || FVector::DotProduct(HitPoint - Eye, Forward) < Near)
        return Reject(TEXT("Occluded"), TEXT("视线受阻，请稍稍后退"));
    if (HitDistanceMM > ReachMM)
        return Reject(TEXT("OutOfReach"), TEXT("目标太远   /   走近或按 V 看脚前"));

    SurfaceAxis=FaceAxis(Hit.ImpactNormal);
    SurfaceSign=Hit.ImpactNormal[SurfaceAxis]>0?1:-1;
    TargetId = Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Hit.GetComponent()));
    if (bSelecting)
    {
        LooseHint.Reset();
        Reason = TargetId ? TEXT("Ready") : TEXT("NotOwned");
        return;
    }
    if(!TargetId && bActive && !bCatalog && !bNumber && !ChoosingSlot() && !Aligning() && !bMoving)
        SeeScene(Player,Hit.GetComponent());
    const FPart* Parent = Parts.Find(TargetId);
    if (Parent)
    {
        if (CheckedId != TargetId)
        {
            CheckedId = TargetId;
            bCachedRemoval = SupportedWithout(TargetId);
        }
        const bool Standing=Parent->Body.Get()==Player.GetMovementBaseObject();
        bCanRecycle = bCachedRemoval && !Standing;
        Target = bCanRecycle
            ? FString::Printf(TEXT("木块 #%d    可回收 %s"), TargetId, *Volume(Parent->VolumeMM3))
            : FString::Printf(TEXT("木块 #%d    仍在支撑其他木块"), TargetId);
        if (Parent->Group)
            Target = FString::Printf(TEXT("组 %d   /   #%d    仅回收本件   ·   %s"), Parent->Group, TargetId,
                bCanRecycle ? *Volume(Parent->VolumeMM3) : TEXT("仍在承托"));
        if(Standing) Target=FString::Printf(TEXT("木块 #%d    请先走开再回收脚下木件"),TargetId);
    }
    if(Released.Contains(TargetId))
        Target=FString::Printf(TEXT("散件 #%d · 左键选中后可拿起或固定"),TargetId);
    if(Player.UI && !Player.UI->Equipped())
    {
        Reason=TargetId?TEXT("Timber"):SceneAim?TEXT("Material"):TEXT("Surface");
        Status=SceneAim?TEXT("可预选取材"):TargetId?TEXT("可查看木件"):TEXT("先选用一个方案");
        return;
    }
    const int32 I = FaceAxis(Hit.ImpactNormal);
    const double Side = Hit.ImpactNormal[I] > 0 ? 1. : -1.;
    Face = I;
    FaceSign = Side > 0 ? 1 : -1;
    if (Flush[I]) return Reject(TEXT("FaceAxis"),TEXT("只能沿面齐边，请换面或右键取消"));
    FBox Support(ForceInit);
    if(Mobile(TargetId))
        return Reject(TEXT("MovingPanel"),TEXT("活动板不能承托新木件，请对准地面或固定件"));
    if (Parent) Support = Parent->Box;
    else if (I != 2 || Side < 0. || !RoomBox(Hit.GetComponent(), Hit.Item, Support, Hit.ImpactPoint))
        return Reject(TEXT("NoSupport"), Player.bHarbor?TEXT("这里保留 · 可在地板、裸木桌面或自建件上放置"):TEXT("请对准地面、台面或自建木块"));
    if (FMath::Abs(Hit.ImpactNormal[I]) < .999)
        return Reject(TEXT("NoSupport"), TEXT("需要平整的支撑面"));

    const FVector Half = FVector(SizeMM.X, SizeMM.Y, SizeMM.Z) * (.5 * MM);
    FVector Center = HitPoint;
    for (int32 J = 0; J < 3; ++J)
    {
        if (J == I) continue;
        if (Flush[J] != 0)
            Center[J] = Flush[J] > 0 ? Support.Max[J] - Half[J] : Support.Min[J] + Half[J];
        else if (Parent && bSnap)
            Center[J] = J == 2 ? Support.Min.Z + Half.Z : Support.GetCenter()[J];
        else
            Center[J] = FMath::Clamp(FMath::RoundToDouble(HitPoint[J] / MM) * MM,
                Support.Min[J] + Epsilon, Support.Max[J] - Epsilon);
    }
    Center[I] = Side > 0 ? Support.Max[I] : Support.Min[I];
    AnchorPoint = Center;
    // Bottom-aligned side pieces can be taller than their parent. Check the
    // midpoint of the actual joint, not a point in the air above the parent.
    if (Parent && bSnap && I != 2)
        AnchorPoint.Z = Support.Min.Z + FMath::Min(Half.Z, Support.GetExtent().Z);
    // Use the midpoint of the shared patch, even for overhanging or wider parts.
    if (Aligning())
    {
        for (int32 J = 0; J < 3; ++J)
            if (I != J)
                AnchorPoint[J] = (FMath::Max(Center[J]-Half[J],Support.Min[J]) +
                    FMath::Min(Center[J]+Half[J],Support.Max[J]))*.5;
    }
    AnchorDistanceMM = FVector::Dist(AnchorPoint, Eye) / MM;
    Center[I] += Side * Half[I];
    Preview = FBox(Center - Half, Center + Half);

    const FTimberBounds Proposed(Preview, SizeMM);
    if (Parent ? FTimberBounds(Support, Parent->Size).Classify(Proposed) != EWoodJoint::Face
               : !RoomFaceContact(Support, Preview))
        return Reject(TEXT("NoSupport"), TEXT("木块需要面接触"));
    if (AnchorDistanceMM > ReachMM)
    {
        if (Aligning()) return Reject(TEXT("SnapTooFar"),TEXT("齐边接点太远，请走近或右键取消"));
        if (Parent && bSnap) return Reject(TEXT("SnapTooFar"), TEXT("吸附位置太远   /   G 关闭居中"));
        return Reject(TEXT("OutOfReach"), TEXT("超出建造范围"));
    }
    // The reticle being clear does not imply the snapped position is visible.
    // Stop just outside the supporting face to avoid hitting the support itself.
    FVector VisiblePoint = AnchorPoint;
    VisiblePoint[I] += Side * Epsilon;
    if (FVector::DotProduct(AnchorPoint - Eye, Forward) < Near ||
        World->LineTraceTestByChannel(Eye, VisiblePoint, ECC_Visibility, Ray))
        return Reject(TEXT("Occluded"), Aligning() ? TEXT("齐边接点被遮挡，请换个方向") : Parent && bSnap ? TEXT("吸附位置被遮挡   /   G 关闭居中") : TEXT("目标位置被遮挡"));
    if (CostMM3() > BalanceMM3)
        {
            Reject(TEXT("NotEnough"),TEXT("木材不足"));
            const int32 W=FMath::Min<int64>(100,BalanceMM3);
            const int32 D=W?FMath::Min<int64>(50,BalanceMM3/W):0;
            const int32 H=D?FMath::Min<int64>(10,BalanceMM3/(W*D)):0;
            const FString Tip=W?FString::Printf(TEXT("可试 %d×%d×%d mm"),W,D,H):FString(TEXT("先取材"));
            Status=FString::Printf(TEXT("缺 %s    %s"),*Volume(CostMM3()-BalanceMM3),*Tip);return;
        }
    if (FreeCount()<=0 || NextId == MAX_int32)
        return Reject(TEXT("Capacity"), TEXT("已达本版木块数量上限"));
    if (!HarborSurface::Bounds(Preview,Player.bHarbor))return Reject(TEXT("Bounds"),TEXT("超出房间边界"));
    if(HarborSurface::Reserved(Preview,Player.bHarbor))return Reject(TEXT("Passage"),Player.bHarbor?TEXT("请留出画前通道和圆座"):TEXT("请给显示器入口留一条路"));
    if (BlocksHome(Preview, SizeMM,Player.bHarbor))
        return Reject(TEXT("Home"), Scale < .1 ? TEXT("出生区请留空   /   R 后先侧走再缩小") : TEXT("请留出出生位置   /   移到别处"));
    if (IntersectsPlayer(Player, Preview))
        return Reject(TEXT("Player"), TEXT("会碰到自己，请稍稍后退"));
    // Visibility above still uses the complete scene. For occupancy, separate
    // wood from room queries so Chaos rounding cannot overrule the saved grid.
    for (const auto& Item : Parts)
    {
        const FPart& Other = Item.Value;
        if (Proposed.Classify(FTimberBounds(Other.Box, Other.Size)) == EWoodJoint::Overlap)
        {
            PlaceConflict=Item.Key;
            return Reject(TEXT("Overlap"), TEXT("木件相交，请换落点或调整三边"));
        }
        // Reserve the original closed box above. Also query the actual
        // rotated collider so a newly placed obstacle cannot spawn in it.
        if (!Mobile(Item.Key))
            if (auto* Body = Other.Body.Get()) Ray.AddIgnoredComponent(Body);
    }
    if(!ClearLive(Preview))
        return Reject(TEXT("SleeveSpace"),TEXT("挡住了轴套或门板的复位位置"));
    const FCollisionShape ClearBox = FCollisionShape::MakeBox(Half - FVector(Epsilon));
    if(!Player.bHarbor && FKeyDeck::InTravel(World,Preview))return Reject(TEXT("KeyTravel"),TEXT("须让出键程   /   请把桥搭高"));
    if ((Player.bHarbor?HarborSurface::Overlap(Preview):DormSurface::Overlap(Preview,Removed)) || World->OverlapBlockingTestByChannel(Center, FQuat::Identity, ECC_Pawn, ClearBox, Ray) ||
        World->OverlapBlockingTestByChannel(Center, FQuat::Identity, ECC_Visibility, ClearBox, Ray))
        return Reject(TEXT("Overlap"), TEXT("与房间或家具相交，请换落点"));

    bFoundation=(Player.bHarbor?HarborSurface::Base(Preview):DormSurface::Base(Preview,Removed))!=nullptr;
    if(!Parent && !bFoundation)return Reject(TEXT("NoSupport"),TEXT("请找一处平整的落点"));
    bCanPlace = true;
    Reason = TEXT("Ready");
    Status = Parent ? TEXT("可放置   /   连接木块") : TEXT("可放置   /   固定");
}

void FStudyBuilder::CheckPlan(AStudyCharacter& Player)
{
    SurfaceAxis=-1;
    PlanBoxes.Reset();
    Candidate.Reset();
    bCanPlace = bCanRecycle = false;
    Preview = FBox(ForceInit);
    Target.Reset();
    TargetId = 0;
    HitPoint = AnchorPoint = FVector::ZeroVector;
    HitDistanceMM = AnchorDistanceMM = -1.;
    Eye = PlanEye;
    Forward = PlanDir;
    Near = 20. * MM * PlanScale;
    ReachMM = 3500. * PlanScale;
    auto Reject = [this](const TCHAR* Code, const TCHAR* Detail)
    {
        Reason = Code;
        Status = Detail;
    };
    FHitResult Hit;
    FCollisionQueryParams Ray(SCENE_QUERY_STAT(PlanAim), false, &Player);
    UWorld* World = Player.GetWorld();
    if (!World->LineTraceSingleByChannel(Hit, Eye, Eye + Forward * (14000. * MM), ECC_Visibility, Ray))
        return Reject(TEXT("NoSurface"), TEXT("瞄准上表面   /   V 看向脚前"));
    HitPoint = Hit.ImpactPoint;
    HitDistanceMM = FVector::Dist(Eye, HitPoint) / MM;
    if (FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")) && GFrameCounter%5==0)
        UE_LOG(LogTemp,Display,TEXT("DeskAim frame=%llu component=%s item=%d hit=%.9f,%.9f,%.9f distance=%.9f reach=%.9f"),
            GFrameCounter,*GetNameSafe(Hit.GetComponent()),Hit.Item,HitPoint.X/MM,HitPoint.Y/MM,HitPoint.Z/MM,HitDistanceMM,ReachMM);
    if (Hit.bStartPenetrating || FVector::DotProduct(HitPoint - Eye, Forward) < Near)
        return Reject(TEXT("Occluded"), TEXT("视线受阻，请退后"));
    if (HitDistanceMM > ReachMM)
        return Reject(TEXT("OutOfReach"), TEXT("目标太远，请走近"));
    SurfaceAxis=FaceAxis(Hit.ImpactNormal);
    SurfaceSign=Hit.ImpactNormal[SurfaceAxis]>0?1:-1;
    TargetId = Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Hit.GetComponent()));
    if (Hit.ImpactNormal.Z < .999)
        return Reject(TEXT("Side"), TEXT("请对准上表面，不能从侧面或底面复造"));
    const FPart* Parent = Parts.Find(TargetId);
    const bool Snap = Parent && bPlanSnap;
    FBox Support(ForceInit);
    if (Parent) Support = Parent->Box;
    else if (!RoomBox(Hit.GetComponent(), Hit.Item, Support, Hit.ImpactPoint))
        return Reject(TEXT("NoSupport"), TEXT("需要地面、台面或木块顶面"));

    for (int32 J=0; J<3; ++J)
    {
        const double V = J == 2 ? Support.Max.Z : Snap ? Support.GetCenter()[J] :
            FMath::Clamp(FMath::RoundToDouble(HitPoint[J]/MM)*MM,Support.Min[J]+Epsilon,Support.Max[J]-Epsilon);
        RawFoot[J] = double(StudyUnits::ToNanometres(V))*MM/StudyUnits::NanometresPerMM;
        if (J<2 && Align[J])
        {
            Reference[J] = TargetId;
            Guides[J] = Support;
        }
    }
    FitEnvelope(RawFoot);
    AnchorPoint = RawFoot + FVector(double(Shift[0]),double(Shift[1]),0.)*(MM/StudyUnits::NanometresPerMM);
    AnchorDistanceMM = FVector::Dist(Eye,AnchorPoint)/MM;
    const FStudyPlan& Plan = CurrentPlan();
    const int32 N = Oriented.Num();
    for (int32 I=0; I<N; ++I) PlanBoxes.Add(Transformed(I,RawFoot));
    if (AnchorDistanceMM > ReachMM)
        return Reject(Snap && Align==FIntPoint::ZeroValue ? TEXT("SnapTooFar") : TEXT("OutOfReach"), Snap && Align==FIntPoint::ZeroValue ? TEXT("中心太远   /   G 关闭吸附") : TEXT("落点超出触及距离"));
    if (FVector::DotProduct(AnchorPoint - Eye,Forward) < Near ||
        World->LineTraceTestByChannel(Eye, AnchorPoint + FVector::UpVector * Epsilon, ECC_Visibility, Ray))
        return Reject(TEXT("Occluded"), TEXT("落点被遮挡，请调整视角或吸附"));
    if (N < 2 || N > FreeCount() || NextId > MAX_int32 - N || NextGroup == MAX_int32)
        return Reject(TEXT("Capacity"), TEXT("木块或编号已达上限"));
    if (Plan.Cost > BalanceMM3)
        { Reject(TEXT("NotEnough"),TEXT("木材不足")); Status=FString::Printf(TEXT("整组还缺 %lld mm³   先回收木料"),Plan.Cost-BalanceMM3);return; }
    if (Parent ? FTimberBounds(Support,Parent->Size).Classify(FTimberBounds(PlanBoxes[0],Oriented[0].Size)) != EWoodJoint::Face
               : !RoomFaceContact(Support,PlanBoxes[0]))
    {
        Conflict = FIntPoint(NextId,TargetId);
        return Reject(TEXT("NoSupport"),TEXT("底脚未贴合台面"));
    }

    // Reconstruct all logical boxes using exactly the centres that survive a cold load.
    Candidate = Parts;
    for (auto& Entry : Candidate)
    {
        FPart& Old = Entry.Value;
        FVector C = Old.Box.GetCenter();
        for (int32 I=0; I<3; ++I)
            C[I] = double(StudyUnits::ToNanometres(C[I]))*MM/StudyUnits::NanometresPerMM;
        Old.Box = FBox::BuildAABB(C,FVector(Old.Size)*(.5*MM));
    }
    for (int32 I=0; I<N; ++I)
    {
        if(!ClearLive(PlanBoxes[I]))return Reject(TEXT("Overlap"),TEXT("活动木件占用位置"));
        if (IntersectsPlayer(Player,PlanBoxes[I]))
        {
            Conflict.X = NextId+I;
            return Reject(TEXT("Player"), TEXT("木块将碰到自己，请移开"));
        }
        FPart& New = Candidate.Add(NextId+I);
        New.Box = PlanBoxes[I];
        New.Size = Oriented[I].Size;
        New.Group = NextGroup;
        New.VolumeMM3 = int64(New.Size.X)*New.Size.Y*New.Size.Z;
    }
    FString Error;
    if (!ValidateLayout(Player,Candidate,Error,&Conflict))
    {
        return Reject(*Error, Error == TEXT("NoSupport") ? TEXT("有木块失去支撑，请换个位置") :
            Error == TEXT("Bounds") ? TEXT("超出房间边界") :
            Error == TEXT("Home") ? TEXT("需留出出生位置") :
            Error == TEXT("Passage") ? TEXT("请留出入口通道与预留圆座") :
            Error == TEXT("RoomOverlap") ? TEXT("与房间设施重叠") : TEXT("与已有木块重叠"));
    }
    Reason = TEXT("Ready");
    Status = TEXT("可以建造   /   左键放置整组");
    bCanPlace = true;
}

// Both restoration and removal use the same connectivity test. Persistent IDs
// are positive, so Excluded == 0 checks a complete candidate world.
template <typename TGraph>
static bool EveryPartRooted(const TGraph& Parts, int32 Excluded, FIntPoint* Issue, int32 Moving)
{
    // Traverse from every base so bridges with another path to the floor remain removable.
    TSet<int32> Seen;
    TArray<int32> Open;
    for (const auto& P : Parts)
    {
        if (P.Key != Excluded && P.Key!=Moving && P.Value.bFoundation)
        {
            Open.Add(P.Key);
            Seen.Add(P.Key);
        }
    }
    while (!Open.IsEmpty())
    {
        const int32 Current = Open.Pop(EAllowShrinking::No);
        for (const int32 Id : Parts.FindChecked(Current).Neighbours)
        {
            if (Id == Excluded || Id==Moving || Seen.Contains(Id)) continue;
            Seen.Add(Id);
            Open.Add(Id);
        }
    }
    if (Issue)
        for (const auto& Entry : Parts)
            if (Entry.Key!=Excluded && Entry.Key!=Moving && !Seen.Contains(Entry.Key)) { Issue->X = Entry.Key; break; }
    return Seen.Num() == Parts.Num() - (Excluded ? 1 : 0) - (Moving && Moving!=Excluded ? 1 : 0);
}

namespace SpindleLayout
{
    struct FStock
    {
        FVector C,H;
        FQuat R;
        double Radius=0.;
        double Range(const FVector& Axis)const{return R.UnrotateVector(Axis).GetAbs().Dot(H);}
        double Gap(const FStock& Other)const
        {
            const FVector Shift=Other.C-C;
            if(Radius||Other.Radius)
            {
                if(Radius&&Other.Radius)return Shift.Size()-Radius-Other.Radius;
                const auto& Box=Radius?Other:*this;
                auto Outside=Box.R.UnrotateVector(Shift).GetAbs()-Box.H;
                return Outside.ComponentMax(FVector::ZeroVector).Size()+FMath::Min(0.,Outside.GetMax())-FMath::Max(Radius,Other.Radius);
            }
            double G=FMath::Abs(Shift.Z)-H.Z-Other.H.Z;
            for(auto Dir:{R.GetAxisX(),R.GetAxisY(),Other.R.GetAxisX(),Other.R.GetAxisY()})
                G=FMath::Max(G,FMath::Abs(Shift.Dot(Dir))-Range(Dir)-Other.Range(Dir));
            return G;
        }
    };
    template<class PartsT> FString Validate(const PartsT& Pieces,const FWoodAxis& A)
    {
        const auto* Rod=Pieces.Find(A.Board);
        if(!Rod)return TEXT("木轴已经变化");
        const FVector Size=A.Blank(Rod->Size);
        TArray<FStock> Boxes;
        Boxes.Add(FStock{FVector::ZeroVector,Size*.5,FQuat::Identity});
        for(const auto& T:A.Mounts)
        {
            auto* Wood=Pieces.Find(T.Id);
            if(!Wood)return TEXT("夹件已经回收");
            if(Wood->Group)for(const auto& It:Pieces)
                if(It.Value.Group==Wood->Group&&!A.Clamped(It.Key))return TEXT("同组的木料须一起夹装");
            const FVector D(Wood->Size);
            auto Shaped=T.SizeOf(D);
            FStock P{T.At(Size.Z,Shaped.Z),Shaped*.5,T.Rotation(),T.Radius(D)};
            for(const auto& Other:Boxes)if(P.Gap(Other)<-.01)
                return FString::Printf(TEXT("夹件 #%d 与已装木料重叠，请调整夹点"),T.Id);
            Boxes.Add(P);
        }
        TSet<int> Seen;Seen.Add(0);
        for(int N=0;N<Boxes.Num();N++)
        {
            const int Before=Seen.Num();
            for(int I=1;I<Boxes.Num();I++)if(!Seen.Contains(I))
                for(int J=0;J<Boxes.Num();J++)if(Seen.Contains(J)&&Boxes[I].Gap(Boxes[J])<.02)
                {Seen.Add(I);break;}
            if(Before==Seen.Num())break;
        }
        for(int I=1;I<Boxes.Num();I++)if(!Seen.Contains(I))
            return FString::Printf(TEXT("夹件 #%d 未接到轴或其他夹件 · 先调位置或拆远件"),A.Mounts[I-1].Id);
        return {};
    }
}
FString FStudyBuilder::ClipError(const FWoodAxis& A)const{return SpindleLayout::Validate(Parts,A);}
bool FStudyBuilder::JointRootOK(const FWoodAxis& A,const FWoodAxis& Root)const
{
    if(!A.PinJoint()||!Parts.Contains(Root.Board)||!Parts.Contains(A.PivotMember))return false;
    FVector Point;FQuat Rot;
    return A.Socket(Root,Root.Blank(Parts.FindChecked(Root.Board).Size),FVector(Parts.FindChecked(A.PivotMember).Size),Point,Rot);

}

bool FStudyBuilder::MountCompatible(const TMap<int32,FPart>& Layout,const FWoodAxis& Link)const
{
    if(!Link.Active())return Link==FWoodAxis();
    if(!Link.Valid())return false;
    const auto* S=Layout.Find(Link.Post);
    const auto* L=Layout.Find(Link.Board);
    if(!S||!L||L->Group||!EveryPartRooted(Layout,Link.Board))return false;
    if(Link.Continuous)
    {
        if(Link.PinJoint())return SpindleLayout::Validate(Layout,Link).IsEmpty();
        const FVector D=Link.Stock(L->Size);

        if(FMath::Abs(Link.Along)+.5*D.X>S->Size[Link.Span]*.5||FMath::Abs(Link.Across)+.5*D.Y>S->Size[Link.Depth()]*.5)return false;
        return SpindleLayout::Validate(Layout,Link).IsEmpty();
    }
    if(!Link.Mounts.IsEmpty()&&!SpindleLayout::Validate(Layout,Link).IsEmpty())return false;
    if(!Link.Assembly&&Link.Axis==2)
    {
        const auto Height=L->Box.GetCenter()[Link.Axis]+double(Link.StationUM)*.001*MM;
        if(Height<L->Box.Min[Link.Axis]+.99*MM||Height>L->Box.Max[Link.Axis]-.99*MM||
           Height<S->Box.Min[Link.Axis]-.01*MM||Height>S->Box.Max[Link.Axis]+.01*MM)return false;
    }
    else if(Link.Assembly&&Link.StationUM)return false;
    else if(!Link.Assembly&&FMath::Abs(Link.StationUM)>(L->Size[Link.Axis]*500-990))return false;
    const double Depth=L->Size[Link.Depth()],Span=L->Size[Link.Span];
    if(Depth<2.||Span<12.||L->Size[Link.Axis]<12||Depth*1.3>Span)return false;
    if(Link.Assembly)
    {
        FWoodBearingKit Kit;
        if(!Kit.Layout(Link,S->Box,L->Box))return false;
        for(const auto& Pair:Layout)
        {
            if(Link.Contains(Pair.Key))continue;
            const FBox Check=Pair.Value.Box.ExpandBy(-.01*MM);
            for(const auto* Pieces:{&Kit.Moving,&Kit.Seats})for(const auto& Bar:*Pieces)
                if(Check.Intersect(Bar.Bounds))return false;
        }
    }
    const double Gap=FMath::Clamp(Span*.24,12.,120.)*MM;
    const FVector Separation=((L->Box.GetCenter()-S->Box.GetCenter()).GetAbs()-
        L->Box.GetExtent()-S->Box.GetExtent()).ComponentMax(FVector::ZeroVector);
    return Separation.Size()<=Gap+.00001*MM;
}

bool FStudyBuilder::SupportedWithout(int32 Excluded) const
{
    return !BusyWood(Excluded)&&EveryPartRooted(Parts,Excluded)&&
        StableGraph(Parts,Hinges.Num()?Axes():TArray<FWoodAxis>{},[&](){TArray<int32> Local;Released.GetKeys(Local);return Local;}(),Excluded);
}

bool FStudyBuilder::ValidateLayout(AStudyCharacter& Player, TMap<int32, FPart>& Layout, FString& Error, FIntPoint* Issue,uint64 CandidateMask,int RoomOverride) const
{
    const bool Study=RoomOverride<0?Player.bHarbor:RoomOverride==1;
    const bool Here=Study==Player.bHarbor;
    if(Study?!HarborSurface::Index().Good:!DormSurface::Index().Good){Error=TEXT("SceneIndex");return false;}
    UWorld* World = Player.GetWorld();
    if(CandidateMask==MAX_uint64)CandidateMask=Removed;
    if (!World)
    {
        Error = TEXT("InvalidScene");
        return false;
    }

    // Room queries exclude the old timber. The pairwise pass below includes
    // every unmoved board as well as the complete translated assembly.
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WoodRestore), false, &Player);
    for (const auto& Entry : Parts)
        if (auto* Collider = Entry.Value.Body.Get()) Query.AddIgnoredComponent(Collider);
    if(auto* Scene=FDormScene::Get(World))
    {
        for(const auto& Surface:SceneRates::Parts)
            if(Surface.Unit>=0 && (CandidateMask & (1ULL<<Surface.Unit)))
                if(auto* Body=Scene->Component(Surface))Query.AddIgnoredComponent(Body);
    }
    for (auto& Entry : Layout)
    {
        FPart& Part = Entry.Value;
        const FBox& Box = Part.Box;
        if (!Box.IsValid || Box.Min.ContainsNaN() || Box.Max.ContainsNaN() ||
            !Box.GetSize().Equals(FVector(Part.Size) * MM, Epsilon) ||
            !HarborSurface::Bounds(Box,Study))
        {
            if (Issue) Issue->X = Entry.Key;
            Error = TEXT("Bounds");
            return false;
        }
        if(HarborSurface::Reserved(Box,Study)){if(Issue)Issue->X=Entry.Key;Error=TEXT("Passage");return false;}
        if (BlocksHome(Box, Part.Size,Study))
        {
            if (Issue) Issue->X = Entry.Key;
            Error = TEXT("Home");
            return false;
        }
        const FCollisionShape ClearBox = FCollisionShape::MakeBox(Box.GetExtent() - FVector(Epsilon));
        if(!Study && DormKeys::TravelBox(Box)){if(Issue)Issue->X=Entry.Key;Error=TEXT("KeyTravel");return false;}
        if ((Study?HarborSurface::Overlap(Box):DormSurface::Overlap(Box,CandidateMask)) ||
            (Here && !(Part.Body.IsValid()&&Parts.Contains(Entry.Key)&&Parts.FindChecked(Entry.Key).Body==Part.Body&&
              Parts.FindChecked(Entry.Key).Box.GetCenter().Equals(Box.GetCenter(),.00001)&&Parts.FindChecked(Entry.Key).Box.GetSize().Equals(Box.GetSize(),.00001)) &&
              (World->OverlapBlockingTestByChannel(Box.GetCenter(), FQuat::Identity, ECC_Pawn, ClearBox, Query) ||
            World->OverlapBlockingTestByChannel(Box.GetCenter(), FQuat::Identity, ECC_Visibility, ClearBox, Query))))
        {
            if (Issue) Issue->X = Entry.Key;
            Error = TEXT("RoomOverlap");
            return false;
        }
        Part.Neighbours.Reset();
        const TCHAR* Support=Study?HarborSurface::Base(Box):DormSurface::Base(Box,CandidateMask);
        Part.bFoundation=Support!=nullptr;
        if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")) && Layout.Num()<=64)
            UE_LOG(LogTemp,Display,TEXT("DormRoot frame=%llu mask=%lld id=%d base=%s"),GFrameCounter,int64(CandidateMask),Entry.Key,Support?Support:TEXT("-"));
    }

#if !UE_BUILD_SHIPPING
    if (bQA && Layout.Num() == 3 && Layout.Contains(2) && Layout.Contains(3) &&
        FParse::Param(FCommandLine::Get(), TEXT("WorldTrace")))
    {
        const FPart& B = Layout.FindChecked(2);
        const FPart& C = Layout.FindChecked(3);
        const FTimberBounds Left(B.Box, B.Size), Right(C.Box, C.Size);
        const int64 D = Left.Intersection(Right, 1);
        if (FMath::Abs(D) <= ContactNm + 1)
        {
            const double Raw = FMath::Min(B.Box.Max.Y, C.Box.Max.Y) - FMath::Max(B.Box.Min.Y, C.Box.Min.Y);
            UE_LOG(LogTemp, Display, TEXT("JointR1 yB=%.17f,%.17f yC=%.17f,%.17f rawUU=%.17f epsUU=%.17f diffNM=%lld relation=%s"),
                B.Box.Min.Y, B.Box.Max.Y, C.Box.Min.Y, C.Box.Max.Y, Raw, Epsilon, D, JointName(Left.Classify(Right)));
        }
    }
#endif
    // Sort and prune with the same endpoints as the narrow-phase test.
    struct FEntry
    {
        int32 Key;
        FTimberBounds Bounds;
    };
    TArray<FEntry> Sorted;
    Sorted.Reserve(Layout.Num());
    for (const auto& Item : Layout)
        Sorted.Add(FEntry{Item.Key, FTimberBounds(Item.Value.Box, Item.Value.Size)});
    Sorted.Sort([](const FEntry& A, const FEntry& B) { return A.Bounds.Lo[0] < B.Bounds.Lo[0]; });
    for (int32 I = 0; I < Sorted.Num(); ++I)
    {
        const FEntry& Left = Sorted[I];
        for (int32 J = I + 1; J < Sorted.Num(); ++J)
        {
            const FEntry& Right = Sorted[J];
            if (Right.Bounds.Lo[0] > Left.Bounds.Hi[0] + ContactNm) break;
            const EWoodJoint Joint = Left.Bounds.Classify(Right.Bounds);
            if (Joint == EWoodJoint::Overlap)
            {
                if (Issue)
                {
                    const bool RightChanged = !Parts.Contains(Right.Key) || Selection.Contains(Right.Key);
                    *Issue = RightChanged ? FIntPoint(Right.Key,Left.Key) : FIntPoint(Left.Key,Right.Key);
                }
                Error = TEXT("Overlap");
                return false;
            }
            if (Joint == EWoodJoint::Face)
            {
                Layout.FindChecked(Left.Key).Neighbours.Add(Right.Key);
                Layout.FindChecked(Right.Key).Neighbours.Add(Left.Key);
            }
        }
    }
    if (!EveryPartRooted(Layout, 0, Issue) ||
        (&Layout==&Candidate && !StableGraph(Layout,Player.bHarbor?TArray<FWoodAxis>{}:Axes(),
            [&](){TArray<int32> Local;Released.GetKeys(Local);return Local;}(),0,Issue)))
    {
        Error = TEXT("NoSupport");
        return false;
    }
    return true;
}

#if !UE_BUILD_SHIPPING
// Only invoked on a locked QA run with a dedicated sentinel. No parts installed or saved.
void FStudyBuilder::ProbeContacts(AStudyCharacter& Player) const
{
    for (int32 Mask : {1, 2, 4, 3, 7})
    for (int32 D : {-10001, -10000, -9999, 0, 9999, 10000, 10001})
    {
        if ((Mask == 3 || Mask == 7) ? (D != 0 && D != 10000) : D == 0) continue;
        const int64 A[3] = {-1954000000LL, 0, 10000000};
        int64 B[3] = {A[0], 0, 12000000};
        for (int32 AxisIndex = 0; AxisIndex < 3; ++AxisIndex)
            if (Mask & (1 << AxisIndex)) B[AxisIndex] = A[AxisIndex] + 14000000 - D;
        for (int32 Reverse : {0, 1})
        {
            TMap<int32, FPart> Layout;
            for (int32 N : {1, 2})
            {
                const int32 Id = Reverse ? 3 - N : N;
                const int64* Nm = Id == 1 ? A : B;
                FPart& Part = Layout.Add(Id);
                const int32 Side = Id == 1 ? 20 : 8;
                Part.Size = FIntVector(Side,Side,Side);
                Part.VolumeMM3 = Side * Side * Side;
                const FVector At = FVector(double(Nm[0]), double(Nm[1]), double(Nm[2])) * MM / StudyUnits::NanometresPerMM;
                Part.Box = FBox::BuildAABB(At, FVector(Side*MM*.5));
            }
            FString Error;
            const bool Ok = ValidateLayout(Player, Layout, Error);
            const FPart& First = Layout.FindChecked(1);
            const FPart& Second = Layout.FindChecked(2);
            const FTimberBounds One(First.Box, First.Size), Two(Second.Box, Second.Size);
            const bool Linked = First.Neighbours.Contains(2) && Second.Neighbours.Contains(1);
            UE_LOG(LogTemp, Display, TEXT("MatrixR1 mask=%d d=%d reverse=%d a=%lld,%lld,%lld b=%lld,%lld,%lld result=%s linked=%d direct=%s inverse=%s"),
                Mask, D, Reverse, A[0], A[1], A[2], B[0], B[1], B[2], Ok ? TEXT("OK") : *Error,
                int(Linked), JointName(One.Classify(Two)), JointName(Two.Classify(One)));
        }
    }
}
#endif

bool FStudyBuilder::InstallLayout(AStudyCharacter& Player, TMap<int32, FPart>& Layout, FString& Error)
{
    UWorld* World = Player.GetWorld();
    auto* Mode = World ? World->GetAuthGameMode<AStudyGameMode>() : nullptr;
    if (!Mode || !Parts.IsEmpty() || !Ids.IsEmpty())
    {
        Error = TEXT("InvalidScene");
        return false;
    }

    // Publish neither map until every registered collider matches the snapshot.
    TMap<TWeakObjectPtr<UPrimitiveComponent>, int32> Staged;
    for (auto& Entry : Layout)
    {
        FPart& Part = Entry.Value;
        UBoxComponent* Body = StudyWood::Create(World, Mode->WoodMesh(), Mode->WoodMaterial(),
            Part.Box.GetCenter(), Part.Box.GetSize(), Entry.Key);
        Part.Body = Body;
        if (!IsValid(Body) || !Body->IsRegistered() || !Body->IsCollisionEnabled() ||
            Body->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block ||
            Body->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block ||
            !Body->GetComponentLocation().Equals(Part.Box.GetCenter(), Epsilon) ||
            !(2. * Body->GetScaledBoxExtent()).Equals(Part.Box.GetSize(), Epsilon))
        {
            for (auto& Created : Layout)
            {
                if (UBoxComponent* Component = Created.Value.Body.Get())
                {
                    AActor* Piece = Component->GetOwner();
                    Piece->SetActorEnableCollision(false);
                    Piece->SetActorHiddenInGame(true);
                    Piece->Destroy();
                    Created.Value.Body.Reset();
                }
            }
            Error = TEXT("CreateFailed");
            return false;
        }
        Staged.Add(TWeakObjectPtr<UPrimitiveComponent>(Body), Entry.Key);
    }
    Parts = MoveTemp(Layout);
    Ids = MoveTemp(Staged);
    Count = Parts.Num();
    CheckedId = TargetId = 0;
    return true;
}

int32 FStudyBuilder::Place(AStudyCharacter& Player)
{
    UWorld* World = Player.GetWorld();
    auto* Mode = World->GetAuthGameMode<AStudyGameMode>();
    UBoxComponent* Box = Mode ? StudyWood::Create(World, Mode->WoodMesh(), Mode->WoodMaterial(),
        Preview.GetCenter(), Preview.GetSize(), NextId) : nullptr;
    if (!Box) { Message(TEXT("放置失败，木材未扣除")); return 0; }
    if (!Box->GetComponentLocation().Equals(Preview.GetCenter(), Epsilon) ||
        !(2. * Box->GetScaledBoxExtent()).Equals(Preview.GetSize(), Epsilon) ||
        !Box->IsCollisionEnabled() || Box->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block)
    {
        Box->GetOwner()->Destroy();
        Message(TEXT("木块尺寸或碰撞异常，未扣料"));
        return 0;
    }

    const int32 Id = NextId++;
    FPart Piece;
    Piece.Body = Box;
    Piece.Box = Preview;
    Piece.Size = SizeMM;
    Piece.VolumeMM3 = CostMM3();
    Piece.bFoundation = bFoundation;
    const FTimberBounds NewBounds(Preview, SizeMM);
    for (auto& Other : Parts)
    {
        if (NewBounds.Classify(FTimberBounds(Other.Value.Box, Other.Value.Size)) == EWoodJoint::Face)
        {
            Piece.Neighbours.Add(Other.Key);
            Other.Value.Neighbours.Add(Id);
        }
    }
    Parts.Add(Id, MoveTemp(Piece));
    Ids.Add(TWeakObjectPtr<UPrimitiveComponent>(Box), Id);
    BalanceMM3 -= CostMM3();
    Count = Parts.Num();
    CheckedId = 0;
    Message(FString::Printf(TEXT("已放置 #%d    −%s"), Id, *Volume(CostMM3())));
    Audit();
    return Id;
}

bool FStudyBuilder::Recycle()
{
    FPart* Part = Parts.Find(TargetId);
    if (!Part || !Part->Body.IsValid()) return false;
    if(BusyWood(TargetId))return false;
    WakeNear(Part->Box,TargetId);
    const TWeakObjectPtr<UPrimitiveComponent> Key(Part->Body.Get());
    if (!Part->Body->GetOwner()->Destroy()) { Message(TEXT("回收失败，木材未变动")); return false; }
    for (int32 Other : Part->Neighbours) Parts.FindChecked(Other).Neighbours.Remove(TargetId);
    const int64 Amount = Part->VolumeMM3;
    const int32 OldGroup = Part->Group;
    Ids.Remove(Key);
    Parts.Remove(TargetId);
    if (OldGroup)
    {
        FPart* Last = nullptr;
        int32 Members = 0;
        for (auto& Entry : Parts)
            if (Entry.Value.Group == OldGroup) { Last = &Entry.Value; ++Members; }
        if (Last && Members == 1) Last->Group = 0;
    }
    BalanceMM3 += Amount;
    Count = Parts.Num();
    CheckedId = 0;
    Message(FString::Printf(TEXT("已回收 #%d    +%s"), TargetId, *Volume(Amount)));
    Audit();
    return true;
}

void FStudyBuilder::Audit() const
{
#if DO_CHECK
    const int64 Total = BalanceMM3 + Measure();
    check((LooseId!=0)==Flight.IsValid()&&(!LooseId||Released.FindRef(LooseId)==Flight));
    int32 HeldCount=0;
    for(const auto& It:Released)
    {
        const auto& Part=Parts.FindChecked(It.Key);
        const bool HeldNow=It.Value->Held();
        HeldCount+=int(HeldNow);
        check(!ByWood(It.Key)&&!Part.Group&&Part.Body.IsValid()&&Part.Body->IsRegistered()&&
            Part.Body.Get()==It.Value->Box()&&Part.Body->IsSimulatingPhysics()!=HeldNow&&
            (!HeldNow||It.Key==LooseId)&&Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Part.Body.Get()))==It.Key);
    }
    check(HeldCount==int(IsHolding()));
    if (LooseId)
    {
        const FPart& P=Parts.FindChecked(LooseId);
        check(Flight && Flight->Box()==P.Body.Get() && P.Body.IsValid() && P.Body->IsSimulatingPhysics()!=IsHolding() &&
            P.Body->IsCollisionEnabled() && P.Body->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Ignore &&
            P.Body->GetCollisionResponseToChannel(ECC_Visibility)==ECR_Block && P.Group==0 &&
            P.Box.GetCenter().Equals(OriginBox.GetCenter(),.001) && Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(P.Body.Get()))==LooseId);
    }
    for(const auto& Joint:Hinges)
    {
        const auto& Mount=Joint.Value->Installed;
        check(Joint.Key==Mount.LinkId&&Mount.Valid()&&Parts.Contains(Mount.Post)&&Parts.Contains(Mount.Board));
        const auto& Fixed=Parts.FindChecked(Mount.Post);
        const auto& Moving=Parts.FindChecked(Mount.Board);
        check(!Moving.Group&&Fixed.Body.IsValid()&&Fixed.Body->IsSimulatingPhysics()==ActiveSupport(Mount.Post));
        check(Moving.Body.IsValid()&&Moving.Body->IsRegistered()&&Moving.Body->IsSimulatingPhysics()&&
            Moving.Body->IsPhysicsCollisionEnabled()&&Moving.Body->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block&&
            Moving.Body->GetCollisionResponseToChannel(ECC_Visibility)==ECR_Block&&
            Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Moving.Body.Get()))==Mount.Board);
    }
    check(Total == SceneRates::Credit(Removed) && BalanceMM3 >= 0 && Count == Ids.Num() && Count == Parts.Num());
#endif
}

// Flight is a reversible transaction. The one Parts entry retains its immutable
// original box for cancellation, but is detached from the rooted graph.
int32 FStudyBuilder::WouldLose(int32 Id) const
{
    FIntPoint Problem(0,0);
    TArray<int32> Local;Released.GetKeys(Local);
    StableGraph(Parts,Hinges.Num()?Axes():TArray<FWoodAxis>{},Local,Id,&Problem);
    return Problem.X;
}

bool FStudyBuilder::Inject(const TCHAR* File) const
{return false;}

void FStudyBuilder::ChangeLog(AStudyCharacter& Player,const TCHAR* Action,const FString& Result,int32 Id)
{
    Audit();
    if (!FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))) return;
    int64 Dynamic=0,Fixed=0,Held=0;
    int32 Bodies=0,Collisions=0,Movers=0;
    for (const auto& Pair:Parts)
    {
        const FPart& P=Pair.Value;
        if (!Mobile(Pair.Key)) Fixed+=P.VolumeMM3;
        else if (Pair.Key==LooseId&&IsHolding()) Held+=P.VolumeMM3;
        else Dynamic+=P.VolumeMM3;
        if (P.Body.IsValid() && P.Body->IsRegistered())
        {
            ++Bodies;
            if(OnSpindle(Pair.Key))
            {
                check(!P.Body->IsCollisionEnabled()&&OnSpindle(Pair.Key));
                ++Collisions; // that part's one shape is now in the axle compound
            }
            else Collisions+=P.Body->IsCollisionEnabled();
            Movers+=P.Body->IsSimulatingPhysics();
            check(Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(P.Body.Get()))==Pair.Key);
        }
    }
    check(BalanceMM3+Fixed+Dynamic+Held+AwayMM3==SceneRates::Credit(Removed) &&
          Count==Bodies&&Count==Collisions&&Movers==BoardCount()+Unbolted.Num()+Released.Num()-int(IsHolding()));
    UE_LOG(LogTemp,Display,TEXT("FixEvent action=%s result=%s id=%d active=%d selection=%s aim=%d hit=%.10f reach=%.10f scale=%.10f stock=%lld fixed=%lld flying=%lld count=%d bodies=%d collision=%d sim=%d next=%d nextgroup=%d seq=%lld dirty=%d planseq=%lld frame=%llu held=%lld"),
        Action,*Result,Id,LooseId,*SelectionText(),TargetId,HitDistanceMM,3500.*Player.GetBodyScale(),Player.GetBodyScale(),
        BalanceMM3,Fixed,Dynamic,Count,Bodies,Collisions,Movers,NextId,NextGroup,Sequence,int(bDirty),Plans.Sequence,GFrameCounter,Held);
    TraceState(Player,Action);
}

FString FStudyBuilder::ReleaseCheck(AStudyCharacter& Player,int32 Id,FString& Hint,bool Confirm) const
{
    const auto* P=Parts.Find(Id);
    auto Fail=[&](const TCHAR* Code,const FString& Why){Hint=Why;return FString(Code);};
    if (!Leased() || bReadOnly) return Fail(TEXT("ReadOnly"),TEXT("只读进度不能解除固定"));
    if (bDirty) return Fail(TEXT("Dirty"),TEXT("请先按 F5 保存"));
    if(!P)return Fail(TEXT("Missing"),TEXT("目标已变化"));
    if(ByWood(Id)||InRig(Id)||P->Group||(Player.UI&&Player.UI->Power.OnTimber(P->Box))){Hint=TEXT("Ctrl+G 装配 · R 释放 / F 固定");return TEXT("Assembly");}
    if(!P || !P->Body.IsValid() || !P->Body->IsRegistered())return Fail(TEXT("Invalid"),TEXT("请选择散件"));
    if(P->Body.Get()==Player.GetMovementBaseObject())return Fail(TEXT("Standing"),TEXT("脚下木件，请先离开"));
    if(HitDistanceMM>ReachMM)return Fail(TEXT("OutOfReach"),TEXT("太远，请走近"));
    if(TargetId!=Id)return Fail(TEXT("Sight"),FString::Printf(TEXT("重新瞄准选中的 #%d"),Id));
    if(Confirm || LiftSequence!=Sequence || LiftChecked!=Id)
    {
        LiftLost=WouldLose(Id);
        LiftSequence=Sequence;
        LiftChecked=Id;
    }
    if(LiftLost)return Fail(TEXT("Support"),FString::Printf(TEXT("仍在承托 #%d，不能解除"),LiftLost));
    if(IntersectsPlayer(Player,P->Box))return Fail(TEXT("Player"),TEXT("太近，请向后退"));
    Hint=TEXT("可解除");
    return TEXT("OK");
}

#include "StudyLanding.inl"

void FStudyBuilder::ShowLift(AStudyCharacter& Player)
{
    LiftLine.Reset();
    GripLine.Reset();
    bGripReady=false;
    if (!bActive || bMoving || bMeasuring || bCarryPaused || bExitPrompt || bCatalog || bNumber || ChoosingSlot() || PlanSlot || IsHolding())return;
    const int32 Selected=Selection.Num()==1?Selection.Array()[0]:0;
    const int32 Id=IsLoose()?LooseId:(bSelecting && Selected ? Selected:TargetId);
    const auto* P=Parts.Find(Id);
    if(!P || !P->Body.IsValid())return;
    const double Scale=Player.GetBodyScale();
    const double Radius=P->Body->GetScaledBoxExtent().Size()/MM;
    const double Need=StudyLift::MinimumHeight(Radius);
    const double Suggest=FMath::Max(13.84,FMath::CeilToDouble(Need*100.)/100.);
    const bool Fits=StudyLift::Fits(Radius,Scale);
    const FString Advice= !StudyLift::Fits(Radius,1.) ? TEXT("正常身高也拿不起"):
        Need<=13.84? TEXT("全身高尺寸合适"):
        FString::Printf(TEXT("%s  ·  至少 %.2f mm"),Fits?TEXT("尺寸合适"):TEXT("身高不足"),Suggest);
    LiftLine=FString::Printf(TEXT("%s #%d   %s"),IsLoose()?TEXT("活动"):Selected?TEXT("已选"):TEXT("瞄准"),Id,*Advice);
    FString Pick=TEXT("Fixed"),Can=TEXT("Loose");
    double FarMM=-1.;
    if (IsLoose())
    {
        if(!Flight->Stable()){Pick=TEXT("Moving");GripLine=TEXT("正在落稳");}
        else
        {
            const FGrip R=TestGrip(Player,P->Body.Get());
            Pick=R.Code;
            FarMM=R.Farthest;
            bGripReady=Pick==TEXT("OK");
            GripLine=FString::Printf(TEXT("已停稳   ·   %s"),*R.Hint);
        }
    }
    else
    {
        FString Hint;
        Can=ReleaseCheck(Player,Id,Hint,false);
        if (bSelecting)
        {
            if(Can==TEXT("Assembly"))LooseHint=Hint;
            else if (Can!=TEXT("OK")) LooseHint=Hint;
            else if (!Selected) LooseHint=TEXT("左键选择，再按 Enter 解除");
            else LooseHint=Fits?TEXT("Enter 可解除    /    落稳后检查拿取距离"):
                TEXT("Enter 可单独解除    /    当前身高拿不起");
        }
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")) && (GFrameCounter%4==0 || IsLoose()))
        UE_LOG(LogTemp,Display,TEXT("CarryHint frame=%llu id=%d selected=%d size=%d,%d,%d scale=%.10f min=%.10f pick=%s pin=%s release=%s fit=%d suggest=%.2f far=%.9f aim=%d ready=%d"),
            GFrameCounter,Id,Selected,P->Size.X,P->Size.Y,P->Size.Z,Scale,Need,*Pick,*Reason,*Can,int(Fits),Suggest,FarMM,TargetId,int(bPinReady));
}

void FStudyBuilder::ToggleFixed(AStudyCharacter& Player)
{
    const int32 Id=Selection.Num()==1 ? Selection.Array()[0] : 0;
    auto Reject=[&](const TCHAR* Code,const TCHAR* Hint)
    {
        Message(Hint);
        ChangeLog(Player,IsLoose()?TEXT("Pin"):TEXT("Release"),Code,Id);
    };
    if (!Leased() || bReadOnly) return Reject(TEXT("ReadOnly"),TEXT("只读进度不能解除固定"));
    if (bDirty) return Reject(TEXT("Dirty"),TEXT("请先按 F5 保存"));
    if (!bActive || !bSelecting || bMoving || PlanSlot || Prompt!=EPrompt::Idle || bExitPrompt)
        return Reject(TEXT("Mode"),TEXT("B 建造   /   C 选择单件"));
    if (IsLoose())
    {
        if (IsHolding()) return Reject(TEXT("Held"),TEXT("请先左键松手，落稳后再固定"));
        const bool WasShown=bPinReady;
        const FBox Shown=PinBox;
        RefreshLoose(Player);
        Flight->TraceLegacy();
        if (!bPinReady) return Reject(*Reason,*LooseHint);
        if (!WasShown || !Shown.Min.Equals(PinBox.Min,.01*MM) || !Shown.Max.Equals(PinBox.Max,.01*MM))
            return Reject(TEXT("Preview"),TEXT("请确认轮廓，再按 Enter"));
        RestoreBody(Player,false);
        return;
    }
    Update(Player,0);
    int Mechanism=Id;
    if(Selection.Num()>1&&SelectedGroup())Mechanism=Selection.Array()[0];
    if(Mechanism&&Parts.Contains(Mechanism)&&(SelectedGroup()||ByWood(Mechanism)||InRig(Mechanism)||Parts.FindChecked(Mechanism).Group||
        (Player.UI&&Player.UI->Power.OnTimber(Parts.FindChecked(Mechanism).Box))))
    {
        LeaveSelection(Player,TEXT("Assembly"));ChangeFrame(Player,Mechanism,!ActiveSupport(Mechanism));Message(PanelText);return;
    }
    if(Selection.Num()>1)
    {
        TArray<int32> IdsHere=Selection.Array();
        LeaveSelection(Player,TEXT("MultiFree"));
        TSet<int32> Seen;
        for(int I:IdsHere)if(!Seen.Contains(I)&&!Released.Contains(I)&&!Articulated(I))
        {Seen.Append(LinkedFrame(I,false));ChangeFrame(Player,I,true);}
        return;
    }
    if (!Id || !Parts.Contains(Id)) return Reject(TEXT("NoSelection"),TEXT("左键选择自己建造的散件"));
    if(Released.Contains(Id))
    {
        if(TargetId==Id)ResumeFree(Player,Id);
        return;
    }
    FString Hint;
    const FString Code=ReleaseCheck(Player,Id,Hint,true);
    if(Code!=TEXT("OK"))return Reject(*Code,*Hint);
    if(!ActivateFree(Player,Id))return Reject(TEXT("CreateFailed"),TEXT("活动件创建失败，原件仍已固定"));
    SaveNow(Player);
    if (false) PinChecks(Player);
    RefreshLoose(Player);
    ChangeLog(Player,TEXT("Release"),TEXT("OK"),Id);
    Player.SoundEvent(ERoomCue::Release,OriginBox.GetCenter()/MM,FString::FromInt(Id));
}

FString FStudyBuilder::PinLayout(AStudyCharacter& Player,FVector Position,FQuat Rotation,double Surface,bool HasSupport)
{
    PinBox=FBox(ForceInit);
    Correction=0.;
    if (!HasSupport) return TEXT("Air");
    if (Position.ContainsNaN() || Rotation.ContainsNaN() || !Rotation.IsNormalized() ||
        Position.GetAbsMax()>20000.*MM || !FMath::IsFinite(Surface) || FMath::Abs(Surface)>20000.*MM) return TEXT("Bounds");
    const FIntVector Size=Parts.FindChecked(LooseId).Size;
    // The nearest signed permutation must map every original corner within
    // distance tolerance. Never use a rotated bounding box as the new shape.
    int32 AxisMap[3],Sign[3],Taken=0;
    const double Limit=FMath::Min(.1,.02*double(Size.GetMin()));
    PinSize=FIntVector::ZeroValue;
    for (int32 I=0;I<3;++I)
    {
        FVector AxisV=FVector::ZeroVector;
        AxisV[I]=1.;
        const FVector Dir=Rotation.RotateVector(AxisV);
        const int32 J=FaceAxis(Dir);
        if (Taken&(1<<J)) return TEXT("Tilt");
        Taken|=1<<J;
        AxisMap[I]=J;
        Sign[I]=Dir[J]>0.?1:-1;
        PinSize[J]=Size[I];
    }
    FVector Center=Position;
    Center.Z=Surface+PinSize.Z*.5*MM;
    for (int32 I=0;I<3;++I)
        Center[I]=double(StudyUnits::ToNanometres(Center[I]))*MM/StudyUnits::NanometresPerMM;
    // Suppress only sub-contact noise when the piece still rests on its original face.
    if (Size==PinSize && Center.Equals(OriginBox.GetCenter(),.005*MM)) Center=OriginBox.GetCenter();
    for (int32 Corner=0;Corner<8;++Corner)
    {
        FVector V,Aligned;
        for (int32 I=0;I<3;++I)
        {
            V[I]=((Corner&(1<<I))?1.:-1.)*Size[I]*.5*MM;
            Aligned[AxisMap[I]]=V[I]*Sign[I];
        }
        Correction=FMath::Max(Correction,FVector::Dist(Position+Rotation.RotateVector(V),Center+Aligned)/MM);
    }
    if (Correction>Limit) return TEXT("Tilt");
    PinBox=FBox::BuildAABB(Center,FVector(PinSize)*(.5*MM));
    if (IntersectsPlayer(Player,PinBox)) return TEXT("Player");
    if(!ClearLive(PinBox,LooseId))return TEXT("Overlap");
    Candidate=Parts;
    auto& Part=Candidate.FindChecked(LooseId);
    Part.Size=PinSize;
    Part.Box=PinBox;
    FString Error;
    if (!ValidateLayout(Player,Candidate,Error)) return Error;
    // Connectivity alone permits a side joint. Here a genuine support below
    // the new horizontal footprint must also remain after quantisation.
    if (!Part.bFoundation)
    {
        bool Below=false;
        for (int32 Other:Part.Neighbours)
        {
            if(Mobile(Other))continue;
            const auto& N=Candidate.FindChecked(Other);
            const FTimberBounds A(PinBox,PinSize), B(N.Box,N.Size);
            if (A.Intersection(B,0)>ContactNm && A.Intersection(B,1)>ContactNm &&
                FMath::Abs(A.Lo[2]-B.Hi[2])<=ContactNm) Below=true;
        }
        if (!Below) return TEXT("Air");
    }
    return TEXT("Ready");
}

void FStudyBuilder::PinChecks(AStudyCharacter& Player)
{
#if !UE_BUILD_SHIPPING
    // Pure candidate queries for conditions that cannot safely be arranged
    // by player input. No particle transform, stored part or ledger is edited.
    const auto Size=Parts.FindChecked(LooseId).Size;
    const FVector Half=FVector(Size)*(.5*MM);
    auto Check=[&](const TCHAR* Test,FVector P,bool Supported=true,FQuat Q=FQuat::Identity)
    {
        const FString Code=PinLayout(Player,P,Q,P.Z-Half.Z,Supported);
        UE_LOG(LogTemp,Display,TEXT("PinProbe test=%s result=%s id=%d xyz=%.9f,%.9f,%.9f correction=%.12g ok=%d stock=%lld seq=%lld"),
            Test,*Code,LooseId,P.X/MM,P.Y/MM,P.Z/MM,Correction,int(Code==TEXT("Ready")),BalanceMM3,Sequence);
    };
    const FVector P(-2050.*MM,-730.*MM,Half.Z);
    Check(TEXT("NoContact"),P+FVector(0,0,20*MM),false);
    Check(TEXT("Floating"),P+FVector(0,0,20*MM));
    // Flush to the outer side of a grounded pillar. Side contact alone
    // would satisfy the support graph. Re-pinning also needs a lower face.
    if (const auto* Column=Parts.Find(1))
    {
        FVector Side=Column->Box.GetCenter();
        Side.Y=Column->Box.Max.Y+Half.Y;
        Check(TEXT("SideOnly"),Side);
    }
    Check(TEXT("Tilt"),P,true,FQuat(FVector::ForwardVector,.19));
    Check(TEXT("Player"),Player.GetActorLocation());
    Check(TEXT("Bounds"),FVector(-5200.*MM,0,Half.Z));
    for (int32 D=340;D<=342;++D)
        Check(*FString::Printf(TEXT("Home%d"),D),FVector(AStudyGameMode::SpawnPoint.X,AStudyGameMode::SpawnPoint.Y+D*MM+Half.Y,Half.Z));
#endif
}

void FStudyBuilder::RefreshLoose(AStudyCharacter& Player)
{
    if (IsHolding())
    {
        if (!bExitPrompt && !bCarryPaused) FollowHand(Player);
        else ForgetLanding();
        return;
    }
    Flight->Update();
    const auto* Body=Flight->Box();
    TargetId=0;
    bCanPlace=bCanRecycle=bPinReady=false;
    PinBox=FBox(ForceInit);
    ReachMM=Player.GetBodyScale()*3500.;
    Eye=Player.GetPawnViewLocation();
    Forward=Player.GetControlRotation().Vector();
    Near=20.*MM*Player.GetBodyScale();
    HitDistanceMM=-1.;
    FHitResult Hit;
    if (Player.GetWorld()->LineTraceSingleByChannel(Hit,Eye,Eye+Forward*(14000.*MM),ECC_Visibility,
        FCollisionQueryParams(SCENE_QUERY_STAT(LooseAim),false,&Player)))
    {
        HitDistanceMM=FVector::Distance(Eye,Hit.ImpactPoint)/MM;
        HitPoint=Hit.ImpactPoint;
        if (!Hit.bStartPenetrating && HitDistanceMM*MM>=Near && HitDistanceMM<=ReachMM)
            TargetId=Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Hit.GetComponent()));
    }
    if (!IsValid(Body) || !Flight->Stable())
    {
        Reason=TEXT("Moving");
        LooseHint=TEXT("等待真实承托，暂不能固定");
        return;
    }
    Reason=PinLayout(Player,Body->GetComponentLocation(),Body->GetComponentQuat(),Flight->SupportZ(),Flight->Supported());
    if (Reason==TEXT("Ready"))
    {
        if (TargetId==LooseId)
        {
            bPinReady=true;
            LooseHint=TEXT("可按 Enter 固定");
        }
        else if (HitDistanceMM>ReachMM) { Reason=TEXT("OutOfReach"); LooseHint=TEXT("已停稳   /   请走近后瞄准"); }
        else { Reason=TEXT("Sight"); LooseHint=TEXT("已停稳   /   请瞄准活动木件"); }
    }
    else if (Reason==TEXT("Air") || Reason==TEXT("NoSupport")) LooseHint=Body && FKeyDeck::InTravel(Player.GetWorld(),Body->Bounds.GetBox().ExpandBy(.005*MM))
        ? TEXT("活动键上不能固定，请拿回木件") : TEXT("下方无可靠承托，请重拿或还原");
    else if (Reason==TEXT("Tilt")) LooseHint=TEXT("角点未对齐 · 拿起后在空处摆正，再低放");
    else if (Reason==TEXT("Player")) LooseHint=TEXT("会碰到自己，请让开再固定");
    else if (Reason==TEXT("Home")) LooseHint=TEXT("需留出出生位置，无法固定");
    else if (Reason==TEXT("Bounds")) LooseHint=TEXT("超出房间边界，请还原");
    else LooseHint=TEXT("与固定物重叠，无法固定");
}

bool FStudyBuilder::ReturnLoose(AStudyCharacter& Player)
{
    if (!IsLoose()) return true;
    if (!IsHolding()) Flight->Update();
    return RestoreBody(Player,true);
}

bool FStudyBuilder::RestoreBody(AStudyCharacter& Player,bool Cancel)
{
    const int32 Id=LooseId;
    const TCHAR* Action=Cancel?TEXT("Cancel"):TEXT("Pin");
    auto Reject=[&](const TCHAR* Code,const TCHAR* Hint)
    {
        Message(Hint);
        ChangeLog(Player,Action,Code,Id);
        return false;
    };
    if (Cancel)
    {
        if(!ClearLive(OriginBox,Id))
        {
            FString What=TEXT("原位置被活动件占用，先移开再还原");
            for(const auto& Pair:Released)if(Pair.Key!=Id&&Pair.Value->Box()&&
                Pair.Value->Box()->OverlapComponent(OriginBox.GetCenter(),FQuat::Identity,
                    FCollisionShape::MakeBox(OriginBox.GetExtent()-FVector(.02*MM))))
            {What=FString::Printf(TEXT("原位被散木 #%d 占用，先放开选择并移开它"),Pair.Key);break;}
            return Reject(TEXT("Occupied"),*What);
        }
        if (IntersectsPlayer(Player,OriginBox)) return Reject(TEXT("Player"),TEXT("原位有人，请让开或按 R 还原"));
        Candidate=Parts;
        FString Error;
        if (!ValidateLayout(Player,Candidate,Error)) return Reject(*Error,TEXT("原位暂时不可用，请重试"));
    }
    if (Candidate.Num()!=Count) return Reject(TEXT("Invalid"),TEXT("请重新确认"));
    // Validate the *post*-transaction support graph. The returning part
    // must now be rooted, even when its original support still has a saved
    // footprint but the actual supporting body has been picked up.
    TArray<int32> StillFree;Released.GetKeys(StillFree);StillFree.Remove(Id);
    if(!StableGraph(Candidate,Player.bHarbor?TArray<FWoodAxis>{}:Axes(),StillFree))
        return Reject(TEXT("MovingSupport"),TEXT("原支撑仍在活动，先放开选择，移开上件并复固底座"));
    auto& P=Candidate.FindChecked(Id);
    const FVector Center=P.Box.GetCenter();
    UWorld* World=Player.GetWorld();
    auto* Mode=World->GetAuthGameMode<AStudyGameMode>();
    if (!Mode) return false;
    UBoxComponent* New=StudyWood::Create(World,Mode->WoodMesh(),Mode->WoodMaterial(),Center,P.Box.GetSize(),Id);
    if (!IsValid(New) || !New->IsRegistered() || !New->IsCollisionEnabled() ||
        New->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block || New->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block ||
        !New->GetComponentLocation().Equals(Center,.0001*MM) ||
        !(New->GetScaledBoxExtent()*2.).Equals(P.Box.GetSize(),.001*MM) || false)
    {
        if (IsValid(New)) { New->GetOwner()->SetActorEnableCollision(false); New->GetOwner()->Destroy(); }
        return Reject(TEXT("CreateFailed"),TEXT("固定失败，仍可重试或还原"));
    }
    auto* Body=Flight->Box();
    const bool Changed=!Cancel && (P.Size!=Parts.FindChecked(Id).Size || !Center.Equals(OriginBox.GetCenter(),.0000001*MM));
    const FVector Actual=Body->GetComponentLocation()/MM;
    const FQuat Q=Body->GetComponentQuat();
    UE_LOG(LogTemp,Display,TEXT("FlightEnd name=%s id=%d action=%s correction=%.10f position=%.12f,%.12f,%.12f q=%.12f,%.12f,%.12f,%.12f center=%.12f,%.12f,%.12f size=%d,%d,%d support=%d stable=%d changed=%d frame=%llu held=%d"),
        *Flight->Name(),Id,Action,Cancel?-1.:Correction,Actual.X,Actual.Y,Actual.Z,Q.X,Q.Y,Q.Z,Q.W,Center.X/MM,Center.Y/MM,Center.Z/MM,
        P.Size.X,P.Size.Y,P.Size.Z,Flight->SupportId(),int(Flight->Stable()),int(Changed),GFrameCounter,int(IsHolding()));
    Ids.Remove(TWeakObjectPtr<UPrimitiveComponent>(Body));
    P.Body=New;
    Ids.Add(TWeakObjectPtr<UPrimitiveComponent>(New),Id);
    WakeNear(Body->Bounds.GetBox(),Id);
    EndFree();
    LiftLine.Reset(); GripLine.Reset(); LooseHint.Reset();
    Parts=MoveTemp(Candidate);
    CheckedId=TargetId=0;
    bPinReady=false;
    Audit();
    if (Changed) Commit(Player,TEXT("异位复固"));else SaveNow(Player);
    if (!Cancel)
    {
        SaveMessage=bDirty ? TEXT("已固定 · 未保存   /   F5 重试") : TEXT("已固定 · 已保存");
        SaveUntil=FPlatformTime::Seconds()+2.5;
    }
    Notice.Reset();
    if (Cancel) Message(TEXT("试放已取消，木件回到原位"));
    Update(Player,0);
    ChangeLog(Player,Action,Cancel?TEXT("Restored"):bDirty?TEXT("Unsaved"):Changed?TEXT("Saved"):TEXT("Unchanged"),Id);
    if(!Cancel) Player.SoundEvent(ERoomCue::Pin,Center/MM,FString::FromInt(Id));
    return true;
}

void FStudyBuilder::PollKeyContacts()
{
    for(const auto& It:Released)if(!It.Value->Held())It.Value->Update();
}

void FStudyBuilder::ShutdownFlight()
{
    for(auto& It:Released)It.Value->Stop();
    Released.Reset();LastBodies.Reset();
    Flight.Reset();
    LooseId=0;
}

#include "DormTake.inl"

int32 FStudyBuilder::WoodUnder(UPrimitiveComponent* Base) const {return Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Base));}

// Coordinates supplied to Flight are in UE units. Only upright patches of
// the actual impulse peer may propose a follow-up bearing trace.
void StudyFlightTops(UPrimitiveComponent* Base,TFunctionRef<void(const FVector&,const FVector&,const FVector&)> Visit)
{
    if(!IsValid(Base) || !Base->IsCollisionEnabled())return;
    if(Base->GetWorld()->GetMapName().EndsWith(TEXT("SixthRoom")))
    {
        FBox B;
        if(HarborSurface::Plane(Base,B))
        {
            const FVector SW(B.Min.X,B.Min.Y,B.Max.Z),NE=B.Max;
            const FVector SE(NE.X,SW.Y,SW.Z),NW(SW.X,NE.Y,SW.Z);
            Visit(SW,SE,NE);Visit(SW,NE,NW);
        }
        return;
    }
    const auto* Scene=FDormScene::Get(Base->GetWorld());
    const auto* P=Scene?Scene->Find(Base):nullptr;
    if(!P || (P->Unit>=0 && (Scene->Gone&(1ULL<<P->Unit))))return;
    for(const auto& S:DormSurface::Index().All)
        if(S.Part==P)
        {
            for(const auto& Face:S.Faces)
                if(Face.Top)Visit(Face.V[0]*MM,Face.V[1]*MM,Face.V[2]*MM);
            return;
        }
}

// This is a read-only collision lab. The samples never enter Parts, the room,
// the writer, an inventory or any player transform.
void FStudyBuilder::GalleryReview(AStudyCharacter& Player) const
{}


// MULTIBODY-01. Only the current tool is modal. Every registered instance
// retains its own observer, contact state and solver body while unselected.
TArray<FWoodAxis> FStudyBuilder::Axes() const
{
    TArray<FWoodAxis> Out=RemoteAxes;
    for(const auto& Pair:Hinges)Out.Add(Pair.Value->Installed);
    Out.Sort([](const FWoodAxis& A,const FWoodAxis& B){return A.LinkId<B.LinkId;});
    return Out;
}
TArray<int32> FStudyBuilder::FreeIds() const
{
    TArray<int32> Out=RemoteFree;
    for(const auto& Pair:Released)Out.Add(Pair.Key);
    Out.Sort();return Out;
}
TArray<int32> FStudyBuilder::Incident(int32 Id) const
{
    TArray<int32> Out;
    if(Id>0)for(const auto& Pair:Hinges)if(Pair.Value->Installed.Contains(Id))Out.Add(Pair.Key);
    Out.Sort([&](int32 A,int32 B){
        const bool ChildA=Hinges.FindChecked(A)->Installed.Board==Id;
        const bool ChildB=Hinges.FindChecked(B)->Installed.Board==Id;
        return ChildA==ChildB?A<B:ChildA;
    });
    return Out;
}
FWoodPivot* FStudyBuilder::OnBoard(int32 Id,int32 Except)const
{
    FWoodPivot* Found=nullptr;
    if(Id>0)for(const auto& Pair:Hinges)
        if(Pair.Key!=Except&&Pair.Value->Installed.Board==Id&&(!Found||Pair.Key<Found->Installed.LinkId))Found=Pair.Value.Get();
    return Found;
}
FWoodPivot* FStudyBuilder::ByWood(int32 Id) const
{
    if(PivotTool&&PivotTool->Member(Id))return PivotTool.Get();
    const auto Links=Incident(Id);
    return Links.IsEmpty()?nullptr:Hinges.FindChecked(Links[0]).Get();
}
bool FStudyBuilder::OnSpindle(int32 Id)const
{
    if(Id>0)for(const auto& Pair:Hinges)if(Pair.Value->Installed.Clamped(Id))return true;
    return false;
}
int32 FStudyBuilder::BoardCount()const
{
    TSet<int32> IdsSeen;
    for(const auto& Pair:Hinges)IdsSeen.Add(Pair.Value->Installed.Board);
    return IdsSeen.Num();
}
void FStudyBuilder::ClearAxisPick()
{
    Highlighted=0;ArmedLink=0;AxisFocus=0;
}

bool FStudyBuilder::InUseSelection()const
{
    for(int32 Id:Selection)if(BusyWood(Id))return true;
    return false;
}
bool FStudyBuilder::ClearLive(const FBox& Area,int32 Except)const
{
    for(const auto& Pair:Hinges)
        if(Pair.Value->Installed.Board!=Except&&!Pair.Value->ClearFor(Area))return false;
    for(const auto& Pair:Released)
    {
        if(Pair.Key==Except)continue;
        auto* Body=Pair.Value->Box();
        if(!Body||Body->OverlapComponent(Area.GetCenter(),FQuat::Identity,
            FCollisionShape::MakeBox(Area.GetExtent()-FVector(.02*6.4))))return false;
    }
    return true;
}
bool FStudyBuilder::StableGraph(const TMap<int32,FPart>& Layout,const TArray<FWoodAxis>& Links,
    const TArray<int32>& Unfixed,int32 Remove,FIntPoint* Issue)const
{
    TSet<int32> Detached,Used,Keys;
    TMap<int32,TArray<FWoodAxis>> Supports;
    for(const FWoodAxis& Link:Links)
    {
        if(!Link.Valid()||Link.LinkId<1||Keys.Contains(Link.LinkId)||
           !Layout.Contains(Link.Post)||!Layout.Contains(Link.Board))return false;
        if(Link.Continuous)
        {
            if(Links.ContainsByPredicate([&](const FWoodAxis& R){
                return R.LinkId!=Link.LinkId&&R.Board==Link.Board&&(!R.Continuous||R.PinJoint()||Link.PinJoint()||
                    R.Axis!=Link.Axis||R.Face!=Link.Face||R.Post==Link.Post);
            }))return false;
            if(Link.PinJoint())
            {
                const auto* Root=Links.FindByPredicate([&](const FWoodAxis& R){return R.Board==Link.Post;});
                if(!Root||!Layout.Contains(Link.PivotMember)||!Layout.Contains(Root->Board))return false;
                FVector At;FQuat Q;
                if(!Link.Socket(*Root,Root->Blank(Layout.FindChecked(Root->Board).Size),FVector(Layout.FindChecked(Link.PivotMember).Size),At,Q))return false;
            }
        }
        Keys.Add(Link.LinkId);
        Detached.Add(Link.Board);Used.Add(Link.Board);Used.Add(Link.Post);
        Supports.FindOrAdd(Link.Board).Add(Link);
    }
    TSet<int32> Grounded;
    for(const auto& Pair:Supports)
    {
        const auto& Group=Pair.Value;
        for(int I=0;I<Group.Num();++I)
        {
            const auto& L=Group[I];
            if(!Detached.Contains(L.Post))Grounded.Add(L.Board);
            if(L.Assembly&&Detached.Contains(L.Post)&&(!L.Pin||!L.Lower||!L.Upper))return false;
            for(int J=0;J<I;++J)
            {
                const auto& R=Group[J];
                if(L.Assembly||R.Assembly||!L.SameLine(R)||FMath::Abs(int64(L.StationUM)-int64(R.StationUM))<2000)return false;
            }
        }
    }
    // Every articulated component has a real path to a fixed support.
    for(bool More=true;More;)
    {
        More=false;
        for(const auto& L:Links)
            if(Grounded.Contains(L.Post)&&!Grounded.Contains(L.Board)){Grounded.Add(L.Board);More=true;}
    }
    if(Grounded.Num()!=Detached.Num())return false;
    for(const auto& L:Links)for(const auto& C:L.Mounts)
    {
        if(!Layout.Contains(C.Id)||Used.Contains(C.Id))return false;
        Used.Add(C.Id);Detached.Add(C.Id);
    }

    for(int32 Id:Unfixed)
    {
        if(!Layout.Contains(Id)||Used.Contains(Id)||Detached.Contains(Id)||Layout.FindChecked(Id).Group)return false;
        Detached.Add(Id);
    }
    if(Remove>0)Detached.Add(Remove);
    TSet<int32> Seen;
    TArray<int32> Todo;
    for(const auto& It:Layout)if(It.Value.bFoundation&&!Detached.Contains(It.Key)){Seen.Add(It.Key);Todo.Add(It.Key);}
    while(!Todo.IsEmpty())
    {
        const int32 Key=Todo.Pop(EAllowShrinking::No);
        for(int32 Id:Layout.FindChecked(Key).Neighbours)
            if(!Seen.Contains(Id)&&!Detached.Contains(Id)&&Layout.Contains(Id)){Seen.Add(Id);Todo.Add(Id);}
    }
    for(const auto& It:Layout)
        if(!Detached.Contains(It.Key)&&!Seen.Contains(It.Key)){if(Issue)Issue->X=It.Key;return false;}
    return true;
}
void FStudyBuilder::AimHinge(AStudyCharacter& Player)
{
    if(!PivotTool||PivotTool->Drafting()||IsLoose())return;
    const int32 Aim=TargetId;
    if(AxisFocus!=Aim){ClearAxisPick();AxisFocus=Aim;}
    auto List=Incident(Aim);
    if(List.Num())
    {
        int32 Key=List.Contains(Highlighted)?Highlighted:List[0];
        PivotTool=Hinges.FindChecked(Key);
    }
    else if(PivotTool->Active()&&(Hinges.Num()>1||Aim))
        PivotTool=MakeShared<FWoodPivot>(Player);
    else if(!Aim&&Hinges.Num()==1)PivotTool=Hinges.CreateConstIterator().Value();
}
bool FStudyBuilder::RouteAxis(AStudyCharacter& Player,const FString& Id)
{
    const bool Add=Id==TEXT("AxisAdd"),Cycle=Id==TEXT("AxisCycle");
    if(!Add&&!Cycle&&!Id.StartsWith(TEXT("Pivot")))
    {
        if(Id!=TEXT("Hide"))ArmedLink=0;
        return false;
    }
    if(PivotTool->Drafting())
    {
        if(Add||Cycle)Message(TEXT("先确认或取消当前预览"));
        return Add||Cycle;
    }
    if(Player.UI->Power.Wiring()||Player.UI->Power.Editing()||Player.UI->Display.Busy()||
       bNumber||IsLoose()||bMoving||bMeasuring||Player.UI->Transition)return true;
    Update(Player,0);AimHinge(Player);
    const int32 Aim=TargetId;
    const auto List=Incident(Aim);
    if(Add||(Id==TEXT("PivotPick")&&bSelecting&&Selection.Num()==2))
    {
        if(!Aim&&!bSelecting){Message(TEXT("请看向承载端的木料"));return true;}
        PivotTool=MakeShared<FWoodPivot>(Player);ClearAxisPick();PivotTool->NewDraft();
        return true;
    }
    if(Cycle)
    {
        if(!List.Num()){Message(TEXT("当前木件没有转轴"));return true;}
        const int32 At=List.IndexOfByKey(Highlighted);
        Highlighted=List[(At+1)%List.Num()];ArmedLink=0;
        PivotTool=Hinges.FindChecked(Highlighted);PivotTool->Snapshot(TEXT("select"));
        return true;
    }
    if(Id==TEXT("PivotPick")&&!List.Num()&&PivotTool->Active())PivotTool=MakeShared<FWoodPivot>(Player);
    if(List.Num()>1)
    {
        const int32 Current=PivotTool->Installed.LinkId;
        if(Id==TEXT("PivotRemove")&&(ArmedLink!=Current||Highlighted!=Current))
        {
            ArmedLink=Highlighted=Current;
            Message(FString::Printf(TEXT("再按退格仅拆轴 %d · 其余 %d 处保留"),Current,List.Num()-1));
            PivotTool->Snapshot(TEXT("confirm"));return true;
        }
        if((Id==TEXT("PivotPick")||Id==TEXT("PivotKind"))&&Highlighted!=Current)
        {
            Highlighted=Current;ArmedLink=0;
            Message(FString::Printf(TEXT("已选轴 %d · 可轮选，或再按一次改装"),Current));
            PivotTool->Snapshot(TEXT("select"));return true;
        }
    }
    ArmedLink=0;
    if(Hinges.Num()==1&&(Id==TEXT("PivotPush")||Id==TEXT("PivotPull")||Id==TEXT("PivotTap"))&&!List.Num())
        PivotTool=Hinges.CreateConstIterator().Value();
    else if(Hinges.Num()&&!List.Num()&&Id!=TEXT("PivotPick"))
    {Message(TEXT("对准要操作的板或支座"));return true;}
    return false;
}
bool FStudyBuilder::SyncHinges(AStudyCharacter& Player,const TArray<FWoodAxis>& Goal,FString& Error,bool Load)
{
    if(Player.bHarbor){RemoteAxes=Goal;return true;}
    if(!PivotTool)return Goal.IsEmpty();
    TArray<int32> Remove;
    for(const auto& Pair:Hinges)
        if(!Goal.ContainsByPredicate([&](const FWoodAxis& Q){return Q.LinkId==Pair.Key;}))Remove.Add(Pair.Key);
    TArray<FWoodAxis> Start;
    for(const auto& Link:Goal)
        if(!Hinges.Contains(Link.LinkId)||!(Hinges.FindChecked(Link.LinkId)->Installed==Link))Start.Add(Link);
    if(!Load&&Start.Num()+Remove.Num()>1){Error=TEXT("AxisIdentity");return false;}
    ClearAxisPick();
    for(int32 Key:Remove)
    {
        PivotTool=Hinges.FindChecked(Key);
        if(!PivotTool->Restore(FWoodAxis(),Error))return false;
    }
    // Parent bodies must exist before children. Order is independent of link IDs.
    while(Start.Num())
    {
        const int I=Start.IndexOfByPredicate([&](const FWoodAxis& Q){
            return !Start.ContainsByPredicate([&](const FWoodAxis& Other){return Other.Board==Q.Post;});
        });
        if(I<0){Error=TEXT("Unrooted");return false;}
        const auto Link=Start[I];Start.RemoveAt(I);
        PivotTool=Hinges.Contains(Link.LinkId)?Hinges.FindChecked(Link.LinkId):MakeShared<FWoodPivot>(Player);
        if(!PivotTool->Restore(Link,Error))return false;
    }
    return true;
}

void FStudyBuilder::WakeNear(const FBox& Old,int32 From)
{
    // Start at the old bearing, including bodies whose contact has just
    // vanished. Walk only the contiguous upward support neighbourhood.
    if(Released.IsEmpty()||!Old.IsValid)return;
    if(WakeFrame!=GFrameCounter){WakeFrame=GFrameCounter;WakeVisited.Reset();}
    // Always search the source's old box, even if that body was reached
    // earlier through another moving contact in this same frame.
    // Only deduplicate targets at their current pose, never old regions.
    UBoxComponent* First=Released.CreateConstIterator().Value()->Box();
    UWorld* World=First?First->GetWorld():nullptr;
    if(!World)return;
    TArray<FBox> Pending;Pending.Add(Old);
    FCollisionObjectQueryParams Dynamic;Dynamic.AddObjectTypesToQuery(ECC_PhysicsBody);
    while(!Pending.IsEmpty())
    {
        FBox Region=Pending.Pop(EAllowShrinking::No);
        TArray<FOverlapResult> Candidates;
        World->OverlapMultiByObjectType(Candidates,Region.GetCenter(),FQuat::Identity,Dynamic,
            FCollisionShape::MakeBox(Region.GetExtent()+FVector(.12*6.4)));
        for(const auto& Entry:Candidates)
        {
            const int32 Id=WoodUnder(Entry.GetComponent());
            if(!Id||Id==From||WakeVisited.Contains(Id))continue;
            auto* Piece=Released.Find(Id);
            if(!Piece||(*Piece)->Held())continue;
            UBoxComponent* Box=(*Piece)->Box();if(!Box||Box!=Entry.GetComponent())continue;
            const FBox Next=Box->Bounds.GetBox();
            if(Next.Max.Z<Region.Min.Z||!Next.Intersect(Region.ExpandBy(.12*6.4)))continue;
            WakeVisited.Add(Id);Pending.Add(Next);
            const bool Slept=!Box->IsAnyRigidBodyAwake();
            if(Slept)Box->WakeRigidBody();
            if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
                UE_LOG(LogTemp,Display,TEXT("MultiWake frame=%llu base=%d id=%d slept=%d z=%.5f"),GFrameCounter,From,Id,int(Slept),Box->GetComponentLocation().Z/6.4);
        }
    }
}
void FStudyBuilder::UpdateGroup(AStudyCharacter& Player)
{
    if(!Leased())return;
    FrameTick(Player);
    if(PivotTool)
    {
        if(!bSelecting&&!IsLoose()&&!Player.UI->Power.Wiring())AimHinge(Player);
        TSet<int32> Visited;
        for(auto& Pair:Hinges)
        {
            Pair.Value->Tick();
            const int32 Board=Pair.Value->Installed.Board;
            if(Released.IsEmpty()||Visited.Contains(Board))continue;
            Visited.Add(Board);
            auto* Plank=Parts.FindChecked(Board).Body.Get();
            if(!Plank)continue;
            const auto Q=Plank->GetComponentQuat();
            auto& Prev=PreviousPose.FindOrAdd(Board,Q);
            auto& Box=LastBodies.FindOrAdd(Board,Plank->Bounds.GetBox());
            if(Prev.AngularDistance(Q)>.0005||!Box.Min.Equals(Plank->Bounds.GetBox().Min,.1))
            {WakeNear(Box,Board);Box=Plank->Bounds.GetBox();Prev=Q;}
        }
        if(!PivotTool->Active())PivotTool->Tick();
    }
    const bool Trace=FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"));
    int Sleep=0,ActiveNow=0;
    for(const auto& It:Released)
    {
        auto* Box=It.Value->Box();if(!Box)continue;
        It.Value->Update();
        const FBox Current=Box->Bounds.GetBox();
        const auto Rotation=Box->GetComponentQuat();
        auto& PreviousRotation=PreviousPose.FindOrAdd(It.Key,Rotation);
        if(auto* Before=LastBodies.Find(It.Key))
        {
            if(!Before->Min.Equals(Current.Min,.015*6.4)||!Before->Max.Equals(Current.Max,.015*6.4)||PreviousRotation.AngularDistance(Rotation)>.0005)
            {
                WakeNear(*Before,It.Key);*Before=Current;PreviousRotation=Rotation;
            }
        }
        else LastBodies.Add(It.Key,Current);
    }
    if(Trace)for(const auto& It:Released)
    {
        auto* Box=It.Value->Box();if(!Box)continue;
        const bool Held=It.Value->Held(),Awake=!Held&&Box->IsAnyRigidBodyAwake();
        if(!Held&&!Awake)++Sleep;
        if(Awake)++ActiveNow;
        if(Trace&&(GFrameCounter%6==0||Awake))
        {
            const FVector C=Box->GetComponentLocation()/6.4,V=Held?FVector::ZeroVector:Box->GetPhysicsLinearVelocity()/6.4;
            UE_LOG(LogTemp,Display,TEXT("MultiLoose frame=%llu id=%d body=%d held=%d awake=%d stable=%d at=%.5f,%.5f,%.5f v=%.5f,%.5f,%.5f support=%d"),
              GFrameCounter,It.Key,Box->GetUniqueID(),int(Held),int(Awake),int(It.Value->Stable()),C.X,C.Y,C.Z,V.X,V.Y,V.Z,It.Value->SupportId());
        }
    }
    if(Trace)
    {
        int AxisAwake=0;
        TSet<int32> Boards;
        for(const auto& It:Hinges)
        {
            int32 Board=It.Value->Installed.Board;
            if(!Boards.Contains(Board)&&Parts.FindChecked(Board).Body->IsAnyRigidBodyAwake())++AxisAwake;
            Boards.Add(Board);
        }
        UE_LOG(LogTemp,Display,TEXT("MultiCount frame=%llu dt=%.6f fixed=%d hinges=%d boards=%d loose=%d held=%d awake=%d sleeping=%d stock=%lld used=%lld remote=%lld focus=%d"),
            GFrameCounter,Player.GetWorld()->GetDeltaSeconds(),Count-Released.Num()-Boards.Num(),Hinges.Num(),Boards.Num(),Released.Num()-int(IsHolding()),int(IsHolding()),ActiveNow+AxisAwake,Sleep+Boards.Num()-AxisAwake,BalanceMM3,Measure(),AwayMM3,LooseId);
    }
}
bool FStudyBuilder::Park(AStudyCharacter& Player)
{
    if(!IsLoose()||IsHolding())return false;
    int Id=LooseId;
    const bool Moved=Flight&&Flight->Box()&&!Flight->Box()->GetComponentLocation().Equals(OriginBox.GetCenter(),.02*6.4);
    Flight.Reset();LooseId=0;ForgetLanding();bPinReady=false;LiftLine.Reset();GripLine.Reset();LooseHint.Reset();
    Selection.Reset();bSelecting=false;TargetId=CheckedId=0;
    Update(Player,0);
    if(Moved&&!bDirty)SaveNow(Player);
    Message(FString::Printf(TEXT("散件 #%d 留场 · 重开时从原位释放"),Id));
    ChangeLog(Player,TEXT("Park"),TEXT("OK"),Id);
    return true;
}
bool FStudyBuilder::ResumeFree(AStudyCharacter& Player,int32 Id)
{
    if(IsHolding()||!Released.Contains(Id)||bDirty||bReadOnly)return false;
    Flight=Released.FindChecked(Id);LooseId=Id;OriginBox=Parts.FindChecked(Id).Box;
    Selection.Reset();Selection.Add(Id);bSelecting=true;bPinReady=false;ForgetLanding();
    RefreshLoose(Player);ChangeLog(Player,TEXT("Focus"),TEXT("OK"),Id);
    return true;
}
void FStudyBuilder::EndFree()
{
    if(Flight)Flight->Stop();
    Released.Remove(LooseId);LastBodies.Remove(LooseId);PreviousPose.Remove(LooseId);
    Flight.Reset();LooseId=0;
}


bool FStudyBuilder::ActivateFree(AStudyCharacter& Player,int32 Id)
{
    if(IsLoose()||BusyWood(Id)||!Parts.Contains(Id))return false;
    auto& P=Parts.FindChecked(Id);
    auto* Old=P.Body.Get();
    if(!Old||P.Group||!ClearLive(P.Box,Id))return false;
    auto* Mode=Player.GetWorld()->GetAuthGameMode<AStudyGameMode>();
    if (!Mode) return false;
    TMap<int32,UBoxComponent*> Others;
    for (const auto& Pair:Parts) if (Pair.Key!=Id) Others.Add(Pair.Key,Pair.Value.Body.Get());
    FCollisionQueryParams Query(SCENE_QUERY_STAT(FlightSurface),false,&Player);
    Query.AddIgnoredComponent(Old);
    FHitResult Hit;
    const FVector Start=P.Box.GetCenter();
    Player.GetWorld()->LineTraceSingleByChannel(Hit,Start,Start-FVector(0,0,5000*MM),ECC_Pawn,Query);
    if (FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
        UE_LOG(LogTemp,Display,TEXT("DeskBelow frame=%llu component=%s item=%d hit=%.9f,%.9f,%.9f"),
            GFrameCounter,*GetNameSafe(Hit.GetComponent()),Hit.Item,Hit.ImpactPoint.X/MM,Hit.ImpactPoint.Y/MM,Hit.ImpactPoint.Z/MM);
    TSharedPtr<FStudyFlight> NewFlight=MakeShared<FStudyFlight>();
    UBoxComponent* Moving=NewFlight->Start(Player.GetWorld(),Mode->WoodMesh(),Mode->WoodMaterial(),P.Box,Id,Others,WorldDirectory);
    if (!IsValid(Moving) || !Moving->IsRegistered() || !Moving->IsSimulatingPhysics() ||
        Moving->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Ignore ||
        Moving->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block || false)
    {
        NewFlight->Stop();
        return false;
    }
    WakeNear(P.Box,Id);
    Flight=NewFlight;Released.Add(Id,Flight);
    ForgetLanding();
    LooseId=Id;
    OriginBox=P.Box;
    Ids.Remove(TWeakObjectPtr<UPrimitiveComponent>(Old));
    Old->GetOwner()->SetActorEnableCollision(false);
    Old->GetOwner()->SetActorHiddenInGame(true);
    Old->GetOwner()->Destroy();
    P.Body=Moving;
    Ids.Add(TWeakObjectPtr<UPrimitiveComponent>(Moving),Id);
    CheckedId=0;
    Notice.Reset();
    bPinReady=false;
    Correction=0.;
    UE_LOG(LogTemp,Display,TEXT("FlightStart name=%s id=%d scale=%.9f ground=%.12f surface=%d origin=%.12f,%.12f,%.12f size=%d,%d,%d gravity=%.12f frame=%llu"),
        *Flight->Name(),Id,Player.GetBodyScale(),Hit.bBlockingHit?Hit.ImpactPoint.Z/MM:-1.,
        Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Hit.GetComponent())),Start.X/MM,Start.Y/MM,Start.Z/MM,
        P.Size.X,P.Size.Y,P.Size.Z,Player.GetWorld()->GetGravityZ(),GFrameCounter);
    return true;
}

#include "PhysicalMaterials/PhysicalMaterial.h"
#include "RoomStudio.h"

#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "Components/SceneComponent.h"


namespace AssemblyFaces
{
    // Find a positive-area face patch by clipping the projected rectangle
    // on the second body against the four edges of the first.
    bool Common(UBoxComponent* A,UBoxComponent* B,FVector& Out)
    {
        const FTransform TA=A->GetComponentTransform(),TB=B->GetComponentTransform();
        const FVector H=A->GetScaledBoxExtent(),G=B->GetScaledBoxExtent();
        auto Axis=[](const FTransform& T,int I){FVector U(0.);U[I]=1.;return T.TransformVectorNoScale(U);};
        for(int I=0;I<3;++I)for(int J=0;J<3;++J)
        {
            FVector N=Axis(TA,I),M=Axis(TB,J);
            if(FMath::Abs(N.Dot(M))<.999999)continue;
            const FVector Delta=TB.GetLocation()-TA.GetLocation();
            if(FMath::Abs(FMath::Abs(Delta.Dot(N))-H[I]-G[J])>.35*MM)continue;
            const FVector U=Axis(TA,(I+1)%3),V=Axis(TA,(I+2)%3);
            const FVector E=Axis(TB,(J+1)%3)*G[(J+1)%3],F=Axis(TB,(J+2)%3)*G[(J+2)%3];
            TArray<FVector2D> Poly;
            for(auto Corner:{Delta+E+F,Delta+E-F,Delta-E-F,Delta-E+F})Poly.Add(FVector2D(U.Dot(Corner),V.Dot(Corner)));
            for(int D=0;D<2;++D)for(double S:{1.,-1.})
            {
                const double End=H[(I+D+1)%3];
                TArray<FVector2D> Next;
                for(int K=0;K<Poly.Num();++K)
                {
                    const auto P=Poly[K],Q=Poly[(K+1)%Poly.Num()];
                    double X=P[D]*S-End,Y=Q[D]*S-End;
                    if(X<=0.)Next.Add(P);
                    if((X<0.&&Y>0.)||(X>0.&&Y<0.))Next.Add(P+(Q-P)*(X/(X-Y)));
                }
                Poly=MoveTemp(Next);
            }
            double Area=0.;FVector2D Mean(0.,0.);
            for(int K=0;K<Poly.Num();++K)
            {
                const auto P=Poly[K],Q=Poly[(K+1)%Poly.Num()];
                Area+=P.X*Q.Y-P.Y*Q.X;Mean+=P;
            }
            if(FMath::Abs(Area)<.0002*MM*MM)continue;
            Mean/=double(Poly.Num());
            Out=TA.GetLocation()+N*(H[I]*FMath::Sign(Delta.Dot(N)))+Mean.X*U+Mean.Y*V;
            return true;
        }
        return false;
    }
}


TArray<int32> FStudyBuilder::FrameEdges(int Id)const
{
    TArray<int32> Out;
    for(auto& It:Hinges)if(It.Value->Installed.Board==Id&&!Severed.Contains(It.Key))Out.Add(It.Key);
    for(auto& Edge:CrossPins)if(Edge.In(Id))Out.Add(Edge.Key);
    Out.Sort();return Out;
}
namespace AssemblyRig
{
    static UPhysicsConstraintComponent* Join(UBoxComponent* A,UBoxComponent* B)
    {
        if(!A||(!A->IsSimulatingPhysics()&&(!B||!B->IsSimulatingPhysics())))return nullptr;
        if(!A->IsSimulatingPhysics())Swap(A,B);
        auto* J=NewObject<UPhysicsConstraintComponent>(A->GetOwner());
        J->SetWorldTransform(A->GetComponentTransform());
        J->SetLinearXLimit(LCM_Locked,0.f);J->SetLinearYLimit(LCM_Locked,0.f);J->SetLinearZLimit(LCM_Locked,0.f);
        J->SetAngularTwistLimit(ACM_Locked,0.f);
        J->SetAngularSwing1Limit(ACM_Locked,0.f);J->SetAngularSwing2Limit(ACM_Locked,0.f);
        J->SetDisableCollision(B!=nullptr);J->SetProjectionEnabled(false);
        J->RegisterComponent();J->SetConstrainedComponents(A,NAME_None,B,NAME_None);
        if(!J->ConstraintInstance.IsValidConstraintInstance()){J->DestroyComponent();return nullptr;}
        A->WakeRigidBody();if(B&&B->IsSimulatingPhysics())B->WakeRigidBody();
        return J;
    }
}
TSet<int32> FStudyBuilder::LinkedFrame(int Id,bool ThroughJoints)const
{
    TSet<int32> Seen;
    if(!Parts.Contains(Id))return Seen;
    Seen.Add(Id);
    for(;;)
    {
        const int Before=Seen.Num();
        auto Edge=[&](int I,int J)
        {
            if(!Parts.Contains(I)||!Parts.Contains(J))return;
            if(Seen.Contains(I))Seen.Add(J);
            if(Seen.Contains(J))Seen.Add(I);
        };
        for(auto& E:Bonds)Edge(E.X,E.Y);
        TMap<int,int> Groups;
        for(auto& Pair:Parts)if(Pair.Value.Group&&!OnSpindle(Pair.Key))
        {
            auto& Leader=Groups.FindOrAdd(Pair.Value.Group);
            if(!Leader)Leader=Pair.Key;else Edge(Leader,Pair.Key);
        }
        if(ThroughJoints)
        {
            for(auto& Pair:Hinges)if(!Severed.Contains(Pair.Key))Edge(Pair.Value->Installed.Post,Pair.Value->Installed.Board);
            for(auto& Link:CrossPins)Edge(Link.Left,Link.Right);
        }
        if(Seen.Num()==Before)break;
    }
    return Seen;
}
FAssemblyState FStudyBuilder::FrameState(bool Remote)const
{
    if(Remote)return RemoteFrame;
    FAssemblyState R;R.Bonds=Bonds;R.Extra=CrossPins;R.Opened=Severed.Array();R.Opened.Sort();
    TSet<int32> Set;
    for(int Id:FrameMembers)Set.Append(LinkedFrame(Id,true));
    for(const auto& E:CrossPins){Set.Append(LinkedFrame(E.Left,true));Set.Append(LinkedFrame(E.Right,true));}
    for(int Id:Severed)if(Hinges.Contains(Id))Set.Append(LinkedFrame(Hinges.FindChecked(Id)->Installed.Board,true));
    for(auto Pair:Parts)if(Set.Contains(Pair.Key)&&!OnSpindle(Pair.Key))
    {
        auto* Body=Pair.Value.Body.Get();if(!Body)continue;
        R.Nodes.Add(FAssemblyPose{Pair.Key,Unbolted.Contains(Pair.Key),Body->GetComponentLocation()/MM,Body->GetComponentQuat()});
    }
    R.Nodes.Sort([](const auto& A,const auto& B){return A.Id<B.Id;});
    return R;
}
void FStudyBuilder::SetFrameBody(AStudyCharacter& P,int Id,bool Free)
{
    if(!Parts.Contains(Id)||Articulated(Id)||Released.Contains(Id)||OnSpindle(Id))return;
    auto& Node=Parts.FindChecked(Id);auto* Body=Node.Body.Get();if(!Body)return;
    FrameMembers.Add(Id);
    if(Free)Unbolted.Add(Id);else Unbolted.Remove(Id);
    if(Free==Body->IsSimulatingPhysics()&&Body->Mobility==EComponentMobility::Movable)return;
    Body->SetMobility(EComponentMobility::Movable);
    if(Free)
    {
        Body->SetCollisionProfileName(TEXT("PhysicsActor"));
        Body->SetCollisionResponseToAllChannels(ECR_Block);Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Body->SetCollisionObjectType(ECC_PhysicsBody);
        Body->SetNotifyRigidBodyCollision(true);Body->SetUseCCD(true);
        Body->BodyInstance.SetMassOverride(float(Node.VolumeMM3*.6),true);
        Body->BodyInstance.SetPositionSolverIterationCount(28);Body->BodyInstance.SetVelocitySolverIterationCount(10);
        Body->SetAngularDamping(.12f);Body->SetLinearDamping(.06f);
        auto* M=NewObject<UPhysicalMaterial>(Body);
        M->Friction=.18f;M->StaticFriction=.22f;M->Restitution=0.;M->bOverrideFrictionCombineMode=true;
        M->FrictionCombineMode=EFrictionCombineMode::Min;
        Body->SetPhysMaterialOverride(M);
        Body->SetSimulatePhysics(true);Body->WakeRigidBody();
    }
    else if(Body->IsSimulatingPhysics())Body->SetSimulatePhysics(false);
    WakeNear(Body->Bounds.GetBox(),Id);
}
bool FStudyBuilder::RefreshBonds(AStudyCharacter& Player)
{
    TArray<TWeakObjectPtr<UPhysicsConstraintComponent>> Next;
    auto Clear=[](auto& Items){for(auto& J:Items)if(J.IsValid())J->DestroyComponent();Items.Reset();};
    for(auto Edge:Bonds)
    {
        auto* L=Parts.Find(Edge.X);auto* R=Parts.Find(Edge.Y);
        auto* A=L?L->Body.Get():nullptr;auto* B=R?R->Body.Get():nullptr;
        if(!A||!B||A==B){Clear(Next);return false;}
        if(!A->IsSimulatingPhysics()&&!B->IsSimulatingPhysics())continue;
        auto* J=AssemblyRig::Join(A,B);
        if(!J){Clear(Next);return false;}
        Next.Add(J);
        UE_LOG(LogTemp,Display,TEXT("FrameLink frame=%llu a=%d b=%d bodyA=%u bodyB=%u joint=%u"),GFrameCounter,Edge.X,Edge.Y,A->GetUniqueID(),B->GetUniqueID(),J->GetUniqueID());
    }
    for(const auto& E:CrossPins)
    {
        if(!Parts.Contains(E.Left)||!Parts.Contains(E.Right)){Clear(Next);return false;}
        auto* A=Parts.FindChecked(E.Left).Body.Get();auto* B=Parts.FindChecked(E.Right).Body.Get();
        if(!A||!B){Clear(Next);return false;}
        if(!A->IsSimulatingPhysics()&&!B->IsSimulatingPhysics())continue;
        auto* J=NewObject<UPhysicsConstraintComponent>(A->GetOwner());
        J->SetWorldLocation(A->GetComponentTransform().TransformPosition(E.A*MM));
        J->SetLinearXLimit(LCM_Locked,0.f);J->SetLinearYLimit(LCM_Locked,0.f);J->SetLinearZLimit(LCM_Locked,0.f);
        J->SetAngularTwistLimit(ACM_Free,0.f);
        J->SetAngularSwing1Limit(ACM_Locked,0.f);J->SetAngularSwing2Limit(ACM_Locked,0.f);
        J->SetDisableCollision(true);J->SetProjectionEnabled(false);
        J->RegisterComponent();J->SetConstrainedComponents(A,NAME_None,B,NAME_None);
        Next.Add(J);
        if(!J->ConstraintInstance.IsValidConstraintInstance()){Clear(Next);return false;}
        J->SetConstraintReferenceFrame(EConstraintFrame::Frame1,FTransform(FQuat::FindBetweenNormals(FVector::ForwardVector,E.N),E.A*MM));
        J->SetConstraintReferenceFrame(EConstraintFrame::Frame2,FTransform(FQuat::FindBetweenNormals(FVector::ForwardVector,E.M),E.B*MM));
        UE_LOG(LogTemp,Display,TEXT("FrameBearing frame=%llu id=%d a=%d b=%d joint=%u"),GFrameCounter,E.Key,E.Left,E.Right,J->GetUniqueID());
    }
    for(auto& T:Hinges)if((FrameMembers.Contains(T.Value->Installed.Post)||Severed.Contains(T.Key)||!T.Value->Bearing.IsValid())&&!T.Value->Reconnect()){Clear(Next);return false;}
    Clear(Fasteners);Fasteners=MoveTemp(Next);return true;
}
void FStudyBuilder::SetVise(AStudyCharacter& P,int Id,bool Pin)
{
    if(auto* V=Vises.Find(Id)){if(V->IsValid())V->Get()->DestroyComponent();Vises.Remove(Id);}
    if(!Parts.Contains(Id))return;
    auto* Body=Parts.FindChecked(Id).Body.Get();
    if(Body&&Body->IsSimulatingPhysics())
    {
        if(Pin)if(auto* J=AssemblyRig::Join(Body,nullptr))Vises.Add(Id,J);
        Body->WakeRigidBody();
    }
    UE_LOG(LogTemp,Display,TEXT("FrameVise frame=%llu id=%d clamped=%d"),GFrameCounter,Id,int(Vises.Contains(Id)));
}
bool FStudyBuilder::ApplyFrame(AStudyCharacter& P,const FAssemblyState& State,FString& Why)
{
    if(P.bHarbor){RemoteFrame=State;return true;}
    auto Valid=[&](int Id){return Parts.Contains(Id)&&Parts.FindChecked(Id).Body.IsValid()&&!OnSpindle(Id);};
    for(auto& Pose:State.Nodes)if(!Valid(Pose.Id)||(Pose.Free&&(Articulated(Pose.Id)||Released.Contains(Pose.Id))))
    {Why=TEXT("FrameBody");return false;}
    for(auto E:State.Bonds)if(!Valid(E.X)||!Valid(E.Y)){Why=TEXT("FrameRef");return false;}
    auto Old=FrameMembers;
    TArray<int32> Held;Vises.GetKeys(Held);for(int Id:Held)SetVise(P,Id,false);
    GripId=0;FrameMembers.Reset();Unbolted.Reset();
    for(auto& Row:State.Nodes)
    {
        Old.Remove(Row.Id);
        auto* Body=Parts.FindChecked(Row.Id).Body.Get();
        SetFrameBody(P,Row.Id,Row.Free);
        Body->SetWorldLocationAndRotation(Row.Center*MM,Row.Rotation,false,nullptr,ETeleportType::TeleportPhysics);
        if(Body->IsSimulatingPhysics())
        {
            Body->SetPhysicsLinearVelocity(FVector::ZeroVector);Body->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);Body->WakeRigidBody();
        }
        UE_LOG(LogTemp,Display,TEXT("FrameRestore frame=%llu id=%d free=%d at=%s"),GFrameCounter,Row.Id,int(Row.Free),*Row.Center.ToString());
    }
    for(int Id:Old)if(Valid(Id)&&!Articulated(Id))
    {
        SetFrameBody(P,Id,false);
        auto& Node=Parts.FindChecked(Id);Node.Body->SetWorldLocationAndRotation(Node.Box.GetCenter(),FQuat::Identity,false,nullptr,ETeleportType::TeleportPhysics);
        FrameMembers.Remove(Id);
    }
    // The saved transform is the initial pose, never a kinematic target for
    // the first step. Rebuild rigid handles here before reconnecting joints.
    for(const auto& Row:State.Nodes)
    {
        auto* Body=Parts.FindChecked(Row.Id).Body.Get();
        const auto* Motor=OnBoard(Row.Id);
        if(Motor&&Motor->Installed.Assembly)continue;
        const bool Sim=Body->IsSimulatingPhysics();
        Body->RecreatePhysicsState();
        if(Sim&&!Body->IsSimulatingPhysics())Body->SetSimulatePhysics(true);
        if(Sim)
        {
            Body->SetPhysicsLinearVelocity(FVector::ZeroVector);Body->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
            if(auto* Rotor=OnBoard(Row.Id);Rotor&&Rotor->Installed.Continuous)
            {
                Rotor->BalanceAxis();
                Body->SetPhysicsMaxAngularVelocityInRadians(18.f);
            }
        }
    }
    Bonds=State.Bonds;CrossPins=State.Extra;Severed.Reset();for(int Id:State.Opened)Severed.Add(Id);
    for(auto& It:Hinges)if(State.Nodes.ContainsByPredicate([&](const auto& Node){return Node.Id==It.Value->Installed.Board;})&&
        !It.Value->Reconnect()){Why=TEXT("FrameRebind");return false;}
    if(!RefreshBonds(P)){Why=TEXT("FrameJoint");return false;}
    return true;
}
void FStudyBuilder::ChangeFrame(AStudyCharacter& P,int Id,bool Free)
{
    if(bReadOnly||bDirty||!Parts.Contains(Id)||IsLoose()||P.bHarbor){PanelText=TEXT("请先保存并松手，在寝室操作");return;}
    TSet<int32> Set=LinkedFrame(Id,false);
    const auto Prior=FrameState(false);
    if(Articulated(Id))
    {
        SetVise(P,Id,!Free);PanelText=Free?TEXT("已松开临时夹具"):TEXT("当前活动件已夹住 · T 松开");return;
    }
    for(int I:Set)if(Parts.FindChecked(I).Body.Get()==P.GetMovementBaseObject())
    {PanelText=TEXT("请先离开脚下的机架");return;}
    TMap<int,int> Groups;
    for(int I:Set)
    {
        const int G=Parts.FindChecked(I).Group;
        if(G)
        {
            auto& Root=Groups.FindOrAdd(G);
            if(!Root)Root=I;
            else Bonds.AddUnique(FIntPoint(FMath::Min(Root,I),FMath::Max(Root,I)));
        }
        SetVise(P,I,false);
        SetFrameBody(P,I,Free);
    }
    if(Free)ReleaseUnsupported(P);
    if(!RefreshBonds(P))
    {FString Why;ApplyFrame(P,Prior,Why);PanelText=TEXT("关节没有就绪，已退回原状态");return;}
    PanelText=Free?TEXT("已松开世界固定 · 关节仍可独立转动"):TEXT("已在当前姿态固定，保留全部连接");
    UE_LOG(LogTemp,Display,TEXT("FrameChange frame=%llu id=%d free=%d members=%d links=%d"),GFrameCounter,Id,int(Free),Set.Num(),Fasteners.Num());
    Commit(P,Free?TEXT("解除机架固定"):TEXT("固定机架"),Set.Num());
}
void FStudyBuilder::SaveFrame(AStudyCharacter& P)
{
    if(!P.bHarbor&&(!FrameMembers.IsEmpty()||CrossPins.Num())&&Leased()&&!bReadOnly&&!bDirty)
    {FramePending=false;SaveNow(P);}
}
void FStudyBuilder::FrameTick(AStudyCharacter& P)
{
    if(P.bHarbor||(FrameMembers.IsEmpty()&&CrossPins.IsEmpty()&&!GripId))return;
    if(GripId&&Parts.Contains(GripId))
    {
        auto* Body=Parts.FindChecked(GripId).Body.Get();
        if(Body&&Body->IsSimulatingPhysics())
        {
            const FVector Position=Body->GetComponentTransform().TransformPosition(FrameHandLocal);
            const FVector Velocity=Body->GetPhysicsLinearVelocityAtPoint(Position);
            double Mass=0.;
            for(int I:LinkedFrame(GripId,true))if(auto* X=Parts.FindChecked(I).Body.Get();X&&X->IsSimulatingPhysics())Mass+=X->GetMass();
            const FVector Gravity(0.,0.,P.GetWorld()->GetGravityZ());
            const FVector Force=((GripGoal-Position)*110.-Velocity*20.-Gravity).GetClampedToMaxSize(FMath::Abs(Gravity.Z)*3.);
            Body->AddForceAtLocation(Force*Mass,Position);
        }
        else GripId=0;
    }
    if(FramePending&&!GripId&&!bDirty&&P.GetWorld()->GetTimeSeconds()>LastFrameSave+.85)SaveFrame(P);
    if(GFrameCounter%6||!FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))return;
    auto Vec=[](const FVector& X){return FString::Printf(TEXT("%.6f,%.6f,%.6f"),X.X,X.Y,X.Z);};
    for(int Id:FrameMembers)if(auto* Item=Parts.Find(Id);Item&&Item->Body.IsValid())
    {
        auto* Body=Item->Body.Get();
        auto Q=Body->GetComponentQuat();const bool Sim=Body->IsSimulatingPhysics();
        UE_LOG(LogTemp,Display,TEXT("FrameBody frame=%llu id=%d body=%u sim=%d pin=%d grip=%d xyz=%s q=%.8f,%.8f,%.8f,%.8f mass=%.4f v=%s w=%s bonds=%d"),
            GFrameCounter,Id,Body->GetUniqueID(),int(Sim),int(Vises.Contains(Id)),int(GripId==Id),
            *Vec(Body->GetComponentLocation()/MM),Q.X,Q.Y,Q.Z,Q.W,Sim?Body->GetMass():0.,
            *Vec(Sim?Body->GetPhysicsLinearVelocity()/MM:FVector::ZeroVector),*Vec(Sim?Body->GetPhysicsAngularVelocityInRadians():FVector::ZeroVector),Fasteners.Num());
    }
}



bool FStudyBuilder::FrameInput(AStudyCharacter& P,FKey K,bool Ctrl,bool FineKey)
{
    if(!PanelMode)
    {
        if(!Leased()||P.bHarbor||bReadOnly||IsLoose()||!Parts.Num())return false;
        PanelMode=true;Marked=0;PanelText=TEXT("只连接明确选中的件 · 接触不等于刚接");
        FrameTarget=AimId();
        if(!FrameTarget||OnSpindle(FrameTarget))FrameTarget=0;
        K=EKeys::Invalid;
    }
    if(K==EKeys::Escape||K==EKeys::RightMouseButton||Ctrl)
    {
        PanelMode=false;GripId=0;Marked=0;SaveFrame(P);return !Ctrl||K==EKeys::G;
    }
    TArray<int32> Choices;
    for(auto& Pair:Parts)if(Pair.Value.Body.IsValid()&&!OnSpindle(Pair.Key))Choices.Add(Pair.Key);
    if(Choices.Num()==0){PanelMode=false;return true;}
    Choices.Sort();
    int D=int(K==EKeys::Right||K==EKeys::Tab)-int(K==EKeys::Left);
    int At=Choices.IndexOfByKey(FrameTarget);
    if(At<0||K==EKeys::Home){At=0;D=0;}
    if(D||K==EKeys::Home||K==EKeys::Invalid){PendingCut=SelectedPin=0;}
    FrameTarget=Choices[(At+Choices.Num()+D)%Choices.Num()];
    const int Id=FrameTarget;
    auto* Body=Parts.FindChecked(Id).Body.Get();
    const FVector Center=Body->GetComponentLocation();
    const bool InReach=FVector::Dist(Center,P.GetPawnViewLocation())<=3500.*MM*P.GetBodyScale();
    UE_LOG(LogTemp,Display,TEXT("FrameInput frame=%llu key=%s id=%d rail=%d mark=%d held=%d sim=%d stock=%lld"),
        GFrameCounter,*K.ToString(),Id,int(Articulated(Id)),Marked,GripId,int(Body->IsSimulatingPhysics()),BalanceMM3);
    auto ConnectedEdges=FrameEdges(Id);
    if(!ConnectedEdges.Contains(SelectedPin))SelectedPin=ConnectedEdges.Num()?ConnectedEdges[0]:0;
    if(K!=EKeys::B&&K!=EKeys::X)PendingCut=0;
    if(K==EKeys::K)
    {
        if(ConnectedEdges.Num())SelectedPin=ConnectedEdges[(ConnectedEdges.IndexOfByKey(SelectedPin)+1)%ConnectedEdges.Num()];
        PanelText=SelectedPin?FString::Printf(TEXT("当前连接 %d · K 继续轮选"),SelectedPin):TEXT("这个木件没有入轴或补轴");
        return true;
    }
    if(!InReach){PanelText=TEXT("超出手长，请靠近");return true;}
    if(D||K==EKeys::Home||K==EKeys::Invalid){if(GripId&&GripId!=Id)GripId=0;return true;}
    if(K==EKeys::F5){SaveFrame(P);PanelText=SaveMessage;return true;}
    if(bDirty){PanelText=TEXT("请先退出，F5 重试保存");return true;}
    if(Released.Contains(Id))
    {
        if(K!=EKeys::R){PanelText=TEXT("旧式散件 · R 接入机架，保留原刚体和动量");return true;}
        Released.FindChecked(Id)->YieldBody();Released.Remove(Id);
        Body->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
        Body->SetUseCCD(true);FrameMembers.Add(Id);Unbolted.Add(Id);Body->WakeRigidBody();
        Commit(P,TEXT("接入散件"));PanelText=TEXT("现在是自由刚体，H 可拿放");return true;
    }
    if(K==EKeys::SpaceBar){Marked=Id;PanelText=TEXT("已记下第一件 · 切到第二件按回车刚接");return true;}
    if(K==EKeys::M){JointAxis=(JointAxis+1)%3;PanelText=FString::Printf(TEXT("补轴方向 · 首件局部 %c"),TEXT("XYZ")[JointAxis]);return true;}
    if(K==EKeys::B)
    {
        if(!SelectedPin||!Hinges.Contains(SelectedPin)){PanelText=TEXT("K 选择要分离的关节 · 补轴用 X");return true;}
        if(PendingCut!=SelectedPin){PendingCut=SelectedPin;PanelText=FString::Printf(TEXT("再次按 B 分离轴 %d，保留下游连接"),SelectedPin);return true;}
        PendingCut=0;CutBranch(P,Id);return true;
    }
    if(K==EKeys::Y||K==EKeys::X)
    {
        if(!Marked||Marked==Id||!Choices.Contains(Marked)){PanelText=TEXT("先按空格标记另一件");return true;}
        if(FVector::Dist(Parts.FindChecked(Marked).Body->GetComponentLocation(),P.GetPawnViewLocation())>3500.*MM*P.GetBodyScale())
        {PanelText=TEXT("已标记木件超出手长");return true;}
        auto Prior=CrossPins;
        if(K==EKeys::X)
        {
            int Index=CrossPins.IndexOfByPredicate([&](auto& Joint){return Joint.Key==SelectedPin&&Joint.In(Marked)&&Joint.In(Id);});
            if(Index<0){PanelText=TEXT("这两件之间没有补轴");return true;}
            if(PendingCut!=SelectedPin){PendingCut=SelectedPin;PanelText=FString::Printf(TEXT("再按 X 只拆补轴 %d"),SelectedPin);return true;}
            PendingCut=0;CrossPins.RemoveAt(Index);
        }
        else if(!BuildCross(Marked,Id,JointAxis,PanelText))return true;
        if(!RefreshBonds(P)){CrossPins=Prior;RefreshBonds(P);PanelText=TEXT("这处接点无法建立，原状保留");return true;}
        if(K==EKeys::Y)SelectedPin=NextLink++;
        Commit(P,K==EKeys::Y?TEXT("加接转轴"):TEXT("卸下补轴"),2);
        Marked=0;PanelText=K==EKeys::Y?TEXT("补轴已安装，保留其余连接"):TEXT("已卸选中补轴");return true;
    }
    if(K==EKeys::Enter||K==EKeys::Delete)
    {
        if(!Marked||Marked==Id||!Choices.Contains(Marked)){PanelText=TEXT("先按空格标记另一件");return true;}
        auto* Other=Parts.FindChecked(Marked).Body.Get();
        FIntPoint Edge(FMath::Min(Marked,Id),FMath::Max(Marked,Id));
        const bool Delete=K==EKeys::Delete;
        if(Delete!=Bonds.Contains(Edge)){PanelText=Delete?TEXT("两件没有刚接边"):TEXT("已刚接 · 不重复加锁");return true;}
        if(!Delete)
        {
            const auto Reach=FVector::Dist(Other->GetComponentLocation(),P.GetPawnViewLocation());
            if(Reach>3500.*MM*P.GetBodyScale()){PanelText=TEXT("第一件超出手长");return true;}
            FVector Area;
            if(!AssemblyFaces::Common(Other,Body,Area))
            {PanelText=TEXT("两个装配面没有接触 · 移到贴合处再连接");return true;}
        }
        auto Before=Bonds;
        if(Delete)Bonds.Remove(Edge);else Bonds.Add(Edge);
        if(!Articulated(Id))FrameMembers.Add(Id);
        if(!Articulated(Marked))FrameMembers.Add(Marked);
        if(!RefreshBonds(P)){Bonds=Before;RefreshBonds(P);PanelText=TEXT("连接求解失败，已保留原状");return true;}
        Marked=0;PanelText=Delete?TEXT("仅拆选中的刚接边"):TEXT("已刚接 · R 释放这一组的世界固定");
        Commit(P,Delete?TEXT("拆刚接"):TEXT("刚接"),2);return true;
    }
    if(K==EKeys::R||K==EKeys::F)
    {GripId=0;ChangeFrame(P,Id,K==EKeys::R);return true;}
    if(K==EKeys::T)
    {SetVise(P,Id,!Vises.Contains(Id));PanelText=Vises.Contains(Id)?TEXT("只夹住选中刚体 · T 松开"):TEXT("临时夹具已松开");return true;}
    if(K==EKeys::J){P.UI->Power.BindRig(Id,FineKey);return true;}
    if(K==EKeys::BackSpace)
    {
        if(!FrameMembers.Contains(Id)||Unbolted.Contains(Id)||ByWood(Id)||Bonds.ContainsByPredicate([&](const FIntPoint& E){return E.X==Id||E.Y==Id;})||
            P.UI->Power.OnTimber(Parts.FindChecked(Id).Box))
        {PanelText=TEXT("先固定，拆开与这件相连的边及铜路");return true;}
        const auto Home=Parts.FindChecked(Id).Box;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(ReturnStock),false,&P);
        Query.AddIgnoredActor(Body->GetOwner());
        if(TouchesPlayer(P,Home)||P.GetWorld()->OverlapBlockingTestByChannel(Home.GetCenter(),FQuat::Identity,ECC_Pawn,FCollisionShape::MakeBox(Home.GetExtent()-FVector(.02*MM)),Query))
        {PanelText=TEXT("取材原位已占用，先移开障碍");return true;}
        Body->SetWorldLocationAndRotation(Home.GetCenter(),FQuat::Identity,false,nullptr,ETeleportType::TeleportPhysics);
        FrameMembers.Remove(Id);PanelText=TEXT("已放回原处 · 可用原回收工具");Commit(P,TEXT("放回原位"),1);return true;
    }
    if(!Body->IsSimulatingPhysics()||Vises.Contains(Id))
    {PanelText=TEXT("请先按 R 释放或 T 松夹");return true;}
    const double Step=FineKey?5.:40.;
    if(K==EKeys::H||K==EKeys::LeftMouseButton)
    {
        if(GripId)GripId=0;
        else
        {
            GripId=Id;FrameHandLocal=FVector::ZeroVector;
            if(K==EKeys::LeftMouseButton||FineKey)
            {
                const FVector GrabFrom=P.GetPawnViewLocation();
                FCollisionQueryParams Probe(SCENE_QUERY_STAT(AssemblyGrip),false,&P);
                FHitResult GripHit;
                if(P.GetWorld()->LineTraceSingleByChannel(GripHit,GrabFrom,GrabFrom+P.GetControlRotation().Vector()*3500.*MM*P.GetBodyScale(),ECC_Visibility,Probe)
                    &&GripHit.GetComponent()==Body)FrameHandLocal=Body->GetComponentTransform().InverseTransformPosition(GripHit.ImpactPoint);
                else {GripId=0;PanelText=TEXT("请瞄准所选木件的可见位置，或 H 抓中心");return true;}
            }
            GripGoal=Body->GetComponentTransform().TransformPosition(FrameHandLocal)+FVector(0.,0.,Step*MM);
        }
        PanelText=GripId?TEXT("已抓住一点，WASD 移动"):TEXT("已松手");FramePending=true;
    }
    const FVector Motion(int(K==EKeys::W)-int(K==EKeys::S),int(K==EKeys::D)-int(K==EKeys::A),int(K==EKeys::PageUp)-int(K==EKeys::PageDown));
    int Spin=int(K==EKeys::E)-int(K==EKeys::Q);
    auto Connected=LinkedFrame(Id,true);
    double Mass=0.;
    for(int Key:Connected)if(auto* Part=Parts.FindChecked(Key).Body.Get();Part&&Part->IsSimulatingPhysics())
    {Mass+=Part->GetMass();Part->WakeRigidBody();}
    if(!Motion.IsZero()||Spin)
    {
        if(GripId)
        {
            auto Next=GripGoal+Motion*(Step*MM);
            if(FVector::Distance(Next,P.GetPawnViewLocation())<3500.*MM*P.GetBodyScale())GripGoal=Next;
        }
        else if(!Motion.IsZero())Body->AddImpulse(Motion*(Mass*MM*(FineKey?140.:520.)));
        if(Spin)Body->AddAngularImpulseInRadians(FVector::UpVector*(Spin*(FineKey?.32:2.)*Body->BodyInstance.GetBodyInertiaTensor().GetMax()));
        FramePending=true;LastFrameSave=P.GetWorld()->GetTimeSeconds();
    }
    return true;
}
void FStudyBuilder::DrawFrame(FRoomDraw& D)const
{
    using namespace Room;
    auto* Part=Parts.Find(FrameTarget);if(!Part||!Part->Body.IsValid())return;
    const auto* Body=Part->Body.Get();
    const FVector Position=Body->GetComponentLocation()/MM;
    D.Round(20,100,491,378,13,RGB(0x0b2325,.955f));
    D.Left(FString::Printf(TEXT("自由装配   #%d    %s"),FrameTarget,GripId?TEXT("单点拿取"):Vises.Contains(FrameTarget)?TEXT("临时夹住"):Articulated(FrameTarget)?TEXT("关节活动"):Unbolted.Contains(FrameTarget)?TEXT("可移动"):TEXT("世界固定")),38,117,20,Cream,454);
    D.Left(FString::Printf(TEXT("刚接组 %d 件     含关节 %d 件     已标记 #%d"),LinkedFrame(FrameTarget,false).Num(),LinkedFrame(FrameTarget,true).Num(),Marked),38,153,16,Jade,454);
    D.Left(FString::Printf(TEXT("位置    %.1f   %.1f   %.1f  mm"),Position.X,Position.Y,Position.Z),38,179,16,Mist,454);
    D.Left(TEXT("←→ 选件    空格 标记    Enter 刚接    Delete 拆边"),38,213,16,Cream,462);
    D.Left(TEXT("R 释放    F 固定    T 临时夹紧    J 固定板上铜路"),38,242,16,Cream,456);
    D.Left(TEXT("H 中心 / 左键抓点   WASD 移   Q/E 转   PgUp/Dn 升降"),38,270,16,Cream,456);
    D.Left(TEXT("Home 首件   退格 归位    F5 保存   Esc 退出"),38,297,15,Mist,452);
    D.Left(TEXT("B 取下整支    Y 接补轴    M 选方向    X 卸补轴"),38,324,15,Jade,458);
    D.Left(TEXT("J 绑定板上器材    Shift+J 解除    Ctrl+Z 可撤销"),38,351,15,Mist,458);
    D.Left(FString::Printf(TEXT("K 轮选    连接 %d     补轴向 %c     世界固定点 %d"),SelectedPin,TEXT("XYZ")[JointAxis],
        LinkedFrame(FrameTarget,true).Array().FilterByPredicate([&](int I){return !ActiveSupport(I);}).Num()),38,381,15,Jade,453);
    D.Left(PanelText,38,421,16,Gold,458);
    auto Mark=D.HUD.Project(Body->GetComponentLocation());
    if(Mark.Z>0.){D.Round(Mark.X/D.S-6,Mark.Y/D.S-6,12,12,6,Gold);D.Left(FString::Printf(TEXT("#%d"),FrameTarget),Mark.X/D.S+10,Mark.Y/D.S-16,16,Gold,100);}
}



void FStudyBuilder::ReleaseUnsupported(AStudyCharacter& P)
{
    // Only material with a static route to the room can remain a building
    // support. Falling neighbours keep separate rigid bodies.
    TSet<int32> Fixed;TArray<int32> Queue;
    for(const auto& It:Parts)if(!Mobile(It.Key)&&(It.Value.bFoundation||FrameMembers.Contains(It.Key)))
    {Fixed.Add(It.Key);Queue.Add(It.Key);}
    while(!Queue.IsEmpty())
    {
        const int I=Queue.Pop(EAllowShrinking::No);
        for(int J:Parts.FindChecked(I).Neighbours)if(Parts.Contains(J)&&!Mobile(J)&&!Fixed.Contains(J))
        {Fixed.Add(J);Queue.Add(J);}
    }
    TMap<int,int> Groups;
    for(auto& It:Parts)
    {
        if(Fixed.Contains(It.Key)||Mobile(It.Key))continue;
        const int G=It.Value.Group;
        if(G)
        {
            auto& Root=Groups.FindOrAdd(G);
            if(!Root)Root=It.Key;
            else Bonds.AddUnique(FIntPoint(FMath::Min(Root,It.Key),FMath::Max(Root,It.Key)));
        }
        SetFrameBody(P,It.Key,true);
        UE_LOG(LogTemp,Display,TEXT("FrameDrop frame=%llu id=%d"),GFrameCounter,It.Key);
    }
}
void FStudyBuilder::CutBranch(AStudyCharacter& P,int Id)
{
    auto* JointPart=Hinges.Contains(SelectedPin)?Hinges.FindChecked(SelectedPin).Get():nullptr;
    if(!JointPart||JointPart->Installed.Assembly){PanelText=TEXT("实体轴请用原拆销操作");return;}
    const auto& A=JointPart->Installed;
    if(P.UI->Power.Equipped(A.LinkId)){PanelText=TEXT("这根轴仍有跨缝绕组 · 请先取回这套铜件");return;}
    if(Severed.Contains(A.LinkId)){PanelText=TEXT("支路已独立 · Ctrl+Z 恢复拆分");return;}
    if(Vises.Contains(Id)){PanelText=TEXT("按 T 松开要取下的分支");return;}
    if(!Articulated(A.Post))FrameMembers.Add(A.Post);
    FrameMembers.Add(Id);
    SaveFrame(P);if(bDirty){PanelText=TEXT("保存失败，仍保留连接");return;}
    Severed.Add(A.LinkId);
    if(!JointPart->Reconnect()){Severed.Remove(A.LinkId);PanelText=TEXT("连接未能安全拆下");return;}
    const auto& Part=Parts.FindChecked(Id);
    Part.Body->WakeRigidBody();
    Commit(P,TEXT("取下分支"),1);
    PanelText=FString::Printf(TEXT("已解开轴 %d · 此端和下游按原有连接活动"),A.LinkId);
    UE_LOG(LogTemp,Display,TEXT("FrameCut frame=%llu id=%d link=%d downstream=%d"),GFrameCounter,Id,A.LinkId,LinkedFrame(Id,true).Num());
}
bool FStudyBuilder::BuildCross(int A,int B,int Normal,FString& Why)
{
    auto* First=Parts.FindChecked(A).Body.Get();auto* Second=Parts.FindChecked(B).Body.Get();
    if(!First||!Second||A==B){Why=TEXT("请选择两个不同刚体");return false;}
    if(!First->IsSimulatingPhysics()&&!Second->IsSimulatingPhysics())
    {Why=TEXT("两端都固定在世界 · 先选一端按 R 释放");return false;}
    auto TA=First->GetComponentTransform();auto TB=Second->GetComponentTransform();
    FVector PT;
    if(!AssemblyFaces::Common(First,Second,PT)){Why=TEXT("需有实际接触面，棱角擦到不能接轴");return false;}
    FVector Local(0.);Local[Normal]=1.;
    FAssemblyEdge Edge;
    Edge.Left=A;Edge.Right=B;Edge.Key=NextLink;
    Edge.A=TA.InverseTransformPosition(PT)/MM;Edge.B=TB.InverseTransformPosition(PT)/MM;
    Edge.N=Local;Edge.M=TB.InverseTransformVectorNoScale(TA.TransformVectorNoScale(Local));
    for(auto& Old:CrossPins)
        if((Old.Left==A&&Old.Right==B&&Old.A.Equals(Edge.A,.02)&&FMath::Abs(Old.N.Dot(Edge.N))>.99999)||
           (Old.Left==B&&Old.Right==A&&Old.B.Equals(Edge.A,.02)&&FMath::Abs(Old.M.Dot(Edge.N))>.99999))
        {Why=TEXT("同点同轴已连接");return false;}
    CrossPins.Add(Edge);
    return true;
}

