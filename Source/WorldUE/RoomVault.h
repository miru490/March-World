#pragma once
#include "CoreMinimal.h"

// Independent small records sharing the session lock, never part of world undo.
struct FRoomVault
{
    FString Directory, Kind, Source;
    int64 Sequence=0;
    TArray<uint8> Committed;
    bool BadMain=false,BadBackup=false,Dirty=false,ReadOnly=false;
    void Open(const FString& LockedDirectory,const FString& Type,TFunctionRef<bool(const FString&)> Decode);
    bool Save(const FString& Text);
    bool Missing() const {return Source==TEXT("New");}
    void Failed(){Dirty=true;}
};
