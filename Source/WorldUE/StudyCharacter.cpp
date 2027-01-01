#include "StudyCharacter.h"
#include "MarchSession.h"
#include "MechBench.h"

#include "StudyGameMode.h"
#include "RoomStudio.h"
#include "Kismet/GameplayStatics.h"
#include "StudyUnits.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "SceneView.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/App.h"
#include "Framework/Application/SlateApplication.h"
#include "TimerManager.h"
#include "PhysicsEngine/PhysicsSettings.h"
#include "UnrealClient.h"
#include "Windows/WindowsHWrapper.h"
#ifdef RGB
#undef RGB
#endif


namespace
{
    // The Win64 Shipping target need not include UE's IDD_OK dialog template.
    // Use the OS dialog for failures that prevent us from starting our own UI.
    void ReportStartupFailure(const TCHAR* Message,const TCHAR* Caption)
    {
        if (!IsRunningCommandlet() && !FApp::IsUnattended())
            ::MessageBoxW(nullptr,Message,Caption,MB_OK | MB_ICONWARNING);
    }

    constexpr double MinScale = 1.0 / 125;
    constexpr double Units = StudyUnits::UUPerCm;
    constexpr double HalfHeight = 86.5 * Units;
    constexpr double Radius = 34 * Units;
    constexpr double EyeOffset = 155 * Units - HalfHeight;
}

AStudyCharacter::AStudyCharacter()
{
    PrimaryActorTick.bCanEverTick = true;
    GetCapsuleComponent()->InitCapsuleSize(Radius, HalfHeight);
    BaseEyeHeight = EyeOffset;
    Eyes = CreateDefaultSubobject<UCameraComponent>(TEXT("Eyes"));
    Eyes->SetupAttachment(GetCapsuleComponent());
    Eyes->SetRelativeLocation(FVector(0, 0, BaseEyeHeight));
    Eyes->bUsePawnControlRotation = true;
    Eyes->FieldOfView = 86.f;

    bUseControllerRotationYaw = true;
    GetCharacterMovement()->MaxWalkSpeed = 350 * Units;
    GetCharacterMovement()->MaxAcceleration = 2048 * Units;
    GetCharacterMovement()->BrakingDecelerationWalking = 2048 * Units;
    GetCharacterMovement()->JumpZVelocity = 335 * Units;
    GetCharacterMovement()->MaxStepHeight = 45 * Units;
    GetCharacterMovement()->AirControl = 0.25f;
    GetCharacterMovement()->MaxSimulationTimeStep = 1.f / 240;
    GetCharacterMovement()->MaxSimulationIterations = 48;
}

