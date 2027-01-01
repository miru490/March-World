#include "StudyCharacter.h"
#include "MarchSession.h"
#include "Camera/CameraComponent.h"
#include "RoomStudio.h"
#include "StudyGameMode.h"
#include "StudyUnits.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Misc/PackageName.h"
#include "HAL/PlatformMemory.h"

namespace Voyage
{
    constexpr double Unit=6.4;
    const FVector Window{-2444.,-1030.,1016.};
    const FVector Portrait{-4940.,0.,1760.};
    constexpr double HeightMin=.085, HeightMax=.149;
    constexpr double Approach=112., PictureReach=820., StepIntent=.105;
    static const TCHAR* Map(bool Study){return Study?TEXT("/Game/Maps/SixthRoom"):TEXT("/Game/Maps/NorthWindow");}
}
void AStudyCharacter::ReportPass(const TCHAR* State,const FString& Why) const
{
    const auto Mem=FPlatformMemory::GetStats();
    const FVector Feet=GetActorLocation()/6.4-FVector::UpVector*865.*BodyScale;
    auto* G=GetWorld()->GetAuthGameMode<AStudyGameMode>();
    UE_LOG(LogTemp,Display,TEXT("RoomTransit phase=%s reason=%s pid=%u frame=%llu wall=%.9f room=%d world=%s seq=%lld open=%d loose=%d local=%d away=%d stock=%lld feet=%.6f,%.6f,%.6f scale=%.9f grounded=%d depth=%d cursor=%d ram=%llu virtual=%llu caps=%d mirrors=%d sound=%d"),
        State,*Why,FPlatformProcess::GetCurrentProcessId(),GFrameCounter,FPlatformTime::Seconds(),int(bHarbor),*Builder.WorldId,Builder.Sequence,
        int(Builder.PortalOpen),Builder.LooseId,Builder.Count,Builder.Away.Num(),Builder.BalanceMM3,Feet.X,Feet.Y,Feet.Z,BodyScale,
        int(GetCharacterMovement()->IsMovingOnGround()),Builder.Journal.Num()-1,Builder.Cursor,uint64(Mem.UsedPhysical),uint64(Mem.UsedVirtual),
        G?G->Deck.RegisteredCount():0,int(OuterReflection!=nullptr)+int(InnerReflection!=nullptr),int(Session.IsValid()));
}

