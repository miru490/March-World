#include "StudyFlight.h"
#include "StudyGameMode.h"
#include "StudyCharacter.h"
#include "GameFramework/PlayerController.h"
#include "DormScene.h"

#include "StudyUnits.h"
#include "StudyWood.h"
#include "Chaos/Collision/PBDCollisionConstraint.h"
#include "Chaos/ImplicitObject.h"
#include "Chaos/PBDRigidsEvolutionGBF.h"
#include "Chaos/ShapeInstance.h"
#include "Chaos/SimCallbackObject.h"
#include "Components/BoxComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "PBDRigidsSolver.h"
#include "Physics/Experimental/PhysInterface_Chaos.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"

namespace StudyFlightPrivate
{
    constexpr double MM = StudyUnits::UUPerCm / 10.;
    constexpr double Duration = .25;
    constexpr double CornerLimit = .05; // mm
    constexpr double LinearLimit = .20; // mm/s
    constexpr double AngularLimit = .02; // radians/s

    struct FReaction { int32 Peer; double Vertical; FVector Point, Normal; };
    struct FStep
    {
        TArray<FKeyImpulse> KeyImpulses;
        int64 Frame = 0, Step = 0, SolverStamp=0;
        double Time = 0, Dt = 0, Wall = 0, Phi = 0;
        int32 Particle = -1, State = -1, Peer = -1, CCD = -1;
        bool Valid = false, Enabled = false, StaticPeer = false;
        FVector X = FVector::ZeroVector, V = FVector::ZeroVector, W = FVector::ZeroVector;
        FQuat Q = FQuat::Identity;
        FVector Vin = FVector::ZeroVector, Free = FVector::ZeroVector, Pred = FVector::ZeroVector;
        FVector Begin = FVector::ZeroVector, Win = FVector::ZeroVector;
        FQuat BeginQ = FQuat::Identity;
        FQuat PredQ = FQuat::Identity;
        FVector J = FVector::ZeroVector;
        TArray<FReaction,TInlineAllocator<4>> Reactions;
    };
    struct FInput final : Chaos::FSimCallbackInput
    {
        int64 Frame = 0;
        int32 Particle = -1;
        void Reset() { Frame = 0; Particle = -1; }
    };
    struct FOutput final : Chaos::FSimCallbackOutput
    {
        TArray<FStep> Samples;
        void Reset() { Samples.Reset(); }
    };
    constexpr auto Options = Chaos::ESimCallbackOptions::Presimulate
        | Chaos::ESimCallbackOptions::PreIntegrate | Chaos::ESimCallbackOptions::PostIntegrate
        | Chaos::ESimCallbackOptions::PostSolve;

    // Observation only. The solver owns particle state, no gameplay pointers
    // or object references enter its callbacks.
    class FObserver final : public Chaos::TSimCallbackObject<FInput, FOutput, Options>
    {
        int64 Step = 0;
        int32 RowIndex = INDEX_NONE;
        double Elapsed = 0., Left = 0.;

