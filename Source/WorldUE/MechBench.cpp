#include "MechBench.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "StudyUnits.h"
#include "RoomStudio.h"
#include "Camera/CameraTypes.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "ProceduralMeshComponent.h"
#include "Misc/CommandLine.h"

namespace Mech01
{
    // Everything below is expressed in millimetres in one local basis.
    // X is through the doorway, Y is right, Z is vertical. No level overrides.
    constexpr double Unit=StudyUnits::UUPerCm/10.;
    const FVector Origin(594.,-980.,760.);
    const FQuat Basis=FRotator(0.,-90.,0.).Quaternion();
    const FVector DoorSize(4.,52.,71.);
    const FVector DoorCenter(0.,0.,41.5);
    constexpr double CutWidth=22.,CutHeight=35.;
    constexpr double ClearHeight=6.+CutHeight;
    constexpr double Seat=32.5;
    constexpr double PinRadius=3.;
    constexpr double Play=0.42;
    constexpr double Wall=1.95;
    constexpr double Bore=PinRadius+Play;
    constexpr double Outer=Bore+Wall;
    constexpr double LowerZ=10.4;
    constexpr double UpperZ=72.6;
    constexpr double RackHeight=86.5;
    constexpr double SmallHeight=34.6;
    const FVector BlockSize(12.,13.,28.);
    const double StopXs[]={18.,32.,46.,78.};
    const FVector Mark(-125.,0.,0.);
    constexpr uint32 Ink=0x193639,Blue=0x167274,Teal=0x219e96,Gilt=0xf5b84f,Dark=0x453127,
        Brass=0xb87930,Fire=0xe45e38,Red=0xba4528,Cream=0xffe1ad;
    enum Touch {Spindle=0,Timber=1,Pawn=2,EndStop=3,Base=4,Other=5};
    const TCHAR* HitKeys[]={TEXT("Axle"),TEXT("Block"),TEXT("Pawn"),TEXT("Stop"),TEXT("Seat"),TEXT("Other")};
    FVector World(FVector P){return (Origin+Basis.RotateVector(P))*Unit;}
    FVector Local(FVector P){return Basis.UnrotateVector(P/Unit-Origin);}
    FVector BlockAt(int Index){return FVector(StopXs[Index],0.,BlockSize.Z*.5);}
    FVector SideAt(int S,double Z){return FVector(0.,Seat*S,Z);}
    FLinearColor RGB(uint32 Color){return FLinearColor::FromSRGBColor(FColor(Color>>16,(Color>>8)&255,Color&255));}
    FString Vec(const FVector& P){return FString::Printf(TEXT("%.5f,%.5f,%.5f"),P.X,P.Y,P.Z);}
    const TCHAR* Hand(int S){return S<0?TEXT("左"):S>0?TEXT("右"):TEXT("未放");}
    bool Alive(AActor* A){return IsValid(A)&&!A->IsActorBeingDestroyed();}

