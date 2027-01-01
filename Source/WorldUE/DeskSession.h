#pragma once
#include "DeskPower.h"
#include "WoodAxis.h"
#include "DeskCircuit.h"
#include "RoomVault.h"
#include "Async/Future.h"

struct FDeskStage;
struct FDeskSession
{
    // Local X goes right, Y runs from the shelf toward the aisle. Top is
    // eleven millimetres above the two neighbouring mats on NLDesk.top.
    static FVector Origin(){return FVector(625.,-980.,775.);}
    static FVector Point(double X,double Y,double Z=0.){return (Origin()+FVector(X,Y,Z))*6.4;}
    FRoomUI& UI;
    DeskCircuit::Tray Box;
    DeskCircuit::Supply State;
    FRoomVault Vault;
    TFuture<FRoomVault> Pending;
    bool Again=false;
    TSharedPtr<FDeskStage> Art;
    TSharedPtr<struct FRoomWire> Wire;
    bool Opened=false, Stowed=false, Overlay=true, Inspect=false, PointerValid=true;
    double SettleUntil=0.;
    int X=5,Y=3;
    FIntPoint Grip=FIntPoint::ZeroValue;
    FVector2D LastPixel=FVector2D(-1,-1);
    int Hover=-1;
    FString Note;
    double NoteUntil=0;
    bool Trouble=false;
    struct Target
    {
        int Code;
        FBox2D Rect;
    };
    TArray<Target> Targets;
    float Unit=1.f;
    explicit FDeskSession(FRoomUI& In):UI(In){}
    void Begin();
    void Save();
    void Flush(bool Wait);
    void Changed(const TCHAR* Event,bool Persist);
    void EndEdit(bool PackAway);
    void Log(const TCHAR* Event) const;
    void Message(const FString& Text,bool Bad=false);
    void Input(FKey K,bool Ctrl,bool Shift);
    void Select(int Kind);
    void Click();
    void Cancel();
    void ReturnPiece();
    void Command(int Code);
    void Aim(bool Force);
    void Draw(FRoomDraw& D);
    void ShowCursor(bool Show);
    void Render();
    void Remove();
    void Ghost();
    void AnimateIndicators();
    void Play(bool Put);
    int CX() const {return X-Grip.X;}
    int CY() const {return Y-Grip.Y;}
};

// R2 room tool. This is not a separate view or editor pawn. Both modes
// share the same physical kit and one atomic snapshot per QA world.
struct FWireStage;
class UPrimitiveComponent;
class AActor;
struct FRoomWire
{
    using Layout=FreeCircuit::Layout;
    using Pose=FreeCircuit::Pose;
    using Solid=DeskCircuit::Solid;
    FDeskSession& Parent;
    FRoomUI& UI;
    TSharedPtr<FWireStage> Stage;
    // MOTOR-01. Copper parts live with the circuit snapshot, shaft references
    // live with the wood journal. A running motor always needs both.
    using Arm=FreeCircuit::Armature;
    struct DriveLive
    {
        int Field=0,Brush=0,Leads=0,Hits=0;
        FreeCircuit::BrushState Switch;
        double Angle=0.,Unwrapped=0.,Speed=0.,Electro=0.,Drag=0.,Inertia=0.,Still=0.;
        bool Initial=false,Fault=false;
        TWeakObjectPtr<UBoxComponent> Axle;
        TArray<TWeakObjectPtr<USceneComponent>> Deco;
        TWeakObjectPtr<USceneComponent> Cable[4], Pad[4];
        TWeakObjectPtr<UBoxComponent> Seat;
        Arm Drawn;
        uint64 Last=0;
    };
    TMap<int32,DriveLive> Drives;
    bool Winding=false;
    int DriveId=0,StepPart=0,Terminal=0,ContactId=-1,OutputId=0;
    Arm Proposal;
    FTimberClip Clip;
    int SocketFace=3,Lean=0,Twist=0;
    double LeadDistance(const Arm& M,int J)const;
    FVector TerminalPoint(const Arm& M,int J)const;
    int Dial=0,AnchorWood=0,ArmIndex=0;
    bool SetInstalled=false,FirstPick=true;
    void ChooseClip(int Delta,bool Installed);
    void ChooseAnchor(int Next);
    void FitWood(bool Remove);
    bool FitsDrive(const Arm& M)const;
    bool LeadsFit(const Arm& M,const Layout& To)const;
    void PickDrive(bool Next);
    void SetStep(int N);
    void TurnDial(int Delta);
    void Work(bool Remove);
    bool DriveKey(FKey K,bool Ctrl,bool Shift);
    void StepDrives(double Dt);
    void SyncSeats();
    TMap<int32,FString> SeatMass;
    void ShowMotor(FRoomDraw& D)const;
    void DrawHardware(const Arm& M,DriveLive& V,UBoxComponent* Body,UBoxComponent* Stand);
    void ResetHardware(DriveLive& V);
    void DropDrives();
    void SyncRotor(const Arm& M,DriveLive& V,UBoxComponent* Body);


