#include "KeyDeck.h"
#include "StudyFlight.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "StudyUnits.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "Engine/World.h"

namespace KeyDrive
{
    constexpr double U=StudyUnits::UUPerCm/10.;
    constexpr double Stroke=DormKeys::Stroke, Make=.75, Break=.20, Grace=.060;
}

void FKeyDeck::Start(UWorld* World,UStaticMesh* Cube,UMaterialInterface* Paint,bool Full)
{
    Trace=FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"));
    bStand=false;
    Design.Build(World,Cube,Paint,Full);
    Springs.SetNum(Design.Keys.Num());
    for(int32 I=0;I<Springs.Num();++I)
    {
        auto& Cap=Design.Keys[I];
        auto* B=Cap.Box;
        auto* BI=B->GetBodyInstance();
        check(BI && BI->IsValidBodyInstance());
        const int32 Peer=BI->GetPhysicsActorHandle()->GetGameThreadAPI().UniqueIdx().Idx;
        Identity.Add(Peer,I);
        Caps.Add(B,I);
        const auto C=B->GetComponentLocation()/KeyDrive::U, D=B->GetScaledBoxExtent()*(2./KeyDrive::U);
        UE_LOG(LogTemp,Display,TEXT("KeyBody id=%s peer=%d box=%s center=%.9f,%.9f,%.9f size=%.9f,%.9f,%.9f"),
            *Cap.Id,Peer,*B->GetName(),C.X,C.Y,C.Z,D.X,D.Y,D.Z);
    }
}

bool FKeyDeck::InTravel(UWorld* World,const FBox& Box)
{
    auto* GM=World->GetAuthGameMode<AStudyGameMode>();
    if(!GM) return false;
    const FBox Q(Box.Min/KeyDrive::U,Box.Max/KeyDrive::U);
    for(const auto& K:GM->Deck.Design.Keys)
    {
        FBox B=FBox::BuildAABB(K.Center,K.Size*.5);
        B.Min.Z-=KeyDrive::Stroke;
        if (B.Intersect(Q)) return true;
    }
    return false;
}

// Producer runs in the flight observer. Only consume copied numeric data on the game thread.
UBoxComponent* FStudyBuilder::HeldPrism() const { return IsHolding()?Flight->Box():nullptr; }

void FKeyDeck::SeparatingTops(FCollisionQueryParams& Params,double Bottom,const FVector& At,double Radius) const
{
    for(const auto& K:Design.Keys)
    {
        const auto E=K.Box->GetScaledBoxExtent();
        const auto C=K.Box->GetComponentLocation();
        if(FMath::Abs(At.X-C.X)>Radius+E.X || FMath::Abs(At.Y-C.Y)>Radius+E.Y) continue;
        if(FMath::Abs(Bottom-C.Z-E.Z)<=.001*KeyDrive::U) Params.AddIgnoredComponent(K.Box);
    }
}

void FKeyDeck::Sample(int64 Step,double Dt,double Wall,int32 Id,const FString& Token,
    const TArray<FKeyImpulse>& Impacts,bool Sleep,const FVector& Pos,const FQuat& Rotation,const FVector& SizeMM)
{
    auto* Found=Queue.FindByPredicate([&](const FLoad& Row){return Row.Step==Step;});
    auto& L=Found?*Found:Queue.AddDefaulted_GetRef();
    L.Step=Step;L.Dt=FMath::Max(L.Dt,Dt);L.Id=Id;L.Wall=Wall;
    L.Tokens.Add(Id,Token);SeenFlight.Add(Token);
    auto& Prior=ByFlight.FindOrAdd(Token);
    TArray<int32> Touch;
    for(const auto& Hit:Impacts)
    {
        const auto* Index=Identity.Find(Hit.Peer);
        if(!Index) continue;
        const auto& Key=Design.Keys[*Index];
        const auto& P=Hit.Point;
        const auto& N=Hit.Normal;
        const double Z=(Key.Box->GetComponentLocation().Z+Key.Box->GetScaledBoxExtent().Z)/KeyDrive::U;
        const bool Supported=Hit.J>1.e-6 && N.Z>.90 && Pos.Z>Z;
        if(Supported) Touch.AddUnique(*Index);
        if(Trace) UE_LOG(LogTemp,Display,TEXT("KeyImpact frame=%llu flight=%s step=%lld wood=%d key=%s peer=%d point=%.9f,%.9f,%.9f n=%.8f,%.8f,%.8f jz=%.14g top=%.8f centerZ=%.9f weight=%d wall=%.9f"),
          GFrameCounter,*Token,Step,Id,*Key.Id,Hit.Peer,P.X,P.Y,P.Z,N.X,N.Y,N.Z,Hit.J,Z,Pos.Z,int(Supported),Wall);
    }
    // A sleeping body has no fresh impulse. Reuse only its last solver contact in the same flight.
    if(Sleep&&Touch.IsEmpty())for(int32 I:Prior)
    {
        auto* Cap=Design.Keys[I].Box;
        if(Cap&&Cap->IsRegistered()&&Cap->IsCollisionEnabled()&&Pos.Z>Cap->GetComponentLocation().Z/KeyDrive::U&&
           Cap->OverlapComponent(Pos*KeyDrive::U,Rotation,FCollisionShape::MakeBox((SizeMM*.5+FVector(0,0,.08))*KeyDrive::U)))
            Touch.AddUnique(I);
    }
    Prior=Touch;
    for(int32 I:Touch)
    {
        L.Hits.AddUnique(I);
        L.Owners.FindOrAdd(I).AddUnique(Id);
    }
}

