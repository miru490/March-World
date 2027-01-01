#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "DeskSession.h"
#include "WoodPivot.h"
#include "RoomUI.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "Components/PointLightComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"

namespace CopperArt
{
using namespace DeskCircuit;
using Mesh=UProceduralMeshComponent;
using MID=UMaterialInstanceDynamic;

constexpr int Midnight=0x172633, Panel=0x174343, Graphite=0x243541, Brass=0xC6974B,
    Clay=0xC46538, Wire=0xE88B52, Cream=0xFCEDC9, Warm=0xFA6C50, Cool=0x4DDACE;
static FLinearColor Color(int H)
{
    return FLinearColor::FromSRGBColor(FColor(H>>16,(H>>8)&255,H&255));
}

// Mesh coordinates in workbench mm. Explicit normals and clockwise triangles.
struct Parts
{
    TArray<FVector> P,N;
    TArray<FColor> C;
    TArray<int32> I;
    int V(FVector A,FVector Normal,int Hue)
    {
        C.Add(Color(Hue).ToFColor(false));N.Add(Normal);
        return P.Add(A*6.4);
    }
    void Face(int A,int B,int D)
    {
        if((((P[D]-P[A])^(P[B]-P[A]))|N[A])<0.)Swap(B,D);
        I.Add(A);I.Add(B);I.Add(D);
    }
    void Quad(FVector A,FVector B,FVector D,FVector E,FVector Normal,int Hue)
    {
        const int K=V(A,Normal,Hue);
        V(B,Normal,Hue);V(D,Normal,Hue);V(E,Normal,Hue);
        Face(K,K+1,K+2);Face(K,K+2,K+3);
    }
    // Cap bevels are on top of the full-sized rectangular contact core.
    void Plank(double X,double Y,double Z,double W,double H,double D,int Hue,double Bevel=0.)
    {
        const double Hx=W*.5, Hy=H*.5;
        const FVector O(X,Y,Z),Up(0,0,D),L(0,0,-D);
        FVector Rim[4]={{-Hx,-Hy,0},{Hx,-Hy,0},{Hx,Hy,0},{-Hx,Hy,0}};
        FVector Top[4];
        for(int J=0;J<4;++J)
        {
            Rim[J]+=O+Up;
            Top[J]=FVector(X+(J==0||J==3?-1.:1.)*(Hx-Bevel),Y+(J<2?-1.:1.)*(Hy-Bevel),Z+D+Bevel);
        }
        for(int J=0;J<4;++J)
        {
            int K=(J+1)%4;
            const auto Normal=((Rim[K]-Rim[J])^FVector::UpVector).GetSafeNormal();
            if(D>0.)Quad(Rim[J]+L,Rim[K]+L,Rim[K],Rim[J],Normal,Hue);
            if(Bevel>0.)Quad(Rim[J],Rim[K],Top[K],Top[J],(Normal+FVector::UpVector).GetSafeNormal(),Hue);
        }
        Quad(Top[0],Top[1],Top[2],Top[3],FVector::UpVector,Hue);
        if(D>0.)Quad(Rim[0]+L,Rim[1]+L,Rim[2]+L,Rim[3]+L,-FVector::UpVector,Hue);
    }
    // A solid of revolution with independently shaded bands.
    void Band(double X,double Y,double Z,double R,double Z2,double R2,int Hue,int Seg=36)
    {
        const FVector O(X,Y,Z),T(X,Y,Z2);
        for(int J=0;J<=Seg;++J)
        {
            const double Angle=2.*UE_DOUBLE_PI*double(J)/Seg;
            const FVector A(FMath::Cos(Angle),FMath::Sin(Angle),0.);
            const FVector Normal=(A*(Z2-Z)+FVector::UpVector*(R-R2)).GetSafeNormal();
            const int K=V(O+A*R,Normal,Hue);V(T+A*R2,Normal,Hue);
            if(J)
            {
                if(R>0.)Face(K-2,K,K-1);
                if(R2>0.)Face(K,K+1,K-1);
            }
        }
    }
    void Disk(double X,double Y,double Z,double R,double H,int Hue,int Seg=32)
    {
        if(H>0.)Band(X,Y,Z,R,Z+H,R,Hue,Seg);
        Band(X,Y,Z+H,R,Z+H,0.,Hue,Seg);
    }
    void Slot(double X,double Y,double Z,double Size)
    {
        Disk(X,Y,Z,Size,.24,Midnight,16);
        Disk(X,Y,Z+.24,Size*.8,.22,Brass,16);
        Plank(X,Y,Z+.47,1.22*Size,.32*Size,0.,Midnight);
    }
    void Zap(double X,double Y,double Z)
    {
        FVector A(X+2,Y-10,Z),B(X-8,Y+1,Z),D(X-1,Y+1,Z);
        FVector E(X-3,Y+10,Z),F(X+8,Y-2,Z),G(X+1,Y-2,Z);
        Quad(A,B,D,G,FVector::UpVector,Cream);
        Quad(G,D,E,F,FVector::UpVector,Cream);
    }
    void Apply(Mesh* M,int Index,MID* Paint)
    {
        if(!I.Num()){M->ClearMeshSection(Index);return;}
        M->CreateMeshSection(Index,P,I,N,{},C,{},false);
        M->SetMaterial(Index,Paint);
    }
};

static void Base(Parts& Case,Parts& Trim)
{
    Case.Plank(0,0,-11,360,235,6,Midnight,1.8);
    Trim.Plank(0,0,-3.2,356,231,1,Brass,.4);
    Case.Plank(0,0,-1.8,354,229,1.25,Graphite,.45);
    Case.Plank(0,0,-.1,221,181,.1,Panel);
    // One surface for the grid. Minor marks stay beneath the solids.
    for(int J=0;J<=Rows;++J)
    {
        const double Y=Pitch*(J-Rows*.5);
        Case.Plank(0,Y,.012,220,.34,0.,0x44706C);
        for(int K=0;K<=Columns;++K)
        {
            const double X=Pitch*(K-Columns*.5);
            if(J==0)Case.Plank(X,0,.015,.35,180,0.,0x44706C);
            if(K&&J&&J<Rows&&K<Columns)
                Case.Disk(X,Y,.023,.78,0.,0x709C8E,8);
        }
    }
    for(int Side:{-1,1})for(int End:{-1,1})
    {
        Trim.Slot(Side*168,End*106,0.,3.);
        Trim.Plank(Side*112,End*99,0.,16,1.,.15,Brass);
    }
    // Six vent slots and the insulated housing on the left.
    for(int I=0;I<6;++I)Case.Plank(-156.+3*I,85,.02,1.42,12,.25,Midnight);
    Case.Plank(-150.,0.,0.,31,140,4.,0x10232A,1.1);
    Case.Plank(-150.,0.,5.1,29,135,3.1,0x345263,.9);
    for(int End:{-1,1})Trim.Slot(-150,57*End,9.2,2.1);
    Trim.Band(-150,0,9.25,13,10.8,12,Brass);
    Case.Disk(-150,0,10.8,12,.4,0x132130);
    Case.Zap(-150,0,11.24);
}
static void Connection(Parts& Rails,Parts& Trim,const Port& Pin)
{
    const double X=Pin.Left?-120.:120.,Y=CenterY(Pin.Row);
    Trim.Plank(X,Y,0.,20,20,Height,Brass);
    Trim.Plank(X,Y,Height,19.92,19.92,.15,0xF4BD67,1.);
    Rails.Disk(X,Y,10.2,7.2,.33,Midnight);
    const bool Plus=Pin.Node==PoleP;
    const int Line=Plus?Warm:Cool;
    if(Pin.Left)
    {
        Rails.Plank(X,Y,10.55,10,2.5,.2,Line);
        if(Plus)Rails.Plank(X,Y,10.55,2.5,10,.22,Line);
    }
    else
    {
        Trim.Disk(X,Y,10.6,4.05,.5,Brass,20);
        Rails.Disk(X,Y,11.1,2.2,.14,Midnight,16);
    }
}
static void Lampholder(Parts& Frame,Parts& Trim,Parts& Lens,double X,double Y)
{
    // A ribbed socket and turned brass retaining ring, on a separate ash board.
    Frame.Disk(X,Y,1.,20.4,3.6,Midnight,48);
    Trim.Band(X,Y,4.6,20.4,6.5,19.1,Brass,48);
    Trim.Disk(X,Y,6.5,19.1,.45,0xEBB761,48);
    Frame.Disk(X,Y,6.95,18.2,2.3,0x43555C,48);
    Frame.Band(X,Y,9.25,18.2,13.7,12.,Graphite,48);
    Trim.Disk(X,Y,13.7,12.,7.7,0xA3673B,48);
    for(int K=0;K<3;++K)Trim.Disk(X,Y,14.+K*2.35,12.55,.92,0xD69653,48);
    Trim.Band(X,Y,21.4,12.,23.2,13.,Brass,48);
    Trim.Disk(X,Y,23.2,13.,.56,0xF6C87B,48);
    Lens.Band(X,Y,23.76,11.8,30,12.4,0xF9E7CD,48);
    Lens.Band(X,Y,30.,12.4,34.5,16.5,0xF9E7CD,48);
    double H=34.5,R=16.5;
    for(int K=1;K<=18;++K)
    {
        const double A=FMath::DegreesToRadians(-30.+K*(120./18.));
        double Z=44.+19.*FMath::Sin(A),Q=K==18?0.:19.*FMath::Cos(A);
        Lens.Band(X,Y,H,R,Z,Q,0xFFF4DC,48);
        H=Z;R=Q;
    }
}
static void BlockMesh(Parts& Body,Parts& Trim,int Id,Cell Loc,int Mark)
{
    const Solid S=Block(Id,Loc);
    const double X=CenterX(Loc.X),Y=CenterY(Loc.Y),W=S.X1-S.X0,H=S.Y1-S.Y0;
    Body.Plank(X,Y,0,W,H,Height,0x99462C);
    Body.Plank(X,Y,Height,W,H,.17,Wire,1.04);
    Body.Plank(X,Y,10.22,W-3.8,H-3.8,0,Clay);
    Body.Plank(X,Y,10.25,W-4.62,H-4.62,0,0xE78952);
    for(int Side=Long(Id)?-1:0;Side<=(Long(Id)?1:0);Side+=2)
    {
        double U=X+(Loc.Vertical?0:Side*Pitch),V=Y+(Loc.Vertical?Side*Pitch:0);
        Trim.Disk(U,V,10.3,3.05,.2,0x934431,20);
        Body.Disk(U,V,10.52,2.35,.27,0xF6AD72,20);
        Trim.Disk(U,V,10.82,1.14,.01,Mark,16);
    }
    if(Long(Id))
    {
        Trim.Plank(X,Y,10.31,Loc.Vertical?2.5:22.,Loc.Vertical?22.:2.5,0.,Mark);
    }
}
}