// A trip does not save the new address here. The current, validated room remains
// the only durable destination until the other map has installed and grounded.
bool AStudyCharacter::RequestRoom(bool Destination,bool FromMenu,int Slot)
{
    using namespace Voyage;
    auto* Trip=Cast<UMarchSession>(GetGameInstance());
    auto& B=Builder;
    if(!Trip||Trip->Loading||UI->Transition||!B.Leased())return false;
    auto Fail=[&](const TCHAR* Tag,const FString& Message)
    {
        TransitPrompt=Message;HoldSeconds=0;B.Message(Message);UI->Studio->Toast(Message);ReportPass(TEXT("Blocked"),Tag);return false;
    };
    if(!FPackageName::DoesPackageExist(Map(Destination)) || false)
        return Fail(TEXT("Asset"),TEXT("目标房间无法打开，已留在原处"));
    if(!FromMenu)
    {
        UI->Display.Flush();
        if(!B.PortalOpen || bHarbor==Destination)return Fail(TEXT("Locked"),TEXT("显示器尚未开启"));
        if(B.bReadOnly||B.bDirty||UI->Studio->HasUnsaved())
            return Fail(TEXT("Unsaved"),TEXT("请先用 F5 完成保存"));
        if(B.IsLoose())
            return Fail(TEXT("Loose"),UI->Hint(TEXT("Cancel"))+TEXT(" 还原，或松手后按 C 留场"));
        if(B.bNumber||B.bSelecting||B.bMoving||B.bMeasuring||B.ScenePick||UI->InspectId||UI->Equipped())
            return Fail(TEXT("Tool"),UI->Hint(TEXT("Cancel"))+TEXT(" 收好当前操作后再通过"));
        FString Reason;
        if(!B.VerifyDestination(*this,Destination,Reason))
            return Fail(*Reason,TEXT("目标进度无法确认，保留两边的作品"));
        B.SaveNow(*this);
        if(B.bDirty)return Fail(TEXT("BeforeWrite"),TEXT("出发前保存失败，按 F5 后再走近"));
    }
    Trip->ClearTrip();Trip->Loading=true;Trip->Crossing=!FromMenu;
    Trip->ProgressSlot=Slot;Trip->TargetStudy=Destination;Trip->SourceStudy=bHarbor;
    Trip->WorldId=B.WorldId;Trip->Serial=B.Sequence;Trip->Asked=FPlatformTime::Seconds();
    if(!FromMenu)
    {
        Trip->Cursor=B.Cursor;
        for(const auto& H:B.Journal)
        {
            Trip->History.Add(H.Logical);Trip->Actions.Add(H.Title);Trip->Affected.Add(H.Affected);
        }
    }
    ArrivalSamples=-1;UI->Transition=true;
    UI->DropPrompt();UI->ClearInputs();
    GetCharacterMovement()->StopMovementImmediately();
    ReportPass(TEXT("Depart"),FromMenu?TEXT("Continue"):Destination?TEXT("Screen"):TEXT("Picture"));
    UGameplayStatics::OpenLevel(this,FName(Map(Destination)),true);
    return true;
}
void AStudyCharacter::AbortArrival(const FString& Why)
{
    auto* Trip=CastChecked<UMarchSession>(GetGameInstance());
    ArrivalSamples=-1;
    ReportPass(TEXT("Abort"),Why);
    UI->Transition=true;
    if(!Trip->Crossing||Trip->RollingBack)
    {
        Trip->ClearTrip();
        Trip->FailureInjected=true;
        UGameplayStatics::OpenLevel(this,FName(Voyage::Map(false)),true);
        return;
    }
    Trip->RollingBack=true;Trip->TargetStudy=Trip->SourceStudy;
    UGameplayStatics::OpenLevel(this,FName(Voyage::Map(Trip->SourceStudy)),true);
}
void AStudyCharacter::ResolveArrival(float Dt)
{
    auto* Trip=CastChecked<UMarchSession>(GetGameInstance());
    auto& B=Builder;
    if(!Trip->Loading)return;
    if(bHarbor!=Trip->TargetStudy){AbortArrival(TEXT("Map"));return;}
    if(!UI->InWorld)
    {
        UE_LOG(LogTemp,Display,TEXT("RoomStage phase=loaded frame=%llu wall=%.9f study=%d"),GFrameCounter,FPlatformTime::Seconds(),int(bHarbor));
        UI->MenuReady=true;
        UI->InWorld=true;
        UI->Transition=true;
        B.EnterWorld(*this,Trip->ProgressSlot);
        if(!B.Leased()||B.ActiveSource==TEXT("None")||B.ActiveSource==TEXT("New")||
           (!Trip->Crossing && bHarbor!=B.SavedRoom) || (Trip->Crossing && (B.bReadOnly||B.WorldId!=Trip->WorldId||B.Sequence!=Trip->Serial||!B.PortalOpen||B.SavedRoom!=Trip->SourceStudy)))
        { AbortArrival(TEXT("Snapshot"));return; }
        UI->Studio->LoadShelf();
        SetEnvironment(bHarbor?int(B.StudyNight):B.DormLight);
        UI->Open(Room::Page::Play);
        GateTime=FPlatformTime::Seconds();
        ReportPass(TEXT("Install"),TEXT("Layout"));
        if(!Trip->RollingBack && Trip->Crossing && false){AbortArrival(TEXT("Injected"));return;}
        return;
    }
    const auto* Move=GetCharacterMovement();
    const FVector Feet=GetActorLocation()/6.4-FVector(0,0,865.);
    const FVector Desired=bHarbor?FVector(-3000,0,0):FVector(-2540,80,0);
    if(!Move->IsMovingOnGround()||!Move->CurrentFloor.IsWalkableFloor()||BodyScale!=1.||!Feet.Equals(Desired,.85))
    {
        if(FPlatformTime::Seconds()-GateTime>3.5)AbortArrival(TEXT("Landing"));
        return;
    }
    if(++ArrivalSamples<3)return;
    if(Trip->RollingBack)
    {
        B.Journal.Reset();
        for(int i=0;i<Trip->History.Num();++i)
            B.Journal.Add(FStudyBuilder::FVersion{MoveTemp(Trip->History[i]),Trip->Actions[i],Trip->Affected[i]});
        B.Cursor=Trip->Cursor;
        B.Message(TEXT("未能完成穿越，已回原房。可以再试"));
        ReportPass(TEXT("Rollback"),TEXT("Source"));
    }
    else if(Trip->Crossing)
    {
        ReportPass(TEXT("Grounded"),TEXT("Target"));
        B.SaveNow(*this);
        if(B.bDirty){AbortArrival(TEXT("ArrivalWrite"));return;}
        B.Journal.Reset();B.Journal.Add(FStudyBuilder::FVersion{B.CommittedBytes,TEXT("进入房间"),0});
        B.Cursor=0;B.PendingCursor=-1;
        B.Message(bHarbor?TEXT("三月的书房   ·   可从墙上的画回去   ·   撤销从这里开始"):TEXT("回到寝室   ·   撤销从这里开始"));
    }
    UI->ClearInputs();UI->Transition=false;GuardUntil=FPlatformTime::Seconds()+.18;
    B.bActive=true;B.Update(*this,0);
    ReportPass(TEXT("Control"),Trip->RollingBack?TEXT("Recovered"):Trip->Crossing?TEXT("Crossed"):TEXT("Continued"));
    UE_LOG(LogTemp,Display,TEXT("RoomArrived room=%d elapsed=%.7f world=%s seq=%lld from=%d rollback=%d frame=%llu wall=%.9f"),int(bHarbor),FPlatformTime::Seconds()-Trip->Asked,*B.WorldId,B.Sequence,int(Trip->SourceStudy),int(Trip->RollingBack),GFrameCounter,FPlatformTime::Seconds());
    Trip->ClearTrip();
}

