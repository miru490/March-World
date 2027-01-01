#include "StudyWood.h"
#include "AmberContact.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodyInstance.h"
#include "StudyUnits.h"

UBoxComponent* StudyWood::Create(UWorld* World, UStaticMesh* Cube, UMaterialInterface* Paint,
    const FVector& CenterUU, const FVector& SizeUU, int32 VisualId, bool bLoose, UBoxComponent* Mounted)
{
    if (!IsValid(World) || !IsValid(Cube) || !IsValid(Paint) ||
        CenterUU.ContainsNaN() || SizeUU.ContainsNaN() || SizeUU.GetMin() <= 0.)
    {
        return nullptr;
    }

    // A hinge supplies an unregistered, fully colliding root. Keep the same
    // timber dimensions, grain cut and visual identity as its fixed source.
    if (Mounted && (bLoose || Mounted->IsRegistered() || Mounted->GetWorld()!=World)) return nullptr;
    AActor* Piece = Mounted ? Mounted->GetOwner() : World->SpawnActor<AActor>();
    if (!Piece) return nullptr;
    auto Abort = [Piece]() -> UBoxComponent*
    {
        Piece->Destroy();
        return nullptr;
    };

    // Keep the walkable surface continuous even at millimetre scale.
    UBoxComponent* Body = Mounted ? Mounted : NewObject<UBoxComponent>(Piece);
    if (!Body || !Piece->SetRootComponent(Body)) return Abort();
    const auto Mobility = (bLoose||Mounted) ? EComponentMobility::Movable : EComponentMobility::Static;
    Body->SetMobility(Mobility);
    Body->SetRelativeLocation(CenterUU);
    Body->InitBoxExtent(SizeUU * .5);
    if (bLoose)
    {
        Body->SetCollisionProfileName(TEXT("PhysicsActor"));
        Body->SetCollisionResponseToAllChannels(ECR_Block);
        Body->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
        Body->CanCharacterStepUpOn = ECB_No;
        UPhysicalMaterial* Wood = NewObject<UPhysicalMaterial>(Body);
        if (!Wood) return Abort();
        Wood->Friction = .30f;
        Wood->StaticFriction = .36f;
        Wood->Restitution = 0.f;
        Wood->bOverrideFrictionCombineMode = Wood->bOverrideRestitutionCombineMode = true;
        Wood->FrictionCombineMode = EFrictionCombineMode::Min;
        Wood->RestitutionCombineMode = EFrictionCombineMode::Min;
        Body->SetPhysMaterialOverride(Wood);
        // Logical density 600 kg/m^3, or .6 mg/mm^3. One solver unit is 1 mg.
        const FVector S = SizeUU / (StudyUnits::UUPerCm * .1);
        Body->BodyInstance.SetMassOverride(.6 * S.X * S.Y * S.Z, true);
        Body->SetLinearDamping(0.f);
        Body->SetAngularDamping(.05f);
        Body->SetUseCCD(true);
        Body->SetSimulatePhysics(true);
    }
    else if(!Mounted)
    {
        Body->SetCollisionProfileName(TEXT("BlockAll"));
        Body->CanCharacterStepUpOn = ECB_Yes;
    }
    Body->ComponentTags.Add(TEXT("Timber"));
    Body->SetGenerateOverlapEvents(false);
    Body->SetCanEverAffectNavigation(false);
    Body->RegisterComponent();
    if (!Body->IsRegistered()) return Abort();

    // Ties break in the original local axis order. The physical box remains the
    // sole owner of contact and selection, including while a piece is in hand.
    int32 Axis[] = {0, 1, 2};
    if (SizeUU[Axis[1]] > SizeUU[Axis[0]]) Swap(Axis[1], Axis[0]);
    if (SizeUU[Axis[2]] > SizeUU[Axis[1]]) Swap(Axis[2], Axis[1]);
    if (SizeUU[Axis[1]] > SizeUU[Axis[0]]) Swap(Axis[1], Axis[0]);
    const bool Illustrated=World->GetMapName().EndsWith(TEXT("SixthRoom"));
    // All six faces share one UV field. One render component per board,
    // attached to the same box in all movement and dismantling states.
    UStaticMeshComponent* Face=NewObject<UStaticMeshComponent>(Piece);
    if(!Face || !Face->SetStaticMesh(Cube))return Abort();
    Face->SetupAttachment(Body);
    Face->SetMobility(Mobility);
    Face->SetRelativeScale3D(SizeUU/100.);
    Face->SetCollisionProfileName(TEXT("NoCollision"));
    Face->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Face->SetGenerateOverlapEvents(false);
    Face->SetCanEverAffectNavigation(false);
    Face->SetLightingChannels(true,true,false);
    auto* Surface=UMaterialInstanceDynamic::Create(Paint,Face);
    if(!Surface)return Abort();
    const FVector D=SizeUU/6.4;
    Surface->SetVectorParameterValue(TEXT("Dims"),FLinearColor(D.X,D.Y,D.Z));
    Surface->SetVectorParameterValue(TEXT("GrainAxis"),FLinearColor(float(Axis[0]),float(Axis[1]),float(Axis[2])));
    // A stable offset per authored piece, including after rematerialization
    // from history, a plan, a loose body or a save. No world position or RNG.
    // 2D additive recurrence using the plastic constant, implemented in fixed
    // point to avoid precision loss and drift with large, long-lived IDs.
    const uint32 Cut=static_cast<uint32>(VisualId);
    const auto Phase=[Cut](uint32 Step)
    {
        return float((Cut*Step)>>8u)*(1.f/16777216.f);
    };
    const FLinearColor Slice(Phase(3242174889u),Phase(2447445414u),Phase(1806756341u));
    Surface->SetVectorParameterValue(TEXT("BoardSlice"),Slice);
    if (VisualId<=18 && FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
    {
        UE_LOG(LogTemp,Display,TEXT("ArtFibre room=%d id=%d loose=%d size=%.3f,%.3f,%.3f slice=%.7f,%.7f,%.7f frame=%llu"),
            int(Illustrated),VisualId,int(bLoose),D.X,D.Y,D.Z,Slice.R,Slice.G,Slice.B,GFrameCounter);
    }
    Face->SetMaterial(0,Surface);
    Face->RegisterComponent();
    if(!Face->IsRegistered() || Face->IsCollisionEnabled() || Face->GetAttachParent()!=Body)return Abort();
    if(Illustrated)
    {
        auto* Ink=NewObject<UAmberContact>(Piece);
        if(!Ink || !Ink->Start(Body,bLoose))return Abort();
    }
    return Body;
}

bool StudyWood::SetHeld(UBoxComponent* Body, bool bHeld)
{
    if (!IsValid(Body) || !Body->IsRegistered() || !IsValid(Body->GetOwner()) ||
        Body->GetOwner()->GetRootComponent()!=Body || Body->Mobility!=EComponentMobility::Movable ||
        !Body->IsPhysicsCollisionEnabled() || !Body->IsQueryCollisionEnabled() ||
        Body->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Ignore ||
        Body->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block ||
        !Body->BodyInstance.IsValidBodyInstance()) return false;

    Body->SetSimulatePhysics(!bHeld);
    if (Body->IsSimulatingPhysics()==bHeld) return false;
    if (!bHeld)
    {
        // No velocity inheritance, even if the last hand movement and the
        // release were processed before the same physics update.
        Body->SetPhysicsLinearVelocity(FVector::ZeroVector);
        Body->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
        Body->WakeRigidBody();
        if (!Body->GetPhysicsLinearVelocity().IsZero() ||
            !Body->GetPhysicsAngularVelocityInRadians().IsZero()) return false;
    }
    return true;
}
