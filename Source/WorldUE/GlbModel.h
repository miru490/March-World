#pragma once

#include "CoreMinimal.h"
#include "ProceduralMeshComponent.h"

// Only value types cross the loading thread boundary. Positions use mm after decode.
class IImageWrapperModule;
namespace MarchGlb
{
struct FImageData
{
    int32 Source=-1;
    int32 AlphaTest=0;
    int32 Width=0,Height=0,WrapS=10497,WrapT=10497;
    bool Color=false,Nearest=false;
    TArray<TArray64<uint8>> Mips;
};
struct FMap
{
    int32 Image=INDEX_NONE;
    FLinearColor ST{0,0,1,1}; // offset, scale
    FLinearColor CS{1,0,0,0}; // cos, sin, texture coordinate set
};
struct FSurface
{
    FMap Maps[5]; // base color, metallic/roughness, normal, ambient occlusion, emissive
    FLinearColor Tint=FLinearColor::White;
    FLinearColor Properties{1,1,0,1};
    FLinearColor Glow=FLinearColor::Black;
    FLinearColor Options{.5f,0,.12f,0};
    int32 Mode=0;
    bool TwoSided=false;
};
struct FPart
{
    int32 Surface=0;
    FProcMeshSection Section;
};
struct FModel
{
    FString Error,Warning;
    TArray<FPart> Parts;
    TArray<FSurface> Surfaces;
    TArray<FImageData> Images;
    FVector SizeMM=FVector::ZeroVector;
    int32 VertexCount=0,TriangleCount=0,Reduced=0;
    int64 RequestedPixels=0,UploadedPixels=0;
    int64 Bytes=0;
    double Seconds=0;
};
using FStop=TSharedRef<TAtomic<bool>,ESPMode::ThreadSafe>;
TSharedPtr<FModel> Decode(const FString& File,const FStop& Stop,IImageWrapperModule& Images,int64 Budget);
}
