#include "DormScene.h"
#include "DormStyle.h"
#include "RoomLight.h"
#include "Materials/Material.h"
#include "Components/RectLightComponent.h"
#include "HAL/IConsoleManager.h"
#include "DormMapK.h"

#include "StudyGameMode.h"
#include "StudyUnits.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureCube.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/BodySetup.h"

namespace DormS
{
    constexpr double UU = StudyUnits::UUPerCm / 10.;
    static_assert(UU == 6.4);
    constexpr float Bounce = .025f;
    struct FFinishRecord
    {
        const TCHAR *Part, *Label, *Texture;
        int Kind, Axis;
        float Rough, Spec, Grain, Fibre, Gain, Mix, R, G, B;
    };
    // Unmodified pass 4 table from DormMaterial01.
    #include "DormFinishMap.inl"
    #include "Recipes.inl"
    static_assert(UE_ARRAY_COUNT(Recipes)==UE_ARRAY_COUNT(Stock));
    static_assert(UE_ARRAY_COUNT(Stock) == 583);

    // Only the light positions use the art plan's left-hand corner as origin.
    // Mesh transforms in the cooked level are already in world coordinates.
    static bool LightRoom(UWorld* World,FDormScene& Room)
    {
        auto* Cube = LoadObject<UTextureCube>(nullptr, TEXT("/Game/Dorm/T_WindowFill.T_WindowFill"));
        if (!Cube) return false;
        auto* Rig = World->SpawnActor<AActor>();
        if (!Rig) return false;
        Rig->SetActorHiddenInGame(false);

        auto* Door = NewObject<UBoxComponent>(Rig, TEXT("DoorOutside"));
        Door->SetBoxExtent(FVector(50,470,1110)*UU);
        Door->SetWorldLocation(FVector(-3050,115,1090)*UU);
        Door->SetCollisionProfileName(TEXT("BlockAll"));
        Door->SetGenerateOverlapEvents(false);
        Door->RegisterComponent();

        auto* Sky = NewObject<USkyLightComponent>(Rig);
        Sky->SetMobility(EComponentMobility::Movable);
        Sky->SourceType = SLS_SpecifiedCubemap;
        Sky->Cubemap = Cube;
        Sky->bLowerHemisphereIsBlack = false;
        Sky->SetIntensity(.32f);
        Sky->RegisterComponent();
        auto* Sun = NewObject<UDirectionalLightComponent>(Rig);
        Sun->SetMobility(EComponentMobility::Movable);
        Sun->SetWorldRotation(FVector(-4890,-1390,-2440).Rotation());
        Sun->SetLightColor(FLinearColor(1,.70f,.44f));
        Sun->SetIntensity(5.35f);
        Sun->SetDynamicShadowDistanceMovableLight(49000);
        Sun->SetDynamicShadowCascades(4);
        Sun->SetCascadeDistributionExponent(2.1f);
        Sun->SetShadowBias(.27f);
        Sun->RegisterComponent();

        const FLinearColor Cool(.79f,.91f,1);
        int32 Count = 0;
        auto Bulb = [Rig, &Count, &Room](FVector P, double Radius, float Power, FLinearColor Color)
        {
            auto* L = NewObject<UPointLightComponent>(Rig);
            L->SetMobility(EComponentMobility::Movable);
            L->SetWorldLocation(FVector(P.X-3000,1500-P.Y,P.Z)*UU);
            L->SetUseInverseSquaredFalloff(false);
            L->SetLightFalloffExponent(3);
            L->SetAttenuationRadius(Radius*UU);
            L->SetSourceRadius(45*UU);
            L->SetLightColor(Color);
            L->SetIntensity(Power);
            L->SetSpecularScale(.3f);
            L->SetCastShadows(true);
            L->SetShadowBias(.18f);
            L->RegisterComponent();
            if (L->IsRegistered()){++Count;Room.Lamps.Add(L);}
        };
        Bulb({1160,1490,2690},3420,2.45f,Cool);
        Bulb({3410,1490,2690},3580,2.9f,Cool);
        Bulb({5150,1240,2690},2800,2.1f,Cool);
        Bulb({5850,1000,1720},3400,2.75f,{.66f,.86f,1});
        Bulb({-80,1620,1580},2400,2.6f,Cool);
        Bulb({906,2580,1490},1420,2.12f,{1,.82f,.68f});
        Bulb({1400,2340,1160},1250,.95f,Cool);
        auto* Air = NewObject<UExponentialHeightFogComponent>(Rig);
        Air->SetFogDensity(.0016f);
        Air->SetFogHeightFalloff(.001f);
        // Long sight lines in the 6.4 UU/mm dorm need a very weak medium.
        // Ramp in from 0.17 metres so the keyboard and UI stay clear.
        Air->SetStartDistance(1140.f);
        Air->SetFogMaxOpacity(.16f);
        Air->SetVolumetricFog(true);
        Air->SetVolumetricFogDistance(43800.f);
        Air->SetVolumetricFogStartDistance(840.f);
        Air->SetVolumetricFogNearFadeInDistance(580.f);
        Air->SetVolumetricFogScatteringDistribution(.47f);
        Air->SetVolumetricFogAlbedo(FColor(231,235,245));
        Air->SetVolumetricFogExtinctionScale(1.42f);
        Air->SetFogInscatteringColor(FLinearColor(.16f,.235f,.32f));
        Air->RegisterComponent();
        Room.Sky=Sky;Room.Sun=Sun;Room.Air=Air;
        const bool Good = Count == 7 && Sky->IsRegistered() && Sun->IsRegistered() && Air->IsRegistered()
            && Door->IsRegistered() && Door->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics
            && Door->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block;
        UE_LOG(LogTemp, Display, TEXT("DormLight preset=0 points=%d sky=%s sun=5.35 door=%s ready=%d"),
            Count, *Cube->GetName(), *(Door->GetComponentLocation()/UU).ToString(), int32(Good));
        return Good;
    }