        Chaos::FPBDRigidsSolver* SolverPT()
        {
            return static_cast<Chaos::FPBDRigidsSolver*>(GetSolver());
        }
        const Chaos::FPBDRigidParticleHandle* ReadRigid(int32 Index)
        {
            auto* Proxy = SolverPT()->GetParticleProxy_PT(Chaos::FUniqueIdx(Index));
            auto* Handle = Proxy ? Proxy->GetHandle_LowLevel() : nullptr;
            return Handle && Handle->UniqueIdx().Idx == Index ? Handle->CastToRigidParticle() : nullptr;
        }
        virtual FName GetFNameForStatId() const override
        {
            static const FName Name(TEXT("StudyLooseWood"));
            return Name;
        }
        virtual void OnPreSimulate_Internal() override
        {
            Left = GetDeltaTime_Internal();
        }
        virtual void OnPreIntegrate_Internal() override
        {
            RowIndex = INDEX_NONE;
            const auto* Input = GetConsumerInput_Internal();
            if (!Input || Input->Particle < 0) return;
            auto& Samples = GetProducerOutputData_Internal().Samples;
            RowIndex = Samples.Num();
            FStep& S = Samples.AddDefaulted_GetRef();
            S.Step = ++Step;
            S.SolverStamp=FMath::RoundToInt64((GetSimTime_Internal()+(GetDeltaTime_Internal()-Left))*1.e9);
            S.Frame = Input->Frame;
            const double Limit = SolverPT()->GetMaxDeltaTime_External();
            S.Dt = Limit > 0. ? FMath::Min(Left, Limit) : Left;
            Left -= S.Dt;
            Elapsed += S.Dt;
            S.Time = Elapsed;
            S.Particle = Input->Particle;
            if (const auto* Rigid = ReadRigid(S.Particle))
            {
                S.Vin = Rigid->GetV()/MM;
                if (S.Step==1)
                {
                    S.Begin=Rigid->GetX()/MM;
                    S.BeginQ=Rigid->GetR();
                    S.Win=Rigid->GetW();
                }
                S.Valid = S.Dt>0.;
            }
        }
        virtual void OnPostIntegrate_Internal() override
        {
            if (RowIndex == INDEX_NONE) return;
            FStep& S = GetProducerOutputData_Internal().Samples[RowIndex];
            if (const auto* Rigid = ReadRigid(S.Particle))
            {
                S.Free = Rigid->GetV()/MM;
                S.Pred = Rigid->GetP()/MM;
                S.PredQ = Rigid->GetQ();
            }
            else S.Valid = false;
        }
        virtual void OnPostSolve_Internal() override
        {
            if (RowIndex == INDEX_NONE) return;
            FStep& S = GetProducerOutputData_Internal().Samples[RowIndex];
            S.Wall = FPlatformTime::Seconds();
            const auto* Rigid = ReadRigid(S.Particle);
            if (!Rigid) { S.Valid=false; return; }
            S.X = Rigid->GetP()/MM;
            S.Q = Rigid->GetQ();
            S.V = Rigid->GetV()/MM;
            S.W = Rigid->GetW();
            S.State = static_cast<int32>(Rigid->ObjectState());
            S.Enabled = !Rigid->Disabled();
            S.CCD = Rigid->CCDEnabled();
            S.Valid &= S.Enabled && (Rigid->ObjectState()==Chaos::EObjectStateType::Dynamic ||
                                    Rigid->ObjectState()==Chaos::EObjectStateType::Sleeping);
            // The proxy's side determines the impulse direction. Ignore stale
            // proximity records. Keep the strongest impulse for the legacy
            // trace, but forward every static upward reaction for the probe.
            for (const auto* C : SolverPT()->GetEvolution()->GetCollisionConstraints().GetConstraints())
            {
                if (!C || C->GetDisabled() || C->GetIsProbe() || C->IsSleeping() || !C->IsCurrent()
                    || !C->GetParticle0() || !C->GetParticle1()) continue;
                const int32 Side = C->GetParticle0()->UniqueIdx().Idx==S.Particle ? 0 : 1;
                if (C->GetParticle(Side)->UniqueIdx().Idx!=S.Particle) continue;
                const FVector J = FVector(C->AccumulatedImpulse) * (Side ? -1. : 1.);
                const auto* Other = C->GetParticle(1-Side);
                const bool Manifold=C->GetClosestManifoldPoint()!=nullptr;
                const FVector Point=Manifold?FVector(C->CalculateWorldContactLocation())/MM:FVector::ZeroVector;
                const FVector Normal=Manifold?FVector(C->CalculateWorldContactNormal())*(Side?-1.:1.):FVector::ZeroVector;
                if (Manifold && Other->ObjectState()==Chaos::EObjectStateType::Kinematic)
                    S.KeyImpulses.Add(FKeyImpulse{Other->UniqueIdx().Idx, Point, Normal, J.Z});
                if (!(J.Z>1.e-6)) continue;
                if (Other->ObjectState()==Chaos::EObjectStateType::Static)
                    S.Reactions.Add(FReaction{Other->UniqueIdx().Idx,J.Z,Point,Normal});
                if (J.Z<=S.J.Z) continue;
                S.Peer = Other->UniqueIdx().Idx;
                S.StaticPeer = Other->ObjectState()==Chaos::EObjectStateType::Static;
                S.J = J;
                S.Phi = C->GetClosestManifoldPoint() ? C->GetPhi()/MM : 0.;
            }
        }
    };

    int32 Particle(UPrimitiveComponent* B)
    {
        auto* BI = IsValid(B) ? B->GetBodyInstance() : nullptr;
        if (!BI || !BI->IsValidBodyInstance()) return -1;
        const auto& Actor = BI->GetPhysicsActorHandle();
        return Actor ? Actor->GetGameThreadAPI().UniqueIdx().Idx : -1;
    }

    struct FSample
    {
        double Time = 0.;
        FVector Points[8];
    };
}

struct FStudyFlight::FData
{
    using FStep = StudyFlightPrivate::FStep;
    using FSample = StudyFlightPrivate::FSample;
    static constexpr double MM = StudyFlightPrivate::MM;
    TWeakObjectPtr<UBoxComponent> Body;
    TWeakObjectPtr<UWorld> World;
    StudyFlightPrivate::FObserver* Observer = nullptr;
    int32 Id = 0, Particle = -1, Support = 0, Bearing = 0;
    double Plane = 0., Mass = 0., Margin = 0., Drift = 0., Span = 0.;
    bool Settled = false, InHand = false;
    FVector Origin = FVector::ZeroVector, Size = FVector::ZeroVector;
    TMap<int32,int32> Wood;
    TMap<int32,TWeakObjectPtr<UPrimitiveComponent>> FixedByParticle;
    TSet<int32> LoadedPeers;
    TArray<FSample> Quiet;
    FString Token, File, Buffer, Directory;
    double LastWrite = 0.;
    int64 LastStep = 0;
    bool FirstImpact=true;
    double Inward=0;

