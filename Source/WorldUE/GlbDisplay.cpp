#include "GlbDisplay.h"
#include "GlbModel.h"
#include "RoomStudio.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "StudyUnits.h"
#include "Async/Async.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "HAL/ThreadHeartBeat.h"
#include "IImageWrapperModule.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TextureResource.h"
#include "Widgets/SWindow.h"
#include "GenericPlatform/GenericWindow.h"
#include "GenericPlatform/GenericPlatformFile.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <commdlg.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace GlbDisplay
{
constexpr double MM=StudyUnits::UUPerCm/10.;
constexpr double MinSpan=.1,MaxSpan=12000.;
constexpr int64 MaxResident=1024ll*1024*1024;

static FString Select(AStudyCharacter& P,const FString& Folder,bool& Failed)
{
    Failed=true;
#if PLATFORM_WINDOWS
    UGameViewportClient* View=P.GetWorld()->GetGameViewport();
    const auto Window=View?View->GetWindow():nullptr;
    if(!Window||!Window->GetNativeWindow())return {};
    HWND Owner=static_cast<HWND>(Window->GetNativeWindow()->GetOSWindowHandle());
    if(!Owner)return {};
    TArray<WCHAR> Buffer;
    Buffer.SetNumZeroed(32768);
    OPENFILENAMEW Request{};
    Request.lStructSize=sizeof(Request);
    Request.hwndOwner=Owner;
    Request.lpstrFilter=L"glTF 2.0 (*.glb)\0*.glb\0\0";
    Request.lpstrFile=Buffer.GetData();
    Request.nMaxFile=Buffer.Num();
    Request.lpstrDefExt=L"glb";
    Request.lpstrInitialDir=Folder.IsEmpty()?nullptr:*Folder;
    Request.lpstrTitle=L"导入 GLB 模型";
    Request.Flags=OFN_EXPLORER|OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_HIDEREADONLY;
    FSlowHeartBeatScope Wait;
    const bool OK=::GetOpenFileNameW(&Request)!=0;
    Failed=!OK&&::CommDlgExtendedError()!=0;
    if(OK)return FString(Buffer.GetData());
#endif
    return {};
}

static TextureAddress Wrap(int32 Mode)
{
    return Mode==33071?TA_Clamp:Mode==33648?TA_Mirror:TA_Wrap;
}

static UTexture2D* Texture(MarchGlb::FImageData& Image)
{
    UTexture2D* Tex=UTexture2D::CreateTransient(Image.Width,Image.Height,PF_B8G8R8A8,NAME_None,Image.Mips[0]);
    if(!Tex)return nullptr;
    Tex->SRGB=Image.Color;
    Tex->AddressX=Wrap(Image.WrapS);Tex->AddressY=Wrap(Image.WrapT);
    Tex->Filter=Image.Nearest?TF_Nearest:TF_Trilinear;
    Tex->NeverStream=true;
    auto& Mips=Tex->GetPlatformData()->Mips;
    for(int32 Level=1;Level<Image.Mips.Num();++Level)
    {
        FTexture2DMipMap* Mip=new FTexture2DMipMap();
        Mips.Add(Mip);
        Mip->SizeX=FMath::Max(1,Image.Width>>Level);
        Mip->SizeY=FMath::Max(1,Image.Height>>Level);
        Mip->SizeZ=1;
        const auto& Data=Image.Mips[Level];
        Mip->BulkData.Lock(LOCK_READ_WRITE);
        FMemory::Memcpy(Mip->BulkData.Realloc(Data.Num()),Data.GetData(),Data.Num());
        Mip->BulkData.Unlock();
    }
    Tex->UpdateResource();
    Image.Mips.Empty();
    return Tex;
}

static UMaterialInstanceDynamic* Finish(UProceduralMeshComponent* Shape,const MarchGlb::FSurface& M,
                                        const TArray<UTexture2D*>& Images,bool Harbor)
{
    const FString Name=FString::Printf(TEXT("M_GLTF_%d_%d"),M.Mode,int32(M.TwoSided));
    auto* Master=LoadObject<UMaterialInterface>(nullptr,*(TEXT("/Game/ImportedArt/")+Name+TEXT(".")+Name));
    if(!Master)return nullptr;
    auto* Mat=UMaterialInstanceDynamic::Create(Master,Shape);
    if(!Mat)return nullptr;
    Mat->SetVectorParameterValue(TEXT("Tint"),M.Tint);
    Mat->SetVectorParameterValue(TEXT("Surface"),M.Properties);
    Mat->SetVectorParameterValue(TEXT("Glow"),M.Glow);
    auto Settings=M.Options;
    if(Harbor)Settings.B=.29f;
    Mat->SetVectorParameterValue(TEXT("Options"),Settings);
    const TCHAR* Labels[]={TEXT("Pigment"),TEXT("MetalRough"),TEXT("Relief"),TEXT("Occlude"),TEXT("Radiance")};
    for(int32 I=0;I<5;++I)
    {
        const auto& Map=M.Maps[I];
        if(Map.Image<0)continue;
        const FString Id=Labels[I];
        Mat->SetTextureParameterValue(FName(*Id),Images[Map.Image]);
        Mat->SetVectorParameterValue(FName(*(Id+TEXT("ST"))),Map.ST);
        Mat->SetVectorParameterValue(FName(*(Id+TEXT("CS"))),Map.CS);
    }
    return Mat;
}
}

