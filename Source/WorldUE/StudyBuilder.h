#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "StudyPresetStore.h"
#include "StudyTyping.h"
#include "StudyPlanStore.h"
#include "WoodAxis.h"

class FStudyFlight;
class AActor;
struct FHitResult;
class AHUD;
class AStudyCharacter;
class UBoxComponent;
class UCanvas;
class UPrimitiveComponent;

// The world and the three designs have independent commits under one write lock.

struct FAssemblyPose
{
    int32 Id=0;
    bool Free=false;
    FVector Center=FVector::ZeroVector;
    FQuat Rotation=FQuat::Identity;
    FString Data()const
    {
        return FString::Printf(TEXT("POSE 1 %d %d %.7f %.7f %.7f %.10f %.10f %.10f %.10f\n"),
            Id,int(Free),Center.X,Center.Y,Center.Z,Rotation.X,Rotation.Y,Rotation.Z,Rotation.W);
    }
};
// Optional edges between existing bodies. Neither endpoint is re-created
// on addition. These can close a linkage or add a bearing to a moving link.
struct FAssemblyEdge
{
    int32 Key=0,Left=0,Right=0;
    FVector A{},B{},N{},M{};
    FString Pack()const
    {
        auto Print=[](const FVector& V){return FString::Printf(TEXT(" %.9f %.9f %.9f"),V.X,V.Y,V.Z);};
        return FString::Printf(TEXT("CROSS 1 %d %d %d"),Key,Left,Right)+Print(A)+Print(B)+Print(N)+Print(M)+TEXT("\n");
    }
    bool Read(const TArray<FString>& X)
    {
        if(X.Num()!=17||X[1]!=TEXT("1")||!LexTryParseString(Key,*X[2])||!LexTryParseString(Left,*X[3])||
            !LexTryParseString(Right,*X[4])||Left==Right||Left<1||Right<1||Key<1)return false;
        int I=5;
        for(auto* V:{&A,&B,&N,&M})for(int J=0;J<3;++J)
            if(!LexTryParseString((*V)[J],*X[I++])||!FMath::IsFinite((*V)[J])||FMath::Abs((*V)[J])>60000.)return false;
        return N.IsNormalized()&&M.IsNormalized();
    }
    bool In(int Id)const{return Id==Left||Id==Right;}
};


struct FAssemblyState
{
    TArray<FAssemblyEdge> Extra;
    TArray<int32> Opened;
    TArray<FAssemblyPose> Nodes;
    TArray<FIntPoint> Bonds;
    FString Pack()const
    {
        FString S;
        for(auto& P:Nodes)S+=P.Data();
        for(const auto& E:Extra)S+=E.Pack();
        for(auto K:Opened)S+=FString::Printf(TEXT("OPEN 1 %d\n"),K);
        for(auto B:Bonds)S+=FString::Printf(TEXT("BOND 1 %d %d\n"),B.X,B.Y);
        return S;
    }
    bool Read(const TArray<FString>& V)
    {
        if(V.Num()&&V[0]==TEXT("CROSS"))
        {
            FAssemblyEdge Edge;
            if(!Edge.Read(V)||Extra.ContainsByPredicate([&](const auto& X){return X.Key==Edge.Key;}))return false;
            Extra.Add(Edge);return true;
        }
        if(V.Num()==3&&V[0]==TEXT("OPEN")&&V[1]==TEXT("1"))
        {
            int Id=0;if(!LexTryParseString(Id,*V[2])||Id<=0||Opened.Contains(Id))return false;
            Opened.Add(Id);return true;
        }
        if(V.Num()==4&&V[0]==TEXT("BOND")&&V[1]==TEXT("1"))
        {
            FIntPoint Pair;
            if(!LexTryParseString(Pair.X,*V[2])||!LexTryParseString(Pair.Y,*V[3])||Pair.X<=0||Pair.Y<=Pair.X||Bonds.Contains(Pair))return false;
            Bonds.Add(Pair);return true;
        }
        if(V.Num()!=11||V[0]!=TEXT("POSE")||V[1]!=TEXT("1"))return false;
        FAssemblyPose P;
        if(!LexTryParseString(P.Id,*V[2])||P.Id<=0||Nodes.ContainsByPredicate([&](auto& R){return R.Id==P.Id;}))return false;
        if(V[3]!=TEXT("0")&&V[3]!=TEXT("1"))return false;
        P.Free=V[3]==TEXT("1");
        double* D[]={&P.Center.X,&P.Center.Y,&P.Center.Z,&P.Rotation.X,&P.Rotation.Y,&P.Rotation.Z,&P.Rotation.W};
        for(int I=0;I<7;++I)if(!LexTryParseString(*D[I],*V[4+I])||!FMath::IsFinite(*D[I])||FMath::Abs(*D[I])>60000.)return false;
        if(FMath::Abs(P.Rotation.SizeSquared()-1.)>.000001)return false;
        P.Rotation.Normalize();Nodes.Add(P);return true;
    }
};
class UPhysicsConstraintComponent;
struct FRoomDraw;


