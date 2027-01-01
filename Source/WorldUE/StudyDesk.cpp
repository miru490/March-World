#include "StudyDesk.h"

#include "DeskBoxes.h"
#include "StudyUnits.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/PlatformMisc.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Physics/Experimental/PhysInterface_Chaos.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "StaticMeshResources.h"
#include "TimerManager.h"

namespace StudyDeskPrivate
{
    constexpr double MM = StudyUnits::UUPerCm / 10.;
    constexpr const TCHAR* Asset = TEXT("/Game/FormDesk/SM_FormDesk.SM_FormDesk");

    void Stop(const TCHAR* Why)
    {
        UE_LOG(LogTemp,Error,TEXT("DeskInstallFailed asset=%s reason=%s fallback=0"), Asset, Why);
        FPlatformMisc::RequestExit(false);
    }

    int32 Particle(UPrimitiveComponent* Shape, int32 Item=INDEX_NONE)
    {
        if (!IsValid(Shape)) return INDEX_NONE;
        if (Shape->IsA<UInstancedStaticMeshComponent>() && Item<0) return INDEX_NONE;
        FBodyInstance* Body=Shape->GetBodyInstance(NAME_None,true,Item);
        if (!Body || !Body->IsValidBodyInstance()) return INDEX_NONE;
        const auto& Handle=Body->GetPhysicsActorHandle();
        return Handle ? Handle->GetGameThreadAPI().UniqueIdx().Idx : INDEX_NONE;
    }

    void StaticShape(UPrimitiveComponent* Shape,USceneComponent* Root)
    {
        Shape->SetupAttachment(Root);
        Shape->SetMobility(EComponentMobility::Static);
        Shape->SetCollisionProfileName(TEXT("BlockAll"));
        Shape->SetGenerateOverlapEvents(false);
        Shape->SetCanEverAffectNavigation(false);
        Shape->CanCharacterStepUpOn=ECB_Yes;
    }

    FString Description(UPrimitiveComponent* Part,int32 Item)
    {
        FString Result=FString::Printf(TEXT("component=%s instance=%d peer=%d class=%s"),
            *GetNameSafe(Part),Item,Particle(Part,Item),Part?*Part->GetClass()->GetName():TEXT("None"));
        if (const auto* ISM=Cast<UInstancedStaticMeshComponent>(Part))
        {
            FTransform T;
            if (Item>=0 && ISM->GetInstanceTransform(Item,T,true))
            {
                const FVector C=T.GetLocation()/MM;
                const FVector D=T.GetScale3D()*(100./MM); // The existing 100 UU room cube.
                Result+=FString::Printf(TEXT(" ismCenter=%.9f,%.9f,%.9f ismSize=%.9f,%.9f,%.9f"),
                    C.X,C.Y,C.Z,D.X,D.Y,D.Z);
            }
        }
        return Result;
    }