void AStudyCharacter::BeginPlay()
{
    Super::BeginPlay();
    // InitGame has already registered the study's permanent support surfaces.
    auto* Physics=UPhysicsSettings::Get();
    Physics->bSubstepping=true;
    Physics->MaxSubstepDeltaTime=1.f/1440.f;
    Physics->MaxSubsteps=192;
    Physics->MaxPhysicsDeltaTime=.125f;
    GetCharacterMovement()->bEnablePhysicsInteraction=false;
    bHarbor=GetWorld()->GetMapName().EndsWith(TEXT("SixthRoom"));
    if(bHarbor){HarborCamera();PrepareHarbor();}
    else FDormScene::Camera(Eyes);
    Builder.OpenWorld(*this);
    if (!Builder.Leased() || Physics->bTickPhysicsAsync)
    {
        UE_LOG(LogTemp, Error, TEXT("0.0.13 isolation or synchronous physics unavailable"));
        if(FPlatformMisc::GetEnvironmentVariable(TEXT("WORLDUE_QA_DIR")).IsEmpty()&&!IsRunningCommandlet())
            ReportStartupFailure(*FString::Printf(TEXT("无法进入世界。%s。请关闭使用同一进度的游戏，并检查进度配置名称和用户文件夹权限。"),*Builder.SaveMessage),TEXT("世界 · 进度保护"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    // Warm up the inert browser at level startup. No canvas simulation
    // or monitor lighting until the durable confirmation.
    if(!bHarbor) MonitorLight(Builder.DormLight);
    UI=MakeShared<FRoomUI>(*this);
    UI->Start();
    // Load the cosmetic model once at room setup, never during a view switch.
    ExplorerView.Build(*this);
    if(Builder.PlayerProfile()&&(!ExplorerView.Ready||!ExplorerView.March))
    {
        ReportStartupFailure(TEXT("三月的模型或材质未加载，请检查游戏文件是否完整。"),TEXT("世界 · 缺少资源"));
        FPlatformMisc::RequestExit(false);return;
    }
    // OpenLevel can draw once before the first pawn tick. Do not let the HUD's
    // menu bootstrap pause this new world while we still need landing samples.
    if(auto* Trip=Cast<UMarchSession>(GetGameInstance());Trip&&Trip->Loading)
    {
        UI->MenuReady=true;UI->Transition=true;UI->Page=Room::Page::Play;
        UGameplayStatics::SetGamePaused(this,false);
    }
    SoundStart();
    UE_LOG(LogTemp,Display,TEXT("FlightSetup gravity=%.12g sub=%.12g steps=%d async=%d"),
        GetWorld()->GetGravityZ(),Physics->MaxSubstepDeltaTime,Physics->MaxSubsteps,int(Physics->bTickPhysicsAsync));
    if (FSlateApplication::IsInitialized())
        FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(this, &AStudyCharacter::ActivationChanged);
    if (GetWorld()->WorldType == EWorldType::Game)
    {
        if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
        {
            WatchedViewport = Viewport;
            PreviousCloseRequest = Viewport->OnWindowCloseRequested();
            Viewport->OnWindowCloseRequested().BindUObject(this, &AStudyCharacter::OnWindowClose);
        }
    }
}

void AStudyCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UGameViewportClient* Viewport = WatchedViewport.Get())
    {
        if (Viewport->OnWindowCloseRequested().IsBoundToObject(this))
            Viewport->OnWindowCloseRequested() = PreviousCloseRequest;
    }
    if (FSlateApplication::IsInitialized())
        FSlateApplication::Get().OnApplicationActivationStateChanged().RemoveAll(this);
    if(Mech){Mech->Shutdown();Mech.Reset();}
    Desktop.Reset();
    SoundStop();
    if(UI){UI->Stop();UI.Reset();}
    if(bHarbor)EndHarbor();
    GetWorldTimerManager().ClearAllTimersForObject(this);
    Builder.ShutdownFlight();
    Builder.ReleaseWorld();
    Super::EndPlay(EndPlayReason);
}

void AStudyCharacter::SetupPlayerInputComponent(UInputComponent* Input)
{
    Super::SetupPlayerInputComponent(Input);
    Input->BindAxis("Forward", this, &AStudyCharacter::Forward);
    Input->BindAxis("Right", this, &AStudyCharacter::Right);
    Input->BindAxis("Turn", this, &AStudyCharacter::Turn);
    Input->BindAxis("Look", this, &AStudyCharacter::Look);
    Input->BindAxis("Resize", this, &AStudyCharacter::Resize);

    // This is a fixed impulse. With zero hold time, ClearJumpInput consumes it
    // during movement. A same-frame release must not cancel it before that check.
    Input->BindAction("Jump", IE_Pressed, this, &AStudyCharacter::RequestGroundJump);
    if (GetJumpMaxHoldTime() > 0.f)
    {
        Input->BindAction("Jump", IE_Released, this, &ACharacter::StopJumping);
    }
#if !UE_BUILD_SHIPPING
    if (FParse::Param(FCommandLine::Get(), TEXT("WorldProbe")))
    {

        bTrace = FParse::Param(FCommandLine::Get(), TEXT("WorldTrace"));
        if (bTrace)
        {
            OnCharacterMovementUpdated.AddUniqueDynamic(this, &AStudyCharacter::MovementSample);
        }
        GetWorldTimerManager().SetTimer(ProbeTimer, this, &AStudyCharacter::RecordPose, .2f, true);
    }
#endif
}

FVector AStudyCharacter::LogicalPosition() const
{
    return GetActorLocation() / Units;
}

void AStudyCharacter::CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult)
{
    Super::CalcCamera(DeltaTime, OutResult);
    if(!bHarbor && UI && !UI->InWorld)
    {
        OutResult.Location=FVector(-237,14,147)*Units;
        OutResult.Rotation=FRotator(-7,-9,0);
        OutResult.FOV=84;
    }
    OutResult.PerspectiveNearClipPlane = FMath::Max(bHarbor?1.152:0.,2 * Units * BodyScale);
    if(UI&&UI->Power.Editing())
    {
        if(ExplorerView.Visible)ExplorerView.Pose(*this,0.f,false,bTrace);
        UI->Power.Camera(OutResult);
    }
    else if(UI&&UI->Power.Zooming())
    {
        if(ExplorerView.Visible)ExplorerView.Pose(*this,0.f,false,bTrace);
        UI->Power.ZoomView(OutResult);
    }
    else ExplorerView.Solve(*this,DeltaTime,OutResult,bTrace);
    if(Mech&&Mech->Active())Mech->Camera(OutResult);
#if !UE_BUILD_SHIPPING

#endif
    if(bHarbor && OuterReflection && InnerReflection && LastReflection!=GFrameCounter)UpdateWater(OutResult);
}

void AStudyCharacter::DesignReleased(FKey Key)
{
    DesignDown.Remove(Key);
}

