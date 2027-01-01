#include "StudyBuilder.h"
#include "GameFramework/HUD.h"
#include "StudyLift.inl"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "StudyFlight.h"
#include "StudyUnits.h"
#include "Components/BoxComponent.h"
#include "Misc/Paths.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"

namespace StudyHand
{
    constexpr double U=StudyUnits::UUPerCm/10.;
    bool Recording(){return FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"));}
    FString V(const FVector& P)
    {
        return FString::Printf(TEXT("%.12f,%.12f,%.12f"),P.X/U,P.Y/U,P.Z/U);
    }
    // Distance of the farthest corner, in the held prism's frame.
    double Far(const FVector& Delta,const FQuat& Q,const FVector& H)
    {
        return (Q.UnrotateVector(Delta).GetAbs()+H).Size();
    }
    // Exact capsule axis vs oriented box distance. Squared distance is a
    // piecewise quadratic between crossings of the six face planes.
    double Gap(FVector D,FVector Axis,FVector H,double Radius)
    {
        auto Eval=[&](double T)
        {
            const FVector P=(D+Axis*T).GetAbs()-H;
            return P.ComponentMax(FVector::ZeroVector).SizeSquared();
        };
        double Cut[8]={-1.,1.};
        int32 N=2;
        for(int I=0;I<3;++I) if(FMath::Abs(Axis[I])>1.e-10)
            for(double S:{-1.,1.})
            {
                double T=(S*H[I]-D[I])/Axis[I];
                if(T>-1. && T<1.) Cut[N++]=T;
            }
        for(int I=1;I<N;++I)
            for(int J=I;J>0 && Cut[J]<Cut[J-1];--J) Swap(Cut[J],Cut[J-1]);
        double Best=Eval(-1.);
        for(int K=1;K<N;++K)
        {
            double M=(Cut[K-1]+Cut[K])*.5,A=0.,B=0.;
            for(int I=0;I<3;++I)
            {
                const double X=D[I]+M*Axis[I];
                if(FMath::Abs(X)>H[I])
                {
                    A+=Axis[I]*Axis[I];
                    B+=Axis[I]*(D[I]-(X>0.?H[I]:-H[I]));
                }
            }
            Best=FMath::Min(Best,Eval(A>0.?FMath::Clamp(-B/A,Cut[K-1],Cut[K]):M));
        }
        return FMath::Sqrt(Best)-Radius;
    }
    // Convex distance along a relative translation. The residual interval
    // bounds any error by its length, including at a glancing contact.
    double SweepPerson(FVector From,FVector To,const FQuat& Q,FVector H,const UCapsuleComponent& Capsule)
    {
        const double R=Capsule.GetScaledCapsuleRadius();
        const FVector A=Q.UnrotateVector(FVector::UpVector*(Capsule.GetScaledCapsuleHalfHeight()-R));
        const FVector Start=Q.UnrotateVector(From),Delta=Q.UnrotateVector(To-From);
        const double Length=Delta.Size();
        const double G=Gap(Start,A,H,R);
        if(G>Length+.002*U || Length<1.e-8) return G-Length;
        double L=0.,B=1.;
        for(int I=0; I<42 && (B-L)*Length>.0001*U;++I)
        {
            const double X=(2.*L+B)/3.,Y=(L+2.*B)/3.;
            if(Gap(Start+X*Delta,A,H,R)<Gap(Start+Y*Delta,A,H,R)) B=Y; else L=X;
        }
        return Gap(Start+L*Delta,A,H,R)-(B-L)*Length;
    }
}

#include "StudyGentle.inl"

bool FStudyBuilder::IsHolding() const { return Flight && Flight->Held(); }

// Reserve the visible projection of the physical shape AND the rendered
// potential support outline. Ignore corners behind the camera.
void FStudyBuilder::Framing(AHUD& HUD,FVector4& Body,FVector4& Mark) const
{
    const auto* P=Parts.Find(IsLoose()?LooseId:(Selection.Num()==1?Selection.Array()[0]:0));
    if(!P || !P->Body.IsValid())return;
    auto Include=[&](const FVector& Point,FVector4& Zone)
    {
        const auto Projected=HUD.Project(Point);
        if(Projected.Z>0.)
        {
            Zone.X=FMath::Min(Zone.X,Projected.X);
            Zone.Y=FMath::Min(Zone.Y,Projected.Y);
            Zone.Z=FMath::Max(Zone.Z,Projected.X);
            Zone.W=FMath::Max(Zone.W,Projected.Y);
        }
    };
    const UBoxComponent& Block=*P->Body.Get();
    const FVector Center=Block.GetComponentLocation(),Half=Block.GetScaledBoxExtent();
    const FQuat Rotation=Block.GetComponentQuat();
    for(int I=0;I<8;++I)
    {
        const FVector Sign(I&1?1.:-1.,I&2?1.:-1.,I&4?1.:-1.);
        Include(Center+Rotation.RotateVector(Half*Sign),Body);
        if(IsLoose() && !IsHolding() && PinBox.IsValid)
            Include(PinBox.GetCenter()+PinBox.GetExtent()*Sign,Mark);
        if(IsHolding() && Landing.Id==LooseId && Landing.Plane)
        {
            // All eight projected corners bound the four retained by DrawLanding.
            FVector Corner=Landing.Predicted+Landing.Rotation.RotateVector(Landing.Half*Sign);
            Corner.Z=Landing.Base.Max.Z;
            Include(Corner,Mark);
        }
    }
}

void FStudyBuilder::ObserveBlock(const FHitResult& Hit,FVector Position,FVector Goal,bool Blocked)
{
    using namespace StudyHand;
    const double Range=ReachMM*U;
    auto& W=ContactWatch;
    // Flush contact with a support is normal. An embedded edge differs
    // in that the player cannot lift the piece off it.
    if(!Blocked || !Hit.GetComponent() || (Hit.Normal.Z>.70 && Hit.PenetrationDepth<=.01*U)
        || (Goal-Position).Size()<.002*Range)
    {
        W=FContactWatch();
        return;
    }
    const double Now=FPlatformTime::Seconds();
    if(W.Surface.Get()!=Hit.GetComponent() || W.Item!=Hit.Item ||
        (Position-W.Position).Size()>.00001*Range || GFrameCounter>W.Stamp+1)
    {
        W=FContactWatch();
        W.Surface=Hit.GetComponent(); W.Item=Hit.Item; W.Position=Position; W.Goal=Goal;
        W.Stamp=GFrameCounter; W.Clock=Now;
        return;
    }
    if(W.Stamp==GFrameCounter)return;
    W.Stamp=GFrameCounter;
    if(!W.Trying)W.Trying=(Goal-W.Goal).Size()>.004*Range;
    else
    {
        W.Elapsed+=FMath::Clamp(Now-W.Clock,0.,.07);
        ++W.Frames;
        W.Hint=W.Elapsed>=.32 && W.Frames>=5;
    }
    W.Clock=Now;
}

void FStudyBuilder::CarryFocus(bool Active)
{
    ForgetLanding();
    bCarryPaused=!Active;
    LiftLine.Reset(); GripLine.Reset(); bGripReady=false;
    if(IsLoose())
    {
        IgnoreClickUntil=FPlatformTime::Seconds()+.18;
        if (StudyHand::Recording())
            UE_LOG(LogTemp,Display,TEXT("HandFocus active=%d id=%d held=%d frame=%llu"),int(Active),LooseId,int(IsHolding()),GFrameCounter);
    }
}

FStudyBuilder::FGrip FStudyBuilder::TestGrip(AStudyCharacter& Player,UBoxComponent* B) const
{
    using namespace StudyHand;
    FGrip R;
    if(!IsValid(B)) return R;
    const FVector C=B->GetComponentLocation(),H=B->GetScaledBoxExtent();
    const FQuat Q=B->GetComponentQuat();
    R.Radius=H.Size()/U;
    R.Farthest=Far(C-Eye,Q,H)/U;
    FHitResult First;
    FCollisionQueryParams Ray(SCENE_QUERY_STAT(PickSight),false,&Player);
    const bool Hit=Player.GetWorld()->LineTraceSingleByChannel(First,Eye,Eye+Forward*(14000.*U),ECC_Visibility,Ray);
    R.First=First.GetComponent();
    R.Aim=Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(R.First));
    R.Point=First.ImpactPoint;
    R.Item=First.Item;
    R.Hit=Hit?FVector::Distance(Eye,R.Point)/U:-1.;
    if(!Hit || First.bStartPenetrating || R.First!=B){R.Code=TEXT("Sight");R.Hint=TEXT("换个角度，直接瞄准木件");}
    else if(R.Hit*U<Near){R.Code=TEXT("Near");R.Hint=TEXT("离眼睛太近，请后退");}
    else if(!StudyLift::Fits(R.Radius,Player.GetBodyScale()))
    {
        R.Code=TEXT("Large");
        R.Hint=StudyLift::Fits(R.Radius,1.)?TEXT("右键还原后再长大"):TEXT("正常身高也拿不起");
    }
    else if(R.Farthest>ReachMM){R.Code=TEXT("OutOfReach");R.Hint=TEXT("最远角超距，请走近");}
    else
    {
        Ray.AddIgnoredComponent(B);
        if(Player.GetWorld()->LineTraceTestByChannel(Eye,C,ECC_Visibility,Ray))
        {R.Code=TEXT("Center");R.Hint=TEXT("中心被挡，请换个角度");}
        else if(SweepPerson(C-Player.GetActorLocation(),C-Player.GetActorLocation(),Q,H,*Player.GetCapsuleComponent())<.001*U)
        {R.Code=TEXT("Player");R.Hint=TEXT("贴身了，请后退一点");}
        else {R.Code=TEXT("OK");R.Hint=TEXT("左键拿起");}
    }
    return R;
}

