#include "MarchPlayer.h"
#include "SurveyView.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "StudyUnits.h"
#include "RoomUI.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace SurveyRig
{
constexpr double Unit=StudyUnits::UUPerCm/10.;
enum Part {Cabin, Body, Belt, UpperArm, UpperArmR, Sleeve, SleeveR, Glove, GloveR, Thigh, ThighR,
    Shin, ShinR, Shoe, ShoeR, Pennant, Shade};
const TCHAR* const Tags[]={TEXT("Cabin"),TEXT("Body"),TEXT("Belt"),TEXT("ArmL"),TEXT("ArmR"),
    TEXT("SleeveL"),TEXT("SleeveR"),TEXT("GloveL"),TEXT("GloveR"),TEXT("ThighL"),TEXT("ThighR"),
    TEXT("ShinL"),TEXT("ShinR"),TEXT("ShoeL"),TEXT("ShoeR"),TEXT("Pennant")};
static_assert(UE_ARRAY_COUNT(Tags)==Shade);
}

void FSurveyView::Build(AStudyCharacter& P)
{
    using namespace SurveyRig;
    if(Ready||Failed)return;
    Failed=true;
    auto* Master=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Voyager/M_Voyager.M_Voyager"));
    auto* Ground=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Voyager/M_Grounding.M_Grounding"));
    auto* Mode=P.GetWorld()->GetAuthGameMode<AStudyGameMode>();
    if(!Master||!Ground||!Mode||!Mode->ContactShape)return;
    TArray<UStaticMesh*> Models;
    for(const auto* Id:Tags)
    {
        const FString Path=FString::Printf(TEXT("/Game/Voyager/SM_%s.SM_%s"),Id,Id);
        auto* Mesh=LoadObject<UStaticMesh>(nullptr,*Path);
        if(!Mesh)return;
        Models.Add(Mesh);
    }
    Models.Add(Mode->ContactShape.Get());
    P.SurveyPaint=UMaterialInstanceDynamic::Create(Master,&P);
    P.SurveyFoot=UMaterialInstanceDynamic::Create(Ground,&P);
    if(!P.SurveyPaint||!P.SurveyFoot)return;
    for(int I=0;I<=Shade;++I)
    {
        auto* PartMesh=NewObject<UStaticMeshComponent>(&P);
        PartMesh->SetMobility(EComponentMobility::Movable);
        PartMesh->SetCanEverAffectNavigation(false);
        PartMesh->SetGenerateOverlapEvents(false);
        PartMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        PartMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
        PartMesh->SetVisibility(false);
        PartMesh->SetCastShadow(I!=Shade&&!P.bHarbor);
        PartMesh->SetStaticMesh(Models[I]);
        PartMesh->SetMaterial(0,I==Shade?P.SurveyFoot.Get():P.SurveyPaint.Get());
        PartMesh->SetupAttachment(P.GetRootComponent());
        PartMesh->SetAbsolute(true,true,true);
        PartMesh->RegisterComponent();
        P.SurveyParts.Add(PartMesh);
    }
    if(!FParse::Param(FCommandLine::Get(),TEXT("Voyager")))
    {
        March=MakeShared<FMarchPlayer>();
        UMaterialInstanceDynamic* Look04=nullptr;
        if(March->Start(P,Look04))P.SurveyPaint=Look04;
        else
        {
            UE_LOG(LogTemp,Error,TEXT("MarchPlayer runtime data or material unavailable, using Voyager"));
            March.Reset();
        }
    }
    Ready=true;
    Failed=false;
    UE_LOG(LogTemp,Display,TEXT("SurveyModel assembled=%d collision=none shadow=%d harbor=%d"),
        P.SurveyParts.Num()-1,int(!P.bHarbor),int(P.bHarbor));
}

