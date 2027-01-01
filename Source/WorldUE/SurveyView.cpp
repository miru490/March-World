#include "SurveyView.h"
#include "MarchPlayer.h"
#include "StudyCharacter.h"
#include "StudyUnits.h"
#include "StudyGameMode.h"
#include "RoomStudio.h"
#include "Engine/GameViewportClient.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "StaticMeshResources.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "Camera/CameraTypes.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace Survey
{
constexpr double MM=StudyUnits::UUPerCm/10.;
constexpr double ZoomStep=1.19;

bool Working(const AStudyCharacter& P)
{
    const auto& B=P.Builder;
    return P.UI->Display.Busy()||P.UI->Power.Wiring()||P.UI->Equipped()||P.UI->InspectId||B.ScenePick||B.bSelecting||B.bMeasuring||B.IsLoose();
}
bool AimCue(const AStudyCharacter& P)
{
    return Working(P)||P.Builder.SceneAim||P.Builder.AimId()||!P.TransitPrompt.IsEmpty();
}
// Cosmetics must never block a gameplay query. Only examine triangles in
// components whose oriented bounds overlap the throw from lens to contact.
bool Covers(const UStaticMeshComponent& Piece,const FVector& Origin,const FVector& Point,bool WasHidden)
{
    const UStaticMesh* Shape=Piece.GetStaticMesh();
    if(!Shape)return false;
    const auto& Transform=Piece.GetComponentTransform();
    const FBox Box=Shape->GetBoundingBox();
    FVector From=Transform.InverseTransformPosition(Origin);
    FVector To=Transform.InverseTransformPosition(Point);
    // Slight hysteresis around the silhouette prevents outline chatter.
    const double Factor=WasHidden?.96:.992;
    const FVector C=Box.GetCenter();
    From=C+(From-C)*Factor;To=C+(To-C)*Factor;
    if(!FMath::LineBoxIntersection(Box,From,To,To-From))return false;
    const auto* Data=Shape->GetRenderData();
    if(!Shape->bAllowCPUAccess||!Data||Data->LODResources.Num()!=1)return false;
    const auto& Model=Data->LODResources[0];
    const auto& Position=Model.VertexBuffers.PositionVertexBuffer;
    if(!Position.GetAllowCPUAccess()||!Model.IndexBuffer.GetAllowCPUAccess())return false;
    const FIndexArrayView Tri=Model.IndexBuffer.GetArrayView();
    FVector Contact,Normal;
    for(int32 I=0;I+2<Tri.Num();I+=3)
    {
        const FVector A(Position.VertexPosition(Tri[I]));
        const FVector B(Position.VertexPosition(Tri[I+1]));
        const FVector D(Position.VertexPosition(Tri[I+2]));
        if(FMath::SegmentTriangleIntersection(From,To,A,B,D,Contact,Normal))return true;
    }
    return false;
}
double WidthFactor(AStudyCharacter& P,float HorizontalFOV)
{
    FVector2D Size(16,9);
    if(auto* Viewport=P.GetWorld()->GetGameViewport())Viewport->GetViewportSize(Size);
    const double Ratio=Size.Y>0?FMath::Clamp(Size.X/Size.Y,1.,3.):16./9.;
    const double TanHalf=FMath::Tan(FMath::DegreesToRadians(HorizontalFOV*.5));
    return FMath::Clamp((Ratio/(16./9.))*(.932515/TanHalf),.77,1.72);
}
}

void FSurveyView::Reset()
{
    Gesture=0;GestureTime=GestureWeight=0.;Releasing=false;
    Arm=-1;LockHeightMM=LockMM=DistanceMM=0;Lane=1.;
    CloseSteps=0;Framing=0.;
    PoseReady=false;
    Compressed=Corner=Obscured=false;
    HintUntil=0;Status.Reset();
}