struct FGlbDisplay::FJob
{
    MarchGlb::FStop Stop=MakeShared<TAtomic<bool>,ESPMode::ThreadSafe>(false);
    TFuture<TSharedPtr<MarchGlb::FModel>> Future;
};

FGlbDisplay::~FGlbDisplay(){Stop();}

void FGlbDisplay::FItem::Remove()
{
    if(auto* C=Shape.Get())
    {
        AActor* Owner=C->GetOwner();
        if(IsValid(Owner))Owner->Destroy();
    }
    Shape.Reset();
    Shadow.Reset();
}

void FGlbDisplay::FItem::Floor()
{
    Offset=0;
    auto* C=Shape.Get();
    if(!C||(!Rotation.Pitch&&!Rotation.Roll))return;
    // Keep the actual lowest vertex on the surface after tipping a model.
    const FVector Z=Rotation.Quaternion().UnrotateVector(FVector::UpVector);
    const FVector Pivot(0,0,SizeMM.Z*.5);
    double Bottom=TNumericLimits<double>::Max();
    for(int32 I=0;I<C->GetNumSections();++I)
        if(auto* S=C->GetProcMeshSection(I))
            for(const auto& V:S->ProcVertexBuffer)Bottom=FMath::Min(Bottom,(V.Position-Pivot)|Z);
    Offset=-Bottom;
}

void FGlbDisplay::FItem::Apply() const
{
    if(auto* ShapePtr=Shape.Get())
    {
        const double S=GlbDisplay::MM*Span/SizeMM.GetMax();
        const FVector Pivot(0,0,SizeMM.Z*.5);
        const FQuat Q=Rotation.Quaternion();
        const double Height=(!Rotation.Pitch&&!Rotation.Roll)?Pivot.Z:Offset;
        const FVector Origin=Point+FVector::UpVector*(Height*S+Lift*GlbDisplay::MM)-Q.RotateVector(Pivot)*S;
        ShapePtr->SetWorldTransform(FTransform(Q,Origin,FVector(S)),false,nullptr,ETeleportType::TeleportPhysics);
        if(auto* Mark=Shadow.Get())
        {
            // The illustrated room has no baked contact shadows. Only shade a
            // continuous patch of tabletop or floor. Never bridge its edge.
            const double RadiusX=FMath::Max(SizeMM.X,.22*SizeMM.Y)*S*.63;
            const double RadiusY=FMath::Max(SizeMM.Y,.22*SizeMM.X)*S*.63;
            const auto Yaw=FRotator(0,Rotation.Yaw,0).Quaternion();
            const FVector Z=FVector::UpVector;
            const FVector DX=Yaw.GetAxisX()*RadiusX*.75,DY=Yaw.GetAxisY()*RadiusY*.75;
            bool Flat=FMath::Abs(Lift)<.01;
            const double Gap=FMath::Clamp(Span*.00045,.025,.75)*GlbDisplay::MM;
            for(const FVector& At:{Point,Point+DX,Point-DX,Point+DY,Point-DY})
            {
                if(!Flat)break;
                FHitResult Hit;
                Flat=ShapePtr->GetWorld()->LineTraceSingleByChannel(Hit,At+Z*Gap*3.,At-Z*Gap*3.,ECC_Visibility)
                    &&Hit.ImpactNormal.Z>.999&&FMath::Abs(Hit.ImpactPoint.Z-Point.Z)<Gap;
            }
            Mark->SetVisibility(Flat);
            if(Flat)Mark->SetWorldTransform(FTransform(Yaw,Point+Gap*Z,FVector(RadiusX*.02,RadiusY*.02,1.)));
        }
    }
}

