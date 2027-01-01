#include "DormStyle.h"
#include "DormScene.h"
#include "DormGlass.h"
#include "DormMapK.h"
#include "StudyUnits.h"
#include "Components/StaticMeshComponent.h"
#include "Components/RectLightComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/Actor.h"
#include "Misc/CommandLine.h"

namespace RoomFinish12A
{
    enum EMode : uint8 { Coat, Wrap, Hardware };
    struct FLook
    {
        const TCHAR* Part;
        const TCHAR* Shape;
        const TCHAR* Finish;
        EMode How;
        int32 Role;
        float Variation;
        uint32 RGB;
        float Scale;
        bool Shadow;
    };
    const FLook Styles[]={
#include "StyleDesk.inl"
#include "StyleStation.inl"
#include "StyleWalls.inl"
#include "StyleArrival.inl"
#include "StyleDetails.inl"
#include "StyleFrame.inl"
#include "StyleFurnish.inl"
#include "StyleWash.inl"
#include "StylePractical.inl"
#include "StyleTextile.inl"
#include "StyleLight.inl"
#include "StyleObjects.inl"
    };
    template<class T> static T* Load(const FString& Asset)
    {
        const FString Path=FString::Printf(TEXT("/Game/Atelier/%s.%s"),*Asset,*Asset);
        auto* Value=LoadObject<T>(nullptr,*Path);
        if(!Value || Value->GetName()!=Asset)
        {
            UE_LOG(LogTemp,Error,TEXT("Atelier failed asset check %s"),*Asset);
            return nullptr;
        }
        return Value;
    }
}