    // The fixed pieces and the compound dynamic body use exactly the same
    // contact channels. Colour, grain and hardware detail are cosmetic.
    void Configure(UPrimitiveComponent* C,bool Mobile,const TCHAR* Tag,float Friction)
    {
        C->SetMobility(EComponentMobility::Movable);
        C->SetCollisionProfileName(Mobile?TEXT("PhysicsActor"):TEXT("BlockAllDynamic"));
        C->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        C->SetCollisionResponseToAllChannels(ECR_Block);
        C->SetCollisionObjectType(Mobile?ECC_PhysicsBody:ECC_WorldDynamic);
        C->SetGenerateOverlapEvents(false);
        C->SetCanEverAffectNavigation(false);
        C->CanCharacterStepUpOn=ECB_No;
        C->ComponentTags.Add(FName(Tag));
        auto* M=NewObject<UPhysicalMaterial>(C);
        M->Friction=Friction;M->StaticFriction=Friction;
        M->Restitution=0.f;
        M->bOverrideFrictionCombineMode=true;
        M->bOverrideRestitutionCombineMode=true;
        M->FrictionCombineMode=EFrictionCombineMode::Min;
        M->RestitutionCombineMode=EFrictionCombineMode::Min;
        C->SetPhysMaterialOverride(M);
    }
    UStaticMeshComponent* Face(USceneComponent* Root,FVector Point,FVector Size,uint32 Color,int WoodId=0,FQuat Spin=FQuat::Identity)
    {
        AActor* Owner=Root->GetOwner();
        auto* Mode=Owner->GetWorld()->GetAuthGameMode<AStudyGameMode>();
        auto* Box=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
        auto* Finish=LoadObject<UMaterialInterface>(nullptr,TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
        if(!Mode||!Box||!Finish)return nullptr;
        auto* Visual=NewObject<UStaticMeshComponent>(Owner);
        Visual->SetMobility(EComponentMobility::Movable);
        Visual->SetupAttachment(Root);
        Visual->SetStaticMesh(WoodId?Mode->WoodMesh():Box);
        Visual->SetRelativeLocationAndRotation(Point*Unit,Spin);
        Visual->SetRelativeScale3D(Size*(Unit/100.));
        Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Visual->SetGenerateOverlapEvents(false);Visual->SetCanEverAffectNavigation(false);
        auto* M=UMaterialInstanceDynamic::Create(WoodId?Mode->WoodMaterial():Finish,Visual);
        if(WoodId)
        {
            Visual->SetLightingChannels(true,true,false);
            int X=0,Y=1,Z=2;
            if(Size[Y]>Size[X])Swap(X,Y);
            if(Size[Z]>Size[Y])Swap(Z,Y);
            if(Size[Y]>Size[X])Swap(X,Y);
            M->SetVectorParameterValue(TEXT("Dims"),FLinearColor(Size.X,Size.Y,Size.Z));
            M->SetVectorParameterValue(TEXT("GrainAxis"),FLinearColor(X,Y,Z));
            M->SetVectorParameterValue(TEXT("BoardSlice"),FLinearColor(.12f*WoodId,.06f*WoodId,.17f));
        }
        else
        {
            M->SetVectorParameterValue(TEXT("Color"),RGB(Color));
            M->SetScalarParameterValue(TEXT("Roughness"),Color==Gilt?.34f:.68f);
        }
        Visual->SetMaterial(0,M);
        Visual->RegisterComponent();
        return Visual;
    }
    AActor* Stand(UWorld* W,FVector Point)
    {
        auto* Obj=W->SpawnActor<AActor>();
        if(!Obj)return nullptr;
        auto* Root=NewObject<USceneComponent>(Obj);
        Obj->SetRootComponent(Root);
        Root->SetMobility(EComponentMobility::Movable);
        Root->SetRelativeLocationAndRotation(World(Point),Basis);
        Root->RegisterComponent();
        return Obj;
    }
    UBoxComponent* Fixed(AActor* A,FVector Center,FVector Size,const TCHAR* Kind,uint32 Color,int Wood=0,float Mu=.26f)
    {
        auto* Box=NewObject<UBoxComponent>(A);
        Configure(Box,false,Kind,Mu);
        Box->SetupAttachment(A->GetRootComponent());
        Box->SetRelativeLocation(Center*Unit);
        Box->InitBoxExtent(Size*(.5*Unit));
        Box->RegisterComponent();
        if(!Face(Box,FVector::ZeroVector,Size,Color,Wood))return nullptr;
        return Box;
    }
    // Turned brass appearance; the axial contact surface is a single capsule.
    void RoundBar(USceneComponent* Root,FVector Center,double Radius,double Length,uint32 Color)
    {
        constexpr int Faces=12;
        for(int I=0;I<Faces;++I)
        {
            const double Angle=I*PI/Faces;
            Face(Root,Center,FVector(Radius*2.*FMath::Cos(PI/(2.*Faces)),Radius*2.*FMath::Sin(PI/(2.*Faces)),Length),
                 Color,0,FQuat(FVector::UpVector,Angle));
        }
    }
    void BoxVertices(TArray<TArray<FVector>>& Shapes,FVector P,FVector D)
    {
        auto& Hull=Shapes.AddDefaulted_GetRef();
        Hull.Reserve(8);
        for(int I=0;I<8;++I)
            Hull.Add((P+FVector(I&1?1.:-1.,I&2?1.:-1.,I&4?1.:-1.)*D*.5)*Unit);
    }
    // The full sleeve is hollow. Four disjoint box hulls leave the bore
    // empty; the inner wall and the stem are genuine Chaos contacts.
    void Sleeve(TArray<TArray<FVector>>& Shapes,USceneComponent* Body,int Side,double Height,uint32 Finish)
    {
        const FVector At=SideAt(Side,Height)-DoorCenter;
        auto Piece=[&](FVector P,FVector D,uint32 C)
        {
            BoxVertices(Shapes,P,D);Face(Body,P,D,C);
        };
        for(const double S:{-1.,1.})
        {
            const double Mid=(Bore+Outer)*.5*S;
            Piece(At+FVector(Mid,0,0),FVector(Wall,2.*Outer,10.),Finish);
            Piece(At+FVector(0,Mid,0),FVector(2.*Bore,Wall,10.),Finish);
        }
        const double Gap=Seat-Outer-DoorSize.Y*.5;
        Piece(At-FVector(0,(Outer+Gap*.5)*Side,0),FVector(DoorSize.X,Gap,7.),Brass);
        Face(Body,At+FVector(-Outer-.035,0,0),FVector(.07,7.,1.4),Gilt);
        Face(Body,At+FVector(Outer+.035,0,0),FVector(.07,7.,1.4),Gilt);
    }
    // Geometry-only labels. No hidden axis drive in the assembled machine.
    int TouchKind(UPrimitiveComponent* Peer,AActor* OtherActor)
    {
        if(OtherActor&&OtherActor->IsA<AStudyCharacter>())return Pawn;
        if(Peer)
        {
            if(Peer->ComponentHasTag(TEXT("M01Axle")))return Spindle;
            if(Peer->ComponentHasTag(TEXT("M01Block")))return Timber;
            if(Peer->ComponentHasTag(TEXT("M01Stop")))return EndStop;
            if(Peer->ComponentHasTag(TEXT("M01Seat")))return Base;
        }
        return Other;
    }
}

void AMechLeaf::NotifyHit(UPrimitiveComponent* Mine,AActor* OtherActor,UPrimitiveComponent* Peer,
    bool SelfMoved,FVector Location,FVector Normal,FVector Impulse,const FHitResult& Hit)
{
    Super::NotifyHit(Mine,OtherActor,Peer,SelfMoved,Location,Normal,Impulse,Hit);
    const int Key=Mech01::TouchKind(Peer,OtherActor);
    const double Now=GetWorld()->GetTimeSeconds();
    if(!HitCounts[Key]||Now-Recent[Key]>.34)
        UE_LOG(LogTemp,Display,TEXT("MechHit frame=%llu peer=%s at=%s impulse=%.6f"),
            GFrameCounter,Mech01::HitKeys[Key],*Mech01::Vec(Location/Mech01::Unit),Impulse.Size());
    Recent[Key]=Now;
    HitCounts[Key]++;
    LastPoint=HitPoints[Key]=Location;
    Touches|=1u<<Key;
}

FMechBench::FMechBench(AStudyCharacter& Character):Player(Character)
{
    Trace=FParse::Param(FCommandLine::Get(),TEXT("WorldProbe"));
}
void FMechBench::Note(const FString& Text,float For)
{
    Message=Text;
    ToastUntil=FPlatformTime::Seconds()+For;
}

bool FMechBench::FitSite() const
{
    using namespace Mech01;
    UWorld* W=Player.GetWorld();
    FCollisionQueryParams Q(SCENE_QUERY_STAT(MechSite),false,&Player);
    for(double X:{-125.,0.,85.})for(double Y:{-45.,0.,45.})
    {
        FHitResult S;
        if(!W->LineTraceSingleByChannel(S,World({X,Y,3.}),World({X,Y,-2.}),ECC_Pawn,Q)||
           S.ImpactNormal.Z<.995||FMath::Abs(Local(S.ImpactPoint).Z)>.15)return false;
    }
    return !W->OverlapBlockingTestByChannel(World(FVector(-20.,0.,55.)),Basis,ECC_Pawn,
        FCollisionShape::MakeBox(FVector(141.,51.,54.6)*Unit),Q);
}

bool FMechBench::FreeOfPlayer(const FVector& Center,const FVector& Dimensions) const
{
    using namespace Mech01;
    const auto* C=Player.GetCapsuleComponent();
    const FVector Foot=Local(C->GetComponentLocation());
    const double R=C->GetScaledCapsuleRadius()/Unit;
    FVector Half=Dimensions*.5;
    Half.Z+=C->GetScaledCapsuleHalfHeight()/Unit-R;
    return FBox(Center-Half,Center+Half).ComputeSquaredDistanceToPoint(Foot)>FMath::Square(R+.35);
}

bool FMechBench::ToStart()
{
    using namespace Mech01;
    const FVector Center=World(Mark+FVector(0.,0.,.5*RackHeight+.40));
    const auto Query=FCollisionQueryParams(SCENE_QUERY_STAT(MechEntry),false,&Player);
    auto Shape=FCollisionShape::MakeCapsule(float(340.*.05*Unit),float(RackHeight*.5*Unit));
    if(Player.GetWorld()->OverlapBlockingTestByChannel(Center,FQuat::Identity,ECC_Pawn,Shape,Query))
    {
        Note(TEXT("前方站位被占用，先移开障碍"));
        return false;
    }
    Player.UI->ClearInputs();
    Player.GetCharacterMovement()->StopMovementImmediately();
    Player.RequestedScale=0;
    if(Player.GetBodyScale()>.05)Player.ApplySize(.05);
    if(Player.GetBodyScale()<.05)
    {
        const double FootRadius=Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        Player.SetActorLocation(Center+FVector(0,0,FootRadius-RackHeight*.5*Unit),false,nullptr,ETeleportType::TeleportPhysics);
        Player.ApplySize(.05);
    }
    Player.SetActorLocationAndRotation(Center,FRotator(0,-90,0),false,nullptr,ETeleportType::TeleportPhysics);
    Player.GetController()->SetControlRotation(FRotator(-26.,-90.,0.));
    Player.ExplorerView.Reset();
    Player.StepReset();
    Player.Armed=false;Player.HoldSeconds=0.;Player.TransitPrompt.Reset();
    Player.GetCharacterMovement()->bForceNextFloorCheck=true;
    PreviousFeet=Mark;
    HasCrossed=ViaHatch=Crossing=HatchCross=false;
    SampleValid=false;
    View=0;
    return true;
}

bool FMechBench::Enter()
{
    auto& UI=*Player.UI;
    const auto& B=Player.Builder;
    if(!B.LockedQA()||Player.bHarbor||UI.Transition||UI.Context()!=Room::Bare||UI.Display.Busy()||
       B.bDirty||B.bReadOnly||B.IsLoose()||!Player.GetCharacterMovement()->IsMovingOnGround())
    {
        Note(TEXT("请在寝室站稳、空手并保存后再试"));
        return false;
    }
    if(!FitSite())
    {
        Note(TEXT("桌面预留位有物，未放置试件"),3.f);
        UE_LOG(LogTemp,Warning,TEXT("Mech01 site blocked"));
        return false;
    }
    if(!ToStart())return false;
    StartStock=B.BalanceMM3;StartCount=B.Count;StartRemoved=B.Removed;
    Running=true;
    Physical=FramePicked=LeafPicked=SideChosen=Hatch=false;
    Lower=Upper=Pin=0;Cursor=Side=-1;StopIndex=1;
    if(!Rebuild(false)){Leave();return false;}
    Log(TEXT("Enter"));
    return true;
}

void FMechBench::Shutdown()
{
    ClearKit();
    Running=false;
}

void FMechBench::Leave()
{
    Log(TEXT("Leave"));
    Shutdown();
    Player.UI->ClearInputs();
    Player.Home();
    Note(TEXT("已收起试件，背包和作品保留"));
}

void FMechBench::RemoveStop()
{
    if(auto* A=Obstruction.Get())A->Destroy();
    Obstruction.Reset();
}

void FMechBench::ClearKit()
{
    RemoveStop();
    if(auto* Panel=Leaf.Get())
    {
        if(auto* Joint=Panel->Hinge.Get())Joint->BreakConstraint();
        Panel->Destroy();
    }
    Leaf.Reset();
    if(auto* A=Shaft.Get())A->Destroy();
    Shaft.Reset();
    if(auto* A=Frame.Get())A->Destroy();
    Frame.Reset();Post.Reset();
    Live=Separated=SampleValid=false;
}

bool FMechBench::Fixtures()
{
    using namespace Mech01;
    auto* A=Stand(Player.GetWorld(),FVector::ZeroVector);
    if(!A)return false;
    Frame=A;
    for(int S:{-1,1})
    {
        auto* Upright=Fixed(A,{0.,45.*S,41.},{9.,8.,82.},TEXT("M01Frame"),0,3+S);
        if(!Upright)return false;
        if(S==Side)Post=Upright;
        const uint32 Accent=(SideChosen&&Side==S)?Gilt:(FramePicked||Physical)?Teal:Ink;
        Face(Upright,{-4.55,0,0},{.10,4.2,75.},Accent);
        Face(Upright,{4.55,0,0},{.10,4.2,75.},Accent);
        // Two end stops fastened to the workstand. They are solid in both modes.
        Fixed(A,{18.,45.*S,7.},{36.,8.,14.},TEXT("M01Stop"),Ink);
        Face(A->GetRootComponent(),{19.,45.*S,14.08},{30.,4.,.16},Brass);
        if(Physical)
        {
            Fixed(A,{0.,35.5*S,2.55},{13.,18.,5.1},TEXT("M01Seat"),Ink,0,.012f);
            Fixed(A,{0.,35.5*S,80.1},{13.,18.,3.8},TEXT("M01Seat"),Ink,0,.012f);
            for(double Z:{2.55,80.1})Face(A->GetRootComponent(),{-6.56,35.5*S,Z},{.13,15.,1.2},Accent);
        }
        else
        {
            // On this side the turquoise witness marks identify the chosen
            // post only. The physical joint is created on confirmation.
            for(double Z:{13.,70.})
            {
                auto* Pad=Fixed(A,{0.,37.8*S,Z},{6.,8.,7.},TEXT("M01Frame"),Accent);
                if(!Pad)return false;
                Face(Pad,{-3.08,0.,0.},{.16,2.,3.5},Gilt);
            }
        }
    }
    if(!Fixed(A,{0.,0.,86.},{10.,98.,8.},TEXT("M01Frame"),0,8))return false;
    Face(A->GetRootComponent(),{-5.05,0.,86.},{.1,96.,5.},Ink);
    Face(A->GetRootComponent(),{-5.13,0.,86.},{.08,38.,.9},Gilt);
    for(const int S:{-1,1})
    {
        Face(A->GetRootComponent(),{-5.14,Seat*S,86.},{.1,6.,4.3},
             Side==S&&SideChosen?Gilt:Teal);
    }
    // Stop attached to the lintel on the closing side.
    Fixed(A,{-3.75,-Side*20.,77.},{3.,7.,10.},TEXT("M01Stop"),Brass);
    return Post.IsValid();
}

bool FMechBench::FitPin()
{
    using namespace Mech01;
    if(!Physical||!Pin)return true;
    AActor* A=Stand(Player.GetWorld(),SideAt(Pin,41.5));
    if(!A)return false;
    Shaft=A;
    auto* Core=NewObject<UCapsuleComponent>(A);
    Configure(Core,false,TEXT("M01Axle"),.009f);
    Core->SetupAttachment(A->GetRootComponent());
    Core->InitCapsuleSize(float(PinRadius*Unit),float(40.5*Unit));
    Core->RegisterComponent();
    RoundBar(Core,FVector::ZeroVector,PinRadius,77.,Gilt);
    return Core->IsRegistered()&&Core->IsPhysicsCollisionEnabled();
}

bool FMechBench::MakeLeaf()
{
    using namespace Mech01;
    auto* A=Player.GetWorld()->SpawnActor<AMechLeaf>();
    if(!A)return false;
    Leaf=A;
    auto* Panel=NewObject<UProceduralMeshComponent>(A);
    if(!A->SetRootComponent(Panel))return false;
    A->Hull=Panel;
    Configure(Panel,true,TEXT("M01Leaf"),.18f);
    Panel->SetRelativeLocationAndRotation(World(DoorCenter),Basis);
    Panel->bUseComplexAsSimpleCollision=false;
    Panel->bUseAsyncCooking=false;
    TArray<TArray<FVector>> Shapes;
    // A second, U-shaped leaf reuses both mounting methods. The opening
    // is empty in the cooked collision as well as the wood mesh. The loose
    // parts of the moving leaf all belong to a single compound body.
    auto Wood=[&](FVector At,FVector Size,int Board)
    {
        BoxVertices(Shapes,At,Size);
        return Face(Panel,At,Size,0,Board)!=nullptr;
    };
    if(!Hatch)
    {
        if(!Wood(FVector::ZeroVector,DoorSize,5))return false;
    }
    else
    {
        const double Width=(DoorSize.Y-CutWidth)*.5;
        const FVector Rail(DoorSize.X,DoorSize.Y,DoorSize.Z-CutHeight);
        if(!Wood({0.,0.,CutHeight*.5},Rail,5))return false;
        for(double Sign:{-1.,1.})
            if(!Wood({0.,Sign*(CutWidth+Width)*.5,-Rail.Z*.5},{DoorSize.X,Width,CutHeight},Sign<0.?2:4))return false;
    }
    if(Physical)
    {
        if(Lower)Sleeve(Shapes,Panel,Lower,LowerZ,Teal);
        if(Upper)Sleeve(Shapes,Panel,Upper,UpperZ,Teal);
    }
    // Both handle pads have their own contact shape.
    for(const double S:{-1.,1.})
    {
        const FVector Knob(S*3.25,-Side*20.,-1.5);
        const FVector Size(2.5,3.8,7.);
        BoxVertices(Shapes,Knob,Size);
        Face(Panel,Knob,Size,Gilt);
    }
    if(Trace)for(const auto& Shape:Shapes)
        A->AuditBoxes.Add(FBox(Shape[0]/Unit,Shape[7]/Unit));
    Panel->SetCollisionConvexMeshes(Shapes);
    Panel->BodyInstance.SetPositionSolverIterationCount(24);
    Panel->BodyInstance.SetVelocitySolverIterationCount(8);
    Panel->SetNotifyRigidBodyCollision(true);
    Panel->SetLinearDamping(.65f);
    Panel->SetAngularDamping(2.05f);
    Panel->SetUseCCD(true);
    double Volume=DoorSize.X*DoorSize.Y*DoorSize.Z+2.*(2.5*3.8*7.);
    if(Hatch)Volume-=DoorSize.X*CutWidth*CutHeight;
    if(Physical)
        Volume+=((Lower?1:0)+(Upper?1:0))*(40.*(Outer*Outer-Bore*Bore)+(Seat-Outer-26.)*4.*7.);
    Panel->BodyInstance.SetMassOverride(float(.6*Volume),true);
    Panel->RegisterComponent();
    if(!Panel->IsRegistered()||!Panel->BodyInstance.IsValidBodyInstance()||
       !Panel->GetBodySetup()||Panel->GetBodySetup()->AggGeom.ConvexElems.Num()!=Shapes.Num()||
       !Panel->IsPhysicsCollisionEnabled()||Panel->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block)
        return false;

    // Thin painted inlays sit on the panel. The kit never lends a collision
    // surface or material quota to the normal construction ledger.
    for(double S:{-1.,1.})
    {
        const double X=S*2.04;
        const uint32 Band=(LeafPicked||Physical)?Blue:Ink;
        for(double I:{-1.,1.})
        {
            Face(Panel,{X,I*23.75,0.},{.08,4.5,71.},Band);
            for(double Z:{-32.,10.,32.})Face(Panel,{X*1.02,I*23.75,Z},{.09,1.2,1.2},Gilt);
        }
        Face(Panel,{X,0.,33.},{.08,43.,5.},Band);
        if(Hatch)
        {
            Face(Panel,{X,0.,1.},{.08,29.,3.},Band);
            Face(Panel,{X*1.02,0.,1.},{.09,20.,.7},Gilt);
            for(double I:{-1.,1.})
            {
                Face(Panel,{X,I*12.75,-18.},{.08,3.5,35.},Band);
                Face(Panel,{X,I*18.,-33.},{.08,7.,5.},Band);
                Face(Panel,{X,I*18.,-15.},{.08,.62,24.},Brass);
            }
        }
        else
        {
            Face(Panel,{X,0.,-33.},{.08,43.,5.},Band);
            for(double Y:{-12.,-4.,4.,12.})Face(Panel,{X,Y,-10.5},{.08,.42,35.},Dark);
        }
        Face(Panel,{X,0.,11.},{.08,43.,1.7},Band);
        Face(Panel,{X,0.,13.},{.08,41.,.55},Brass);
        Face(Panel,{X*1.03,0.,22.},{.08,9.,9.},Band,0,FQuat(FVector::ForwardVector,PI*.25));
        Face(Panel,{X*1.06,0.,22.},{.08,4.1,4.1},Gilt,0,FQuat(FVector::ForwardVector,PI*.25));
    }
    UE_LOG(LogTemp,Display,TEXT("MechShape frame=%llu count=%d panel=4,52,71 hatch=%d bore=%.3f pin=%.3f mass=%.5f pawn=%d query=%d physics=%d ccd=%d"),
        GFrameCounter,Shapes.Num(),int(Hatch),Bore,PinRadius,Volume*.6,int(Panel->GetCollisionResponseToChannel(ECC_Pawn)),
        int(Panel->IsQueryCollisionEnabled()),int(Panel->IsPhysicsCollisionEnabled()),int(Panel->BodyInstance.bUseCCD));
    return true;
}

bool FMechBench::Rebuild(bool WithBlock)
{
    ClearKit();
    KickCount=0;PeakAngle=PeakRunout=WorstBlock=WorstPawn=KickPeak=0.;
    BlockStart=0;HasCrossed=Crossing=HatchCross=ViaHatch=false;
    SweepSamples=0;LastKick=-5.;
    Values=FMechReading();
    if(!Fixtures()||!FitPin()||!MakeLeaf()||(WithBlock&&!AddStop()))
    {
        ClearKit();
        Note(TEXT("试件创建未完成，按 Esc 退出"));
        UE_LOG(LogTemp,Error,TEXT("Mech01 fixture creation failed"));
        return false;
    }
    ReadState();
    Log(TEXT("Jig"));
    return true;
}

bool FMechBench::AddStop()
{
    using namespace Mech01;
    const FVector Point=BlockAt(StopIndex);
    if(!FreeOfPlayer(Point,BlockSize))
    {
        Note(TEXT("你站在挡木位置，先退一步"));
        return false;
    }
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MechBlock),false,&Player);
    const auto Shape=FCollisionShape::MakeBox((BlockSize*.5-FVector(.018))*Unit);
    if(Player.GetWorld()->OverlapBlockingTestByChannel(World(Point),Basis,ECC_Visibility,Shape,Query))
    {
        Note(TEXT("放置处有物体，先合门或换一个位置"));
        return false;
    }
    AActor* A=Stand(Player.GetWorld(),Point);
    if(!A)return false;
    Obstruction=A;
    BlockStart=Leaf.IsValid()?Leaf->HitCounts[Timber]:0;
    if(!Fixed(A,FVector::ZeroVector,BlockSize,TEXT("M01Block"),0,6))
    {
        RemoveStop();return false;
    }
    // Painted end grain and warning bands stay within a fraction of a millimetre.
    for(double X:{-6.06,6.06})
    {
        Face(A->GetRootComponent(),{X,0.,7.},{.12,13.,4.},Fire);
        Face(A->GetRootComponent(),{X,0.,2.6},{.12,13.,1.4},Red);
    }
    Face(A->GetRootComponent(),{0.,0.,14.05},{12.,13.,.1},Fire);
    Face(A->GetRootComponent(),{0.,0.,14.13},{2.,10.,.1},Cream);
    return true;
}

