#pragma once

#include "CoreMinimal.h"

// A separate transaction stream protected by the existing study lock. The
// empty sentinel is never accepted as an occupied slot on disk.
struct FStudyPresetStore
{
    FIntVector Values[3] = {FIntVector(0), FIntVector(0), FIntVector(0)};
    bool bReadOnly = true;
    FString Warning;
    int64 Sequence = 0;

    bool Save(int32 Index, FIntVector Value);

private:
    friend struct FStudyBuilder;
    void Open(const FString& LockedDirectory, bool bWorldReadOnly);
    FString Directory;
    TArray<uint8> PrimaryBytes;
    bool bPreserveMain = false;
    bool bPreserveBackup = false;
};