// All parts are visual-only on one transient actor. This sample cannot
// obstruct a trace, get dismantled for wood, press a key or change light presets.
struct FDeskStage
{
    TWeakObjectPtr<AActor> Owner;
    TWeakObjectPtr<UProceduralMeshComponent> Fixed, Pieces, Pointer;
    TWeakObjectPtr<UStaticMeshComponent> Wood[DeskCircuit::WoodCount];
    TWeakObjectPtr<UPointLightComponent> Lights[2];
    TWeakObjectPtr<UMaterialInstanceDynamic> Bulb[2], Surface, Alloy, Track, Legend, Float;
    bool Dual=false, Built=false;
    int GX=-100,GY=-100,GID=-1;
    bool GTurn=false,GValid=false;
    // Optional inspection demo. Only listens to the outputs. Sliders do
    // not conduct, have no physics bodies and cannot feed the solve.
    TWeakObjectPtr<UProceduralMeshComponent> Rail[2],Slider[2];
    FDelegateHandle Handle;
    bool Wants[2]={};
    double Travel[2]={};
    void React(FDeskSignal Signal)
    {
        Wants[0]=Signal.A;
        Wants[1]=Signal.B;
    }
    void Animate(float Dt)
    {
        for(int I=0;I<(Dual?2:1);++I)
        {
            const double Goal=Wants[I]?1.:0.;
            if(Travel[I]==Goal)continue;
            Travel[I]=FMath::FInterpConstantTo(Travel[I],Goal,double(Dt),3.6);
            const double Y=(I?34.:-34.)+10.-20.*FMath::SmoothStep(0.,1.,Travel[I]);
            Slider[I]->SetRelativeLocation(FVector(-150.,Y,9.3)*6.4);
            if(Travel[I]==Goal)
                UE_LOG(LogTemp,Display,TEXT("DeskIndicator output=%d on=%d travel=%.2f frame=%llu"),I,int(Wants[I]),20.*Goal,GFrameCounter);
        }
    }