    bool ReadShape()
    {
        const FBodyInstance* BI = Body->GetBodyInstance();
        if (!BI || !BI->IsValidBodyInstance()) return false;
        bool Ready = false;
        FPhysicsCommand::ExecuteRead(BI->GetPhysicsActorHandle(), [&](const FPhysicsActorHandle& Actor)
        {
            const auto& Shapes = Actor->GetGameThreadAPI().ShapesArray();
            if (Shapes.Num()!=1 || !Shapes[0] || !Shapes[0]->GetSimEnabled() || !Shapes[0]->GetQueryEnabled()) return;
            const auto Geometry = Shapes[0]->GetGeometry();
            if (!Geometry || !Geometry->HasBoundingBox()) return;
            const auto Bounds = Geometry->BoundingBox();
            Size = (Bounds.Max()-Bounds.Min()) / MM;
            Margin = Geometry->GetMarginf()/MM;
            Ready = Size.GetMin()>0. && !Size.ContainsNaN();
        });
        return Ready;
    }
    void Watch()
    {
        if (auto* Input = Observer->GetProducerInputData_External())
        {
            Input->Frame = GFrameCounter;
            Input->Particle = Particle;
        }
    }
    void Flush()
    {
        if (!Buffer.IsEmpty() && !File.IsEmpty())
        {
            if (!FFileHelper::SaveStringToFile(Buffer,*File,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
                &IFileManager::Get(),FILEWRITE_Append))
            {
                UE_LOG(LogTemp,Error,TEXT("FlightTraceFailed name=%s step=%lld"),*Token,LastStep);
                File.Reset();
            }
            Buffer.Reset();
        }
    }

    void Progress(const FStep& S)
    {
        Settled = false;
        Span = Drift = 0.;
        if (!S.Valid || S.Step!=LastStep+1 || S.X.ContainsNaN() || S.Q.ContainsNaN() ||
            S.V.ContainsNaN() || S.W.ContainsNaN() || S.V.Size()>StudyFlightPrivate::LinearLimit ||
            S.W.Size()>StudyFlightPrivate::AngularLimit)
        {
            Quiet.Reset();
            return;
        }
        FSample& Current = Quiet.AddDefaulted_GetRef();
        Current.Time = S.Time;
        for (int32 K=0; K<8; ++K)
        {
            const FVector Signs(K&1?1.:-1., K&2?1.:-1., K&4?1.:-1.);
            Current.Points[K] = S.X + S.Q.RotateVector(Signs * Size * .5);
        }
        // Retain the latest contiguous suffix spanning at least a quarter
        // second. Check every sample, not just the two endpoints.
        int32 Skip = 0;
        while (Skip+1<Quiet.Num() && S.Time-Quiet[Skip+1].Time>=StudyFlightPrivate::Duration) ++Skip;
        if (Skip) Quiet.RemoveAt(0,Skip,EAllowShrinking::No);
        Span = S.Time-Quiet[0].Time;
        for (const auto& Sample : Quiet)
            for (int32 K=0; K<8; ++K)
                Drift = FMath::Max(Drift, FVector::Dist(Quiet[0].Points[K],Sample.Points[K]));
        Settled = Span>=StudyFlightPrivate::Duration && Drift<=StudyFlightPrivate::CornerLimit;
    }