void AStudyCharacter::ActivationChanged(bool Active)
{
    Builder.TraceFocus(Active?TEXT("GainPrior"):TEXT("LossPrior"));
    Builder.ClearScenePreview();
    Builder.CarryFocus(Active);
    if(UI)UI->Focus(Active);
    HoldSeconds=0;Armed=false;
    bInputSuspended=!Active;
    if (Active)
    {
        ResumeFrame=GFrameCounter;
        // Ignore the wake-up mouse edge. Persistent protection is the restored
        // selection mode, independent of how long the user waits before clicking.
        GuardUntil=FPlatformTime::Seconds()+(bModalOnBlur ? .24 : (Builder.IsLoose() ? .18 : .08));
        bModalOnBlur=false;
        SoundTick(0);
        Builder.TraceFocus(TEXT("Gain"));
        return;
    }
    bModalOnBlur=Builder.bNumber || Builder.bCatalog || Builder.ChoosingSlot() || Builder.bMeasuring;
    RequestedScale = 0;
    if(Builder.bCatalog)Builder.ShowLibrary(false);
    Builder.CloseNumber(TEXT("Focus"));
    // Reset both the controller's down sets and UE's pending axis/action edges.
    if(auto* PC=Cast<AStudyController>(Controller))
    {
        PC->Swallowed.Reset();
        PC->ControlKeys.Reset();
        PC->EngineHeld.Reset();
        PC->FlushPressedKeys();
        if (PC->PlayerInput) PC->PlayerInput->DiscardPlayerInput();
    }
    bGuide=false;
    ResizeInput=0;
    StopJumping();
    ConsumeMovementInputVector();
    DesignDown.Reset();
    if (!Builder.IsLoose())
    {
        Builder.ClearMeasure();
        Builder.DropEdges();
        Builder.EndPlan(*this, TEXT("Focus"));
        Builder.CancelDesign(*this, TEXT("Focus"));
        Builder.PauseSelection(*this);
    }
    SoundTick(0);
    Builder.TraceFocus(TEXT("Loss"));
}

void AStudyCharacter::BuildInput(FKey Key)
{
#if !UE_BUILD_SHIPPING
    if (bTrace)
        UE_LOG(LogTemp, Display, TEXT("OrderTrace phase=Dispatch frame=%llu key=%s axis=%d step=%d edit=%d,%d,%d moving=%d offset=%lld,%lld,%lld"),
            GFrameCounter, *Key.ToString(), 1+(Builder.bMoving ? Builder.MoveAxis : Builder.Axis),
            Builder.bMoving ? Builder.MoveStep : Builder.StepMM, Builder.SizeMM.X, Builder.SizeMM.Y,
            Builder.SizeMM.Z, int(Builder.bMoving), Builder.Shift[0], Builder.Shift[1], Builder.Shift[2]);
#endif
    if (Key==EKeys::LeftMouseButton)
    {
        if (DesignDown.Contains(Key)) return;
        DesignDown.Add(Key);
    }
    if(Key==EKeys::F3)
    {
        if (DesignDown.Contains(Key)) return;
        DesignDown.Add(Key);
        if(Builder.bActive) Builder.OnKey(*this,Key);
        return;
    }
    if (Key==EKeys::Enter)
    {
        if (Builder.bExitPrompt || DesignDown.Contains(Key)) return;
        DesignDown.Add(Key);
        const APlayerController* PC=Cast<APlayerController>(Controller);
        if (!PC || PC->IsInputKeyDown(EKeys::LeftAlt) || PC->IsInputKeyDown(EKeys::RightAlt)
            || (FSlateApplication::IsInitialized() && FSlateApplication::Get().GetModifierKeys().IsAltDown())) return;
        Builder.OnKey(*this,Key);
        return;
    }
    if (Builder.IsLoose() && (Key==EKeys::Zero || Key==EKeys::L))
    { Builder.OnKey(*this,Key); return; }
    if(Key==EKeys::Period && !Builder.bExitPrompt)
    {
        if(DesignDown.Contains(Key))return;
        DesignDown.Add(Key);
        bFineSight=!bFineSight;
        Builder.SightHint(bFineSight);
        return;
    }
    const double SightStep=bFineSight?.1:1.;
    const bool Trim = Key == EKeys::I || Key == EKeys::O || Key == EKeys::PageUp || Key == EKeys::PageDown;
    const bool Square = Key == EKeys::N || Key == EKeys::Left || Key == EKeys::Right;
    if (Trim || Square || Key == EKeys::Zero || Key == EKeys::L)
    {
        if (Builder.bExitPrompt || DesignDown.Contains(Key) || !Controller) return;
        DesignDown.Add(Key);
        bGuide = false;
        if (Key == EKeys::Zero || Key == EKeys::L)
        {
            const double Stop = Key == EKeys::Zero ? .1 : .5;
            RequestedScale = RequestedScale == Stop ? 0. : Stop;
            return;
        }
        // World-aligned sight and one-degree adjustments for narrow faces.
        // No trace targets or position changes are involved.
        FRotator R = GetControlRotation().GetNormalized();
        if (Square)
        {
            R.Yaw = 90.*FMath::RoundToDouble(R.Yaw/90.) +
                (Key == EKeys::Left ? -90. : Key == EKeys::Right ? 90. : 0.);
            if (Key == EKeys::N) R.Pitch = 0;
        }
        else if (Key == EKeys::I || Key == EKeys::O) R.Yaw += Key == EKeys::I ? -SightStep : SightStep;
        else R.Pitch = FMath::Clamp(R.Pitch + (Key == EKeys::PageUp ? SightStep : -SightStep),-89.,89.);
        Controller->SetControlRotation(R.GetNormalized());
        return;
    }
    const bool bDesign = Key == EKeys::T || Key == EKeys::H || Key == EKeys::Y || Key == EKeys::Z || Key == EKeys::P || Key == EKeys::Delete || Key == EKeys::Four ||
        Key == EKeys::Five || Key == EKeys::Six || Key == EKeys::Seven || Key == EKeys::Eight ||
        Key == EKeys::Nine || Key == EKeys::MiddleMouseButton;
    if (bDesign || Key == EKeys::C || Key == EKeys::X || Key == EKeys::U || Key == EKeys::M)
    {
        if (DesignDown.Contains(Key)) return;
        DesignDown.Add(Key);
        Builder.OnKey(*this, Key);
        return;
    }
    if (Builder.bExitPrompt) return;
    if (Key == EKeys::B || Builder.bActive) bGuide = false;
    if (Key == EKeys::B || Builder.bActive || Key == EKeys::LeftMouseButton || Key == EKeys::RightMouseButton)
        Builder.OnKey(*this, Key);
}