void FGlbDisplay::Stop()
{
    Flush();
    if(Task)
    {
        Task->Stop->Store(true);
        if(Task->Future.IsValid())Task->Future.Wait();
        Task.Reset();
    }
    Pick=false;
    RestoreOriginal();
    Draft=FItem();
    Editing=INDEX_NONE;
    for(auto& Item:Placed)Item.Remove();
    Placed.Empty();Resident=0;
    if(WindowLight.IsValid())WindowLight->DestroyComponent();
    WindowLight.Reset();
    Typing=ConfirmDelete=Started=Relinking=Restoring=false;
    Layout=FRoomVault();
    RestoreIndex=0;
    SwitchTo=-1;
    ErrorUntil=0;
    FilePath.Reset();Fault.Reset();
}

void FGlbDisplay::Open(bool Edit)
{
    if(!Started)StartLayout();
    if(Busy()||!UI.InWorld||UI.Transition||UI.B.IsLoose()||UI.B.bNumber||UI.B.bMoving)return;
    ErrorUntil=0;
    if(UI.Page==Room::Page::Bag)UI.Open(Room::Page::Play);
    UI.BareHands();
    UI.ClearInputs();
    if(Edit)
    {
        if(Placed.IsEmpty()){Problem(TEXT("还没有摆件，先从背包导入 GLB"));return;}
        const int32 Absent=Placed.IndexOfByPredicate([](const FItem& V){return !V.Shape.IsValid();});
        Activate(Absent>=0?Absent:Placed.Num()-1);return;
    }
    if(Placed.Num()>=48||Resident>=GlbDisplay::MaxResident)
    {
        Problem(TEXT("展示空间已满，请先移除部分摆件"));return;
    }
    // Defer the native modal until the input callback has returned.
    if(LastDir.IsEmpty())
    {
        FString Samples=FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/TEXT("Samples"));
        if(IPlatformFile::GetPlatformPhysical().DirectoryExists(*Samples))
        {
            LastDir=Samples;
            FPaths::MakePlatformFilename(LastDir);
        }
    }
    Pick=true;
}

void FGlbDisplay::StartLoad()
{
    bool Failed=false;
    auto* PC=UI.Controller();
    if(!PC){Pick=false;return;}
    PC->bShowMouseCursor=true;
    PC->SetInputMode(FInputModeGameAndUI().SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock));
    auto File=GlbDisplay::Select(UI.P,LastDir,Failed);
    Pick=false;
    UI.Physical.Reset();
    UI.ClearInputs();
    UI.Studio->Changed();
    IgnoreClick=FPlatformTime::Seconds()+.24;
    if(File.IsEmpty())
    {
        Relinking=false;
        if(Failed)Problem(TEXT("无法打开文件选择窗口"));
        UE_LOG(LogTemp,Display,TEXT("GlbEvent action=dialog status=%s"),Failed?TEXT("error"):TEXT("cancel"));
        return;
    }
    FPaths::NormalizeFilename(File);
    if(File.Len()<7||File.Len()>32000||!FChar::IsAlpha(File[0])||File[1]!=':'||File[2]!='/')
    {
        Relinking=false;
        Problem(TEXT("请选择本机磁盘上的 GLB 文件"));
        return;
    }
    LastDir=FPaths::GetPath(File);
    FPaths::MakePlatformFilename(LastDir);
    BeginFile(File);
    UE_LOG(LogTemp,Display,TEXT("GlbEvent action=dialog status=opened"));
}

void FGlbDisplay::BeginFile(const FString& File)
{
    FilePath=File;
    SourceName=FPaths::GetBaseFilename(File);
    Task=MakeShared<FJob>();
    auto* Codec=&FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
    Task->Future=Async(EAsyncExecution::ThreadPool,[File,Stop=Task->Stop,Codec,Budget=GlbDisplay::MaxResident-Resident]()
    {
        return MarchGlb::Decode(File,Stop,*Codec,Budget);
    });
}

