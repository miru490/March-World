#include "StudyBuilder.h"
#include "StudyCharacter.h"
#include "StudyUnits.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/HUD.h"

namespace StudyRuler
{
    constexpr double Unit = StudyUnits::UUPerCm / 10.;
    FString Triplet(const FVector& P)
    {
        return FString::Printf(TEXT("%.12f,%.12f,%.12f"),P.X,P.Y,P.Z);
    }

    // The identity of an instance matters even when all the shelves share a mesh.
    bool ShapeState(UPrimitiveComponent* Component,int32 Item,FTransform& Pose,FVector& Extent)
    {
        if (!IsValid(Component) || !Component->IsRegistered() || !Component->IsQueryCollisionEnabled() ||
            Component->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block) return false;
        if (const auto* Batch=Cast<UInstancedStaticMeshComponent>(Component))
            return Item>=0 && Batch->GetInstanceTransform(Item,Pose,true);
        Pose=Component->GetComponentTransform();
        if (const auto* Box=Cast<UBoxComponent>(Component)) Extent=Box->GetScaledBoxExtent();
        return true;
    }

    const TCHAR* Side(const FVector& Normal)
    {
        if (FMath::Abs(Normal.X)>.999999) return Normal.X<0 ? TEXT("-X") : TEXT("+X");
        if (FMath::Abs(Normal.Y)>.999999) return Normal.Y<0 ? TEXT("-Y") : TEXT("+Y");
        if (FMath::Abs(Normal.Z)>.999999) return Normal.Z<0 ? TEXT("-Z") : TEXT("+Z");
        return Normal.IsNearlyZero() ? TEXT("None") : TEXT("Slope");
    }

    FString GapText(const FVector& D)
    {
        // Avoid a misleading display of -0.000 for a shared plane.
        auto Value=[](double V){return FMath::Abs(V)<.0005 ? 0. : V;};
        return FString::Printf(TEXT("X %+.3f    Y %+.3f    Z %+.3f  mm"),Value(D.X),Value(D.Y),Value(D.Z));
    }
}

void FStudyBuilder::RulerLog(const TCHAR* Action,const FString& Code,double Scale) const
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))) return;
    using StudyRuler::Triplet;
    constexpr double U=StudyRuler::Unit;
    const FVector A=RulerA.Point/U, B=RulerB.Point/U;
    const FVector Delta=RulerCount==2 ? B-A : FVector::ZeroVector;
    UE_LOG(LogTemp,Display,TEXT("MeasureEvent frame=%llu action=%s result=%s count=%d scale=%.12f uuPerMM=%.9f eye=%s dir=%s hit=%s normal=%s face=%s component=%s item=%d id=%d distance=%.12f near=%.12f reach=%.12f a=%s b=%s delta=%s length=%.12f stock=%lld seq=%lld next=%d pieces=%d"),
        GFrameCounter,Action,*Code,RulerCount,Scale,U,*Triplet(Eye/U),*Triplet(Forward),*Triplet(RulerAim.Point/U),
        *Triplet(RulerAim.Normal),StudyRuler::Side(RulerAim.Normal),*GetNameSafe(RulerAim.Shape.Get()),RulerAim.Item,
        RulerAim.Timber,HitDistanceMM,Near/U,ReachMM,*Triplet(A),*Triplet(B),*Triplet(Delta),Delta.Size(),
        BalanceMM3,Sequence,NextId,Count);
}

void FStudyBuilder::ClearMeasure()
{
    bMeasuring=false;
    RulerA=RulerB=RulerAim=FRulerEnd{};
    RulerCount=0;
    RulerScale=0.;
    MeasureReadout.Reset();
    MeasureDetail.Reset();
}

