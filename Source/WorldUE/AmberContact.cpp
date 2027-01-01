#include "AmberContact.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"

UAmberContact::UAmberContact()
{
    PrimaryComponentTick.bCanEverTick=true;
    PrimaryComponentTick.TickGroup=TG_PostPhysics;
    PrimaryComponentTick.bStartWithTickEnabled=true;
}
bool UAmberContact::Start(UBoxComponent* Root,bool Moving)
{
    Body=Root;RegisterComponent();
    auto* Mode=GetWorld()->GetAuthGameMode<AStudyGameMode>();
    if(!Mode||!Mode->ContactShape||!Mode->ContactInk)return false;
    TInlineComponentArray<UStaticMeshComponent*> Wood(GetOwner());
    for(auto* Strip:Wood)
        if(Strip->GetAttachParent()==Root&&!Strip->IsCollisionEnabled()&&Strip->GetStaticMesh() &&
            Strip->GetStaticMesh()->GetFName()==TEXT("SM_Board"))
            if(auto* D=Cast<UMaterialInstanceDynamic>(Strip->GetMaterial(0)))Sides.Add(D);
    if(Sides.Num()!=1)return false;
    Mark=NewObject<UStaticMeshComponent>(GetOwner());
    Mark->SetMobility(EComponentMobility::Movable);Mark->SetStaticMesh(Mode->ContactShape);
    Mark->SetAbsolute(true,true,true);
    Mark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mark->SetCollisionProfileName(TEXT("NoCollision"));
    Mark->SetGenerateOverlapEvents(false);Mark->SetCastShadow(false);
    Mark->SetCanEverAffectNavigation(false);
    Mark->SetVisibility(false);
    Tint=UMaterialInstanceDynamic::Create(Mode->ContactInk,Mark);
    if(!Tint || !Mark->GetStaticMesh())return false;
    Mark->SetMaterial(0,Tint);
    Mark->RegisterComponent();
    Refresh(true);
    SetComponentTickEnabled(Moving);
    return IsRegistered()&&Mark->IsRegistered()&&!Mark->IsCollisionEnabled();
}
void UAmberContact::TickComponent(float Dt,ELevelTick Type,FActorComponentTickFunction* Tick)
{
    Super::TickComponent(Dt,Type,Tick);
    Refresh();
}
void UAmberContact::Refresh(bool Force)
{
    constexpr double U=6.4;
    if(!IsValid(Mark)||!IsValid(Body)||!IsValid(Tint)||!Body->IsRegistered())return;
    FTransform Now=Body->GetComponentTransform();
    if(!Force&&HadTransform&&Now.Equals(Last,.00005))return;
    HadTransform=true;Last=Now;
    const FVector P=Body->GetComponentLocation()/U;
    const FVector H=Body->GetScaledBoxExtent()/U;
    const double Z=Body->Bounds.BoxExtent.Z/U;
    auto* PC=GetWorld()->GetFirstPlayerController();
    auto* Pawn=PC?Cast<AStudyCharacter>(PC->GetPawn()):nullptr;
    bool Night=Pawn&&Pawn->Night;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(AmberWindow),false,GetOwner());
    if(Pawn)Q.AddIgnoredActor(Pawn);
    // Three samples across the real window. The pane, lamp and furniture keep
    // their actual shapes; the query stops on the room side of the glazing.
    int Clear=0;
    for(double Y:{-1320.,-350.,640.})
        if(!GetWorld()->LineTraceTestByChannel(P*U,FVector(4910,Y,1890)*U,ECC_Visibility,Q))++Clear;
    const float Light=.045f+.288f*Clear;
    int Axes[]={0,1,2};
    if(H[Axes[0]]<H[Axes[1]])Swap(Axes[0],Axes[1]);
    if(H[Axes[1]]<H[Axes[2]])Swap(Axes[1],Axes[2]);
    if(H[Axes[0]]<H[Axes[1]])Swap(Axes[0],Axes[1]);
    auto RGB=[](FVector V){return FLinearColor(float(V.X),float(V.Y),float(V.Z));};
    for(auto& M:Sides)
    {
        M->SetVectorParameterValue(TEXT("TimberP"),RGB(P));
        M->SetVectorParameterValue(TEXT("Along"),RGB(Now.GetUnitAxis(EAxis::Type(Axes[0]+1))));
        M->SetVectorParameterValue(TEXT("Across"),RGB(Now.GetUnitAxis(EAxis::Type(Axes[1]+1))));
        M->SetVectorParameterValue(TEXT("EndFace"),RGB(Now.GetUnitAxis(EAxis::Type(Axes[2]+1))));
        M->SetScalarParameterValue(TEXT("Evening"),Night?1.f:0.f);
        M->SetScalarParameterValue(TEXT("RoomLight"),Light);
    }
    FHitResult Hit;
    const bool Found=GetWorld()->LineTraceSingleByChannel(Hit,P*U,(P-FVector(0,0,1800))*U,ECC_Pawn,Q);
    const auto* Other=Found?Hit.GetActor():nullptr;
    const FName Role=Other&&Other->Tags.Num()?Other->Tags[0]:NAME_None;
    FBox Plane(ForceInit);
    FVector ReceiverCenter=FVector::ZeroVector;
    FVector ReceiverAxis=FVector::ForwardVector;
    FVector ReceiverHalf(10000.,10000.,0.);
    if(Found&&Hit.ImpactNormal.Z>.999)
    {
        if(Role==TEXT("Deck")||Role==TEXT("Carpet"))Plane=FBox(FVector(-5000,-4000,0),FVector(5000,4000,0));
        else if(Role==TEXT("Tabletop"))Plane=FBox(FVector(-133,737,750),FVector(733,2663,750));
        else if(Role==TEXT("Mat"))Plane=FBox(FVector(-50,1190,752),FVector(290,1660,752));
        else if(Role==TEXT("Paper"))Plane=FBox(FVector(-4,1220,752.6),FVector(238,1550,752.6));
        else if(auto* Below=Cast<UBoxComponent>(Hit.GetComponent());Below&&Below->ComponentHasTag(TEXT("Timber")))
        {
            auto B=Below->Bounds.GetBox();
            Plane=FBox(B.Min/U,B.Max/U);
            ReceiverCenter=Below->GetComponentLocation()/U;
            ReceiverHalf=Below->GetScaledBoxExtent()/U;
            ReceiverAxis=FRotator(0.,Below->GetComponentRotation().Yaw,0.).Vector();
        }
    }
    double Gap=Found?FMath::Max(0.,P.Z-Z-Hit.ImpactPoint.Z/U):9999.;
    // The contact's projected size follows tilt and yaw. Only its
    // receiver is visual, with the original visibility test left in force.
    const FRotator Basis(0.,Body->GetComponentRotation().Yaw,0.);
    const FVector X=Basis.Vector(),Y=FVector::CrossProduct(FVector::UpVector,X);
    auto HalfExtent=[&](const FVector& Axis)
    {
        return Now.InverseTransformVectorNoScale(Axis).GetAbs().Dot(H);
    };
    const double A=HalfExtent(X),B=HalfExtent(Y);
    const double Small=FMath::Max(.5,FMath::Min(A,B));
    const bool Visible=Plane.IsValid && Gap<FMath::Max(62.,Small*5.);
    Mark->SetVisibility(Visible);
    for(auto& M:Sides)M->SetScalarParameterValue(TEXT("FootPlane"),float(Visible?Hit.ImpactPoint.Z/U:-1900.));
    if(Visible)
    {
        const bool OnDesk=Role==TEXT("Tabletop") || Role==TEXT("Paper") || Role==TEXT("Mat");
        const double Spread=FMath::Clamp(.263*Small,.342,15.)+.14*Gap;
        const double Fall=1./(1.+Gap/FMath::Max(2.1,Small*.85));
        const FVector Lamp=FVector(P.X-204.,P.Y-1007.,0.).GetSafeNormal();
        const FVector Sun=FVector(-.97,.22,0.).GetSafeNormal();
        const double FromLamp=OnDesk?(Night?.954:.413):.048;
        const FVector Ray=(Lamp*FromLamp+Sun*(1.-FromLamp)).GetSafeNormal();
        const double Reach=FMath::Min(Small*2.91,Z*(OnDesk?.82:1.241))+Gap*.149;
        const FVector Travel=Ray*Reach;
        const double DU=Travel.Dot(X),DV=Travel.Dot(Y);
        const double SizeX=A+FMath::Abs(DU)*.5+3.15*Spread;
        const double SizeY=B+FMath::Abs(DV)*.5+3.15*Spread;
        const FVector Shade=FVector(P.X,P.Y,Hit.ImpactPoint.Z/U+.016)+Travel*.5;
        Mark->SetWorldLocationAndRotation(Shade*U,Basis);
        Mark->SetWorldScale3D(FVector(SizeX*U/50.,SizeY*U/50.,1.));
        Tint->SetScalarParameterValue(TEXT("Soft"),float(Spread));
        Tint->SetScalarParameterValue(TEXT("Shade"),float((Night?.717:.801)*Fall));
        Tint->SetScalarParameterValue(TEXT("Evening"),Night?1.f:0.f);
        Tint->SetScalarParameterValue(TEXT("Touch"),float(1./(1.+Gap/.63)));
        Tint->SetVectorParameterValue(TEXT("BaseMM"),RGB(P));
        Tint->SetVectorParameterValue(TEXT("Axes"),RGB(X));
        Tint->SetVectorParameterValue(TEXT("Thickness"),FLinearColor(float(A),float(B),0.f));
        Tint->SetVectorParameterValue(TEXT("CastSpan"),FLinearColor(float(DU),float(DV),0.f));
        Tint->SetVectorParameterValue(TEXT("ReceiverA"),FLinearColor(Plane.Min.X,Plane.Min.Y,0));
        Tint->SetVectorParameterValue(TEXT("ReceiverB"),FLinearColor(Plane.Max.X,Plane.Max.Y,0));
        Tint->SetVectorParameterValue(TEXT("ReceiverCenter"),RGB(ReceiverCenter));
        Tint->SetVectorParameterValue(TEXT("ReceiverSize"),RGB(ReceiverHalf));
        Tint->SetVectorParameterValue(TEXT("ReceiverAxis"),RGB(ReceiverAxis));
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))&&(Force||FPlatformTime::Seconds()>LastReport+.075))
    {
        LastReport=FPlatformTime::Seconds();
        const auto At=Mark->GetComponentLocation()/U;
        UE_LOG(LogTemp,Display,TEXT("Amber receiver=%s id=%u weight=%.4f night=%d mark=%d xyz=%.6f,%.6f,%.6f shade=%.6f,%.6f,%.6f gap=%.7f action=sync frame=%llu"),*Role.ToString(),Body->GetUniqueID(),Light,int(Night),int(Visible),P.X,P.Y,P.Z,At.X,At.Y,At.Z,Gap,GFrameCounter);
    }
}

