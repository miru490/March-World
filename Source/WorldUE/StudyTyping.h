#pragma once

#include "CoreMinimal.h"

// The persistent part belongs to one complete world snapshot. Live held keys
// and the result of the most recent physical stroke never survive loading.
struct FStudyTypedLine
{
    static constexpr int32 Limit = 112;
    FString Line;
    bool bSuccess = false, bCaps = false, bNum = true, bScroll = false;

    static const TCHAR* Goal() { return TEXT("march world"); }
    bool Matches() const { return Line.Equals(Goal(), ESearchCase::CaseSensitive); }
    bool IsDefault() const { return Line.IsEmpty() && !bSuccess && !bCaps && bNum && !bScroll; }
    bool operator==(const FStudyTypedLine& Other) const
    {
        return bCaps == Other.bCaps && bNum == Other.bNum && bScroll == Other.bScroll &&
               bSuccess == Other.bSuccess && Line.Equals(Other.Line, ESearchCase::CaseSensitive);
    }
    FString Hex() const;
    bool ParseHex(const FString& Encoded);
};

struct FStudyTyping : FStudyTypedLine
{
    bool bShift = false;
    bool bSavePending = false;
    FString LastKeys, HeldKeys, ReleasedKeys, Feedback;
    double LastTime = 0.;
    // Invoked once per ordered group of physical switch transitions.
    const TCHAR* Advance(const TArray<FString>& Down, const TArray<FString>& Up, bool AllowChange);

private:
    TArray<FString> Held;
};