bool FGlbDisplay::Spawn(MarchGlb::FModel& Model)
{
    auto* World=UI.P.GetWorld();
    FActorSpawnParameters Params;
    Params.ObjectFlags|=RF_Transient;
    Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Actor=World->SpawnActor<AActor>(Params);
    if(!Actor)return false;
    auto* C=NewObject<UProceduralMeshComponent>(Actor,NAME_None,RF_Transient);
    auto Abort=[&](){Actor->Destroy();return false;};
    if(!C||!Actor->SetRootComponent(C))return Abort();
    Actor->SetActorEnableCollision(false);
    C->SetCollisionProfileName(TEXT("NoCollision"));
    C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    C->SetCollisionResponseToAllChannels(ECR_Ignore);
    C->SetGenerateOverlapEvents(false);
    C->SetCanEverAffectNavigation(false);
    C->SetLightingChannels(!UI.P.bHarbor,!UI.P.bHarbor,UI.P.bHarbor);
    C->SetMobility(EComponentMobility::Movable);
    C->SetVisibility(false);
    C->SetCastShadow(true);
    C->ComponentTags.Add(TEXT("GLBDisplay"));
    C->ComponentTags.Add(TEXT("Material.Wood"));
    TArray<UTexture2D*> Images;
    for(auto& Tex:Model.Images)
    {
        UTexture2D* Generated=GlbDisplay::Texture(Tex);
        if(!Generated)return Abort();
        Images.Add(Generated);
    }
    TArray<UMaterialInstanceDynamic*> Paints;
    for(const auto& Surface:Model.Surfaces)
    {
        auto* Mat=GlbDisplay::Finish(C,Surface,Images,UI.P.bHarbor);
        if(!Mat)return Abort();
        Paints.Add(Mat);
    }
    for(int32 I=0;I<Model.Parts.Num();++I)
    {
        auto& Part=Model.Parts[I];
        C->SetMaterial(I,Paints[Part.Surface]);
        C->SetProcMeshSection(I,Part.Section);
        Part.Section.Reset();
    }
    C->RegisterComponent();
    if(!C->IsRegistered()||C->IsCollisionEnabled()||C->IsSimulatingPhysics())return Abort();
    Draft=FItem();
    Draft.Shape=C;Draft.Name=SourceName;Draft.File=FilePath;Draft.Bytes=Model.Bytes;
    if(UI.P.bHarbor)
    {
        auto* Mode=World->GetAuthGameMode<AStudyGameMode>();
        auto* Ground=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Voyager/M_Grounding.M_Grounding"));
        if(Mode&&Mode->ContactShape&&Ground)
        {
            auto* Mark=NewObject<UStaticMeshComponent>(Actor,NAME_None,RF_Transient);
            Mark->SetupAttachment(C);
            Mark->SetAbsolute(true,true,true);
            Mark->SetMobility(EComponentMobility::Movable);
            Mark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Mark->SetCanEverAffectNavigation(false);
            Mark->SetGenerateOverlapEvents(false);
            Mark->SetCastShadow(false);
            Mark->SetVisibility(false);
            Mark->SetStaticMesh(Mode->ContactShape);
            auto* Shade=UMaterialInstanceDynamic::Create(Ground,Mark);
            Shade->SetScalarParameterValue(TEXT("Strength"),.49f);
            Mark->SetMaterial(0,Shade);
            Mark->RegisterComponent();
            Draft.Shadow=Mark;
        }
    }
    Draft.SizeMM=Model.SizeMM;Draft.Note=Model.Warning;
    if(!Relinking)Editing=-1;
    Ready=Locked=Typing=ConfirmDelete=false;
    ResetPose();
    UE_LOG(LogTemp,Display,TEXT("GlbTextures images=%d original=%lld display=%lld reduced=%d bytes=%lld"),
        Images.Num(),Model.RequestedPixels,Model.UploadedPixels,Model.Reduced,Model.Bytes);
    UE_LOG(LogTemp,Display,TEXT("GlbEvent action=ready parts=%d materials=%d textures=%d vertices=%d triangles=%d dims=%.4f,%.4f,%.4f seconds=%.4f collision=%d simulate=%d stock=%lld"),
        Model.Parts.Num(),Paints.Num(),Images.Num(),Model.VertexCount,Model.TriangleCount,
        Model.SizeMM.X,Model.SizeMM.Y,Model.SizeMM.Z,Model.Seconds,int32(C->IsCollisionEnabled()),int32(C->IsSimulatingPhysics()),UI.B.BalanceMM3);
    return true;
}

void FGlbDisplay::ResetPose()
{
    const double Body=UI.P.GetBodyScale();
    const double Native=Draft.SizeMM.GetMax();
    Draft.Span=FMath::Clamp(Native<15.*Body||Native>450.*Body?220.*Body:Native,GlbDisplay::MinSpan,GlbDisplay::MaxSpan);
    Draft.Rotation=FRotator(0.,FRotator::NormalizeAxis(UI.P.GetControlRotation().Yaw+180.),0.);
    Draft.Lift=Draft.Offset=0;
    Axis=0;
}