bool FMechBench::Release()
{
    using namespace Mech01;
    auto* Obj=Leaf.Get();
    if(!Obj||!Obj->Hull.IsValid()||!Post.IsValid()||Live)return false;
    if(!Physical&&(!FramePicked||!LeafPicked||!SideChosen))
    {
        Note(TEXT("选好框与板，再用 ← → 指定铰接侧"));
        return false;
    }
    auto* Body=Obj->Hull.Get();
    if(!FreeOfPlayer(DoorCenter,DoorSize+FVector(4.,18.,4.)))
    {
        Note(TEXT("人太靠近门板，按 H 回到观察点"));
        return false;
    }
    Body->SetSimulatePhysics(true);
    if(!Body->IsSimulatingPhysics())return false;
    Body->SetPhysicsMaxAngularVelocityInRadians(7.f);
    if(!Physical)
    {
        // Constrain local twist X along world +Z. No motor, servo,
        // projection, angular target or disabled neighbour collisions.
        auto* Link=NewObject<UPhysicsConstraintComponent>(Obj);
        Link->SetWorldLocationAndRotation(World(SideAt(Side,DoorCenter.Z)),
            FQuat::FindBetweenNormals(FVector::ForwardVector,FVector::UpVector));
        Link->SetLinearXLimit(LCM_Locked,0);
        Link->SetLinearYLimit(LCM_Locked,0);
        Link->SetLinearZLimit(LCM_Locked,0);
        Link->SetAngularSwing1Limit(ACM_Locked,0);
        Link->SetAngularSwing2Limit(ACM_Locked,0);
        Link->SetAngularTwistLimit(ACM_Free,0);
        Link->SetDisableCollision(false);
        Link->SetProjectionEnabled(false);
        Link->RegisterComponent();
        Link->SetConstrainedComponents(Body,NAME_None,Post.Get(),NAME_None);
        Obj->Hinge=Link;
    }
    Live=true;
    Body->WakeRigidBody();
    ReadState();
    Log(TEXT("Release"));
    if(Physical&&!Values.Paired)Note(TEXT("支承未对齐，已放开门板，观察它怎样移动"),2.5f);
    else Note(Physical?TEXT("工夹已松开 · 只由零件接触限位"):TEXT("已建立竖直转动关节 · F 轻推"));
    return true;
}

