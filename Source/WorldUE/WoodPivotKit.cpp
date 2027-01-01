#include "WoodPivotKit.h"
#include "WoodPivot.h"
#include "StudyUnits.h"
#include "StudyGameMode.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/BoxElem.h"
#include "PhysicsEngine/SphereElem.h"

// Reuse N03's material and small-shape helpers only, not its table, input,
// camera, jig, inventory or solver. The local origins here are the real parts.
namespace Mech01
{
    void Configure(UPrimitiveComponent*,bool,const TCHAR*,float);
    UStaticMeshComponent* Face(USceneComponent*,FVector,FVector,uint32,int,FQuat);
    void RoundBar(USceneComponent*,FVector,double,double,uint32);
}
namespace Workshop
{
    constexpr double Unit=StudyUnits::UUPerCm/10.;
    constexpr uint32 Dark=0x254448,Blue=0x15736e,Gold=0xe0aa4c,Copper=0xb76a36,Pad=0xe39341;
    FVector Basis(int I){FVector V=FVector::ZeroVector;V[I]=1.;return V;}
    bool Draw(USceneComponent* Root,FVector Relative,FVector D,uint32 Color)
    {
        return Mech01::Face(Root,Relative/Unit,D/Unit,Color,0,FQuat::Identity)!=nullptr;
    }
    AActor* Stand(UWorld* W,const FVector& At)
    {
        auto* A=W->SpawnActor<AActor>();
        if(!A)return nullptr;
        auto* Root=NewObject<USceneComponent>(A);
        A->SetRootComponent(Root);Root->SetMobility(EComponentMobility::Movable);
        Root->SetRelativeLocation(At);
        Root->RegisterComponent();
        return A;
    }
}

void UBearingTimberBox::ConfigureCompound(const FBox& Board,const TArray<FBearingBar>& Additions)
{
    check(!IsRegistered()&&!Compound);
    Compound=NewObject<UBodySetup>(this,NAME_None,RF_Transient);
    Compound->CollisionTraceFlag=CTF_UseSimpleAsComplex;
    Compound->bNeverNeedsCookedCollisionData=true;
    auto Add=[&](const FBox& Box,FQuat Q)
    {
        const FVector D=Box.GetSize(),Local=Box.GetCenter()-Board.GetCenter();
        FKBoxElem& E=Compound->AggGeom.BoxElems.AddDefaulted_GetRef();
        E.Center=Local;E.X=D.X;E.Y=D.Y;E.Z=D.Z;E.Rotation=Q.Rotator();
        Extended+=FBox::BuildAABB(Local,Box.GetExtent().GetAbs()).ShiftBy(-Local).TransformBy(FTransform(Q,Local));
    };
    Add(Board,FQuat::Identity);
    for(const auto& X:Additions)
    {
        if(!X.Spherical){Add(X.Bounds,X.Rotation);continue;}
        auto& Sphere=Compound->AggGeom.SphereElems.AddDefaulted_GetRef();
        Sphere.Center=X.Bounds.GetCenter()-Board.GetCenter();
        Sphere.Radius=X.Bounds.GetExtent().X;
        Extended+=FBox::BuildAABB(Sphere.Center,X.Bounds.GetExtent());
    }
    BodyInstance.BodySetup=Compound;
}
UBodySetup* UBearingTimberBox::GetBodySetup()
{
    return Compound?Compound.Get():Super::GetBodySetup();
}
FBoxSphereBounds UBearingTimberBox::CalcBounds(const FTransform& T)const
{
    return Extended.IsValid?FBoxSphereBounds(Extended).TransformBy(T):Super::CalcBounds(T);
}