void FKeyDeck::Press(AStudyCharacter& Player,const FLoad& L,int32 Foot)
{
    using namespace KeyDrive;
    Time+=L.Dt;
    ++Serial;
    TArray<FString> Down,Up;
    bool Feet=false,Wood=false;TArray<int32> Contributors;
    for(int32 I=0;I<Springs.Num();++I)
    {
        auto& S=Springs[I];
        const bool F=I==Foot, W=L.Hits.Contains(I);
        if(!F && !W && !S.On && S.Depth<=0.) continue;
        const int32 SourceId=W?L.Owners.FindChecked(I)[0]:0;
        if(W)
        {
            const auto& Loads=L.Owners.FindChecked(I);
            for(int32 Id:Loads)Contributors.AddUnique(Id);
            if(Trace&&L.Tokens.Num()>1)for(int32 Id:Loads)
                UE_LOG(LogTemp,Display,TEXT("MultiKeyLoad frame=%llu stamp=%lld key=%s wood=%d token=%s count=%d"),
                     GFrameCounter,L.Step,*Design.Keys[I].Id,Id,*L.Tokens.FindChecked(Id),Loads.Num());
        }
        const double Before=S.Depth;
        const bool Was=S.On;
        if(F||W)
        {
            // The detent yields 0.8 mm on first loading. Then the stem travels at 34 mm/s.
            S.Unloaded=0.;
            S.Depth=FMath::Min(Stroke,FMath::Max(.8,S.Depth+34.*L.Dt));
            if(!S.On && S.Depth>=Make){ S.On=true; Down.Add(Design.Keys[I].Id); Feet|=F; Wood|=W; }
        }
        else
        {
            double Old=S.Unloaded; S.Unloaded+=L.Dt;
            const double ReturnTime=FMath::Max(0.,S.Unloaded-FMath::Max(Old,Grace));
            S.Depth=FMath::Max(0.,Before-26.*ReturnTime);
            if(S.Depth<Before)
            {
                // A stationary held prism under an obstruction must never be squeezed by the return.
                if(auto* Held=Player.Builder.HeldPrism())
                {
                    const auto& K=Design.Keys[I];
                    FVector E=K.Box->GetScaledBoxExtent();
                    E.Z+=(Before-S.Depth)*U*.5;
                    FVector C=K.Center*U; C.Z-=(Before+S.Depth)*U*.5;
                    if(Held->OverlapComponent(C,FQuat::Identity,FCollisionShape::MakeBox(E)))
                    {
                        S.Depth=Before;
                        if(Trace) UE_LOG(LogTemp,Display,TEXT("KeyReturnBlocked frame=%llu step=%lld key=%s"),GFrameCounter,Serial,*K.Id);
                    }
                }
            }
            // Stop only the return of an already-closed switch. Use the actual
            // grounded capsule and nominal CMC floor clearance, never create a load.
            if(S.On && S.Depth<Before && Player.GetCharacterMovement()->IsMovingOnGround())
            {
                const auto& K=Design.Keys[I];
                const auto P=Player.GetActorLocation()/U;
                const auto* Body=Player.GetCapsuleComponent();
                const double R=Body->GetScaledCapsuleRadius()/U;
                const double Sole=P.Z-Body->GetScaledCapsuleHalfHeight()/U;
                const double DX=FMath::Max(0.,FMath::Abs(P.X-K.Center.X)-K.Size.X*.5);
                const double DY=FMath::Max(0.,FMath::Abs(P.Y-K.Center.Y)-K.Size.Y*.5);
                const double DZ=FMath::Max(0.,Sole+R-2.15/U-K.Center.Z-K.Size.Z*.5);
                if(DX*DX+DY*DY+DZ*DZ<=R*R)
                {
                    S.Depth=Before;
                    if(Trace) UE_LOG(LogTemp,Display,TEXT("KeyReturnFoot frame=%llu step=%lld key=%s radius=%.9f dx=%.9f dy=%.9f dz=%.9f"),GFrameCounter,Serial,*K.Id,R,DX,DY,DZ);
                }
            }
            if(S.On && S.Depth<=Break){ S.On=false; Up.Add(Design.Keys[I].Id); }
        }
        if(S.On!=Was)
        {
            const auto& Cap=Design.Keys[I];
            Player.SoundEvent(S.On?(W?ERoomCue::WoodDown:ERoomCue::FootDown):ERoomCue::SpringUp,
                Cap.Center,Cap.Id);
        }
        if(Trace) UE_LOG(LogTemp,Display,TEXT("KeyMotion frame=%llu step=%lld t=%.9f dt=%.9f key=%s foot=%d wood=%d flight=%s sub=%lld before=%.9f depth=%.9f idle=%.9f on=%d transition=%d"),
            GFrameCounter,Serial,Time,L.Dt,*Design.Keys[I].Id,int(F),SourceId,W?*L.Tokens.FindChecked(SourceId):TEXT("-"),L.Step,Before,S.Depth,S.Unloaded,int(S.On),int(S.On)-int(Was));
    }
    if(Down.Num()||Up.Num())
    {
        Contributors.Sort();
        const FString Source=Wood?FString(Feet?TEXT("Foot+Wood"):TEXT("Wood"))+FString::JoinBy(Contributors,TEXT("+"),[](int32 Id){return FString::FromInt(Id);}):Feet?TEXT("Foot"):TEXT("Release");
        Player.Builder.TypeStep(Player,Serial,Down,Up,Source);
    }
}