void FMechBench::Push(bool Opening)
{
    using namespace Mech01;
    auto* Obj=Leaf.Get();
    if(!Live||!Obj||!Obj->Hull.IsValid())
    {
        Note(TEXT("先按 Enter 让门板离开工夹"));
        return;
    }
    auto* Door=Obj->Hull.Get();
    UWorld* W=Player.GetWorld();
    if(W->GetTimeSeconds()-LastKick<.28)return;
    if(!Door->IsSimulatingPhysics())return;
    const auto T=Door->GetComponentTransform();
    const FVector Point=T.TransformPosition(FVector(Opening?-4.5:4.5,-20.*Side,-1.5)*Unit);
    if((T.GetLocation()-World(DoorCenter)).Size()>220.*Unit)
    {
        Note(TEXT("门板已离开试台，按 R 重新装夹"));
        return;
    }
    // J applied at the handle rather than a rotation target. Same impulse
    // per unit mass in both experiments. A disconnected panel can translate.
    const FVector J=T.GetUnitAxis(EAxis::X)*(Door->GetMass()*Unit*(Opening?142.:-124.));
    Door->WakeRigidBody();
    Door->AddImpulseAtLocation(J,Point);
    LastKick=W->GetTimeSeconds();++KickCount;
    KickPeak=Values.Swing;
    BlockStart=Obj->HitCounts[Timber];
    ReadState();
    UE_LOG(LogTemp,Display,TEXT("MechKick frame=%llu n=%d open=%d point=%s j=%s m=%.6f"),GFrameCounter,
        KickCount,int(Opening),*Vec(Point/Unit),*Vec(J),Door->GetMass());
    Log(Opening?TEXT("Push"):TEXT("Pull"));
    Message.Reset();
}

void FMechBench::Detach()
{
    auto* Obj=Leaf.Get();
    if(!Live||!Obj||!Obj->Hull.IsValid())return;
    if(Physical)
    {
        if(auto* A=Shaft.Get())A->Destroy();
        Shaft.Reset();
        Pin=0;
    }
    else if(auto* Link=Obj->Hinge.Get())
    {
        Link->BreakConstraint();
        Link->DestroyComponent();
        Obj->Hinge.Reset();
    }
    Separated=true;
    Obj->Hull->WakeRigidBody();
    Note(Physical?TEXT("已拔出轴销 · 再推一次，观察门板偏移"):TEXT("已拆掉关节 · 门板成为自由刚体"));
    ReadState();Log(TEXT("Detach"));
}