void AStudyCharacter::Guide()
{
    if (Builder.bExitPrompt) return;
    RequestedScale = 0;
    if (Builder.IsLoose()) { Builder.OnKey(*this,EKeys::F); return; }
    if(Builder.bActive)Builder.OnKey(*this,EKeys::F);
}

bool AStudyCharacter::FrontBlocked() const
{
    // A read-only feeler for the HUD. Passage itself is decided by CharacterMovement.
    const UCapsuleComponent* C = GetCapsuleComponent();
    const FVector From = GetActorLocation();
    return GetWorld()->SweepTestByChannel(From, From + GetActorForwardVector() * (C->GetScaledCapsuleRadius() * .1),
        FQuat::Identity, ECC_Pawn, C->GetCollisionShape(), FCollisionQueryParams(SCENE_QUERY_STAT(FrontContact), false, this));
}

void AStudyCharacter::Approach(float Dt)
{
    bGuide=false;
}

void AStudyCharacter::Resize(float Axis)
{
    ResizeInput = UI&&UI->Power.Editing()?0.f:Axis;
}

bool AStudyCharacter::Fit(double Ratio) const
{
    const double H = HalfHeight * Ratio;
    const FVector Centre = GetActorLocation() + FVector::UpVector * (H - GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    // Keep a small clearance on every side, also after the next floor correction.
    constexpr double Margin = .6;
    return !GetWorld()->OverlapBlockingTestByChannel(Centre, FQuat::Identity, ECC_Pawn,
        FCollisionShape::MakeCapsule(Radius * Ratio + Margin, H + Margin),
        FCollisionQueryParams(SCENE_QUERY_STAT(Growth), false, this));
}

double AStudyCharacter::JumpGain() const
{
    // Interpolate in log scale, like the Q/E size input. Only takeoff velocity changes.
    const double EndGain = TuningIndex == 1 ? 2.0 : (TuningIndex == 2 ? 2.2 : 1.0);
    const double T = FMath::Clamp(FMath::Loge(BodyScale) / FMath::Loge(MinScale), 0.0, 1.0);
    return FMath::Pow(EndGain, T);
}

double AStudyCharacter::StrideGain() const
{
    const double End = StrideIndex == 2 ? 3.0 : (StrideIndex == 1 ? 2.5 : 1.0);
    const double T = FMath::Clamp(FMath::Loge(BodyScale) / FMath::Loge(MinScale), 0.0, 1.0);
    return FMath::Pow(End, T);
}

void AStudyCharacter::RequestGroundJump()
{
    if (Builder.bExitPrompt) return;
    if (GetCharacterMovement()->IsMovingOnGround() && CanJump())
    {
        Jump();
    }
}

void AStudyCharacter::CycleStride()
{
    if (Builder.bExitPrompt) return;
    if (GetCharacterMovement()->IsMovingOnGround()) StrideIndex = (StrideIndex + 1) % 3;
}

void AStudyCharacter::CycleJump()
{
    if (Builder.bExitPrompt) return;
    if (!GetCharacterMovement()->IsMovingOnGround()) return;
    TuningIndex = (TuningIndex + 1) % 3;
    GetCharacterMovement()->JumpZVelocity = 335 * Units * FMath::Sqrt(BodyScale) * JumpGain();
}

void AStudyCharacter::ApplySize(double Ratio)
{
    // A foot-anchored capsule grows into a superset of its previous volume.
    UCapsuleComponent* Capsule = GetCapsuleComponent();
    const double Foot = GetActorLocation().Z - Capsule->GetScaledCapsuleHalfHeight();
    const float H = HalfHeight * Ratio;
    const FVector Next(GetActorLocation().X, GetActorLocation().Y, Foot + H);
    if (Ratio > BodyScale) SetActorLocation(Next, true);
    Capsule->SetCapsuleSize(Radius * Ratio, H);
    if (Ratio < BodyScale) SetActorLocation(Next, true);
    BodyScale = Ratio;
    BaseEyeHeight = EyeOffset * Ratio;
    Eyes->SetRelativeLocation(FVector(0, 0, BaseEyeHeight));
    UCharacterMovementComponent* M = GetCharacterMovement();
    M->MaxWalkSpeed = 350 * Units * Ratio;
    M->MaxAcceleration = 2048 * Units * Ratio;
    M->BrakingDecelerationWalking = 2048 * Units * Ratio;
    M->JumpZVelocity = 335 * Units * FMath::Sqrt(Ratio) * JumpGain();
    M->MaxStepHeight = 45 * Units * Ratio;
    M->bForceNextFloorCheck = true;
}

void AStudyCharacter::StepSize(float Dt)
{
    BlockedTime = FMath::Max(0.f, BlockedTime - Dt);
    if (ResizeInput != 0) RequestedScale = 0;
    if (ResizeInput == 0 && RequestedScale == 0) return;
    const float Rate = RequestedScale == 0 ? ResizeInput : (RequestedScale > BodyScale ? 1.f : -1.f);
    double Target = FMath::Clamp(BodyScale * FMath::Exp(Rate * Dt), MinScale, 1.);
    if (RequestedScale != 0 && (Rate > 0 ? Target >= RequestedScale : Target <= RequestedScale))
    {
        Target = RequestedScale;
        RequestedScale = 0;
    }
    if (Target > BodyScale && !Fit(Target))
    {
        RequestedScale = 0;
        BlockedTime = .5f;
        double Clear = BodyScale;
        for (int I = 0; I < 15; ++I)
        {
            const double Mid = (Clear + Target) * .5;
            if (Fit(Mid)) Clear = Mid;
            else Target = Mid;
        }
        Target = Clear;
    }
    if (FMath::Abs(BodyScale - Target) > 1.e-10) ApplySize(Target);
}

void AStudyCharacter::Tick(float Dt)
{
    Super::Tick(Dt);
    if(!bTrace && FParse::Param(FCommandLine::Get(), TEXT("WorldProbe")))
        UE_LOG(LogTemp,Display,TEXT("DormFrame frame=%llu time=%.9f dt=%.9f"),GFrameCounter,FPlatformTime::Seconds(),Dt);
    if (PendingExitFrame && GFrameCounter >= PendingExitFrame)
    {
        // Leave an active keyboard's final in-flight solve to TG_PostPhysics.
        // The close request cannot pause that simulation between load and readout.
        if(!bHarbor && UI && UI->InWorld && !UI->Transition &&
           UI->Page==Room::Page::Play && !GetWorld()->IsPaused() && Builder.Leased())return;
        ResolveExit();
        return;
    }
    if (!Controller) return;
    if(UI)
    {
        if(auto* Trip=Cast<UMarchSession>(GetGameInstance());Trip && Trip->Loading)
        {
            if(ArrivalSamples>=0)ResolveArrival(Dt);
            return;
        }
        if(!UI->InWorld){UI->Studio->AtMain();return;}
    }
    if (Builder.bExitPrompt) { if (Builder.IsLoose()) Builder.Update(*this,Dt); return; }
    if (Builder.IsLoose()) RequestedScale=0;
    else StepSize(Dt);

    if(Mech&&Mech->Active())
    {
        Mech->Step(Dt);
        SoundTick(Dt);
        VisualSignal();
        return;
    }
    if (Builder.bActive) Builder.Update(*this, Dt);
    else Builder.FadeNotice(Dt);
    if(UI)UI->Tick();
    SoundTick(Dt);
    VisualSignal();
    if(UI&&(UI->Display.Busy()||UI->Power.Editing()||UI->Power.Wiring())){HoldSeconds=0;Armed=false;TransitPrompt.Reset();}
    else WalkPortal(Dt);
}

void AStudyCharacter::Forward(float Value)
{
    if (Builder.bExitPrompt || (UI&&UI->Power.Editing())) return;
    if (Value != 0) bGuide = false;
    AddMovementInput(GetActorForwardVector(), Value);
}

void AStudyCharacter::Right(float Value)
{
    if (Builder.bExitPrompt || (UI&&UI->Power.Editing())) return;
    if (Value != 0) bGuide = false;
    AddMovementInput(GetActorRightVector(), Value);
}

void AStudyCharacter::Turn(float Value)
{
    if (Builder.bExitPrompt || Builder.bCatalog) return;
    if (Value != 0) bGuide = false;
    if(UI && UI->Page==Room::Page::Play && !Builder.bNumber&&!UI->Power.Editing())AddControllerYawInput((UI->Power.Zooming()?.4f:1.6f) * Value*UI->Opt.Sensitivity);
}

void AStudyCharacter::Look(float Value)
{
    if (Builder.bExitPrompt || Builder.bCatalog) return;
    if (Value != 0) bGuide = false;
    if(UI && UI->Page==Room::Page::Play && !Builder.bNumber&&!UI->Power.Editing())AddControllerPitchInput((UI->Power.Zooming()?.4f:1.6f) * Value*UI->Opt.Sensitivity*(UI->Opt.Invert?-1:1));
}

void AStudyCharacter::Home()
{
    ExplorerView.Reset();
    StepReset();HoldSeconds=0;Armed=false;TransitPrompt.Reset();
    if (Builder.bExitPrompt) return;
    RequestedScale = 0;
    const bool Restore=Builder.IsLoose();
    if (!Restore) Builder.Close(*this, TEXT("Reset"));
    bGuide = false;
    bJumpCarry = false;
    BlockedTime = 0;
    StopJumping();
    // F can enqueue a steering vector after the last movement update.
    // Stopping the velocity alone lets that vector move us on the first home frame.
    ConsumeMovementInputVector();
    GetCharacterMovement()->StopMovementImmediately();
    if (BodyScale != 1.)
    {
        SetActorLocation((bHarbor?FVector(-3000,0,866)*6.4:AStudyGameMode::SpawnPoint) - FVector::UpVector * (HalfHeight - GetCapsuleComponent()->GetScaledCapsuleHalfHeight()),
            false, nullptr, ETeleportType::TeleportPhysics);
        ApplySize(1.);
    }
    SetActorLocationAndRotation((bHarbor?FVector(-3000,0,866)*6.4:AStudyGameMode::SpawnPoint), FRotator::ZeroRotator,
        false, nullptr, ETeleportType::TeleportPhysics);
    GetController()->SetControlRotation(AStudyGameMode::InitialView);
    if (Restore && Builder.ReturnLoose(*this)) Builder.Close(*this,TEXT("Reset"));
    Builder.bActive=true;
    Builder.TraceState(*this, TEXT("Home"));
}

void AStudyCharacter::ExitGame()
{
    if(Builder.ScenePick) { Builder.ClearScenePreview(); return; }
    if(Builder.bMeasuring){ Builder.MeasureKey(*this,EKeys::Escape); return; }
    if (Builder.bExitPrompt)
    {
        Builder.bExitPrompt = false;
        bClosingWindow = false;
        if (Builder.IsHolding()) Builder.CarryFocus(true);
        UE_LOG(LogTemp, Display, TEXT("StudyExit action=cancel dirty=%d loose=%d"),int(Builder.bDirty),Builder.LooseId);
        return;
    }
    if (!PendingExitFrame) PendingExitFrame = GFrameCounter + 1;
}

bool AStudyCharacter::OnWindowClose()
{
    if(Builder.bCatalog)Builder.ShowLibrary(false);
    Builder.CloseNumber(TEXT("Window"));
    if (PreviousCloseRequest.IsBound() && !PreviousCloseRequest.Execute()) return false;
    // WM_CLOSE can follow a mouse button in the same Windows message pump,
    // before PlayerInput delivers the click. Let that input frame finish.
    bClosingWindow = true;
    if (!PendingExitFrame && !Builder.bExitPrompt) PendingExitFrame = GFrameCounter + 1;
    UE_LOG(LogTemp, Display, TEXT("StudyExit action=window-request dirty=%d"), Builder.bDirty);
    return false;
}

void AStudyCharacter::ResolveExit()
{
    PendingExitFrame = 0;
    if(UI&&UI->Transition)
    {
        UE_LOG(LogTemp,Display,TEXT("StudyExit action=close-in-transit checkpoint=previous-or-current"));
        FinishExit();return;
    }
    Builder.SaveFrame(*this);
    if(UI && UI->Studio){UI->Studio->Leave(false);return;}
    if (Builder.IsLoose())
    {
        Builder.bExitPrompt=true;
        UE_LOG(LogTemp,Display,TEXT("StudyExit action=prompt loose=%d window=%d"),Builder.LooseId,int(bClosingWindow));
        return;
    }
    if (!Builder.bDirty)
    {
        FinishExit();
        return;
    }
    bGuide = false;
    RequestedScale = 0;
    Builder.DropEdges();
    Builder.EndPlan(*this, TEXT("ExitPrompt"));
    Builder.CancelDesign(*this, TEXT("ExitPrompt"));
    Builder.LeaveSelection(*this, TEXT("ExitPrompt"));
    Builder.bExitPrompt = true;
    UE_LOG(LogTemp, Display, TEXT("StudyExit action=prompt dirty=1 window=%d"), bClosingWindow);
}

void AStudyCharacter::RetrySave()
{
    if (!Builder.bDirty) return;
    const bool bExitAfterSave = Builder.bExitPrompt;
    Builder.RetrySave(*this);
    RetryFailedUntil = Builder.bDirty ? FPlatformTime::Seconds() + 2.5 : 0.;
    if (bExitAfterSave && !Builder.bDirty && !Builder.IsLoose()) FinishExit();
}

void AStudyCharacter::DiscardAndExit()
{
    if (Builder.bExitPrompt && Builder.IsLoose())
    {
        UE_LOG(LogTemp,Display,TEXT("StudyExit action=restore-exit id=%d"),Builder.LooseId);
        Builder.bExitPrompt=false;
        Home();
        if (!Builder.IsLoose()) ResolveExit();
        return;
    }
    if (!Builder.bExitPrompt || !Builder.bDirty) return;
    UE_LOG(LogTemp, Display, TEXT("StudyExit action=discard dirty=1"));
    Builder.bExitPrompt=false;
    Home();
    SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));
    if(!Builder.Abandon(*this)){Builder.bExitPrompt=true;return;}
    FinishExit();
}