void FGlbDisplay::UpdateLight()
{
    if(!UI.P.bHarbor)return;
    if(Placed.IsEmpty()&&!Draft.Shape.IsValid())
    {
        if(WindowLight.IsValid())WindowLight->DestroyComponent();
        WindowLight.Reset();
        return;
    }
    if(WindowLight.IsValid()&&Dusk==UI.P.Night)return;
    Dusk=UI.P.Night;
    // Lighting channel 2 belongs exclusively to the imported meshes in the study.
    if(!WindowLight.IsValid())
    {
        auto* Light=NewObject<UDirectionalLightComponent>(&UI.P,NAME_None,RF_Transient);
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetLightingChannels(false,false,true);
        Light->SetCastShadows(false);
        Light->SetWorldRotation(FRotator(-51,32,0));
        Light->SetIntensity(0);
        Light->RegisterComponent();
        WindowLight=Light;
    }
    WindowLight->SetLightColor(Dusk?FLinearColor(.65f,.73f,1.f):FLinearColor(1.f,.88f,.72f));
    WindowLight->SetIntensity(Dusk?1.45f:2.85f);
}

void FGlbDisplay::Tick()
{
    Flush(false);
    if(!Started)StartLayout();
    if(Pick){StartLoad();return;}
    if(Task&&Task->Future.IsReady())
    {
        const bool Cancelled=Task->Stop->Load();
        auto Model=Task->Future.Get();
        Task.Reset();
        if(Cancelled)
        {
            if(Restoring){RestoreIndex=Count();NextRestore();}
            Relinking=false;
            return;
        }
        FString Error=Model->Error;
        if(Error.IsEmpty()&&Resident+Model->Bytes>GlbDisplay::MaxResident)Error=TEXT("展示内存已满，请先移除部分摆件");
        if(Error.IsEmpty()&&!Spawn(*Model))Error=TEXT("创建显示材质失败，请检查实验包");
        if(Restoring)
        {
            Restored(Error.IsEmpty());
            UpdateLight();
            return;
        }
        if(Relinking)
        {
            Relinking=false;
            if(Error.IsEmpty()&&Placed.IsValidIndex(Editing))RepeatPose(Placed[Editing]);
        }
        if(!Error.IsEmpty())
        {
            Problem(Error);
            UE_LOG(LogTemp,Display,TEXT("GlbEvent action=failed count=%d reason=%s"),Count(),*Error);
            return;
        }
        IgnoreClick=FMath::Max(IgnoreClick,FPlatformTime::Seconds()+.1);
    }
    UpdateLight();
    if(!Draft.Shape.IsValid())return;
    if(!Locked&&!Prompt())
    {
        const FVector Eye=UI.P.GetPawnViewLocation();
        const FVector Aim=UI.P.GetControlRotation().Vector();
        FHitResult Hit;
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(GlbAnchor),false,&UI.P);
        const bool Found=UI.P.GetWorld()->LineTraceSingleByChannel(Hit,Eye,Eye+Aim*(14000.*GlbDisplay::MM),ECC_Visibility,Query)
            &&!Hit.bStartPenetrating;
        Ready=Found&&Hit.ImpactNormal.Z>.5;
        if(Ready)Draft.Point=Hit.ImpactPoint;
        else
        {
            const double Distance=FMath::Min(Found?.7*Hit.Distance:DBL_MAX,1300.*GlbDisplay::MM*UI.P.GetBodyScale());
            Draft.Point=Eye+Aim*Distance-FVector::UpVector*(.45*Draft.Span*GlbDisplay::MM);
        }
    }
    Draft.Apply();
    Draft.Shape->SetVisibility(true);
}