bool FStudyBuilder::MeasureKey(AStudyCharacter& Player,FKey Key)
{
    const double Scale=Player.GetBodyScale();
    if (!bMeasuring)
    {
        if (Key!=EKeys::F3) return false;
        if (!bActive || IsLoose() || bMoving || PlanSlot || bExitPrompt || Prompt!=EPrompt::Idle)
        {
            Message(!bActive ? TEXT("请先进入房间") : TEXT("先结束当前操作，再按 F3 测量"));
            RulerLog(TEXT("Reject"),TEXT("Busy"),Scale);
            return true;
        }
        ClearMeasure();
        bMeasuring=true;
        Notice.Reset();
        DropEdges();
        UpdateMeasure(Player);
        RulerLog(TEXT("Open"),TEXT("OK"),Scale);
        return true;
    }
    if (Key==EKeys::Escape || Key==EKeys::F3 || (Key==EKeys::RightMouseButton && !RulerCount))
    {
        RulerLog(TEXT("Exit"),TEXT("OK"),Scale);
        ClearMeasure();
        Update(Player,0.f);
        return true;
    }
    if (Key==EKeys::RightMouseButton)
    {
        RulerA=RulerB=FRulerEnd{};
        RulerCount=0;
        UpdateMeasure(Player);
        RulerLog(TEXT("Clear"),TEXT("OK"),Scale);
        return true;
    }
    if (Key==EKeys::V && Player.GetController())
    {
        const double Pitch=FMath::Lerp(-38.,-56.,FMath::Clamp((Scale-.008)/.12,0.,1.));
        Player.GetController()->SetControlRotation(FRotator(Pitch,Player.GetControlRotation().Yaw,0.));
        return true;
    }
    if (Key!=EKeys::LeftMouseButton) return true;

    // Sample at the input edge. Never use the last preview or snap to another surface.
    UpdateMeasure(Player);
    if (Reason!=TEXT("Ready"))
    {
        RulerLog(TEXT("Reject"),Reason,Scale);
        return true;
    }
    if (RulerCount==1)
    {
        RulerB=RulerAim;
        RulerCount=2;
        RulerLog(TEXT("B"),TEXT("OK"),Scale);
    }
    else
    {
        RulerA=RulerAim;
        RulerB=FRulerEnd{};
        RulerCount=1;
        RulerLog(TEXT("A"),TEXT("OK"),Scale);
    }
    UpdateMeasure(Player);
    return true;
}