bool FMechBench::Press(FKey K)
{
    using namespace Mech01;
    if(!Running)
    {
        if(K!=EKeys::H||Player.UI->Context()!=Room::Bare||Player.UI->Display.Busy())return false;
        Enter();
        return true;
    }
    if(K==EKeys::Escape){Leave();return true;}
    if(K==EKeys::H)
    {
        if(ToStart()){Note(TEXT("已回到观察点，试件保持原状"));Log(TEXT("Return"));}
        return true;
    }
    if(K==EKeys::V)
    {
        View=(View+1)%3;
        Note(View==0?TEXT("工作台视角 · 鼠标环绕"):View==1?TEXT("从门后看挡木 · 右上图始终以门前为准"):TEXT("回到玩家视角 · Home 切换人称"));
        Log(TEXT("Camera"));return true;
    }
    if(K==EKeys::Z)
    {
        Player.RequestedScale=(Player.GetBodyScale()>.026?SmallHeight:RackHeight)/1730.;
        Note(Player.RequestedScale<.025?(Hatch&&!Values.Open?TEXT("缩至 34.6 mm · W 穿过小门洞"):
             TEXT("缩至 34.6 mm · 开门后按 W 穿过")):TEXT("长至 86.5 mm，遇到门框会停止"));
        Log(TEXT("Scale"));return true;
    }
    if(K==EKeys::B)
    {
        if(Obstruction.IsValid())
        {
            RemoveStop();
            if(Leaf.IsValid()&&Leaf->Hull.IsValid()&&Live)Leaf->Hull->WakeRigidBody();
            Note(TEXT("已撤下挡木 · 仍需再推门"));
            ReadState();Log(TEXT("Unblock"));
        }
        else if(AddStop())
        {
            Note(TEXT("挡木放在门后 · 推门试试"));
            ReadState();Log(TEXT("Block"));
        }
        else Log(TEXT("BlockRefused"));
        return true;
    }
    if(K==EKeys::J)
    {
        if(Obstruction.IsValid()){Note(TEXT("先用 B 拿起挡木，再换位置"));return true;}
        StopIndex=(StopIndex+1)%UE_ARRAY_COUNT(StopXs);
        Note(FString::Printf(TEXT("待放挡木 · 门后 %.0f mm  %s"),StopXs[StopIndex],StopIndex==3?TEXT("在门扇外"):TEXT("")));
        Log(TEXT("Slot"));return true;
    }
    if(K==EKeys::F||K==EKeys::G||K==EKeys::LeftMouseButton||K==EKeys::RightMouseButton)
    {
        if(!Live&&!Physical&&(K==EKeys::LeftMouseButton||K==EKeys::RightMouseButton))
        {
            K=K==EKeys::LeftMouseButton?EKeys::One:EKeys::Two;
        }
        else {Push(K==EKeys::F||K==EKeys::LeftMouseButton);return true;}
    }
    if(K==EKeys::BackSpace)
    {
        if(Live)Detach();
        else Note(TEXT("调试中可再次按部件编号取下它"));
        return true;
    }
    if(K==EKeys::Enter)
    {
        if(Live)Note(TEXT("按 F 推、G 拉。要改装请先按 R 重新装夹"));
        else Release();
        return true;
    }
    const bool ModeKey=K==EKeys::Tab;
    const bool RigKey=ModeKey||K==EKeys::R||K==EKeys::C;
    const bool PartKey=K==EKeys::One||K==EKeys::Two||K==EKeys::Three||K==EKeys::Four||K==EKeys::Left||K==EKeys::Right;
    if(!RigKey&&!PartKey)return false;
    if(Live&&!RigKey)
    {
        Note(TEXT("先按 R 重新装夹，再换板或改轴位"));
        return true;
    }
    if(!FreeOfPlayer(DoorCenter,FVector(25.,102.,95.)))
    {
        Note(TEXT("请离开门洞或按 H 回观察点，再改装"));
        return true;
    }
    const bool Keep=Obstruction.IsValid()&&!ModeKey&&K!=EKeys::C;
    if(ModeKey||K==EKeys::C)
    {
        if(ModeKey)Physical=!Physical;
        Lower=Upper=Pin=0;Cursor=Side=-1;
        FramePicked=LeafPicked=SideChosen=false;
        if(!ModeKey)Hatch=false;
        Note(Physical?TEXT("亲手安放轴套和轴销，再松开工夹"):TEXT("选门框、门板和转轴位置"));
    }
    else if(K==EKeys::R)Note(TEXT("重新装夹 · 保留当前零件和挡木"));
    else if(K==EKeys::Four)
    {
        Hatch=!Hatch;
        Note(Hatch?TEXT("换上小门洞板 · 净宽 22 mm，高 41 mm"):TEXT("换回整板 · 轴位与装件保持不变"));
    }
    else if(K==EKeys::Left||K==EKeys::Right)
    {
        Cursor=K==EKeys::Left?-1:1;SideChosen=true;
        Note(FString(Hand(Cursor))+(Physical?TEXT("侧装配位 · 编号键放入或取下"):TEXT("侧竖轴 · 等待连接")));
        // Moving the placement cursor alone cannot move an existing sleeve,
        // swap the handle, change the closing stop or alter the physics.
        if(Physical){Log(TEXT("Cursor"));return true;}
        Side=Cursor;
    }
    else if(Physical)
    {
        int& Piece=K==EKeys::One?Lower:K==EKeys::Two?Upper:Pin;
        Piece=Piece==Cursor?0:Cursor;SideChosen=true;
        Side=Lower&&Lower==Upper?Lower:Pin&&(Lower==Pin||Upper==Pin)?Pin:
             Lower?Lower:Upper?Upper:Pin?Pin:Cursor;
        const FString Label=K==EKeys::One?TEXT("下轴套"):K==EKeys::Two?TEXT("上轴套"):TEXT("轴销");
        Note((Piece?FString(TEXT("装入"))+Hand(Cursor)+TEXT("侧"):FString(TEXT("取下")))+Label);
    }
    else if(K==EKeys::One) {FramePicked=!FramePicked; Note(FramePicked?TEXT("选中门框"):TEXT("取消门框")); }
    else if(K==EKeys::Two) {LeafPicked=!LeafPicked; Note(LeafPicked?TEXT("选中门板"):TEXT("取消门板")); }
    else {Note(TEXT("用 ← 或 → 指定竖轴"));return true;}
    if(!Rebuild(Keep))Leave();
    return true;
}

bool FMechBench::Filter(const FString& Action) const
{
    if(!Running)return false;
    // No editor, imported prop, slot, save/undo or inventory commands can
    // acquire the temporary objects. Existing locomotion remains in charge.
    return !(Action==TEXT("Front")||Action==TEXT("Back")||Action==TEXT("Left")||
        Action==TEXT("Right")||Action==TEXT("Jump")||Action==TEXT("Shrink")||Action==TEXT("Grow")||
        Action==TEXT("Tenth")||Action==TEXT("Half")||Action==TEXT("Square")||Action==TEXT("YawL")||
        Action==TEXT("YawR")||Action==TEXT("PitchU")||Action==TEXT("PitchD")||Action==TEXT("Hide")||
        Action==TEXT("Perspective")||Action==TEXT("Closer")||Action==TEXT("Farther")||Action==TEXT("Shoulder"));
}

void FMechBench::ReadState()
{
    using namespace Mech01;
    auto* Obj=Leaf.Get();
    if(!Obj||!Obj->Hull.IsValid())return;
    auto* Body=Obj->Hull.Get();
    const FTransform T=Body->GetComponentTransform();
    const FQuat Q=Basis.Inverse()*T.GetRotation();
    const FVector Target=World(SideAt(Side,DoorCenter.Z));
    const FVector Actual=T.TransformPosition(FVector(0.,Seat*Side,0.)*Unit);
    auto BoreCenter=[&](int S,double Z)
    {
        return S?T.TransformPosition((SideAt(S,Z)-DoorCenter)*Unit)/Unit:FVector::ZeroVector;
    };
    Values.Mechanical=Physical;
    Values.Released=Live;Values.Hatch=Hatch;Values.Side=Side;
    Values.Passed=HasCrossed;Values.ThroughHatch=ViaHatch;
    Values.CenterMM=T.GetLocation()/Unit;
    Values.LeafRotation=T.GetRotation();
    Values.AxisMM=Target/Unit;
    Values.LowerMM=BoreCenter(Lower,LowerZ);
    Values.UpperMM=BoreCenter(Upper,UpperZ);
    Values.PinMM=Pin?World(SideAt(Pin,DoorCenter.Z))/Unit:FVector::ZeroVector;
    Values.PinSide=Pin;Values.LowerSide=Lower;Values.UpperSide=Upper;
    Values.LiveJoint=Obj->Hinge.IsValid()&&Obj->Hinge->ConstraintInstance.IsValidConstraintInstance()&&!Obj->Hinge->IsBroken();
    // Test the true stem line at both ends of each hollow sleeve. A
    // misplaced pin is still a collider. A cursor setting is never a joint.
    auto Captured=[&](int Slot,double Z)
    {
        if(!Slot||!Pin||!Shaft.IsValid())return false;
        const FVector P=T.InverseTransformPosition(Values.PinMM*Unit)/Unit;
        const FVector D=T.InverseTransformVectorNoScale(FVector::UpVector);
        if(FMath::Abs(D.Z)<.1)return false;
        const FVector BoreLocal=SideAt(Slot,Z)-DoorCenter;
        for(double End:{-5.,5.})
        {
            const double Axial=(BoreLocal.Z+End-P.Z)/D.Z;
            const FVector Offset=P+D*Axial-BoreLocal;
            if(FMath::Abs(Axial)>37.55||FMath::Max(FMath::Abs(Offset.X),FMath::Abs(Offset.Y))>Play+.13)return false;
        }
        return true;
    };
    Values.Engaged=int(Captured(Lower,LowerZ))+2*int(Captured(Upper,UpperZ));
    Values.Paired=Physical?Values.Engaged==3:Values.LiveJoint;
    Values.Swing=FRotator::NormalizeAxis(Q.Rotator().Yaw*Side);
    Values.Rate=Live?Body->GetPhysicsAngularVelocityInDegrees().Z*Side:0.;
    Values.Runout=FVector::Dist2D(Actual,Target)/Unit;
    Values.Tilt=FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Q.GetAxisZ().Z,-1.,1.)));
    Values.HasBlock=Obstruction.IsValid();
    Values.BlockMM=Values.HasBlock?World(BlockAt(StopIndex))/Unit:FVector::ZeroVector;
    Values.ContactMM=Obj->LastPoint/Unit;
    Values.SinceJig=Obj->Touches;Values.Contacts=0;
    const double Now=Player.GetWorld()->GetTimeSeconds();
    for(int I=0;I<6;++I)
    {
        Values.ContactByKindMM[I]=Obj->HitPoints[I]/Unit;
        if(Obj->HitCounts[I]&&Now-Obj->Recent[I]<.12)Values.Contacts|=1u<<I;
    }
    // A hit can be followed by recoil and sleep. Keep its consequence
    // separate from the short-lived contact bits until the next attempt.
    Values.Blocked=Values.HasBlock&&Obj->HitCounts[Timber]>BlockStart;
    Values.Open=Live&&Values.Paired&&Values.Swing>=65.&&Values.Tilt<7.&&Values.Runout<3.;
    if(Live)
    {
        KickPeak=FMath::Max(KickPeak,Values.Swing);
        PeakAngle=FMath::Max(PeakAngle,Values.Swing);
        PeakRunout=FMath::Max(PeakRunout,Values.Runout);
    }
}