void FStudyBuilder::PickUp(AStudyCharacter& Player)
{
    using namespace StudyHand;
    RefreshLoose(Player);
    auto Refuse=[&](const TCHAR* Code,const TCHAR* Text)
    {
        Message(Text);
        ChangeLog(Player,TEXT("Pick"),Code,LooseId);
    };
    auto* B=Flight->Box();
    if (!B || !Flight->Stable()) return Refuse(TEXT("Moving"),TEXT("等待落稳后再点击"));
    const FVector C=B->GetComponentLocation();
    const FQuat Q=B->GetComponentQuat();
    const auto R=TestGrip(Player,B);
    TargetId=R.Aim;
    HitDistanceMM=R.Hit;
    if(Recording())
        UE_LOG(LogTemp,Display,TEXT("HandSight frame=%llu id=%d body=%u eye=%s center=%s first=%s item=%d aim=%d point=%s distance=%.12f far=%.12f reach=%.12f radius=%.12f grip=%s"),
            GFrameCounter,LooseId,B->GetUniqueID(),*V(Eye),*V(C),*GetNameSafe(R.First),R.Item,TargetId,*V(R.Point),
            R.Hit,R.Farthest,ReachMM,R.Radius,*R.Code);
    if(R.Code!=TEXT("OK"))return Refuse((R.Code==TEXT("Center")||R.Code==TEXT("Near"))?TEXT("Sight"):*R.Code,*R.Hint);
    LastCapsule=Player.GetActorLocation();
    const int32 Bearing=Flight->SupportId();
    const auto Size=Parts.FindChecked(LooseId).Size;
    WakeNear(B->Bounds.GetBox(),LooseId);
    if(!Flight->Hold(false))
        return Refuse(TEXT("CreateFailed"),TEXT("没有拿起，仍可重试或还原"));
    ForgetLanding();
    HandRotation=Q;
    bPinReady=false;
    PinBox.Init();
    Notice.Reset();
    UE_LOG(LogTemp,Display,TEXT("FlightEnd name=%s id=%d action=Pick correction=-1.0000000000 position=%s q=%.15g,%.15g,%.15g,%.15g center=%s size=%d,%d,%d support=%d stable=1 changed=0 frame=%llu held=0"),
        *Flight->Name(),LooseId,*V(C),Q.X,Q.Y,Q.Z,Q.W,*V(C),Size.X,Size.Y,Size.Z,Bearing,GFrameCounter);
    ChangeLog(Player,TEXT("Pick"),TEXT("OK"),LooseId);
    Player.SoundEvent(ERoomCue::Pick,C/U,FString::FromInt(LooseId));
    FollowHand(Player);
}