void FStudyBuilder::UpdateMeasure(AStudyCharacter& Player)
{
    if (!bMeasuring) return;
    constexpr double U=StudyRuler::Unit;
    const double Scale=Player.GetBodyScale();
    Eye=Player.GetPawnViewLocation();
    Forward=Player.GetControlRotation().Vector();
    Near=20.*Scale*U;
    ReachMM=3500.*Scale;

    // The ruler cannot lend an aim, selection anchor or placement permission to an edit.
    bCanPlace=bCanRecycle=bFoundation=false;
    Preview=FBox(ForceInit);
    TargetId=0;
    Face=-1;
    FaceSign=0;
    Target.Reset();
    LooseHint.Reset();
    AnchorPoint=HitPoint=FVector::ZeroVector;
    AnchorDistanceMM=HitDistanceMM=-1.;
    RulerAim=FRulerEnd{};
    Reason=TEXT("NoSurface");
    Status=TEXT("请瞄准近处表面");
    FHitResult Hit;
    FCollisionQueryParams Ray(SCENE_QUERY_STAT(RulerSight),false,&Player);
    if (Player.GetWorld()->LineTraceSingleByChannel(Hit,Eye,Eye+Forward*(14000.*U),ECC_Visibility,Ray))
    {
        RulerAim.Shape=Hit.GetComponent();
        RulerAim.Item=Hit.Item;
        RulerAim.Point=HitPoint=Hit.ImpactPoint;
        RulerAim.Normal=Hit.ImpactNormal;
        RulerAim.Timber=Ids.FindRef(RulerAim.Shape);
        HitDistanceMM=FVector::Dist(Eye,HitPoint)/U;
        if (Hit.bStartPenetrating || FVector::DotProduct(HitPoint-Eye,Forward)<Near ||
            !StudyRuler::ShapeState(Hit.GetComponent(),Hit.Item,RulerAim.Pose,RulerAim.Extent))
        {
            Reason=TEXT("Occluded");
            Status=TEXT("视线受阻，请稍后退");
        }
        else if (HitDistanceMM>ReachMM)
        {
            Reason=TEXT("OutOfReach");
            Status=FString::Printf(TEXT("太远，请走近至 %.2f mm 内"),ReachMM);
        }
        else
        {
            Reason=TEXT("Ready");
            const FString Name=RulerAim.Timber ? FString::Printf(TEXT("木件 #%d"),RulerAim.Timber) : (Player.bHarbor?TEXT("书房"):TEXT("寝室"));
            Status=Name+TEXT("  ")+(Hit.ImpactNormal.GetAbsMax()>.999999 ? StudyRuler::Side(Hit.ImpactNormal) : TEXT("斜面"));
        }
    }
    auto Valid=[this](const FRulerEnd& End)
    {
        FTransform Pose=FTransform::Identity;
        FVector Extent=FVector::ZeroVector;
        return StudyRuler::ShapeState(End.Shape.Get(),End.Item,Pose,Extent) &&
            Ids.FindRef(End.Shape)==End.Timber && End.Pose.Equals(Pose,1.e-7) && End.Extent.Equals(Extent,1.e-7);
    };
    if ((RulerCount>=1 && !Valid(RulerA)) || (RulerCount==2 && !Valid(RulerB)))
    {
        RulerLog(TEXT("Invalid"),TEXT("Gone"),Scale);
        RulerA=RulerB=FRulerEnd{};
        RulerCount=0;
        Message(TEXT("表面已变化，请重新取点"));
    }
    if (RulerCount==2 && Scale!=RulerScale &&
        (FMath::IsNearlyEqual(Scale,.008,1.e-7) || FMath::IsNearlyEqual(Scale,.1,1.e-7) || FMath::IsNearlyEqual(Scale,1.,1.e-7)))
        RulerLog(TEXT("Scale"),TEXT("OK"),Scale);
    RulerScale=Scale;

    if (RulerCount==2 || (RulerCount==1 && Reason==TEXT("Ready")))
    {
        const bool Locked=RulerCount==2;
        const FVector D=((Locked ? RulerB : RulerAim).Point-RulerA.Point)/U;
        const double Span=D.Size();
        MeasureReadout=FString::Printf(TEXT("%s    %.3f mm"),Locked?TEXT("A → B"):TEXT("预量"),Span);
        if (Span>=1000.) MeasureReadout+=FString::Printf(TEXT("  (%.3f m)"),Span/1000.);
        if (!Locked || Reason!=TEXT("Ready")) MeasureReadout+=TEXT("    ")+Status;
        MeasureDetail=StudyRuler::GapText(D);
    }
    else
    {
        MeasureReadout=(RulerCount ? TEXT("取 B 点    ") : TEXT("取 A 点    "))+Status;
        if (RulerCount) MeasureDetail=TEXT("A   ")+StudyRuler::GapText(RulerA.Point/U);
        else MeasureDetail=Reason==TEXT("Ready") ? StudyRuler::GapText(HitPoint/U) : TEXT("V  看向脚前");
    }
}

