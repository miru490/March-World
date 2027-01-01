#include "StudyCharacter.h"
#include "AmberContact.h"
#include "HarborAnchor.h"
#include "Engine/Texture2D.h"
#include "Widgets/SWindow.h"
#include "Async/Async.h"
#include "ImageUtils.h"
#include "ImageCore.h"
#include "HAL/PlatformFileManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Components/SkyLightComponent.h"
#include "Engine/TextureCube.h"
#include "InputKeyEventArgs.h"
#include "Engine/World.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "CanvasItem.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/PhysicsVolume.h"
#include "GameFramework/WorldSettings.h"
#include "Kismet/KismetSystemLibrary.h"
#include "UnrealClient.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/OverlapResult.h"
#include "Materials/MaterialInterface.h"



#include "Components/SceneComponent.h"

ASixthAnchor::ASixthAnchor()
{
    auto* Scene=CreateDefaultSubobject<USceneComponent>(TEXT("MarchSocket"));
    Scene->SetMobility(EComponentMobility::Static);
    SetRootComponent(Scene);
    PrimaryActorTick.bCanEverTick=false;
}

namespace HarborView {
 constexpr double U=6.4;
 static FVector Plan(FVector X){return X/U;}
 static FName Id(AActor* A){return A && !A->Tags.IsEmpty()?A->Tags[0]:NAME_None;}
}
using namespace HarborView;