void FSurveyView::AdvanceGesture(float Dt,bool Interrupt,bool Trace)
{
    if(!Gesture)return;
    GestureTime+=Dt;
    Releasing|=Interrupt;
    if(Releasing)GestureWeight=FMath::Max(0.,GestureWeight-6.*Dt);
    if(GestureWeight<=0.||GestureTime>=(Gesture==1?2.60:2.20))
    {
        UE_LOG(LogTemp,Display,TEXT("FilmGesture event=end kind=%d seconds=%.4f cancel=%d frame=%llu"),
            Gesture,GestureTime,int(Releasing),GFrameCounter);
        Gesture=0;GestureTime=GestureWeight=0.;Releasing=false;
    }
    else if(Trace&&Dt>0.f)UE_LOG(LogTemp,Display,TEXT("FilmGesture event=pose kind=%d seconds=%.4f weight=%.4f frame=%llu"),
        Gesture,GestureTime,GestureWeight,GFrameCounter);
}

void FSurveyView::Pose(AStudyCharacter& P,float Dt,bool Show,bool Trace)
{
    using namespace SurveyRig;
    if(!Ready)return;
    const bool Changed=Visible!=Show;
    if(Changed)
    {
        if(March)
        {
            March->Show(Show);
            for(const auto& Item:P.SurveyParts)Item->SetVisibility(false);
        }
        else for(const auto& Item:P.SurveyParts)Item->SetVisibility(Show);
        Visible=Show;
    }
    if(!Show){Gesture=0;GestureTime=GestureWeight=0.;Releasing=false;return;}

    const FVector Z=FVector::UpVector;
    auto* Motor=P.GetCharacterMovement();
    const bool Title=!P.UI->InWorld;
    const double Scale=Title?1.:P.GetBodyScale();
    const double U=Unit*Scale;
    const bool OnGround=Title||Motor->IsMovingOnGround();
    // Stage the same cosmetic model in the menu's real aisle, without moving
    // the player, registering any extra objects or loading a world save.
    const FVector Feet=Title?FVector(485.,115.,.55)*Unit:
        P.GetActorLocation()-Z*P.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FRotator Look=Title?FRotator(-5.,-169.,0.):P.GetControlRotation().GetNormalized();
    const FVector Velocity=Title?FVector::ZeroVector:Motor->Velocity;
    const double Pace=Velocity.Size2D()/U;
    const double Speed01=FMath::Clamp(Pace/3120.,0.,1.);
    const bool UseTool=P.UI->Display.Busy()||P.UI->Equipped()||P.Builder.bMeasuring||P.Builder.bSelecting||P.Builder.IsLoose()
        ||P.Builder.ScenePick||P.UI->InspectId;
    AdvanceGesture(Dt,Title||!OnGround||UseTool||Pace>60.,Trace);
    const bool First=!PoseReady||(LastFoot-Feet).Size()>FMath::Max(Scale,LastRatio)*Unit*3200.;
    if(First)
    {
        LastYaw=FaceYaw=Title?-142.:Look.Yaw;
        Speed=Speed01;Grounded=OnGround;
        Air=OnGround?0.:1.;Landing=0.;Phase=0.;Lean=0.;
        PoseReady=true;
    }
    auto Ease=[&](double Rate){return 1.-FMath::Exp(-Rate*double(Dt));};
    Time+=Dt;
    // The mesh faces actual motion. Idle orbits leave the feet still. Tool work
    // uses the view direction, so a sidestep does not turn a held plank around.
    if(UseTool||Pace>95.)
    {
        const double Goal=UseTool?Look.Yaw:Velocity.Rotation().Yaw;
        FaceYaw=FRotator::NormalizeAxis(FaceYaw+FMath::FindDeltaAngleDegrees(FaceYaw,Goal)*Ease(UseTool?16.:13.));
    }
    const FQuat Facing=FRotator(0.,FaceYaw,0.).Quaternion();
    const FVector LocalTravel=Facing.UnrotateVector(Velocity.GetSafeNormal2D());
    const double BodySpin=FMath::FindDeltaAngleDegrees(LastYaw,FaceYaw);
    LastYaw=FaceYaw;
    Lean=FMath::Lerp(Lean,FMath::Clamp(BodySpin,-7.,7.)*Speed01,Ease(9.));
    Speed=FMath::Lerp(Speed,Speed01,Ease(Speed01>Speed?20.:14.));
    if(!Grounded&&OnGround)Landing=FMath::Clamp(-LastZ/2800.,.24,1.);
    Landing*=FMath::Exp(-12.*Dt);
    Grounded=OnGround;
    LastZ=Velocity.Z/(Unit*FMath::Sqrt(Scale));
    Air=FMath::Lerp(Air,OnGround?0.:1.,Ease(OnGround?32.:19.));
    const double Rise=FMath::Clamp(LastZ/2400.,-1.,1.);
    const double Travel=First?0.:FVector::Dist2D(LastFoot,Feet)/U;
    if(OnGround&&Pace>30.)
        Phase=FMath::Fmod(Phase+FMath::Min(.23,Travel/(March?FMarchPlayer::Cycle(FMarchPlayer::SideAmount(LocalTravel,UseTool)):1240.)),1.);
    LastRatio=Scale;
    LastFoot=Feet;
    const double Walk=Speed*(1.-Air);
    const double Swing=FMath::Cos(2.*PI*Phase);
    const double Bob=FMath::Cos(4.*PI*Phase);
    const double Breath=FMath::Sin(Time*2.57)*(1.-Speed)*(1.-Air);
    const double HipZ=742.-Walk*(37.+17.*Bob)-66.*Landing+Air*14.;
    const FVector Pelvis(0.,16.*Walk*FMath::Sin(2.*PI*Phase),HipZ);
    const FQuat CoatPose=FRotator(-5.*Speed-9.*Landing-4.*Air+1.2*Breath,
        6.5*Swing*Walk,-Lean-2.5*Walk*Swing).Quaternion();

    // Pin the sole to the actual supporting face instead of the capsule's
    // 2.15 UU hover gap. This matters on the miniature keyboard.
    FCollisionQueryParams Q(SCENE_QUERY_STAT(SurveyFeet),false,&P);
    auto FloorAt=[&](FVector At,double Above,double Below,FHitResult& Hit)
    {
        return P.GetWorld()->LineTraceSingleByChannel(Hit,At+Z*Above,At-Z*Below,ECC_Pawn,Q)
            && !Hit.bStartPenetrating&&Hit.ImpactNormal.Z>.92;
    };
    FHitResult Base;
    const bool Surface=FloorAt(Feet,180.*U,2100.*U,Base);
    Sole=Feet;
    if(OnGround&&Surface&&FMath::Abs(Base.ImpactPoint.Z-Feet.Z)<150.*U)
        Sole.Z=Base.ImpactPoint.Z;
    OnKey=false;
    if(March && OnGround && !Title)
    {
        // KeyDeck owns the switch. Its spring can move a full 1.4 mm in one frame,
        // farther than the ordinary micro floor tolerance. Resolve the visible sole
        // from the post-travel cap without sending a second contact into gameplay.
        const auto* Mode=P.GetWorld()->GetAuthGameMode<AStudyGameMode>();
        const auto* Touch=Motor->CurrentFloor.HitResult.GetComponent();
        // At a bevel the capsule may be standing on a face outside the vertical
        // projection of its centre. Preserve that CMC floor for the supporting boot.
        const FHitResult& Floor=Motor->CurrentFloor.HitResult;
        if(Motor->CurrentFloor.IsWalkableFloor() && Floor.ImpactNormal.Z>.94 && !Floor.bStartPenetrating
           && FMath::Abs(Floor.ImpactPoint.Z-Feet.Z)<U*145. && (!Surface || FMath::Abs(Sole.Z-Feet.Z)<.0002*U))
            Sole.Z=Floor.ImpactPoint.Z;
        if(Mode && !Mode->Deck.Under.IsEmpty() && Touch)
        {
            const FBox Box=Touch->Bounds.GetBox();
            if(FMath::Abs(Box.Max.Z-Feet.Z)<150.*U+1.85*Unit)
            {
                Sole.Z=Box.Max.Z;
                OnKey=true;
                KeySurface=Box;
            }
        }
    }
    auto Place=[&](int I,FVector Point,FQuat Angle,double Stretch=1.)
    {
        auto* Mesh=P.SurveyParts[I].Get();
        const FTransform T(Facing*Angle,Sole+Facing.RotateVector(Point*U),FVector(U,U,U*Stretch));
        Mesh->SetWorldTransform(T,false,nullptr,(First||Changed)?ETeleportType::TeleportPhysics:ETeleportType::None);
    };
    auto Span=[&](int I,FVector A,FVector B,double Size)
    {
        const auto Axis=B-A;
        Place(I,A,FQuat::FindBetweenNormals(-Z,Axis.GetSafeNormal()),Axis.Size()/Size);
    };
    if(!March)
    {
    Place(Belt,Pelvis,FRotator(0.,-6.*Walk*Swing,0.).Quaternion());
    Place(Body,Pelvis+Z*(3.5*Breath),CoatPose);
    const double Delta=FMath::FindDeltaAngleDegrees(FaceYaw,Look.Yaw);
    const double Turn=FMath::Clamp(Delta,-51.,51.)*(1.-FMath::SmoothStep(92.,177.,FMath::Abs(Delta)));
    const auto Hat=FRotator(FMath::Clamp(Look.Pitch*.31,-17.,14.)+.8*Breath-3.*Landing,
        Turn,Lean*.33).Quaternion();
    Place(Cabin,Pelvis+CoatPose.RotateVector(FVector(0,0,752.+4.*Breath)),Hat);
    Place(Pennant,Pelvis+CoatPose.RotateVector(FVector(-103,-145,505.+3.5*Breath)),
        CoatPose*FRotator(-4.*Breath-26.*Speed-7.*Air+Swing*4.,2.*Breath,3.*Breath).Quaternion());
    for(int J=0;J<2;++J)
    {
        const double S=J?1.:-1.;
        const double T=FMath::Fmod(Phase+J*.5,1.);
        const double Flight=FMath::Clamp((T-.43)/.57,0.,1.);
        const double Arc=FMath::Sin(PI*Flight);
        const double Stroke=T<.43?1.-2.*T/.43:-FMath::Cos(PI*Flight);
        const FVector Hip=Pelvis+FVector(0.,104.*S,0.);
        const FVector Step=LocalTravel*(Walk*Stroke*264.);
        FVector Ankle=FVector(-25.,106.*S,132.)+FVector(Step.X,.62*Step.Y,0.);
        Ankle.Z+=116.*Walk*Arc;
        Ankle.X+=Air*(S*141.+42.);
        Ankle.Z+=Air*(80.+S*40.+37.*Rise);
        FHitResult Contact;
        if(OnGround&&FloorAt(Sole+Facing.RotateVector(FVector(Ankle.X,Ankle.Y,0.))*U,155.*U,110.*U,Contact))
            Ankle.Z+=FMath::Clamp((Contact.ImpactPoint.Z-Sole.Z)/U,-85.,115.);
        const double Toe=Walk*Arc*(Flight<.55?-19.:7.)+Air*(S*12.-9.);
        Ankle.Z+=FMath::Abs(Toe)*1.5;

        // Two-link leg with a forward knee pole. A small stretch covers changes
        // of support on an edge without moving the actual gameplay collider.
        const FVector Axis=Ankle-Hip;
        const double Half=Axis.Size()*.5;
        const FVector Pole=FVector::VectorPlaneProject(FVector::ForwardVector,Axis.GetSafeNormal()).GetSafeNormal();
        const double Bend=FMath::Sqrt(FMath::Max(18.*18.,318.*318.-Half*Half));
        const FVector Knee=(Hip+Ankle)*.5+Pole*Bend;
        Span(Thigh+J,Hip,Knee,318.);
        Span(Shin+J,Knee,Ankle,318.);
        Place(Shoe+J,Ankle,FRotator(Toe,S*5.,0.).Quaternion());

        const FVector ShoulderPos=Pelvis+CoatPose.RotateVector(FVector(1.,220.*S,439.+3.5*Breath));
        double Pitch=-6.+S*Swing*Walk*32.+Air*(S*27.-14.);
        double Flex=14.+23.*Walk+25.*Air;
        double Spread=6.+Breath*1.3+28.*Air;
        if(P.Builder.IsHolding())
        {
            Pitch=42.+Look.Pitch*.4;Flex=60.;Spread=5.;
        }
        else if(UseTool&&J==1)
        {
            Pitch=19.+Look.Pitch*.13;Flex=38.;Spread=6.;
        }
        const FQuat Upper=FRotator(Pitch,0.,-S*Spread).Quaternion();
        const FQuat Lower=FRotator(Pitch+Flex,-S*12.,S*3.).Quaternion();
        const FVector Elbow=ShoulderPos+Upper.RotateVector(FVector(0,0,-241));
        const FVector Wrist=Elbow+Lower.RotateVector(FVector(0,0,-214));
        Place(UpperArm+J,ShoulderPos,Upper);
        Place(Sleeve+J,Elbow,Lower);
        Place(Glove+J,Wrist,Lower);
    }
    }
    else
    {
        const double Delta=FMath::FindDeltaAngleDegrees(FaceYaw,Look.Yaw);
        const double Turn=FMath::Clamp(Delta,-51.,51.)*(1.-FMath::SmoothStep(92.,177.,FMath::Abs(Delta)));
        March->Apply(P,*this,Facing,U,LocalTravel,Rise,Turn,UseTool,Title,Trace);
    }
    // Only draw a grounding wash on one actual horizontal surface. Never bridge
    // a gap, paint the neighbouring key, or use the mark as standable geometry.
    auto* Mark=P.SurveyParts[Shade].Get();
    bool CanShade=Surface&&Base.ImpactNormal.Z>.999;
    const double Gap=Surface?FMath::Max(0.,(Feet.Z-Base.ImpactPoint.Z)/U):3000.;
    double Radius=354.*U;
    if(CanShade)
    {
        auto Fits=[&](double R)
        {
            for(const FVector& Direction:{FVector::ForwardVector,FVector::BackwardVector,FVector::RightVector,FVector::LeftVector})
            {
                FHitResult Rim;
                if(!FloorAt(Base.ImpactPoint+Direction*R,22.*U,22.*U,Rim)
                    ||Rim.GetComponent()!=Base.GetComponent()||FMath::Abs(Rim.ImpactPoint.Z-Base.ImpactPoint.Z)>2.*U)
                    return false;
            }
            return true;
        };
        if(!Fits(Radius))Radius*=.46;
        CanShade=Gap<1650.&&(Radius>350.*U||Fits(Radius));
    }
    Mark->SetVisibility(CanShade);
    if(CanShade)
    {
        const FVector Center=Base.ImpactPoint+Z*FMath::Max(.08,.75*U);
        Mark->SetWorldTransform(FTransform(FQuat::Identity,Center,FVector(Radius*.02,Radius*.02,1.)));
        P.SurveyFoot->SetScalarParameterValue(TEXT("Strength"),float(.47*(1.-FMath::SmoothStep(0.,1650.,Gap))));
    }
    static const FLinearColor DormColors[]={
        {.88f,.92f,1.f}, {.82f,.71f,.65f}, {1.06f,1.f,.93f},
        {.83f,.44f,.29f}, {.45f,.54f,.65f}, {.16f,.20f,.28f}
    };
    const int32 LookIndex=FMath::Clamp(P.PreviewLight>=0?P.PreviewLight:P.Builder.DormLight,0,5);
    const auto Tint=P.bHarbor?(P.Night?FLinearColor(.41f,.37f,.42f):FLinearColor(1.1f,.83f,.61f)):DormColors[LookIndex];
    P.SurveyPaint->SetVectorParameterValue(TEXT("RoomSky"),Tint);
    if(Trace&&(GFrameCounter%12==0||Changed))
        UE_LOG(LogTemp,Display,TEXT("SurveyPose frame=%llu scale=%.8f grounded=%d speed=%.5f air=%.5f landing=%.5f yaw=%.3f cycle=%.4f floorGap=%.6f contact=%d"),
            GFrameCounter,Scale,int(OnGround),Pace,Air,Landing,FaceYaw,Phase,(Feet.Z-Sole.Z)/Unit,int(CanShade));
}