bool FSurveyView::Control(AStudyCharacter& P,const FString& Name)
{
    if(Name==TEXT("Wave")||Name==TEXT("Bow")||Name==TEXT("Portrait"))
    {
        auto& UI=*P.UI;
        if(!March||!UI.Opt.Third||!Active||!Visible||Corner||
           !P.GetCharacterMovement()->IsMovingOnGround()||P.GetVelocity().Size2D()>P.GetBodyScale()*Survey::MM*60.)
        {
            Status=!UI.Opt.Third?TEXT("请切到第三人称"):TEXT("请站稳并远离墙面");
            HintUntil=FPlatformTime::Seconds()+2.;
            return true;
        }
        if(Name==TEXT("Portrait"))
        {
            if(auto* PC=UI.Controller())
            {
                const bool Rear=FMath::Abs(FRotator::NormalizeAxis(PC->GetControlRotation().Yaw-FaceYaw))>90.;
                const double Side=UI.Opt.LeftShoulder?-1.:1.;
                PC->SetControlRotation(FRotator(Rear?-4.:4.,FRotator::NormalizeAxis(FaceYaw+Side*(Rear?-13.:-166.)),0.));
                if(Rear)CloseSteps=0;
                Status=Rear?TEXT("斜后跟拍"):TEXT("正面取景");
                HintUntil=FPlatformTime::Seconds()+1.15;
                UE_LOG(LogTemp,Display,TEXT("FilmCamera rear=%d face=%.3f yaw=%.3f"),int(Rear),FaceYaw,PC->GetControlRotation().Yaw);
            }
            return true;
        }
        const int32 Requested=Name==TEXT("Wave")?1:2;
        if(Gesture)
        {
            if(Gesture==Requested)Releasing=true;
            return true;
        }
        Gesture=Requested;GestureTime=0.;GestureWeight=1.;Releasing=false;
        Status=Gesture==1?TEXT("挥手"):TEXT("鞠躬");
        HintUntil=FPlatformTime::Seconds()+1.1;
        UE_LOG(LogTemp,Display,TEXT("FilmGesture event=start kind=%d scale=%.6f frame=%llu"),Gesture,P.GetBodyScale(),GFrameCounter);
        return true;
    }
    if(Name!=TEXT("Perspective")&&Name!=TEXT("Observe")&&Name!=TEXT("Shoulder")&&
       Name!=TEXT("Closer")&&Name!=TEXT("Farther"))return false;
    auto& UI=*P.UI;
    auto& O=UI.Opt;
    const auto Old=O;
    if(Name==TEXT("Perspective"))
    {
        O.Third=!O.Third;
        Reset();
        Status=O.Third?TEXT("第三人称"):TEXT("第一人称");
    }
    else if(Name==TEXT("Observe"))
    {
        O.Third=true;
        if(LockMM>0)
        {
            LockMM=0;
            Status=TEXT("镜距跟随身高");
        }
        else
        {
            const double H=1730.*P.GetBodyScale();
            LockHeightMM=H;
            LockMM=DistanceMM>0?DistanceMM:(March?1.61:2.23)*H*Survey::WidthFactor(P,O.Fov)*FMath::Pow(Survey::ZoomStep,double(O.Distance));
            Status=TEXT("锁定镜距，试着改变身高");
        }
    }
    else if(Name==TEXT("Shoulder"))
    {
        O.Third=true;
        O.LeftShoulder=!O.LeftShoulder;
        Status=O.LeftShoulder?TEXT("左肩视角"):TEXT("右肩视角");
    }
    else
    {
        O.Third=true;
        const int Step=Name==TEXT("Closer")?-1:1;
        if(LockMM>0)
        {
            LockMM=FMath::Clamp(LockMM*FMath::Pow(Survey::ZoomStep,double(Step)),.38*1730.*P.GetBodyScale(),12500.);
            Status=FString::Printf(TEXT("锁定镜距  %.1f mm"),LockMM);
        }
        else
        {
            if(March && O.Distance==-5 && (Step<0 || CloseSteps>0))
                CloseSteps=FMath::Clamp(CloseSteps-Step,0,6);
            else
                O.Distance=FMath::Clamp(O.Distance+Step,-5,6);
            Status=CloseSteps>0?FString::Printf(TEXT("脸部近景  ×%.2f"),FMath::Pow(1.4,double(CloseSteps))):
                (O.Distance==0?TEXT("标准镜距"):FString::Printf(TEXT("跟随镜距  ×%.2f"),FMath::Pow(Survey::ZoomStep,double(O.Distance))));
        }
    }
    HintUntil=FPlatformTime::Seconds()+2.1;
    const bool Changed=Old.Third!=O.Third||Old.LeftShoulder!=O.LeftShoulder||Old.Distance!=O.Distance;
    if(Changed&&UI.Studio)UI.Studio->WriteConfig();
    UE_LOG(LogTemp,Display,TEXT("SurveyAction frame=%llu command=%s third=%d left=%d zoom=%d lock=%.6f close=%d"),
        GFrameCounter,*Name,int(O.Third),int(O.LeftShoulder),O.Distance,LockMM,CloseSteps);
    return true;
}