    void Inspect(AActor* Room,UStaticMeshComponent* Model)
    {
        UWorld* World=Room->GetWorld();
        if (!World) return;
        if (Model)
        {
            for (const auto& Spec:DeskBoxes)
            {
                const FString Name=TEXT("Desk_")+FString(Spec.Id).Replace(TEXT("."),TEXT("_"));
                UBoxComponent* Shape=FindObjectFast<UBoxComponent>(Room,FName(*Name));
                if (!IsValid(Shape) || !Shape->IsRegistered())
                {
                    Stop(TEXT("MissingBox"));
                    return;
                }
                const FVector C=Shape->GetComponentLocation()/MM,H=Shape->GetScaledBoxExtent()/MM;
                const FVector A=C-H,B=C+H;
                UE_LOG(LogTemp,Display,TEXT("DeskBox id=%s component=%s min=%.12f,%.12f,%.12f max=%.12f,%.12f,%.12f peer=%d static=%d pawn=%d visibility=%d physics=%d"),
                    Spec.Id,*Shape->GetName(),A.X,A.Y,A.Z,B.X,B.Y,B.Z,Particle(Shape),
                    int(Shape->GetCollisionObjectType()==ECC_WorldStatic),
                    int(Shape->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block),
                    int(Shape->GetCollisionResponseToChannel(ECC_Visibility)==ECR_Block),
                    int(Shape->IsPhysicsCollisionEnabled()));
            }
        }

        // Query the real registered scene. No visibility filtering, no shape
        // creation and no modification of any component or actor for testing.
        const FCollisionQueryParams Params(SCENE_QUERY_STAT(DeskSection),false);
        auto Ray=[&](const TCHAR* Label,double Inset,double X,double Y,ECollisionChannel Channel,const TCHAR* Probe)
        {
            const FVector From=FVector(X,Y,780.)*MM,To=FVector(X,Y,685.)*MM;
            FHitResult Hit;
            const bool Found=World->LineTraceSingleByChannel(Hit,From,To,Channel,Params);
            const FVector P=Found?Hit.ImpactPoint/MM:FVector::ZeroVector;
            const FVector Normal=Found?Hit.ImpactNormal:FVector::ZeroVector;
            UE_LOG(LogTemp,Display,TEXT("DeskRay edge=%s inset=%.6f x=%.9f y=%.9f channel=%s hit=%d z=%.12f normal=%.12f,%.12f,%.12f penetrating=%d room=%d %s"),
                Label,Inset,X,Y,Probe,int(Found),P.Z,Normal.X,Normal.Y,Normal.Z,int(Hit.bStartPenetrating),
                int(Found && Hit.GetActor()==Room),*Description(Hit.GetComponent(),Found?Hit.Item:INDEX_NONE));
        };
        const struct FEdge { const TCHAR* Name; int32 X,Y; } Edges[]={
            {TEXT("X-"),-1,0},{TEXT("X+"),1,0},{TEXT("Y-"),0,-1},{TEXT("Y+"),0,1},
            {TEXT("X-Y-"),-1,-1},{TEXT("X-Y+"),-1,1},{TEXT("X+Y-"),1,-1},{TEXT("X+Y+"),1,1}
        };
        for (const auto& E:Edges)
        {
            for (double Inset:{-1.,0.,.001,.25,.5,1.,2.,3.,3.49,3.5,3.51,4.,5.,6.,6.99,7.,7.01,8.})
            {
                Ray(E.Name,Inset,300.+E.X*(440.-Inset),1700.+E.Y*(970.-Inset),ECC_Pawn,TEXT("Pawn"));
            }
        }
        Ray(TEXT("Center"),0.,300.,1700.,ECC_Pawn,TEXT("Pawn"));
        Ray(TEXT("Start"),0.,53.,992.,ECC_Pawn,TEXT("Pawn"));
        Ray(TEXT("Start"),0.,53.,992.,ECC_Visibility,TEXT("Visibility"));
        Ray(TEXT("Start"),0.,53.,992.,ECC_PhysicsBody,TEXT("PhysicsBody"));
        Ray(TEXT("WallCore"),0.,731.,1400.,ECC_Pawn,TEXT("Pawn"));
        Ray(TEXT("WallSlope"),0.,735.,1400.,ECC_Pawn,TEXT("Pawn"));

        auto Test=[&](const TCHAR* Label,FVector At)
        {
            TArray<FOverlapResult> Hits;
            World->OverlapMultiByChannel(Hits,At*MM,FQuat::Identity,ECC_Pawn,
                FCollisionShape::MakeBox(FVector(.5*MM)),Params);
            int32 Blockers=0;
            for (const auto& Hit:Hits) if (Hit.bBlockingHit)
            {
                ++Blockers;
                UE_LOG(LogTemp,Display,TEXT("DeskBlocker sample=%s room=%d %s"),Label,int(Hit.GetActor()==Room),
                    *Description(Hit.GetComponent(),Hit.GetItemIndex()));
            }
            UE_LOG(LogTemp,Display,TEXT("DeskOccupancy sample=%s center=%.6f,%.6f,%.6f side=1 blockers=%d"),
                Label,At.X,At.Y,At.Z,Blockers);
        };
        Test(TEXT("Cavity"),{100,1700,650});
        Test(TEXT("TrayBottom"),{100,1700,624});
        Test(TEXT("Front"),{-83,1700,650});
        Test(TEXT("Pull"),{-97,1700,650});
        Test(TEXT("Leg0"),{-20,860,310});
        Test(TEXT("Leg1"),{-20,2540,310});
        Test(TEXT("Leg2"),{620,860,310});
        Test(TEXT("Leg3"),{620,2540,310});
        Test(TEXT("LegGap"),{300,1700,310});
        Test(TEXT("LegEndGap"),{300,860,310});
        // In addition to the 1 mm occupancy query, retain first-hit instance
        // identifiers along short actual rays entering the fascia / foot.
        auto Cross=[&](const TCHAR* Label,FVector A,FVector B)
        {
            FHitResult Hit;
            const bool Found=World->LineTraceSingleByChannel(Hit,A*MM,B*MM,ECC_Pawn,Params);
            const FVector P=Found?Hit.ImpactPoint/MM:FVector::ZeroVector;
            UE_LOG(LogTemp,Display,TEXT("DeskCross sample=%s from=%.6f,%.6f,%.6f to=%.6f,%.6f,%.6f hit=%d point=%.12f,%.12f,%.12f penetrating=%d room=%d %s"),
                Label,A.X,A.Y,A.Z,B.X,B.Y,B.Z,int(Found),P.X,P.Y,P.Z,int(Hit.bStartPenetrating),
                int(Found && Hit.GetActor()==Room),*Description(Hit.GetComponent(),Found?Hit.Item:INDEX_NONE));
        };
        Cross(TEXT("Fascia"),{-180,1700,650},{100,1700,650});
        Cross(TEXT("TrayFloor"),{100,1700,650},{100,1700,600});
        Cross(TEXT("Foot"),{300,860,310},{-20,860,310});
        UE_LOG(LogTemp,Display,TEXT("DeskProbesComplete rays=150 samples=10 cross=3 frame=%llu"),GFrameCounter);
    }
}