void FGlbDisplay::Activate(int32 Index)
{
    RestoreOriginal();
    SwitchTo=-1;
    Editing=Index;
    Draft=Placed[Index];
    Ready=Locked=true;Typing=ConfirmDelete=false;Axis=0;
    UE_LOG(LogTemp,Display,TEXT("GlbEvent action=edit index=%d span=%.3f"),Index,Draft.Span);
}
void FGlbDisplay::Cancel()
{
    if(Task)Task->Stop->Store(true);
    Pick=false;
    RestoreOriginal();
    Draft=FItem();Editing=-1;
    Ready=Locked=Typing=ConfirmDelete=false;
    SwitchTo=-1;
    Relinking=false;
    UI.B.Message(TEXT("已取消"));
    UE_LOG(LogTemp,Display,TEXT("GlbEvent action=cancel count=%d"),Count());
}
void FGlbDisplay::Accept()
{
    if(!Ready||!Draft.Shape.IsValid()){Problem(TEXT("请对准上表面，或按空格锁定悬空位置"));return;}
    // Use the visible anchor. Re-tracing while confirming a dialog can move it.
    Draft.Apply();
    const bool New=Editing<0;
    if(New){Placed.Add(Draft);Resident+=Draft.Bytes;}
    else
    {
        Resident+=Draft.Bytes-Placed[Editing].Bytes;
        Placed[Editing]=Draft;
    }
    const auto Pos=Draft.Shape->GetComponentLocation()/GlbDisplay::MM;
    UE_LOG(LogTemp,Display,TEXT("GlbEvent action=%s count=%d span=%.3f yaw=%.3f pitch=%.3f roll=%.3f lift=%.3f anchor=%.3f,%.3f,%.3f pos=%.3f,%.3f,%.3f bytes=%lld stock=%lld"),
        New?TEXT("place"):TEXT("update"),Count(),Draft.Span,Draft.Rotation.Yaw,Draft.Rotation.Pitch,Draft.Rotation.Roll,
        Draft.Lift,Draft.Point.X/GlbDisplay::MM,Draft.Point.Y/GlbDisplay::MM,Draft.Point.Z/GlbDisplay::MM,
        Pos.X,Pos.Y,Pos.Z,Resident,UI.B.BalanceMM3);
    Draft=FItem();Editing=-1;
    Ready=Locked=Typing=ConfirmDelete=false;
    SwitchTo=-1;
    ErrorUntil=0;
    if(SaveLayout())UI.B.Message((New?FString(TEXT("已放置")):FString(TEXT("已调整")))+TEXT("   ·   正在保存布局   ·   ")+UI.Hint(TEXT("EditGlb"))+TEXT(" 调整摆件"));
}

void FGlbDisplay::Problem(const FString& Text)
{
    UI.B.Message(Text);
    Fault=Text;
    ErrorUntil=FPlatformTime::Seconds()+3.5;
}

void FGlbDisplay::Feedback(FRoomDraw& D) const
{
    // A missing link is an explicit request for a replacement, even in a
    // clean filming view. Never expose the user's full path in this overlay.
    if(!UI.Opt.HUD&&!Prompt()&&Editing>=0&&!Pick&&!Task&&!Draft.Shape.IsValid())Paint(D);
    if(FPlatformTime::Seconds()>=ErrorUntil||Fault.IsEmpty())return;
    D.Round(D.MX-265,66,530,38,10,Room::Ink);
    D.Text(Fault,D.MX,85,16,Room::Coral,504);
}

void FGlbDisplay::Number(FKey K)
{
    if(K==EKeys::RightMouseButton||K==EKeys::Escape||K==EKeys::F4){Typing=false;return;}
    if(K==EKeys::Enter)
    {
        const double Value=FCString::Atod(*Digits);
        if(Value<GlbDisplay::MinSpan||Value>GlbDisplay::MaxSpan)
        {
            TypingError=TEXT("请输入 0.1 至 12000 mm");return;
        }
        Draft.Span=Value;Typing=false;return;
    }
    TypingError.Reset();
    if(K==EKeys::BackSpace){if(!Digits.IsEmpty())Digits.LeftChopInline(1);return;}
    if(K==EKeys::Delete){Digits.Reset();return;}
    if(Digits.Len()>=9)return;
    if(K==EKeys::Period||K==EKeys::Decimal)
    {
        if(!Digits.Contains(TEXT(".")))Digits+=Digits.IsEmpty()?TEXT("0."):TEXT(".");
        return;
    }
    FString Digit=FRoomUI::Pretty(K.ToString());
    Digit.RemoveFromStart(TEXT("NumPad"));
    if(Digit.Len()==1&&FChar::IsDigit(Digit[0]))Digits+=Digit;
}

