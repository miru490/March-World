#pragma once
#include "CoreMinimal.h"
#include "Engine/GameInstance.h"
#include "MarchSession.generated.h"

// Carries an exclusive session lease, never a second copy of spendable inventory.
UCLASS()
class UMarchSession final: public UGameInstance
{
    GENERATED_BODY()
public:
    TSharedPtr<struct FRoomRecording,ESPMode::ThreadSafe> Recorder;
    // A single non-spatial output can carry room tone across OpenLevel.
    // No actor, world or collision component is retained by the audio callback.
    UPROPERTY(Transient) TObjectPtr<class UListenSynth> SoundBed;
    UPROPERTY(Transient) TObjectPtr<class UAudioComponent> SoundOutput;
    int32 SoundEpoch=0;
    void CloseListener();
    void BeginEvidence(const FString& SessionFolder);
    void EvidenceTick();
    void Still();
    virtual void Shutdown() override;

    FString Folder;
    void* Lease=nullptr;
    bool Loading=false, Crossing=false, RollingBack=false, FailureInjected=false;
    bool TargetStudy=false, SourceStudy=false;
    FString WorldId;
    int32 ProgressSlot=0;
    int64 Serial=0;
    double Asked=0;
    TArray<TArray<uint8>> History;
    TArray<FString> Actions;
    TArray<int32> Affected;
    int32 Cursor=0;
    void ClearTrip();
};