    Layout L;
    bool Plate(int Key,FBox& Box)const;
    int PlacementHost=0;
    FTransform CarryMap(int Key)const;
    FTransform Transport(int I)const;
    FVector SiteMM(int I)const{return Transport(I).TransformPosition(MM(L.Nodes[I]));}
    DeskCircuit::Supply SolveLive(const Layout& Live)const;
    DeskCircuit::Supply Supply;
    TArray<Layout> Undo,Redo;
    bool Active=false,Pin=false,Zoom=false,Scan=false;
    bool HandRail=false,Sliding=false;
    Layout BeforePush;
    int Goal=0,Replay=0;
    FreeCircuit::RailStep Motor;
    FreeCircuit::Glide Coast;
    bool Passive=false;
    struct FImpact
    {
        TWeakObjectPtr<UBoxComponent> Blade;
        TWeakObjectPtr<UPrimitiveComponent> Metal;
        int Wood=0,Part=0;
        uint64 Frame=0;
        FString World;
        double Velocity=0.;
        FVector Center=FVector::ZeroVector;
    };
    TMap<int64,FImpact> Impacts;
    struct FGuideMotion
    {
        Layout Before;
        int Stop=0,History=0,Wood=0;
        bool Moving=false,Return=false,Contact=false;
        double Velocity=0.,Residual=0.;
        FreeCircuit::RailStep HandStep;
        FreeCircuit::Glide FreeStep;
        TWeakObjectPtr<UBoxComponent> Blade;
    };
    TMap<int,FGuideMotion> GuideMotion;
    TSet<int> ButtonsDown;
    bool ControlGuide(FKey K,bool Press,bool Assign=false);
    void ReturnGuides();
    void FrameCamera(FVector& At,double& Span)const;
    void FocusGuide(int I);
    bool SampleAt(int Id,FWireContact& Output)const;
    void ConsumeRail();
    TWeakObjectPtr<UBoxComponent> ImpactBlade;
    int ImpactWood=0;
    struct FLineLink
    {
        int Base=0,EndId=0,Kind=2,Stiff=2,PostId=0;
        FVector A=FVector::ZeroVector,B=FVector::ZeroVector;
        double Rest=0.;
        bool Rail() const{return EndId<0;}
    };
    TArray<FLineLink> Lines,PreviousLines,NextLines;
    bool Rigging=false,HaveUndo=false,HaveRedo=false,Returning=false;
    int Index=0;
    FLineLink PendingLine;
    double RailVelocity=0.,RailFraction=0.;
    FString RigMessage;
    FString PackLines() const;
    bool LoadLines(const FString& S);
    bool Resolve(const FLineLink& Q,FVector& A,FVector& B,UBoxComponent*& Leaf,bool& Blocked) const;
    bool RigInput(FKey K,bool Ctrl,bool Shift);
    void DrawLines(FRoomDraw& D) const;
    void PullLines(double Dt);
    void DropRail(int Id);
    void SaveLines(const TCHAR* Op);
    void StopRig();
    UBoxComponent* Material(int Id,FTransform& T,FVector& Half)const;
    int PieceAt(int BodyId,FVector World,FVector& Local)const;
    uint64 LastPull=0;

    void ConsumeImpact();
    void Push(int Stop,int HistoryDirection=0,bool Mechanical=false);
    void SkipSelf(struct FCollisionQueryParams& Query,int Id) const;
    bool Sample(FWireContact& Output) const;
    void Advance(double Dt);
    void Settle(const TCHAR* Reason);
    int SweepStep(int Amount,int Direction,FString& Reason);
    const Layout& Persistent() const {return L;}
    int Hand=-1,Selected=-1,BaseDir=0,Dir=0,HostWood=0;
    int Retract=0;
    int64 CheckedWorld=-1;
    int PrevLoose=-1;
    int CheckedCount=-1;
    uint64 CheckedRemoved=0;
    bool LastDirty=false;
    Pose Site{};
    FVector Sight=FVector::ZeroVector;
    FString Error,Notice;
    double Until=0;
    uint64 LastAim=0;
    explicit FRoomWire(FDeskSession& S):Parent(S),UI(S.UI){}
    Layout SolidLayout() const;
    bool MovingItem() const {return Hand>=0 && L.Nodes[Hand].Present;}
    void Tell(const FString& S);
    void Note(const TCHAR* What) const;
    void Refresh(const TCHAR* What,bool Commit);
    void Stabilize(bool Load);
    void Tick();
    void Start();
    void End();
    void Release();
    bool Input(FKey K,bool Ctrl,bool Shift);
    void Hover();
    void Select(int Index);
    void MoveCursor(int X,int Y,int Z,int Step);
    void CancelHand();
    void Confirm();
    void Recycle();
    bool Change(const Layout& To,const TCHAR* Action,int Item,bool Remember=true);
    void History(bool Forward);
    void Draw(FRoomDraw& D) const;
    void Render();
    void Preview();
    int FindBody(const UPrimitiveComponent* C) const;
    int ViewDir() const;
    AActor* Rig() const;
    bool HasDeskConflict() const;
    bool HasFooting(const Layout& Candidate,Layout::Flags& Ground,int Test=-1);
    FString Check(const Layout& Candidate,int Id,bool Click,bool Standing=true);
    bool Sightline(const FVector& MM,int Id,bool Target) const;
    bool PatchVisible(Pose P,int Id) const;
    int StockLeft(int Kind) const;
    bool Reach(int Id) const;
    void NativeBoard();
    bool InSight(int Id) const;
    static FVector MM(Pose P){return FVector(P.X,P.Y,P.Z)/FreeCircuit::U;}
    static FBox Bounds(Solid S)
    {
        const double K=6.4/FreeCircuit::U;
        return FBox(FVector(S.X0,S.Y0,S.Z0)*K,FVector(S.X1,S.Y1,S.Z1)*K);
    }
    static FBox DeskBounds(){return FBox(FDeskSession::Point(-180,-118,-11),FDeskSession::Point(180,118,64));}
    static void Remember(TArray<Layout>& Stack,const Layout& Prev);
};