    static uint64 Bit(const SceneRates::FPart& P)
    {
        return P.Unit < 0 ? 0 : uint64(1) << P.Unit;
    }

    static bool Solid(const UStaticMeshComponent* C)
    {
        return C->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics
            && C->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block
            && C->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block
            && C->GetCollisionResponseToChannel(ECC_PhysicsBody) == ECR_Block;
    }
}

void FDormScene::Camera(UCameraComponent* Eye)
{
    Eye->FieldOfView = 86.f;
    auto& P = Eye->PostProcessSettings;
    auto* Contact=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Atelier/M_AirContact.M_AirContact"));
    if(!Contact)
    {
        UE_LOG(LogTemp,Error,TEXT("Missing contact lighting material"));
        FPlatformMisc::RequestExit(false);return;
    }
    auto* Ambient=UMaterialInstanceDynamic::Create(Contact,Eye);
    P.WeightedBlendables.Array.Add(FWeightedBlendable(1.f,Ambient));
    UE_LOG(LogTemp,Display,TEXT("ArtContact room=0 view=player material=%s pass=before-dof"),*GetNameSafe(Contact));
    P.bOverride_ColorGammaShadows=true;
    P.ColorGammaShadows=FVector4(1.036f,1.045f,1.061f,1.032f);
    P.bOverride_ColorSaturationShadows=true;
    P.ColorSaturationShadows=FVector4(1.f,1.f,1.f,.887f);
    P.bOverride_ColorGainHighlights=true;
    P.ColorGainHighlights=FVector4(1.023f,1.012f,.981f,1.f);
    P.bOverride_BloomIntensity=true;P.BloomIntensity=.408f;
    P.bOverride_AmbientOcclusionIntensity=true; P.AmbientOcclusionIntensity=1;
    P.bOverride_AmbientOcclusionPower=true; P.AmbientOcclusionPower=2.47f;
    P.bOverride_AmbientOcclusionRadius=true; P.AmbientOcclusionRadius=98.f;
    P.bOverride_AmbientOcclusionRadiusInWS=true; P.AmbientOcclusionRadiusInWS=false;
    P.bOverride_AmbientOcclusionFadeDistance=true; P.AmbientOcclusionFadeDistance=46000;
    P.bOverride_AmbientOcclusionFadeRadius=true; P.AmbientOcclusionFadeRadius=7000;
    P.bOverride_AmbientOcclusionBias=true; P.AmbientOcclusionBias=.95f;
    P.bOverride_AmbientOcclusionQuality=true; P.AmbientOcclusionQuality=90;
}

FDormScene* FDormScene::Get(UWorld* World)
{
    auto* Mode = World ? World->GetAuthGameMode<AStudyGameMode>() : nullptr;
    return Mode ? &Mode->Scene : nullptr;
}