void FKeyDeck::Update(AStudyCharacter& Player,double Dt)
{
    using namespace KeyDrive;
    auto& B=Player.Builder;
    B.PollKeyContacts();
    if (bStand) Stand(Player,Dt);
    auto* Move=Player.GetCharacterMovement();
    const auto& Floor=Move->CurrentFloor;
    const auto& H=Floor.HitResult;
    const auto P=Player.GetActorLocation()/U;
    const double Feet=P.Z-Player.GetCapsuleComponent()->GetScaledCapsuleHalfHeight()/U;
    const int32* Key=Caps.Find(H.GetComponent());
    const bool Grounded=Move->IsMovingOnGround() && Floor.IsWalkableFloor();
    const int32 Foot=Key && Grounded && H.ImpactNormal.Z>.70 ? *Key:INDEX_NONE;
    Under=Foot>=0 ? Design.Keys[Foot].Id:FString();
    const FVector Offset=P-DormKeys::At(0.,0.,0.);
    bNear=FMath::Abs(Offset.X)<520. && FMath::Abs(Offset.Y)<620. && Feet>DormKeys::Top-66.;
    if(Trace && (bNear || Foot>=0))
    {
        const FVector Q=H.ImpactPoint/U;
        UE_LOG(LogTemp,Display,TEXT("KeyFoot frame=%llu wall=%.9f dt=%.9f key=%s component=%s base=%s grounded=%d pos=%.9f,%.9f,%.9f scale=%.12f feet=%.9f point=%.9f,%.9f,%.9f nz=%.9f gap=%.9f"),
          GFrameCounter,FPlatformTime::Seconds(),Dt,Foot>=0?*Under:TEXT("-"),*GetNameSafe(H.GetComponent()),*GetNameSafe(Player.GetMovementBaseObject()),int(Grounded),
          P.X,P.Y,P.Z,Player.GetBodyScale(),Feet,Q.X,Q.Y,Q.Z,H.ImpactNormal.Z,Floor.FloorDist/U);
    }
    if(!Queue.Num()){ FLoad& L=Queue.AddDefaulted_GetRef(); L.Dt=Dt; }
    Queue.Sort([](const FLoad& A,const FLoad& B){return A.Step<B.Step;});
    for(const auto& L:Queue)
    {
        if(L.Id&&L.Step<=LastMerged)continue;
        if(L.Id)LastMerged=L.Step;
        if(Trace&&L.Tokens.Num()>1&&L.Hits.Num())UE_LOG(LogTemp,Display,TEXT("MultiKeyStep frame=%llu stamp=%lld dt=%.8f sources=%d keys=%d"),
            GFrameCounter,L.Step,L.Dt,L.Tokens.Num(),L.Hits.Num());
        Press(Player,L,Foot);
    }
    if(SeenFlight.Num())for(auto It=ByFlight.CreateIterator();It;++It)
        if(!SeenFlight.Contains(It.Key()))It.RemoveCurrent();
    SeenFlight.Reset();
    Queue.Reset();
    for(int32 I=0;I<Springs.Num();++I)
    {
        const auto& K=Design.Keys[I];
        const auto& S=Springs[I];
        if(K.bLit==S.On && FMath::Abs(K.Center.Z-K.Box->GetComponentLocation().Z/U-S.Depth)<1.e-7)continue;
        Design.Travel(I,S.Depth,S.On);
        if(Trace) UE_LOG(LogTemp,Display,TEXT("KeyTravel frame=%llu step=%lld key=%s depth=%.9f top=%.9f lit=%d"),
            GFrameCounter,Serial,*K.Id,S.Depth,(K.Box->GetComponentLocation().Z+K.Box->GetScaledBoxExtent().Z)/U,int(K.bLit));
    }
    Design.Power(B.PortalOpen);
}

void FKeyDeck::Stand(AStudyCharacter&,double){}
