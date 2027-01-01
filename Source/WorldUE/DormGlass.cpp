#include "DormGlass.h"
#include "DormScene.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"

namespace DormGlass12A
{
    constexpr double U=6.4;
    struct FPane
    {
        const TCHAR* Id;
        FVector Face,Size;
        double Distance;
        int32 W,H;
    };
    const FPane Specs[]={
        {TEXT("Gate.screen"),FVector(1.,0.,0.),FVector(2.,464.,261.),1670.,768,432},
        {TEXT("Laundry.glass"),FVector(-1.,0.,0.),FVector(6.,256.,256.),1880.,384,384},
        {TEXT("Mirror.plate"),FVector(0.,1.,0.),FVector(391.,8.,578.),3370.,624,928}
    };
}
UDormGlass::UDormGlass()
{
    PrimaryComponentTick.bCanEverTick=true;
    PrimaryComponentTick.bStartWithTickEnabled=true;
    PrimaryComponentTick.TickGroup=TG_PostUpdateWork;
    PrimaryComponentTick.bTickEvenWhenPaused=true;
}
bool UDormGlass::Start(FDormScene& Scene,int32 Plane)
{
    using namespace DormGlass12A;
    if(Plane<0||Plane>=int32(UE_ARRAY_COUNT(Specs)))return false;
    Code=Plane;
    const auto& S=Specs[Code];
    Host=Scene.Lookup(S.Id);
    if(Host && Code==1)
    {
        // The washer's original shell carries collision while its curved
        // visual child carries the glass surface.
        for(USceneComponent* Child:Host->GetAttachChildren())
        {
            auto* Mesh=Cast<UStaticMeshComponent>(Child);
            if(Mesh && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetFName()==FName(TEXT("SM_Laundry_glass")))
            {
                Host=Mesh;
                break;
            }
        }
    }
    if(!Host || !Host->GetStaticMesh() ||
       !(Host->GetStaticMesh()->GetBoundingBox().GetSize()/U).Equals(S.Size,.007))return false;
    Finish=Cast<UMaterialInstanceDynamic>(Host->GetMaterial(0));
    if(!Finish || !Finish->K2_GetTextureParameterValue(TEXT("RoomReflection")))return false;
    Trace=FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"));
    Normal=S.Face;
    Across=FVector::CrossProduct(FVector::UpVector,Normal);
    Center=Host->GetComponentLocation()+Normal*(S.Size.Dot(Normal.GetAbs())*.5*U);
    HalfWidth=S.Size.Dot(Across.GetAbs())*.5*U;
    HalfHeight=S.Size.Z*.5*U;
    End=S.Distance*U;
    Buffer=NewObject<UTextureRenderTarget2D>(this);
    Buffer->ClearColor=FLinearColor::Black;
    Buffer->AddressX=TA_Clamp;Buffer->AddressY=TA_Clamp;
    Buffer->Filter=TF_Bilinear;
    Buffer->InitCustomFormat(S.W,S.H,PF_FloatRGBA,true);
    Buffer->UpdateResourceImmediate(true);
    Camera=NewObject<USceneCaptureComponent2D>(GetOwner());
    Camera->bCaptureEveryFrame=false;
    Camera->bCaptureOnMovement=false;
    Camera->bAlwaysPersistRenderingState=false;
    Camera->TextureTarget=Buffer;
    Camera->CaptureSource=SCS_SceneColorHDRNoAlpha;
    Camera->bEnableClipPlane=true;
    Camera->ClipPlaneBase=Center+Normal*.025;
    Camera->ClipPlaneNormal=Normal;
    Camera->bOverride_CustomNearClippingPlane=true;
    Camera->CustomNearClippingPlane=.33f;
    Camera->bUseCustomProjectionMatrix=true;
    Camera->ShowFlags.SetMotionBlur(false);
    Camera->ShowFlags.SetDynamicShadows(false);
    Camera->ShowFlags.SetTemporalAA(false);
    Camera->ShowFlags.SetAntiAliasing(false);
    Camera->ShowFlags.SetFog(false);
    Camera->ShowFlags.SetVolumetricFog(false);
    Camera->ShowFlags.SetScreenSpaceReflections(false);
    for(const auto& Other:Specs)
    {
        auto* Face=Scene.Lookup(Other.Id);
        if(!Face)return false;
        Camera->HideComponent(Face);
        for(USceneComponent* Child:Face->GetAttachChildren())if(auto* Surface=Cast<UPrimitiveComponent>(Child))Camera->HideComponent(Surface);
    }
    Camera->RegisterComponent();
    if(!Camera->IsRegistered())return false;
    Finish->SetTextureParameterValue(TEXT("RoomReflection"),Buffer);
    Finish->SetScalarParameterValue(TEXT("ReflectionMix"),0.f);
    RegisterComponent();
    UE_LOG(LogTemp,Display,TEXT("ArtGlass bind=%d id=%s target=%dx%d centre=%s mix=0 visible=0"),
        Code,S.Id,S.W,S.H,*(Center/U).ToString());
    return IsRegistered();
}
void UDormGlass::TickComponent(float DeltaTime,ELevelTick TickType,FActorComponentTickFunction* Function)
{
    Super::TickComponent(DeltaTime,TickType,Function);
    const auto* PC=GetWorld()->GetFirstPlayerController();
    if(!PC || !PC->PlayerCameraManager || !IsValid(Camera) || !IsValid(Finish))return;
    const auto& Info=PC->PlayerCameraManager->GetCameraCacheView();
    const FVector Eye=Info.Location;
    const FVector Delta=Eye-Center;
    const double Depth=Delta.Dot(Normal);
    const double Range=Delta.Size();
    const double Extent=FMath::Sqrt(HalfWidth*HalfWidth+HalfHeight*HalfHeight);
    bool InView=Range<End && Depth>.51 && Host->IsVisible();
    if(InView && Range>Extent)
    {
        const double Angle=FMath::Min(3.14,FMath::DegreesToRadians(double(Info.FOV)*.68+6.)+FMath::Asin(Extent/Range));
        InView=(-Delta/Range).Dot(Info.Rotation.Vector())>FMath::Cos(Angle);
    }
    if(InView && Code==2)
    {
        // Seen through the washroom entrance at eye level. Project both
        // lateral mirror edges onto the plane at the near edge of the real
        // door surround. Reject only when the *whole* image is hidden. A
        // 40 mm guard on either jamb keeps the feature awake near the edge.
        const double DepthMM=Depth/6.4;
        const double Xmm=Eye.X/6.4;
        const double Ymm=Eye.Y/6.4;
        if(Ymm> -650. && Eye.Z/6.4<2635.)
        {
            const double AcrossOpening=806./DepthMM;
            const double AimX=1603.+(Xmm-1603.)*AcrossOpening;
            const double Reach=(1.-AcrossOpening)*(HalfWidth/6.4)+40.;
            InView=AimX+Reach>=1370. && AimX-Reach<=2140.;
        }
        else if(Xmm<1250. && Ymm< -660. && Eye.Z/6.4<2635.)InView=false;
    }
    if(InView && Code==0)InView=Finish->K2_GetScalarParameterValue(TEXT("Unfold"))<.995f;
    if(Visible!=InView && Trace)
        UE_LOG(LogTemp,Display,TEXT("ArtGlass active=%d visible=%d frame=%llu mm=%.3f"),Code,int(InView),GFrameCounter,Range/6.4);
    const bool Wake=InView&&!Visible;
    Visible=InView;
    if(!Visible)
    {
        if(LastMix>0.f)Finish->SetScalarParameterValue(TEXT("ReflectionMix"),0.f);
        LastMix=0.f;
        return;
    }
    const double Now=FPlatformTime::Seconds();
    if(!Wake && Now<Next)return;
    if(!Wake && LastEye.Equals(Eye,.003) && Now-LastUpdate<.093)return;
    const auto* Scale=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
    const bool Reduced=Scale && Scale->GetInt()<95;
    const double Coverage=Extent/Range;
    Next=Now+(Reduced?1./30.:Coverage<.131?1./40.:1./130.);
    LastEye=Eye;LastUpdate=Now;

    // Reflect only the eye. The four frustum boundaries run from that eye
    // through the four physical corners; rotation alone does not alter the
    // image on the pane. This stays registered at any player aspect ratio.
    const FVector VirtualEye=Eye-2.*Depth*Normal;
    Camera->SetWorldLocationAndRotation(VirtualEye,Normal.Rotation());
    const double DX=Delta.Dot(Across),DY=Delta.Z;
    FMatrix M=FMatrix::Identity;
    M.M[0][0]=Depth/HalfWidth;
    M.M[1][1]=Depth/HalfHeight;
    M.M[2][0]=DX/HalfWidth;
    M.M[2][1]=DY/HalfHeight;
    M.M[2][2]=0.;
    M.M[2][3]=1.;
    M.M[3][2]=Depth+.016;
    M.M[3][3]=0.;
    Camera->CustomProjectionMatrix=M;
    const double W=FMath::Abs(DX)+HalfWidth,H=FMath::Abs(DY)+HalfHeight;
    Camera->FOVAngle=float(FMath::Clamp(2.*FMath::RadiansToDegrees(FMath::Atan2(FMath::Sqrt(W*W+H*H),Depth)),5.,175.));
    Camera->CaptureSceneDeferred();
    ++Requests;
    const float Amount=float((1.-FMath::SmoothStep(.73,1.,Range/End))*FMath::SmoothStep(.012,.176,Depth/Range));
    if(Amount!=LastMix)
    {
        Finish->SetScalarParameterValue(TEXT("ReflectionMix"),Amount);LastMix=Amount;
    }
}
void UDormGlass::EndPlay(const EEndPlayReason::Type Why)
{
    if(IsValid(Finish))Finish->SetScalarParameterValue(TEXT("ReflectionMix"),0.f);
    if(IsValid(Camera))
    {
        Camera->TextureTarget=nullptr;Camera->DestroyComponent();
    }
    Camera=nullptr;Buffer=nullptr;Finish=nullptr;Host=nullptr;
    UE_LOG(LogTemp,Display,TEXT("ArtGlass released=%d draws=%d"),Code,Requests);
    Super::EndPlay(Why);
}