    void Receive(const FStep& S)
    {
        const int32* Found = Wood.Find(S.Peer);
        const int32 Other = Found ? *Found : S.StaticPeer ? -1 : 0;
        if (!S.Valid || S.Step!=LastStep+1 || S.V.Size()>StudyFlightPrivate::LinearLimit) Support = 0;
        if (S.Valid && Other && S.J.Z>1.e-6) Support = Other;
        // The last awake solve supplies the identities during sleep. A new
        // awake solve supersedes them. Every use rechecks the actual faces.
        if (!S.Valid || S.Step!=LastStep+1 || S.State!=int32(Chaos::EObjectStateType::Sleeping))
            LoadedPeers.Reset();
        if (S.Valid) for (const auto& Contact:S.Reactions)
        {
            LoadedPeers.Add(Contact.Peer);
            if (!File.IsEmpty())
            {
                const int32* Label=Wood.Find(Contact.Peer);
                UE_LOG(LogTemp,Display,TEXT("BearingStep name=%s step=%lld peer=%d id=%d jz=%.17g point=%.10f,%.10f,%.10f n=%.10f,%.10f,%.10f"),
                    *Token,S.Step,Contact.Peer,Label?*Label:-1,Contact.Vertical,
                    Contact.Point.X,Contact.Point.Y,Contact.Point.Z,Contact.Normal.X,Contact.Normal.Y,Contact.Normal.Z);
            }
        }
        if(S.Valid && FirstImpact && World.IsValid() && S.J.Z>1.e-6)
        {
            FirstImpact=false;
            if(Inward>8 && !S.KeyImpulses.Num())
                if(auto* PC=World->GetFirstPlayerController())
                    if(auto* Listener=Cast<AStudyCharacter>(PC->GetPawn()))
                    {
                        // Prefer the strongest measured support point over the falling body's centre.
                        FVector Location=S.X;
                        for(const auto& Contact:S.Reactions)
                            if(Contact.Peer==S.Peer && Contact.Normal.Z>.5)
                                {Location=Contact.Point;break;}
                        Listener->SoundEvent(ERoomCue::TimberHit,Location,Token,
                            FMath::Clamp(.21+Inward*.00064,.24,.90));
                    }
        }
        Inward=FMath::Max(0.,-S.V.Z);
        if (S.Valid && World.IsValid())
            if (auto* GM=World->GetAuthGameMode<AStudyGameMode>();GM&&!GM->bHarbor)
                GM->Deck.Sample(S.SolverStamp,S.Dt,S.Wall,Id,Token,S.KeyImpulses,S.State==int32(Chaos::EObjectStateType::Sleeping),S.X,S.Q,Size);
        Progress(S);
        LastStep = S.Step;
        if (File.IsEmpty()) return;
        if (S.Step==1)
            UE_LOG(LogTemp,Display,TEXT("FlightFirst name=%s id=%d frame=%lld particle=%d valid=%d mm=%.17g,%.17g,%.17g q=%.17g,%.17g,%.17g,%.17g v=%.17g,%.17g,%.17g w=%.17g,%.17g,%.17g"),
                *Token,Id,S.Frame,S.Particle,int(S.Valid),S.Begin.X,S.Begin.Y,S.Begin.Z,
                S.BeginQ.X,S.BeginQ.Y,S.BeginQ.Z,S.BeginQ.W,S.Vin.X,S.Vin.Y,S.Vin.Z,S.Win.X,S.Win.Y,S.Win.Z);
        Buffer.Appendf(TEXT("%d,%lld,%lld,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,"),
            Id,S.Frame,S.Step,S.Time,S.Dt,S.Wall,S.X.X,S.X.Y,S.X.Z,S.Q.X,S.Q.Y,S.Q.Z,S.Q.W);
        Buffer.Appendf(TEXT("%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%d,%d,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,"),
            S.V.X,S.V.Y,S.V.Z,S.W.X,S.W.Y,S.W.Z,int32(S.State==1),int32(S.Valid),
            S.Vin.X,S.Vin.Y,S.Vin.Z,S.Free.X,S.Free.Y,S.Free.Z);
        Buffer.Appendf(TEXT("%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,%d,%d,%d,%d,%.17g,%.17g,%.17g,%.17g,%.17g,"),
            S.Pred.X,S.Pred.Y,S.Pred.Z,S.PredQ.X,S.PredQ.Y,S.PredQ.Z,S.PredQ.W,
            S.Particle,S.State,int32(S.Enabled),S.CCD,Size.X,Size.Y,Size.Z,Mass,Margin);
        Buffer.Appendf(TEXT("%d,%d,%.17g,%.17g,%.17g,%.17g,%d,%.17g,%.17g,%.17g,%.17g,%.17g,%lld\n"),
            Other,S.Peer,S.J.X,S.J.Y,S.J.Z,S.Phi,int32(Settled),Span,Drift,Origin.X,Origin.Y,Origin.Z,S.SolverStamp);
        if (S.Step==1 || S.Time-LastWrite>=.10)
        {
            LastWrite=S.Time;
            Flush();
        }
    }

    using FPolygon=TArray<FVector,TInlineAllocator<10>>;

    // Clip the four actual transformed lower corners. Interpolating Z at
    // every cut preserves the lower plane even for a tilted part.
    static bool Interior(FPolygon Poly,const UBoxComponent& Base,FVector& Point,double& Area)
    {
        const FVector C=Base.GetComponentLocation(), H=Base.GetScaledBoxExtent();
        for (int32 Axis=0;Axis<2;++Axis)
            for (int32 Sign : {-1,1})
            {
                if (Poly.Num()<3) return false;
                FPolygon Out;
                FVector Prev=Poly.Last();
                double Before=H[Axis]-Sign*(Prev[Axis]-C[Axis]);
                for (const FVector& V:Poly)
                {
                    const double After=H[Axis]-Sign*(V[Axis]-C[Axis]);
                    if ((Before<0.)!=(After<0.))
                        Out.Add(Prev+(V-Prev)*(Before/(Before-After)));
                    if (After>=0.) Out.Add(V);
                    Prev=V;
                    Before=After;
                }
                Poly=MoveTemp(Out);
            }
        return Contact(Poly,C.Z+H.Z,Point,Area);
    }

    // Clip the projected bottom face by the three directed edges. Keep the
    // moving face's Z at each intersection instead of flattening to the floor.
    static FPolygon ClipTop(FPolygon Poly,const FVector& A,const FVector& B,const FVector& C)
    {
        const double Turn=FVector::CrossProduct(B-A,C-A).Z;
        if(Turn==0.)return {};
        const FVector T[3]={A,B,C};
        for(int32 I=0;I<3 && Poly.Num()>=3;++I)
        {
            const FVector Edge=T[(I+1)%3]-T[I];
            auto Side=[&](const FVector& P)
            {
                const double S=FVector::CrossProduct(Edge,P-T[I]).Z;
                return Turn>0.?S:-S;
            };
            FPolygon Out;
            FVector Prev=Poly.Last();
            double From=Side(Prev);
            for(const FVector& V:Poly)
            {
                const double To=Side(V);
                if((From<0. && To>0.) || (From>0. && To<0.))
                    Out.Add(Prev+(V-Prev)*(From/(From-To)));
                if(To>=0.)Out.Add(V);
                Prev=V;
                From=To;
            }
            Poly=MoveTemp(Out);
        }
        return Poly;
    }

    static double ProjectedArea(const FPolygon& Poly)
    {
        double Sum=0.;
        for(int32 I=2;I<Poly.Num();++I)
            Sum+=FVector::CrossProduct(Poly[I-1]-Poly[0],Poly[I]-Poly[0]).Z;
        return FMath::Abs(Sum)*.5;
    }