void FMechBench::Log(const TCHAR* Why) const
{
    using namespace Mech01;
    const auto* Obj=Leaf.Get();
    if(!Obj||!Obj->Hull.IsValid())return;
    const auto* Panel=Obj->Hull.Get();
    const auto* C=Player.GetCapsuleComponent();
    const FVector Foot=Local(C->GetComponentLocation()-FVector::UpVector*C->GetScaledCapsuleHalfHeight());
    const auto& S=Values;
    UE_LOG(LogTemp,Display,TEXT("Mech01 op=%s frame=%llu mode=%s framePick=%d panelPick=%d side=%d lower=%d upper=%d pin=%d live=%d pair=%d joint=%d angle=%.5f rate=%.5f high=%.5f drift=%.5f maxDrift=%.5f tilt=%.4f center=%s pivot=%s axle=%s low=%s up=%s block=%d slot=%.0f stop=%s stopHit=%u pawnHit=%u axleHit=%u baseHit=%u limitHit=%u contact=%s crossed=%d feet=%s height=%.5f grounded=%d object=%d sim=%d pawn=%d pawnSim=%d stock=%lld count=%d removed=%llu samples=%d maxBlock=%.5f maxPawn=%.5f cursor=%d engaged=%d hatch=%d viaHatch=%d recent=%u ever=%u blocked=%d open=%d kickPeak=%.5f woodAt=%s pawnAt=%s seconds=%.6f"),
        Why,GFrameCounter,Physical?TEXT("Parts"):TEXT("Simple"),int(FramePicked),int(LeafPicked),Side,Lower,Upper,Pin,int(Live),int(S.Paired),int(S.LiveJoint),
        S.Swing,S.Rate,PeakAngle,S.Runout,PeakRunout,S.Tilt,*Vec(S.CenterMM),*Vec(S.AxisMM),*Vec(S.PinMM),*Vec(S.LowerMM),*Vec(S.UpperMM),
        int(S.HasBlock),StopXs[StopIndex],*Vec(S.BlockMM),Obj->HitCounts[Timber],Obj->HitCounts[Pawn],Obj->HitCounts[Spindle],Obj->HitCounts[Base],Obj->HitCounts[EndStop],
        *Vec(S.ContactMM),int(HasCrossed),*Vec(Foot),1730.*Player.GetBodyScale(),int(Player.GetCharacterMovement()->IsMovingOnGround()),
        int(Panel->GetUniqueID()),int(Panel->IsSimulatingPhysics()),int(Panel->GetCollisionResponseToChannel(ECC_Pawn)),int(C->IsPhysicsCollisionEnabled()),
        Player.Builder.BalanceMM3,Player.Builder.Count,Player.Builder.Removed,SweepSamples,WorstBlock,WorstPawn,
        Cursor,S.Engaged,int(Hatch),int(ViaHatch),S.Contacts,S.SinceJig,int(S.Blocked),int(S.Open),KickPeak,
        *Vec(S.ContactByKindMM[Timber]),*Vec(S.ContactByKindMM[Pawn]),double(Player.GetWorld()->GetTimeSeconds()));
}

void FMechBench::Step(float Dt)
{
    using namespace Mech01;
    if(!Running||!Leaf.IsValid())return;
    ReadState();
    if(Trace&&Live)AuditSweeps();
    const auto* Capsule=Player.GetCapsuleComponent();
    const FVector Feet=Local(Player.GetActorLocation()-FVector::UpVector*Capsule->GetScaledCapsuleHalfHeight());
    const double Radius=Capsule->GetScaledCapsuleRadius()/Unit;
    const double Height=2.*Capsule->GetScaledCapsuleHalfHeight()/Unit;
    const bool InDoorway=FMath::Abs(Feet.Y)+Radius<DoorSize.Y*.5&&Feet.Z<3.&&Feet.Z>-.8;
    if(!InDoorway||Feet.X<0.)Crossing=false;
    if(Live&&InDoorway&&PreviousFeet.X<0.&&Feet.X>=0.&&Values.Paired)
    {
        const FVector Foot=Leaf->Hull->GetComponentTransform().InverseTransformPosition(World(Feet))/Unit;
        HatchCross=Hatch&&FMath::Abs(Values.Swing)<4.&&FMath::Abs(Foot.Y)+Radius<CutWidth*.5+.1&&
            Foot.Z+Height<ClearHeight-DoorCenter.Z+.2;
        Crossing=HatchCross||Values.Open;
    }
    // Do not count a nose at the threshold or movement around a post.
    if(Crossing&&Feet.X>Radius+DoorSize.X*.5)
    {
        Crossing=false;HasCrossed=true;ViaHatch=HatchCross;
        Values.Passed=true;Values.ThroughHatch=ViaHatch;
        Note(ViaHatch?TEXT("穿过小门洞 · 大门仍然合着"):TEXT("已穿过门洞 · H 回到门前"),2.);
        Log(ViaHatch?TEXT("HatchCross"):TEXT("Cross"));
    }
    PreviousFeet=Feet;
    if(Trace&&GFrameCounter%5==0)Log(TEXT("Sample"));
    if(!Player.Builder.LockedQA()||StartStock!=Player.Builder.BalanceMM3||
        Player.Builder.Removed!=StartRemoved||Player.Builder.Count!=StartCount)
    {
        UE_LOG(LogTemp,Error,TEXT("Mech01 unexpected ledger change"));
        Leave();return;
    }
    if(Feet.Z< -30.||Feet.Size2D()>300.)
    {
        Note(TEXT("已离开试台范围，回到门前"),2.);
        if(!ToStart())Leave();
    }
}

void FMechBench::Camera(FMinimalViewInfo& Camera) const
{
    using namespace Mech01;
    if(!Running||View==2)return;
    const FRotator Look=Player.GetControlRotation().GetNormalized();
    // Look back from the far side, above the wood. The bottom corner of
    // the leaf and the obstacle stay visible together under the lintel.
    const double Pitch=View==1?-52.:FMath::Clamp(Look.Pitch,-73.,-9.);
    const FRotator R(Pitch,Look.Yaw+(View==1?180.:0.),0.);
    const FVector Center=World(View==1?FVector(17.,0.,35.):FVector(5.,0.,42.));
    const FVector Offset=-R.Vector()*(View==1?230.:206.)*Unit;
    const FVector Target=Center+Offset;
    // The view stays in the reserved tabletop area. Only shorten for real
    // scene obstructions; the kit itself and the player are intentionally seen.
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MechCamera),false,&Player);
    for(auto* Skip:{Frame.Get(),Shaft.Get(),Obstruction.Get(),static_cast<AActor*>(Leaf.Get())})
        if(Skip)Query.AddIgnoredActor(Skip);
    FHitResult Hit;
    const bool Limit=Player.GetWorld()->SweepSingleByChannel(Hit,Center,Target,FQuat::Identity,ECC_Visibility,
        FCollisionShape::MakeSphere(float(2.*Unit)),Query);
    Camera.Location=Limit?Center+Offset*FMath::Max(0.,double(Hit.Time)-.01):Target;
    Camera.Rotation=R;
    Camera.FOV=View==1?57.f:56.f;
    Camera.PerspectiveNearClipPlane=1.6f;
}