void AStudyCharacter::FinishExit()
{
    UE_LOG(LogTemp, Display, TEXT("StudyExit action=finish dirty=%d window=%d"), Builder.bDirty, bClosingWindow);
    // Use the game's orderly exit path for both inputs. Destroying the Slate
    // window here would invalidate the viewport in the middle of a game tick.
    UKismetSystemLibrary::QuitGame(this, Cast<APlayerController>(GetController()), EQuitPreference::Quit, false);
}

void AStudyCharacter::OnJumped_Implementation()
{
    UCharacterMovementComponent* M = GetCharacterMovement();
    const FVector Intent = GetLastMovementInputVector().GetSafeNormal2D();
    const FVector Direction = M->Velocity.GetSafeNormal2D();
    const double Gain = StrideGain();
    // At this point the current movement input has been consumed. Jump once along
    // existing momentum only. No speed is granted to a standing or guided player.
    if (!bGuide && !bJumpCarry && Gain > 1.0 && FVector::DotProduct(Direction, Intent) > 0.5)
    {
        const double Speed = M->Velocity.Size2D();
        const double Boosted = FMath::Min(Speed, double(M->MaxWalkSpeed)) * Gain;
        if (Boosted > Speed)
        {
            M->Velocity.X = Direction.X * Boosted;
            M->Velocity.Y = Direction.Y * Boosted;
            bJumpCarry = true;
        }
    }
    bGuide = false;
    Contact(1,NAME_None,0);
    Super::OnJumped_Implementation();
#if !UE_BUILD_SHIPPING
    if (bTrace)
    {
        GetCharacterMovement()->bNotifyApex = true;
        Sample(TEXT("jump"));
    }
#endif
}