    static bool Contact(const FPolygon& Poly,double Top,FVector& Point,double& Area)
    {
        if (Poly.Num()<3) return false;
        Point=FVector::ZeroVector;
        Area=ProjectedArea(Poly)/(MM*MM);
        double Low=Poly[0].Z, High=Low;
        FVector2D Lo(Poly[0].X,Poly[0].Y), Hi=Lo;
        for (const FVector& V:Poly)
        {
            Point+=V;
            Low=FMath::Min(Low,V.Z);
            High=FMath::Max(High,V.Z);
            Lo.X=FMath::Min(Lo.X,V.X); Lo.Y=FMath::Min(Lo.Y,V.Y);
            Hi.X=FMath::Max(Hi.X,V.X); Hi.Y=FMath::Max(Hi.Y,V.Y);
        }
        Point/=double(Poly.Num());
        // Same 0.01 mm face criterion. The interior ray only confirms
        // identity, never bridges an otherwise unsupported gap.
        return Area>0. && Hi.X-Lo.X>.01*MM && Hi.Y-Lo.Y>.01*MM &&
               Low<=Top+.01*MM && High>=Top-.01*MM;
    }

    void Probe(bool Legacy=false)
    {
        if (!Legacy) Bearing=0;
        if (!Settled || !World.IsValid() || !Body.IsValid()) return;
        const FQuat Q=Body->GetComponentQuat();
        const FVector Center=Body->GetComponentLocation();
        const FVector Up=Q.UnrotateVector(FVector::UpVector);
        const int32 Z=Up.GetAbs().GetMax()==FMath::Abs(Up.Z)?2:(FMath::Abs(Up.X)>FMath::Abs(Up.Y)?0:1);
        const FVector H=Size*(.5*MM), Offset=FVector::UpVector*(.12*MM);
        auto Bottom=[&](double A,double B)
        {
            FVector V;
            V[Z]=Up[Z]>0.?-1.:1.;
            V[(Z+1)%3]=A;
            V[(Z+2)%3]=B;
            return Center+Q.RotateVector(V*H);
        };
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(FlightBearing),false,Body->GetOwner());
        const FCollisionObjectQueryParams FixedOnly(ECC_WorldStatic);
        auto Trace=[&](const FVector& P,FHitResult& Hit)
        {
            return World->LineTraceSingleByObjectType(Hit,P+Offset,P-Offset,FixedOnly,Query) &&
                !Hit.bStartPenetrating && Hit.ImpactNormal.Z>=.999 && Hit.GetComponent() &&
                Hit.GetComponent()->IsPhysicsCollisionEnabled();
        };
        // Explicit QA replay at confirmation only. Reads the current scene
        // without changing support, any actor, or the candidate result.
        if (Legacy)
        {
            int32 I=0;
            for (double A:{0.,-.999,.999}) for (double B:{0.,-.999,.999})
            {
                FHitResult Hit;
                const FVector P=Bottom(A,B), From=(P+Offset)/MM, To=(P-Offset)/MM;
                int32 IdHit=0;
                if (Trace(P,Hit))
                {
                    const int32* Key=Wood.Find(StudyFlightPrivate::Particle(Hit.GetComponent()));
                    IdHit=Key?*Key:-1;
                }
                UE_LOG(LogTemp,Display,TEXT("BearingLegacy name=%s frame=%llu index=%d from=%.12f,%.12f,%.12f to=%.12f,%.12f,%.12f hit=%d legacy=%d"),
                    *Token,GFrameCounter,I++,From.X,From.Y,From.Z,To.X,To.Y,To.Z,IdHit,Support);
            }
            return;
        }