struct FStudyBuilder
{

    TArray<FAssemblyEdge> CrossPins;
    TSet<int32> Severed;
    int JointAxis=2;
    int32 SelectedPin=0,PendingCut=0;
    TArray<int32> FrameEdges(int Id)const;
    bool BuildCross(int A,int B,int Normal,FString& Why);
    void CutBranch(AStudyCharacter& P,int Id);
    void ReleaseUnsupported(AStudyCharacter& P);
    FAssemblyState RemoteFrame;
    TSet<int32> FrameMembers,Unbolted;
    TArray<FIntPoint> Bonds;
    TArray<TWeakObjectPtr<UPhysicsConstraintComponent>> Fasteners;
    TMap<int32,TWeakObjectPtr<UPhysicsConstraintComponent>> Vises;
    int32 FrameTarget=0,Marked=0,GripId=0;
    FVector GripGoal=FVector::ZeroVector,FrameHandLocal=FVector::ZeroVector;
    bool PanelMode=false,FramePending=false;
    double LastFrameSave=0.;
    FString PanelText;
    bool InRig(int32 Id)const{return FrameMembers.Contains(Id)||Vises.Contains(Id);}
    bool ActiveSupport(int32 Id)const{return Articulated(Id)||Unbolted.Contains(Id)||Released.Contains(Id);}
    FAssemblyState FrameState(bool Remote)const;
    bool ApplyFrame(AStudyCharacter& P,const FAssemblyState& State,FString& Why);
    void SetFrameBody(AStudyCharacter& P,int Id,bool Free);
    bool FrameInput(AStudyCharacter& P,FKey Key,bool Ctrl=false,bool Shift=false);
    void ChangeFrame(AStudyCharacter& P,int Id,bool Free);
    void DrawFrame(FRoomDraw& D)const;
    bool RefreshBonds(AStudyCharacter& P);
    void FrameTick(AStudyCharacter& P);
    void SaveFrame(AStudyCharacter& P);
    void SetVise(AStudyCharacter& P,int Id,bool Pin);
    TSet<int32> LinkedFrame(int Id,bool ThroughJoints)const;