bool FWoodBearingKit::Layout(const FWoodAxis& A,const FBox& Post,const FBox& Board)
{
    using namespace Workshop;
    *this=FWoodBearingKit();
    if(!A.Valid()||!A.Assembly||A.Axis!=2)return false;
    const int D=A.Depth(),S=A.Span;
    const double Z0=FMath::Max(Post.Min.Z,Board.Min.Z),Z1=FMath::Min(Post.Max.Z,Board.Max.Z);
    const double Shared=Z1-Z0,Span=Board.GetSize()[S];
    // There must be a real length of pillar to bolt to, not just a point.
    if(Shared<FMath::Max(24.*Unit,.42*Board.GetSize().Z)||Span<24.*Unit)return false;
    Radius=FMath::Clamp(.032*FMath::Min(Span,Shared),1.45*Unit,18.*Unit);
    Play=.105*Radius;
    const double R=Radius,Bore=R+Play,Wall=.62*R,Outer=Bore+Wall;
    SleeveHalf=1.32*R;
    const double Mid=(Z0+Z1)*.5,Spread=.305*Shared;
    const double Cap=.54*R,Air=.11*R,SeatAt=Spread+SleeveHalf+Air+Cap;
    ShaftHalf=SeatAt+1.2*R;
    if(2.*ShaftHalf>=Shared)return false;
    const FVector C=Board.GetCenter(),N=Basis(D)*A.Face;
    const double Half=Board.GetExtent()[D];
    const double Front=(Post.GetCenter()-C).Dot(N)+Post.GetExtent()[D];
    const double Offset=FMath::Max(Front,Half)+Outer+.88*R;
    auto At=[&](int Side,double Z)
    {
        FVector T=C+Basis(S)*(Side*Span*.5)+N*Offset;T.Z=Z;return T;
    };
    Reference=At(A.Edge,Mid);
    if(A.Pin)Pin=At(A.Pin,Mid);
    auto Bar=[&](TArray<FBearingBar>& Out,FVector Center,double Across,double Deep,double Tall,uint32 Color)
    {
        const FVector Size=Basis(S)*Across+Basis(D)*Deep+FVector::UpVector*Tall;
        Out.Add(FBearingBar{FBox::BuildAABB(Center,Size*.5),Color});
    };
    auto Collar=[&](int Side,double Z,FVector& Point)
    {
        if(!Side)return;
        Point=At(Side,Z);
        const FVector Free=Basis(S)*-Side;
        for(double Sign:{-1.,1.})
        {
            const double Shift=(Bore+Outer)*.5*Sign;
            Bar(Moving,Point+N*Shift,Outer*2.,Wall,2.*SleeveHalf,Blue);
            Bar(Moving,Point+Free*Shift,Wall,Bore*2.,2.*SleeveHalf,Blue);
        }
        // Reach from the nearest wall of the square bore to the actual
        // wood face. The bridge occupies positive span only, even if flush.
        const double Neck=Offset-Outer-Half;
        Bar(Moving,Point-N*(Outer+Neck*.5)+Free*(.73*R),1.46*R,Neck,1.88*R,Copper);
    };
    Collar(A.Lower,Mid-Spread,Low);
    Collar(A.Upper,Mid+Spread,High);

    // A separate, fixed bracket on each used edge. Its screws terminate on
    // the player's post. On the far edge route the arm behind the closed
    // board before reaching around it. No invisible bearing at an empty hole.
    for(int Side:{-1,1})
    {
        if(Side!=A.Lower&&Side!=A.Upper&&Side!=A.Pin)continue;
        const FVector Free=Basis(S)*-Side;
        const double Goal=(Post.GetCenter()-At(Side,Mid)).Dot(Free);
        const double Beam=FMath::Min(.85*R,Post.GetSize()[S]*.78);
        const double SeatHalf=.79*Outer;
        for(double Sign:{-1.,1.})
        {
            const FVector Seat=At(Side,Mid+Sign*SeatAt);
            Bar(Seats,Seat,2.*SeatHalf,2.*SeatHalf,2.*Cap,Dark);
            auto Rail=[&](double U,double V,double Distance)
            {
                if(FMath::Abs(U-V)>.01*Unit)
                    Bar(Seats,Seat+Free*((U+V)*.5)+N*(Distance-Offset),FMath::Abs(U-V),Beam,2.*Cap,Dark);
            };
            auto Brace=[&](double U,double A0,double A1)
            {
                Bar(Seats,Seat+Free*U+N*((A0+A1)*.5-Offset),Beam,FMath::Abs(A0-A1),2.*Cap,Copper);
            };
            const double Back=Front-Post.GetSize()[D];
            const double Bypass=FMath::Min(Back,-Half)-1.55*R;
            if(Goal<0.)
            {
                if(Goal<-SeatHalf)Rail(Goal,-SeatHalf,Offset);
                Brace(Goal,Front,Offset);
            }
            else
            {
                Rail(Goal,-3.35*R,Bypass);
                Brace(Goal,Back,Bypass);
                Brace(-3.35*R,Bypass,Offset);
                Rail(-3.35*R,-SeatHalf,Offset);
            }
            if(Side==A.Edge)
            {
                // Two physical lips catch the wood near the hinge. Their
                // length depends on the bore and actual stand-off from the
                // post. There is no angle test or angular drive here.
                const double Stop=6.25*R+2.5*FMath::Max(0.,Front-Half);
                const FVector Tip=Seat+N*Stop+Free*(.55*R);
                Brace(.55*R,Offset+SeatHalf,Offset+Stop-.6*R);
                Bar(Seats,Tip,1.3*R,1.2*R,2.*Cap,Pad);
                // The closed bumper bears on a longer lever arm. Keep the
                // centre of the opening clear even on a narrow player board.
                const double U=FMath::Min(.275*Span,9.*R);
                if(Goal<0.){Rail(Goal,U,Bypass);Brace(Goal,Back,Bypass);}
                const double Depth=-Half-.71*R;
                Brace(U,Bypass,Depth-.5*R);
                Bar(Seats,Seat+Free*U+N*(Depth-Offset),1.5*R,1.2*R,2.*Cap,Pad);
            }
        }
    }
    // Hardware must respect the same protected spawn cylinder as the wood,
    // including when installed by a miniature player away from the doorway.
    const FVector Home=AStudyGameMode::SpawnPoint;
    auto CrowdsSpawn=[&](const FBox& Box)
    {
        return Box.Min.Z<Home.Z+865.*Unit&&FVector::DistSquared2D(Box.GetClosestPointTo(Home),Home)<FMath::Square(341.*Unit);
    };
    for(const auto* Parts:{&Moving,&Seats})for(const auto& Shape:*Parts)if(CrowdsSpawn(Shape.Bounds))return false;
    if(A.Pin&&CrowdsSpawn(FBox::BuildAABB(Pin,FVector(Radius,Radius,ShaftHalf))))return false;
    return true;
}