        FPolygon Face{Bottom(-1.,-1.),Bottom(1.,-1.),Bottom(1.,1.),Bottom(-1.,1.)};
        int32 Candidates=LoadedPeers.Num(), Rays=0, Valid=0, Lookups=0;
        // Wood pointers are known at release. Resolve unknown room particles
        // by one local broadphase query, then retain only actual impulse peers.
        for (int32 Peer:LoadedPeers)
        {
            if (FixedByParticle.Contains(Peer)) continue;
            TArray<FOverlapResult> Hits;
            ++Lookups;
            World->OverlapMultiByObjectType(Hits,Center,Q,FixedOnly,
                FCollisionShape::MakeBox(H+FVector(.12*MM)),Query);
            for (const auto& Hit:Hits)
            {
                auto* B=Hit.GetComponent();
                const int32 Index=StudyFlightPrivate::Particle(B);
                if (!File.IsEmpty())
                    UE_LOG(LogTemp,Display,TEXT("DeskBearing name=%s step=%lld component=%s item=%d boxParticle=%d wanted=%d"),
                        *Token,LastStep,*GetNameSafe(Hit.GetComponent()),Hit.GetItemIndex(),Index,Peer);
                if (LoadedPeers.Contains(Index)) FixedByParticle.Add(Index,B);
            }
            break;
        }
        double BestArea=0.;
        for (auto It=LoadedPeers.CreateIterator();It;++It)
        {
            const int32 Peer=*It;
            const auto* Pointer=FixedByParticle.Find(Peer);
            auto* Base=Pointer?Pointer->Get():nullptr;
            if (!Base || Base->Mobility!=EComponentMobility::Static ||
                Base->GetCollisionObjectType()!=ECC_WorldStatic || !Base->GetComponentQuat().IsIdentity() ||
                !Base->IsPhysicsCollisionEnabled() || StudyFlightPrivate::Particle(Base)!=Peer)
            {
                It.RemoveCurrent();
                continue;
            }
            const int32* Label=Wood.Find(Peer);
            const int32 IdHit=Label?*Label:-1;
            const auto* Scene=Label?nullptr:FDormScene::Get(World.Get());
            const auto* Surface=Scene?Scene->Find(Base):nullptr;
            double VerifiedArea=0., VerifiedZ=0.;
            FVector VerifiedPoint=FVector::ZeroVector;
            auto Verify=[&](const FVector& Point,double Area,double Top)
            {
                if(Area<=VerifiedArea)return;
                ++Rays;
                FHitResult Hit;
                if(!Trace(Point,Hit) || Hit.GetComponent()!=Base ||
                    FMath::Abs(Hit.ImpactPoint.Z-Top)>.01*MM)return;
                VerifiedArea=Area;
                VerifiedPoint=Point;
                VerifiedZ=Hit.ImpactPoint.Z;
            };
            if(Label || Base->ComponentHasTag(TEXT("KeyCase")))
            {
                const auto* Fixed=Cast<UBoxComponent>(Base);
                FVector Point;
                double Area=0.;
                if(Fixed && Interior(Face,*Fixed,Point,Area))
                    Verify(Point,Area,Fixed->GetComponentLocation().Z+Fixed->GetScaledBoxExtent().Z);
            }
            else if(Surface || World->GetMapName().EndsWith(TEXT("SixthRoom")))
            {
                // A mesh's AABB may span empty space. Keep the largest actual
                // face intersection with a verified ray on the impulse peer.
                StudyFlightTops(Base,[&](const FVector& A,const FVector& B,const FVector& C)
                {
                    FVector Point;
                    double Area=0.;
                    if(Contact(ClipTop(Face,A,B,C),A.Z,Point,Area) && Area>5.e-11)
                        Verify(Point,Area,A.Z);
                });
            }
            if(VerifiedArea<=0.)
            {
                It.RemoveCurrent();
                continue;
            }
            ++Valid;
            if (VerifiedArea>BestArea || (VerifiedArea==BestArea && IdHit<Bearing))
            {
                Bearing=IdHit;
                Plane=VerifiedZ;
                BestArea=VerifiedArea;
            }
            if (!File.IsEmpty())
                UE_LOG(LogTemp,Display,TEXT("BearingContact name=%s frame=%llu id=%d area=%.12f point=%.12f,%.12f,%.12f top=%.12f peer=%d source=%s"),
                    *Token,GFrameCounter,IdHit,VerifiedArea,VerifiedPoint.X/MM,VerifiedPoint.Y/MM,VerifiedPoint.Z/MM,
                    VerifiedZ/MM,Peer,Surface?Surface->Id:Label?TEXT("PlayerWood"):TEXT("KeyCase"));
        }
        if (!File.IsEmpty())
            UE_LOG(LogTemp,Display,TEXT("BearingProbe name=%s frame=%llu step=%lld center=%.12f,%.12f,%.12f q=%.15g,%.15g,%.15g,%.15g candidates=%d rays=%d valid=%d support=%d lookups=%d"),
                *Token,GFrameCounter,LastStep,Center.X/MM,Center.Y/MM,Center.Z/MM,Q.X,Q.Y,Q.Z,Q.W,Candidates,Rays,Valid,Bearing,Lookups);
    }
};

bool FStudyFlight::CoversTop(UPrimitiveComponent* Base, const FBox& FootprintUU, double TopUU)
{
    if(!Base || !FootprintUU.IsValid)return false;
    const FVector Lo=FootprintUU.Min, Hi=FootprintUU.Max;
    const double Required=(Hi.X-Lo.X)*(Hi.Y-Lo.Y);
    if(!(Required>0.))return false;
    const FData::FPolygon Pad{FVector(Lo.X,Lo.Y,TopUU),FVector(Hi.X,Lo.Y,TopUU),
        FVector(Hi.X,Hi.Y,TopUU),FVector(Lo.X,Hi.Y,TopUU)};
    double Total=0.;
    // Registered E01 top triangles tile each horizontal face, so their
    // intersection areas can be added without filling bevels or internal holes.
    StudyFlightTops(Base,[&](const FVector& A,const FVector& B,const FVector& C)
    {
        if(FMath::Abs(A.Z-TopUU)<=.01*StudyFlightPrivate::MM)
            Total+=FData::ProjectedArea(FData::ClipTop(Pad,A,B,C));
    });
    return FMath::Abs(Total-Required)<=1.e-9*Required;
}