bool FDormScene::Init(UWorld* World)
{
    if (!World || bReady || !Surfaces.IsEmpty()) return false;
    TSet<FName> Owners;
    int32 Eligible = 0, Boxes = 0;
    uint64 Units = 0;
    for (const auto& P : SceneRates::Parts)
    {
        const FName Id(P.Id);
        if (Id.IsNone() || Surfaces.Contains(Id) || P.Unit < -1 || P.Unit >= 40 ||
            (P.Unit >= 0 && FCString::Strcmp(P.Owner, SceneRates::Units[P.Unit].Owner)))
        {
            UE_LOG(LogTemp, Error, TEXT("DormSource rejected=Table id=%s"), P.Id);
            return false;
        }
        Surfaces.Add(Id).Part = &P;
        Owners.Add(FName(P.Owner));
        Eligible += int32(P.Unit >= 0);
        Units |= DormS::Bit(P);
        Boxes += int32(P.bBox);
    }
    for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
    {
        auto* C = It->GetStaticMeshComponent();
        const auto Id = It->Tags.Num() == 3 ? It->Tags[0] : NAME_None;
        auto* S = Surfaces.Find(Id);
        if (!S || S->Mesh.IsValid() || !C || !C->GetStaticMesh() || ByComponent.Contains(C))
        {
            UE_LOG(LogTemp, Error, TEXT("DormSource rejected=Identity id=%s tags=%d duplicate=%d"),
                *Id.ToString(), It->Tags.Num(), int32(S && S->Mesh.IsValid()));
            return false;
        }
        const auto& P = *S->Part;
        UStaticMesh* Mesh = C->GetStaticMesh();
        auto* Base = C->GetMaterial(0);
        const auto* Body = Mesh->GetBodySetup();
        const FVector Center = C->GetRelativeLocation()/DormS::UU;
        const FVector Size = Mesh->GetBoundingBox().GetSize()/DormS::UU;
        const bool Matches = It->ActorHasTag(FName(P.Owner))
            && Mesh->GetPathName() == FString::Printf(TEXT("/Game/Dorm/%s.%s"), P.Mesh, P.Mesh)
            && Base && Base->GetFName() == FName(*FString::Printf(TEXT("M_%s"), P.Material))
            && C == It->GetRootComponent() && !C->GetAttachParent()
            && C->GetRelativeScale3D().Equals(FVector::OneVector, 1e-6)
            && C->GetRelativeRotation().IsNearlyZero(1e-6)
            && Center.Equals(FVector(P.X,P.Y,P.Z), .005)
            && Size.Equals(FVector(P.SX,P.SY,P.SZ), .005)
            && Body && Body->GetCollisionTraceFlag() == (P.bBox ? CTF_UseSimpleAsComplex : CTF_UseComplexAsSimple)
            && DormS::Solid(C) && C->IsVisible() && !It->IsHidden();
        if (!Matches)
        {
            UE_LOG(LogTemp, Error, TEXT("DormSource rejected=Scene id=%s owner=%s mesh=%s mat=%s mm=%s size=%s flag=%d collision=%d visible=%d"),
                P.Id, P.Owner, *Mesh->GetPathName(), *GetNameSafe(Base), *Center.ToString(), *Size.ToString(),
                Body ? int32(Body->GetCollisionTraceFlag()) : -1, int32(C->GetCollisionEnabled()), int32(C->IsVisible()));
            return false;
        }
        S->Mesh = C;
        S->bShadow = C->CastShadow;
        ByComponent.Add(C, &P);
    }
    for (const auto& Entry : Surfaces)
    {
        if (!Entry.Value.Mesh.IsValid())
        {
            UE_LOG(LogTemp, Error, TEXT("DormSource rejected=Missing id=%s"), Entry.Value.Part->Id);
            return false;
        }
    }
    int32 Retired=0;
    for(const auto& Entry:Surfaces)
    {
        const auto& S=Entry.Value;
        if(!DormMapK::Retired(S.Part->Id))continue;
        if(S.Part->Unit>=0 || FCString::Strcmp(S.Part->Owner,TEXT("Keys")))return false;
        UStaticMeshComponent* C=S.Mesh.Get();
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        C->SetCastShadow(false);
        C->SetVisibility(false);
        C->SetHiddenInGame(true);
        ++Retired;
        UE_LOG(LogTemp,Display,TEXT("DormRetire id=%s visible=%d collision=%d shadow=%d query=%d"),S.Part->Id,int(C->IsVisible()),int(C->GetCollisionEnabled()),int(C->CastShadow),int(C->IsQueryCollisionEnabled()));
    }
    UE_LOG(LogTemp,Display,TEXT("DormReplace source=%d retired=%d retained=%d digest=%s"),Surfaces.Num(),Retired,Surfaces.Num()-Retired,DormMapK::Digest);
    bReady = Retired==8 && Surfaces.Num() == 596 && ByComponent.Num() == 596 && Boxes == 115
        && Owners.Num() == 157 && Eligible == 108 && Units == ((uint64(1) << 40)-1)
        && DormS::LightRoom(World,*this) && Paint(World) && Intact();
    UE_LOG(LogTemp, Display, TEXT("DormRegister ready=%d map=%s revision=%s digest=%s components=%d owners=%d boxes=%d eligible=%d units=%010llX"),
        int32(bReady), *World->GetMapName(), SceneRates::Version, SceneRates::Digest, ByComponent.Num(), Owners.Num(), Boxes, Eligible, Units);
    return bReady;
}