void AStudyCharacter::NotifyJumpApex()
{
    Super::NotifyJumpApex();
#if !UE_BUILD_SHIPPING
    if (bTrace) Sample(TEXT("apex"));
#endif
}

void AStudyCharacter::Landed(const FHitResult& Hit)
{
    // Discard carry before the next walking update, including buffered jumps.
    if (bJumpCarry)
    {
        UCharacterMovementComponent* M = GetCharacterMovement();
        M->Velocity = M->Velocity.GetClampedToMaxSize2D(M->MaxWalkSpeed);
        bJumpCarry = false;
    }
    Contact(2,GroundName(Hit.GetComponent()),FMath::Max(0.,-GetVelocity().Z/6.4));
    Super::Landed(Hit);
#if !UE_BUILD_SHIPPING
    if (bTrace) Sample(TEXT("land"));
#endif
}

void AStudyCharacter::MovementSample(float Dt, FVector Previous, FVector OldVelocity)
{
#if !UE_BUILD_SHIPPING
    Sample(TEXT("move"), Dt);
#endif
}

#if !UE_BUILD_SHIPPING
void AStudyCharacter::Sample(const TCHAR* Event, double Dt)
{
    const double Now = FPlatformTime::Seconds();
    const double Wall = Dt > 0 && LastTickTime > 0 ? (Now - LastTickTime) * 1000 : 0;
    if (Dt > 0) LastTickTime = Now;
    const UCapsuleComponent* C = GetCapsuleComponent();
    const UCharacterMovementComponent* M = GetCharacterMovement();
    const FVector P = GetActorLocation();
    const FVector V = Eyes->GetComponentLocation();
    const double H = C->GetScaledCapsuleHalfHeight();
    FHitResult Floor;
    const bool Hit = GetWorld()->LineTraceSingleByChannel(Floor, P, P - FVector::UpVector * (500 * Units),
        ECC_Pawn, FCollisionQueryParams(SCENE_QUERY_STAT(Support), false, this));
    const auto* Dorm=FDormScene::Get(GetWorld());
    const auto* Under=Dorm?Dorm->Find(M->CurrentFloor.HitResult.GetComponent()):nullptr;
    UE_LOG(LogTemp,Display,TEXT("DormFoot frame=%llu t=%.6f on=%s base=%d floor=%.6f grounded=%d"),
        GFrameCounter,Now,Under?Under->Id:TEXT("-"),Builder.WoodUnder(M->CurrentFloor.HitResult.GetComponent()),M->CurrentFloor.HitResult.ImpactPoint.Z*10./Units,int(M->IsMovingOnGround()));
    if(bHarbor)
    {
        const auto* Object=M->CurrentFloor.HitResult.GetActor();
        const FString Kind=Object&&Object->Tags.Num()>=2?Object->Tags[0].ToString():TEXT("-");
        const FString Detail=Object&&Object->Tags.Num()>=2?Object->Tags[1].ToString():TEXT("-");
        UE_LOG(LogTemp,Display,TEXT("GalleryWalk frame=%llu clock=%.8f x=%.6f y=%.6f z=%.6f ratio=%.9f floor=%.6f surface=%s mesh=%s grounded=%d night=%d base=%d"),
            GFrameCounter,Now,P.X/6.4,P.Y/6.4,(P.Z-H)/6.4,BodyScale,M->CurrentFloor.HitResult.ImpactPoint.Z/6.4,
            *Kind,*Detail,int(M->IsMovingOnGround()),int(Night),Builder.WoodUnder(M->CurrentFloor.HitResult.GetComponent()));
    }
    const double Ground = Hit ? Floor.ImpactPoint.Z : -999 * Units;
    double Near = -1;
    const APlayerController* PC = Cast<APlayerController>(Controller);
    const ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
    FSceneViewProjectionData Projection;
    if (LP && LP->ViewportClient && LP->ViewportClient->Viewport &&
        LP->GetProjectionData(LP->ViewportClient->Viewport, Projection))
    {
        const auto& Mat = Projection.ProjectionMatrix.M;
        Near = Mat[3][2] / (1. - Mat[2][2]);
    }
    UE_LOG(LogTemp, Display, TEXT("StudyTrace %s dt=%.5f wall=%.5f s=%.9f x=%.7f y=%.7f z=%.7f r=%.7f hh=%.7f floor=%.7f gap=%.7f eye=%.7f near=%.7f vx=%.6f vy=%.6f vz=%.6f grounded=%d block=%d guide=%d step=%.7f"),
        Event, Dt*1000, Wall, BodyScale, P.X/Units, P.Y/Units, P.Z/Units, C->GetScaledCapsuleRadius()/Units, H/Units, Ground/Units,
        (P.Z - H - Ground)/Units, (V.Z - Ground)/Units, Near/Units, M->Velocity.X/Units, M->Velocity.Y/Units, M->Velocity.Z/Units,
        M->IsMovingOnGround() ? 1 : 0, GrowthBlocked() ? 1 : 0, bGuide ? 1 : 0, M->MaxStepHeight/Units);
}