    friend struct FRoomUI;
    friend struct FWoodPivot;
    friend struct FRoomWire;
    // A selector never owns the lifetime of an active piece.
    TMap<int32,TSharedPtr<struct FWoodPivot>> Hinges;
    TMap<int32,TSharedPtr<FStudyFlight>> Released;
    TArray<FWoodAxis> RemoteAxes;
    TArray<int32> RemoteFree;
    TMap<int32,FBox> LastBodies;
    TArray<FWoodAxis> Axes() const;
    TArray<int32> FreeIds() const;
    FWoodPivot* ByWood(int32 Id) const;
    int32 NextLink=1;
    int32 AxisFocus=0,Highlighted=0,ArmedLink=0;
    TArray<int32> Incident(int32 Id) const;
    FWoodPivot* OnBoard(int32 Id,int32 Except=0) const;
    bool Articulated(int32 Id) const {return OnBoard(Id)!=nullptr;}
    int32 BoardCount()const;
    void ClearAxisPick();
    bool RouteAxis(AStudyCharacter& Player,const FString& Id);
    bool OnSpindle(int32 Id) const;
    FString ClipError(const FWoodAxis& A)const;
    bool JointRootOK(const FWoodAxis& A,const FWoodAxis& Root)const;
    bool Mobile(int32 Id) const {return Articulated(Id)||Released.Contains(Id)||OnSpindle(Id)||Unbolted.Contains(Id);}
    bool BusyWood(int32 Id) const {return Released.Contains(Id)||ByWood(Id)!=nullptr||InRig(Id);}
    bool InUseSelection() const;
    void AimHinge(AStudyCharacter& Player);
    void UpdateGroup(AStudyCharacter& Player);
    void WakeNear(const FBox& Old,int32 From);
    bool ClearLive(const FBox& Area,int32 Except=0) const;
    bool Park(AStudyCharacter& Player);
    bool ResumeFree(AStudyCharacter& Player,int32 Id);
    bool ActivateFree(AStudyCharacter& Player,int32 Id);
    void EndFree();
    void SquareHeld(AStudyCharacter& Player);
    TMap<int32,FQuat> PreviousPose;
    TSet<int32> WakeVisited;
    uint64 WakeFrame=0;
    bool SyncHinges(AStudyCharacter& Player,const TArray<FWoodAxis>& Goal,FString& Error,bool Load=false);
    TSharedPtr<struct FWoodPivot> PivotTool;
    friend struct FGlbDisplay;
    friend class AStudyCharacter;
    friend struct FRoomStudio;
    FStudyTyping Typing;
    void TypeStep(AStudyCharacter& Player, int64 Step, const TArray<FString>& Down, const TArray<FString>& Up, const FString& Source);
    void PollKeyContacts();
    #include "StudyMeasure.inl"
    FString FocusLine() const;
    FString ActionLine() const;
    int32 SurfaceAxis=-1, SurfaceSign=0, PlaceConflict=0;
    FStudyPresetStore Presets;
    FStudyPlanStore Plans;
    int32 PlanSlot = 0;
    static constexpr int32 Temporary = -1;
    FStudyPlan Clipboard;
    const FStudyPlan& CurrentPlan() const
    {
        if (PlanSlot==Temporary) return Clipboard;
        check(PlanSlot>=7 && PlanSlot<=9);
        return Plans.Slots[PlanSlot-7];
    }
    bool bNumber=false, NumberChanged[3]{};
    int32 NumberAxis=0;
    FString NumberStart[3],NumberText[3],NumberError;
    void NumberKey(AStudyCharacter& Player,FKey Key);
    void CloseNumber(const TCHAR* Why);
    bool bPlanSnap = false;
    FString PlanExtent;
    int32 Turn = 0;
    int32 PivotId() const { return AnchorId; }
    int64 Shift[3]{};
    FIntPoint Align{0,0}, Reference{0,0}, Conflict{0,0};
    TArray<FStudyPlanPart> Oriented;
    FString TransformInfo() const;
    FString ConflictLabel() const;
    FString EdgeLabel() const;
    void ResetTransform();
    int32 FootId() const;
    void EndPlan(AStudyCharacter& Player, const TCHAR* Why);
    static FString Dimensions(FIntVector V);
    FString DesignMessage, DesignDetail;
    bool bDesignError = false;
    int32 SelectedSlot = 0;
    void CancelDesign(AStudyCharacter& Player, const TCHAR* Why);
    const FString& CircuitWorldId() const {return WorldId;}
    bool LockedQA() const { return bQA && WriteLock!=nullptr; }
    bool Leased() const { return WriteLock!=nullptr && (bPlayerProfile||bQA); }
    bool PlayerProfile() const {return bPlayerProfile&&Leased();}
    int OpenVehicle(AStudyCharacter& Player);
    bool RetireVehicle(AStudyCharacter& Player,int Slot);
    bool IsLoose() const { return LooseId != 0; }
    bool ReturnLoose(AStudyCharacter& Player);
    void ShutdownFlight();
    bool IsHolding() const;
    UBoxComponent* HeldPrism() const;
    void CarryFocus(bool Active);
    FString LooseHint, LiftLine, GripLine;
    bool bGripReady=false, GentleEnabled=true;
    // The guide is a view of the current action. It never changes a candidate.
    mutable int32 HelpDock=-1;
    bool StuckAtContact() const { return ContactWatch.Hint; }
    bool LiveHand() const { return !bCarryPaused && bHandChecked; }
    bool PausedCarry() const { return bCarryPaused; }
    bool ClickGuard() const { return FPlatformTime::Seconds()<IgnoreClickUntil; }
    void Framing(AHUD& HUD,FVector4& Body,FVector4& Mark) const;
    FString LandingLine() const{return Landing.Id?Landing.Line:FString();}
    bool LandingSafe() const{return Landing.Risk==TEXT("Safe");}
    bool bPinReady = false;
    int32 LooseId = 0;
    void OpenWorld(AStudyCharacter& Player);
    struct FWorldChoice
    {
        int Slot=0, Count=0;
        int64 Seq=0, Stock=0;
        bool Valid=false,Harbor=false,Vehicle=false;
        FDateTime Time;
        FString Label;
    };
    TArray<FWorldChoice> Worlds;
    int FreeSlot=0,CurrentSlot=0;
    bool bSessionLease=false,SavedRoom=false;
    int64 AwayMM3=0;
    void Summary(AStudyCharacter& Player,const TCHAR* Tag) const;
    void GalleryReview(AStudyCharacter& Player) const;
    bool VerifyDestination(AStudyCharacter& Player,bool ToStudy,FString& Why) const;
    FString Prefix=TEXT("Study");
    void ScanWorlds(AStudyCharacter& Player);
    void EnterWorld(AStudyCharacter& Player,int Slot);
    bool bExplicitSave=false;
    void SaveNow(AStudyCharacter& Player);