void FSurveyView::Solve(AStudyCharacter& P,float Dt,FMinimalViewInfo& Camera,bool Trace)
{
    using namespace Survey;
    const bool Playing=P.UI&&P.UI->InWorld&&!P.UI->Transition;
    const bool Advance=CameraFrame!=GFrameCounter;
    CameraFrame=GFrameCounter;
    const double Step=Advance&&!P.GetWorld()->IsPaused()?FMath::Clamp(double(Dt),0.,.1):0.;
    const bool Third=Playing&&P.UI->Opt.Third;
    if(!Third||!Ready)
    {
        const bool Title=Ready&&!P.bHarbor&&P.UI&&!P.UI->InWorld&&!P.UI->Transition
            &&P.UI->Page==Room::Page::Main&&P.UI->Opt.Third;
        if(Title)
        {
            if(Active||!Visible)
            {
                Reset();
                P.SurveyPaint->SetVectorParameterValue(TEXT("ClearSight"),FLinearColor::Black);
                Pose(P,0,true,false);
            }
            Active=false;
            return;
        }
        if(Visible)Pose(P,0,false,Trace);
        if(!Playing)Reset();
        Active=false;
        if(Playing&&Trace&&Advance&&GFrameCounter%15==0)
            UE_LOG(LogTemp,Display,TEXT("SurveyView frame=%llu third=0 visible=0 arm=0 eyeError=%.7f ready=%d"),
                GFrameCounter,FVector::Distance(Camera.Location,P.GetPawnViewLocation())/MM,int(Ready));
        return;
    }
    const auto& O=P.UI->Opt;
    const double H=1730.*P.GetBodyScale()*MM;
    const FVector Eye=P.GetPawnViewLocation();
    const FRotator Look=P.GetControlRotation().GetNormalized();
    const FRotationMatrix Axes(Look);
    const FVector Forward=Axes.GetUnitAxis(EAxis::X);
    const FVector Right=Axes.GetUnitAxis(EAxis::Y);
    const FVector Up=Axes.GetUnitAxis(EAxis::Z);
    const bool NewView=!Active||Arm<0;
    if(NewView)
    {
        PoseReady=false;
        Shoulder=O.LeftShoulder?-1.:1.;Zoom=O.Distance;
        HintUntil=FPlatformTime::Seconds()+4.;
    }
    Active=true;
    Shoulder=FMath::Lerp(Shoulder,O.LeftShoulder?-1.:1.,1.-FMath::Exp(-15.*Step));
    Zoom=FMath::Lerp(Zoom,double(O.Distance),1.-FMath::Exp(-13.*Step));
    const double ZoomArm=(March?1.61:2.23)*WidthFactor(P,Camera.FOV)*FMath::Pow(ZoomStep,Zoom);
    const double Span=LockMM>0?FMath::Max(.27,LockMM*MM/H):ZoomArm;
    const double Target=Span*H;
    const double Probe=FMath::Max(2.4*double(Camera.PerspectiveNearClipPlane),.037*H);
    const double Buffer=.011*H;
    auto* World=P.GetWorld();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SurveyCamera),false,&P);
    const auto Ball=FCollisionShape::MakeSphere(float(Probe));

    // Find the physical target on the original interaction ray, not on the boom.
    // A projected crosshair tracks this point so zoom never extends a tool's reach.
    FHitResult Focus;
    const bool Aim=World->LineTraceSingleByChannel(Focus,Eye,Eye+Forward*(14000.*MM),ECC_Visibility,Query)
        && !Focus.bStartPenetrating;
    Marker=Aim?Focus.ImpactPoint:Eye+Forward*(14000.*MM);
    const double Range=(Marker-Eye).Size();
    const bool Near=Aim&&Range<=(3500.*P.GetBodyScale()*MM);
    const bool Precise=Working(P);
    // In obstruction tests the camera is a moving sphere, including the diagonal
    // crossing the shoulder. Shrink immediately. Smooth only outward recovery.
    const double Flat=Forward.Size2D();
    // Work in body heights. A pinned arm keeps its orbit when the player shrinks.
    const double RefH=LockMM>0?FMath::Max(H,LockHeightMM*MM):H;
    auto Offset=[&](double Length)
    {
        if(March)
        {
            // Glide up and sideways, rather than driving through the cap when the door shortens the boom.
            const double WallPressure=1.-FMath::SmoothStep(.67,.983,Length/Target);
            const double Tight=WallPressure*(1.-FMath::SmoothStep(.43,1.35,Length/H));
            const double ZoomIn=1.-FMath::SmoothStep(.68,1.34,Target/H);
            const double Side=Shoulder*FMath::Min(.56*Length,(.061+.183*Lane+.12*Tight-.082*ZoomIn)*RefH);
            const double Rise=Flat*FMath::Min(.67*Length,(.09-.078*ZoomIn+.31*Tight)*RefH);
            const double Back=FMath::Sqrt(FMath::Max(0.,Length*Length-Side*Side-Rise*Rise));
            return Right*Side+Up*Rise-Forward*Back;
        }
        const double Side=Shoulder*FMath::Min3(.605*Length,.153*RefH+.202*Length,(.152+.418*Lane)*RefH);
        const double Rise=Flat*FMath::Min(.406*Length,.174*RefH);
        const double Back=FMath::Sqrt(FMath::Max(0.,Length*Length-Side*Side-Rise*Rise));
        return Right*Side+Up*Rise-Forward*Back;
    };
    auto Wall=[&](const FVector& Delta)
    {
        FHitResult A,B;
        double Safe=1.;
        if(World->SweepSingleByChannel(A,Eye,Eye+Delta,FQuat::Identity,ECC_Visibility,Ball,Query))
            Safe=A.bStartPenetrating?0.:double(A.Time);
        if(World->SweepSingleByChannel(B,Eye,Eye+Delta,FQuat::Identity,ECC_Pawn,Ball,Query))
            Safe=FMath::Min(Safe,B.bStartPenetrating?0.:double(B.Time));
        return Safe;
    };
    auto Fit=[&](double Request)
    {
        if(Request<=0.)return 0.;
        const double Ratio=Wall(Offset(Request));
        if(Ratio>=1.)return Request;
        // The path bends as the camera comes over the shoulder. The first
        // contact on the long ray is a starting point, not the final distance.
        double Min=0.,Max=Request;
        double Test=FMath::Max(0.,Request*Ratio-Buffer);
        for(int I=0;I<7;++I)
        {
            if(Wall(Offset(Test))>=1.)Min=Test;
            else Max=Test;
            if(Max-Min<.005*H)break;
            Test=(Min+Max)*.5;
        }
        return Min;
    };
    // First try moving the shoulder inboard. In a dormitory aisle that often
    // avoids an entire bunk and preserves much more framing than zooming in.
    const double PrevLane=Lane;
    Lane=1.;
    double Allowed=Fit(Target);
    if(Allowed<Target-.015*H)
    {
        Lane=0.;
        const double Narrow=Fit(Target);
        double Goal=Narrow>Allowed+.045*H?0.:1.;
        if(Goal==0.)
        {
            // Keep as much shoulder clearance as the width of the aisle permits.
            double L=0.,R=1.;
            for(int I=0;I<5;++I)
            {
                Lane=(L+R)*.5;
                if(Wall(Offset(Narrow))>=1.)L=Lane;
                else R=Lane;
            }
            Goal=L;
        }
        Lane=NewView||Goal<PrevLane?Goal:FMath::Lerp(PrevLane,Goal,1.-FMath::Exp(-7.*Step));
        Allowed=Fit(Target);
    }
    else if(PrevLane<.999&&!NewView)
    {
        Lane=FMath::Lerp(PrevLane,1.,1.-FMath::Exp(-7.*Step));
        Allowed=Fit(Target);
    }
    // A wall at arm's length can hide a nearby target even when the avatar is
    // visible. When using tools, contract until both camera and eyes see it.
    auto Clear=[&](double Length)
    {
        if(!Near||Range<.01*H)return true;
        const FVector Origin=Eye+Offset(Length);
        const FVector To=Marker-Origin;
        return !World->LineTraceTestByChannel(Origin,Marker-To.GetSafeNormal()*(.0007*H),ECC_Visibility,Query);
    };
    Obscured=false;
    if(Allowed>0&&Near&&Precise&&LockMM<=0&&!Clear(Allowed))
    {
        double Low=0,High=Allowed;
        for(int I=0;I<5;++I)
        {
            double Mid=(Low+High)*.5;
            if(Clear(Mid))Low=Mid;else High=Mid;
        }
        Allowed=Fit(Low);
    }
    Compressed=Allowed<Target-.02*H;
    const double Before=NewView?Allowed:(LockMM>0?DistanceMM*MM:Arm*H);
    const double Want=Before>Allowed?Allowed:FMath::Lerp(Before,Allowed,1.-FMath::Exp(-9.*Step));
    double Length=Want==Allowed?Allowed:Fit(Want);
    if(Length>0&&Near&&!Clear(Length))
    {
        Obscured=true;
        if(Precise&&LockMM<=0)Length=0;
    }
    Arm=Length/H;
    DistanceMM=Length/MM;
    // In a gap narrower than the helmet, collapse to the exact first-person
    // camera until a little more free space exists. Avoid threshold chatter.
    const FVector Delta=Offset(Length);
    // A low ceiling or a bed rail can leave space for the probe inside the
    // avatar's shoulders when looking vertically. The suit is cosmetic and
    // deliberately absent from physics queries, so test this envelope here.
    const double SideGap=(Corner&&!NewView)?.232:.211;
    const bool Inside=Delta.Z<.08*H && Delta.Z>-.92*H && Delta.Size2D()<SideGap*H;
    Corner=Inside||Length<((Corner&&!NewView)?.285:.246)*H;
    if(March && Length<.28*H)Corner=true;
    if(!Corner)
    {
        const double Depth=-Delta.Dot(Forward);
        const double Lateral=Delta.Dot(Right);
        const double Rise=Delta.Dot(Up);
        const double W=FMath::Clamp(Length/H,.25,2.4);
        const double Wide=FMath::SmoothStep(.38,1.87,W);
        // A constant convergence distance avoids a view jump as the cursor
        // passes from a plank edge to a distant wall.
        const double FocusLength=H*1.32;
        // When squeezed, use an over-the-shoulder crop. Keep sight nearly on
        // the physical contact instead of pitching down into the back of a helmet.
        const double Down=FMath::RadiansToDegrees(FMath::Atan2(Rise+Flat*H*.15*Wide*W,
            Depth+(1.-Wide)*FocusLength));
        const double Bias=FMath::RadiansToDegrees(FMath::Atan2(Lateral,Depth+FocusLength));
        const double Pitch=FMath::Clamp(Look.Pitch-Down,-89.85,89.85);
        Camera.Rotation=FRotator(Pitch,Look.Yaw-Bias*(1.-Wide*.73)*Flat,0.);
        Camera.Location=Eye+Delta;
        if(March && !Precise && LockMM<=0.)
        {
            // Physical aim stays at Eye. Frame the moving upper torso with room in front of it.
            const double Tight=(1.-FMath::SmoothStep(.43,1.42,W))*(1.-FMath::SmoothStep(.67,.983,Length/Target));
            const double ZoomIn=1.-FMath::SmoothStep(.68,1.34,Target/H);
            const double Drop=H*FMath::Lerp(.31-.19*ZoomIn,.070,Tight);
            const double Margin=H*FMath::Lerp(.079,.084,Tight);
            const FVector FocusPoint=Eye-FVector::UpVector*Drop*Flat+Right*(Margin*Shoulder);
            Camera.Rotation=(FocusPoint-Camera.Location).Rotation();
        }
    }
    else
    {
        Camera.Rotation=Look;
        Camera.Location=Eye;
        Obscured=false;
    }
    // Beyond the last boom stop, zoom optically around the posed eyes. Keep
    // the physical boom, near plane, listener, aim ray and persisted distance.
    if(Advance||Visible==Corner)Pose(P,float(Step),!Corner,Trace);
    if(!March || !Visible || Corner || Precise || LockMM>0.)
    {
        CloseSteps=0;Framing=0.;
    }
    else
    {
        if(O.Distance!=-5 || !Grounded || P.GetVelocity().Size2D()>P.GetBodyScale()*MM*60.)CloseSteps=0;
        Framing=FMath::Lerp(Framing,double(CloseSteps),1.-FMath::Exp(-14.*Step));
        if(Framing>.001)
        {
            const FQuat AtEyes=(March->EyesWorld-Camera.Location).Rotation().Quaternion();
            Camera.Rotation=FQuat::Slerp(Camera.Rotation.Quaternion(),AtEyes,FMath::SmoothStep(0.,2.,Framing)).Rotator();
            Camera.FOV=float(FMath::RadiansToDegrees(2.*FMath::Atan(FMath::Tan(FMath::DegreesToRadians(.5*Camera.FOV))/FMath::Pow(1.4,Framing))));
        }
    }
    if(Visible)
    {
        const double Previous=P.SurveyPaint->K2_GetVectorParameterValue(TEXT("ClearSight")).R;
        bool Hide=false;
        // Test only the cosmetic silhouette, independently of physical reach.
        if(O.HUD&&O.Reticle&&Arm<10.&&Near&&AimCue(P))
        {
            if(March)Hide=March->Covers(Camera.Location,Marker,true);
            else for(int32 Id=0;Id<P.SurveyParts.Num()-1;++Id)
            {
                if(Covers(*P.SurveyParts[Id].Get(),Camera.Location,Marker,Previous>.5))
                {
                    Hide=true;
                    break;
                }
            }
        }
        // Use stipple only for a brief transition. Both settled poses are
        // sharply rendered, including at low frame rates and during stills.
        const double Goal=Hide?1.:0.;
        const double Fade=NewView||!O.HUD||!O.Reticle||!AimCue(P)?Goal:
            FMath::Clamp(Goal,Previous-7.5*Step,Previous+10.*Step);
        P.SurveyPaint->SetVectorParameterValue(TEXT("ClearSight"),FLinearColor(float(Fade),0.f,0.f));
        if(Fade>0&&Fade<1.)P.SurveyPaint->SetScalarParameterValue(TEXT("Phase"),float(GFrameCounter%8)*.375f);
        if(Trace&&Advance&&GFrameCounter%12==0)
            UE_LOG(LogTemp,Display,TEXT("SurveySight frame=%llu fade=%.4f use=%d near=%d"),
                GFrameCounter,Fade,int(AimCue(P)),int(Near));
    }
    if(Trace&&Advance&&(GFrameCounter%6==0||NewView))
    {
        const double Safety=Corner?1.:Wall(Camera.Location-Eye);
        UE_LOG(LogTemp,Display,TEXT("SurveyView frame=%llu third=1 visible=%d room=%d height=%.6f arm=%.6f request=%.6f left=%.3f lock=%.6f corner=%d compressed=%d safety=%.7f cover=%d eye=%.4f,%.4f,%.4f camera=%.4f,%.4f,%.4f aim=%.4f,%.4f,%.4f yaw=%.5f pitch=%.5f"),
            GFrameCounter,int(Visible),int(P.bHarbor),H/MM,(Camera.Location-Eye).Size()/MM,Target/MM,Shoulder,LockMM,
            int(Corner),int(Compressed),Safety,int(Obscured),Eye.X/MM,Eye.Y/MM,Eye.Z/MM,
            Camera.Location.X/MM,Camera.Location.Y/MM,Camera.Location.Z/MM,Marker.X/MM,Marker.Y/MM,Marker.Z/MM,
            Camera.Rotation.Yaw,Camera.Rotation.Pitch);
    }
}