void AStudyCharacter::RecordPose()
{
    if (bTrace) Builder.TraceState(*this, TEXT("State"));
    const FVector P = LogicalPosition();
    const FRotator R = GetControlRotation().GetNormalized();
    UE_LOG(LogTemp, Display, TEXT("WorldProbe pos=%.2f,%.2f,%.2f yaw=%.2f pitch=%.2f grounded=%d fine=%d"),
        P.X, P.Y, P.Z, R.Yaw, R.Pitch, GetCharacterMovement()->IsMovingOnGround() ? 1 : 0,int(bFineSight));
}

void AStudyCharacter::CaptureFrame()
{
    if (bTrace)
    {
        Builder.TraceState(*this, TEXT("Photo"));
        const auto* ControllerPC=Cast<APlayerController>(GetController());
        if(ControllerPC && ControllerPC->PlayerCameraManager)
        {
            const auto& View=ControllerPC->PlayerCameraManager->GetCameraCacheView();
            const auto Eye=View.Location/6.4;
            UE_LOG(LogTemp,Display,TEXT("ArtCamera frame=%llu room=%d eye=%.6f,%.6f,%.6f yaw=%.5f pitch=%.5f fov=%.3f near=%.5f height=%.6f sky=%d signal=%d"),
                GFrameCounter,int(bHarbor),Eye.X,Eye.Y,Eye.Z,View.Rotation.Yaw,View.Rotation.Pitch,View.FOV,
                View.PerspectiveNearClipPlane/6.4,1730.*BodyScale,bHarbor?int(Night):Builder.DormLight,int(Builder.PortalOpen));
        }
    }
    if(auto* S=Cast<UMarchSession>(GetGameInstance()))S->Still();
}
#endif