bool FStudyBuilder::PutDown(AStudyCharacter& Player,const TCHAR* Why)
{
    using namespace StudyHand;
    const bool bManualDrop=FCString::Strcmp(Why,TEXT("Click"))==0;
    if(bManualDrop)
    {
        FollowHand(Player);
        if(!IsHolding() || !bHandChecked)return false;
        const bool Fresh=LastOutline.Id==LooseId && LastOutline.Frame+2>=GFrameCounter &&
            Landing.Center.Equals(LastOutline.Center,.0001*U) &&
            Landing.Rotation.AngularDistance(LastOutline.Rotation)<.00001 &&
            Landing.Surface==LastOutline.Surface && Landing.Item==LastOutline.Item;
        const bool Gentle=Fresh && LastOutline.Aligned && Landing.Aligned;
        const bool Wait=((LastOutline.Aligned || Landing.Aligned) && !Gentle) ||
            (LastOutline.Phase==TEXT("Aligning") && (!Fresh || Landing.Phase!=LastOutline.Phase));
        if(Recording())
            UE_LOG(LogTemp,Display,TEXT("DropDecision frame=%llu id=%d shownFrame=%llu mode=%s fresh=%d risk=%s"),
                GFrameCounter,LooseId,LastOutline.Frame,Wait?TEXT("Changed"):Gentle?TEXT("Gentle"):TEXT("Free"),int(Fresh),*Landing.Risk);
        if(Wait)
        {
            Message(TEXT("位置已变，请看准后再松手"));
            ChangeLog(Player,TEXT("Drop"),TEXT("Changed"),LooseId);
            return false;
        }
    }
    const TCHAR* Action=bManualDrop?TEXT("Drop"):TEXT("AutoDrop");
    auto* B=Flight->Box();
    const FVector C=B->GetComponentLocation(), H=B->GetScaledBoxExtent();
    const auto S=Parts.FindChecked(LooseId).Size;
    const FQuat Q=B->GetComponentQuat();
    if(SweepPerson(C-Player.GetActorLocation(),C-Player.GetActorLocation(),Q,H,*Player.GetCapsuleComponent())<0.)
    {
        Message(TEXT("与人物重叠，先让开或右键还原"));
        ChangeLog(Player,Action,TEXT("Player"),LooseId);
        return false;
    }
    FHitResult Hit;
    FCollisionQueryParams Ray(SCENE_QUERY_STAT(DropGround),false,&Player);
    Ray.AddIgnoredComponent(B);
    UWorld* World=Player.GetWorld();
    World->LineTraceSingleByChannel(Hit,C,C-FVector(0,0,5000.*U),ECC_Pawn,Ray);
    if(!Flight->Drop(false))
    {
        Message(TEXT("无法松手，木件仍在手中，请重试"));
        ChangeLog(Player,Action,TEXT("CreateFailed"),LooseId);
        return false;
    }
    bPinReady=false;
    PinBox.Init();
    Correction=0.;
    if(Recording()) UE_LOG(LogTemp,Display,TEXT("DeskBelow frame=%llu component=%s item=%d hit=%s"),
        GFrameCounter,*GetNameSafe(Hit.GetComponent()),Hit.Item,*V(Hit.ImpactPoint));
    UE_LOG(LogTemp,Display,TEXT("FlightStart name=%s id=%d scale=%.9f ground=%.12f surface=%d origin=%s size=%d,%d,%d gravity=%.12f frame=%llu cause=%s body=%u q=%.15g,%.15g,%.15g,%.15g"),
        *Flight->Name(),LooseId,Player.GetBodyScale(),Hit.bBlockingHit?Hit.ImpactPoint.Z/U:-1.,
        Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Hit.GetComponent())),*V(C),S.X,S.Y,S.Z,World->GetGravityZ(),GFrameCounter,
        Why,B->GetUniqueID(),Q.X,Q.Y,Q.Z,Q.W);
    ForgetLanding();
    if(bManualDrop) Notice.Reset(); else Message(TEXT("距离或视线受限，已在原侧松手"));
    RefreshLoose(Player);
    ChangeLog(Player,Action,TEXT("OK"),LooseId);
    if(bManualDrop) Player.SoundEvent(ERoomCue::Drop,C/U,FString::FromInt(LooseId));
    return true;
}

