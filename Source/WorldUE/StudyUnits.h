#pragma once

#include "CoreMinimal.h"

// All design coordinates are centimetres. This conversion is fixed for the entire level.
// At 64 UU/cm the engine's 2.15 UU walking offset is 0.336 mm in the study.
namespace StudyUnits
{
    inline constexpr double UUPerCm = 64.;
    inline constexpr int64 NanometresPerMM = 1000000;
    inline int64 ToNanometres(double UU)
    {
        return FMath::RoundToInt64(UU * NanometresPerMM / (UUPerCm / 10.));
    }
    inline constexpr double Gravity = -980. * UUPerCm;
    inline constexpr double TerminalSpeed = 4000. * UUPerCm;
}