void InstallStudyDesk(AActor* Room,USceneComponent* Root,bool Old)
{
    UE_LOG(LogTemp,Display,TEXT("DeskMode variant=%s"),Old?TEXT("A"):TEXT("B"));
    if (!IsValid(Room) || !IsValid(Root) || !Room->GetWorld()) return StudyDeskPrivate::Stop(TEXT("NoRoom"));
    const bool Trace=FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"));
    UStaticMeshComponent* Model=nullptr;
    if (!Old)
    {
        UStaticMesh* Mesh=LoadObject<UStaticMesh>(nullptr,StudyDeskPrivate::Asset);
        if (!IsValid(Mesh) || !Mesh->GetRenderData() || !Mesh->GetRenderData()->LODResources.Num() ||
            !Mesh->GetBodySetup()) return StudyDeskPrivate::Stop(TEXT("MissingMesh"));
        const auto& Lod=Mesh->GetRenderData()->LODResources[0];
        const int32 Hulls=Mesh->GetBodySetup()->AggGeom.ConvexElems.Num();
        if (Hulls!=8 || Lod.GetNumTriangles()!=1892 || Mesh->GetStaticMaterials().Num()!=3)
            return StudyDeskPrivate::Stop(TEXT("MeshInventory"));
        Model=NewObject<UStaticMeshComponent>(Room,TEXT("FormDesk"));
        Model->SetStaticMesh(Mesh);
        StudyDeskPrivate::StaticShape(Model,Root);
        Model->RegisterComponent();
        if (!Model->IsRegistered() || !Model->IsPhysicsCollisionEnabled()) return StudyDeskPrivate::Stop(TEXT("NoHullBody"));
        if (Trace)
        {
            UE_LOG(LogTemp,Display,TEXT("DeskMesh component=%s mesh=%s triangles=%d vertices=%d sections=%d materials=%d hulls=%d peer=%d"),
                *Model->GetName(),*Mesh->GetPathName(),Lod.GetNumTriangles(),Lod.GetNumVertices(),
                Lod.Sections.Num(),Model->GetNumMaterials(),Hulls,StudyDeskPrivate::Particle(Model));
        }
        for (int32 I=0;I<Lod.Sections.Num();++I)
        {
            const auto& S=Lod.Sections[I];
            auto* M=Model->GetMaterial(S.MaterialIndex);
            if (!IsValid(M)) return StudyDeskPrivate::Stop(TEXT("MissingMaterial"));
            if (Trace) UE_LOG(LogTemp,Display,TEXT("DeskMaterial section=%d slot=%d material=%s triangles=%u"),
                I,S.MaterialIndex,*M->GetPathName(),S.NumTriangles);
        }
        for (const auto& Spec:DeskBoxes)
        {
            const FString Name=TEXT("Desk_")+FString(Spec.Id).Replace(TEXT("."),TEXT("_"));
            auto* Box=NewObject<UBoxComponent>(Room,FName(*Name));
            StudyDeskPrivate::StaticShape(Box,Root);
            Box->SetRelativeLocation(FVector(Spec.X,Spec.Y,Spec.Z)*StudyDeskPrivate::MM);
            Box->InitBoxExtent(FVector(Spec.DX,Spec.DY,Spec.DZ)*(.5*StudyDeskPrivate::MM));
            Box->RegisterComponent();
            if (!Box->IsRegistered() || !Box->IsPhysicsCollisionEnabled()) return StudyDeskPrivate::Stop(TEXT("NoBoxBody"));
        }
    }
    if (Trace)
    {
        // Run once on the first game tick, after the room's ISM bodies exist.
        Room->GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Room,[Room,Model]()
        {
            StudyDeskPrivate::Inspect(Room,Model);
        }));
    }
}