// No overlap sensor can teleport the player. A step must be newly initiated in
// the front approach, with a view ray on the actual monitor and real grounded feet.
bool AStudyCharacter::WindowSight(bool Picture,FVector& Intersect,double& Distance) const
{
    using namespace Voyage;
    const FVector Eye=Eyes->GetComponentLocation()/Unit;
    const FVector Dir=GetControlRotation().Vector();
    // Intersect the *screen's* front rectangle in asset space. Its mesh, scale
    // and orientation have been checked against the authenticated Dorm scene.
    UStaticMeshComponent* Display=nullptr;
    FVector Offset(ForceInit);
    if(!Picture)
    {
        auto* S=FDormScene::Get(GetWorld());
        Display=S?S->Lookup(TEXT("Gate.screen")):nullptr;
        if(!Display||!Display->GetStaticMesh()){Distance=-1;return false;}
        const FTransform& T=Display->GetComponentTransform();
        const auto Box=Display->GetStaticMesh()->GetBoundingBox();
        const FVector Start=T.InverseTransformPosition(Eye*Unit);
        const FVector Aim=T.InverseTransformVectorNoScale(Dir);
        Distance=(Start.X-Box.Max.X)/Unit;
        if(Distance<0||Aim.X>=-.57||Distance>620.)return false;
        const FVector At=Start-Aim*(Distance*Unit/Aim.X);
        Offset=(At-Box.GetCenter())/Unit;
        const FVector Half=Box.GetExtent()/Unit;
        if(FMath::Abs(Offset.Y)>Half.Y-2.||FMath::Abs(Offset.Z)>Half.Z-1.5)return false;
        Intersect=T.TransformPosition(At)/Unit;
    }
    else
    {
        Distance=Eye.X-Portrait.X;
        if(Distance<0||Dir.X>=-.57||Distance>PictureReach)return false;
        Intersect=Eye-Dir*(Distance/Dir.X);
        if(FMath::Abs(Intersect.Y-Portrait.Y)>655.||FMath::Abs(Intersect.Z-Portrait.Z)>500.)return false;
    }
    FHitResult Hit;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(PassageSight),false,this);
    if(!GetWorld()->LineTraceSingleByChannel(Hit,Eye*Unit,(Intersect+Dir*5.)*Unit,ECC_Visibility,Q)||Hit.bStartPenetrating)return false;
    if(Picture)
    {
        auto* Actor=Hit.GetActor();
        return Actor && Actor->Tags.Num()==3 && Actor->Tags[1]==TEXT("SM_040_Portrait") && FMath::Abs(Hit.ImpactPoint.X/Unit-Portrait.X)<.02;
    }
    if(Hit.GetComponent()!=Display || Hit.ImpactNormal.X<=.85)return false;
    if(Distance>Voyage::Approach || BodyScale<HeightMin || BodyScale>HeightMax)return true;
    // A single infinitesimal ray may slip through a slit. Sweep a small
    // sight aperture up to the glass as well. Movement itself continues to
    // sweep the unmodified capsule; the frame and stand remain fully solid.
    const double R=40.*BodyScale;
    FHitResult Probe;
    const bool Clear=GetWorld()->SweepSingleByChannel(Probe,Eye*Unit,(Intersect+Dir*2.)*Unit,
        FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(float(R*Unit)),Q)
        && !Probe.bStartPenetrating && Probe.GetComponent()==Display && Probe.ImpactNormal.X>.85;
    if(bTrace && UI && UI->Routed.FindKey(EKeys::W))
        UE_LOG(LogTemp,Display,TEXT("GateSweep frame=%llu local=%.8f,%.8f,%.8f radius=%.8f depth=%.8f front=%d clear=%d normal=%.8f"),
            GFrameCounter,Offset.X,Offset.Y,Offset.Z,R,Distance,int(Probe.GetComponent()==Display),int(Clear),Probe.ImpactNormal.X);
    return Clear;
}
bool AStudyCharacter::Painting()
{
    FVector At;double Range;
    if(!bHarbor||!Builder.PortalOpen||!WindowSight(true,At,Range))return false;
    UE_LOG(LogTemp,Display,TEXT("PictureUse world=%s seq=%lld x=%.6f y=%.6f z=%.6f depth=%.6f frame=%llu"),*Builder.WorldId,Builder.Sequence,At.X,At.Y,At.Z,Range,GFrameCounter);
    RequestRoom(false,false,Builder.CurrentSlot);
    return true;
}
void AStudyCharacter::WalkPortal(float Dt)
{
    using namespace Voyage;
    if(!UI||UI->Page!=Room::Page::Play||UI->Transition||bInputSuspended){HoldSeconds=0;return;}
    auto& B=Builder;
    FVector Point=FVector::ZeroVector;double Dist=0;
    bool Visible=WindowSight(bHarbor,Point,Dist);
    const bool Moving=UI->Routed.FindKey(EKeys::W)!=nullptr && !UI->Routed.FindKey(EKeys::S) && !OnResumeFrame();
    if(!Moving){Armed=true;HoldSeconds=0;}
    const auto* Move=GetCharacterMovement();
    const double Sole=GetActorLocation().Z/Unit-865.*BodyScale;
    const FVector Eye=Eyes->GetComponentLocation()/Unit;
    const double Off=FMath::Abs(Eye.Y-Window.Y);
    TransitPrompt.Reset();
    const bool Nearby=bHarbor?Visible:(Sole>640&&Dist>=0&&Dist<=650&&Off<395);
    if(!Nearby){HoldSeconds=0;return;}
    const bool Tool=UI->Equipped()||B.ScenePick||B.bMoving||B.bNumber||B.bSelecting||B.bMeasuring||UI->InspectId;
    if(!B.PortalOpen)
    {
        HoldSeconds=0;
        if(B.Typing.bSuccess&&B.bDirty)TransitPrompt=TEXT("入口未开启 · 按 F5 保存本次输入");
        return;
    }
    if(!bHarbor && !bMonitorReady)
    {
        Armed=false;
        HoldSeconds=0;
        return;
    }
    FString Why;
    auto No=[&](const TCHAR* Code,const FString& Message){Why=Code;TransitPrompt=Message;HoldSeconds=0;};
    if(B.IsLoose())
        No(TEXT("Loose"),UI->Hint(TEXT("Cancel"))+TEXT(" 还原，或松手后按 C 留场"));
    else if(B.bDirty||B.bReadOnly||UI->Studio->HasUnsaved())
        No(TEXT("Pending"),B.bReadOnly?TEXT("只读进度，暂时无法穿过"):TEXT("按 F5 保存后再通过"));
    else if(Tool)No(TEXT("Tool"),UI->Hint(TEXT("Cancel"))+TEXT(" 收起当前操作后再通过"));
    else if(bHarbor)
        No(TEXT("Picture"),UI->Hint(TEXT("Inspect"))+TEXT(" 穿过画回寝室   ·   撤销从下一间重新开始"));
    else if(BodyScale<HeightMin || BodyScale>HeightMax)
        No(TEXT("Height"),UI->Hint(TEXT("Tenth"))+TEXT(" 调至一成身高，正对屏幕走近"));
    else if(!Visible)
        No(TEXT("Sight"),TEXT("入口已开  ·  绕开遮挡，正对屏幕"));
    else if(!Move->IsMovingOnGround()||Sole<741.9||Sole>798.||Off+340*BodyScale>232.)
        No(TEXT("Foot"),TEXT("站稳后移到屏幕正面，避开边框"));
    else if(Dist>Voyage::Approach)No(TEXT("Approach"),UI->Hint(TEXT("Front"))+TEXT(" 穿过屏幕  ·  通过后重新开始撤销记录"));
    else if(!Armed)No(TEXT("Release"),TEXT("松开前进键，再朝屏幕走"));
    else
    {
        Why=Moving?TEXT("Walking"):TEXT("Wait");
        TransitPrompt=UI->Hint(TEXT("Front"))+TEXT(" 向前穿过屏幕  ·  撤销从下一间重新开始");
        if(Moving)HoldSeconds+=FMath::Min(double(Dt),.072);
    }
    if(bTrace && (Why!=LastTest || (Moving && (Visible||Dist<130.))))
    {
        UE_LOG(LogTemp,Display,TEXT("PortalProbe frame=%llu room=%d why=%s world=%s seq=%lld height=%.6f feet=%.6f,%.6f,%.6f depth=%.8f looking=%d plane=%.6f,%.6f,%.6f move=%d hold=%.6f loose=%d dirty=%d"),
            GFrameCounter,int(bHarbor),*Why,*B.WorldId,B.Sequence,1730.*BodyScale,Eye.X,Eye.Y,Sole,Dist,int(Visible),Point.X,Point.Y,Point.Z,int(Moving),HoldSeconds,B.LooseId,int(B.bDirty));
    }
    LastTest=Why;
    if(!bHarbor && HoldSeconds>=StepIntent)
    {
        HoldSeconds=0;Armed=false;
        RequestRoom(true,false,B.CurrentSlot);
    }
}