void FStudyBuilder::DrawMeasure(AHUD& HUD,UCanvas* Surface) const
{
    if (!bMeasuring || !Surface || !RulerCount) return;
    UWorld* World=HUD.GetWorld();
    if (!World) return;
    const float S=FMath::Max(.8f,FMath::Min(Surface->ClipX/1280.f,Surface->ClipY/720.f));
    constexpr double U=StudyRuler::Unit;
    const bool Locked=RulerCount==2;
    const FLinearColor Gold(1.f,.72f,.08f),Blue(.08f,.94f,1.f),Ink(.012f,.035f,.04f);
    const FCollisionQueryParams Ray(SCENE_QUERY_STAT(RulerHandle),false,HUD.GetOwningPawn());
    auto Visible=[&](const FVector& P)
    {
        const FVector End=P+(Eye-P).GetSafeNormal()*(.002*U);
        return !World->LineTraceTestByChannel(Eye,End,ECC_Visibility,Ray);
    };
    const FVector& Tip=(Locked ? RulerB : RulerAim).Point;
    const bool ShowSpan=Locked || Reason==TEXT("Ready");

    // A coplanar world line can sink into the floor finish. Project the measured
    // segment and check the visible portions against the same collision channel
    // used to pick A and B. Clipping only affects rendering, never either point.
    auto Segment=[&]()
    {
        FVector P=RulerA.Point, Q=Tip;
        double Z0=FVector::DotProduct(P-Eye,Forward), Z1=FVector::DotProduct(Q-Eye,Forward);
        if (Z0<=Near && Z1<=Near) return;
        if (Z0<Near)
        {
            P=FMath::Lerp(P,Q,(Near-Z0)/(Z1-Z0));
            Z0=Near;
        }
        else if (Z1<Near)
        {
            Q=FMath::Lerp(Q,P,(Near-Z1)/(Z0-Z1));
            Z1=Near;
        }
        const FVector Left=HUD.Project(P), Right=HUD.Project(Q);
        const FVector2D Base(Left.X,Left.Y), Delta(Right.X-Left.X,Right.Y-Left.Y);
        double Lo=0., Hi=1.;
        auto Clip=[&](double X,double D,double Limit)
        {
            if (FMath::Abs(D)<1.e-9) return X>=0. && X<=Limit;
            const double T0=-X/D, T1=(Limit-X)/D;
            Lo=FMath::Max(Lo,FMath::Min(T0,T1));
            Hi=FMath::Min(Hi,FMath::Max(T0,T1));
            return Hi>Lo;
        };
        if (!Clip(Base.X,Delta.X,Surface->ClipX) || !Clip(Base.Y,Delta.Y,Surface->ClipY)) return;
        const double Pixels=(Hi-Lo)*Delta.Size();
        if (Pixels<2.) return;
        const int32 Steps=FMath::Clamp(FMath::CeilToInt(Pixels/(10.*S)),1,96);
        auto At=[&](double T)
        {
            // Equal screen intervals are not equal world intervals.
            const double Alpha=T*Z0/((1.-T)*Z1+T*Z0);
            return Visible(FMath::Lerp(P,Q,Alpha));
        };
        auto Stroke=[&](double From,double To)
        {
            const FVector2D M=Base+Delta*From, N=Base+Delta*To;
            HUD.DrawLine(M.X,M.Y,N.X,N.Y,Ink,4.5f*S);
            HUD.DrawLine(M.X,M.Y,N.X,N.Y,Locked ? Blue : Gold,2.f*S);
        };
        double Start=-1., T=Lo;
        bool WasClear=At(Lo);
        for (int32 I=1;I<=Steps;++I)
        {
            const double Next=FMath::Lerp(Lo,Hi,double(I)/Steps);
            const bool Clear=At(Next);
            if (WasClear && Clear && At((T+Next)*.5))
            {
                if (Start<0.) Start=T;
            }
            else if (Start>=0.)
            {
                Stroke(Start,T);
                Start=-1.;
            }
            WasClear=Clear;
            T=Next;
        }
        if (Start>=0.) Stroke(Start,Hi);
    };
    if (ShowSpan) Segment();

    auto Mark=[&](const FVector& P,bool First)
    {
        if (FVector::DotProduct(P-Eye,Forward)<=Near) return;
        const FVector C=HUD.Project(P);
        if (C.X<0. || C.Y<0. || C.X>Surface->ClipX || C.Y>Surface->ClipY || !Visible(P)) return;
        const double R=(First ? 7. : 9.)*S;
        const FLinearColor& Tint=First ? Gold : Blue;
        for (int32 Pass=0; Pass<2; ++Pass)
            for (int32 J:{-1,1}) for (int32 K:{-1,1})
            {
                const double X=C.X+J*R, Y=First ? C.Y : C.Y+K*R;
                const double X2=First ? C.X : J==K ? C.X-J*R : X;
                const double Y2=First ? C.Y+K*R : J==K ? Y : C.Y-K*R;
                HUD.DrawLine(X,Y,X2,Y2,Pass ? Tint : Ink,(Pass ? 2.f : 5.f)*S);
            }
        // Offset the labels to opposite sides even for coincident endpoints.
        const double X=C.X+(First ? -33. : 15.)*S, Y=C.Y-9.*S;
        if (X>=0. && Y>=0. && X+18.*S<Surface->ClipX && Y+18.*S<Surface->ClipY)
        {
            HUD.DrawRect(Ink,X,Y,18.*S,18.*S);
            const FString Label=First ? TEXT("A") : TEXT("B");
            float W=0.f, H=0.f;
            HUD.GetTextSize(Label,W,H);
            const float FontScale=14.f*S/FMath::Max(1.f,FMath::Max(W,H));
            HUD.DrawText(Label,Tint,X+9.*S-.5*W*FontScale,Y+9.*S-.5*H*FontScale,nullptr,FontScale);
        }
    };
    Mark(RulerA.Point,true);
    if (ShowSpan) Mark(Tip,false);
}