bool FDormScene::Paint(UWorld* World)
{
    auto* Master = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Finish/M_Painted.M_Painted"));
    if (!Master) return false;
    TMap<FName, UTexture2D*> Maps;
    TMap<FName, UMaterialInstanceDynamic*> Shared;
    TSet<FName> Painted, Labels;
    int32 Individual = 0;
    for (const auto& R : DormS::Stock)
    {
        const FName Id(R.Part), Label(R.Label);
        auto* S = Surfaces.Find(Id);
        if (!S || Painted.Contains(Id)) return false;
        Painted.Add(Id);
        Labels.Add(Label);
        S->Original = FLinearColor(R.R*R.Gain, R.G*R.Gain, R.B*R.Gain);
        // Every selectable source gets a private instance. Tinting one chair must
        // never change a neighbour which uses the same E01 paint recipe.
        const bool Private = S->Part->Unit >= 0;
        auto* Ref = Private ? nullptr : Shared.FindRef(Label);
        if (!Ref)
        {
            Ref = UMaterialInstanceDynamic::Create(Master, World);
            if (!Ref) return false;
            Ref->SetVectorParameterValue(TEXT("Tint"), S->Original);
            Ref->SetVectorParameterValue(TEXT("Info"), FLinearColor(R.Kind,R.Axis,R.Mix));
            Ref->SetVectorParameterValue(TEXT("Optics"), FLinearColor(R.Spec,R.Grain,R.Fibre));
            Ref->SetScalarParameterValue(TEXT("Rough"), R.Rough);
            Ref->SetScalarParameterValue(TEXT("Fine"), 1.f);
            Ref->SetScalarParameterValue(TEXT("PassNo"), float(DormS::FinishPass));
            Ref->SetScalarParameterValue(TEXT("Bounce"), DormS::Bounce);
            if (*R.Texture)
            {
                auto*& Map = Maps.FindOrAdd(FName(R.Texture));
                if (!Map) Map = LoadObject<UTexture2D>(nullptr,
                    *FString::Printf(TEXT("/Game/Dorm/T_%s.T_%s"), R.Texture, R.Texture));
                if (!Map) return false;
                Ref->SetTextureParameterValue(TEXT("Original"), Map);
            }
            if (Private) ++Individual;
            else Shared.Add(Label, Ref);
        }
        S->Mesh->SetMaterial(0, Ref);
    }
    // The two windows, six tubes and five terminal parts retain E01 base materials.
    int32 Glass = 0, Tubes = 0, Screen = 0;
    for (const auto& Entry : Surfaces)
    {
        if (Painted.Contains(Entry.Key)) continue;
        if (Entry.Value.Part->Unit >= 0) return false;
        auto* C = Entry.Value.Mesh.Get();
        auto* Base = C->GetMaterial(0);
        auto* M = UMaterialInstanceDynamic::Create(Base, World);
        if (!M) return false;
        const FName Name = Base->GetFName();
        Glass += int32(Name == TEXT("M_glass"));
        Tubes += int32(Name == TEXT("M_tube"));
        Screen += int32(Name == TEXT("M_screen"));
        if (Name == TEXT("M_glass") || Name == TEXT("M_tube"))
            M->SetVectorParameterValue(TEXT("Radiance"), FLinearColor::White);
        else
            M->SetScalarParameterValue(TEXT("Bounce"), Name == TEXT("M_screen") ? .54f : DormS::Bounce);
        C->SetMaterial(0, M);
    }
    UE_LOG(LogTemp, Display, TEXT("DormPaint stage=%d painted=%d recipes=%d textures=%d private=%d shared=%d panes=%d tubes=%d screens=%d"),
        DormS::FinishPass, Painted.Num(), Labels.Num(), Maps.Num(), Individual, Shared.Num(), Glass, Tubes, Screen);
    return Labels.Num() == 139 && Maps.Num() == 4 && Individual == 108 && Glass == 2 && Tubes == 6 && Screen == 1;
}

const SceneRates::FPart* FDormScene::Find(const UPrimitiveComponent* C) const
{
    return bReady && IsValid(C) ? ByComponent.FindRef(C) : nullptr;
}

UStaticMeshComponent* FDormScene::Component(const SceneRates::FPart& Part) const
{
    const auto* S = Surfaces.Find(FName(Part.Id));
    return bReady && S && !DormMapK::Retired(Part.Id) ? S->Mesh.Get() : nullptr;
}

bool FDormScene::Intact() const
{
    for (const auto& Entry : Surfaces)
    {
        const auto& S = Entry.Value;
        auto* C = S.Mesh.Get();
        const bool Present = !DormMapK::Retired(S.Part->Id) && (Gone & DormS::Bit(*S.Part)) == 0;
        if (!C || !C->GetOwner() || C->GetOwner()->IsHidden() || C->IsVisible() != Present
            || C->CastShadow != (Present && S.bShadow)
            || !C->GetStaticMesh() || !Cast<UMaterialInstanceDynamic>(C->GetMaterial(0))
            || (Present ? !DormS::Solid(C) : C->GetCollisionEnabled() != ECollisionEnabled::NoCollision))
        {
            UE_LOG(LogTemp, Error, TEXT("DormSource rejected=State id=%s present=%d"), S.Part->Id, int32(Present));
            return false;
        }
    }
    return !Finishes || Finishes->Check(Gone);
}

