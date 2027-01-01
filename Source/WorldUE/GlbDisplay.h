#pragma once
#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "RoomVault.h"

class AStudyCharacter;
struct FRoomUI;
struct FRoomDraw;
class UProceduralMeshComponent;
namespace MarchGlb { struct FModel; }

struct FGlbDisplay
{
    // Only the source path and committed pose are stored by the display vault.
    // No entries in the construction ledger, gameplay save or undo journal.
    struct FItem
    {
        TWeakObjectPtr<UProceduralMeshComponent> Shape;
        TWeakObjectPtr<class UStaticMeshComponent> Shadow;
        FString Name,Note,File;
        FVector SizeMM=FVector::ZeroVector;
        FVector Point=FVector::ZeroVector;
        FRotator Rotation=FRotator::ZeroRotator;
        double Span=0,Offset=0,Lift=0;
        int64 Bytes=0;
        void Floor();
        void Apply() const;
        void Remove();
    };
    explicit FGlbDisplay(FRoomUI& In):UI(In){}
    ~FGlbDisplay();
    void Open(bool Edit);
    void Tick();
    bool Key(FKey K,bool Shift,bool Ctrl);
    void Paint(FRoomDraw& D) const;
    bool Prompt() const {return Typing||ConfirmDelete||SwitchTo>=0;}
    bool Busy() const {return Pick||Task.IsValid()||Restoring||Editing>=0||Draft.Shape.IsValid();}
    bool Unsaved() const {return Layout.Dirty;}
    void Retry();
    void Flush(bool Wait=true);
    int32 Missing() const;
    FString Status() const;
    void Feedback(FRoomDraw& D) const;
    int32 Count() const {return Placed.Num();}
    void Stop();

private:
    FRoomUI& UI;
    struct FJob;
    TSharedPtr<FJob> Task;
    TWeakObjectPtr<class UDirectionalLightComponent> WindowLight;
    bool Dusk=false;
    TArray<FItem> Placed;
    FItem Draft;
    FRoomVault Layout;
    struct FSave;
    TSharedPtr<FSave> Writing;
    bool More=false;
    bool Started=false,Restoring=false,Relinking=false;
    int32 RestoreIndex=0,SwitchTo=-1;
    double ErrorUntil=0;
    FString FilePath,Fault;
    void StartLayout();
    void NextRestore();
    void Restored(bool Success);
    void BeginFile(const FString& File);
    void RepeatPose(const FItem& From);
    void RestoreOriginal();
    bool SaveLayout();
    bool Changed() const;
    void Problem(const FString& Text);
    int32 Editing=INDEX_NONE,Axis=0;
    int64 Resident=0;
    bool Pick=false,Ready=false,Locked=false,Typing=false,ConfirmDelete=false;
    double IgnoreClick=0;
    FString SourceName,Digits,TypingError,LastDir;
    void StartLoad();
    void UpdateLight();
    void Activate(int32 Index);
    void Cancel();
    void Accept();
    bool Spawn(MarchGlb::FModel& Model);
    void ResetPose();
    void Number(FKey K);
};