bool FGlbDisplay::Key(FKey K,bool Shift,bool Ctrl)
{
    if(!Busy())return false;
    if(Pick)return true;
    if(K.IsMouseButton()&&FPlatformTime::Seconds()<IgnoreClick)return true;
    const bool Escape=K==EKeys::Escape||K==EKeys::RightMouseButton;
    if(SwitchTo>=0)
    {
        const int32 Next=SwitchTo;
        if(Escape){SwitchTo=-1;return true;}
        if(K==EKeys::BackSpace)Activate(Next);
        else if(K==EKeys::Enter||K==EKeys::LeftMouseButton)
        {
            if(!Ready){SwitchTo=-1;Problem(TEXT("请先锁定位置再保存"));return true;}
            Accept();
            Activate(Next);
        }
        return true;
    }
    if(Typing){Number(K);return true;}
    if(ConfirmDelete)
    {
        if(K==EKeys::Enter)
        {
            Resident-=Placed[Editing].Bytes;
            Draft.Remove();Placed.RemoveAt(Editing);Editing=-1;
            Draft=FItem();
            ConfirmDelete=Ready=Locked=false;
            ErrorUntil=0;
            if(SaveLayout())UI.B.Message(TEXT("已移除摆件，原文件保留   ·   正在保存布局"));
            UE_LOG(LogTemp,Display,TEXT("GlbEvent action=remove count=%d"),Count());
        }
        else if(Escape)ConfirmDelete=false;
        return true;
    }
    if(Escape){Cancel();return true;}
    if(Task||Restoring||Ctrl)return false; // Ctrl+X and Ctrl+wheel belong to the camera.
    if(K==EKeys::Tab&&Editing>=0)
    {
        if(Count()==1)return true;
        const int32 Next=(Editing+(Shift?Count()-1:1))%Count();
        if(Changed())SwitchTo=Next;
        else Activate(Next);
        return true;
    }
    if(K==EKeys::Delete&&Editing>=0){ConfirmDelete=true;return true;}
    if(Editing>=0&&!Draft.Shape.IsValid())
    {
        if(K==EKeys::Enter||K==EKeys::LeftMouseButton){Pick=Relinking=true;ErrorUntil=0;return true;}
        return false;
    }
    if(!Draft.Shape.IsValid())return false;
    const double Dir=(K==EKeys::MouseScrollDown||K==EKeys::Hyphen||K==EKeys::Down||K==EKeys::Q||K==EKeys::Left)?-1.:1.;
    if(K==EKeys::LeftMouseButton||K==EKeys::Enter){Accept();return true;}
    if(K==EKeys::SpaceBar)
    {
        Locked=!Locked;
        Ready=Locked||Ready;
    }
    else if(K==EKeys::F4)
    {
        Typing=true;Digits.Reset();TypingError.Reset();
    }
    else if(K==EKeys::R)ResetPose();
    else if(K==EKeys::G)Draft.Span=FMath::Clamp(Draft.SizeMM.GetMax(),GlbDisplay::MinSpan,GlbDisplay::MaxSpan);
    else if(K==EKeys::X)Axis=(Axis+1)%3;
    else if(K==EKeys::Q||K==EKeys::E||K==EKeys::Left||K==EKeys::Right)
    {
        double& D=Axis==0?Draft.Rotation.Yaw:Axis==1?Draft.Rotation.Pitch:Draft.Rotation.Roll;
        D=FRotator::NormalizeAxis(D+Dir*(Shift?1.:15.));
        if(Axis!=0)Draft.Floor();
    }
    else if(K==EKeys::Up||K==EKeys::Down)
    {
        const double Step=Draft.Span<50.?1.:Draft.Span<500.?5.:25.;
        Draft.Lift=FMath::Clamp(Draft.Lift+Dir*(Shift?.1:Step),-12000.,12000.);
    }
    else if(!Ctrl&&(K==EKeys::MouseScrollUp||K==EKeys::MouseScrollDown||K==EKeys::Equals||K==EKeys::Hyphen))
        Draft.Span=FMath::Clamp(Draft.Span*FMath::Pow(Shift?1.01:1.12,Dir),GlbDisplay::MinSpan,GlbDisplay::MaxSpan);
    else return false;
    UE_LOG(LogTemp,Display,TEXT("GlbEvent action=adjust key=%s axis=%d span=%.3f locked=%d"),*K.ToString(),Axis,Draft.Span,int32(Locked));
    return true;
}