    template<class T>
    T* Attach(AActor* A)
    {
        T* P=NewObject<T>(A,NAME_None,RF_Transient);
        P->SetMobility(EComponentMobility::Movable);
        P->SetupAttachment(A->GetRootComponent());
        P->SetCanEverAffectNavigation(false);
        P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        P->SetGenerateOverlapEvents(false);
        P->SetCollisionResponseToAllChannels(ECR_Ignore);
        P->SetCastShadow(false);
        P->RegisterComponent();
        return P;
    }
    bool Make(FRoomUI& UI)
    {
        using namespace CopperArt;
        auto* World=UI.P.GetWorld();
        auto* Mode=World->GetAuthGameMode<AStudyGameMode>();
        auto* Metal=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/ImportedArt/M_GLTF_0_0.M_GLTF_0_0"));
        auto* Transparent=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/ImportedArt/M_GLTF_2_0.M_GLTF_2_0"));
        if(!Mode||!Mode->WoodMesh()||!Mode->WoodMaterial()||!Metal||!Transparent)return false;
        FActorSpawnParameters Params;Params.ObjectFlags|=RF_Transient;
        AActor* Host=World->SpawnActor<AActor>(Params);
        if(!Host)return false;
        Owner=Host;
        auto* Root=NewObject<USceneComponent>(Host,NAME_None,RF_Transient);
        Host->SetRootComponent(Root);
        Root->SetMobility(EComponentMobility::Movable);
        Root->SetWorldLocation(FDeskSession::Point(0,0));Root->RegisterComponent();
        Host->SetActorEnableCollision(false);
        Fixed=Attach<Mesh>(Host);Pieces=Attach<Mesh>(Host);Pointer=Attach<Mesh>(Host);
        auto Finish=[&](float Metallic,float Rough,float Fill)
        {
            auto* M=UMaterialInstanceDynamic::Create(Metal,Fixed.Get());
            M->SetVectorParameterValue(TEXT("Surface"),FLinearColor(Metallic,Rough,0,1));
            M->SetVectorParameterValue(TEXT("Options"),FLinearColor(.5f,0.f,Fill,0.f));
            return M;
        };
        // Use real local UV ash for the witness panel and insulating pieces.
        auto Ash=[&](int Id,double W,double H,double Depth)
        {
            auto* B=Attach<UStaticMeshComponent>(Host);
            B->SetStaticMesh(Mode->WoodMesh());
            B->SetRelativeScale3D(FVector(W,H,Depth)*.064);
            auto* M=UMaterialInstanceDynamic::Create(Mode->WoodMaterial(),B);
            M->SetVectorParameterValue(TEXT("Dims"),FLinearColor(float(W),float(H),float(Depth)));
            M->SetVectorParameterValue(TEXT("GrainAxis"),W>=H?FLinearColor(0,1,2):FLinearColor(1,0,2));
            M->SetVectorParameterValue(TEXT("BoardSlice"),FLinearColor(.2f+.03f*Id,.345f,.08f*Id));
            B->SetMaterial(0,M);return B;
        };
        auto* Witness=Ash(0,46.,198.,6.);
        Witness->SetRelativeLocation(FVector(153,0,1.3)*6.4);
        for(int I=0;I<WoodCount;++I)
        {
            auto* B=Ash(I+1,I<KitSizes[1]?Pitch:3*Pitch,Pitch,Height);
            B->SetVisibility(false);Wood[I]=B;
        }
        Surface=Finish(.08f,.64f,.082f);Alloy=Finish(.36f,.388f,.2f);
        Track=Finish(.29f,.36f,.265f);Legend=Finish(.01f,.61f,.24f);
        Float=UMaterialInstanceDynamic::Create(Transparent,Pointer.Get());
        Float->SetVectorParameterValue(TEXT("Options"),FLinearColor(.5f,1.f,0.f,0.f));
        // A section retains a strong reference while installed. Keep the
        // initial and temporarily empty material slots alive as well.
        Fixed->SetMaterial(0,Surface.Get());Fixed->SetMaterial(1,Alloy.Get());
        Pieces->SetMaterial(0,Track.Get());Pieces->SetMaterial(1,Legend.Get());
        Pointer->SetMaterial(0,Float.Get());
        for(int I=0;I<2;++I)
        {
            Bulb[I]=Finish(.02f,.492f,.04f);Fixed->SetMaterial(2+I,Bulb[I].Get());
            Rail[I]=Attach<Mesh>(Host);Slider[I]=Attach<Mesh>(Host);
            Parts Guide,Flag;
            Guide.Plank(0.,0.,0.,15.,36.,.7,Midnight,.5);
            Guide.Plank(0.,0.,1.21,3.,24.,.5,0x080E10);
            Guide.Plank(0.,-16.,1.22,8.,1.5,.4,I?Cool:Warm);
            Flag.Plank(0.,0.,1.8,18.,10.,3.5,I?Cool:0xF4B556,1.);
            for(int J=-1;J<=1;++J)Flag.Plank(0.,J*2.2,6.31,10.,.64,.21,Graphite);
            Guide.Apply(Rail[I].Get(),0,Surface.Get());Flag.Apply(Slider[I].Get(),0,Legend.Get());
            Rail[I]->SetRelativeLocation(FVector(-150.,I?34.:-34.,9.3)*6.4);
            Slider[I]->SetRelativeLocation(FVector(-150.,I?44.:-24.,9.3)*6.4);
            auto* Light=NewObject<UPointLightComponent>(Host,NAME_None,RF_Transient);
            Light->SetMobility(EComponentMobility::Movable);Light->SetupAttachment(Root);
            Light->SetCastShadows(false);Light->SetVisibility(false);
            Light->SetIntensityUnits(ELightUnits::Candelas);
            Light->SetSourceRadius(12.f*6.4f);
            Light->SetSpecularScale(.38f);
            Light->SetVolumetricScatteringIntensity(0.f);
            Light->SetAttenuationRadius(152.f*6.4f);
            Light->SetLightColor(I==0?FLinearColor(1.f,.55f,.186f):FLinearColor(.195f,.77f,1.f));
            Light->SetIntensity(0.f);Light->RegisterComponent();
            Lights[I]=Light;
        }
        return true;
    }
    void Rig(bool Two)
    {
        using namespace CopperArt;
        Parts Case,Trim;
        Base(Case,Trim);
        Fixture LayoutInfo(Two);
        for(int I=0;I<LayoutInfo.NumPins;++I)
            Connection(Case,Trim,LayoutInfo.Pins[I]);
        auto Strip=[&](double X,double Y,double W,double H,int Hue)
        {
            Case.Plank(X,Y,.05,W,H,1.,Hue,.4);
        };
        if(Two)
        {
            Strip(-171.,0.,4.,164.,Cool);
            for(int K:{-1,1})Strip(-151.,80.*K,42.,4.,Cool);
            Strip(-132.,0.,8.,4.,Warm);
        }
        else
        {
            Strip(-133.,-20.,8.,4.,Warm);
            Strip(-133.,40.,8.,4.,Cool);
        }
        for(int I=0;I<LayoutInfo.Lamps;++I)
        {
            Parts Lens;
            double Y=Two?(I?50.:-50.):10.;
            Lampholder(Case,Trim,Lens,153.,Y);
            Lens.Apply(Fixed.Get(),2+I,Bulb[I].Get());
            Lights[I]->SetRelativeLocation(FVector(153.,Y,44.)*6.4);
            for(int Sign:{-1,1})
            {
                double V=Y+Sign*30.;
                Trim.Plank(137.,V,4.34,14.,2.5,1.,Brass,.4);
                Trim.Plank(144.,V-Sign*7.,4.34,2.5,16.,1.,Brass,.4);
            }
        }
        if(!Two)Fixed->ClearMeshSection(3);
        Case.Apply(Fixed.Get(),0,Surface.Get());Trim.Apply(Fixed.Get(),1,Alloy.Get());
        Dual=Two;Built=true;
    }
};
void FDeskSession::Remove()
{
    if(Art&&Art->Handle.IsValid())UI.Power.OnSignal.Remove(Art->Handle);
    if(Art&&Art->Owner.IsValid())Art->Owner->Destroy();
    Art.Reset();
}
void FDeskSession::AnimateIndicators()
{
    if(Art&&Opened&&Inspect)
        Art->Animate(UI.P.GetWorld()->GetDeltaSeconds());
}
void FDeskSession::Render()
{
    using namespace CopperArt;
    if(Stowed){Remove();return;}
    if(!Art)
    {
        Art=MakeShared<FDeskStage>();
        if(!Art->Make(UI))
        {
            Remove();
            UI.Notice(TEXT("铜电实验器材未能加载"));
            UE_LOG(LogTemp,Warning,TEXT("DeskPower unavailable"));
            return;
        }
        Art->React(UI.Power.Signal());
        Art->Handle=UI.Power.OnSignal.AddSP(Art.ToSharedRef(),&FDeskStage::React);
    }
    auto& A=*Art;
    const Layout Live=Box.Active();
    if(!A.Built||A.Dual!=Live.Dual)A.Rig(Live.Dual);
    Parts Bars,Studs;
    for(auto& W:A.Wood)W->SetVisibility(false);
    for(int Id=0;Id<PieceCount;++Id)
    {
        const Cell C=Live.Pieces[Id];
        if(!C.Present())continue;
        if(Stock(Id)==Material::Wood)
        {
            auto* Ash=A.Wood[WoodIndex(Id)].Get();
            Ash->SetRelativeLocation(FVector(CenterX(C.X),CenterY(C.Y),Height*.5)*6.4);
            Ash->SetRelativeRotation(FRotator(0.,C.Vertical?90.:0.,0.));
            Ash->SetVisibility(true);
        }
        else
        {
            auto Power=State.Classify(Id);
            int Hue=0x76351E;
            if(Inspect&&Opened&&Overlay)Hue=Power==Feed::Positive?Warm:Power==Feed::Negative?Cool:
                Power==Feed::Fault?0xFA1439:0x9FA7B0;
            BlockMesh(Bars,Studs,Id,C,Hue);
        }
    }
    Bars.Apply(A.Pieces.Get(),0,A.Track.Get());Studs.Apply(A.Pieces.Get(),1,A.Legend.Get());
    for(int I=0;I<2;++I)
    {
        const bool Demo=Opened&&Inspect&&Overlay&&(I==0||Live.Dual);
        A.Rail[I]->SetVisibility(Demo);
        A.Slider[I]->SetVisibility(Demo);
        const bool On=State.Lit(I);
        auto* Light=A.Lights[I].Get();
        Light->SetIntensity(On?(I?113.f:136.f):0.f);
        Light->SetVisibility(On);
        auto* Bulb=A.Bulb[I].Get();
        Bulb->SetVectorParameterValue(TEXT("Tint"),On?FLinearColor::White:FLinearColor(.465f,.556f,.604f));
        Bulb->SetVectorParameterValue(TEXT("Glow"),!On?FLinearColor::Black:I==0?
            FLinearColor(6.8f,3.24f,.77f):FLinearColor(.7f,3.65f,6.65f));
    }
    Ghost();
}
void FDeskSession::Ghost()
{
    using namespace CopperArt;
    if(!Art)return;
    auto& A=*Art;
    auto* M=A.Pointer.Get();
    const int Id=Box.Hand();
    const bool Show=Opened&&Overlay&&PointerValid&&Hover<0&&Id>=0;
    M->SetVisibility(Show);
    if(!Show)return;
    const int X0=CX(),Y0=CY();
    const bool Valid=Box.CanPlace(X0,Y0),Turn=Box.Rotated();
    if(A.GX==X0&&A.GY==Y0&&A.GID==Id&&A.GTurn==Turn&&A.GValid==Valid)return;
    A.GX=X0;A.GY=Y0;A.GID=Id;A.GTurn=Turn;A.GValid=Valid;
    Parts Shape;
    const Solid S=Block(Id,{X0,Y0,Turn});
    Shape.Plank(CenterX(X0),CenterY(Y0),Valid?3.:13.,S.X1-S.X0,S.Y1-S.Y0,Height,0xFFFFFF,1.);
    auto Tint=Color(!Valid?0xFF4E4A:Stock(Id)==Material::Cu?0xFFA05A:0xF5DA9F);
    Tint.A=Valid?.55f:.45f;
    A.Float->SetVectorParameterValue(TEXT("Tint"),Tint);
    Shape.Apply(M,0,A.Float.Get());
}

