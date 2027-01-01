#pragma once

#include "CoreMinimal.h"
#include "Engine/GameViewportDelegates.h"
#include "GameFramework/Character.h"
#include "StudyBuilder.h"
#include "SurveyView.h"
#include "StudyCharacter.generated.h"

// Only committed interactions request a cue. The mixer owns sample selection and tuning.
enum class ERoomCue : uint8
{
    Take, Place, Recover, TimberHit, FootDown, WoodDown, SpringUp,
    Pick, Drop, Release, Pin, History, Preview, Count
};

UCLASS()
class AStudyCharacter final : public ACharacter
{
    GENERATED_BODY()

public:
    AStudyCharacter();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void CalcCamera(float DeltaTime, FMinimalViewInfo& OutResult) override;
    virtual void OnJumped_Implementation() override;
    virtual void NotifyJumpApex() override;
    virtual void Landed(const FHitResult& Hit) override;

    double GetBodyScale() const { return BodyScale; }
    bool GrowthBlocked() const { return BlockedTime > 0; }
    bool RetryFailedRecently() const { return FPlatformTime::Seconds() < RetryFailedUntil; }
    double JumpGain() const;
    double StrideGain() const;
    int32 StridePreset() const { return StrideIndex; }
    int32 JumpPreset() const { return TuningIndex; }
    bool Guiding() const { return bGuide; }
    bool OnResumeFrame() const { return ResumeFrame && GFrameCounter==ResumeFrame; }
    bool FrontBlocked() const;
    FVector LogicalPosition() const;
    bool bHarbor=false;
    FString TransitPrompt,LastTest;
    double GateTime=0,HoldSeconds=0;
    int ArrivalSamples=0;
    bool Armed=false;
    void WalkPortal(float Dt);
    bool Painting();
    bool WindowSight(bool Picture,FVector& Intersect,double& Distance) const;
    void ReportPass(const TCHAR* State,const FString& Why) const;
    bool RequestRoom(bool Destination,bool FromMenu,int Slot);
    void AbortArrival(const FString& Why);
    void ResolveArrival(float Dt);
    void SetEnvironment(int Preset);
    void VisualSignal();
    double RevealStart=0;
    bool bMonitorReady=false;
    TSharedPtr<struct FMarchDesktop> Desktop;
    void MonitorLight(int Environment);
    int PreviewLight=-1;
    UPROPERTY(Transient) TObjectPtr<class UListenSynth> Ear;
    TSharedPtr<struct FRoomSession> Session;
    void SoundStart();
    void SoundTick(float Dt);
    void SoundStop();
    void StepReset();
    bool SoundEvent(ERoomCue Cue, FVector SourceMM, const FString& Key, double Strength = 1.);
    void Contact(int Action,FName Floor,double Impact);
    FName GroundName(UPrimitiveComponent* C) const;
    bool bGalleryOK=false;
    bool Night=false;
    void PrepareHarbor();
    void HarborLight(const TCHAR* Why);
    void EndHarbor();
    void HarborCamera();
    class USceneCaptureComponent2D* Reflection(bool Outer);
    void UpdateWater(const FMinimalViewInfo& POV);
    UPROPERTY(Transient) TMap<FName,TObjectPtr<class UMaterialInstanceDynamic>> Surfaces;
    UPROPERTY(Transient) TObjectPtr<class USceneCaptureComponent2D> OuterReflection;
    UPROPERTY(Transient) TObjectPtr<class USceneCaptureComponent2D> InnerReflection;
    int BatchCount=0;
    bool WaterDirty=true;
    FVector MirrorEye=FVector::ZeroVector;
    FRotator MirrorAngle=FRotator::ZeroRotator;
    float MirrorFov=-1;
    uint64 LastReflection=0;
    FSurveyView ExplorerView;
    UPROPERTY(Transient)
    TArray<TObjectPtr<class UStaticMeshComponent>> SurveyParts;
    UPROPERTY(Transient)
    TObjectPtr<class UMaterialInstanceDynamic> SurveyPaint;
    UPROPERTY(Transient)
    TObjectPtr<class UMaterialInstanceDynamic> SurveyFoot;
    // Populated only by the 02-MECH-01 isolated launcher.
    TSharedPtr<struct FMechBench> Mech;
    friend struct FMechBench;
    FStudyBuilder Builder;
    TSharedPtr<struct FRoomUI> UI;
    friend struct FRoomUI;
    friend struct FRoomStudio;

private:
    UPROPERTY()
    TObjectPtr<class UCameraComponent> Eyes;

    double RequestedScale = 0;
    double BodyScale = 1;
    float ResizeInput = 0;
    float BlockedTime = 0;
    bool bGuide = false;
    int32 TuningIndex = 1;
    int32 StrideIndex = 2;
    bool bJumpCarry = false;
    void BuildInput(FKey Key);
    void DesignReleased(FKey Key);
    void ActivationChanged(bool Active);
    friend class AStudyController;
    friend class AStudyGameMode;
    TSet<FKey> DesignDown,StudioKeys;
    double GuardUntil=0;
    bool bModalOnBlur=false;
    bool bInputSuspended=false;
    uint64 ResumeFrame=0;
    void RequestGroundJump();
    void CycleStride();
    void CycleJump();
    void Guide();
    void Approach(float Dt);
    void Resize(float Axis);
    bool Fit(double Ratio) const;
    void ApplySize(double Ratio);
    void StepSize(float Dt);
    void Forward(float Value);
    void Right(float Value);
    void Turn(float Value);
    void Look(float Value);
    void Home();
    TWeakObjectPtr<class UGameViewportClient> WatchedViewport;
    FOnWindowCloseRequested PreviousCloseRequest;
    double RetryFailedUntil = 0;
    uint64 PendingExitFrame = 0;
    bool bClosingWindow = false;
    bool OnWindowClose();
    void ResolveExit();
    void RetrySave();
    void DiscardAndExit();
    void FinishExit();
    void ExitGame();
    UFUNCTION()
    void MovementSample(float Dt, FVector Previous, FVector OldVelocity);

    bool bTrace = false;
    bool bFineSight=false;
#if !UE_BUILD_SHIPPING
    void RecordPose();
    void CaptureFrame();
    void Sample(const TCHAR* Event, double Dt = 0);
    double LastTickTime = 0;
    FTimerHandle ProbeTimer;
    int32 FrameIndex = 0;
#endif
};