// Separate, observational audit. These functions never write a transform.
// They sample the entire interval between two observed rigid poses, not just
// the command and its final angle. Actual impacts still come from Chaos.
namespace MechAudit
{
    double BoxGap(FVector Delta,const FQuat& Rotation,const FVector& A,const FVector& B)
    {
        const FVector U[]={Rotation.GetAxisX(),Rotation.GetAxisY(),Rotation.GetAxisZ()};
        const FVector V[]={FVector::ForwardVector,FVector::RightVector,FVector::UpVector};
        double Gap=-1.e10;
        auto Axis=[&](FVector N)
        {
            if(!N.Normalize(1.e-12))return;
            Gap=FMath::Max(Gap,FMath::Abs(Delta.Dot(N))-B.Dot(N.GetAbs())-A.Dot(Rotation.UnrotateVector(N).GetAbs()));
        };
        for(int I=0;I<3;++I){Axis(U[I]);Axis(V[I]);for(int J=0;J<3;++J)Axis(U[I].Cross(V[J]));}
        return Gap;
    }
    double CapsuleGap(const FTransform& T,const FVector& Center,double R,double Half,const FBox& B)
    {
        const FVector P=T.InverseTransformPosition(Center);
        const FVector Segment=T.InverseTransformVectorNoScale(FVector::UpVector)*FMath::Max(0.,Half-R);
        // Squared distance from the centre line to a box is convex. Search
        // the entire segment, including its caps, not only head and feet.
        auto Sq=[&](double T0){return B.ComputeSquaredDistanceToPoint(P+Segment*T0);};
        double Min=-1.,Max=1.;
        for(int I=0;I<21;++I)
        {
            const double A=(2.*Min+Max)/3.,Z=(2.*Max+Min)/3.;
            if(Sq(A)<Sq(Z))Max=Z;else Min=A;
        }
        return FMath::Sqrt(FMath::Min3(Sq(-1.),Sq(1.),Sq((Min+Max)*.5)))-R;
    }
}
void FMechBench::AuditSweeps()
{
    using namespace Mech01;
    const auto* C=Player.GetCapsuleComponent();
    const double R=C->GetScaledCapsuleRadius()/Unit,H=C->GetScaledCapsuleHalfHeight()/Unit;
    const FVector Center=Local(C->GetComponentLocation());
    const FTransform Now(Basis.Inverse()*Leaf->Hull->GetComponentQuat(),Local(Leaf->Hull->GetComponentLocation()));
    if(SampleValid)
    {
        // The outer corner of either sleeve is within 55 mm of the
        // panel origin. Bound the travel of the whole compound body.
        const double Arc=Now.GetRotation().AngularDistance(PreviousPanel.GetRotation())*55.;
        const double Step=Arc+FVector::Dist(Now.GetLocation(),PreviousPanel.GetLocation())+
            FVector::Dist(Center,PreviousFeet+FVector::UpVector*PreviousHalf)+FMath::Abs(H-PreviousHalf);
        const int N=FMath::Clamp(FMath::CeilToInt(Step/.20),1,2048);
        for(int I=1;I<=N;++I)
        {
            const double F=double(I)/N;
            const FTransform Pose(FQuat::Slerp(PreviousPanel.GetRotation(),Now.GetRotation(),F).GetNormalized(),
                FMath::Lerp(PreviousPanel.GetLocation(),Now.GetLocation(),F));
            const FVector Actor=FMath::Lerp(PreviousFeet+FVector::UpVector*PreviousHalf,Center,F);
            const double Radius=FMath::Lerp(PreviousRadius,R,F);
            const double HalfHeight=FMath::Lerp(PreviousHalf,H,F);
            const bool Near=FVector::Dist2D(Actor,Pose.GetLocation())<Radius+55.;
            if(Near||Values.HasBlock)for(const FBox& Part:Leaf->AuditBoxes)
            {
                const FVector PartCenter=Pose.TransformPosition(Part.GetCenter());
                const FVector Half=Part.GetExtent();
                const double Bound=Half.Size();
                if(Values.HasBlock&&FVector::Dist(BlockAt(StopIndex),PartCenter)<Bound+BlockSize.Size()*.5)
                {
                    const double Gap=MechAudit::BoxGap(BlockAt(StopIndex)-PartCenter,Pose.GetRotation(),Half,BlockSize*.5);
                    WorstBlock=FMath::Max(WorstBlock,-Gap);
                }
                if(Near&&FVector::Dist2D(Actor,PartCenter)<Radius+Bound)
                {
                    const double Gap=MechAudit::CapsuleGap(Pose,Actor,Radius,HalfHeight,Part);
                    WorstPawn=FMath::Max(WorstPawn,-Gap);
                }
            }
            ++SweepSamples;
        }
    }
    SampleValid=true;PreviousPanel=Now;PreviousHalf=H;PreviousRadius=R;
}