void AStudyCharacter::HarborCamera()
{
    auto& P=Eyes->PostProcessSettings;
    P.bOverride_AutoExposureMethod=true;P.AutoExposureMethod=AEM_Manual;
    P.bOverride_AutoExposureApplyPhysicalCameraExposure=true;P.AutoExposureApplyPhysicalCameraExposure=false;
    P.bOverride_AutoExposureBias=true;P.AutoExposureBias=0;
    P.bOverride_VignetteIntensity=true;P.VignetteIntensity=.155f;
    P.bOverride_ToneCurveAmount=true;P.ToneCurveAmount=0;
    P.bOverride_ExpandGamut=true;P.ExpandGamut=0;
    P.bOverride_BlueCorrection=true;P.BlueCorrection=0;
    P.bOverride_BloomIntensity=true;P.BloomIntensity=.185f;
    P.bOverride_BloomThreshold=true;P.BloomThreshold=.79f;
    P.bOverride_AmbientOcclusionIntensity=true;P.AmbientOcclusionIntensity=0;
    auto* AirInk=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Atelier/M_StudioAir.M_StudioAir"));
    if(!AirInk||AirInk->GetFName()!=TEXT("M_StudioAir"))
    {
        UE_LOG(LogTemp,Error,TEXT("Missing study atmosphere"));
        FPlatformMisc::RequestExit(false);return;
    }
    auto* Wash=UMaterialInstanceDynamic::Create(AirInk,Eyes);
    if(!Wash)
    {
        UE_LOG(LogTemp,Error,TEXT("Study atmosphere instance unavailable"));
        FPlatformMisc::RequestExit(false);return;
    }
    P.WeightedBlendables.Array.Add(FWeightedBlendable(1.f,Wash));
}
void AStudyCharacter::PrepareHarbor()
{
    const bool Trace=FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"));
    int Count=0,Collide=0,Triangles=0,EmptyAnchors=0;
    for(TActorIterator<AStaticMeshActor> It(GetWorld());It;++It)
    {
        if(It->Tags.Num()!=3)continue;
        auto* C=It->GetStaticMeshComponent();
        if(!C||!C->GetStaticMesh())continue;
        FName Tag=It->Tags[2];
        Count++;
        Triangles+=C->GetStaticMesh()->GetNumTriangles(0);
        if(Trace)UE_LOG(LogTemp,Display,TEXT("SixMesh key=%s lod0=%d vertices=%d"),*It->Tags[1].ToString(),C->GetStaticMesh()->GetNumTriangles(0),C->GetStaticMesh()->GetNumVertices(0));
        Collide+=C->IsCollisionEnabled()?1:0;
        if(Trace)UE_LOG(LogTemp,Display,TEXT("SixBatch role=%s mesh=%s mat=%s pos=%s block=%d"),*It->Tags[0].ToString(),*It->Tags[1].ToString(),*Tag.ToString(),*Plan(C->GetComponentLocation()).ToString(),int(C->IsCollisionEnabled()));
        if(Tag==TEXT("Glazing"))continue;
        if(!Surfaces.Contains(Tag))
        {
            auto* Parent=C->GetMaterial(0);
            check(Parent);
            const TCHAR* Name=nullptr;
            const TCHAR* Prior=nullptr;
            if(Tag==TEXT("White")||Tag==TEXT("Inner")||Tag==TEXT("Outer"))
            {
                Name=TEXT("M_FolioWhite");Prior=TEXT("M_White");
            }
            else if(Tag==TEXT("Mat")){Name=TEXT("M_FolioPad");Prior=TEXT("M_mat");}
            else if(Tag==TEXT("SixthHouse")){Name=TEXT("M_FolioDrawing");Prior=TEXT("M_SixthHouse");}
            else if(Tag==TEXT("memory")){Name=TEXT("M_FolioPortrait");Prior=TEXT("M_memory");}
            else if(Tag==TEXT("golden")){Name=TEXT("M_FolioSky");Prior=TEXT("M_golden");}
            if(Name)
            {
                // All original sections, transforms, vertex UVs and collision
                // stay with the cooked actor. Limit the change to material zero.
                auto* Stage=LoadObject<UMaterialInterface>(nullptr,*FString::Printf(TEXT("/Game/Atelier/%s.%s"),Name,Name));
                if(!Stage||Stage->GetFName()!=FName(Name)||Parent->GetFName()!=FName(Prior))
                {
                    UE_LOG(LogTemp,Error,TEXT("Wrong study finish or unexpected source at %s"),*Tag.ToString());
                    bGalleryOK=false;
                    FPlatformMisc::RequestExit(false);
                    return;
                }
                UE_LOG(LogTemp,Display,TEXT("ArtStudy slot=%s old=%s material=%s"),*Tag.ToString(),*Parent->GetName(),Name);
                Parent=Stage;
            }
            Surfaces.Add(Tag,UMaterialInstanceDynamic::Create(Parent,this));
        }
        C->SetMaterial(0,Surfaces.FindChecked(Tag));
    }
    BatchCount=Count;
    OuterReflection=Reflection(true);
    InnerReflection=Reflection(false);
    for (TActorIterator<ASixthAnchor> It(GetWorld());It;++It)
    {
        if(Id(*It)==TEXT("March.Socket")&&!It->GetRootComponent()->IsCollisionEnabled())++EmptyAnchors;
        UE_LOG(LogTemp,Display,TEXT("SixAnchor name=%s mm=%s yaw=%.7f collision=%d"),*Id(*It).ToString(),*Plan(It->GetActorLocation()).ToString(),It->GetActorRotation().Yaw,int(It->GetRootComponent()->IsCollisionEnabled()));
    }
    for(auto* Name:{TEXT("r.ScreenPercentage"),TEXT("r.TemporalAA.Upsampling"),TEXT("r.AllowGlobalClipPlane"),TEXT("r.AntiAliasingMethod"),TEXT("t.MaxFPS"),TEXT("r.BloomQuality"),TEXT("r.DynamicGlobalIlluminationMethod")})
        if(auto* CV=IConsoleManager::Get().FindConsoleVariable(Name))UE_LOG(LogTemp,Display,TEXT("SixSetting %s=%.3f"),Name,CV->GetFloat());
    bGalleryOK=Count==64 && Collide==47 && Triangles==1138126 && EmptyAnchors==1 && OuterReflection && InnerReflection;
    UE_LOG(LogTemp,Display,TEXT("HarborScene map=SixthRoom valid=%d meshes=%d collision=%d triangles=%d socket=%d pid=%u"),int(bGalleryOK),Count,Collide,Triangles,EmptyAnchors,FPlatformProcess::GetCurrentProcessId());
    HarborLight(TEXT("Arrival"));
    for (const TCHAR* Key:{TEXT("SixthHouse"),TEXT("mat"),TEXT("memory"),TEXT("golden"),TEXT("night"),TEXT("Grain"),TEXT("Radiance"),TEXT("Evenfall"),TEXT("Filmic")})
    {
        const FString P=FString::Printf(TEXT("/Game/Harbor/T_%s.T_%s"),Key,Key);
        auto* T=LoadObject<UTexture2D>(nullptr,*P);
        if(!T){UE_LOG(LogTemp,Error,TEXT("SixMissing %s"),Key);continue;}
        UE_LOG(LogTemp,Display,TEXT("SixTexture name=%s w=%d h=%d mips=%d format=%d fixed=%d"),Key,T->GetSizeX(),T->GetSizeY(),T->GetNumMips(),int(T->GetPixelFormat()),int(T->NeverStream));
    }
}
void AStudyCharacter::HarborLight(const TCHAR* Why)
{
    const double At=FPlatformTime::Seconds();
    WaterDirty=true;
    // Camera pass follows the room setting on preview, cancel, cold
    // restoration and arrival. Both water cameras keep their own state.
    for(auto& Layer:Eyes->PostProcessSettings.WeightedBlendables.Array)
    {
        auto* Ink=Cast<UMaterialInstanceDynamic>(Layer.Object);
        if(!Ink || !Ink->GetMaterial() || Ink->GetMaterial()->GetFName()!=FName(TEXT("M_StudioAir")))continue;
        Ink->SetScalarParameterValue(TEXT("Dusk"),Night?1.f:0.f);
        UE_LOG(LogTemp,Display,TEXT("ArtStudyAir dusk=%d role=eye only=1 frame=%llu"),int(Night),GFrameCounter);
    }
    if(BatchCount)
        for(TActorIterator<AActor> It(GetWorld());It;++It)
            if(auto* Contact=It->FindComponentByClass<UAmberContact>())Contact->Refresh(true);
    for(auto& It:Surfaces)
    {
        It.Value->SetScalarParameterValue(TEXT("Dusk"),Night?1.f:0.f);
        It.Value->SetScalarParameterValue(TEXT("Revision"),1.f);
    }
    int32 SlotOn=0,Revised=0;
    for(auto& It:Surfaces)
    {
        SlotOn+=It.Value->K2_GetScalarParameterValue(TEXT("Dusk"))>.5f;
        Revised+=It.Value->K2_GetScalarParameterValue(TEXT("Revision"))>.5f;
    }
    UE_LOG(LogTemp,Display,TEXT("SixValues nightSlots=%d reverseSlots=%d totalSlots=%d wet=%d tick=%llu"),SlotOn,Revised,Surfaces.Num(),int(OuterReflection!=nullptr)+int(InnerReflection!=nullptr),uint64(GFrameCounter));
    UE_LOG(LogTemp,Display,TEXT("SixLight reason=%s value=%d revision=%d batches=%d mid=%d update=%.5f wall=%.7f tick=%llu"),Why,int(Night),1,BatchCount,Surfaces.Num(),(FPlatformTime::Seconds()-At)*1000,At,uint64(GFrameCounter));
}
USceneCaptureComponent2D* AStudyCharacter::Reflection(bool Outer)
{
    const FName Tag=Outer?TEXT("Outer"):TEXT("Inner");
    auto* M=Surfaces.FindRef(Tag).Get();
    if(!M)return nullptr;
    auto* Target=NewObject<UTextureRenderTarget2D>(this);
    Target->ClearColor=FLinearColor(.014f,.017f,.033f);
    Target->InitCustomFormat(Outer?1536:1024,Outer?864:576,PF_FloatRGBA,true);
    Target->UpdateResourceImmediate(true);
    M->SetTextureParameterValue(TEXT("WaterTarget"),Target);
    auto* C=NewObject<USceneCaptureComponent2D>(this);
    C->bCaptureEveryFrame=false;
    C->bCaptureOnMovement=false;
    C->bAlwaysPersistRenderingState=false;
    C->TextureTarget=Target;
    C->CaptureSource=SCS_SceneColorHDRNoAlpha;
    C->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    C->bEnableClipPlane=true;
    C->ClipPlaneBase=FVector(0,0,(Outer?720.:774.73)*U);
    C->ClipPlaneNormal=FVector::UpVector;
    C->bOverride_CustomNearClippingPlane=true;
    C->CustomNearClippingPlane=.17f*float(U);
    C->ShowFlags.SetMotionBlur(false);
    C->ShowFlags.SetDynamicShadows(false);
    C->ShowFlags.SetTemporalAA(false);
    C->ShowFlags.SetAntiAliasing(false);
    C->ShowFlags.SetFog(false);
    int Visible=0;
    for(TActorIterator<AStaticMeshActor> It(GetWorld());It;++It)
    {
        if(It->Tags.Num()!=3||It->Tags[2]==Tag)continue;
        FName Group=It->Tags[0];
        bool Reflected=Outer?(Group==TEXT("Horizon")||Group==TEXT("TideTown")||Group==TEXT("Sky")):
          (Group==TEXT("Harbour")||Group==TEXT("Room")||Group==TEXT("EastBay")||Group==TEXT("Sky")||Group==TEXT("Lamp")||Group==TEXT("Hood"));
        if(Reflected){C->ShowOnlyComponent(It->GetStaticMeshComponent());Visible++;}
    }
    C->RegisterComponent();
    UE_LOG(LogTemp,Display,TEXT("SixWater layer=%s w=%d h=%d visible=%d clip=%.4f"),*Tag.ToString(),Target->SizeX,Target->SizeY,Visible,C->ClipPlaneBase.Z/U);
    return C;
}
void AStudyCharacter::UpdateWater(const FMinimalViewInfo& POV)
{
    LastReflection=GFrameCounter;
    if(!WaterDirty&&MirrorFov==POV.FOV&&MirrorEye.Equals(POV.Location,.001)&&MirrorAngle.Equals(POV.Rotation,.0005))return;
    WaterDirty=false;
    MirrorEye=POV.Location;MirrorAngle=POV.Rotation;MirrorFov=POV.FOV;
    FVector P=Plan(POV.Location),F=POV.Rotation.Vector();
    for(bool Outer:{true,false})
    {
        auto* C=Outer?OuterReflection.Get():InnerReflection.Get();
        const double Plane=C->ClipPlaneBase.Z;
        if(POV.Location.Z<Plane-.12)continue;
        FVector Delta=(Outer?FVector(5050,-350,1740):FVector(530,1670,775))-P;
        const double Radius=Outer?1650:225;
        // Conservative cone, including the diagonal of the frustum.
        if(Delta.Length()>Radius && FVector::DotProduct(F,Delta.GetSafeNormal())<FMath::Cos(FMath::DegreesToRadians(POV.FOV*.66+5.)+FMath::Asin(Radius/Delta.Length())))continue;
        C->FOVAngle=POV.FOV;
        C->SetWorldLocationAndRotation(FVector(POV.Location.X,POV.Location.Y,2*Plane-POV.Location.Z),FRotator(-POV.Rotation.Pitch,POV.Rotation.Yaw,0));
        C->CaptureSceneDeferred();
    }
}

void AStudyCharacter::EndHarbor()
{
    for(auto* C:{OuterReflection.Get(),InnerReflection.Get()})
        if(C){C->TextureTarget=nullptr;C->DestroyComponent();}
    Surfaces.Reset();OuterReflection=nullptr;InnerReflection=nullptr;
    UE_LOG(LogTemp,Display,TEXT("HarborScene unloaded captures=0"));
}
