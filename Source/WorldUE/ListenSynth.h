#pragma once
#include "CoreMinimal.h"
#include "Sound/SoundWaveProcedural.h"
#include "ListenSynth.generated.h"

UCLASS()
class UListenSynth final : public USoundWaveProcedural
{
    GENERATED_BODY()
public:
    TSharedPtr<struct FListening,ESPMode::ThreadSafe> Mix;
    void Prepare(int32 Seed);
    int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio,int32 Samples) override;
    Audio::EAudioMixerStreamDataFormat::Type GetGeneratedPCMDataFormat() const override
    {
        return Audio::EAudioMixerStreamDataFormat::Float;
    }
};