bool FWoodBearingKit::Clear(UWorld* W,AActor* Old,UBoxComponent* Post,UBoxComponent* Board)const
{
    using namespace Workshop;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(WoodAxleSpace),false);
    Q.AddIgnoredComponent(Post);Q.AddIgnoredComponent(Board);
    if(auto* Prev=Cast<APlayerTimber>(Old))
    {
        if(Prev->Rack.IsValid())Q.AddIgnoredActor(Prev->Rack.Get());
        if(Prev->Spindle.IsValid())Q.AddIgnoredActor(Prev->Spindle.Get());
    }
    auto Empty=[&](FVector P,const FCollisionShape& Shape)
    {
        return !W->OverlapBlockingTestByChannel(P,FQuat::Identity,ECC_Pawn,Shape,Q)&&
               !W->OverlapBlockingTestByChannel(P,FQuat::Identity,ECC_Visibility,Shape,Q);
    };
    for(const auto* Set:{&Moving,&Seats})for(const auto& Bar:*Set)
    {
        const auto& Box=Bar.Bounds;
        if(Box.GetExtent().GetMin()<.015*Unit||
           !Empty(Box.GetCenter(),FCollisionShape::MakeBox(Box.GetExtent()-FVector(.012*Unit))))return false;
    }
    return Pin.IsZero()||Empty(Pin,FCollisionShape::MakeCapsule(float(Radius),float(ShaftHalf)));
}

bool FWoodBearingKit::Install(APlayerTimber* Actor,const FWoodAxis& Spec,const FVector& Center)const
{
    using namespace Workshop;
    auto* Plank=Actor->Plank.Get();
    auto* W=Actor->GetWorld();
    if(!Plank||!W||Plank->GetBodySetup()->AggGeom.BoxElems.Num()!=Moving.Num()+1)return false;
    for(const auto& Bar:Moving)
        if(!Draw(Plank,Bar.Bounds.GetCenter()-Center,Bar.Bounds.GetSize(),Bar.Color))return false;
    for(const FVector& At:{Low,High})if(!At.IsZero())
    {
        auto N=Basis(Spec.Depth())*Spec.Face;
        Draw(Plank,At-Center+N*(Radius*1.733+Play),Basis(Spec.Span)*Radius*2.9+
            N.GetAbs()*Radius*.025+FVector::UpVector*Radius*.36,Gold);
    }
    if(!Seats.IsEmpty())
    {
        auto* Fixture=Stand(W,Center);
        if(!Fixture)return false;
        Actor->Rack=Fixture;
        for(const auto& Bar:Seats)
        {
            auto* Box=NewObject<UBoxComponent>(Fixture);
            Mech01::Configure(Box,false,Bar.Color==Pad?TEXT("BearingStop"):TEXT("BearingSeat"),.005f);
            Box->SetupAttachment(Fixture->GetRootComponent());
            Box->SetRelativeLocation(Bar.Bounds.GetCenter()-Center);
            Box->InitBoxExtent(Bar.Bounds.GetExtent());Box->RegisterComponent();
            if(!Box->IsRegistered()||!Box->IsPhysicsCollisionEnabled()||
                !Draw(Box,FVector::ZeroVector,Bar.Bounds.GetSize(),Bar.Color))return false;
        }
    }
    if(Spec.Pin)
    {
        auto* Shaft=Stand(W,Pin);
        if(!Shaft)return false;
        Actor->Spindle=Shaft;
        auto* Core=NewObject<UCapsuleComponent>(Shaft);
        Mech01::Configure(Core,false,TEXT("BearingAxle"),.003f);
        Core->SetupAttachment(Shaft->GetRootComponent());
        Core->InitCapsuleSize(float(Radius),float(ShaftHalf));Core->RegisterComponent();
        if(!Core->IsRegistered()||!Core->IsPhysicsCollisionEnabled())return false;
        Mech01::RoundBar(Core,FVector::ZeroVector,Radius/Unit,(2.*ShaftHalf-.55*Radius)/Unit,Gold);
    }
    UE_LOG(LogTemp,Display,TEXT("BearingShapes frame=%llu hulls=%d seats=%d shaft=%d radius=%.4f clearance=%.4f half=%.4f"),
       GFrameCounter,Moving.Num()+1,Seats.Num(),int(Spec.Pin!=0),Radius/Unit,Play/Unit,ShaftHalf/Unit);
    return true;
}