void FSurveyView::Paint(AStudyCharacter& P,FRoomDraw& D,bool Reticle)
{
    using namespace Room;
    auto& UI=*P.UI;
    const bool Facing=Active&&!Corner;
    Pt Center(D.MX,D.MY);
    if(Facing&&Reticle)
    {
        const FVector Screen=D.HUD.Project(Marker);
        if(Screen.Z<=0||Arm>=10.)Reticle=false;
        else
        {
            Center=Pt(Screen.X/D.S,Screen.Y/D.S);
            if(Center.X<6||Center.X>D.W-6||Center.Y<6||Center.Y>D.H-6)Reticle=false;
            // A passive dot on the back of the player's own head is misleading.
            // Keep a clean portrait on idle orbits. Actual tools use the cutout.
            if(Reticle&&!Survey::AimCue(P))
            {
                FVector From,Direction;
                D.HUD.Deproject(Screen.X,Screen.Y,From,Direction);
                if(March)Reticle=!March->Covers(From,Marker,false);
                else for(int32 Id=0;Id<P.SurveyParts.Num()-1;++Id)
                {
                    const auto* Mesh=P.SurveyParts[Id].Get();
                    if(FMath::LineBoxIntersection(Mesh->Bounds.GetBox(),From,Marker,Marker-From))
                    {
                        Reticle=false;
                        break;
                    }
                }
            }
        }
    }
    if(Reticle)
    {
        const float X=Center.X,Y=Center.Y;
        if(Facing&&Obscured)
        {
            D.Round(X-7,Y-7,14,14,7,Dark);
            D.Stroke(Pt(X-3,Y+3),Pt(X+3,Y-3),Coral,2.f);
        }
        else
        {
            D.Round(X-4,Y-4,8,8,4,Dark);
            D.Round(X-2.3f,Y-2.3f,4.6f,4.6f,2.3f,Cream);
        }
    }
    if(Facing&&LockMM>0&&Arm>11.)
    {
        const FVector Pixel=D.HUD.Project(Sole+FVector::UpVector*P.GetBodyScale()*Survey::MM*1730.);
        const Pt At(Pixel.X/D.S,Pixel.Y/D.S-10.);
        if(Pixel.Z>0)
        {
            D.Tri(At+Pt(-7,-8),At+Pt(7,-8),At+Pt(0,2),Dark);
            D.Tri(At+Pt(-5,-7),At+Pt(5,-7),At,Gold);
        }
    }
    const double Now=FPlatformTime::Seconds();
    const bool Show=Now<HintUntil;
    if(!UI.Opt.Help&&!Show)return;
    const bool NoSpace=UI.Studio->HasUnsaved()||P.Builder.bDirty||P.Builder.bReadOnly;
    const float X=D.W-20;
    const float Y=(!NoSpace&&Now<P.Builder.SaveUntil&&!P.Builder.SaveMessage.IsEmpty())?112:75;
    const Col Back=RGB(0x102322,UI.Opt.Alpha);
    const FString Switch=UI.Hint(LockMM>0?TEXT("Observe"):TEXT("Perspective"));
    const bool Info=Show&&Active;
    const float Width=Info?240.f:178.f;
    const FString Label=Failed?TEXT("人偶未就绪"):!Active?TEXT("第一人称"):
        Corner?TEXT("空间狭窄 · 贴近"):LockMM>0?TEXT("锁距 · 恢复跟随"):TEXT("第三人称");
    D.RightStatusEnd=Y+(Info?64.f:32.f);
    D.Round(X-Width,Y,Width,Info?64:32,9,Back);
    D.Left(Show&&!Status.IsEmpty()?Status:Label,X-Width+13,Y+16,14,LockMM>0?Gold:Cream,Width-82);
    D.Right(Switch,X-12,Y+16,14,Jade,62);
    if(Info)
    {
        D.Left(UI.Hint(TEXT("Closer"))+TEXT(" / ")+UI.Hint(TEXT("Farther"))+TEXT("  远近    ")+
            UI.Hint(TEXT("Observe"))+TEXT("  ")+(LockMM>0?TEXT("跟随"):TEXT("锁距")),X-Width+13,Y+45,13,Mist,Width-24);
    }
}
