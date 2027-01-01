#pragma once

#include "CoreMinimal.h"

// Axis-aligned fixed wood. Centres become relative in Normalize; dimensions stay in mm.
struct FStudyPlanPart
{
    FIntVector Size = FIntVector::ZeroValue;
    int64 X = 0, Y = 0, Z = 0;
    bool operator==(const FStudyPlanPart& B) const
    {
        return Size == B.Size && X == B.X && Y == B.Y && Z == B.Z;
    }
};

struct FStudyPlan
{
    TArray<FStudyPlanPart> Parts;
    int64 Cost = 0;
    FString Digest;
};

struct FStudyPlanStore
{
    FStudyPlan Slots[3];
    int64 Sequence = 0;
    bool bReadOnly = true;
    FString Message;

    static bool Less(const FStudyPlanPart& A, const FStudyPlanPart& B);
    static bool Normalize(FStudyPlan& Plan, FString& Error);
    bool Save(int32 Slot, const FStudyPlan& Plan, FString& Error);

private:
    friend struct FStudyBuilder;
    void Open(const FString& LockedDirectory, bool bWorldReadOnly);
    FString Directory;
    TArray<uint8> PrimaryBytes;
    bool bPreserveMain = false;
    bool bPreserveBackup = false;
};