    void ReleaseWorld();
    void RetrySave(AStudyCharacter& Player);
    bool bDirty = false, bExitPrompt = false, bReadOnly = false;
    FString SaveMessage;
    double SaveUntil = 0;
    // Legacy blueprint envelope limit, independent of supply. Never a funded balance.
    static constexpr int64 StartMM3 = 1000000000LL;
    bool bActive = false, bCanPlace = false, bCanRecycle = false, bSnap = true;
    FIntVector SizeMM{100, 50, 10};
    int32 Axis = 0, StepMM = 10, Count = 0;
    int32 DormLight=0;
    bool StudyNight=false,PortalOpen=false;
    int64 BalanceMM3 = 0;
    uint64 Removed=0, ScenePick=0, SceneAim=0;
    bool bWholeChair=false, BlockSceneEnter=false;
    int32 WholeIndex=-1;
    FString ErrorHit;
    TArray<TPair<TWeakObjectPtr<class UMaterialInstanceDynamic>, FLinearColor>> WarningPaint;
    void ClearWarning();
    void ShowRejected(int32 Id);
    bool SuppressPlacement() const{return !ErrorHit.IsEmpty() && !Notice.IsEmpty() && (SceneHit==ErrorHit || (TargetId && ErrorHit==TEXT("wood")));}
    FString SceneHint, SceneHit, PickHit;
    int64 PickSequence=0;
    TWeakObjectPtr<class UWorld> DormWorld;
    void ClearScenePreview();
    void SightHint(bool Fine){Message(Fine?TEXT("精细瞄准   I / O 与翻页键每次 0.1°"):TEXT("常规瞄准   每次 1°"));}
    int32 WoodUnder(UPrimitiveComponent*) const;
    // Dorm wiring only borrows the real hit surface and clearance policy.
    // It never manufactures a wood ID or edits the wood ledger.
    bool WireSurface(const FHitResult& Hit,FBox& Surface,int32& Timber) const;
    const TCHAR* WireSite(const AStudyCharacter& Player,const FBox& Bounds,const AActor* Ignore,
        bool CheckPlayer,bool& Rooted,int32& Timber) const;
    void WireObstacles(TArray<FBox>& Fixed) const;
    // Nonzero components align one pair of parallel edges on the current face.
    FIntVector Flush = FIntVector::ZeroValue;
    bool Aligning() const { return Flush != FIntVector::ZeroValue; }
    void DropEdges() { Flush = FIntVector::ZeroValue; }
    int32 Face = -1;
    int32 FaceSign = 0;
    bool bCatalog = false;
    struct FCard
    {
        FBox Bounds{ForceInit};
        int64 Cost=0;
        int32 N=0,Copies=0;
        FString Dims,Limit;
    };
    FCard Card(int32 Slot) const;
    void ShowLibrary(bool Open);
    int32 FreeCount() const {return MaxPieces-Count-Away.Num();}
    bool ChoosingSlot() const {return Prompt!=EPrompt::Idle;}
    void FadeNotice(float Dt){NoticeTime-=Dt;if(NoticeTime<=0){Notice.Reset();if(!ErrorHit.IsEmpty())ClearWarning();}}
    FString Status, Target, Notice;
    FString Reason;
    FVector HitPoint = FVector::ZeroVector, AnchorPoint = FVector::ZeroVector;
    double HitDistanceMM = -1, AnchorDistanceMM = -1, ReachMM = 0;
    int32 AimId() const { return TargetId; }
    void TraceState(const AStudyCharacter& Player, const TCHAR* Event) const;
    void Close(AStudyCharacter& Player, const TCHAR* Why);
    int64 CostMM3() const { return int64(SizeMM.X) * SizeMM.Y * SizeMM.Z; }
    static FString Volume(int64 MM3);
    FString NextEdit(bool Redo) const;
    void Recall(AStudyCharacter&,bool Redo);
    bool Abandon(AStudyCharacter&);
    void OnKey(AStudyCharacter& Player, FKey Key);
    void Update(AStudyCharacter& Player, float Dt);
    void DrawPreview(AHUD& HUD, UCanvas* Canvas) const;
    bool bSelecting = false, bMoving = false, bValidMove = false;
    int32 MoveAxis = 0, MoveStep = 100;
    FIntVector Offset = FIntVector::ZeroValue;
    TSet<int32> Selection;
    int32 GroupOf(int32 Id) const;
    int32 SelectedGroup() const;
    int64 SelectedVolume() const;
    FString MoveReason, MoveHint;
    void LeaveSelection(AStudyCharacter& Player, const TCHAR* Why);
    bool bSelectionResumed=false;
    void PauseSelection(AStudyCharacter& Player);
    void TraceFocus(const TCHAR* Phase, FKey Key=FKey(), int32 Edge=-1) const;

private:
    bool HandlePlan(AStudyCharacter& Player, FKey Key);
    void RefreshPlan(AStudyCharacter& Player, bool bForce);
    void CheckPlan(AStudyCharacter& Player);
    bool InstallPlan(AStudyCharacter& Player);
    void PlanLog(AStudyCharacter& Player, int32 Slot, const TCHAR* Action, const FString& Result,
        double Start, int64 Before, int32 OldId, int32 OldGroup);
    FStudyPlanPart PlanMember(int32 Id) const;
    bool bPlanFresh = false;
    FVector PlanEye = FVector::ZeroVector, PlanDir = FVector::ZeroVector;
    double PlanScale = 0;
    TArray<FBox> PlanBoxes;
    enum class EPrompt : uint8 { Idle, SavePick, ClearPick, Overwrite, Clear };
    EPrompt Prompt = EPrompt::Idle;
    double DesignUntil = 0;
    void ExpireDesign(AStudyCharacter& Player);
    bool HandleDesign(AStudyCharacter& Player, FKey Key);
    void DesignFeedback(FString Text, FString Detail = FString(), bool Error = false);
    void LogDesign(const AStudyCharacter& Player, const FString& Key, int32 Slot, EPrompt Prior,
        const TCHAR* Result, int32 Sample, FIntVector Before, const FString& Old) const;
    struct FPart
    {
        int32 Group = 0;
        TWeakObjectPtr<UBoxComponent> Body;
        FBox Box{ForceInit};
        FIntVector Size{0,0,0};
        int64 VolumeMM3 = 0;
        bool bFoundation = false;
        TArray<int32> Neighbours;
    };
    struct FVersion { TArray<uint8> Logical; FString Title; int32 Affected=0; };
    TArray<FVersion> Journal;
    int32 Cursor=0,PendingCursor=-1,PendingCount=0;
    FString PendingTitle;
    const TCHAR* HistoryIntent() const {return PendingCursor<0?TEXT("Edit"):PendingCursor>Cursor?TEXT("Redo"):TEXT("Undo");}
    void HistoryTrace(const TCHAR*,const FString&,int32,int32) const;
    void SealHistory();
    bool SwitchWorld(AStudyCharacter&,int32,FString&);
    bool TouchesPlayer(const AStudyCharacter&,const FBox&) const;
    TMap<int32, FPart> Parts,Away;
    TSharedPtr<FStudyFlight> Flight;
    FBox OriginBox{ForceInit}, PinBox{ForceInit};
    FIntVector PinSize = FIntVector::ZeroValue;
    double Correction = 0.;
    int32 WouldLose(int32 Id) const;
    void ToggleFixed(AStudyCharacter& Player);
    void RefreshLoose(AStudyCharacter& Player);
    struct FLanding
    {
        uint64 Frame=0;
        int32 Id=0,Support=0,Item=-1;
        FVector Center=FVector::ZeroVector, Half=FVector::ZeroVector, Foot=FVector::ZeroVector;
        FVector Predicted=FVector::ZeroVector, Shift=FVector::ZeroVector, Extent=FVector::ZeroVector;
        FQuat Rotation=FQuat::Identity, Upright=FQuat::Identity;
        FBox Base=FBox(ForceInit);
        TWeakObjectPtr<UPrimitiveComponent> Surface;
        double Gap=0.,Angle=0.,Offset=0.,Cost=0.;
        bool Plane=false,Aligned=false,CanSettle=false,Room=false;
        FString Risk=TEXT("Unknown"),Phase=TEXT("Free"),Line=TEXT("路径不明，换个位置再放");
    };
    // This state only lives for one uninterrupted hold on one support.
    struct FSetDown
    {
        FVector Intent=FVector::ZeroVector,Direction=FVector::ZeroVector,Start=FVector::ZeroVector,End=FVector::ZeroVector;
        FQuat From=FQuat::Identity,To=FQuat::Identity;
        double Time=0.,Stayed=0.,Progress=0.;
        uint64 Stamp=0;
        int32 Samples=0,Item=-1,Id=0;
        TWeakObjectPtr<UPrimitiveComponent> Surface;
        bool Locked=false;
    } SetDown;
    void TrySetDown(AStudyCharacter&,UBoxComponent*,const FVector&);
    bool ClearArc(AStudyCharacter&,UBoxComponent*,FVector,FQuat,FVector,FQuat) const;
    bool SameIntent(FVector) const;
    bool ApproachesHome(const FBox&) const;
    // Records a sustained, immobile obstruction. No velocity, collision,
    // orientation or transform is changed in response.
    struct FContactWatch
    {
        TWeakObjectPtr<UPrimitiveComponent> Surface;
        FVector Position=FVector::ZeroVector,Goal=FVector::ZeroVector;
        int32 Item=-1,Frames=0;
        uint64 Stamp=0;
        double Clock=0.,Elapsed=0.;
        bool Trying=false,Hint=false;
    } ContactWatch;
    void ObserveBlock(const FHitResult& Hit,FVector Position,FVector Goal,bool Blocked);
    bool bHandChecked=false;
    FLanding Landing;
    mutable FLanding LastOutline;
    FLanding TraceLanding(AStudyCharacter&,UBoxComponent*) const;
    void DrawLanding(AHUD&,UCanvas*) const;
    void ForgetLanding(){ ContactWatch=FContactWatch(); HelpDock=-1; SetDown=FSetDown(); Landing=FLanding(); LastOutline=FLanding(); }
    struct FGrip
    {
        FString Code=TEXT("Invalid"),Hint=TEXT("未找到木件");
        FVector Point=FVector::ZeroVector;
        UPrimitiveComponent* First=nullptr;
        int32 Aim=0,Item=-1;
        double Hit=-1.,Farthest=0.,Radius=0.;
    };
    FGrip TestGrip(AStudyCharacter&, UBoxComponent*) const;
    FString ReleaseCheck(AStudyCharacter&,int32,FString&,bool) const;
    void ShowLift(AStudyCharacter&);
    mutable int32 LiftChecked=0,LiftLost=0;
    mutable int64 LiftSequence=-1;
    void PickUp(AStudyCharacter& Player);
    bool PutDown(AStudyCharacter& Player, const TCHAR* Why);
    void FollowHand(AStudyCharacter& Player);
    bool bCarryPaused = false;
    double IgnoreClickUntil = 0.;
    FVector LastCapsule = FVector::ZeroVector;
    FQuat HandRotation = FQuat::Identity;
    void ChangeLog(AStudyCharacter& Player,const TCHAR* Action,const FString& Result,int32 Id);
    FString PinLayout(AStudyCharacter& Player,FVector Position,FQuat Rotation,double Surface,bool HasSupport);
    bool RestoreBody(AStudyCharacter& Player,bool Cancel);
    void PinChecks(AStudyCharacter& Player);
    bool Inject(const TCHAR* File) const;
    int32 NextGroup = 1;