bool FDormScene::Apply(uint64 Removed)
{
    if (!bReady || !SceneRates::Valid(Removed)) return false;
    if (!Intact()) { bReady = false; return false; }
    const uint64 Old = Gone;
    const uint64 Changed = Old ^ Removed;
    if (!Changed) return true;
    Highlight(0);
    auto Switch = [this, Changed](uint64 Mask)
    {
        for (const auto& Entry : Surfaces)
        {
            const auto& S = Entry.Value;
            const auto& P = *S.Part;
            if (!(Changed & DormS::Bit(P))) continue;
            const bool On = (Mask & DormS::Bit(P)) == 0;
            auto* C = S.Mesh.Get();
            C->SetCollisionEnabled(On ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
            C->SetCastShadow(On && S.bShadow);
            C->SetVisibility(On);
            C->SetHiddenInGame(!On);
            UE_LOG(LogTemp, Display, TEXT("DormToggle mask=%010llX id=%s owner=%s unit=%s visible=%d collision=%d solid=%d shadow=%d mm=%s"),
                Mask, P.Id, P.Owner, SceneRates::Units[P.Unit].Id, int32(C->IsVisible()), int32(C->GetCollisionEnabled()),
                int32(DormS::Solid(C)), int32(C->CastShadow), *(C->GetComponentLocation()/DormS::UU).ToString());
        }
        if(Finishes)Finishes->Toggle(Mask,Changed);
        Gone = Mask;
    };
    Switch(Removed);
    if (Intact()) return true;
    Switch(Old);
    bReady = Intact();
    return false;
}

void FDormScene::Highlight(uint64 Selected)
{
    Selected &= ~Gone;
    if (!bReady || Selected == Highlighted) return;
    const uint64 Changed = Selected ^ Highlighted;
    for (const auto& Entry : Surfaces)
    {
        const auto& S = Entry.Value;
        const uint64 Bit = DormS::Bit(*S.Part);
        if (!(Changed & Bit) || !S.Mesh.IsValid()) continue;
        if (auto* M = Cast<UMaterialInstanceDynamic>(S.Mesh->GetMaterial(0)))
        {
            M->SetVectorParameterValue(TEXT("Tint"), (Selected & Bit) ? FLinearColor(1.f,.58f,.034f) : S.Original);
            M->SetScalarParameterValue(TEXT("Bounce"), (Selected & Bit) ? .8f : CurrentBounce);
        }
    }
    if(Finishes)Finishes->Select(Selected);
    Highlighted = Selected;
}

UStaticMeshComponent* FDormScene::Lookup(FName Id) const
{
    const auto* Surface=Surfaces.Find(Id);
    return Surface?Surface->Mesh.Get():nullptr;
}

// E01 material pass after (and independent of) the unchanged 596-part registry.
bool FDormScene::InstallFinish(UWorld* World)
{
    constexpr double UU=6.4;
    if(!Intact()||Lamps.Num()!=7)return false;
    auto* Master=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/After/M_After.M_After"));
    auto* Gate=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Atelier/M_SignalGlass.M_SignalGlass"));
    if(!Master||!Gate||!Lookup(TEXT("Gate.screen")))return false;
    int Used=0;
    for(int I=0;I<UE_ARRAY_COUNT(DormS::Stock);I++)
    {
        const auto& R=DormS::Stock[I];
        if(DormMapK::Retired(R.Part))continue;
        auto* C=Lookup(FName(R.Part));if(!C)return false;
        auto* D=UMaterialInstanceDynamic::Create(Master,C);if(!D)return false;
        D->SetVectorParameterValue(TEXT("Tint"),FLinearColor(R.R*R.Gain,R.G*R.Gain,R.B*R.Gain));
        D->SetVectorParameterValue(TEXT("Info"),FLinearColor(R.Kind,R.Axis,R.Mix));
        D->SetVectorParameterValue(TEXT("Optics"),FLinearColor(R.Spec,R.Grain,R.Fibre));
        D->SetScalarParameterValue(TEXT("Rough"),R.Rough);
        D->SetScalarParameterValue(TEXT("Fine"),1.f);
        D->SetScalarParameterValue(TEXT("PassNo"),float(DormS::FinishPass));
        D->SetScalarParameterValue(TEXT("Recipe"),float(DormS::Recipes[I]));
        D->SetScalarParameterValue(TEXT("UseGain"),1.f);
        D->SetScalarParameterValue(TEXT("Echoes"),1.f);
        D->SetScalarParameterValue(TEXT("SampleNo"),0.f);
        D->SetScalarParameterValue(TEXT("PrintGain"),1.f);
        D->SetVectorParameterValue(TEXT("Actions"),FLinearColor(1,1,1));
        if(*R.Texture)
        {
            auto* T=LoadObject<UTexture2D>(nullptr,*FString::Printf(TEXT("/Game/Dorm/T_%s.T_%s"),R.Texture,R.Texture));
            if(!T)return false;
            D->SetTextureParameterValue(TEXT("Original"),T);
        }
        C->SetMaterial(0,D);++Used;
    }
    Panel=UMaterialInstanceDynamic::Create(Gate,World);
    if(!Panel)return false;
    Lookup(TEXT("Gate.screen"))->SetMaterial(0,Panel);
    auto* Rig=Sky->GetOwner();
    for(int i=0;i<3;i++)
    {
        auto* L=NewObject<URectLightComponent>(Rig);
        L->SetMobility(EComponentMobility::Movable);
        L->SetWorldLocation(FVector(i==0?-1840.:i==1?410.:2150.,i==2?260.:10.,2718.)*UU);
        L->SetWorldRotation(FRotator(-90,90,0));
        L->SetSourceWidth(1020.f*6.4f);L->SetSourceHeight(186.f*6.4f);
        L->SetVolumetricScatteringIntensity(.21f);
        L->SetIntensityUnits(ELightUnits::Candelas);
        L->SetAttenuationRadius(4880*UU);
        L->SetLightColor({1.f,.92f,.823f});
        L->SetIntensity(0);
        L->SetShadowBias(.15f);L->SetCastShadows(true);L->SetSpecularScale(.86f);
        L->ContactShadowLengthInWS=true;
        L->ContactShadowLength=(i==0?9.f:6.f)*6.4f;
        L->ContactShadowCastingIntensity=.79f;
        L->RegisterComponent();TubeLights.Add(L);
    }
    // One broad return from the window side. It belongs to the whole desk,
    // never to a key, a source object or a player-created board.
    DeskReturn=NewObject<URectLightComponent>(Rig,TEXT("DeskReturn"));
    DeskReturn->SetMobility(EComponentMobility::Movable);
    DeskReturn->SetWorldLocation(FVector(-1874.,-808.,1022.)*UU);
    DeskReturn->SetWorldRotation(FVector(-315.,-198.,-262.).Rotation());
    DeskReturn->SetSourceWidth(358.f*6.4f);
    DeskReturn->SetSourceHeight(105.f*6.4f);
    DeskReturn->SetIntensityUnits(ELightUnits::Candelas);
    DeskReturn->SetAttenuationRadius(950.f*6.4f);
    DeskReturn->SetShadowBias(.14f);
    DeskReturn->SetCastShadows(true);
    DeskReturn->SetVolumetricScatteringIntensity(.06f);
    DeskReturn->SetSpecularScale(1.f);
    DeskReturn->SetDiffuseScale(.53f);
    DeskReturn->ContactShadowLengthInWS=true;
    DeskReturn->ContactShadowLength=5.8f*6.4f;
    DeskReturn->ContactShadowCastingIntensity=.55f;
    DeskReturn->SetIntensity(0.f);
    DeskReturn->RegisterComponent();
    if(!DeskReturn->IsRegistered())return false;
    // One east-facing aperture on the inside of the real sash.
    // Warm and cool returns into the aisle are controlled by the current
    // environment only. Never add fixtures to individual planks.
    WindowReturn=NewObject<URectLightComponent>(Rig);
    WindowReturn->SetMobility(EComponentMobility::Movable);
    WindowReturn->SetWorldLocation(FVector(2942.,595.,1701.)*UU);
    WindowReturn->SetWorldRotation(FVector(-1.,-.145,-.155).Rotation());
    WindowReturn->SetSourceWidth(1238.f*6.4f);
    WindowReturn->SetSourceHeight(1376.f*6.4f);
    WindowReturn->SetIntensityUnits(ELightUnits::Candelas);
    WindowReturn->SetAttenuationRadius(6766.f*6.4f);
    WindowReturn->SetShadowBias(.192f);
    WindowReturn->SetCastShadows(true);
    WindowReturn->SetSpecularScale(.679f);
    WindowReturn->SetDiffuseScale(.91f);
    WindowReturn->SetVolumetricScatteringIntensity(.061f);
    WindowReturn->ContactShadowLengthInWS=true;
    WindowReturn->ContactShadowLength=9.6f*6.4f;
    WindowReturn->ContactShadowCastingIntensity=.312f;
    WindowReturn->SetIntensity(0.f);
    WindowReturn->RegisterComponent();
    if(!WindowReturn->IsRegistered())return false;
    auto Make=[Rig](FVector At,float Radius)
    {
        auto* L=NewObject<UPointLightComponent>(Rig);
        L->SetMobility(EComponentMobility::Movable);L->SetWorldLocation(At*6.4);
        L->SetUseInverseSquaredFalloff(false);L->SetLightFalloffExponent(3);
        L->SetAttenuationRadius(Radius*6.4f);L->SetSourceRadius(42*6.4f);L->SetShadowBias(.18f);
        L->SetIntensity(0);L->SetCastShadows(true);L->RegisterComponent();return L;
    };
    Wash=Make({-2190,-1091,842},390);Monitor=Make({-2395,-1030,1020},820);
    Monitor->SetSourceRadius(640);Monitor->SetSourceLength(1472);Monitor->SetWorldRotation(FRotator(0,90,0));Monitor->SetSpecularScale(.82f);
    TSharedPtr<FDormStyle> Appearance=MakeShared<FDormStyle>();
    if(!Appearance->Install(*this))return false;
    Finishes=MoveTemp(Appearance);
    Lighting(0,0,0,1);
    UE_LOG(LogTemp,Display,TEXT("PassageFinish source=583 live=%d skipped=%d original=596 after=%s signal=%s ready=%d"),Used,583-Used,*GetNameSafe(Master),*GetNameSafe(Gate),int(Intact()));
    return Used==575&&Intact();
}

void FDormScene::Lighting(int Environment,int Stage,float Reveal,float Veil)
{
    if(!Panel)return;
    Panel->SetScalarParameterValue(TEXT("Unfold"),Reveal);
    Panel->SetScalarParameterValue(TEXT("Veil"),Veil);
    // Round spill changes only. The LCD keeps its continuous boot animation.
    const float Progress=Stage==2?FMath::RoundToFloat(FMath::Clamp(Reveal,0.f,1.f)*72.f)/72.f:0.f;
    const float Lit=Stage?1.f+Progress:0.f;
    if(Finishes && Finishes->Signal(Environment,Stage,Lit))
    {
        for(const auto& Weak:Caps)if(auto* Cap=Weak.Get())Cap->SetScalarParameterValue(TEXT("GlowState"),Lit);
        const auto& Level=North::Preset(Environment?4+Environment:0);
        const FLinearColor Shine=FMath::Lerp(FLinearColor(.28f,.53f,.87f),FLinearColor(1.f,.76f,.66f),Progress);
        Monitor->SetLightColor(Shine);Wash->SetLightColor(Shine);
        Monitor->SetIntensity(Stage?Level.Glow*(.72f+.344f*Progress):0.f);
        Wash->SetIntensity(Stage?(Level.Spill+.22f)*(.62f+.43f*Progress):0.f);
    }
    if(CurrentSky==Environment&&DisplayStage==Stage)return;
    CurrentSky=Environment;DisplayStage=Stage;
    auto P=North::Preset(Environment?4+Environment:0);
    const bool On=Environment==0,Dark=Environment==5;
    P.Sky.Power*=On?1.04f:1.02f;P.Sun.Power*=On?.60f:.92f;
    P.Bounce*=Dark?1.02f:On?.78f:.89f;
    P.Points[3].Power*=On?.56f:.90f;P.Points[4].Power*=On?.64f:.96f;
    P.Points[5].Power*=On?.76f:.99f;P.Points[6].Power*=On?.94f:.98f;
    if(On)
    {
        P.Points[5].Color={.918f,.971f,1.f};P.Points[6].Color={.84f,.93f,1.f};P.Tube={1.74f,1.6f,1.42f};
        P.Sky.Color={.775f,.902f,1.f};P.Points[3].Power*=1.33f;P.Sun.Color={1.f,.787f,.572f};
    }
    // Soft blue occluded light remains under the bunk after the last direct
    // amber patch has moved from the headphones to the back wall.
    if(Environment==3)
    {
        P.Sky.Power=.211f;
        P.Bounce=.023f;
        P.Points[5]={.706f,{.731f,.778f,1.f}};
        P.Points[6]={.862f,{1.f,.551f,.276f}};
    }
    if(Environment==5)
    {
        P.Sky.Power=.129f;
        P.Points[5]={.254f,{.524f,.719f,1.f}};
        P.Points[6]={.344f,{.739f,.806f,1.f}};
        P.Bounce=.0229f;
    }
    const float Aperture[]={4920.f,11120.f,17980.f,8540.f,10740.f,2880.f};
    const FLinearColor Reflection[]={{.729f,.852f,1.f},{1.f,.725f,.482f},{.846f,.917f,1.f},
        {1.f,.487f,.243f},{.606f,.818f,1.f},{.39f,.618f,1.f}};
    WindowReturn->SetLightColor(Reflection[Environment]);
    WindowReturn->SetIntensity(Aperture[Environment]);
    P.Points[3].Power*=.702f;
    CurrentBounce=P.Bounce;
    if(Environment!=0)
    {
        const float Rebound[]={0.f,.158f,.158f,.119f,.114f,.071f};
        P.Sky.Power+=Rebound[Environment];
        if(Environment==1 || Environment==3)
        {
            P.Points[3].Power*=1.14f;
            P.Points[4].Power*=1.35f;
        }
    }
    const float Power[]={23100.f,23800.f,19800.f};
    for(int i=0;i<3;++i)TubeLights[i]->SetIntensity(On?Power[i]:0);
    const float CapReflection[]={.82f,.49f,.96f,.31f,.38f,.062f};
    for(const auto& Weak:Caps)if(auto* Cap=Weak.Get())
    {
        Cap->SetScalarParameterValue(TEXT("WindowLight"),CapReflection[Environment]);
        Cap->SetScalarParameterValue(TEXT("GlowState"),Lit);
    }
    const float DeskPower[]={325.f,279.f,516.f,446.f,259.f,126.f};
    const FLinearColor DeskHue[]={{.846f,.922f,1.f},{.985f,.818f,.662f},{1.f,.90f,.77f},
        {1.f,.631f,.414f},{.657f,.813f,1.f},{.46f,.61f,1.f}};
    DeskReturn->SetLightColor(DeskHue[Environment]);
    DeskReturn->SetIntensity(DeskPower[Environment]);
    Sky->SetIntensity(P.Sky.Power);Sky->SetLightColor(P.Sky.Color);
    Sun->SetWorldRotation(P.Ray.Rotation());Sun->SetIntensity(P.Sun.Power);Sun->SetLightColor(P.Sun.Color);
    Air->SetFogInscatteringColor(P.Outside);
    const float AirDensity[]={.0045f,.0057f,.0049f,.0052f,.00613f,.00122f};
    const float Beam[]={6.12f,10.33f,7.88f,11.8f,.08f,.06f};
    Air->SetFogDensity(AirDensity[Environment]);
    Sun->SetVolumetricScatteringIntensity(Beam[Environment]);
    const auto* Volume=IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricFog"));
    const auto* Method=IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.FilterMethod"));
    UE_LOG(LogTemp,Display,TEXT("ArtAir preset=%d enabled=%d volume=%d density=%.6f beam=%.3f filter=%d aperture=%.2f"),
        Environment,int(Air->bEnableVolumetricFog),Volume?Volume->GetInt():-1,
        AirDensity[Environment],Beam[Environment],Method?Method->GetInt():-1,WindowReturn->Intensity);
    Monitor->SetVolumetricScatteringIntensity(.14f);
    Wash->SetVolumetricScatteringIntensity(.08f);
    const float Radius[]={45,45,45,350,240,180,204};
    for(int i=0;i<7;i++)
    {
        Lamps[i]->SetSourceRadius(Radius[i]*6.4f);
        Lamps[i]->SetVolumetricScatteringIntensity(i==3?.54f:.165f);
        Lamps[i]->SetLightColor(P.Points[i].Color);
        Lamps[i]->SetIntensity(i<3?0.f:P.Points[i].Power);
    }
    Monitor->SetAttenuationRadius((Dark?680:820)*6.4f);
    Panel->SetScalarParameterValue(TEXT("Typing"),Stage>=1?1.f:0.f);
    Panel->SetScalarParameterValue(TEXT("Lumen"),Stage?P.SignalLevel:1.f);
    for(auto& Pair:Surfaces)
    {
        if(!Pair.Value.Mesh.IsValid()||DormMapK::Retired(Pair.Value.Part->Id))continue;
        auto* D=Cast<UMaterialInstanceDynamic>(Pair.Value.Mesh->GetMaterial(0));
        if(!D||D==Panel)continue;
        const FName Key=D->GetMaterial()->GetFName();
        if(Key==TEXT("M_glass"))D->SetVectorParameterValue(TEXT("Radiance"),P.Glass);
        else if(Key==TEXT("M_tube"))D->SetVectorParameterValue(TEXT("Radiance"),P.Tube);
        else D->SetScalarParameterValue(TEXT("Bounce"),(DormS::Bit(*Pair.Value.Part)&Highlighted)?.80f:P.Bounce);
    }
    if(Finishes)Finishes->SetLight(Environment,Stage,CurrentBounce);
    UE_LOG(LogTemp,Display,TEXT("PassageLight room=0 env=%d stage=%d glow=%.5f spill=%.5f ceiling=%.2f sun=%.4f sky=%.4f at=%.9f frame=%llu"),
        Environment,Stage,Monitor->Intensity,Wash->Intensity,TubeLights[0]->Intensity,Sun->Intensity,Sky->Intensity,FPlatformTime::Seconds(),GFrameCounter);
}