FStudyFlight::FStudyFlight() : Data(MakeUnique<FData>()) {}
FStudyFlight::~FStudyFlight() { Stop(); }
UBoxComponent* FStudyFlight::Box() const { return Data->Body.Get(); }
const FString& FStudyFlight::Name() const { return Data->Token; }
bool FStudyFlight::Held() const { return Box() && Data->InHand; }
bool FStudyFlight::Stable() const { return Box() && !Data->InHand && Data->Settled; }
bool FStudyFlight::Supported() const { return Stable() && Data->Bearing!=0; }
int32 FStudyFlight::SupportId() const { return Data->Bearing; }
double FStudyFlight::SupportZ() const { return Data->Plane; }

UBoxComponent* FStudyFlight::Start(UWorld* World, UStaticMesh* Cube, UMaterialInterface* Paint,
    const FBox& OriginalUU, int32 Id, const TMap<int32,UBoxComponent*>& Fixed, const FString& Dir)
{
    using namespace StudyFlightPrivate;
    if (!World || !OriginalUU.IsValid || Id<=0 || Data->Observer || Box()) return nullptr;
    UBoxComponent* B = StudyWood::Create(World,Cube,Paint,OriginalUU.GetCenter(),OriginalUU.GetSize(),Id,true);
    if (!B) return nullptr;
    Data=MakeUnique<FData>();
    FData& D = *Data;
    D.World=World;
    D.Body=B;
    D.Id=Id;
    D.Directory=Dir;
    D.Particle=Particle(B);
    D.Mass=B->GetMass();
    if (D.Particle<0 || !B->IsSimulatingPhysics() || !B->IsPhysicsCollisionEnabled() ||
        B->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block ||
        B->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Ignore ||
        !(D.Mass>0.) || !D.ReadShape())
    {
        Stop();
        return nullptr;
    }
    for (const auto& Item : Fixed)
    {
        if (Item.Key==Id) continue;
        const int32 Index=Particle(Item.Value);
        if (Index>=0)
        {
            D.Wood.Add(Index,Item.Key);
            D.FixedByParticle.Add(Index,Item.Value);
        }
    }
    if (!StartObserver(false))
    {
        Stop();
        return nullptr;
    }
    return B;
}

bool FStudyFlight::StartObserver(bool bFail)
{
    using namespace StudyFlightPrivate;
    FData& D=*Data;
    UBoxComponent* B=Box();
    UWorld* World=D.World.Get();
    auto* Scene=World ? World->GetPhysicsScene() : nullptr;
    auto* Solver=Scene ? Scene->GetSolver() : nullptr;
    if (!Solver || D.Observer || !B || !B->IsSimulatingPhysics() || Particle(B)!=D.Particle) return false;
    D.Observer=Solver->CreateAndRegisterSimCallbackObject_External<FObserver>();
    if (!D.Observer) return false;
    // Exercise a real rollback after the body and observer have both switched,
    // before publishing a new segment or passing input to the callback.
    if (bFail)
    {
        Solver->UnregisterAndFreeSimCallbackObject_External(D.Observer);
        D.Observer=nullptr;
        return false;
    }
    const FString& Dir=D.Directory;
    const int32 Id=D.Id;
    D.Origin=B->GetComponentLocation()/MM;
    D.InHand=false;
    D.Watch();
    static int32 Serial = 0;
    do
    {
        D.Token=FString::Printf(TEXT("Flight-%u-%d-%d"),FPlatformProcess::GetCurrentProcessId(),++Serial,Id);
    } while (!Dir.IsEmpty() && FPaths::FileExists(Dir/(D.Token+TEXT(".csv"))));
    if (!Dir.IsEmpty() && FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
    {
        D.File=Dir/(D.Token+TEXT(".csv"));
        D.Buffer=TEXT("id,frame,step,t,dt,wall,x,y,z,qx,qy,qz,qw,vx,vy,vz,wx,wy,wz,sleep,valid,ix,iy,iz,fx,fy,fz,ax,ay,az,aqx,aqy,aqz,aqw,particle,state,enabled,ccd,sx,sy,sz,mass,margin,other,peer,jx,jy,jz,phi,settled,steady_s,peak_mm,origin_x,origin_y,origin_z,solver_ns\n");
        D.Flush();
    }
    const FVector Inertia=B->GetInertiaTensor();
    UE_LOG(LogTemp,Display,TEXT("FlightBody name=%s id=%d actor=%s particle=%d mm=%.12g,%.12g,%.12g mg=%.12g inertia=%.12g,%.12g,%.12g margin=%.12g gravity=%.12g pawn=%d visibility=%d ccd=%d"),
        *D.Token,Id,*B->GetOwner()->GetName(),D.Particle,D.Size.X,D.Size.Y,D.Size.Z,D.Mass,
        Inertia.X,Inertia.Y,Inertia.Z,D.Margin,World->GetGravityZ()/MM,
        int32(B->GetCollisionResponseToChannel(ECC_Pawn)),int32(B->GetCollisionResponseToChannel(ECC_Visibility)),
        int32(B->BodyInstance.bUseCCD));
    if (!D.File.IsEmpty())
    {
        const FQuat Q=B->GetComponentQuat();
        const FVector V=B->GetPhysicsLinearVelocity()/MM, W=B->GetPhysicsAngularVelocityInRadians();
        UE_LOG(LogTemp,Display,TEXT("FlightPose name=%s id=%d frame=%llu particle=%d mm=%.17g,%.17g,%.17g q=%.17g,%.17g,%.17g,%.17g v=%.17g,%.17g,%.17g w=%.17g,%.17g,%.17g"),
            *D.Token,Id,GFrameCounter,D.Particle,D.Origin.X,D.Origin.Y,D.Origin.Z,Q.X,Q.Y,Q.Z,Q.W,
            V.X,V.Y,V.Z,W.X,W.Y,W.Z);
    }
    return true;
}

void FStudyFlight::TraceSwitch(const TCHAR* Operation, bool bFail, bool bSucceeded) const
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))) return;
    UBoxComponent* B=Box();
    if (!B) return;
    const FVector X=B->GetComponentLocation()/StudyFlightPrivate::MM;
    const FQuat Q=B->GetComponentQuat();
    UE_LOG(LogTemp,Display,TEXT("FlightSwitch name=%s id=%d frame=%llu op=%s injected=%d result=%s actor=%s box=%s particle=%d held=%d sim=%d observer=%d mm=%.17g,%.17g,%.17g q=%.17g,%.17g,%.17g,%.17g"),
        *Data->Token,Data->Id,GFrameCounter,Operation,int(bFail),bSucceeded?TEXT("OK"):TEXT("Rollback"),
        *GetNameSafe(B->GetOwner()),*B->GetName(),StudyFlightPrivate::Particle(B),
        int(Held()),int(B->IsSimulatingPhysics()),int(Data->Observer!=nullptr),X.X,X.Y,X.Z,Q.X,Q.Y,Q.Z,Q.W);
}