void FMechBench::Paint(FRoomDraw& D) const
{
    using Room::Col;
    using Room::Pt;
    using Room::RGB;
    const Col Paper=Room::Cream,Sub=RGB(0xb4cbc9),Honey=Room::Gold,Green=Room::Jade,
        Orange=Room::Coral,Hair=RGB(0x375451),Ground=RGB(0x0e2426,.941f),Well=RGB(0x1b393c,.96f);
    const float W=D.W,H=D.H,X=24,Y=24;
    const double Now=FPlatformTime::Seconds();
    if(!Running)
    {
        if(Player.UI->Context()==Room::Bare&&!Player.UI->Display.Busy())
        {
            D.Round(D.MX-172,23,344,43,11,Ground);
            D.Round(D.MX-159,31,32,27,5,Honey);
            D.Text(TEXT("H"),D.MX-143,44,16,Room::Dark);
            D.Left(ToastUntil>Now?Message:TEXT("前往寝室桌面  ·  单轴门试验"),D.MX-113,44,17,Paper,277);
        }
        return;
    }
    if(!Leaf.IsValid())return;
    const auto& S=Values;
    const bool Detached=Separated||S.Runout>3.||S.Tilt>8.||(!S.Paired&&Live);
    const bool OneBearing=Live&&Physical&&(S.Engaged==1||S.Engaged==2);
    const bool Small=Player.GetBodyScale()*1730.<=Mech01::ClearHeight-1.;
    const int Highlight=Physical&&!Live?Cursor:Side;
    const auto* Panel=Leaf.Get();
    const double SimTime=Player.GetWorld()->GetTimeSeconds();
    const bool Against=Panel->HitCounts[Mech01::Pawn]>0&&SimTime-Panel->Recent[Mech01::Pawn]<.41;
    const bool Blocked=S.Blocked;
    const Col State=Detached||Blocked||Against?Orange:S.Open?Green:Honey;
    const FString Motion=!Live?TEXT("装夹中"):OneBearing?TEXT("单套支承"):Detached?TEXT("未约束"):
        Against?TEXT("碰到角色"):Blocked?TEXT("挡木受阻"):FMath::Abs(S.Rate)>2.?TEXT("转动中"):
        S.Open?TEXT("门已打开"):FMath::Abs(S.Swing)<6.?TEXT("门已合上"):TEXT("已停稳");
    D.Round(X,Y,274,282,14,Ground);
    D.Left(TEXT("机械试台     /     01"),X+18,Y+23,15,Honey);
    D.Right(TEXT("Tab   切换"),X+256,Y+23,14,Sub);
    D.Left(Physical?TEXT("零件装配"):TEXT("简化连接"),X+18,Y+58,26,Paper);
    D.Right(Physical?TEXT("接触限位"):TEXT("单轴关节"),X+256,Y+59,15,Green);
    D.Rect(X+18,Y+82,238,1,Hair);
    auto Row=[&](int I,const FString& Key,const FString& Label,const FString& Value,bool Good)
    {
        const float Top=Y+96+I*35;
        D.Round(X+18,Top,40,26,5,Well);D.Text(Key,X+38,Top+13,15,Honey);
        D.Left(Label,X+69,Top+13,16,Paper);
        D.Right(Value,X+256,Top+13,15,Good?Green:Sub,113);
    };
    if(Physical)
    {
        Row(0,TEXT("1"),TEXT("下轴套"),Mech01::Hand(Lower),Lower!=0);
        Row(1,TEXT("2"),TEXT("上轴套"),Mech01::Hand(Upper),Upper!=0);
        Row(2,TEXT("3"),TEXT("轴销"),Mech01::Hand(Pin),Pin!=0);
    }
    else
    {
        Row(0,TEXT("1"),TEXT("门框"),FramePicked?TEXT("已选"):TEXT("未选"),FramePicked);
        Row(1,TEXT("2"),TEXT("门板"),LeafPicked?TEXT("已选"):TEXT("未选"),LeafPicked);
        Row(2,TEXT("← →"),TEXT("竖轴位置"),Mech01::Hand(SideChosen?Side:0),SideChosen);
    }
    Row(3,TEXT("4"),TEXT("换板"),Hatch?TEXT("小门洞板"):TEXT("整板"),Hatch);
    D.Rect(X+18,Y+238,238,1,Hair);
    if(!Live&&Physical)D.Left(FString(TEXT("← →    装配位    /    "))+Mech01::Hand(Cursor)+TEXT("侧"),X+18,Y+260,16,Honey);
    else D.Left(Live?(Physical?TEXT("Backspace    拔出轴销"):TEXT("Backspace    拆开关节")):TEXT("Enter    连接并松开工夹"),X+18,Y+260,16,Honey);
    const float R=W-240;
    D.Round(R,Y,216,282,14,Ground);
    D.Left(View==1?TEXT("门前示意"):TEXT("俯视"),R+17,Y+22,15,Sub);
    D.Right(Motion,R+198,Y+22,16,State);
    const float K=1.43f;
    auto Top=[&](FVector V){return Pt(R+108+V.Y*K,Y+153-V.X*K);};
    for(int i=-2;i<=2;++i)
    {
        D.Stroke(Top({-8.,i*20.,0.}),Top({80.,i*20.,0.}),Well,1);
        D.Stroke(Top({40.+i*20.,-56.,0.}),Top({40.+i*20.,56.,0.}),Well,1);
    }
    for(double Sign:{-1.,1.})
    {
        const Pt P=Top({0.,Sign*45.,0.});
        D.Round(P.X-6,P.Y-7,12,14,2,Sub);
    }
    const Pt Pivot=Top(Mech01::SideAt(Side,0.));
    for(int i=0;i<25;i+=2)
    {
        auto Ray=[&](double F){return Top(Mech01::SideAt(Side,0.)+
            FVector(58.5*FMath::Sin(F),-Side*58.5*FMath::Cos(F),0.));};
        D.Stroke(Ray(i*.068),Ray((i+1)*.068),Hair,1.6f);
    }
    const Pt Block=Top(Mech01::BlockAt(StopIndex));
    D.Frame(Block.X-9,Block.Y-8,18,16,2,S.HasBlock?Orange:Well,S.HasBlock?Orange:Hair);
    if(Panel->Hull.IsValid())
    {
        const auto T=Panel->Hull->GetComponentTransform();
        auto End=[&](double D0)
        {
            Pt Q=Top(Mech01::Local(T.TransformPosition(FVector(0,D0,0)*Mech01::Unit)));
            Q.X=FMath::Clamp(Q.X,double(R+11),double(R+205));Q.Y=FMath::Clamp(Q.Y,double(Y+42),double(Y+175));
            return Q;
        };
        D.Stroke(End(-26.),End(26.),Paper,5);
        const Pt P=End(-Side*19.);
        D.Round(P.X-2.5,P.Y-2.5,5,5,2.5f,Honey);
    }
    const FVector Feet=Mech01::Local(Player.GetActorLocation());
    if(Feet.X> -9.&&Feet.X<75.&&FMath::Abs(Feet.Y)<54.)
    {
        const Pt P=Top(Feet);
        D.Round(P.X-5,P.Y-5,10,10,5,Honey);
        D.Round(P.X-2,P.Y-2,4,4,2,Room::Dark);
    }
    if(Physical&&Pin&&Pin!=Side)
    {
        const Pt Wrong=Top(Mech01::SideAt(Pin,0.));
        D.Round(Wrong.X-5,Wrong.Y-5,10,10,5,Orange);
    }
    D.Round(Pivot.X-5,Pivot.Y-5,10,10,5,Detached?Orange:S.Paired?Green:Sub);
    D.Round(Pivot.X-2,Pivot.Y-2,4,4,2,Room::Dark);
    D.Rect(R+17,Y+181,182,1,Hair);
    D.Left(Detached?TEXT("偏轴"):TEXT("开度"),R+17,Y+202,14,Sub);
    D.Right(Detached?FString::Printf(TEXT("%.1f mm"),S.Runout):FString::Printf(TEXT("%.1f°"),S.Swing),R+198,Y+202,21,State,122);
    D.Left(TEXT("身高"),R+17,Y+229,14,Sub);
    D.Right(FString::Printf(TEXT("%.2f mm"),1730.*Player.GetBodyScale()),R+198,Y+229,15,Paper);
    D.Left(Physical?TEXT("穿轴"):TEXT("关节"),R+17,Y+256,14,Sub);
    const int Fits=(S.Engaged&1)+((S.Engaged>>1)&1);
    const FString Fit=Physical?FString::Printf(TEXT("%d / 2  轴套"),Fits):
        S.LiveJoint?FString(Mech01::Hand(Side))+TEXT("侧竖轴"):TEXT("未连接");
    D.Right(Fit,R+198,Y+256,15,S.Paired?Green:Detached?Orange:Sub);
    if(View!=2&&(!Live||!Detached))
    {
        auto Screen=[&](double Z)
        {
            auto Q=D.HUD.Project(Mech01::World(Mech01::SideAt(Highlight,Z)));
            return Pt(Q.X/D.S,Q.Y/D.S);
        };
        const auto A=Screen(5.),B=Screen(81.);
        if(SideChosen||Physical)
        {
            const auto Color=Physical?Honey:Green;
            for(int I=0;I<24;I+=2)
                D.Stroke(A+(B-A)*(double(I)/24.),A+(B-A)*(double(I+1)/24.),Color,1.45f);
            for(auto Q:{A,B})
            {
                D.Round(Q.X-5,Q.Y-5,10,10,5,Room::Dark);
                D.Round(Q.X-3,Q.Y-3,6,6,3,Color);
            }
        }
    }
    const float BarX=D.MX-433;
    D.Round(BarX,H-93,866,72,13,Ground);
    FString Guide=!Live?(Physical?TEXT("← → 选一侧，再按 1、2、3 装件。按相同编号可取下，Enter 松夹"):
        TEXT("1 选门框，2 选门板，← 或 → 选轴，Enter 连接")):
        Detached?TEXT("F 轻推，观察门板偏移。按 R 重新装夹，再调轴套或轴销"):
        Blocked?(View==0?TEXT("挡木拦住了门。V 看门后，B 撤木，再按 F 推开"):TEXT("挡木拦住了门。B 撤木，再按 F 推开")):
        Against?TEXT("门碰到了你，先退一步或按 H 回到门前"):
        HasCrossed?(ViaHatch?TEXT("已穿过小门洞。H 回到门前，再按 F 试大门"):TEXT("H  回门前      G  合门      B  放木，再按 F 轻推")):
        S.Open?(Small?TEXT("W  走过门洞      G  拉回      B  放下或撤走挡木"):
            TEXT("Z  缩小后按 W 穿门      G  拉回      B  放下或撤走挡木")):
        Hatch&&FMath::Abs(S.Swing)<6.?(Small?TEXT("W  穿过小门洞       F  推开大门"):
            TEXT("Z  缩小后按 W 穿小门洞，或按 F 推开大门")):
        TEXT("F / 左键 轻推    G / 右键 拉回    B 放下或撤掉挡木    J 换位置");
    if(ToastUntil>Now&&!Message.IsEmpty())Guide=Message;
    D.Text(Guide,D.MX,H-70,18,ToastUntil>Now?Honey:Paper,831);
    D.Text(FString::Printf(TEXT("B  挡木 %s %.0f mm   J  换位    R  重装    C  清空    V  %s    H  回门前    Esc  退出试台"),
        S.HasBlock?TEXT("已放"):TEXT("待放"),Mech01::StopXs[StopIndex],View==0?TEXT("看门后"):View==1?TEXT("跟随"):TEXT("全景")),
        D.MX,H-41,15,Sub,835);
}