namespace StudyHand
{
    // An upward sweep can report a zero-depth, non-penetrating hit on the
    // tessellated mat at a distance of a few nanometres. Prove separation
    // with all eight vertices, not just the centre or the hit normal.
    static bool Sweep(UWorld* World,TArray<FHitResult>& Hits,FVector C,FVector Goal,FQuat Q,FVector H,
        const FCollisionShape& Shape,FCollisionQueryParams Query,bool Compare=false)
    {
        World->SweepMultiByChannel(Hits,C,Goal,Q,ECC_Visibility,Shape,Query);
        auto* Scene=FDormScene::Get(World);
        const auto Delta=Goal-C;
        const double Bottom=C.Z-Q.UnrotateVector(FVector::UpVector).GetAbs().Dot(H);
        UPrimitiveComponent* Support=nullptr;
        for(const auto& Hit:Hits)
        {
            if(!Hit.bBlockingHit)continue;
            auto* Comp=Hit.GetComponent();
            const auto* Part=Scene&&Comp?Scene->Find(Comp):nullptr;
            const bool Mat=Part&&FCString::Strcmp(Part->Id,TEXT("Mat.pad"))==0;
            const double Top=Mat?FMath::Max(Comp->Bounds.GetBox().Max.Z,(Part->Z+Part->SZ*.5)*U):0.;
            const double Dist=Delta.Size()*Hit.Time/U;
            const bool Leaving=Mat && Delta.Z>1.e-7 && !Hit.bStartPenetrating && Hit.PenetrationDepth==0.f
                && Hit.Normal.Z>.99999 && Delta.Dot(Hit.Normal)>1.e-7 && Dist<=.0001 && FMath::Abs(Bottom-Top)<=.0001*U;
            if(Recording() && (Compare||Leaving))
                UE_LOG(LogTemp,Display,TEXT("StudySeparate frame=%llu probe=%d surface=%s bottom=%.12f top=%.12f rise=%.12f distance=%.12f normal=%.12f start=%d depth=%.12f repeat=%d"),
                    GFrameCounter,int(Compare),Part?Part->Id:TEXT("-"),Bottom/U,Top/U,Delta.Z/U,Dist,Hit.Normal.Z,int(Hit.bStartPenetrating),Hit.PenetrationDepth/U,int(Leaving));
            if(Leaving)Support=Comp;
        }
        if(!Support)return false;
        // A registered, immobile mat is entirely below the rising prism.
        // Repeat the full path from the original point against everything else.
        Query.AddIgnoredComponent(Support);Hits.Reset();
        World->SweepMultiByChannel(Hits,C,Goal,Q,ECC_Visibility,Shape,Query);
        return true;
    }
    static void Probe(UWorld* World,const FCollisionQueryParams& Query)
    {}
}