bool FStudyFlight::Hold(bool bFail)
{
    FData& D=*Data;
    UBoxComponent* B=Box();
    if (!B || !Stable() || !D.Observer || StudyFlightPrivate::Particle(B)!=D.Particle) return false;
    const bool bAwake=B->IsAnyRigidBodyAwake();
    const FVector V=B->GetPhysicsLinearVelocity(), W=B->GetPhysicsAngularVelocityInRadians();
    if (!StudyWood::SetHeld(B,true) || bFail)
    {
        // Keep the original observer registered until the handoff is known
        // to have succeeded. No simulation step occurs during this call.
        if (!B->IsSimulatingPhysics() && ensure(StudyWood::SetHeld(B,false)))
        {
            B->SetPhysicsLinearVelocity(V);
            B->SetPhysicsAngularVelocityInRadians(W);
            if (!bAwake) B->PutRigidBodyToSleep();
        }
        TraceSwitch(TEXT("Hold"),bFail,false);
        return false;
    }
    StopObserver();
    // Discard all support identities including previously sampled room bodies.
    // Only the immutable map of fixed player wood survives between segments.
    D.InHand=true;
    D.Settled=false;
    D.Quiet.Reset();
    D.LoadedPeers.Reset();
    for (auto It=D.FixedByParticle.CreateIterator();It;++It)
        if (!D.Wood.Contains(It.Key())) It.RemoveCurrent();
    D.Support=D.Bearing=0;
    D.Plane=D.Span=D.Drift=D.LastWrite=0.;
    D.LastStep=0;D.FirstImpact=true;D.Inward=0;
    D.File.Reset();
    TraceSwitch(TEXT("Hold"),false,true);
    return true;
}

bool FStudyFlight::Drop(bool bFail)
{
    UBoxComponent* B=Box();
    if (!B || !Held() || Data->Observer || StudyFlightPrivate::Particle(B)!=Data->Particle) return false;
    if (!StudyWood::SetHeld(B,false) || !StartObserver(bFail))
    {
        if (B->IsSimulatingPhysics()) ensure(StudyWood::SetHeld(B,true));
        TraceSwitch(TEXT("Drop"),bFail,false);
        return false;
    }
    TraceSwitch(TEXT("Drop"),false,true);
    return true;
}

void FStudyFlight::TraceLegacy() const
{
    if (Data && !Data->File.IsEmpty()) Data->Probe(true);
}

void FStudyFlight::Update()
{
    FData& D = *Data;
    if (!D.Observer || !D.World.IsValid()) return;
    while (auto Out = D.Observer->PopFutureOutputData_External())
        for (const auto& S : Out->Samples) D.Receive(S);
    D.Probe();
    D.Watch();
}

void FStudyFlight::StopObserver()
{
    FData& D = *Data;
    if (D.Observer)
    {
        auto* Scene = D.World.IsValid() ? D.World->GetPhysicsScene() : nullptr;
        auto* Solver = Scene ? Scene->GetSolver() : nullptr;
        if (Solver && D.Observer->GetSolver()==Solver)
        {
            while (auto Out = D.Observer->PopFutureOutputData_External())
                for (const auto& S : Out->Samples) D.Receive(S);
            Solver->UnregisterAndFreeSimCallbackObject_External(D.Observer);
        }
        D.Observer=nullptr;
    }
    D.Flush();
}

void FStudyFlight::Stop()
{
    StopObserver();
    FData& D = *Data;
    if (auto* B = Box())
    {
        if (AActor* A = B->GetOwner())
        {
            A->SetActorEnableCollision(false);
            A->SetActorHiddenInGame(true);
            A->Destroy();
        }
    }
    D.Body.Reset();
    D.World.Reset();
}

void FStudyFlight::YieldBody()
{
    StopObserver();Data->Body.Reset();Data->World.Reset();
}
