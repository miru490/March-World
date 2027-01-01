#pragma once
#include "KeyDesign.h"
class AStudyCharacter;
class UPrimitiveComponent;
struct FKeyImpulse
{
    int32 Peer;
    FVector Point;
    FVector Normal;
    double J;
};
struct FKeyDeck
{
    void Start(UWorld* World, UStaticMesh* Cube, UMaterialInterface* Paint,bool Full);
    void Sample(int64 Step,double Dt,double Wall,int32 Id,const FString& Token,const TArray<FKeyImpulse>& Impacts,bool Sleep,const FVector& Pos,const FQuat& Rotation,const FVector& SizeMM);
    void Update(AStudyCharacter& Player,double Dt);
    static bool InTravel(UWorld* World,const FBox& Box);
    void SeparatingTops(FCollisionQueryParams& Params,double Bottom,const FVector& At,double Radius) const;
    FString Under, Hover;
    bool bNear=false;
    int32 RegisteredCount() const {return Design.Keys.Num();}
private:
    struct FSpring
    {
        double Depth=0, Unloaded=1;
        bool On=false;
    };
    struct FLoad
    {
        int64 Step=0;
        double Dt=0,Wall=0;
        int32 Id=0;
        TArray<int32> Hits;
        TMap<int32,TArray<int32>> Owners;
        TMap<int32,FString> Tokens;
    };
    void Press(AStudyCharacter& Player, const FLoad& Load,int32 Foot);
    FKeyDesign Design;
    TArray<FSpring> Springs;
    TMap<int32,int32> Identity;
    TMap<UPrimitiveComponent*,int32> Caps;
    TArray<FLoad> Queue;
    TMap<FString,TArray<int32>> ByFlight;
    TSet<FString> SeenFlight;
    int64 LastMerged=-1;
    int64 Serial=0;
    double Time=0;
    bool Trace=false;
    void Stand(AStudyCharacter& Player,double Dt);
    bool bStand=false;
    TSharedPtr<class FStudyFlight> Dropping;
    double NextDrop=.35;
    int32 Current=0;
};