void FStudyBuilder::FollowHand(AStudyCharacter& Player)
{
    bHandChecked=false;
    using namespace StudyHand;
    UWorld* World=Player.GetWorld();
    auto* B=Flight->Box();
    const FVector C=B->GetComponentLocation(),H=B->GetScaledBoxExtent();
    const FQuat Q=HandRotation;
    Eye=Player.GetPawnViewLocation();
    Forward=Player.GetControlRotation().Vector();
    const FVector Cap=Player.GetActorLocation();
    const auto* Capsule=Player.GetCapsuleComponent();
    ReachMM=3500.*Player.GetBodyScale();
    const double Reach=ReachMM*U;
    // Pitch controls the lift. Keep the centre low in the view and clear
    // of the player, including when the player looks straight down.
    const FVector Heading=FRotator(0.,Player.GetControlRotation().Yaw,0.).Vector();
    const double Lateral=FMath::Max(.5*Reach*Forward.Size2D(),Capsule->GetScaledCapsuleRadius()+H.Size()+.012*Reach);
    const double Rise=.5*Forward.Z-.078*FMath::Clamp(1.+Forward.Z*1.75,0.,1.);
    const FVector Goal=Eye+Heading*Lateral+FVector::UpVector*(Reach*Rise);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(HandSweep),false,&Player);
    Query.AddIgnoredComponent(B);
    auto Sight=[&](FVector P){return !World->LineTraceTestByChannel(Eye,P,ECC_Visibility,Query);};
    const bool Looks=Sight(C);
    const bool Close=Far(C-Eye,Q,H)<=Reach;
    const double Initial=Gap(Q.UnrotateVector(C-Cap),Q.UnrotateVector(FVector::UpVector*
        (Capsule->GetScaledCapsuleHalfHeight()-Capsule->GetScaledCapsuleRadius())),H,Capsule->GetScaledCapsuleRadius());
    if(!Looks || !Close || Initial<0.)
    {
        ForgetLanding();
        // Never pull an unreachable box back through scenery. If the player
        // has stepped inside, keep the last pose frozen until clear.
        Reason=!Looks?TEXT("Sight"):!Close?TEXT("Distance"):TEXT("Player");
        LooseHint=TEXT("木件停在障碍前，请退回或右键还原");
        if(Recording()) UE_LOG(LogTemp,Display,TEXT("HandLimit frame=%llu id=%d code=%s center=%s eye=%s gap=%.12f"),
            GFrameCounter,LooseId,*Reason,*V(C),*V(Eye),Initial/U);
        if(Initial>=0.) PutDown(Player,*Reason);
        LastCapsule=Cap;
        return;
    }
    const bool HoldPosition=SetDown.Locked && SameIntent(Goal);
    if(!HoldPosition && SetDown.Locked) SetDown=FSetDown();
    const FVector Delta=HoldPosition?FVector::ZeroVector:Goal-C;
    const double Len=Delta.Size();
    FVector Next=HoldPosition?C:Goal;
    FHitResult Block;
    bool Stop=false;
    const FCollisionShape Shape=FCollisionShape::MakeBox(H);
    const bool CenterBlocked=World->LineTraceTestByChannel(C,Goal,ECC_Visibility,Query);
    if(Len>1.e-6)
    {
        TArray<FHitResult> Hits;
        // A touching top can arrive as a blocking hit at t=0 without bStartPenetrating.
        // Exclude only caps whose top separates monotonically from the entire prism.
        // Re-sweep from C so obstacles behind that first hit are still tested.
        auto SweepQuery=Query;
        if(Delta.Z>1.e-7)
        {
            const FVector Z=Q.UnrotateVector(FVector::UpVector).GetAbs();
            const double Lowest=C.Z-FVector::DotProduct(Z,H);
            auto* GM=World->GetAuthGameMode<AStudyGameMode>();
            if(GM) GM->Deck.SeparatingTops(SweepQuery,Lowest,C,H.Size());
        }
        if(LockedQA())StudyHand::Probe(World,Query);
        StudyHand::Sweep(World,Hits,C,Goal,Q,H,Shape,SweepQuery);
        for(const auto& Hit:Hits)
        {
            if(!Hit.bBlockingHit) continue;
            // An initial supporting contact permits separating translation.
            if(Hit.bStartPenetrating && FVector::DotProduct(Delta,Hit.Normal)>1.e-7 && Hit.PenetrationDepth<=.01*U) continue;
            if(!Stop || Hit.Time<Block.Time) { Block=Hit; Stop=true; }
        }
        if(Stop) Next=C+Delta*FMath::Max(0.,double(Block.Time)-.003*U/Len);
        // A horizontal extraction is possible even if lifting would crush
        // another loose piece. Sweep the full side faces along the tangent.
        if(Stop&&Block.Time<.0001&&Delta.Z>0.&&Block.Normal.Z<-.995&&
           Released.Contains(WoodUnder(Block.GetComponent()))&&Q.GetUpVector().Z>.99999)
        {
            FVector Side(Delta.X,Delta.Y,0.);
            Side=Side.GetClampedToMaxSize(45.*U);
            if(Side.SizeSquared()>.0001)
            {
                FHitResult Horizontal;
                const auto FlatShape=FCollisionShape::MakeBox(H-FVector(0.,0.,.01*U));
                const bool Obstacle=World->SweepSingleByChannel(Horizontal,C,C+Side,Q,ECC_Visibility,FlatShape,Query);
                const double Advance=Obstacle?FMath::Max(0.,Horizontal.Time-.003*U/Side.Size()):1.;
                Next=C+Side*Advance;
                if(Recording())UE_LOG(LogTemp,Display,TEXT("BaseSlide frame=%llu base=%d upper=%d distance=%.4f"),
                    GFrameCounter,LooseId,WoodUnder(Block.GetComponent()),(Next-C).Size()/U);
            }
        }


    }
    Reason=Stop?TEXT("Block"):TEXT("Clear");
    // A full relative sweep handles quick turns even with a long frame.
    double GapMM=SweepPerson(C-LastCapsule,Next-Cap,Q,H,*Capsule)/U;
    if(GapMM<.001)
    {
        Next=C;
        Reason=TEXT("Player");
    }
    else if(Far(Next-Eye,Q,H)>Reach || !Sight(Next))
    {
        Next=C;
        Reason=TEXT("Sight");
    }
    if(!Next.Equals(C,1.e-7))
    {
        // Continuous collision and distance checks above use the unscaled
        // original shape. TeleportPhysics prevents kinematic throw velocity.
        const FBox Old=B->Bounds.GetBox();
        B->SetWorldLocation(Next,false,nullptr,ETeleportType::TeleportPhysics);
        WakeNear(Old,LooseId);
    }
    FVector Actual=B->GetComponentLocation();
    const bool Clear=Reason==TEXT("Clear");
    LooseHint=Clear?((!GentleEnabled)?TEXT("移动与转身搬运"):TEXT("移动与转身搬运，低头可轻放")):
        Reason==TEXT("Player")?TEXT("太靠近自己，请慢慢转身或退开"):
        Reason==TEXT("Sight")?TEXT("视线受阻，请绕开"):TEXT("木件受阻，请退一步再绕开");
    bPinReady=false;
    HitDistanceMM=(Eye-Actual).Size()/U;
    bHandChecked=true;
    TargetId=LooseId;
    if(!(Recording() && FParse::Param(FCommandLine::Get(),TEXT("NoPreview"))))
    {
        const double Start=FPlatformTime::Seconds();
        Landing=TraceLanding(Player,B);
        TrySetDown(Player,B,Goal);
        Actual=B->GetComponentLocation();
        HitDistanceMM=(Eye-Actual).Size()/U;
        Landing.Cost=(FPlatformTime::Seconds()-Start)*1.e6;
    }
    ObserveBlock(Block,Actual,Goal,Stop && Reason==TEXT("Block") && !SetDown.Locked);
    if(StuckAtContact())LooseHint=TEXT("卡住了，右键还原后重放");
    else if(Reason==TEXT("Block"))
    {
        auto* Scene=FDormScene::Get(World);
        const auto* Hit=Scene&&Block.GetComponent()?Scene->Find(Block.GetComponent()):nullptr;
        const int OtherId=Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Block.GetComponent()));
        if(OtherId)LooseHint=FString::Printf(TEXT("木件 #%d 挡住了，请绕开或还原"),OtherId);
        else if(Hit&&FCString::Strcmp(Hit->Id,TEXT("Mat.pad"))==0)LooseHint=TEXT("桌垫边沿挡住了，请抬头或还原");
        else LooseHint=Block.Normal.Z>.7?TEXT("下方承托面受阻，请抬头抬起木件"):TEXT("前方受阻，请退一步绕开或还原");
    }
    if(Recording())
    {
        const int32 Other=Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Block.GetComponent()));
        const auto R=B->GetComponentQuat();
        UE_LOG(LogTemp,Display,TEXT("HandStep frame=%llu time=%.9f id=%d body=%u from=%s goal=%s to=%s eye=%s cap=%s dir=%s half=%s q=%.15g,%.15g,%.15g,%.15g reason=%s obstacle=%d comp=%s item=%d start=%d depth=%.10f normal=%s fraction=%.12f centerBlocked=%d gap=%.12f far=%.12f sight=%d reach=%.9f"),
            GFrameCounter,FPlatformTime::Seconds(),LooseId,B->GetUniqueID(),*V(C),*V(Goal),*V(Actual),*V(Eye),*V(Cap),*V(Forward*U),*V(H),
            R.X,R.Y,R.Z,R.W,*Reason,Other,*GetNameSafe(Block.GetComponent()),Block.Item,int(Block.bStartPenetrating),
            Block.PenetrationDepth/U,*V(Block.Normal*U),double(Block.Time),int(CenterBlocked),GapMM,Far(Actual-Eye,R,H)/U,int(Sight(Actual)),ReachMM);
    }
    LastCapsule=Cap;
}

// Explicit alignment while held. The release, settle and pin checks remain unchanged.
void FStudyBuilder::SquareHeld(AStudyCharacter& Player)
{
    if(!IsHolding()||!LiveHand()||bExitPrompt)return;
    auto* Body=Flight->Box();
    const auto At=Body->GetComponentLocation();
    auto Pose=TraceLanding(Player,Body);
    FQuat Q=Body->GetComponentQuat();
    const auto Upright=Pose.Upright;
    if(!Upright.IsNormalized()||Q.AngularDistance(Upright)>1.25||
       !ClearArc(Player,Body,At,Q,At,Upright))
    {Message(TEXT("先将木块抬到空处再摆正"));return;}
    HandRotation=Upright;
    Body->SetWorldRotation(Upright,false,nullptr,ETeleportType::TeleportPhysics);
    ForgetLanding();
    UE_LOG(LogTemp,Display,TEXT("HandSquare frame=%llu id=%d delta=%.4f"),GFrameCounter,LooseId,FMath::RadiansToDegrees(Q.AngularDistance(Upright)));
    FollowHand(Player);
}