// Room kit. World transforms and gameplay boxes are derived from the same
// centre, direction and exposed terminal geometry as FreeCircuit::Solve.
namespace WireArt
{
using namespace FreeCircuit;
using CopperArt::Parts;
using CopperArt::Mesh;
using CopperArt::MID;
using CopperArt::Color;
static void Model(Parts& Out,Parts& Diffuser,int Id)
{
    using namespace CopperArt;
    if(!Device(Id))
    {
        const bool Bar=Long(Id),Cu=Copper(Id);
        const double W=Bar?60.:20.;
        Out.Plank(0,0,0,W,20,8.6,Cu?0xB95931:0xAF8050);
        Out.Plank(0,0,8.6,W,20,.4,Cu?0xFA995E:0xE9CC8B,1.);
        Out.Plank(0,0,10.01,W-3.,17.,0,Cu?0xE77C42:0xCBA46F);
        if(Cu)
        {
            for(int Side=Bar?-1:0;Side<=(Bar?1:0);Side+=2)
            {
                Out.Disk(Side*20.,0,10.02,3.5,.02,0x95411C,20);
                Out.Disk(Side*20.,0,10.05,2.55,.02,0xF9AE6F,20);
                Out.Disk(Side*20.,0,10.08,1.,.01,0x6F371D,12);
            }
            if(Bar)Out.Plank(0,0,10.03,25.,2.4,0.,0x9D4921);
        }
        return;
    }
    // Only the two gold tabs along local +X have outward-facing ports.
    Out.Plank(-6,0,0,48,60,9.,Graphite,1.);
    for(int Side:{-1,1})
    {
        Out.Plank(24.,Side*20.,0,12.,16.,9.5,Brass,.5);
        Out.Plank(24.,Side*10.,0,12.,4.,9.5,Midnight);
        Out.Plank(24.,Side*29.,0,12.,2.,9.5,Midnight);
        Out.Disk(24.,Side*20.,10.05,5.,.05,Midnight);
        if(Id==FreeCircuit::Source)
        {
            Out.Plank(24.,Side*20.,10.13,7.8,2.2,0.,Side<0?Warm:Cool);
            if(Side<0)Out.Plank(24.,Side*20.,10.14,2.2,7.8,0.,Warm);
        }
        else Out.Disk(24.,Side*20.,10.13,2.75,0.,Cream);
        Out.Slot(-24,Side*24.,10.01,2.3);
        Out.Plank(13.,Side*20.,10.02,10.,2.4,0.,Brass);
    }
    Out.Plank(24.,0.,0.,12.,16.,9.,Midnight,.55);
    if(Id==FreeCircuit::Source)
    {
        Out.Plank(0.,0.,10.,30.,30.,12.,0x1A5460,2.);
        Out.Disk(0.,0.,24.03,11.,.01,Midnight);
        Out.Zap(0,0,24.05);
        for(int J=-2;J<=2;++J)Out.Plank(-22.,J*5.,10.03,6.,1.7,0.,0x789195);
        Out.Plank(0.,-24.,10.03,29.,2.5,0.,Warm);
        Out.Plank(0.,24.,10.03,29.,2.5,0.,Cool);
    }
    else
    {
        const int Accent=Id==LampOne?0xF5AC54:0x46CADA;
        Out.Plank(0.,0.,10.,34.,34.,5.,Midnight,1.);
        Out.Plank(0.,0.,16.,34.,34.,2.,Brass);
        Diffuser.Plank(0.,0.,18.,31.,31.,32.5,0xFFF0D2,2.);
        for(int I:{-1,1})for(int J:{-1,1})
            Out.Plank(I*15.2,J*15.2,18.,3.6,3.6,35.,0x81512B);
        Out.Plank(0,0,52.,34.,34.,1.3,Graphite);
        Out.Plank(0,0,53.3,33.,33.,1.7,Accent,1.);
        Diffuser.Disk(0,0,56.02,12.4,.03,0xFFF7EB);
        Out.Plank(-24.,0.,10.03,2.8,28.,0.,Accent);
    }
}
template<typename T>
T* Attach(AActor* Rig)
{
    auto* C=NewObject<T>(Rig,NAME_None,RF_Transient);
    C->SetMobility(EComponentMobility::Movable);
    C->SetupAttachment(Rig->GetRootComponent());
    C->SetCanEverAffectNavigation(false);
    C->SetGenerateOverlapEvents(false);
    C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    C->SetCollisionResponseToAllChannels(ECR_Ignore);
    C->RegisterComponent();
    return C;
}
static UBoxComponent* Collider(AActor* Rig,FVector Size)
{
    auto* Shape=Attach<UBoxComponent>(Rig);
    Shape->SetBoxExtent(Size*3.2,false);
    Shape->SetCollisionObjectType(ECC_WorldDynamic);
    Shape->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
    Shape->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    Shape->SetCollisionResponseToChannel(ECC_PhysicsBody,ECR_Block);
    Shape->SetCollisionResponseToChannel(ECC_WorldDynamic,ECR_Block);
    Shape->CanCharacterStepUpOn=ECB_Yes;
    Shape->ComponentTags.Add(TEXT("CopperTrial"));
    return Shape;
}
struct Item
{
    TWeakObjectPtr<UBoxComponent> Lower,Upper;
    TWeakObjectPtr<UPrimitiveComponent> Face;
    TWeakObjectPtr<Mesh> Inlay;
    TWeakObjectPtr<UPointLightComponent> Light;
    TWeakObjectPtr<MID> Glow;
    Pose Last;
    bool WasRiding=false;
    TWeakObjectPtr<UBoxComponent> Rider;
    TWeakObjectPtr<UPhysicsConstraintComponent> LocalFilter;
    void Follow(UBoxComponent* Deck)
    {
        if(Deck&&!Deck->IsSimulatingPhysics())Deck=nullptr;
        if(Rider.Get()==Deck&&(!Deck||LocalFilter.IsValid()))return;
        if(LocalFilter.IsValid())LocalFilter->DestroyComponent();
        LocalFilter.Reset();Rider=Deck;
        if(!Deck||!Lower.IsValid())return;
        // Only the bearing surface and its own fixed conductor need to
        // ignore one another, even under lifting. No world anchor here.
        auto* J=NewObject<UPhysicsConstraintComponent>(Lower->GetOwner());
        J->SetWorldLocation(Lower->GetComponentLocation());
        J->SetLinearXLimit(LCM_Free,0.f);J->SetLinearYLimit(LCM_Free,0.f);J->SetLinearZLimit(LCM_Free,0.f);
        J->SetAngularTwistLimit(ACM_Free,0.f);J->SetAngularSwing1Limit(ACM_Free,0.f);J->SetAngularSwing2Limit(ACM_Free,0.f);
        J->SetDisableCollision(true);J->SetProjectionEnabled(false);J->RegisterComponent();
        J->SetConstrainedComponents(Deck,NAME_None,Lower.Get(),NAME_None);
        LocalFilter=J;
    }
    void Make(int Id,AActor* Owner,AStudyGameMode* Mode,UMaterialInterface* Paint)
    {
        const bool Bar=Id<PieceCount&&DeskCircuit::Long(Id);
        auto Size=Device(Id)?FVector(60,60,10):FVector(Bar?60:20,20,10);
        Lower=Collider(Owner,Size);
        if(Device(Id))Upper=Collider(Owner,Id==Source?FVector(30,30,14):FVector(34,34,46));
        if(!Device(Id)&&!Copper(Id))
        {
            auto* Ash=Attach<UStaticMeshComponent>(Owner);Face=Ash;
            Ash->SetStaticMesh(Mode->WoodMesh());Ash->SetRelativeScale3D(Size*.064);
            auto* Finish=MID::Create(Mode->WoodMaterial(),Ash);
            Finish->SetVectorParameterValue(TEXT("Dims"),FLinearColor(float(Size.X),float(Size.Y),float(Size.Z)));
            Finish->SetVectorParameterValue(TEXT("GrainAxis"),FLinearColor(0,1,2));
            Finish->SetVectorParameterValue(TEXT("BoardSlice"),FLinearColor(.35f,.021f*Id,.735f));
            Ash->SetMaterial(0,Finish);
            // Two small end bands make an insulating sample identifiable
            // against a bridge made of the same ash. No added contact faces.
            Inlay=Attach<Mesh>(Owner);
            Parts Stamp;
            for(int Side:{-1,1})
            {
                Stamp.Plank(Side*(Size.X*.5-3.),0.,10.03,1.35,16.,.035,0x653920);
                Stamp.Plank(Side*(Size.X*.5-5.),0.,10.03,.62,16.,.035,0x734122);
            }
            auto* Ink=MID::Create(Paint,Inlay.Get());
            Stamp.Apply(Inlay.Get(),0,Ink);
            Inlay->SetCastShadow(false);
        }
        else
        {
            auto* Shape=Attach<Mesh>(Owner);Face=Shape;
            Parts Core,Lens;Model(Core,Lens,Id);
            auto* Skin=MID::Create(Paint,Shape);
            Skin->SetVectorParameterValue(TEXT("Surface"),FLinearColor(.31f,.42f,0,1));
            Skin->SetVectorParameterValue(TEXT("Options"),FLinearColor(.5f,0,.18f,0));
            Core.Apply(Shape,0,Skin);
            if(Id>=LampOne)
            {
                auto* Glass=MID::Create(Paint,Shape);Glow=Glass;
                Glass->SetVectorParameterValue(TEXT("Options"),FLinearColor(.5f,0,.04f,0));
                Lens.Apply(Shape,1,Glass);
                auto* Beam=NewObject<UPointLightComponent>(Owner,NAME_None,RF_Transient);Light=Beam;
                Beam->SetMobility(EComponentMobility::Movable);Beam->SetupAttachment(Owner->GetRootComponent());
                Beam->SetCastShadows(false);Beam->SetVisibility(false);
                Beam->SetIntensityUnits(ELightUnits::Candelas);
                Beam->SetSourceRadius(10.f*6.4f);Beam->SetAttenuationRadius(160.f*6.4f);
                Beam->SetLightColor(Id==LampOne?FLinearColor(1.f,.56f,.19f):FLinearColor(.19f,.76f,1.f));
                Beam->SetVolumetricScatteringIntensity(0.f);Beam->SetSpecularScale(.42f);
                Beam->SetIntensity(0.f);Beam->RegisterComponent();
            }
        }
        Face->SetCastShadow(Id<LampOne);Face->SetLightingChannels(true,true,false);
    }
    void Apply(int Id,Pose P,bool Powered,const FTransform& T,bool Riding)
    {
        if(!Face.IsValid())return;
        const FVector Loc=FRoomWire::MM(P)*6.4;
        auto X=[&](FVector Point){return T.TransformPosition(Point/6.4)*6.4;};
        const FQuat Rotation=T.GetRotation()*FRotator(0.,P.Dir*90.,0.).Quaternion();
        if(Riding||WasRiding||!(P==Last))
        {
            const auto Collision=P.Present?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision;
            if(P.Present)
            {
                if(Id<PieceCount&&DeskCircuit::Bin(Id)==2)
                {
                    Lower->SetBoxExtent(FVector(60.-P.Retract,20.,10.)*3.2,false);
                    Face->SetRelativeScale3D(FVector((60.-P.Retract)/60.,1.,1.));
                }
                Lower->SetWorldLocationAndRotation(X(Loc+FVector(0,0,32)),Rotation,false,nullptr,ETeleportType::TeleportPhysics);
                if(Upper.IsValid())Upper->SetWorldLocationAndRotation(X(Loc+FVector(0,0,Id==Source?17.:33.)*6.4),Rotation,false,nullptr,ETeleportType::TeleportPhysics);
                Face->SetWorldLocationAndRotation(X(Loc+FVector(0,0,Device(Id)||Copper(Id)?0.:32.)),Rotation,false,nullptr,ETeleportType::TeleportPhysics);
                if(Inlay.IsValid())Inlay->SetWorldLocationAndRotation(X(Loc),Rotation);
                if(Light.IsValid())Light->SetWorldLocation(X(Loc+FVector(0,0,39.)*6.4));
            }
            Lower->SetCollisionEnabled(Collision);
            if(Upper.IsValid())Upper->SetCollisionEnabled(Collision);
            Face->SetVisibility(P.Present);
            if(Inlay.IsValid())Inlay->SetVisibility(P.Present);
            Last=P;WasRiding=Riding;
        }
        if(Light.IsValid())
        {
            const bool On=P.Present&&Powered;
            if(Light->IsVisible()!=On && FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
                UE_LOG(LogTemp,Display,TEXT("JointLight frame=%llu part=%d on=%d cd=%.1f"),
                    GFrameCounter,Id+1,int(On),On?(Id==LampOne?139.:115.):0.);
            Light->SetIntensity(On?(Id==LampOne?139.f:115.f):0.f);
            Light->SetVisibility(On);
            Glow->SetVectorParameterValue(TEXT("Tint"),On?FLinearColor::White:FLinearColor(.405f,.478f,.505f));
            Glow->SetVectorParameterValue(TEXT("Glow"),!On?FLinearColor::Black:Id==LampOne?
                FLinearColor(6.35f,3.1f,.68f):FLinearColor(.7f,3.85f,6.8f));
        }
    }
};
}

struct FWireStage
{
    TWeakObjectPtr<AActor> Actor;
    TWeakObjectPtr<UProceduralMeshComponent> Arrow;
    TWeakObjectPtr<UProceduralMeshComponent> Draft;
    TWeakObjectPtr<UMaterialInstanceDynamic> Ghost;
    TWeakObjectPtr<UMaterialInterface> Paint;
    WireArt::Item Items[FreeCircuit::FieldSize];
    int Previous=-1;
    bool Make(UWorld* World)
    {
        using namespace WireArt;
        Paint=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/ImportedArt/M_GLTF_0_0.M_GLTF_0_0"));
        auto* Glass=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/ImportedArt/M_GLTF_2_0.M_GLTF_2_0"));
        if(!Paint.IsValid()||!Glass)return false;
        FActorSpawnParameters Params;Params.ObjectFlags|=RF_Transient;
        auto* Host=World->SpawnActor<AActor>(Params);Actor=Host;
        if(!Host)return false;
        auto* Root=NewObject<USceneComponent>(Host,NAME_None,RF_Transient);
        Host->SetRootComponent(Root);
        Root->SetMobility(EComponentMobility::Movable);Root->RegisterComponent();
        Draft=Attach<Mesh>(Host);
        Draft->SetCastShadow(false);Draft->SetVisibility(false);
        Ghost=MID::Create(Glass,Draft.Get());
        Ghost->SetVectorParameterValue(TEXT("Options"),FLinearColor(.5f,1.f,0,0));
        Draft->SetMaterial(0,Ghost.Get());
        Arrow=Attach<Mesh>(Host);
        Arrow->SetCastShadow(false);Arrow->SetVisibility(false);
        Parts Mark;
        Mark.Plank(0,0,10.18,15.,14.,.26,0x122D37,.36);
        for(int K=0;K<5;++K)
            Mark.Plank(4.-K*1.6,0,10.87,1.63,2.+K*2.,.04,0xA2F9D7);
        auto* ArrowPaint=MID::Create(Paint.Get(),Arrow.Get());
        ArrowPaint->SetVectorParameterValue(TEXT("Options"),FLinearColor(.5f,0,.36f,0));
        Mark.Apply(Arrow.Get(),0,ArrowPaint);
        return true;
    }
};
AActor* FRoomWire::Rig() const {return Stage?Stage->Actor.Get():nullptr;}
int FRoomWire::FindBody(const UPrimitiveComponent* C) const
{
    if(!C||!Stage||C->GetOwner()!=Rig())return -1;
    for(int I=0;I<FreeCircuit::FieldSize;++I)
    {
        const auto& Item=Stage->Items[I];
        if(Item.Lower.Get()==C||Item.Upper.Get()==C)return I;
    }
    return -1;
}
void FRoomWire::Release()
{
    if(auto* A=Rig())A->Destroy();
    Stage.Reset();
    auto& Bus=UI.Power;
    if(!(Bus.RoomSignal==FDeskSignal{}))
    {
        Bus.RoomSignal={};Bus.OnWireSignal.Broadcast(Bus.RoomSignal);
    }
}
void FRoomWire::Render()
{
    using namespace FreeCircuit;
    const auto Live=SolidLayout();
    if(!Stage)
    {
        if(!Active&&Live==Layout{})return;
        Stage=MakeShared<FWireStage>();
        if(!Stage->Make(UI.P.GetWorld()))
        {
            Release();Active=false;UI.Notice(TEXT("随身布线器材未能载入"));return;
        }
    }
    auto* Mode=UI.P.GetWorld()->GetAuthGameMode<AStudyGameMode>();
    for(int I=0;I<FieldSize;++I)
    {
        auto& Item=Stage->Items[I];
        if(Live.Nodes[I].Present&&!Item.Face.IsValid())
            Item.Make(I,Rig(),Mode,Stage->Paint.Get());
        Item.Apply(I,Live.Nodes[I],I>=LampOne&&Supply.Lit(I-LampOne),Transport(I),Live.Hosts[I]!=0);
        auto* Deck=UI.B.Parts.Find(Live.Hosts[I]);
        Item.Follow(Deck?Deck->Body.Get():nullptr);
    }
    Stage->Arrow->SetVisibility(Live.Slider>=0);
    if(Live.Slider>=0)
    {
        const auto P=Live.Nodes[Live.Slider];
        Stage->Arrow->SetWorldLocationAndRotation(SiteMM(Live.Slider)*6.4,Transport(Live.Slider).GetRotation()*FRotator(0.,P.Dir*90.,0.).Quaternion());
    }
    Preview();
}
void FRoomWire::Preview()
{
    if(!Stage)return;
    auto* Ghost=Stage->Draft.Get();
    const bool Visible=Active&&Site.Present&&Hand>=0&&Error!=TEXT("Behind")&&Error!=TEXT("Reach");
    Ghost->SetVisibility(Visible);
    if(!Visible)return;
    if(Stage->Previous!=Hand)
    {
        WireArt::Parts Body,Lens;WireArt::Model(Body,Lens,Hand);
        Body.Apply(Ghost,0,Stage->Ghost.Get());Lens.Apply(Ghost,1,Stage->Ghost.Get());
        Stage->Previous=Hand;
    }
    const auto Tint=Error.IsEmpty()?FLinearColor(1.f,1.f,.97f,.57f):FLinearColor(1.f,.09f,.09f,.5f);
    Stage->Ghost->SetVectorParameterValue(TEXT("Tint"),Tint);
    Ghost->SetRelativeScale3D(FVector((60.-Site.Retract)/60.,1.,1.));
    auto T=CarryMap(PlacementHost);
    Ghost->SetWorldLocationAndRotation(T.TransformPosition(MM(Site))*6.4,T.GetRotation()*FRotator(0.,Dir*90.,0.).Quaternion());
}

// One translational DOF, no rotation while sliding. The copper collider is
// the actual conductive prism. Read back centre after every accepted sweep.
int FRoomWire::SweepStep(int Amount,int Direction,FString& Reason)
{
    using namespace FreeCircuit;
    const int I=L.Slider;
    if(!Stage||I<0||!Stage->Items[I].Lower.IsValid()){Reason=TEXT("missing");return 0;}
    auto* Moving=Stage->Items[I].Lower.Get();
    const FVector Start=Moving->GetComponentLocation();
    auto Carrier=Transport(I);
    const FVector Axis=Carrier.TransformVectorNoScale(FVector(DX(Direction),DY(Direction),0));
    const FVector Expected=Carrier.TransformPosition(MM(L.Nodes[I])+FVector(0,0,5))*6.4;
    if(!Start.Equals(Expected,.0064)){Reason=TEXT("transform");return 0;}
    int Cap=Amount;
    const Solid A=Body(I,L.Nodes[I]);
    auto Limit=[&](Solid Obstacle,const TCHAR* Type,int Skin=0)
    {
        const int Near=Clearance(A,Obstacle,Direction,Cap,Skin);
        if(Near<Cap){Cap=Near;Reason=Type;}
    };
    // Pairwise exact sweeps of the cardinal box colliders, including siblings
    // on this actor. No visual bounds or mesh names enter this calculation.
    for(int J=0;J<FieldSize;++J)if(I!=J&&L.Nodes[J].Present&&L.Hosts[I]==L.Hosts[J])
    {
        Limit(Body(J,L.Nodes[J]),!Device(J)&&!Copper(J)?TEXT("Wood"):TEXT("Part"));
        if(Device(J))Limit(Housing(J,L.Nodes[J]),TEXT("Part"));
    }
    TArray<FBox> Timber;
    if(!L.Hosts[I])UI.B.WireObstacles(Timber);
    for(const auto& Box:Timber)
    {
        const auto Low=Box.Min*(U/6.4),High=Box.Max*(U/6.4);
        Limit({int(FMath::RoundToInt(Low.X)),int(FMath::RoundToInt(Low.Y)),int(FMath::RoundToInt(Low.Z)),
             int(FMath::RoundToInt(High.X)),int(FMath::RoundToInt(High.Y)),int(FMath::RoundToInt(High.Z))},TEXT("Wood"),10);
    }
    if(Cap<=0)return 0;
    // World and player use their actual collision geometry. The query is
    // inset by the ordinary builder's .01 mm clearance on the grazing axes.
    FCollisionQueryParams Q(SCENE_QUERY_STAT(RoomCopperSweep),false);
    SkipSelf(Q,I);
    for(int J=0;J<FieldSize;++J)if(I!=J&&L.Hosts[I]==L.Hosts[J])SkipSelf(Q,J);
    if(auto* On=UI.B.Parts.Find(L.Hosts[I]);On&&On->Body.IsValid())Q.AddIgnoredComponent(On->Body.Get());
    const FCollisionShape Shape=FCollisionShape::MakeBox(FVector(9.99,9.99,4.99)*6.4);
    for(auto Channel:{ECC_Visibility,ECC_Pawn})
    {
        FHitResult Hit;
        if(Cap>0&&UI.P.GetWorld()->SweepSingleByChannel(Hit,Start,Start+Axis*(Cap*6.4/U),Carrier.GetRotation(),Channel,Shape,Q))
        {
            const int UntilHit=Hit.bStartPenetrating?0:int(FMath::FloorToDouble(Hit.Distance*U/6.4));
            if(UntilHit<Cap)
            {
                Cap=FMath::Max(0,UntilHit);
                // Chaos may still be separating the two impacting shapes.
                // Keep all blockers active and re-sweep next step; friction keeps
                // reducing velocity. Never ignore a collider or teleport past it.
                if(Passive && Hit.bStartPenetrating && Hit.GetComponent()==ImpactBlade.Get() && L.Offset==BeforePush.Offset)
                {
                    Reason=TEXT("Separating");
                    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
                        UE_LOG(LogTemp,Display,TEXT("RailSkin frame=%llu penetration=%.5f normal=%.6f speed=%.3f"),
                               GFrameCounter,Hit.PenetrationDepth/6.4,Hit.Normal.Dot(Axis),Coast.Speed);
                    return 0;
                }
                Reason=Hit.GetActor()==&UI.P?TEXT("Player"):UI.B.WoodUnder(Hit.GetComponent())?TEXT("Wood"):TEXT("Room");
            }
        }
    }
    const int Sign=L.Nodes[I].Dir==Direction?1:-1;
    auto Legal=[&](int Length)
    {
        auto Proposal=L;
        Proposal.Nodes[I]=L.AtTravel(L.Offset+Length*Sign);
        return Check(Proposal,I,false);
    };
    if(Cap>0)
    {
        // Never step over an unsupported void. No integration slice is
        // longer than the short block, even below 15 fps.
        for(int StartAt=0;StartAt<Cap;StartAt+=2*U)
        {
            const int Test=FMath::Min(Cap,StartAt+2*U);
            const auto Issue=Legal(Test);
            if(Issue.IsEmpty())continue;
            int A0=StartAt,B0=Test;
            while(A0+1<B0)
            {
                const int Mid=(A0+B0)/2;
                if(Legal(Mid).IsEmpty())A0=Mid;else B0=Mid;
            }
            Cap=A0;Reason=Issue;break;
        }
    }
    if(Cap<=0)return 0;
    // Keep engine sweep enabled for bodies that might have moved since
    // sampling. Never infer contact from the desired travel or motor phase.
    FHitResult Impact;
    const auto* Deck=UI.B.Parts.Find(L.Hosts[I]);
    if(Deck&&Deck->Body.IsValid())Moving->IgnoreComponentWhenMoving(Deck->Body.Get(),true);
    Moving->MoveComponent(Axis*(Cap*6.4/U),Moving->GetComponentQuat(),true,&Impact,MOVECOMP_NoFlags,ETeleportType::None);
    if(Deck&&Deck->Body.IsValid())Moving->IgnoreComponentWhenMoving(Deck->Body.Get(),false);
    if(Impact.bBlockingHit&&FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
        UE_LOG(LogTemp,Display,TEXT("WireBlock frame=%llu rail=%d wood=%d metal=%d"),GFrameCounter,I,UI.B.WoodUnder(Impact.GetComponent()),FindBody(Impact.GetComponent()));
    const FVector Delta=Moving->GetComponentLocation()-Start;
    const int Actual=FMath::Clamp(int(FMath::RoundToInt((Delta|Axis)*U/6.4)),0,Cap);
    if(Actual!=Cap)Reason=Impact.GetActor()==&UI.P?TEXT("Player"):TEXT("BodyHit");
    if(!(Delta-Axis*(Actual*6.4/U)).IsNearlyZero(.0064)||!Legal(Actual).IsEmpty())
    {
        Moving->SetWorldLocation(Start,false,nullptr,ETeleportType::TeleportPhysics);
        Reason=TEXT("constraint");return 0;
    }
    return Actual;
}

// Only skip the old identity in replacement and undo. All other colliders
// continue to participate in visibility tests, including other conductors.
void FRoomWire::SkipSelf(FCollisionQueryParams& Query,int Id) const
{
    if(!Stage||Id<0||Id>=FreeCircuit::FieldSize)return;
    if(auto* Box=Stage->Items[Id].Lower.Get())Query.AddIgnoredComponent(Box);
    if(auto* Box=Stage->Items[Id].Upper.Get())Query.AddIgnoredComponent(Box);
}
bool FRoomWire::Sample(FWireContact& Out) const{return SampleAt(L.Slider,Out);}
bool FRoomWire::SampleAt(int Id,FWireContact& Out)const
{
    using namespace FreeCircuit;
    if(!L.Rail(Id))return false;
    if(!Stage||Id<0||Id==Hand||!L.Nodes[Id].Present)return false;
    auto* C=Stage->Items[Id].Lower.Get();
    if(!C||!C->IsRegistered()||!C->IsCollisionEnabled())return false;
    Out.PartId=Id+1;
    Out.SampleMM=C->GetComponentLocation()/6.4;
    Out.ExtentMM=C->GetScaledBoxExtent()/6.4;
    Out.Axis=Transport(Id).TransformVectorNoScale(FVector(DX(L.Nodes[Id].Dir),DY(L.Nodes[Id].Dir),0.));
    Out.TravelMM=L.Travel(Id)/1000.;
    return Out.ExtentMM.Equals(FVector(10.,10.,5.),.001)&&Out.Axis.Equals(C->GetForwardVector(),.00001);
}
bool FDeskPower::ReadWireContact(FWireContact& Sample) const
{
    Sample={};
    return IsInGameThread()&&Session&&Session->Wire&&Session->Wire->Sample(Sample);
}
// Accumulate the strongest closing normal impulse from this solver frame only.
// A tilted timber face is accepted by the real rigid-body contact, never its AABB.
// No actor moves inside the hit callback. The next game tick sweeps the actual rail.
void FDeskPower::RecordImpact(int32 Wood,UBoxComponent* Driver,UPrimitiveComponent* Peer,
    const FVector& PointUU,const FVector& Normal,const FVector& Impulse)
{
    FWireContact Sample;
    if(!IsInGameThread()||!Session||!Session->Wire||!IsValid(Driver)||!IsValid(Peer)||
       !Driver->IsSimulatingPhysics()||!Peer->IsPhysicsCollisionEnabled()||
       Impulse.ContainsNaN()||Normal.ContainsNaN()||PointUU.ContainsNaN())return;
    auto& Tool=*Session->Wire;
    auto& UI=Tool.UI;
    int RailId=Tool.FindBody(Peer);
    if(!Tool.SampleAt(RailId,Sample))return;
    // Do not consume repeated solver callbacks during the same outbound coast.
    if((RailId==Tool.L.Slider&&((Tool.Returning&&Tool.RailVelocity>0.)||Tool.Sliding))||Tool.Hand>=0||Tool.FindBody(Peer)!=Sample.PartId-1||
       !UI.B.PivotTool||!UI.B.Articulated(Wood)||UI.B.WoodUnder(Driver)!=Wood||
       Driver->GetWorld()!=UI.P.GetWorld()||Peer->GetWorld()!=UI.P.GetWorld()||
       UI.B.bDirty||UI.B.bReadOnly||Session->Vault.ReadOnly||
       !UI.InWorld||UI.Transition||UI.P.bHarbor||UI.Page!=Room::Page::Play||
       UI.Display.Busy()||UI.P.GetWorld()->IsPaused()||Editing())return;
    const FVector HitOffset=PointUU/6.4-Sample.SampleMM;
    const double Side=HitOffset.Dot(Sample.Axis);
    const auto Up=Tool.Transport(RailId).GetRotation().GetAxisZ();
    const double Across=HitOffset.Dot(Up.Cross(Sample.Axis));
    const double Projected=Impulse.Dot(Sample.Axis);
    const double Speed=FreeCircuit::Glide::Launch(Projected);
    const double Alignment=FMath::Abs(Normal.Dot(Sample.Axis));
    const double Sign=Side<0.?1.:-1.;
    // Solver contacts have a finite skin. The other two faces cannot drive the rail.
    const bool EndFace=FMath::Abs(FMath::Abs(Side)-10.)<=1.0 && FMath::Abs(Across)<=11. &&
        FMath::Abs(HitOffset.Dot(Up))<=6. && Alignment>.08;
    const bool CanMove=Sign>0 ? Tool.L.Travel(RailId)<FreeCircuit::Stroke : Tool.L.Travel(RailId)>0;
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")) && Impulse.Size()>1.)
        UE_LOG(LogTemp,Display,TEXT("RailHit frame=%llu world=%s wood=%d part=%d side=%.5f cross=%.5f z=%.5f normal=%.6f projected=%.6f speed=%.4f valid=%d"),
            GFrameCounter,*UI.B.CircuitWorldId(),Wood,Sample.PartId,Side,Across,HitOffset.Z,Alignment,Projected,Speed,int(EndFace&&CanMove&&FMath::Abs(Projected)>.001));
    if(!EndFace||!CanMove||!FMath::IsFinite(Projected)||FMath::Abs(Projected)<=.001)return;
    auto& Hit=Tool.Impacts.FindOrAdd((int64(Wood)<<16)+RailId);
    if(Hit.Frame==GFrameCounter && FMath::Abs(Hit.Velocity)>=FMath::Abs(Projected))return;
    Hit.Blade=Driver;Hit.Metal=Peer;Hit.Wood=Wood;Hit.Part=Sample.PartId;
    Hit.Frame=GFrameCounter;Hit.Velocity=Sign*FMath::Abs(Projected);Hit.Center=Sample.SampleMM;Hit.World=UI.B.CircuitWorldId();
}

void FRoomWire::ConsumeImpact()
{
    if(Impacts.IsEmpty())return;
    auto All=MoveTemp(Impacts);Impacts.Reset();const int Focus=L.Slider;
    for(int I=0;I<int(L.Parked.size());++I)if(L.Rail(I))
    {
        for(const auto& Entry:All)if(Entry.Value.Part==I+1)Impacts.Add(Entry.Key,Entry.Value);
        if(!Impacts.IsEmpty()){FocusGuide(I);ConsumeRail();}
    }
    FocusGuide(Focus);
}
void FRoomWire::ConsumeRail()
{
    if(Impacts.IsEmpty())return;
    auto Batch=MoveTemp(Impacts);Impacts.Reset();
    FWireContact NowContact;
    if(Sliding||Hand>=0||UI.Transition||!UI.InWorld||UI.P.bHarbor||UI.Display.Busy()||
       UI.B.bDirty||UI.B.bReadOnly||Parent.Vault.ReadOnly||UI.Page!=Room::Page::Play||Parent.Opened||
       UI.P.GetWorld()->IsPaused()||!this->Sample(NowContact))return;
    double Net=0.;
    FImpact Hit,Positive,Negative;
    uint64 Newest=0;
    for(const auto& Entry:Batch)Newest=FMath::Max(Newest,Entry.Value.Frame);
    for(const auto& Pair:Batch)
    {
        const auto& Event=Pair.Value;
        if(Newest!=Event.Frame||GFrameCounter>Event.Frame+1||Event.World!=UI.B.CircuitWorldId()||
           !Event.Blade.IsValid()||!Event.Metal.IsValid()||!UI.B.Articulated(Event.Wood)||
           UI.B.WoodUnder(Event.Blade.Get())!=Event.Wood||!Event.Blade->IsSimulatingPhysics()||
           NowContact.PartId!=Event.Part||FindBody(Event.Metal.Get())!=Event.Part-1||
           (!L.Hosts[L.Slider]&&!NowContact.SampleMM.Equals(Event.Center,.001)))continue;
        Net+=Event.Velocity;
        if(Event.Velocity>Positive.Velocity)Positive=Event;
        if(Event.Velocity<Negative.Velocity)Negative=Event;
        UE_LOG(LogTemp,Display,TEXT("MultiImpact frame=%llu wood=%d part=%d axial=%.5f"),GFrameCounter,Event.Wood,Event.Part,Event.Velocity);
    }
    Hit=Net>0.?Positive:Negative;
    Hit.Velocity=FMath::Sign(Net)*FreeCircuit::Glide::Launch(Net);
    if(!Hit.Wood||FMath::Abs(Hit.Velocity)<=0.)return;
    Push(Hit.Velocity>0.?FreeCircuit::Stroke:0,0,true);
    if(!Sliding)return;
    Passive=true;
    ImpactBlade=Hit.Blade;
    ImpactWood=Hit.Wood;
    Coast.Speed=FMath::Abs(Hit.Velocity);
    UE_LOG(LogTemp,Display,TEXT("RailTransfer frame=%llu hitFrame=%llu world=%s wood=%d part=%d start=%d v=%.4f"),
           GFrameCounter,Hit.Frame,*Hit.World,Hit.Wood,Hit.Part,L.Offset,Hit.Velocity);
}
// Optional mechanical input, game thread after the driving body settles.
// A finite request can only start at a verified contact. No angle threshold,
// cross-room contact or independent "turn light on" command exists.
bool FDeskPower::PushFromContact(int32 PartId,const UBoxComponent* Driver,double DeltaMM)
{
    using namespace FreeCircuit;
    FWireContact Sample;
    if(!ReadWireContact(Sample)||Sample.PartId!=PartId||!IsValid(Driver)||!Driver->IsRegistered()||
       !Driver->IsCollisionEnabled()||!FMath::IsFinite(DeltaMM)||FMath::Abs(DeltaMM)>40.||FMath::Abs(DeltaMM)<.001)return false;
    auto& Tool=*Session->Wire;
    auto& UI=Session->UI;
    if(Tool.Hand>=0||Tool.Sliding||UI.Transition||UI.P.bHarbor||!UI.InWorld||
       UI.Page!=Room::Page::Play||UI.B.bReadOnly||Session->Vault.ReadOnly||UI.Display.Busy()||
       UI.P.GetWorld()!=Driver->GetWorld()||Driver->GetOwner()==Tool.Rig()||
       UI.P.GetWorld()->IsPaused()||Editing())return false;
    // Reject non-cardinal drivers. World bounds are not a substitute for
    // contact with a tilted face. Use the actual three orthogonal axes.
    const FQuat Q=Driver->GetComponentQuat();
    const FVector Local=Driver->GetScaledBoxExtent()/6.4;
    FVector H=FVector::ZeroVector;
    for(int J=0;J<3;++J)
    {
        FVector V=FVector::ZeroVector;V[J]=1.;
        const FVector D=Q.RotateVector(V).GetAbs();
        if(D.GetMax()<1.-1.e-12)return false;
        H+=D*Local[J];
    }
    const auto C=Driver->GetComponentLocation()/6.4;
    if(C.ContainsNaN()||H.ContainsNaN()||C.GetAbsMax()>16000.||H.GetMin()<=.001||H.GetAbsMax()>16000.)return false;
    const auto A=(C-H)*U,B=(C+H)*U;
    const Solid DriverBox{int(FMath::RoundToInt(A.X)),int(FMath::RoundToInt(A.Y)),int(FMath::RoundToInt(A.Z)),
        int(FMath::RoundToInt(B.X)),int(FMath::RoundToInt(B.Y)),int(FMath::RoundToInt(B.Z))};
    const int Id=PartId-1;
    const auto Location=Tool.L.Nodes[Id];
    if(!Sample.SampleMM.Equals(FRoomWire::MM(Location)+FVector(0,0,5),.001))return false;
    if(!DriveFace(Body(Id,Location),DriverBox,(Location.Dir+(DeltaMM<0.?2:0))%4))return false;
    const int Target=FMath::Clamp(Tool.L.Offset+int(FMath::RoundToInt(DeltaMM*U)),0,Stroke);
    Tool.Push(Target,0,true);
    return Tool.Sliding;
}