void FGlbDisplay::Paint(FRoomDraw& D) const
{
    using namespace Room;
    const auto Plate=(Room::RGB)(0x0f2625,.96f);
    const float X=D.MX;
    const float Width=FMath::Min(760.f,D.W-36);
    const float Left=X-Width*.5f;
    if(Task||Pick)
    {
        D.Frame(X-235,D.H-104,470,72,13,Plate,Hair);
        const FString Label=Restoring?FString::Printf(TEXT("恢复摆件  %d / %d    "),RestoreIndex+1,Count()):FString(TEXT("正在读取   "));
        D.Text(Pick?TEXT("选择 GLB 文件"):Task->Stop->Load()?FString(TEXT("正在取消")):Label+SourceName,X,D.H-80,19,Cream,438);
        D.Text(Restoring?TEXT("Esc  跳过剩余文件，保留位置"):TEXT("Esc  取消"),X,D.H-53,15,Mist);
        return;
    }
    if(SwitchTo>=0)
    {
        D.Frame(X-271,D.MY-80,542,160,14,Plate,Hair);
        D.Text(TEXT("切换前，保留本次调整吗？"),X,D.MY-44,21,Cream);
        D.Text(Draft.Name,X,D.MY-2,17,Gold,488);
        D.Text(TEXT("Enter  保存并切换      退格  放弃并切换      Esc  继续调整"),X,D.MY+46,16,Mist,504);
        return;
    }
    if(Typing||ConfirmDelete)
    {
        D.Frame(X-245,D.MY-81,490,162,14,Plate,Hair);
        D.Text(ConfirmDelete?TEXT("从布局中移除？原文件将保留"):TEXT("未旋转时的最长边  /  mm"),X,D.MY-48,20,Cream);
        if(Typing)D.Text(Digits+TEXT("│"),X,D.MY-2,26,Gold,410);
        else D.Text(Draft.Name,X,D.MY-2,19,Gold,410);
        D.Text(!TypingError.IsEmpty()&&Typing?TypingError:
            ConfirmDelete?TEXT("Enter  移除      Esc  保留"):TEXT("Enter  应用      Esc  取消      0.1 – 12000 mm"),X,D.MY+46,16,Mist,448);
        return;
    }
    if(Editing>=0&&!Draft.Shape.IsValid())
    {
        D.Frame(X-307,D.H-154,614,132,14,Plate,Hair);
        D.Text(FString::Printf(TEXT("待找回    %d / %d    %s"),Editing+1,Count(),*Draft.Name),X,D.H-125,20,Gold,560);
        D.Text(TEXT("文件无法读取。重新选择后，会沿用原位置、大小和角度。"),X,D.H-94,15,Mist,564);
        D.Text(TEXT("Enter  重新选文件     Tab  切换     Delete  移除记录     Esc  返回"),X,D.H-53,16,Cream,564);
        return;
    }
    if(!Draft.Shape.IsValid())return;

    const float Y=D.H-137;
    const TCHAR* AxisNames[]={TEXT("水平"),TEXT("俯仰"),TEXT("侧倾")};
    const double Angle=Axis==0?Draft.Rotation.Yaw:Axis==1?Draft.Rotation.Pitch:Draft.Rotation.Roll;
    const FString Title=Editing<0?TEXT("导入  /  ")+Draft.Name:
        FString::Printf(TEXT("摆件  %d / %d    %s"),Editing+1,Count(),*Draft.Name);
    D.Frame(Left,Y,Width,115,14,Plate,Hair);
    D.Left(Title,Left+22,Y+23,19,Cream,Width*.4f);
    D.Right(FString::Printf(TEXT("最长边  %.2f mm     %s  %.0f°     抬高  %+.1f mm"),Draft.Span,AxisNames[Axis],Angle,Draft.Lift),
            Left+Width-22,Y+23,16,Gold,Width*.55f);
    D.Rect(Left+21,Y+42,Width-42,1,Hair);
    const FString Action=!Ready?TEXT("对准桌面或地面   ·   空格悬空定位"):Locked?
        TEXT("空格  跟随准星     左键  确定"):TEXT("左键  放置     空格  锁定位置");
    D.Left(Action,Left+22,Y+61,16,Ready?Jade:Gold,Width*.62f);
    D.Right(Editing<0?(Layout.ReadOnly?TEXT("布局只读    ·    右键取消"):TEXT("自动保存布局    ·    右键取消")):
        (Count()>1?TEXT("Tab 切换    Delete 移除    右键取消"):TEXT("Delete 移除    右键取消")),
        Left+Width-22,Y+61,15,Mist,Width*.36f);
    D.Left(TEXT("滚轮 缩放     F4 尺寸     Q / E 旋转     X 换轴     ↑ ↓ 高度     Shift 微调     G 原尺寸     R 重置"),
        Left+22,Y+91,15,Cream,Width-44);
    if(!Draft.Note.IsEmpty())
    {
        D.Round(X-223,Y-40,446,31,9,Plate);
        D.Text(Draft.Note,X,Y-24,15,Gold,420);
    }
}
