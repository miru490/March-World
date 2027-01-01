#pragma once
#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "StudyPlanStore.h"
#include "GlbDisplay.h"
#include "DeskPower.h"
class AStudyCharacter;
class AStudyController;
class AStudyHUD;
class UCanvas;
struct FStudyBuilder;
struct FInputKeyEventArgs;

namespace Room
{
    enum Context : uint32 {
        Bare=1, Plank=2, Kit=4, Take=8, Inspect=16, Reclaim=32, Select=64,
        Transforming=128, Loose=256, Held=512, Measure=1024, Number=2048,
        Walking=2047, Building=Bare|Plank|Kit|Take|Inspect|Reclaim|Select|Transforming, Any=4095
    };
    enum class Page { Play, Bag, Choose, Basic, Shop, Help, Options, Pause, Main, About, Worlds, Light };
    struct Binding
    {
        FString Id, Label, Section, Main, Alt, Default;
        uint32 Mask=0;
        FKey Canonical;
        bool Continuous=false,Favorite=false;
        FString DefaultAlt;
        bool Remapped() const {return Main!=Default || Alt!=DefaultAlt;}
    };
    struct Design
    {
        int32 Id=0;
        FString Name;
        FStudyPlan Plan;
        bool Single() const {return Plan.Parts.Num()==1;}
    };
    struct Shelf
    {
        TArray<Design> Cards;
        int32 Bar[9]{};
        int32 Next=1;
        const Design* Find(int32 Id) const {return Id?Cards.FindByPredicate([=](const Design& A){return A.Id==Id;}):nullptr;}
        int Slot(int Id) const {for(int i=0;i<9;i++)if(Id && Bar[i]==Id)return i+1;return 0;}
    };
    struct Options
    {
        float Sensitivity=1, Fov=86, Scale=1, Alpha=.88f, Volume=.8f;
        FIntPoint Pixels{0,0};
        int32 Window=0,Quality=2,Limit=0;
        bool Vsync=false;
        float Effects=.75f, Ambience=.75f;
        // Local display preferences, independent of the world ledger.
        bool Third=true, LeftShoulder=false;
        int32 Distance=0;
        bool Invert=false, Reverse=false, Gentle=true, SnapHint=true, Help=true, Goal=true, Reticle=true, HUD=true, Fade=true, Mute=false;
    };
}

// The physical switchboard and this input router share no character stream.
struct FRoomUI
{
    AStudyCharacter& P;
    FStudyBuilder& B;
    FGlbDisplay Display;
    FDeskPower Power;
    explicit FRoomUI(AStudyCharacter& Player);
    AStudyController* Controller() const;
    Room::Page Page=Room::Page::Play;
    Room::Options Opt;
    Room::Shelf Bag;
    TSharedPtr<struct FRoomStudio> Studio;
    TArray<Room::Binding> Keys;
    TSet<FKey> Physical;
    TMap<FKey,FKey> Routed;
    int32 Slot=0, InspectId=0;
    int64 InspectSeq=0;
    bool Temp=false, AskRecycle=false, InWorld=false, MenuReady=false, Transition=false;
    FString ItemName;
    struct Edits {FString Values[3];bool Changed[3]{};int At=0;};
    TArray<Edits> Older,Newer;
    void Digits(FKey Key,bool Ctrl);
    FString Chord(FKey Key) const;
    FString GuideText(FString Text) const;
    double LastAction=0, Opened=0;
    bool Equipped() const {return Slot!=0 || Temp || BPlan();}
    bool BPlan() const;
    void Start();
    void Stop();
    void InitKeys();
    void Defaults();
    void ClearInputs();
    void Focus(bool Active);
    void Tick();
    uint32 Context() const;
    bool Input(const FInputKeyEventArgs& E, FKey& Relay);
    FString Hint(const FString& Action) const;
    static FString Pretty(const FString& Key);
    void Act(const Room::Binding& Key);
    void BareHands();
    void Notice(const FString& Text);
    const FString& ProgressDirectory() const;
    int64 WorldSequence() const;
    void Cancel();
    void Choose(int Index);
    void Sample();
    void DropPrompt();
    void Open(Room::Page NewPage);
    void PanelKey(FKey K,bool Press);
    void DrawSlot(struct FRoomDraw&,int,float,float,float,int,bool,bool,bool);
    void Panels(struct FRoomDraw&);
    void Paint(AStudyHUD& Hud,UCanvas* Canvas);
};