bool FDormStyle::Install(FDormScene& Scene)
{
    using namespace RoomFinish12A;
    if(!All.IsEmpty() || !Scene.Intact())return false;
    UMaterialInterface* Interior=Load<UMaterialInterface>(TEXT("M_Interior"));
    if(!Interior)return false;
    TSet<FName> Surfaces;
    int32 Coats=0,Layers=0,Swaps=0;
    for(const FLook& S:Styles)
    {
        const FName Id(S.Part);
        auto* Parent=Scene.Lookup(Id);
        const auto* Part=Parent?Scene.Find(Parent):nullptr;
        if(!Part || DormMapK::Retired(S.Part) || !Parent->IsVisible() ||
           FCString::Strcmp(Part->Id,S.Part)!=0 || (S.How!=Hardware && Surfaces.Contains(Id)))return false;
        if(S.How!=Hardware)Surfaces.Add(Id);
        UMaterialInterface* Base=Load<UMaterialInterface>(S.Finish);
        if(!Base)return false;
        auto* View=Parent;
        if(S.How!=Coat)
        {
            const auto* Owner=Parent->GetOwner();
            auto* Form=Load<UStaticMesh>(S.Shape);
            if(!Form || Form->GetMaterial(0)!=Base || !Owner)return false;
            const FBox Bounds=Form->GetBoundingBox();
            const FVector Size=Bounds.GetSize()/6.4;
            const FVector Center=Bounds.GetCenter()/6.4;
            const FVector Intended(Part->SX,Part->SY,Part->SZ);
            // A replacement never changes the registered dimensions. Additional
            // hardware is separately enumerated, with a limited trim allowance.
            if(!Bounds.IsValid || (S.How==Wrap && (!Center.IsNearlyZero(.035) || !Size.Equals(Intended,.070))) ||
                (S.How==Hardware && (Center.GetAbs()+Size*.5-Intended*.5).GetMax()>12.01))
            {
                UE_LOG(LogTemp,Error,TEXT("ArtBounds rejected id=%s center=%s size=%s expected=%s"),S.Part,*Center.ToString(),*Size.ToString(),*Intended.ToString());
                return false;
            }
            View=NewObject<UStaticMeshComponent>(Parent->GetOwner());
            View->SetMobility(Parent->Mobility);
            View->SetupAttachment(Parent);
            View->SetStaticMesh(Form);
            View->SetRelativeLocation(FVector::ZeroVector);
            View->SetRelativeRotation(FRotator::ZeroRotator);
            View->SetCollisionProfileName(TEXT("NoCollision"));
            View->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            View->SetGenerateOverlapEvents(false);
            View->SetCanEverAffectNavigation(false);
            View->SetCastShadow(Parent->CastShadow && S.Shadow);
            if(S.How==Wrap)
            {
                // Suppress only rasterization of the old low-poly skin. Its
                // actor, transform, visibility bit, mesh and body are retained.
                auto* Inner=UMaterialInstanceDynamic::Create(Interior,Parent);
                if(!Inner)return false;
                Parent->SetMaterial(0,Inner);
                Parent->SetRenderInMainPass(false);
                Parent->SetRenderInDepthPass(false);
                ++Swaps;
            }
            else ++Layers;
        }
        else ++Coats;
        auto* Mat=UMaterialInstanceDynamic::Create(Base,View);
        if(!Mat)return false;
        const FLinearColor Tint=FLinearColor::FromSRGBColor(FColor(0xFF000000u|S.RGB))*S.Scale;
        Mat->SetVectorParameterValue(TEXT("Tint"),Tint);
        Mat->SetVectorParameterValue(TEXT("CenterMM"),FLinearColor(Part->X,Part->Y,Part->Z));
        Mat->SetVectorParameterValue(TEXT("FullMM"),FLinearColor(Part->SX,Part->SY,Part->SZ));
        Mat->SetScalarParameterValue(TEXT("Role"),float(S.Role));
        Mat->SetScalarParameterValue(TEXT("Seed"),S.Variation);
        Mat->SetScalarParameterValue(TEXT("Picked"),0.f);
        View->SetMaterial(0,Mat);
        if(S.How!=Coat)View->RegisterComponent();
        const uint64 Unit=Part->Unit<0?0:(uint64(1)<<Part->Unit);
        auto& Entry=All.AddDefaulted_GetRef();
        Entry.Id=Id;Entry.Mask=Unit;Entry.Cast=View->CastShadow;
        for(const auto* Group:{TEXT("Gate."),TEXT("Cup."),TEXT("Phones."),TEXT("Bottle."),TEXT("Mouse."),TEXT("Paper."),TEXT("Tray."),TEXT("Mat.")})
            if(FCString::Strncmp(S.Part,Group,FCString::Strlen(Group))==0){Reflective.Add(Mat);break;}
        Entry.Original=Parent;Entry.View=View;Entry.Material=Mat;Entry.Tint=Tint;
        if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
            UE_LOG(LogTemp,Display,TEXT("ArtSurface id=%s kind=%d mesh=%s paint=%s mask=%llu cast=%d collision=%d"),
                S.Part,int(S.How),*GetNameSafe(View->GetStaticMesh()),S.Finish,Unit,int(View->CastShadow),int(View->GetCollisionEnabled()));
    }
    // The LED diffuser is on the existing upper deck. The two lights are
    // local to this GameMode. Travel reconstructs them from the saved preset.
    for(const auto ID:{TEXT("NL.Udeck"),TEXT("SL.Udeck")})
    {
        auto* Upper=Scene.Lookup(ID);
        if(!Upper)return false;
        auto* Strip=NewObject<URectLightComponent>(Upper->GetOwner());
        Strip->SetMobility(EComponentMobility::Movable);
        const double Dir=Upper->GetComponentLocation().Y<0.?-1.:1.;
        Strip->SetWorldLocation(Upper->GetComponentLocation()+FVector(0.,Dir*31.,-32.)*6.4);
        Strip->SetWorldRotation(FRotator(-90.,90.,0.));
        Strip->SetSourceWidth(1462.f*6.4f);
        Strip->SetSourceHeight(36.f*6.4f);
        Strip->SetAttenuationRadius(1632.f*6.4f);
        Strip->SetIntensityUnits(ELightUnits::Candelas);
        Strip->SetLightColor(FLinearColor(1.f,.804f,.611f));
        Strip->SetIntensity(0.f);
        Strip->SetSpecularScale(.741f);
        Strip->SetVolumetricScatteringIntensity(.134f);
        Strip->SetShadowBias(.15f);
        Strip->SetCastShadows(true);
        Strip->ContactShadowLengthInWS=true;
        Strip->ContactShadowLength=82.f;
        Strip->ContactShadowCastingIntensity=.43f;
        Strip->RegisterComponent();
        if(!Strip->IsRegistered())return false;
        StudyLamps.Add(Strip);
    }
    // The F room ends in the plane of the existing vestibule blocker. The
    // textile sits entirely behind that same plane, never into the playable lane.
    TInlineComponentArray<UBoxComponent*> Boxes(Scene.Sky->GetOwner());
    auto* ScreenAsset=Load<UStaticMesh>(TEXT("SM_EntryCloth"));
    if(Boxes.Num()!=1 || !ScreenAsset || !ScreenAsset->GetMaterial(0) ||
        ScreenAsset->GetMaterial(0)->GetFName()!=FName(TEXT("M_EntryCloth")))return false;
    auto* Limit=Boxes[0];
    const auto Hull=ScreenAsset->GetBoundingBox();
    if(Limit->GetFName()!=FName(TEXT("DoorOutside")) ||
        !(Limit->GetComponentLocation()/6.4).Equals(FVector(-3050.,115.,1090.),.001) ||
        !(Limit->GetScaledBoxExtent()/6.4).Equals(FVector(50.,470.,1110.),.001) ||
        Hull.Max.X>=0. || Hull.Min.X < -50.*6.4)return false;
    auto* Cloth=NewObject<UStaticMeshComponent>(Limit->GetOwner());
    Cloth->SetMobility(Limit->Mobility);
    Cloth->SetupAttachment(Limit);
    Cloth->SetRelativeLocation(FVector(50.,0.,-1090.)*6.4);
    Cloth->SetCollisionProfileName(TEXT("NoCollision"));
    Cloth->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Cloth->SetCanEverAffectNavigation(false);
    Cloth->SetGenerateOverlapEvents(false);
    Cloth->SetStaticMesh(ScreenAsset);
    Cloth->SetCastShadow(false);
    auto* Shade=UMaterialInstanceDynamic::Create(ScreenAsset->GetMaterial(0),Cloth);
    if(!Shade)return false;
    Cloth->SetMaterial(0,Shade);
    Cloth->RegisterComponent();
    EntryArt=Cloth;
    UE_LOG(LogTemp,Display,TEXT("ArtEntry parent=%s maxX=%.6f collision=%d"),*Limit->GetName(),
        -3000.+Hull.Max.X/6.4,int(Cloth->GetCollisionEnabled()));
    for(int32 I=0;I<3;++I)
    {
        auto* Glass=NewObject<UDormGlass>(Limit->GetOwner());
        if(!Glass->Start(Scene,I))
        {
            UE_LOG(LogTemp,Error,TEXT("Reflective finish not available for plane %d"),I);
            return false;
        }
    }
    // A single emitter at the existing active LCD glass. Off until a real
    // input arrives. Shadow and colour follow the reveal, not a camera cue.
    auto* Panel=Scene.Lookup(TEXT("Gate.screen"));
    if(!Panel||Reflective.Num()<15)return false;
    auto* Glow=NewObject<URectLightComponent>(Panel->GetOwner(),TEXT("PaperLight"));
    Glow->SetMobility(EComponentMobility::Movable);
    Glow->SetWorldLocation(Panel->GetComponentLocation()+FVector(2.6,0.,0.)*6.4);
    Glow->SetWorldRotation(FRotator::ZeroRotator);
    Glow->SetSourceWidth(448.f*6.4f);
    Glow->SetSourceHeight(248.f*6.4f);
    Glow->SetIntensityUnits(ELightUnits::Candelas);
    Glow->SetAttenuationRadius(868.f*6.4f);
    Glow->SetShadowBias(.169f);
    Glow->SetCastShadows(true);
    Glow->SetSpecularScale(.941f);
    Glow->SetDiffuseScale(.862f);
    Glow->SetVolumetricScatteringIntensity(.033f);
    Glow->ContactShadowLengthInWS=true;
    Glow->ContactShadowLength=4.96f*6.4f;
    Glow->ContactShadowCastingIntensity=.42f;
    Glow->SetIntensity(0.f);
    Glow->RegisterComponent();
    if(!Glow->IsRegistered())return false;
    SignalLight=Glow;
    const bool Valid=Check(0);
    UE_LOG(LogTemp,Display,TEXT("ArtDress coats=%d skins=%d trims=%d count=%d valid=%d"),Coats,Swaps,Layers,All.Num(),int(Valid));
    return Valid;
}