int FWoodBearingKit::Engaged(const FWoodAxis& Spec,const FTransform& T,const FVector& Center)const
{
    if(!Spec.Pin)return 0;
    const FVector L=T.InverseTransformPosition(Pin);
    const FVector Direction=T.InverseTransformVectorNoScale(FVector::UpVector);
    if(FMath::Abs(Direction.Z)<.15)return 0;
    // Read the physical line at both faces of this collar. Neither these
    // bounds nor the resulting display bits control the pose or its freedom.
    auto Fits=[&](FVector At)
    {
        if(At.IsZero())return false;
        const FVector Bore=At-Center;
        for(double End:{-SleeveHalf,SleeveHalf})
        {
            const double H=(Bore.Z+End-L.Z)/Direction.Z;
            if(FMath::Abs(H)>ShaftHalf-Radius+.02*Radius)return false;
            const FVector Miss=(L+H*Direction-Bore).GetAbs();
            if(FMath::Max(Miss.X,Miss.Y)>Play+FMath::Max(Radius*.025,.035*Workshop::Unit))return false;
        }
        return true;
    };
    return int(Fits(Low))+2*int(Fits(High));
}

void FWoodBearingKit::Grip(UBoxComponent* Plank,const FVector& Local,const FVector& Normal,double Depth,double Width,double Length)
{
    // Thin paint on the actual force application line, on both sides.
    const double Scale=FMath::Min(Width,Length);
    const FVector Cross=FVector::OneVector-Normal.GetAbs();
    for(double Sign:{-1.,1.})
    {
        const auto Surface=Normal*Sign;
        if(!Plank->IsA<UBearingTimberBox>())
        {
            // Two painted straps mark which edge rotates with the ordinary
            // program joint. They sit entirely within the board footprint.
            const FVector Across=Local.GetSafeNormal();
            const FVector Edge=Across.Cross(Normal);
            const double Film=FMath::Min(.05*Workshop::Unit,.003*Depth);
            for(double At:{-.316,.316})
            {
                const FVector Mark=Edge*(At*Length)-Across*(Width*.5-Scale*.063)+Surface*((Depth+Film)*.5);
                Workshop::Draw(Plank,Mark,Across.GetAbs()*(.126*Scale)+Edge.GetAbs()*(.063*Scale)+Normal.GetAbs()*Film,Workshop::Dark);
                Workshop::Draw(Plank,Mark+Surface*Film-Across*(.042*Scale),Across.GetAbs()*(.022*Scale)+
                    Edge.GetAbs()*(.057*Scale)+Normal.GetAbs()*Film,Workshop::Gold);
                Workshop::Draw(Plank,Mark+Surface*Film+Across*(.037*Scale),Cross*(.014*Scale)+Normal.GetAbs()*Film,Workshop::Gold);
            }
        }
        for(int I=0;I<2;++I)
        {
            const double Thickness=FMath::Min(.1*Workshop::Unit,.006*Depth);
            const FVector Size=Cross*((I?.044:.083)*Scale)+Normal.GetAbs()*Thickness;
            Workshop::Draw(Plank,Local+Surface*(Depth*.5+(I+.5)*Thickness),Size,I?Workshop::Gold:Workshop::Dark);
        }
    }
}
void APlayerTimber::Destroyed()
{
    if(auto* A=Rack.Get())A->Destroy();
    if(auto* A=Spindle.Get())A->Destroy();
    Rack.Reset();Spindle.Reset();
    Super::Destroyed();
}

void UBearingTimberBox::Relieve(int Axis,int Face,double Depth)
{
    check(!IsRegistered()&&Compound&&Compound->AggGeom.BoxElems.Num()>0);
    auto& E=Compound->AggGeom.BoxElems[0];
    double Cut=FMath::Min(Depth,(Axis==0?E.X:Axis==1?E.Y:E.Z)*.05);
    if(Axis==0)E.X-=Cut;else if(Axis==1)E.Y-=Cut;else E.Z-=Cut;
    E.Center[Axis]+=.5*Cut*Face;
}
