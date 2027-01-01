#pragma once
#include "CoreMinimal.h"

// Intensities are absolute, RGB is linear. No exposure, fog density or camera overrides.
namespace North
{
    struct FSource { float Power; FLinearColor Color; };
    struct FRoomLight
    {
        int Key;
        const TCHAR* Label;
        FSource Sky;
        FVector Ray; // UE, towards room
        FSource Sun;
        FLinearColor Outside, Glass, Tube;
        float Bounce, BlackScreen, SignalLevel;
        FSource Points[7]; // three tubes, window, entrance, quilt, table bounce
        float Glow, Spill;
    };
    const FLinearColor Cool(.79f,.91f,1), White(1,1,1);
    const FSource Off{0,White};
    const FRoomLight Presets[]={
        {0,TEXT("0  原版"),{.32f,White},{-4890,-1390,-2440},{5.35f,{1,.70f,.44f}},
            {.16f,.235f,.32f},White,White,.025f,.54f,1,
            {{2.45f,Cool},{2.9f,Cool},{2.1f,Cool},{2.75f,{.66f,.86f,1}},{2.6f,Cool},{2.12f,{1,.82f,.68f}},{.95f,Cool}},1.16f,0},
        {5,TEXT("5  清晨"),{.205f,{.66f,.81f,1}},{-1,-.275,-.335},{4.9f,{1,.60f,.32f}},
            {.21f,.29f,.41f},{.90f,1.13f,1.44f},{.091f,.115f,.15f},.018f,.37f,.95f,
            {Off,Off,Off,{2.95f,{.60f,.80f,1}},{1.f,{.61f,.8f,1}},{.81f,{1,.64f,.34f}},{.855f,{1,.814f,.659f}}},1.16f,.11f},
        {6,TEXT("6  晴朗午后"),{.383f,{.91f,.966f,1}},{-1,.062,-.84},{7.7f,{1,.855f,.65f}},
            {.23f,.36f,.52f},{1.33f,1.46f,1.56f},{.189f,.198f,.21f},.03f,.54f,1,
            {Off,Off,Off,{4.3f,{.79f,.91f,1}},{1.9f,{.82f,.92f,1}},{1.01f,{1,.88f,.74f}},{1.23f,{1,.895f,.76f}}},1.16f,.13f},
        {7,TEXT("7  黄昏"),{.142f,{.51f,.65f,1}},{-1,-.325,-.186},{2.07f,{1,.325f,.088f}},
            {.105f,.088f,.11f},{1.13f,.415f,.17f},{.067f,.046f,.048f},.017f,.216f,.91f,
            {Off,Off,Off,{2.24f,{1,.38f,.13f}},{.47f,{.68f,.74f,1}},{.157f,{.64f,.64f,1}},{.498f,{1,.394f,.138f}}},1.32f,.19f},
        {8,TEXT("8  阴雨天"),{.23f,{.53f,.70f,.85f}},{-1,0,-.4},Off,
            {.09f,.137f,.163f},{.406f,.56f,.72f},{.056f,.079f,.097f},.016f,.31f,.928f,
            {Off,Off,Off,{2.65f,{.54f,.772f,.93f}},{.78f,{.68f,.78f,.85f}},{.308f,{.8f,.88f,.96f}},{.46f,{.54f,.74f,.92f}}},1.23f,.13f},
        {9,TEXT("9  深夜"),{.109f,{.705f,.797f,1}},{-1,0,-.4},Off,
            {.014f,.019f,.032f},{.043f,.069f,.119f},{.009f,.011f,.014f},.021f,.212f,.66f,
            {Off,Off,Off,{.46f,{.49f,.646f,1}},{.31f,{1,.717f,.51f}},{.085f,{.77f,.82f,1}},{.107f,{.63f,.76f,1}}},1.83f,2.12f}
    };
    static_assert(UE_ARRAY_COUNT(Presets)==6, "Need all six environments");
    inline const FRoomLight& Preset(int Key)
    {
        for(const auto& P:Presets) if(P.Key==Key) return P;
        checkNoEntry();
        return Presets[0];
    }
}