    bool bQA = false;
    bool bPlayerProfile = false;
    FVector Origin = FVector::ZeroVector, MoveEye = FVector::ZeroVector;
    int32 AnchorId = 0;
    double FromMM = -1, ToMM = -1, LastReach = -1;
    bool bPreviewFresh = false;
    TMap<int32,FPart> Candidate;
    const TCHAR* ModeName() const;
    FString SelectionText() const;
    void SelectInput(AStudyCharacter& Player, FKey Key);
    void EndPreview();
    FBox EnvelopeBox{ForceInit}, Guides[2]{FBox(ForceInit),FBox(ForceInit)};
    int64 Manual[3]{};
    FVector Pivot = FVector::ZeroVector, Destination = FVector::ZeroVector, RawFoot = FVector::ZeroVector;
    void Orient(const TArray<FStudyPlanPart>& Source);
    void FitEnvelope(const FVector& Base);
    FBox Transformed(int32 Index, const FVector& Base) const;
    void RefreshMove(AStudyCharacter& Player, bool bForce);
    FString CheckMove(AStudyCharacter& Player);
    bool ReplaceMoved(AStudyCharacter& Player);
    void MoveRecord(AStudyCharacter& Player, const FString& Key, const TCHAR* Action, const FString& Result,
        const FString& Prior, int32 Aim, double Start);
    static constexpr int32 MaxPieces = 4096;
    void ProbeContacts(AStudyCharacter& Player) const;
    bool ValidateLayout(AStudyCharacter& Player, TMap<int32, FPart>& Layout, FString& Error, FIntPoint* Issue = nullptr, uint64 CandidateMask = MAX_uint64,int RoomOverride=-1) const;
    bool SceneOK(const AStudyCharacter& Player) const;
    bool ValidateScene(AStudyCharacter&,TMap<int32,FPart>&,uint64,bool,FString&) const;
    void ApplyScene(AStudyCharacter&,uint64);
    void SceneAction(AStudyCharacter&,FKey);
    void SeeScene(AStudyCharacter&,UPrimitiveComponent*);
    bool InstallLayout(AStudyCharacter& Player, TMap<int32, FPart>& Layout, FString& Error);
    FString WorldId, WorldDirectory, ActiveSource;
    int64 Sequence = 0;
    void* WriteLock = nullptr;
    TArray<uint8> CommittedBytes;
    bool bPreserveMain = false, bPreserveBackup = false;
    void Commit(AStudyCharacter& Player,const TCHAR* Operation=TEXT("编辑"),int32 Affected=1);
    TMap<TWeakObjectPtr<UPrimitiveComponent>, int32> Ids;
    int32 NextId = 1, TargetId = 0, CheckedId = 0;
    bool bFirst = true, bFoundation = false, bCachedRemoval = false;
    double Near = 1;
    float NoticeTime = 0;
    int32 Serial = 0;
    FVector Eye = FVector::ZeroVector, Forward = FVector::ForwardVector;
    FBox Preview{ForceInit};
    void FitToPlayer(double Scale);
    void Message(const FString& Text);
    bool SupportedWithout(int32 Excluded) const;
    bool StableGraph(const TMap<int32,FPart>& Layout,const TArray<FWoodAxis>& Links,const TArray<int32>& Unfixed,int32 Remove=0,FIntPoint* Issue=nullptr) const;
    bool MountCompatible(const TMap<int32,FPart>& Layout,const FWoodAxis& Link)const;
    int32 Place(AStudyCharacter& Player);
    bool Recycle();
    int64 Measure() const;
    void Record(const AStudyCharacter& Player, const TCHAR* Action, const FString& Result,
        int32 Id, FIntVector Size, const FBox& Bounds, int64 Before, int32 PriorCount);
    void Audit() const;
};