void FDormStyle::Select(uint64 Highlighted)
{
    const uint64 Changed=Highlighted^Selection;
    if(!Changed)return;
    Selection=Highlighted;
    for(const auto& A:All)if(Changed&A.Mask)
    {
        auto* M=A.Material.Get();
        if(!M)continue;
        const bool Hot=(A.Mask&Selection)!=0;
        M->SetVectorParameterValue(TEXT("Tint"),A.Tint);
        M->SetScalarParameterValue(TEXT("Picked"),Hot?1.f:0.f);
        M->SetScalarParameterValue(TEXT("Bounce"),Soft);
    }
}
bool FDormStyle::Signal(int32 Sky,int32 Stage,float RevealState)
{
    if(CurrentSignal==RevealState && Sky==SignalSky)return false;
    const float Sun=FMath::Clamp(RevealState-1.f,0.f,1.f);
    CurrentSignal=RevealState;SignalSky=Sky;
    const float White[]={525.f,466.f,635.f,438.f,491.f,273.f};
    const float Strength=Stage?White[Sky]*(.184f+.816f*Sun):0.f;
    if(auto* Strip=SignalLight.Get())
    {
        const FLinearColor Blue(.259f,.576f,1.f);
        const FLinearColor Peach(1.f,.485f,.271f);
        Strip->SetLightColor(FMath::Lerp(Blue,Peach,Sun));
        Strip->SetIntensity(Strength);
    }
    for(const auto& Item:Reflective)
        if(auto* Material=Item.Get())Material->SetScalarParameterValue(TEXT("GlowState"),CurrentSignal);
    const int32 Progress=FMath::RoundToInt(Sun*72.f);
    if((Progress%18)==0 && FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
        UE_LOG(LogTemp,Display,TEXT("ArtSignal sky=%d stage=%d fraction=%.6f cd=%.3f linked=%d frame=%llu wall=%.8f"),
            Sky,Stage,Sun,Strength,Reflective.Num(),GFrameCounter,FPlatformTime::Seconds());
    return true;
}
void FDormStyle::SetLight(int32 Sky,int32 Display,float Bounce)
{
    Soft=Bounce;
    if(EntryArt.IsValid())if(auto* M=Cast<UMaterialInstanceDynamic>(EntryArt->GetMaterial(0)))
    {
        M->SetScalarParameterValue(TEXT("Weather"),float(Sky));
        M->SetScalarParameterValue(TEXT("Bounce"),Soft);
    }
    for(int32 I=0;I<StudyLamps.Num();++I)
        if(auto* L=StudyLamps[I].Get())L->SetIntensity(Sky==0?(I?1440.f:1680.f):0.f);
    for(const auto& A:All)if(auto* M=A.Material.Get())
    {
        M->SetScalarParameterValue(TEXT("Weather"),float(Sky));
        M->SetScalarParameterValue(TEXT("GlowState"),Display?CurrentSignal:0.f);
        M->SetScalarParameterValue(TEXT("Bounce"),Soft);
    }
}
void FDormStyle::Toggle(uint64 Mask,uint64 Changed)
{
    for(const auto& A:All)if((Changed&A.Mask) && A.View!=A.Original)
    {
        const bool Present=(Mask&A.Mask)==0;
        if(auto* V=A.View.Get())
        {
            V->SetCastShadow(Present && A.Cast);
            V->SetVisibility(Present);
            V->SetHiddenInGame(!Present);
            UE_LOG(LogTemp,Display,TEXT("ArtToggle id=%s mask=%llu visible=%d cast=%d collision=%d frame=%llu"),
                *A.Id.ToString(),A.Mask,int(V->IsVisible()),int(V->CastShadow),int(V->GetCollisionEnabled()),GFrameCounter);
        }
    }
}
bool FDormStyle::Check(uint64 Removed) const
{
    if(All.Num()!=int32(UE_ARRAY_COUNT(RoomFinish12A::Styles))||StudyLamps.Num()!=2)return false;
    for(const auto& L:StudyLamps)if(!L.IsValid()||!L->IsRegistered())return false;
    if(!EntryArt.IsValid() || !EntryArt->IsRegistered() || EntryArt->IsCollisionEnabled() ||
        !EntryArt->IsVisible() || !EntryArt->GetAttachParent())return false;
    for(const auto& A:All)
    {
        const bool On=!(Removed&A.Mask);
        const auto* V=A.View.Get();
        const auto* C=A.Original.Get();
        if(!V||!C||!A.Material.IsValid()||V->GetMaterial(0)!=A.Material.Get()||!V->IsRegistered()||
            V->IsVisible()!=On||V->CastShadow!=(On&&A.Cast)||V->GetOwner()!=C->GetOwner()||
            (V!=C && (V->IsCollisionEnabled()||V->GetGenerateOverlapEvents()||V->GetAttachParent()!=C||
                !V->GetRelativeTransform().Equals(FTransform::Identity,.00001))))
        {
            UE_LOG(LogTemp,Error,TEXT("ArtDress failed state check %s intended=%d"),*A.Id.ToString(),int(On));
            return false;
        }
    }
    return true;
}
