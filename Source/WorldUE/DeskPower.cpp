#include "DeskPower.h"
#include "DeskSession.h"
#include "WoodPivot.h"
#include "RoomStudio.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "Camera/CameraTypes.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Components/PrimitiveComponent.h"
#include "Components/BoxComponent.h"
#include "Misc/CommandLine.h"
#include "Async/Async.h"
#include "Engine/EngineTypes.h"

namespace DeskPanel
{
enum Code { Copper, Timber, Strip, Batten, SwitchKit, Reset, Undo, Redo, Analyze, Rotate, Return, StowDesk, Leave };
static const TCHAR* Kind(int Bin)
{
    const TCHAR* Names[]={TEXT("铜块"),TEXT("木块"),TEXT("铜条"),TEXT("木条")};
    return Names[Bin];
}
static const TCHAR* Status(DeskCircuit::Result R)
{
    using DeskCircuit::Result;
    switch(R)
    {
        case Result::Powered:return TEXT("通电");
        case Result::SingleEnd:return TEXT("只接一端");
        case Result::SameEnd:return TEXT("两端同路");
        case Result::Protected:return TEXT("保护中");
        default:return TEXT("未接通");
    }
}
static FString Where(int X,int Y)
{
    return FString::Printf(TEXT("%c%d"),TCHAR('A'+X),Y+1);
}
}

bool FDeskPower::Editing() const {return Session && Session->Opened;}
bool FDeskPower::Unsaved() const {return Session && Session->Vault.Dirty;}
void FDeskPower::Flush()
{
    if(Session&&Session->Wire&&Session->Wire->Returning){Session->Wire->Returning=false;Session->Save();}
    if(Session&&Session->Wire&&Session->Wire->Sliding)Session->Wire->Settle(TEXT("flush"));
    if(Session)Session->Flush(true);
}
void FDeskPower::Retry()
{
    Flush();
    if(Unsaved())
    {
        Session->Save();Flush();
        if(!Unsaved()){Session->NoteUntil=0;Session->UI.Notice(TEXT("实验桌已保存"));}
    }
}
void FDeskPower::Publish(FDeskSignal Next)
{
    if(Last==Next)return;
    Last=Next;
    UE_LOG(LogTemp,Display,TEXT("DeskSignal present=%d dual=%d protect=%d a=%d b=%d frame=%llu"),
        int(Last.Present),int(Last.Dual),int(Last.Protected),int(Last.A),int(Last.B),GFrameCounter);
    OnSignal.Broadcast(Next);
}
void FDeskPower::Stop()
{
    Flush();
    if(Session&&Session->Wire){Session->Wire->DropDrives();Session->Wire->Release();}
    if(Session)Session->Remove();
    Session.Reset();
    Publish({});
}
void FDeskPower::Close(){if(Editing())Session->EndEdit(false);}
void FDeskPower::Blur()
{
    if(Session&&Session->Wire)
    {
        if(Session->Wire->Rigging)Session->Wire->End();
        Session->Wire->Impacts.Reset();
        if(Session->Wire->Sliding&&Session->Wire->ButtonsDown.IsEmpty()&&!(Session->Wire->L.Rail(Session->Wire->L.Slider)&&Session->Wire->L.Controls[Session->Wire->L.Slider]&&Session->Wire->Goal==0))Session->Wire->Settle(TEXT("blur"));
        Session->Wire->ReturnGuides();
        if(Wiring())Session->Wire->CancelHand();
    }
    if(!Editing())return;
    if(Session->Box.Hand()>=0)Session->Cancel();
    Session->Hover=-1;
    Session->SettleUntil=FPlatformTime::Seconds()+.25;
    Session->LastPixel=Session->UI.Studio->ClientPixel();
}
void FDeskPower::Tick(FRoomUI& UI)
{
    if(!Session)
    {
        if(!UI.B.Leased()||UI.B.CurrentSlot<0||UI.B.CurrentSlot>9999)return;
        Session=MakeShared<FDeskSession>(UI);
        Session->Begin();
    }
    Session->Flush(false);
    Session->Wire->Tick();
    if(Editing())
    {
        Session->Aim(false);
        Session->AnimateIndicators();
    }
}
void FDeskPower::Open(FRoomUI& UI)
{
    if(UI.P.bHarbor){UI.Notice(TEXT("实验桌在寝室"));return;}
    if(!UI.InWorld||UI.Transition||UI.Display.Busy()||UI.Context()!=Room::Bare)return;
    if(!UI.P.GetCharacterMovement()->IsMovingOnGround())
    {
        UI.Notice(TEXT("请先落地再打开实验桌"));return;
    }
    Tick(UI);
    if(!Session)return;
    auto& S=*Session;
    CloseWiring();
    if(S.Stowed&&S.Wire->HasDeskConflict()){UI.Notice(TEXT("原实验桌位置有线路，请先移开"));return;}
    if(S.Stowed||!S.Art)
    {
        S.Stowed=false;S.Render();
        if(!S.Art){S.Stowed=true;return;}
        S.Save();
    }
    UI.ClearInputs();
    UI.P.GetCharacterMovement()->StopMovementImmediately();
    UI.P.ExplorerView.Gesture=0;
    UI.P.ExplorerView.GestureWeight=0.;
    S.Opened=true;S.Overlay=true;S.PointerValid=true;
    S.SettleUntil=FPlatformTime::Seconds()+.25;
    S.Hover=-1;S.Targets.Reset();S.NoteUntil=0;
    S.ShowCursor(true);
    S.LastPixel=UI.Studio->ClientPixel();
    S.Changed(TEXT("enter"),false);
}
void FDeskPower::Camera(FMinimalViewInfo& View) const
{
    if(!Editing())return;
    int32 W=0,H=0;
    if(auto* PC=Session->UI.Controller())PC->GetViewportSize(W,H);
    const double Aspect=(W>0&&H>0)?double(W)/double(H):16./9.;
    // Fixed lens distance, fit a 16:9 or narrower viewport without stretching.
    const double Span=FMath::Max(444.,350.*Aspect);
    constexpr double Arm=526.;
    View.Rotation=FRotator(-62.,-90.,0.);
    View.Location=FDeskSession::Point(0,23,6)-View.Rotation.Vector()*(Arm*6.4);
    View.PerspectiveNearClipPlane=2.f*6.4f;
    View.AspectRatioAxisConstraint=AspectRatio_MaintainXFOV;
    View.FOV=float(2.*FMath::RadiansToDegrees(FMath::Atan(.5*Span/Arm)));
}
void FDeskPower::Key(FKey Key,bool Ctrl,bool Shift)
{
    if(Editing())Session->Input(Key,Ctrl,Shift);
}
void FDeskPower::Paint(FRoomDraw& D) const
{
    if(Wiring()&&Session->Wire->Winding){Session->Wire->ShowMotor(D);return;}
    if(Wiring()&&!Session->Wire->Rigging)Session->Wire->Draw(D);
    else if(Session&&!Wiring())Session->Draw(D);
    if(Session&&!Editing())
    {
        Session->Wire->DrawLines(D);
    }
}

void FDeskSession::Begin()
{
    // FRoomVault already validates record sizes, digest, ordering, backups
    // and staging. The board has no write path to any .world or wood file.
    Wire=MakeShared<FRoomWire>(*this);
    // The world GUID prevents slot reuse from resurrecting another layout.
    const FString Key=FString::Printf(TEXT("Copper02_%04d_Dorm_%s"),UI.B.CurrentSlot,*UI.B.CircuitWorldId());
    Vault.Open(UI.ProgressDirectory(),Key,[this](const FString& Payload)
    {
        if(Payload.Len()>800000||Payload.Len()<8||(Payload[0]!='S'&&Payload[0]!='V'))return false;
        for(const TCHAR C:Payload)if(C<32||C>126)return false;
        FString Desk,Free,Stored,Fields;
        if(!Payload.Mid(1).Split(TEXT(":"),&Stored,&Fields) ||
           !Fields.Split(TEXT("|"),&Desk,&Free))return false;
        int64 Sequence=0;
        if(!LexTryParseString(Sequence,*Stored)||Sequence<1||Sequence>UI.WorldSequence()||
           FString::Printf(TEXT("%lld"),Sequence)!=Stored)return false;
        FString Cable;int Delimiter;
        if(Free.FindChar(';',Delimiter)){Cable=Free.Mid(Delimiter);Free.LeftInline(Delimiter);}
        DeskCircuit::Tray Restored;
        FreeCircuit::Layout Valid;
        if(!Restored.Restore(TCHAR_TO_UTF8(*Desk))||
           !FreeCircuit::Decode(TCHAR_TO_UTF8(*Free),Restored.Saved(),Valid)||!Restored.Reserve(Valid.Reservation()))return false;
        for(const auto& M:Valid.Drives)if(!Wire->LeadsFit(M,Valid))return false;
        if(!Wire->LoadLines(Cable)){Wire->Lines.Reset();return false;}
        Box=MoveTemp(Restored);Wire->L=Valid;Stowed=Payload[0]=='S';
        return true;
    });
    if(UI.B.bReadOnly||Vault.Source==TEXT("Protected"))Vault.ReadOnly=true;
    Y=Box.Saved().Dual?4:3;
    Changed(TEXT("load"),false);
    Wire->Stabilize(true);
}
void FDeskSession::Save()
{
    if(Vault.ReadOnly||UI.B.bReadOnly||!UI.B.Leased())return;
    // Exactly one worker owns the pair of staging files. A burst of edits
    // schedules one further write of the most recent committed board.
    if(Pending.IsValid()){Again=true;return;}
    if(!UI.WorldSequence()&&!UI.B.bDirty)UI.B.SaveNow(UI.P);
    if(UI.B.bDirty||UI.WorldSequence()<1){Vault.Dirty=true;Message(TEXT("世界尚未保存，请用 F5 重试"),true);return;}
    const auto Data=DeskCircuit::Pack(Box.Saved());
    const auto Field=FreeCircuit::Encode(Wire->Persistent());
    const FString Record=FString::Printf(TEXT("%s%lld:"),Stowed?TEXT("S"):TEXT("V"),UI.WorldSequence())+UTF8_TO_TCHAR(Data.c_str())+TEXT("|")+UTF8_TO_TCHAR(Field.c_str())+Wire->PackLines();
    Pending=Async(EAsyncExecution::ThreadPool,[File=Vault,Record]() mutable
    {
        File.Save(Record);
        return MoveTemp(File);
    });
}
void FDeskSession::Flush(bool Wait)
{
    while(Pending.IsValid()&&(Wait||Pending.IsReady()))
    {
        Vault=Pending.Get();
        Pending=TFuture<FRoomVault>();
        UE_LOG(LogTemp,Display,TEXT("DeskSave seq=%lld dirty=%d queued=%d wait=%d"),
            Vault.Sequence,int(Vault.Dirty),int(Again),int(Wait));
        if(Again){Again=false;Save();}
        else if(Vault.Dirty)Message(TEXT("实验桌写入失败，按 F5 重试"),true);
    }
}
void FDeskSession::ShowCursor(bool Show)
{
    if(!Show){UI.Studio->Changed();return;}
    if(auto* PC=UI.Controller())
    {
        PC->bShowMouseCursor=true;
        PC->SetInputMode(FInputModeGameAndUI().SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock).SetHideCursorDuringCapture(false));
    }
}
void FDeskSession::EndEdit(bool PackAway)
{
    Box.Cancel();Grip=FIntPoint::ZeroValue;
    Opened=false;Inspect=false;Stowed=PackAway;
    UI.ClearInputs();ShowCursor(false);
    // The editable state never crosses a room boundary with outstanding I/O.
    if(PackAway)Save();
    Flush(true);
    Changed(PackAway?TEXT("stow"):TEXT("room"),false);
    if(PackAway)UI.Notice(TEXT("实验桌已收起，重新打开可恢复布置"));
}
void FDeskSession::Message(const FString& Text,bool Bad)
{
    Note=Text;Trouble=Bad;NoteUntil=FPlatformTime::Seconds()+1.65;
}
void FDeskSession::Log(const TCHAR* Event) const
{
    const bool A=State.Lit(0)&&Art.IsValid(),B=State.Lit(1)&&Art.IsValid();
    UE_LOG(LogTemp,Display,TEXT("DeskPower action=%s slot=%d view=%d stowed=%d dual=%d a=%d b=%d protect=%d reasonA=%d reasonB=%d x=%d y=%d hand=%d stock=%d,%d,%d,%d wood=%lld seq=%lld saved=%lld dirty=%d layout=%s"),
        Event,UI.B.CurrentSlot,int(Opened),int(Stowed),int(Box.Saved().Dual),int(A),int(B),int(State.Protected),
        int(State.Lamps[0]),int(State.Lamps[1]),X,Y,Box.Hand(),Box.Remaining(0),Box.Remaining(1),Box.Remaining(2),Box.Remaining(3),
        UI.B.BalanceMM3,UI.WorldSequence(),Vault.Sequence,int(Vault.Dirty),UTF8_TO_TCHAR(DeskCircuit::Pack(Box.Saved()).c_str()));
}
void FDeskSession::Changed(const TCHAR* Event,bool Persist)
{
    State=Box.Power();
    Render();
    if(Persist)
    {
        Wire->Undo.Reset();Wire->Redo.Reset();
        Save();
    }
    Log(Event);
    UI.Power.Publish(Art?FDeskSignal{true,Box.Saved().Dual,State.Protected,State.Lit(0),State.Lit(1)}:FDeskSignal{});
}
void FDeskSession::Play(bool Put)
{
    UI.P.SoundEvent(Put?ERoomCue::Place:ERoomCue::Pick,Point(DeskCircuit::CenterX(X),DeskCircuit::CenterY(Y))/6.4,TEXT("Copper01"),.55);
}
void FDeskSession::Aim(bool Force)
{
    using namespace DeskCircuit;
    if(!Opened||!UI.Controller()||UI.P.GetWorld()->IsPaused())return;
    const FVector2D Pixel=UI.Studio->ClientPixel();
    // Ignore the OS cursor re-centering when switching input modes. An
    // explicit click is always resolved at the pressed position.
    if(!Force&&(Pixel==LastPixel||FPlatformTime::Seconds()<SettleUntil)){LastPixel=Pixel;return;}
    LastPixel=Pixel;
    Hover=-1;PointerValid=false;
    if(Overlay)for(const auto& Region:Targets)
    {
        if(Region.Rect.IsInside(Pixel/Unit)){Hover=Region.Code;break;}
    }
    if(Hover<0)
    {
        FVector Ray,Dir;
        if(UI.Controller()->DeprojectScreenPositionToWorld(float(Pixel.X),float(Pixel.Y),Ray,Dir)&&Dir.Z<-.01)
        {
            auto At=[&](double Level)
            {
                const FVector Local=(Ray+Dir*((Point(0,0,Level).Z-Ray.Z)/Dir.Z))/6.4-Origin();
                return FIntPoint(FMath::RoundToInt(Local.X/Pitch)+Columns/2,FMath::RoundToInt(Local.Y/Pitch)+Rows/2);
            };
            const auto A=At(Height+.8),B=At(0.);
            auto C=Box.Active().Find(A.X,A.Y)>=0?A:B;
            if(C.X>=0&&C.X<Columns&&C.Y>=0&&C.Y<Rows)
            {
                X=C.X;Y=C.Y;PointerValid=true;
            }
        }
    }
    Ghost();
}
void FDeskSession::Select(int Kind)
{
    if(Box.Picked()){Message(TEXT("先放下手里这件，或右键还原"),true);return;}
    if(!Box.Take(Kind)){Message(TEXT("这格已空，先把桌上的件收回"),true);return;}
    Grip=FIntPoint::ZeroValue;NoteUntil=0;Ghost();Log(TEXT("take"));
}
void FDeskSession::Cancel()
{
    if(Box.Hand()<0)return;
    Box.Cancel();Grip=FIntPoint::ZeroValue;NoteUntil=0;
    Changed(TEXT("cancel"),false);
}
void FDeskSession::Click()
{
    using namespace DeskCircuit;
    if(Box.Hand()>=0)
    {
        const int Id=Box.Hand();
        const auto Target=Cell{CX(),CY(),Box.Rotated()};
        const bool Moved=Box.Picked();
        const bool Old=Moved && Box.Saved().Pieces[Id]==Target;
        if(!Box.Place(CX(),CY()))
        {
            Message(Inside(Block(Id,Target))?TEXT("位置已有样件，请先拿开"):TEXT("超出实验板，请移动或旋转"),true);
            Log(TEXT("blocked"));return;
        }
        Grip=FIntPoint::ZeroValue;NoteUntil=0;
        Changed(Moved?TEXT("move"):TEXT("place"),!Old);Play(true);
    }
    else if(Box.Lift(X,Y))
    {
        auto C=Box.Saved().Pieces[Box.Hand()];
        Grip=FIntPoint(X-C.X,Y-C.Y);NoteUntil=0;
        Changed(TEXT("lift"),false);Play(false);
    }
    else Select(0);
}
void FDeskSession::ReturnPiece()
{
    const bool Commit=Box.Picked()||Box.Hand()<0;
    if(!Box.Store(X,Y)){Message(TEXT("这里没有可收回的样件"));return;}
    Grip=FIntPoint::ZeroValue;NoteUntil=0;
    Changed(TEXT("store"),Commit);if(Commit)Play(false);
}
void FDeskSession::Command(int Code)
{
    if(Code>=0&&Code<4){Select(Code);return;}
    using namespace DeskPanel;
    if(Code==Leave||Code==StowDesk){EndEdit(Code==StowDesk);return;}
    if(Code==Return){ReturnPiece();return;}
    if(Code==Analyze){Inspect=!Inspect;NoteUntil=0;Render();return;}
    if(Code==Rotate)
    {
        if(!Box.Rotate()){Message(TEXT("拿起长条后可旋转"));return;}
        Swap(Grip.X,Grip.Y);NoteUntil=0;Ghost();return;
    }
    if(Code==SwitchKit||Code==Reset)
    {
        const bool Dual=Box.Saved().Dual!=(Code==SwitchKit);
        Box.Cancel();Grip=FIntPoint::ZeroValue;
        DeskCircuit::Layout Candidate;
        if(!Box.Sample(Dual,Candidate)){Message(TEXT("铜件正在寝室使用，收回后再复位"),true);Render();return;}
        const bool Edited=Box.Reset(Dual);
        X=5;Y=Dual?4:3;PointerValid=true;
        NoteUntil=0;Changed(Code==Reset?TEXT("reset"):TEXT("sample"),Edited);return;
    }
    if(Code==Undo||Code==Redo)
    {
        const bool Release=Box.Hand()>=0;
        if(!Box.Recall(Code==Redo)){Message(Code==Undo?TEXT("没有更早的布置"):TEXT("没有可重做的操作"));return;}
        Grip=FIntPoint::ZeroValue;NoteUntil=0;
        Changed(Code==Undo?TEXT("undo"):TEXT("redo"),!Release);
    }
}
void FDeskSession::Input(FKey K,bool Ctrl,bool Shift)
{
    using namespace DeskPanel;
    if(K==EKeys::F8){Overlay=!Overlay;Render();return;}
    if(K==EKeys::Escape)
    {
        if(Box.Hand()>=0){Cancel();return;}
        EndEdit(false);return;
    }
    if(!Overlay){Overlay=true;Render();return;}
    if(K==EKeys::RightMouseButton){Cancel();return;}
    if(K==EKeys::LeftMouseButton)
    {
        Aim(true);
        if(Hover>=0)Command(Hover);
        else if(PointerValid)Click();
        return;
    }
    if(Ctrl)
    {
        if(K==EKeys::BackSpace)
        {
            Box.Cancel();Grip=FIntPoint::ZeroValue;
            const bool Edited=Box.Empty();
            Changed(TEXT("clearKit"),Edited);Message(TEXT("桌上样件已归盒，Ctrl Z 可撤销"));return;
        }
        if(K==EKeys::Z)Command(Shift?Redo:Undo);
        if(K==EKeys::Y)Command(Redo);
        return;
    }
    if(K==EKeys::MouseScrollUp||K==EKeys::MouseScrollDown){Command(Rotate);return;}
    if(K==EKeys::Tab){Command(SwitchKit);return;}
    if(K==EKeys::BackSpace){Command(StowDesk);return;}
    if(K==EKeys::C){Command(Analyze);return;}
    if(K==EKeys::R){Command(Reset);return;}
    // Keyboard owns the selector until a new pointer event. It never warps
    // the system cursor or changes the player's heading.
    Hover=-1;PointerValid=true;LastPixel=UI.Studio->ClientPixel();
    const int DX=int(K==EKeys::Right||K==EKeys::D)-int(K==EKeys::Left||K==EKeys::A);
    const int DY=int(K==EKeys::Down||K==EKeys::S)-int(K==EKeys::Up||K==EKeys::W);
    if(DX||DY)
    {
        X=FMath::Clamp(X+DX,0,DeskCircuit::Columns-1);
        Y=FMath::Clamp(Y+DY,0,DeskCircuit::Rows-1);
        NoteUntil=0;Ghost();return;
    }
    if(K==EKeys::Enter||K==EKeys::SpaceBar){Click();return;}
    if(K==EKeys::Delete){ReturnPiece();return;}
    if(K==EKeys::X||K==EKeys::Q||K==EKeys::E){Command(Rotate);return;}
    const FKey Slots[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four};
    for(int I=0;I<4;++I)if(K==Slots[I])Select(I);
}

void FDeskSession::Draw(FRoomDraw& D)
{
    using namespace Room;
    using namespace DeskPanel;
    using namespace DeskCircuit;
    const float M=D.MX,H=D.H;
    const Col Slate=RGB(0x0E2426,.956f),Rust=RGB(0xFFAB71),Frost=RGB(0x88E2F0),Red=RGB(0xFF8873);
    const bool Dual=Box.Saved().Dual;
    const bool Any=State.Lit(0)||State.Lit(1);
    if(!Opened)
    {
        if(UI.P.bHarbor||UI.B.bNumber)return;
        const float Top=D.LeftStatusEnd+9.f;
        D.LeftStatusEnd=Top+77.f;
        const bool Fault=State.Protected&&!Stowed;
        const FString Info=Stowed?TEXT("已收起"):Fault?TEXT("保护中"):Dual?
            FString::Printf(TEXT("%d / 2 亮"),int(State.Lit(0))+int(State.Lit(1))):
            Any?TEXT("通电"):TEXT("未接通");
        D.Round(20,Top,226,36,9,Slate);
        D.Left(UI.Hint(TEXT("DeskPower"))+TEXT("   铜电实验"),34,Top+18,16,Cream,138);
        D.Right(Info,232,Top+18,15,Fault?Red:Any&&!Stowed?Jade:Gold,66);
        D.Round(20,Top+41,226,36,9,Slate);
        D.Left(UI.Hint(TEXT("RoomWire"))+TEXT("   随身布线"),34,Top+59,16,Cream,138);
        const auto Signal=UI.Power.WireSignal();
        const FString FieldState=Signal.Protected?TEXT("保护中"):Signal.Dual&&Wire->L.Nodes[FreeCircuit::LampOne].Present?
            FString::Printf(TEXT("%d / 2 亮"),int(Signal.A)+int(Signal.B)):Signal.A||Signal.B?TEXT("通电"):TEXT("寝室");
        D.Right(FieldState,232,Top+59,15,Signal.Protected?Red:Signal.A||Signal.B?Jade:Mist,66);
        if(Wire->L.Slider>=0 && !UI.B.Hinges.IsEmpty())
        {
            const auto& L=Wire->L;
            const auto Tint=Signal.Protected?Red:Signal.A||Signal.B?Jade:Rust;
            D.LeftStatusEnd=Top+128.f;
            D.Round(20,Top+82,226,46,9,Slate);
            D.Left(FString::Printf(TEXT("滑铜   %.1f / 40 mm"),L.Offset/1000.),34,Top+99,15,Cream,193);
            D.Rect(34,Top+114,196,4,RGB(0x536966));
            if(L.Offset>0)D.Rect(34,Top+114,196.f*L.Offset/FreeCircuit::Stroke,4,Tint);
        }
        return;
    }
    Targets.Reset();Unit=D.S;
    if(!Overlay)return;
    auto* PC=UI.Controller();if(!PC)return;
    auto Project=[&](double A,double B,double Z=1.)
    {
        Pt Screen(0,0);
        PC->ProjectWorldLocationToScreen(Point(A,B,Z),Screen,false);
        return Screen/D.S;
    };
    const int Item=Box.Hand();
    const auto Live=Box.Active();
    const int Under=Live.Find(X,Y);
    auto Pick=Pt(M,D.MY);
    const bool InGrid=PointerValid&&Hover<0;
    auto Mark=[&](int U,int V,double W,double L,double Z,Col Shade,float Width,bool Dashes)
    {
        const Pt Corners[]={Project(U-W,V-L,Z),Project(U+W,V-L,Z),Project(U+W,V+L,Z),Project(U-W,V+L,Z)};
        for(int J=0;J<4;++J)
        {
            auto A=Corners[J],B=Corners[(J+1)%4];
            if(Dashes)
            {
                D.Stroke(A,A+(B-A)*.28,Shade,Width);
                D.Stroke(B,B+(A-B)*.28,Shade,Width);
            }
            else D.Stroke(A,B,Shade,Width);
        }
    };
    // Letter and row keys are for orientation only. They have no role in Solve.
    for(int J=0;J<Columns;++J)
    {
        const auto At=Project(CenterX(J),-103.);
        D.Text(FString::Chr(TCHAR('A'+J)),At.X,At.Y,15,InGrid&&X==J?Gold:Mist);
    }
    for(int J=0;J<Rows;++J)
    {
        const auto At=Project(-126.,CenterY(J),12.);
        const auto Pin=Fixture(Dual);
        bool Pad=false;
        for(int I=0;I<Pin.NumPins;++I)if(Pin.Pins[I].Row==J&&Pin.Pins[I].Left)Pad=true;
        auto Label=Pad?Project(-138.5,CenterY(J),11.):At;
        D.Text(FString::FromInt(J+1),Label.X,Label.Y,14,InGrid&&Y==J?Gold:Mist);
    }
    const auto Source=Project(-149.,-97.,3.);
    D.Text(TEXT("电源"),Source.X,Source.Y,15,Cream);
    const int Count=Dual?2:1;
    for(int I=0;I<Count;++I)
    {
        const double V=Dual?(I==0?-50.:50.):10.;
        const Pt Label=Project(154.,V+32.,6.);
        D.Round(Label.X-24,Label.Y-10,48,20,6,Ink);
        D.Text(I?TEXT("灯 B"):TEXT("灯 A"),Label.X,Label.Y,14,State.Lit(I)?(I?Frost:Gold):Mist);
    }
    if(Inspect)
    {
        for(int I=0;I<PieceCount;++I)
        {
            if(!Live.Pieces[I].Present()||Stock(I)!=Material::Cu)continue;
            const auto C=Live.Pieces[I];
            const auto F=State.Classify(I);
            Col Hue=F==Feed::Free?Dim:F==Feed::Fault?Red:F==Feed::Positive?Rust:Frost;
            if(Under>=0&&State.Nets[I]==State.Nets[Under]&&InGrid)Hue=Cream;
            const auto S=Block(I,C);
            Mark(CenterX(C.X),CenterY(C.Y),(S.X1-S.X0)/2.-1.,(S.Y1-S.Y0)/2.-1.,11.3,Hue,1.65f,false);
            const auto At=Project(CenterX(C.X),CenterY(C.Y),11.);
            D.Round(At.X-8,At.Y-8,16,16,8,Ink);
            D.Text(F==Feed::Positive?TEXT("+"):F==Feed::Negative?TEXT("−"):F==Feed::Fault?TEXT("!"):TEXT("·"),At.X,At.Y,16,Hue);
        }
    }
    const bool Can=Item>=0&&Box.CanPlace(CX(),CY());
    if(InGrid)
    {
        const int Id=Item>=0?Item:Under;
        const Cell C=Item>=0?Cell{CX(),CY(),Box.Rotated()}:Under>=0?Live.Pieces[Under]:Cell{X,Y};
        const Solid A=Block(Id>=0?Id:0,C);
        const double Z=Item>=0?(Can?14.:24.):Under>=0?11.3:1.;
        const int U=CenterX(C.X),V=CenterY(C.Y);
        const Col Hue=Item>=0?(Can?Jade:Red):Gold;
        Pick=Project(U,V,Z);
        Mark(U,V,(A.X1-A.X0)/2.,(A.Y1-A.Y0)/2.,Z,Ink,5,true);
        Mark(U,V,(A.X1-A.X0)/2.,(A.Y1-A.Y0)/2.,Z,Hue,2.9f,true);
        if(Id<0)
        {
            D.Stroke(Pick-Pt(5,0),Pick+Pt(5,0),Hue,2);
            D.Stroke(Pick-Pt(0,5),Pick+Pt(0,5),Hue,2);
        }
    }
    // Screen-space controls stay clear of the physical play field.
    auto Register=[&](int Code,float L,float T,float W,float HH)
    {
        Targets.Add(Target{Code,FBox2D(Pt(L,T),Pt(L+W,T+HH))});
    };
    auto Button=[&](int Code,float L,float T,float W,const FString& Text,bool On=false,bool Enabled=true)
    {
        Register(Code,L,T,W,32);
        const bool Hot=Hover==Code;
        D.Round(L,T,W,32,8,Hot?Cream:On?Jade:RGB(0x294447));
        D.Text(Text,L+W*.5,T+16,15,Hot||On?Ink:Enabled?Cream:RGB(0x89A29E),W-11);
    };
    const float Wide=FMath::Min(1152.f,D.W-36.f),Left=M-Wide*.5f,Right=Left+Wide;
    D.Round(Left,16,Wide,58,14,Slate);
    const float X0=Left+24;
    D.Stroke({X0,52},{X0+11,41},Rust,3);
    D.Stroke({X0+11,41},{X0+24,41},Rust,3);
    for(auto C:{Pt(X0,52),Pt(X0+24,41)}){D.Round(C.X-5,C.Y-5,10,10,5,Rust);D.Round(C.X-2,C.Y-2,4,4,2,Ink);}
    D.Left(TEXT("铜与光"),X0+40,45,24,Cream);
    D.Left(Dual?TEXT("双灯分路"):TEXT("单灯"),X0+133,46,16,Mist,72);
    const float Badge=M-234.f;
    for(int I=0;I<Count;++I)
    {
        const bool On=State.Lit(I);
        const Col Hue=State.Protected?Red:On?(I?Frost:Gold):Mist;
        const float Start=Badge+(Dual?I*178.f:70.f);
        D.Round(Start,39,12,12,6,Hue);
        const FString Reason=Status(State.Lamps[I]);
        const FString StateText=!Dual&&State.Lamps[I]==Result::SingleEnd?TEXT("未接通 · 只接一端"):Reason;
        D.Left(FString(I?TEXT("灯 B   "):TEXT("灯 A   "))+StateText,Start+22,45,18,Hue,Dual?150:221);
    }
    Button(SwitchKit,Right-351,29,112,Dual?TEXT("Tab  单灯"):TEXT("Tab  双灯"));
    Button(Analyze,Right-231,29,105,TEXT("C  查线路"),Inspect);
    Button(Leave,Right-118,29,104,TEXT("Esc  离桌"));

    FString Guide;
    Col Tone=Cream;
    if(Vault.Dirty){Guide=TEXT("实验桌未保存，请按 F5 重试");Tone=Red;}
    else if(State.Protected){Guide=TEXT("保护中   电源两端被铜连在一起，拿开一段即可恢复");Tone=Red;}
    else if(FPlatformTime::Seconds()<NoteUntil){Guide=Note;Tone=Trouble?Red:Gold;}
    else if(Inspect){Guide=TEXT("橙 +   青 −   灰点未接电源   ·   指向铜件看相连部分，左侧滑块演示通断");Tone=Jade;}
    else if(Item>=0)
    {
        if(InGrid&&!Can){Guide=TEXT("不能重叠或伸出板外，换一个位置");Tone=Red;}
        else if(Box.Picked())Guide=TEXT("已拿起，原位断开   ·   左键放回   右键还原   Delete 收回");
        else if(Stock(Item)==Material::Wood)Guide=TEXT("木料绝缘   ·   左键放置，可与铜块作比较");
        else Guide=Long(Item)?TEXT("铜条占三格   ·   X 旋转，左键放下后再导电"):TEXT("左键或 Enter 放下铜块，预览不导电");
    }
    else if(Dual&&State.Lit(0)&&State.Lit(1))Guide=TEXT("试着拿起一条支路上的铜块，再试两灯共用的那一段");
    else if(Any)Guide=TEXT("点铜件拿起，再点放下   ·   试试让另一条路保持通电");
    else if(Live==Example(Dual))Guide=Dual?TEXT("按 1 取铜块，放到 F5 试试两盏灯"):TEXT("按 1 取铜块，放到 F4 的缺口   ·   也可按 Enter 放下");
    else if(!Dual&&Live.Find(5,3)>=0&&Stock(Live.Find(5,3))==Material::Wood)
        Guide=TEXT("木块隔断了这条路   ·   可以沿旁边的空格用铜绕行");
    else Guide=TEXT("让灯的两个触点分别连到 + 和 −   ·   边角相碰不导电");
    const float GW=FMath::Clamp(Guide.Len()*17.f+44.f,434.f,748.f);
    D.Round(M-GW*.5,84,GW,34,10,Slate);
    D.Text(Guide,M,101,17,Tone,GW-24);

    const float Foot=H-116;
    D.Round(Left,Foot,Wide,103,14,Slate);
    const float Start=Left+13.f,Step=123.f;
    for(int K=0;K<4;++K)
    {
        const float L=Start+K*Step,T=Foot+12;
        const bool On=Item>=0&&Bin(Item)==K,Cu=K%2==0;
        const Col Hue=Cu?Rust:Gold;
        Register(K,L,T,115,50);
        D.Frame(L,T,115,50,9,Hover==K?RGB(0x3A5452):On?RGB(0x38473D):Pine,On?Jade:Hover==K?Cream:Hair,On?2:1);
        D.Left(FString::FromInt(K+1),L+10,T+13,14,Hue);
        D.Round(L+9,T+K/2*5+24,26,K>=2?8:17,3,Cu?RGB(0xDF8051):RGB(0xDFC49A));
        D.Left(Kind(K),L+44,T+16,17,Cream);
        D.Left(FString::Printf(TEXT("余 %d"),Box.Remaining(K)),L+44,T+35,14,On?Jade:Mist);
    }
    const float Buttons=Start+4*Step+5, BW=(Right-Buttons-8)/5.f;
    const float T=Foot+20;
    Button(Rotate,Buttons,T,BW-7,TEXT("X  旋转"),false,Item>=0&&Long(Item));
    Button(Return,Buttons+BW,T,BW-7,TEXT("Del  收回"));
    Button(Undo,Buttons+2*BW,T,BW-7,TEXT("Ctrl Z  撤销"),false,Box.CanUndo());
    Button(Redo,Buttons+3*BW,T,BW-7,TEXT("Ctrl Y  重做"),false,Box.CanRedo());
    Button(Reset,Buttons+4*BW,T,BW-7,TEXT("R  复位"));
    const FString CellLabel=InGrid?Where(X,Y):FString(TEXT("—"));
    D.Left(CellLabel+TEXT("    ")+(Item>=0?FString(TEXT("手持 "))+Kind(Bin(Item)):InGrid&&Under>=0?Kind(Bin(Under)):TEXT("空手")),Start+3,Foot+82,16,Gold,145);
    D.Left(TEXT("左键拿放    右键取消    方向键移动    Enter 确认    F8 隐藏界面"),Start+164,Foot+82,15,Mist,510);
    D.Right(Vault.ReadOnly?TEXT("只读 · 本次有效"):Vault.Dirty?TEXT("未保存"):Pending.IsValid()?TEXT("正在保存"):TEXT("布置自动保存"),Right-158,Foot+82,14,Vault.ReadOnly||Vault.Dirty?Red:Dim,138);
    Register(StowDesk,Right-150,Foot+65,144,34);
    D.Right(TEXT("退格  收起实验桌"),Right-18,Foot+82,15,Hover==StowDesk?Jade:Cream,134);
}

// R2. Free placement in the current room, through the real eye and real
// geometry. The cursor can stay on a chosen surface for accurate key work.
// A pin never grants reach or line of sight.
namespace WireTool
{
using namespace FreeCircuit;
static const TCHAR* Name(int Id)
{
    if(Id<0)return TEXT("空手");
    if(Id==Source)return TEXT("供电口");
    if(Id==LampOne)return TEXT("暖灯");
    if(Id==LampTwo)return TEXT("冷灯");
    return DeskPanel::Kind(DeskCircuit::Bin(Id));
}
static FString Explain(const FString& Why)
{
    if(Why==TEXT("Reach"))return TEXT("超出手长，走近或调整身高");
    if(Why==TEXT("Behind"))return TEXT("视线被挡，换个方向或按 G 重新瞄准");
    if(Why==TEXT("Support"))return TEXT("底面缺少承托，请找平整台面、地面或木板");
    if(Why==TEXT("Player"))return TEXT("会碰到自己，请稍退一步");
    if(Why==TEXT("Desk"))return TEXT("为铜与光实验桌留出位置");
    if(Why==TEXT("Reserved"))return TEXT("这里要留空，换个位置");
    if(Why==TEXT("Occupied")||Why==TEXT("WoodOverlap")||Why==TEXT("RoomOverlap"))
        return TEXT("物件相交，请留出空间");
    if(Why==TEXT("Moving"))return TEXT("先停稳承载面，或在机架中按 T 临夹");
    if(Why==TEXT("Missing"))return TEXT("这里没有器材");
    return TEXT("请先对准可用表面");
}
static FVector Along(int D){return FVector(DX(D),DY(D),0.);}
static Pose At(FVector V,int Direction)
{
    return {int(FMath::RoundToInt(V.X*U)),int(FMath::RoundToInt(V.Y*U)),int(FMath::RoundToInt(V.Z*U)),Direction,true};
}
}

bool FDeskPower::OnTimber(const FBox& Box) const
{
    if(!Session||!Session->Wire)return false;
    const auto& L=Session->Wire->L;
    for(int I=0;I<FreeCircuit::FieldSize;++I)if(L.Nodes[I].Present)
    {
        const FBox Foot=FRoomWire::Bounds(FreeCircuit::Body(I,L.Nodes[I]));
        const FVector Patch=Box.Max.ComponentMin(Foot.Max)-Box.Min.ComponentMax(Foot.Min);
        if(FMath::Abs(Box.Max.Z-Foot.Min.Z)<.065 && Patch.X>.064 && Patch.Y>.064)return true;
    }
    return false;
}
bool FDeskPower::Wiring() const {return Session&&Session->Wire&&Session->Wire->Active;}
bool FDeskPower::Zooming() const {return Wiring()&&(Session->Wire->Zoom||(Session->Wire->Winding&&Session->Wire->DriveId));}
void FRoomWire::FrameCamera(FVector& At,double& Span)const
{
        // A wide framing for linked switches. Inspect the selected bearing
        // with Z. The observer remains at the player, without moving physics.
        if(!Zoom)
        {
            for(int I=0;I<int(L.Controls.size());++I)if(L.Controls[I])
            {
                const auto* Support=UI.B.Parts.Find(Proposal.Stand);
                if(Support&&Support->Body.IsValid())
                {
                    At=Support->Body->GetComponentLocation();
                    for(const auto& It:UI.B.Hinges)if(It.Value->Installed.Post==Proposal.Stand)
                    {
                        const auto& Stock=UI.B.Parts.FindChecked(It.Value->Installed.Board);
                        if(Stock.Body.IsValid())Span=FMath::Max(Span,1.95*(FVector::Dist(At,Stock.Body->Bounds.Origin)+Stock.Body->Bounds.SphereRadius)/6.4);
                    }
                }
                break;
            }
        }
}
void FDeskPower::ZoomView(FMinimalViewInfo& V) const
{
    V.Location=Session->UI.P.GetPawnViewLocation();
    V.Rotation=Session->UI.P.GetControlRotation();
    V.FOV=29.f;
    auto& Tool=*Session->Wire;
    if(Tool.Winding&&Tool.FitsDrive(Tool.Proposal))
    {
        auto At=Session->UI.B.Hinges.FindChecked(Tool.DriveId)->Reading().Center*6.4;
        double Span=Tool.Zoom?180.:365.;
        Tool.FrameCamera(At,Span);
        const auto Delta=At-V.Location;
        const FVector Right=FRotationMatrix(Delta.Rotation()).GetUnitAxis(EAxis::Y);

        V.Rotation=(Delta-Right*(.358*Span*6.4)).Rotation();
        V.FOV=FMath::Clamp(FMath::RadiansToDegrees(2.*FMath::Atan2(Span*6.4,Delta.Size())),8.,88.);
    }
}
void FDeskPower::OpenWiring(FRoomUI& UI)
{
    if(UI.P.bHarbor){UI.Notice(TEXT("随身布线在寝室使用"));return;}
    if(UI.Display.Busy()||UI.B.IsLoose()||!UI.InWorld||UI.Transition||Editing())return;
    UI.BareHands();
    Tick(UI);
    if(!Session)return;
    if(Session->Vault.ReadOnly||UI.B.bReadOnly)
    {
        UI.Notice(TEXT("当前进度只读，不能改动线路"));return;
    }
    Session->Wire->Start();
}
void FDeskPower::CloseWiring(){if(Session&&Session->Wire)Session->Wire->End();}
bool FDeskPower::WireKey(FKey K,bool Ctrl,bool Shift)
{
    return Wiring()&&Session->Wire->Input(K,Ctrl,Shift);
}
void FRoomWire::Tell(const FString& S)
{
    Notice=S;Until=FPlatformTime::Seconds()+1.9;
}
int FRoomWire::ViewDir() const
{
    return (FMath::RoundToInt(UI.P.GetControlRotation().Yaw/90.)+5)%4;
}
FRoomWire::Layout FRoomWire::SolidLayout() const
{
    Layout Visible=L;
    if(Hand>=0)Visible.Clear(Hand);
    return Visible;
}
bool FRoomWire::HasDeskConflict() const
{
    using namespace FreeCircuit;
    for(int I=0;I<FieldSize;++I)if(L.Nodes[I].Present)
    {
        if(DeskBounds().Intersect(Bounds(Body(I,L.Nodes[I]))))return true;
        if(Device(I)&&DeskBounds().Intersect(Bounds(Housing(I,L.Nodes[I]))))return true;
    }
    return false;
}
void FRoomWire::Note(const TCHAR* What) const
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))return;
    int Num=0;
    for(const auto& Node:L.Nodes)Num+=Node.Present;
    const FVector A=MM(Site);
    UE_LOG(LogTemp,Display,TEXT("RoomWire action=%s active=%d pin=%d valid=%d cause=%s point=%.3f,%.3f,%.3f face=%d basis=%d hand=%d pick=%d support=%d count=%d a=%d b=%d protect=%d whyA=%d whyB=%d stock=%d,%d,%d,%d wood=%lld t=%lld layout=%s"),
        What,int(Active),int(Pin),int(Site.Present),Error.IsEmpty()?TEXT("ok"):*Error,A.X,A.Y,A.Z,Dir,BaseDir,Hand,Selected,HostWood,Num,
        int(Supply.Lit(0)),int(Supply.Lit(1)),int(Supply.Protected),int(Supply.Lamps[0]),int(Supply.Lamps[1]),
        StockLeft(0),StockLeft(1),StockLeft(2),StockLeft(3),UI.B.BalanceMM3,
        UI.WorldSequence(),UTF8_TO_TCHAR(FreeCircuit::Encode(L).c_str()));
}
void FRoomWire::Refresh(const TCHAR* What,bool Commit)
{
    if(Commit&&!Sliding)Impacts.Reset();
    const auto Live=SolidLayout();
    Supply=SolveLive(Live);
    const bool ValidKit=Parent.Box.Reserve(L.Reservation());
    if(!ensure(ValidKit))return;
    Render();
    if(Commit)Parent.Save();
    auto& Bus=UI.Power;
    const FDeskSignal Next{Live.Nodes[FreeCircuit::Source].Present,Live.Nodes[FreeCircuit::LampTwo].Present,
        Supply.Protected,Supply.Lit(0),Supply.Lit(1)};
    if(!(Next==Bus.RoomSignal))
    {
        Bus.RoomSignal=Next;
        Bus.OnWireSignal.Broadcast(Next);
    }
    Note(What);
}
void FRoomWire::Start()
{
    BaseDir=ViewDir();Dir=BaseDir;
    Active=true;Pin=false;Zoom=false;Scan=false;Site={};
    Until=0.;Hand=-1;Selected=-1;HandRail=false;
    Hover();Render();Note(TEXT("enter"));
}
void FRoomWire::End()
{
    Winding=false;StopRig();
    Impacts.Reset();
    if(Sliding&&ButtonsDown.IsEmpty()&&!(L.Rail(L.Slider)&&L.Controls[L.Slider]&&Goal==0))Settle(TEXT("leave"));
    ReturnGuides();
    if(!Active)return;
    CancelHand();
    Pin=false;Zoom=false;Scan=false;Active=false;
    Render();Parent.Flush(true);Note(TEXT("leave"));
}
void FRoomWire::Tick()
{
    if(L.Mounted())
    {
        auto New=SolveLive(SolidLayout());
        if(New.Protected!=Supply.Protected||New.Lamps!=Supply.Lamps||New.Nets!=Supply.Nets)Refresh(TEXT("contact"),false);
        else Render();
    }
    ConsumeImpact();
    const int Current=L.Slider;
    PullLines(UI.P.GetWorld()->GetDeltaSeconds());
    for(int I=0;I<int(L.Parked.size());++I)if(L.Rail(I))
    {
        FocusGuide(I);
        if(Sliding)Advance(UI.P.GetWorld()->GetDeltaSeconds());
    }
    if(L.Rail(Current))FocusGuide(Current);
    if(CheckedWorld!=UI.WorldSequence()||PrevLoose!=UI.B.LooseId||
       CheckedRemoved!=UI.B.Removed||CheckedCount!=UI.B.Count||LastDirty!=UI.B.bDirty)
        Stabilize(false);
    SyncSeats();
    StepDrives(UI.P.GetWorld()->GetDeltaSeconds());
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))&&GFrameCounter%6==0)
        for(int I=0;I<int(L.Controls.size());++I)if(L.Controls[I])
            UE_LOG(LogTemp,Display,TEXT("GuidePose frame=%llu rail=%d key=%d offset=%d host=%d at=%s fault=%d"),
              GFrameCounter,I,L.Controls[I],L.Travel(I),L.Hosts[I],*SiteMM(I).ToString(),int(Supply.Protected));
    if(!Active||Winding)return;
    Hover();
    if(GFrameCounter>=LastAim+24){Note(TEXT("aim"));LastAim=GFrameCounter;}
}

bool FRoomWire::Sightline(const FVector& Location,int Id,bool Target) const
{
    const FVector Eye=UI.P.GetPawnViewLocation();
    const FVector D=Location*6.4-Eye;
    const double S=UI.P.GetBodyScale();
    if((D|UI.P.GetControlRotation().Vector())<20.*S*6.4||D.Size()>3500.*S*6.4)return false;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WireSight),false,&UI.P);
    if(!Target&&Id>=0)SkipSelf(Query,Id);
    FHitResult Found;
    const bool Hit=UI.P.GetWorld()->LineTraceSingleByChannel(Found,Eye,Location*6.4,ECC_Visibility,Query);
    if(Hit&&Found.bStartPenetrating)return false;
    if(Target)return Hit&&Id>=0&&FindBody(Found.GetComponent())==Id;
    return !Hit;
}
bool FRoomWire::InSight(int Id) const
{
    if(Id<0||!L.Nodes[Id].Present)return false;
    const auto P=L.Nodes[Id];
    const FVector Base=SiteMM(Id);
    if(Sightline(Transport(Id).TransformPosition(MM(P)+FVector(0,0,5)),Id,true))return true;
    if(Sightline(Base+FVector(0,0,5),Id,true))return true;
    if(Sightline(Base+FVector(0,0,9.9),Id,true))return true;
    if(FreeCircuit::Device(Id)&&Sightline(Base+FVector(0,0,18),Id,true))return true;
    if(!FreeCircuit::Device(Id)&&DeskCircuit::Long(Id))
        for(int Sign:{-1,1})
            if(Sightline(Base+WireTool::Along(P.Dir)*double(Sign*21)+FVector(0,0,7),Id,true))return true;
    return false;
}
bool FRoomWire::Reach(int Id) const
{
    return Id>=0&&L.Nodes[Id].Present&&
        (SiteMM(Id)+FVector(0,0,5)-UI.P.GetPawnViewLocation()/6.4).Size()<=UI.P.GetBodyScale()*3500.;
}
FString FRoomWire::Check(const Layout& Candidate,int Id,bool Click,bool Standing)
{
    using namespace FreeCircuit;
    const auto P=Candidate.Nodes[Id];
    if(!P.Present)return TEXT("Missing");
    if(!Candidate.Fits(Id,P))return TEXT("Occupied");
    if(Candidate.Hosts[Id]&&UI.B.Parts.Contains(Candidate.Hosts[Id]))
    {
        const auto& Deck=UI.B.Parts.FindChecked(Candidate.Hosts[Id]).Box;
        auto Metal=Bounds(Body(Id,P));
        auto Over=Deck.Max.ComponentMin(Metal.Max)-Deck.Min.ComponentMax(Metal.Min);
        if(Over.X>.01&&Over.Y>.01&&FMath::Abs(Deck.Max.Z-Metal.Min.Z)<.1)
        {
            if(!Click)return {};
            auto* Mount=UI.B.Parts.FindChecked(Candidate.Hosts[Id]).Body.Get();
            const auto T=CarryMap(Candidate.Hosts[Id]);
            if(!Mount)return TEXT("Missing");
            if(Mount->IsSimulatingPhysics()&&!UI.B.Vises.Contains(Candidate.Hosts[Id])&&
                (Mount->GetPhysicsLinearVelocity().Size()>6.4*12.||Mount->GetPhysicsAngularVelocityInRadians().Size()>.2))
                return TEXT("Moving");
            const auto Anchor=T.TransformPosition(MM(P)+FVector(0.,0.,.08));
            if(FVector::Dist(UI.P.GetPawnViewLocation()/6.4,Anchor)>3500.*UI.P.GetBodyScale())return TEXT("Reach");
            FCollisionQueryParams Query(SCENE_QUERY_STAT(RidingCircuit),false,&UI.P);
            SkipSelf(Query,Id);
            Query.AddIgnoredComponent(Mount);
            for(int J=0;J<(Device(Id)?2:1);++J)
            {
                const auto Area=J?Bounds(Housing(Id,P)):Metal;
                if(UI.P.GetWorld()->OverlapBlockingTestByChannel(T.TransformPosition(Area.GetCenter()/6.4)*6.4,T.GetRotation(),
                    ECC_Pawn,FCollisionShape::MakeBox(Area.GetExtent()-FVector(.03*6.4)),Query))return TEXT("Occupied");
            }
            return {};
        }
        return TEXT("Support");
    }
    if(Click)
    {
        const auto Anchor=MM(P)+FVector(0,0,.15);
        if((UI.P.GetPawnViewLocation()/6.4-Anchor).Size()>3500.*UI.P.GetBodyScale())return TEXT("Reach");
        if(!PatchVisible(P,Id))return TEXT("Behind");
    }
    bool Base=false;int32 Wood=0;
    for(int Part=0;Part<(Device(Id)?2:1);++Part)
    {
        const FBox Area=Bounds(Part?Housing(Id,P):Body(Id,P));
        if(!Parent.Stowed&&Area.Intersect(DeskBounds()))return TEXT("Desk");
        bool Root=false;int32 Timber=0;
        if(const TCHAR* Why=UI.B.WireSite(UI.P,Area,Rig(),Standing,Root,Timber))return Why;
        if(!Part){Base=Root;Wood=Timber;}
    }
    if(Click)HostWood=Wood;
    if(!Base)
    {
        for(int J=0;J<PieceCount;++J)if(Id!=J&&Candidate.Nodes[J].Present&&
            RestsOn(Body(Id,P),Body(J,Candidate.Nodes[J])))return {};
        return TEXT("Support");
    }
    return {};
}
bool FRoomWire::HasFooting(const Layout& Candidate,Layout::Flags& Ground,int Test)
{
    using namespace FreeCircuit;
    Layout::Flags Roots{};
    for(int I=0;I<FieldSize;++I)if(Candidate.Nodes[I].Present)
    {
        if(Candidate.Hosts[I]&&UI.B.Parts.Contains(Candidate.Hosts[I])){Roots[I]=true;continue;}
        int32 Timber=0;bool Root=false;
        if(!UI.B.WireSite(UI.P,Bounds(Body(I,Candidate.Nodes[I])),Rig(),false,Root,Timber))Roots[I]=Root;
    }
    Ground=Candidate.Supported(Roots);
    for(int I=0;I<FieldSize;++I)if(Candidate.Nodes[I].Present&&!Ground[I]&&(Test==-1||Test==I))return false;
    return true;
}
void FRoomWire::Stabilize(bool Load)
{
    using namespace FreeCircuit;
    CheckedWorld=UI.WorldSequence();PrevLoose=UI.B.LooseId;CheckedRemoved=UI.B.Removed;
    LastDirty=UI.B.bDirty;CheckedCount=UI.B.Count;
    Layout Clean=L;
    int Recalled=0;
    // A timber edit, undo or restore can invalidate the foundation. Prune
    // collisions, then solve support from all still valid roots, bottom up.
    for(int I=0;I<FieldSize;++I)if(Clean.Nodes[I].Present)
    {
        if(Clean.Hosts[I]&&!UI.B.Parts.Contains(Clean.Hosts[I])){Clean.Clear(I);++Recalled;continue;}
        if(!Check(Clean,I,false,false).IsEmpty()){Clean.Clear(I);++Recalled;}
    }
    Layout::Flags Ground{};
    if(!HasFooting(Clean,Ground))for(int I=0;I<FieldSize;++I)if(Clean.Nodes[I].Present&&!Ground[I])
    {
        Clean.Clear(I);++Recalled;
    }
    if(Recalled>0)
    {
        Passive=false;ImpactBlade.Reset();ImpactWood=0;Coast={};Motor={};Replay=0;
        for(int I=0;I<int(L.Parked.size());++I)if(L.Rail(I)&&!Clean.Rail(I))DropRail(I);
        L=Clean;Undo.Reset();Redo.Reset();Hand=-1;Pin=false;Sliding=false;HandRail=false;
        UI.Notice(FString::Printf(TEXT("承托已变，%d 件电气样件已回盒"),Recalled));
    }
    if(Recalled||Load)Refresh(Recalled?TEXT("support_return"):TEXT("load"),Recalled>0);
}

void FRoomWire::Hover()
{
    using namespace WireTool;
    Error.Reset();HostWood=0;Selected=-1;
    const FVector Eye=UI.P.GetPawnViewLocation(),Direction=UI.P.GetControlRotation().Vector();
    const double Scale=UI.P.GetBodyScale();
    if(!Pin)
    {
        PlacementHost=0;Site={};
        FHitResult Hit;
        FCollisionQueryParams Ray(SCENE_QUERY_STAT(WireEye),false,&UI.P);
        if(!UI.P.GetWorld()->LineTraceSingleByChannel(Hit,Eye,Eye+Direction*14000.*6.4,ECC_Visibility,Ray))
            Error=TEXT("Surface");
        else if(Hit.bStartPenetrating||((Hit.ImpactPoint-Eye)|Direction)<20.*6.4*Scale)Error=TEXT("Behind");
        else if((Hit.ImpactPoint-Eye).Size()>3500.*6.4*Scale)Error=TEXT("Reach");
        else
        {
            Sight=Hit.ImpactPoint;
            const int Id=FindBody(Hit.GetComponent());
            if(Id>=0&&Id!=Hand)
            {
                Site=L.Nodes[Id];PlacementHost=L.Hosts[Id];Selected=Id;
                if(Hand>=0&&Transport(Id).InverseTransformVectorNoScale(Hit.ImpactNormal).Z>.999&&!Device(Id))
                    Site.Z+=Depth;
            }
            else
            {
                FBox ParentSurface(ForceInit);
                const int Carrier=UI.B.WoodUnder(Hit.GetComponent());
                if(Carrier&&(UI.B.InRig(Carrier)||UI.B.Mobile(Carrier))&&!UI.B.OnSpindle(Carrier)&&!UI.B.Released.Contains(Carrier))
                {
                    auto T=CarryMap(Carrier);
                    const auto& Member=UI.B.Parts.FindChecked(Carrier);
                    if(T.InverseTransformVectorNoScale(Hit.ImpactNormal).Z<.999)Error=TEXT("Surface");
                    else
                    {
                        auto C=Member.Box.GetCenter()/6.4;
                        auto Ref=T.InverseTransformPosition(Hit.ImpactPoint/6.4);
                        for(int J=0;J<2;++J)Ref[J]=C[J]+20.*FMath::RoundToDouble((Ref[J]-C[J])/20.);
                        Ref.Z=Member.Box.Max.Z/6.4;
                        Site=At(Ref,Dir);PlacementHost=HostWood=Carrier;
                    }
                }
                else if(!UI.B.WireSurface(Hit,ParentSurface,HostWood))Error=TEXT("Surface");
                else
                {
                    FVector V=Hit.ImpactPoint/6.4;
                    V.Z=ParentSurface.Max.Z/6.4;
                    const FVector Reference=HostWood?ParentSurface.GetCenter()/6.4:FVector::ZeroVector;
                    for(int J=0;J<2;++J)V[J]=Reference[J]+20.*FMath::RoundToDouble((V[J]-Reference[J])/20.);
                    Site=At(V,Dir);
                }
            }
        }
    }
    if(!Site.Present){Selected=-1;Preview();return;}
    const auto Live=SolidLayout();
    if(Pin||Hand>=0)
    {
        Selected=Live.At(Site);
        if(Selected>=0&&Live.Hosts[Selected]!=PlacementHost)Selected=-1;
    }
    if(PlacementHost)HostWood=PlacementHost;
    if(Hand>=0)
    {
        Layout Candidate=Live;Site.Dir=Dir;Site.Retract=Retract;Candidate.Nodes[Hand]=Site;Candidate.Hosts[Hand]=PlacementHost;
        Error=Check(Candidate,Hand,true);
    }
    else if(Selected>=0)
    {
        if(!Reach(Selected))Error=TEXT("Reach");
        else if(!InSight(Selected))Error=TEXT("Behind");
    }
    else
    {
        const auto Aim=CarryMap(PlacementHost).TransformPosition(MM(Site)+FVector(0,0,.15));
        if((Eye/6.4-Aim).Size()>Scale*3500.)Error=TEXT("Reach");
        else if(PlacementHost?!Sightline(Aim,-1,false):!PatchVisible(Site,-1))Error=TEXT("Behind");
    }
    Preview();
}
void FRoomWire::MoveCursor(int X,int Y,int Z,int Amount)
{
    Hover();
    if(!Site.Present){Tell(WireTool::Explain(Error));return;}
    if(!Pin)BaseDir=ViewDir();
    const int A=FreeCircuit::DX(BaseDir),B=FreeCircuit::DY(BaseDir);
    Pose Destination=Site;
    Destination.Retract=0;
    Destination.X+=Amount*(A*X-B*Y);Destination.Y+=Amount*(B*X+A*Y);Destination.Z+=Z*Amount;
    if(!FreeCircuit::ValidPose(0,Destination))return;
    Pin=true;Site=Destination;Until=0.;Hover();Note(TEXT("cursor"));
}
void FRoomWire::Select(int KeySlot)
{
    using namespace FreeCircuit;
    if(MovingItem()){Tell(TEXT("先放下这件，或按右键还原"));return;}
    if(!Pin)BaseDir=ViewDir();

    const int Id=KeySlot==1?Source:KeySlot==2?LampOne:KeySlot==9?LampTwo:L.Available(Parent.Box.Saved(),KeySlot==3||KeySlot==8?0:KeySlot==4?2:KeySlot==5?1:3);
    if(Id<0){Tell(TEXT("盒内已用完，可回收，或在实验桌按 Ctrl＋退格清空桌面"));return;}
    if(L.Nodes[Id].Present){Tell(TEXT("已放在寝室，请对准它拿起"));return;}
    Hand=Id;HandRail=KeySlot==8;Retract=0;Dir=InitialHeading(BaseDir,KeySlot);Until=0;
    Refresh(TEXT("select"),false);Hover();
}
void FRoomWire::CancelHand()
{
    if(Hand<0)return;
    const int I=Hand;Hand=-1;HandRail=false;
    if(L.Nodes[I].Present&&!Check(L,I,false).IsEmpty())
    {
        L.Clear(I);Undo.Reset();Redo.Reset();
        Tell(TEXT("原位被占，样件已放回盒里"));
        Refresh(TEXT("safe_return"),true);
    }
    else Refresh(TEXT("cancel"),false);
    Hover();
}
void FRoomWire::Remember(TArray<Layout>& Stack,const Layout& Prev)
{
    if(Stack.Num()>=DeskCircuit::HistoryDepth)Stack.RemoveAt(0);
    Stack.Add(Prev);
}

bool FRoomWire::Change(const Layout& To,const TCHAR* Event,int Id,bool RememberIt)
{
    for(const auto& A:To.Drives)if(!LeadsFit(A,To)){Tell(TEXT("轴或引线已变化 · 不能提交"));return false;}
    if(!To.Valid(Parent.Box.Saved())){Tell(TEXT("样件有冲突，本次未提交"));return false;}
    const bool Edited=!(To==L);
    if(Edited&&RememberIt){Remember(Undo,L);Redo.Reset();}
    if(Edited)for(int I=0;I<int(L.Parked.size());++I)if(L.Rail(I)&&!To.Rail(I))DropRail(I);
    if(To.Slider!=L.Slider&&L.Rail(To.Slider))FocusGuide(To.Slider);
    L=To;
    Hand=-1;HandRail=false;Until=0.;
    Refresh(Event,Edited);Hover();
    if(Id>=0&&Site.Present)UI.P.SoundEvent(L.Nodes[Id].Present?ERoomCue::Place:ERoomCue::Recover,CarryMap(PlacementHost).TransformPosition(MM(Site)),TEXT("Wire"),.62);
    return true;
}
void FRoomWire::Confirm()
{
    Hover();
    if(!Site.Present||!Error.IsEmpty()){Tell(WireTool::Explain(Error));Note(TEXT("reject"));return;}
    if(Hand>=0)
    {
        const int Id=Hand;const bool Moved=MovingItem();
        Layout Next=L;
        Site.Dir=Dir;
        Next.Hosts[Id]=PlacementHost;
        if(Moved&&(!(L.Nodes[Id]==Site)||L.Hosts[Id]!=PlacementHost))for(auto& M:Next.Drives)for(int& End:M.Leads)if(End==Id)End=-1;
        Next.Nodes[Id]=Site;
        if(HandRail)
        {
            Next.Focus(Id);
            if(!(Site==L.Nodes[Id]))Next.Offset=0;
        }
        if(!Pin)BaseDir=ViewDir();
        Pin=true;
        Change(Next,Moved?TEXT("move"):TEXT("place"),Id);return;
    }
    if(Selected<0){Tell(TEXT("用数字键取一件，再按左键放下"));return;}
    const int Id=Selected;
    if(FindBody(Cast<UPrimitiveComponent>(UI.P.GetMovementBaseObject()))==Id){Tell(TEXT("请先走下脚下的器材"));return;}
    Layout Left=L;Left.Clear(Id);
    Layout::Flags Ground{};
    if(!HasFooting(Left,Ground)){Tell(TEXT("这件正承托其他样件，请先取下上层"));return;}
    if(!Pin)BaseDir=ViewDir();
    if(L.Rail(Id))FocusGuide(Id);
    Pin=true;Site=L.Nodes[Id];Dir=Site.Dir;Retract=Site.Retract;Hand=Id;HandRail=L.Rail(Id);Until=0.;
    Refresh(TEXT("lift"),false);Hover();
}
void FRoomWire::Recycle()
{
    Hover();
    if(Hand>=0&&!MovingItem()){CancelHand();return;}
    const int Id=MovingItem()?Hand:Selected;
    if(Id<0){Tell(TEXT("请对准要回收的器材"));return;}
    if(Hand<0&&!Error.IsEmpty()){Tell(WireTool::Explain(Error));Note(TEXT("reject"));return;}
    if(FindBody(Cast<UPrimitiveComponent>(UI.P.GetMovementBaseObject()))==Id){Tell(TEXT("请先离开脚下的器材"));return;}
    Layout Next=L;Next.Clear(Id);
    Layout::Flags Ground{};
    if(!HasFooting(Next,Ground)){Tell(TEXT("请先收回这件上方的样件"));return;}
    if(Hand<0)
    {
        if(!Pin)BaseDir=ViewDir();
        Site=L.Nodes[Id];Pin=true;
    }
    Change(Next,TEXT("return"),Id);
}
void FRoomWire::History(bool Forward)
{
    if(Hand>=0){CancelHand();return;}
    auto& From=Forward?Redo:Undo;
    if(From.IsEmpty()){Tell(Forward?TEXT("没有可重做的布线"):TEXT("没有可撤销的布线"));return;}
    const Layout Next=From.Last();
    for(const auto& A:Next.Drives)if(!LeadsFit(A,Next)){Tell(TEXT("原整周轴已卸下，请先恢复轴"));return;}
    if(!Next.Valid(Parent.Box.Saved())){Tell(TEXT("库存已变化，请重新布置"));return;}
    if(L.Slider>=0&&L.Slider==Next.Slider&&L.Offset!=Next.Offset&&L.AtTravel(0)==Next.AtTravel(0))
    {
        Push(Next.Offset,Forward?1:-1);return;
    }
    Layout::Flags Ground{};
    if(!HasFooting(Next,Ground)){Tell(TEXT("原处无支撑或被占，不能恢复"));return;}
    int ChangedId=-1;
    for(int I=0;I<FreeCircuit::FieldSize;++I)if(!(Next.Nodes[I]==L.Nodes[I]))
    {
        if(L.Nodes[I].Present)
        {
            if(!Reach(I)||!InSight(I)||FindBody(Cast<UPrimitiveComponent>(UI.P.GetMovementBaseObject()))==I)
            {Tell(TEXT("请靠近并看向原处，离开要移动的样件"));return;}
        }
        if(Next.Nodes[I].Present)
        {
            const auto Reason=Check(Next,I,true);
            if(!Reason.IsEmpty()){Tell(WireTool::Explain(Reason));return;}
        }
        ChangedId=I;
    }
    Remember(Forward?Undo:Redo,L);From.Pop();

    Change(Next,Forward?TEXT("redo"):TEXT("undo"),ChangedId,false);
}
void FRoomWire::NativeBoard()
{
    if(Hand>=0){Tell(TEXT("请先放下或还原手中的件"));return;}
    // Select a temporary specification, leaving the actual creation to
    // FStudyBuilder::Place. Stock, obstruction and history remain native.
    const int Axis=ViewDir();
    End();UI.BareHands();
    UI.Temp=true;UI.ItemName=TEXT("搭线木板");
    UI.B.SizeMM=(Axis&1)?FIntVector(180,300,16):FIntVector(300,180,16);
    UI.B.Update(UI.P,0);
    UI.Notice(TEXT("木板用原木料，左键建造后按 ")+UI.Hint(TEXT("RoomWire"))+TEXT(" 继续布线"));
}
bool FRoomWire::Input(FKey K,bool Ctrl,bool Shift)
{
    if(!Sliding&&K==EKeys::Invalid&&Ctrl){Winding=true;PickDrive(false);if(Shift)SetStep(8);return true;}
    if(Winding)return DriveKey(K,Ctrl,Shift);
    if(!Sliding&&RigInput(K,Ctrl,Shift))return true;
    if(Rigging)
    {
        if(K==EKeys::I||K==EKeys::O||K==EKeys::PageUp||K==EKeys::PageDown||K==EKeys::Period||
           K==EKeys::N||K==EKeys::V||K==EKeys::F8||K==EKeys::W||K==EKeys::S||K==EKeys::A||K==EKeys::D)return false;
        return true;
    }
    if(Sliding)
    {
        if(K==EKeys::RightMouseButton||K==EKeys::Escape)Settle(TEXT("stop"));
        if(K==EKeys::W||K==EKeys::A||K==EKeys::S||K==EKeys::D||K==EKeys::SpaceBar||K==EKeys::F8)return false;
        return true;
    }
    if(Ctrl)
    {
        if(K==EKeys::Z||K==EKeys::Y){History(K==EKeys::Y||Shift);return true;}
        if(K==EKeys::MouseScrollUp||K==EKeys::MouseScrollDown)return false;
        End();return false;
    }
    if(K==EKeys::Escape||K==EKeys::RightMouseButton)
    {
        if(Hand>=0)CancelHand();else if(Pin){Pin=false;Until=0.;Hover();}else End();
        return true;
    }
    if(K==EKeys::G||K==EKeys::MiddleMouseButton)
    {
        Hover();
        if(!Pin&&!Site.Present){Tell(WireTool::Explain(Error));return true;}
        if(!Pin)BaseDir=ViewDir();
        Pin=!Pin;Until=0.;Hover();Note(TEXT("pin"));return true;
    }
    if(K==EKeys::C){Scan=!Scan;Render();return true;}
    if(K==EKeys::Z){Zoom=!Zoom;Note(TEXT("zoom"));return true;}
    if(K==EKeys::Y&&!Ctrl&&Hand<0)
    {
        PickDrive(false);
        if(!DriveId){Tell(TEXT("请先装木轴"));return true;}
        FVector Center=UI.B.Hinges.FindChecked(DriveId)->HubUU()/6.4;
        Center.Z=UI.B.Parts.FindChecked(Proposal.Stand).Box.Min.Z/6.4;
        // Project the picked motor's support in the current frame. Equal reference
        // heights do not imply a connection. Reject a seam rather than guessing.
        const auto StandMap=CarryMap(Proposal.Stand);
        const auto FootNow=StandMap.TransformPosition(Center);
        int DeckId=0;
        FVector LocalFoot=Center;
        for(const auto& Pair:UI.B.Parts)
        {
            int DeckMaterial=Pair.Key;
            if(DeckMaterial==Proposal.Stand||!Pair.Value.Body.IsValid()||UI.B.OnSpindle(DeckMaterial)||UI.B.Released.Contains(DeckMaterial))continue;
            bool CanCarry=UI.B.InRig(DeckMaterial)||UI.B.Mobile(DeckMaterial);
            if(!CanCarry)for(int HostId:L.Hosts)if(HostId==DeckMaterial){CanCarry=true;break;}
            if(!CanCarry)continue;
            const auto DeckMap=CarryMap(DeckMaterial);
            if(DeckMap.GetRotation().GetAxisZ().Dot(StandMap.GetRotation().GetAxisZ())<.999)continue;
            const FVector LocalPoint=DeckMap.InverseTransformPosition(FootNow);
            const auto& SurfaceBox=Pair.Value.Box;
            const FVector FromMid=LocalPoint-SurfaceBox.GetCenter()/6.4;
            if(FMath::Abs(LocalPoint.Z-SurfaceBox.Max.Z/6.4)>.12||
               FMath::Abs(FromMid.X)>SurfaceBox.GetExtent().X/6.4+.001||
               FMath::Abs(FromMid.Y)>SurfaceBox.GetExtent().Y/6.4+.001)continue;
            if(DeckId){Tell(TEXT("轴下是两块板的接缝 · 对准目标板按 G 定位"));return true;}
            DeckId=DeckMaterial;LocalFoot=LocalPoint;LocalFoot.Z=SurfaceBox.Max.Z/6.4;
        }
        if(!DeckId&&(FootNow-Center).Size()>.12)
        {Tell(TEXT("轴下没有对齐的承载面 · 对准目标板按 G 定位"));return true;}
        PlacementHost=DeckId;
        Center=LocalFoot;
        Pin=true;BaseDir=ViewDir();Dir=BaseDir;Site=WireTool::At(Center,Dir);Hover();Note(TEXT("axisZero"));return true;
    }
    if(K==EKeys::Seven){NativeBoard();return true;}
    if(K==EKeys::T)
    {
        if(Hand<0||Hand>=FreeCircuit::PieceCount||DeskCircuit::Bin(Hand)!=2)
        {Tell(TEXT("请先取铜条，再按 T 调整长度"));return true;}
        Retract+=Shift?1:10;
        if(Retract>40)Retract=0;
        Until=0.;Hover();Note(TEXT("length"));return true;
    }
    if(K==EKeys::LeftMouseButton||K==EKeys::Enter){Confirm();return true;}
    if(K==EKeys::Delete){Recycle();return true;}
    if(K==EKeys::X)
    {
        if(Hand>=0){Dir=(Dir+(Shift?3:1))%4;Hover();Note(TEXT("rotate"));}
        else Tell(TEXT("请先拿起要转向的样件"));
        return true;
    }
    const FKey Keys[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six};
    for(int I=0;I<6;++I)if(K==Keys[I]){Select(I+1);return true;}
    const int A=int(K==EKeys::Right)-int(K==EKeys::Left);
    const int B=int(K==EKeys::Down)-int(K==EKeys::Up);
    const int C=int(K==EKeys::MouseScrollUp)-int(K==EKeys::MouseScrollDown);
    if(A||B||C)
    {
        MoveCursor(A,B,C,Shift?FreeCircuit::U:C?FreeCircuit::Depth:FreeCircuit::Step);return true;
    }
    if(K==EKeys::Eight){Select(8);return true;}
    if(K==EKeys::F)
    {
        Hover();
        if(L.Rail(Selected))FocusGuide(Selected);
        if(Hand>=0||Selected!=L.Slider||Selected<0){Tell(TEXT("请空手对准放下的滑铜"));return true;}
        Push(Shift||L.Offset==FreeCircuit::Stroke?0:FreeCircuit::Stroke);
        return true;
    }
    if(K==EKeys::Nine){Select(9);return true;}
    if(K==EKeys::W||K==EKeys::S||K==EKeys::A||K==EKeys::D||K==EKeys::Q||K==EKeys::E||
       K==EKeys::SpaceBar||K==EKeys::Zero||K==EKeys::L||K==EKeys::I||K==EKeys::O||K==EKeys::N||
       K==EKeys::PageUp||K==EKeys::PageDown||K==EKeys::Period||K==EKeys::F8||K==EKeys::Home||
       K==EKeys::V||K==EKeys::J||K==EKeys::K)return false;
    End();return false;
}
void FRoomWire::Draw(FRoomDraw& D) const
{
    using namespace Room;
    using namespace WireTool;
    auto& P=UI.P;
    const float M=D.MX,H=D.H;
    const auto DarkGlass=RGB(0x0B2026,.935f),Orange=RGB(0xFFAD74),Blue=RGB(0x82E1FF);
    const bool HasWarm=L.Nodes[LampOne].Present&&Hand!=LampOne;
    const bool HasCool=L.Nodes[LampTwo].Present&&Hand!=LampTwo;
    const bool On=Supply.Lit(0)||Supply.Lit(1);
    FString StateText=Supply.Protected?TEXT("保护中"):!L.Nodes[Source].Present||Hand==Source?TEXT("尚无供电口"):
        !HasWarm&&!HasCool?TEXT("尚无灯"):HasWarm&&HasCool?FString::Printf(TEXT("暖灯 %s    冷灯 %s"),Supply.Lit(0)?TEXT("亮"):TEXT("灭"),Supply.Lit(1)?TEXT("亮"):TEXT("灭")):
        DeskPanel::Status(Supply.Lamps[HasWarm?0:1]);
    const float Top=Parent.Vault.Dirty||UI.B.bDirty?60:16;
    D.Round(20,Top,337,70,12,DarkGlass);
    D.Left(TEXT("随身布线"),37,Top+22,21,Cream);
    D.Right(StateText,339,Top+22,17,Supply.Protected?Coral:On?Gold:Mist,182);
    D.Left(Pin?TEXT("已定位    方向键 20 mm    Shift 微调"):TEXT("准星跟随    G 定位    方向键移一格"),38,Top+51,15,Mist,301);
    D.Round(D.W-237,Top,217,70,12,DarkGlass);
    D.Left(FString::Printf(TEXT("手长 %.0f mm"),UI.P.GetBodyScale()*3500.),D.W-222,Top+21,15,Cream,150);
    D.Right(Zoom?TEXT("放大"):TEXT("Z"),D.W-36,Top+21,15,Zoom?Jade:Mist,50);
    const FString Label=Parent.Vault.ReadOnly?TEXT("当前只读"):Parent.Vault.Dirty?TEXT("未保存 · F5 重试"):
        Parent.Pending.IsValid()?TEXT("正在保存"):TEXT("与实验桌共用器材盒");
    D.Left(PlacementHost&&!Parent.Vault.Dirty&&!Parent.Vault.ReadOnly&&!Parent.Pending.IsValid()?
        FString::Printf(TEXT("承载面  #%d"),PlacementHost):Label,D.W-222,Top+50,15,Parent.Vault.Dirty?Coral:Mist,190);
    auto Proj=[&](FVector UU)
    {
        const auto V=D.HUD.Project(UU);return Pt(V.X/D.S,V.Y/D.S);
    };
    const auto Color=Error.IsEmpty()?Hand>=0?Jade:Gold:Coral;
    const auto Look=UI.P.GetControlRotation().Vector();
    const auto Eye=UI.P.GetPawnViewLocation();
    const Pt Focus=Zoom||!P.ExplorerView.Active||P.ExplorerView.Corner?Pt(M,D.MY):Proj(P.ExplorerView.Marker);
    if(!Pin&&Focus.X>0&&Focus.Y>0&&Focus.X<D.W&&Focus.Y<D.H)
    {
        D.Round(Focus.X-4,Focus.Y-4,8,8,4,Dark);
        D.Round(Focus.X-2,Focus.Y-2,4,4,2,Cream);
    }
    const int Id=Hand>=0?Hand:Selected;
    const auto CursorFrame=CarryMap(PlacementHost);
    auto OnCarrier=[&](const FVector& PointUU){return Proj(CursorFrame.TransformPosition(PointUU/6.4)*6.4);};
    if(Site.Present&&((CursorFrame.TransformPosition(MM(Site))*6.4-Eye)|Look)>10.)
    {
        const auto Loc=Hand<0&&Selected>=0?L.Nodes[Selected]:Site;
        const auto S=Body(Id>=0?Id:0,Loc);
        const auto BB=Bounds(S);
        const double Z=(Id<0?BB.Min.Z:BB.Max.Z)+.6*6.4;
        const auto Mid=BB.GetCenter();
        auto Project=[&](int A,int B){return OnCarrier({A?BB.Max.X:BB.Min.X,B?BB.Max.Y:BB.Min.Y,Z});};
        Pt V[]={Project(0,0),Project(1,0),Project(1,1),Project(0,1)};
        const auto At=OnCarrier({Mid.X,Mid.Y,Z});
        if(At.X>0&&At.X<D.W&&At.Y>0&&At.Y<H)
        {
            for(int I=0;I<4;++I)
            {
                Pt A=V[I],B=V[(I+1)%4];
                if((A-B).Size()>D.W)continue;
                D.Stroke(A,B,RGB(0x102528,.85f),3.1f);D.Stroke(A,B,Color,1.6f);
            }
            if(Id>=Source||HandRail||(Id>=0&&L.Rail(Id)))
            {
                const auto Q=Along(Loc.Dir);
                const bool Rail=Id<Source;
                const double Sign=Rail&&!HandRail&&L.Travel(Id)==Stroke?-1.:1.;
                const Pt A=OnCarrier(FVector(Mid.X,Mid.Y,Z)+Q*(Sign*(Rail?10.:30.)*6.4));
                const Pt B=OnCarrier(FVector(Mid.X,Mid.Y,Z)+Q*(Sign*(Rail?21.:43.)*6.4));
                Pt Lateral=(B-A).GetSafeNormal();Lateral=Pt(-Lateral.Y,Lateral.X)*5.;
                D.Stroke(A,B,Color,2.5f);D.Tri(B,A+Lateral,A-Lateral,Color);
                if(Rail)
                {
                    const auto GoalPoint=MM(Loc)+Q*(40.*Sign);
                    const Pt GoalAt=OnCarrier((GoalPoint+FVector(0,0,10.4))*6.4);
                    D.Stroke(B,GoalAt,RGB(0xA1E5D1,.78f),1.6f);
                    D.Round(GoalAt.X-4,GoalAt.Y-4,8,8,4,Jade);
                }
            }
        }
    }
    if(Scan)
    {
        auto Live=SolidLayout();
        for(int I=0;I<PieceCount;++I)
        {
            if(!Live.Nodes[I].Present||!Copper(I)||!Reach(I)||!InSight(I))continue;
            const auto At=Proj(Transport(I).TransformPosition(MM(Live.Nodes[I])+FVector(0,0,12))*6.4);
            const auto F=Supply.Classify(I);
            using DeskCircuit::Feed;
            auto Hue=F==Feed::Positive?Orange:F==Feed::Negative?Blue:F==Feed::Fault?Coral:Mist;
            D.Round(At.X-8,At.Y-8,16,16,8,Dark);
            D.Text(F==Feed::Positive?TEXT("+"):F==Feed::Negative?TEXT("−"):F==Feed::Fault?TEXT("!"):TEXT("·"),At.X,At.Y,16,Hue);
        }
    }
    const bool Brief=FPlatformTime::Seconds()<Until;
    const bool AtRail=Id>=0&&(HandRail||L.Rail(Id));
    const FString Cursor=Id>=0?FString::Printf(TEXT("%s #%02d"),AtRail?TEXT("滑铜"):Name(Id),Id+1):TEXT("空手");
    const bool Adjustable=Hand>=0&&Hand<PieceCount&&DeskCircuit::Bin(Hand)==2;
    const FString Tip=Brief?Notice:Sliding?TEXT("滑动中，右键可停止"):!Error.IsEmpty()?Explain(Error):
        HandRail?TEXT("沿箭头滑动 40 mm   X 转向   放下后 F 推拉"):
        AtRail?FString::Printf(TEXT("行程 %.1f mm    F 推拉    Shift F 退回    左键移位"),L.Travel(Id)/1000.):
        Adjustable?FString::Printf(TEXT("铜条 %d mm    T 缩短 10    Shift T 缩短 1    最短后复原"),60-Retract):
        Hand>=0?TEXT("左键放置   X 旋转   右键取消"):
        Selected>=0?TEXT("左键拿起   Delete 收回"):TEXT("1 取供电口   2 取灯   让两排触点朝向彼此");
    const float Bar=H-127;
    D.Round(M-351,Bar,702,36,11,DarkGlass);
    D.Left(Cursor,M-333,Bar+18,16,Gold,127);
    D.Left(Tip,M-193,Bar+18,16,Brief?Gold:Error.IsEmpty()?Cream:Coral,524);
    D.Round(M-581,H-84,1162,73,12,DarkGlass);
    const TCHAR* Labels[]={TEXT("供电口"),TEXT("暖灯"),TEXT("铜块"),TEXT("铜条"),TEXT("木块"),TEXT("木条"),TEXT("搭木板"),TEXT("滑铜"),TEXT("冷灯")};
    const int BinIDs[]={0,2,1,3};
    for(int I=0;I<9;++I)
    {
        const float Left=M-570+I*127;
        const bool Highlighted=HandRail?I==7:Hand>=0&&(I==0?Hand==Source:I==1?Hand==LampOne:I==8?Hand==LampTwo:I<6&&Hand<PieceCount&&DeskCircuit::Bin(Hand)==BinIDs[I-2]);
        const int Count=I<2?int(!L.Nodes[Source+I].Present&&Hand!=Source+I):I<6?StockLeft(BinIDs[I-2]):int(!L.Nodes[LampTwo].Present&&Hand!=LampTwo);
        D.Round(Left,H-75,122,32,7,Highlighted?Jade:Pine);
        D.Left(FString::Printf(TEXT("%d  %s"),I+1,Labels[I]),Left+10,H-59,16,Highlighted?Ink:Cream,79);
        if(I<6||I==8)D.Right(FString::FromInt(Count),Left+111,H-59,15,Highlighted?Ink:I<4?Orange:I==8?Blue:Gold,27);
        if(I==7)D.Right(TEXT("短铜"),Left+115,H-59,13,Highlighted?Ink:Jade,42);
    }
    D.Text(TEXT("G 定位 / 跟随    滚轮调高低    X 转向    F 推拉    Z 放大    C 查线路    Ctrl Z / Y 撤销重做    ")+UI.Hint(TEXT("RoomWire"))+TEXT(" 退出"),
        M,H-27,15,Mist,1088);
}

// A push is an intent. The contact solver only sees the position read back
// from the collision component after the constrained motion has finished a step.
void FRoomWire::Push(int Stop,int HistoryDirection,bool Mechanical)
{
    using namespace FreeCircuit;
    const int Id=L.Slider;
    if(Hand>=0||Id<0)return;
    if(Sliding)
    {
        if(Stop==Goal)return;
        Replay=0;Passive=false;ImpactBlade.Reset();ImpactWood=0;Coast={};Motor={};
        Goal=Stop;
        if(L.Offset==Stop)Settle(TEXT("reverse"));
        return;
    }
    if(L.Offset==Stop)return;
    if(!Mechanical&&(!Reach(Id)||!InSight(Id))){Tell(TEXT("靠近并看向滑铜再推拉"));return;}
    if(FindBody(Cast<UPrimitiveComponent>(UI.P.GetMovementBaseObject()))==Id)
    {Tell(TEXT("请先走下滑铜"));return;}
    auto Other=L;Other.Clear(Id);
    Layout::Flags Ground{};
    if(!HasFooting(Other,Ground)){Tell(TEXT("滑铜正在承托上层，先拿开上面的物件"));return;}
    if(!ValidPose(Id,L.AtTravel(Stop))){Tell(TEXT("行程超界"));return;}
    RailVelocity=RailFraction=0.;Returning=false;BeforePush=L;Goal=Stop;Replay=HistoryDirection;Motor={};Coast={};Passive=false;
    Sliding=true;Until=0;
    if(Pin)Site=L.Nodes[Id];
    Note(TEXT("push"));
}
void FRoomWire::Advance(double Dt)
{
    using namespace FreeCircuit;
    if(!Sliding||Dt<=0.)return;
    const int Id=L.Slider;
    const int Sign=Goal>L.Offset?1:-1;
    if(Passive&&(!ImpactBlade.IsValid()||UI.B.WoodUnder(ImpactBlade.Get())!=ImpactWood||
       !UI.B.Articulated(ImpactWood)))
    {Settle(TEXT("detached"));return;}
    const int Left=FMath::Abs(Goal-L.Offset);
    const int Request=Passive?Coast.Advance(Dt,Left):Motor.Advance(Dt,Left);
    if(!Request)
    {
        if(Passive&&Coast.Speed==0.)Settle(TEXT("friction"));
        return;
    }
    FString Why;
    int Actual=SweepStep(Request,(L.Nodes[Id].Dir+(Sign<0?2:0))%4,Why);
    Actual=FMath::Clamp(Actual,0,Request);
    if(Actual)
    {
        const int Next=L.Offset+Sign*Actual;
        L.Nodes[Id]=L.AtTravel(Next);L.Offset=Next;
        if(Pin)Site=L.Nodes[Id];
        Refresh(TEXT("slide"),false);
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
        UE_LOG(LogTemp,Display,TEXT("WireStroke id=%d goal=%d requested=%d moved=%d actual=%d stop=%s a=%d b=%d frame=%llu"),
            Id,Goal,Request,Actual,L.Offset,Why.IsEmpty()?TEXT("none"):*Why,int(Supply.Lit(0)),int(Supply.Lit(1)),GFrameCounter);
    if(Passive && !Actual && Why==TEXT("Separating") && Coast.Speed>0.)return;
    if(L.Offset==Goal)Settle(TEXT("end"));
    else if(Actual!=Request||!Why.IsEmpty())Settle(Why.IsEmpty()?TEXT("solid"):*Why);
}
void FRoomWire::Settle(const TCHAR* Reason)
{
    using namespace FreeCircuit;
    if(!Sliding)return;
    Sliding=false;
    const bool Done=L.Offset==Goal;
    const bool Moved=!(L==BeforePush);
    if(Moved)
    {
        if(Replay&&Done)
        {
            auto& From=Replay>0?Redo:Undo;
            auto& To=Replay>0?Undo:Redo;
            if(!From.IsEmpty()&&From.Last()==L){Remember(To,BeforePush);From.Pop();}
            else {Undo.Reset();Redo.Reset();}
        }
        else{Remember(Undo,BeforePush);Redo.Reset();}
        const auto Position=MM(L.Nodes[L.Slider]);
        UI.P.SoundEvent(ERoomCue::Pin,Position,TEXT("Slide"),.55);
    }
    if(Passive)
        UE_LOG(LogTemp,Display,TEXT("RailSettled frame=%llu world=%s part=%d start=%d actual=%d stop=%s a=%d b=%d"),
            GFrameCounter,*UI.B.CircuitWorldId(),L.Slider+1,BeforePush.Offset,L.Offset,Reason,int(Supply.Lit(0)),int(Supply.Lit(1)));
    Passive=false;ImpactBlade.Reset();ImpactWood=0;Coast={};Motor={};Replay=0;
    Hover();
    const FString Why=Reason;
    if(!Done)
    {
        if(Why==TEXT("friction"))Tell(TEXT("滑铜已停住 · 可继续施力"));
        else if(Why==TEXT("Support"))Tell(TEXT("前方缺少承托，滑铜已停止"));
        else if(Why==TEXT("Player"))Tell(TEXT("滑铜碰到角色，退后再按 F"));
        else if(Why==TEXT("Wood"))Tell(TEXT("被木件挡住，移开挡木后再按 F"));
        else if(Why==TEXT("stop")||Why==TEXT("blur")||Why==TEXT("leave")||Why==TEXT("flush"))
            Tell(TEXT("滑铜已停在当前位置"));
        else Tell(TEXT("滑铜受阻，清开路径再按 F"));
    }
    UE_LOG(LogTemp,Display,TEXT("WireRest id=%d goal=%d actual=%d reason=%s edited=%d a=%d b=%d frame=%llu"),
        L.Slider,Goal,L.Offset,Reason,int(Moved),int(Supply.Lit(0)),int(Supply.Lit(1)),GFrameCounter);
    Refresh(Done?TEXT("rest"):TEXT("stopped"),Moved);
}

// For a near edge, only a real, unoccluded part of the shared patch counts.
// An overhang seen beside a wall cannot be used as a placement anchor.
bool FRoomWire::PatchVisible(Pose P,int Id) const
{
    const auto Anchor=MM(P)+FVector(0,0,.15);
    const auto Size=Bounds(FreeCircuit::Body(Id<0?0:Id,P)).GetExtent()/6.4;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WireBearing),false,&UI.P);
    if(Id>=0)SkipSelf(Query,Id);
    for(int X:{0,-1,1})for(int Y:{0,-1,1})
    {
        const FVector Q=Anchor+FVector(X*Size.X*.74,Y*Size.Y*.74,0);
        if(!Sightline(Q,Id,false))continue;
        FHitResult Hit;
        if(UI.P.GetWorld()->LineTraceSingleByChannel(Hit,Q*6.4,(Q-FVector(0,0,.5))*6.4,ECC_Visibility,Query)&&
           !Hit.bStartPenetrating&&Hit.ImpactNormal.Z>.999&&FMath::Abs(Hit.ImpactPoint.Z/6.4-MM(P).Z)<.01)
            return true;
    }
    return false;
}
int FRoomWire::StockLeft(int Kind) const
{
    const bool Draft=Hand>=0&&Hand<FreeCircuit::PieceCount&&!MovingItem()&&DeskCircuit::Bin(Hand)==Kind;
    return Parent.Box.Remaining(Kind)-int(Draft);
}


// ELASTIC-01. Store wood-local millimetres. Negative mobile IDs refer to the current guided prism.
FString FRoomWire::PackLines() const
{
    FString Out;
    for(const auto& Q:Lines)
        Out+=FString::Printf(TEXT(";%d,%d,%d,%d,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f"),
            Q.Base,Q.EndId,Q.Kind,Q.Stiff,Q.PostId,Q.Rest,Q.A.X,Q.A.Y,Q.A.Z,Q.B.X,Q.B.Y,Q.B.Z);
    return Out.IsEmpty()?Out:FString(TEXT(";MB1"))+Out;
}
bool FRoomWire::LoadLines(const FString& S)
{
    Lines.Reset();
    TArray<FString> Rows;S.ParseIntoArray(Rows,TEXT(";"),true);
    if(Rows.Num()&&Rows[0]==TEXT("MB1"))Rows.RemoveAt(0);
    else if(Rows.Num()&&Rows[0].Contains(TEXT("MB")))return false;

    for(auto& Row:Rows)
    {
        TArray<FString> Values;Row.ParseIntoArray(Values,TEXT(","),false);
        if(Values.Num()!=12)return false;
        FLineLink Q;
        int* Keys[]={&Q.Base,&Q.EndId,&Q.Kind,&Q.Stiff,&Q.PostId};
        for(int J=0;J<5;++J)if(!LexTryParseString(*Keys[J],*Values[J]))return false;
        double* Data[]={&Q.Rest,&Q.A.X,&Q.A.Y,&Q.A.Z,&Q.B.X,&Q.B.Y,&Q.B.Z};
        for(int J=0;J<7;++J)if(!LexTryParseString(*Data[J],*Values[J+5])||!FMath::IsFinite(*Data[J])||FMath::Abs(*Data[J])>8000.)return false;
        if(Q.Base<=0||Q.EndId==0||Q.EndId< -FreeCircuit::FieldSize||Q.Kind<1||Q.Kind>2||Q.Rest<1.||Q.Stiff<1||Q.Stiff>4||
           Lines.ContainsByPredicate([&](const FLineLink& X){return X.Base==Q.Base&&X.EndId==Q.EndId&&X.A.Equals(Q.A,.001)&&X.B.Equals(Q.B,.001);}))return false;
        Lines.Add(Q);
    }
    return true;
}
bool FRoomWire::Resolve(const FLineLink& Q,FVector& A,FVector& B,UBoxComponent*& Leaf,bool& Blocked) const
{
    Leaf=nullptr;Blocked=false;
    FTransform Anchor;FVector Ext;
    auto* Root=Material(Q.Base,Anchor,Ext);
    if(!Root||(Q.A.GetAbs()-Ext).GetMax()>.3)return false;
    A=Anchor.TransformPosition(Q.A*6.4)/6.4;
    FCollisionQueryParams Trace(SCENE_QUERY_STAT(ElasticLine),false,&UI.P);
    Trace.AddIgnoredComponent(Root);
    if(Q.Rail())
    {
        FWireContact Contact;
        if(!SampleAt(-Q.EndId-1,Contact)||Contact.PartId!=-Q.EndId)return false;
        B=Contact.SampleMM+Transport(-Q.EndId-1).TransformVectorNoScale(Q.B);
        if((Q.B.GetAbs()-Contact.ExtentMM).GetMax()>.3)return false;
        SkipSelf(Trace,-Q.EndId-1);
    }
    else
    {
        Leaf=Material(Q.EndId,Anchor,Ext);
        if(!Leaf||Leaf==Root||(Q.B.GetAbs()-Ext).GetMax()>.3)return false;
        B=Anchor.TransformPosition(Q.B*6.4)/6.4;
        Trace.AddIgnoredComponent(Leaf);
    }
    Blocked=UI.P.GetWorld()->LineTraceTestByChannel(A*6.4,B*6.4,ECC_Visibility,Trace);
    return true;
}
void FRoomWire::StopRig()
{
    Rigging=false;PendingLine=FLineLink();RigMessage.Reset();
}
void FRoomWire::SaveLines(const TCHAR* Op)
{
    Parent.Save();
    UE_LOG(LogTemp,Display,TEXT("Tether op=%s frame=%llu count=%d stock=%lld lines=%s"),Op,GFrameCounter,Lines.Num(),UI.B.BalanceMM3,*PackLines());
}
void FRoomWire::DropRail(int Id)
{
    GuideMotion.Remove(Id);
    HaveUndo=HaveRedo=false;
    if(Lines.RemoveAll([&](const FLineLink& Q){return Q.EndId==-Id-1;}))
    {RailVelocity=RailFraction=0.;Returning=false;UI.Notice(TEXT("滑铜已移位，连接已收回"));}
}
bool FRoomWire::RigInput(FKey K,bool Ctrl,bool Shift)
{
    if(!Rigging)
    {
        if(K!=EKeys::Invalid||Ctrl||Hand>=0)return false;
        Rigging=true;Pin=Zoom=false;Index=0;PendingLine=FLineLink();RigMessage.Reset();
        UE_LOG(LogTemp,Display,TEXT("Tether op=tool frame=%llu count=%d"),GFrameCounter,Lines.Num());
        return true;
    }
    if(K==EKeys::RightMouseButton||K==EKeys::Escape||K==EKeys::R)
    {
        if(K==EKeys::RightMouseButton&&PendingLine.Base)
        {
            if(PendingLine.EndId)PendingLine.EndId=0;else PendingLine=FLineLink();
            RigMessage.Reset();
        }
        else End();
        return true;
    }
    if(Ctrl&&(K==EKeys::Z||K==EKeys::Y))
    {
        bool Back=K==EKeys::Z&&!Shift;
        if(Back?HaveUndo:HaveRedo)
        {
            auto Candidate=Back?PreviousLines:NextLines;
            for(const auto& Q:Candidate)
            {
                FVector A,B;UBoxComponent* Body;bool Block;
                if(!Resolve(Q,A,B,Body,Block)||Block){RigMessage=TEXT("原挂点不可用");return true;}
            }
            if(Back)NextLines=Lines;else PreviousLines=Lines;
            Lines=Candidate;HaveUndo=!Back;HaveRedo=Back;PendingLine=FLineLink();Index=0;SaveLines(Back?TEXT("undo"):TEXT("redo"));
        }
        return true;
    }
    if(Ctrl){End();return false;}
    if(K==EKeys::Tab){Index=Lines.Num()?(Index+1)%Lines.Num():0;PendingLine=FLineLink();RigMessage.Reset();return true;}
    auto RememberRig=[&](){PreviousLines=Lines;HaveUndo=true;HaveRedo=false;};
    if(K==EKeys::Delete&&Lines.IsValidIndex(Index))
    {
        RememberRig();Lines.RemoveAt(Index);Index=0;PendingLine=FLineLink();SaveLines(TEXT("remove"));RigMessage=TEXT("已取回");return true;
    }
    if(K==EKeys::One||K==EKeys::Two)
    {PendingLine.Kind=K==EKeys::One?2:1;RigMessage.Reset();return true;}
    if(K==EKeys::Three&&PendingLine.EndId)
    {
        FVector A,B;UBoxComponent* Leaf;bool Block;
        if(Resolve(PendingLine,A,B,Leaf,Block))
        {
            double Len=FVector::Dist(A,B);
            PendingLine.Rest=FMath::Max(1.,PendingLine.Kind==1?Len+80.:Len*(PendingLine.Rail()?.48:.46));
        }
        return true;
    }
    if(K==EKeys::MouseScrollUp||K==EKeys::MouseScrollDown){Shift=true;K=K==EKeys::MouseScrollUp?EKeys::Up:EKeys::Down;}
    if(K==EKeys::Up||K==EKeys::Down||K==EKeys::Left||K==EKeys::Right)
    {
        auto* Q=PendingLine.EndId?&PendingLine:!PendingLine.Base&&Lines.IsValidIndex(Index)?&Lines[Index]:nullptr;
        if(!Q)return true;
        if(K==EKeys::Down&&Q->Kind==1)
        {
            FVector A,B;UBoxComponent* Leaf;bool Block;
            if(!Resolve(*Q,A,B,Leaf,Block)||FVector::Dist(A,B)>Q->Rest-(Shift?1.:10.)+.01)
            {RigMessage=TEXT("先靠拢两端再缩短绳长");return true;}
        }
        if(Q!=&PendingLine)RememberRig();
        if(K==EKeys::Up||K==EKeys::Down)
            Q->Rest=FMath::Clamp(Q->Rest+(K==EKeys::Up?1.:-1.)*(Shift?1.:10.),1.,7000.);
        else Q->Stiff=FMath::Clamp(Q->Stiff+(K==EKeys::Right?1:-1),1,4);
        if(Q!=&PendingLine)SaveLines(TEXT("adjust"));
        return true;
    }
    if(K!=EKeys::Enter&&K!=EKeys::LeftMouseButton)return false;
    if(PendingLine.EndId&&K!=EKeys::Enter)return true;
    if(PendingLine.EndId)
    {
        FVector A,B;UBoxComponent* Leaf;bool Block=false;
        if(!Resolve(PendingLine,A,B,Leaf,Block)||Block){RigMessage=TEXT("直线受阻，请换挂点");return true;}
        RememberRig();
        Index=Lines.IndexOfByPredicate([&](const FLineLink& X){return X.Base==PendingLine.Base&&X.EndId==PendingLine.EndId&&X.A.Equals(PendingLine.A,.01)&&X.B.Equals(PendingLine.B,.01);});
        if(Index<0)Index=Lines.Add(PendingLine);else Lines[Index]=PendingLine;
        PendingLine=FLineLink();SaveLines(TEXT("attach"));End();UI.Notice(TEXT("已挂好 · Tab 逐条选择"));return true;
    }
    FHitResult H;
    const FVector Eye=UI.P.GetPawnViewLocation();
    FCollisionQueryParams Trace(SCENE_QUERY_STAT(ElasticPick),false,&UI.P);
    if(!UI.P.GetWorld()->LineTraceSingleByChannel(H,Eye,Eye+UI.P.GetControlRotation().Vector()*3500.*6.4*UI.P.GetBodyScale(),ECC_Visibility,Trace))
    {RigMessage=TEXT("请靠近挂点");return true;}
    FVector Local(0.);
    const int Id=PieceAt(UI.B.WoodUnder(H.GetComponent()),H.ImpactPoint,Local);
    auto* Part=UI.B.Parts.Find(Id);
    const FVector At=H.ImpactPoint/6.4;
    if(!PendingLine.Base)
    {
        if(!Part){RigMessage=TEXT("先瞄准木件挂点");return true;}
        PendingLine.Base=Id;PendingLine.A=Local;RigMessage.Reset();
        UE_LOG(LogTemp,Display,TEXT("Tether op=anchor base=%d at=%s"),Id,*At.ToString());return true;
    }
    FLineLink Q=PendingLine;FWireContact Contact;
    const int RailId=FindBody(H.GetComponent());if(L.Rail(RailId))FocusGuide(RailId);
    if(Part&&Q.Base!=Id){Q.EndId=Id;Q.PostId=UI.B.Articulated(Id)?UI.B.OnBoard(Id)->Installed.Post:0;Q.B=Local;}
    else if(Sample(Contact)&&FindBody(H.GetComponent())==Contact.PartId-1)
    {Q.EndId=-Contact.PartId;Q.B=Transport(L.Slider).InverseTransformVectorNoScale(At-Contact.SampleMM);}
    else{RigMessage=TEXT("第二点请选择另一件木料或滑铜");return true;}
    FVector A,B;UBoxComponent* Leaf;bool Block=false;
    if(!Resolve(Q,A,B,Leaf,Block)||Block||FVector::Dist(A,B)<2.){RigMessage=TEXT("挂点过近或直线受阻");return true;}
    const double Len=FVector::Dist(A,B);
    Q.Rest=FMath::Max(1.,Q.Kind==1?Len+80.:Len*(Q.Rail()?.48:.46));
    PendingLine=Q;RigMessage.Reset();
    UE_LOG(LogTemp,Display,TEXT("Tether op=preview id=%d length=%.3f rest=%.3f"),Q.EndId,Len,Q.Rest);return true;
}


// Direct link solver. K in N/m, D in Ns/m. Distances in mm and speeds in mm/s.
void FRoomWire::PullLines(double Dt)
{
    if(LastPull==GFrameCounter||Lines.IsEmpty()||Dt<=0.||UI.B.bDirty||UI.B.bReadOnly||Parent.Vault.ReadOnly||
       Parent.Opened||UI.Transition||!UI.InWorld||UI.P.bHarbor||UI.P.GetWorld()->IsPaused())return;
    LastPull=GFrameCounter;
    const double H=FMath::Min(.08,Dt);
    for(int J=Lines.Num()-1;J>=0;--J)
    {
        if(auto* Root=UI.B.OnBoard(Lines[J].EndId);Root&&Lines[J].PostId!=Root->Installed.Post)
        {
            Lines[J].PostId=Root->Installed.Post;
            SaveLines(TEXT("support-change"));
        }
        const auto Q=Lines[J];
        if(Q.Rail()&&Hand>=0)continue;
        if(Q.Rail()&&L.Rail(-Q.EndId-1))FocusGuide(-Q.EndId-1);
        FVector A,B;UBoxComponent* Leaf;bool Block;
        if(!Resolve(Q,A,B,Leaf,Block))
        {
            Lines.RemoveAt(J);HaveUndo=HaveRedo=false;Index=0;SaveLines(TEXT("unhook"));
            UI.Notice(TEXT("挂点已拆除或移动，连接已收回"));continue;
        }
        const double Size=FVector::Dist(A,B);
        if(Size<.01)continue;
        const FVector N=(B-A)/Size;
        const double Stretch=Size-Q.Rest;
        const double Hard=FMath::Pow(1.45,Q.Stiff-2.);
        if(Leaf)
        {
            if(Block)continue;
            FTransform RootPose;FVector Half;
            auto* Base=Material(Q.Base,RootPose,Half);
            if(!Base||Base==Leaf)continue;
            auto Inv=[](UBoxComponent* Body,FVector At,FVector Direction)
            {
                if(!Body->IsSimulatingPhysics())return 0.;
                auto& BI=Body->BodyInstance;
                auto C=BI.GetMassSpaceToWorldSpace();
                const FVector Arm=C.GetRotation().UnrotateVector((At*6.4-C.GetLocation()).Cross(Direction));
                const FVector T=BI.GetBodyInertiaTensor().ComponentMax(FVector(1.));
                return 1./FMath::Max(.001,double(Body->GetMass()))+(Arm*Arm).Dot(FVector(1./T.X,1./T.Y,1./T.Z));
            };
            const double Inverse=Inv(Base,A,N)+Inv(Leaf,B,N);
            auto Speed=[&](UBoxComponent* Body,FVector At){return Body->IsSimulatingPhysics()?Body->GetPhysicsLinearVelocityAtPoint(At*6.4).Dot(N)/6.4:0.;};
            const double V=Speed(Leaf,B)-Speed(Base,A);
            double Impulse=0.;
            if(Inverse>1.e-16)
            {
                if(Q.Kind==2&&Stretch>0.)Impulse=FMath::Max(0.,Hard*4.8*Stretch+.18*V)*1.e6*H;
                if(Q.Kind==1)Impulse=FMath::Max(0.,V+FMath::Min(Stretch/H,55.))/Inverse;
                Impulse=FMath::Min(Impulse,(FMath::Max(V,0.)+FMath::Clamp(Stretch/H,0.,900.))/Inverse);
                if(Impulse>0.)
                {
                    if(Leaf->IsSimulatingPhysics())Leaf->AddImpulseAtLocation(-N*(Impulse*6.4),B*6.4);
                    if(Base->IsSimulatingPhysics())Base->AddImpulseAtLocation(N*(Impulse*6.4),A*6.4);
                }
            }
            if(GFrameCounter%12==0&&FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
                UE_LOG(LogTemp,Display,TEXT("TetherDoor frame=%llu line=%d base=%d board=%d movingA=%d movingB=%d len=%.4f rest=%.4f rate=%.5f impulse=%.4f a=%.4f,%.4f,%.4f b=%.4f,%.4f,%.4f"),
                    GFrameCounter,J,Q.Base,Q.EndId,int(Base->IsSimulatingPhysics()),int(Leaf->IsSimulatingPhysics()),Size,Q.Rest,V,Impulse,A.X,A.Y,A.Z,B.X,B.Y,B.Z);
            continue;
        }
        if(Sliding&&!Passive)continue;
        FWireContact SampleNow;
        if(!Sample(SampleNow))continue;
        if(Sliding&&Passive)
        {
            RailVelocity=Coast.Speed*(Goal>L.Offset?1.:-1.);
            Sliding=false;Passive=false;Coast={};Returning=true;RailFraction=0.;
        }
        if(!Returning&&!Block&&((L.Offset==0&&N.Dot(SampleNow.Axis)>0.)||
            (L.Offset==FreeCircuit::Stroke&&N.Dot(SampleNow.Axis)<0.)))
        {
            if(GFrameCounter%24==0&&FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
                UE_LOG(LogTemp,Display,TEXT("TetherRail frame=%llu actual=%d speed=0 blocked=0 stop=end a=%d"),GFrameCounter,L.Offset,int(Supply.Lit(0)));
            continue;
        }
        if(Block&&FMath::Abs(RailVelocity)<.01)
        {
            if(Returning){Returning=false;Parent.Save();}
            if(GFrameCounter%24==0&&FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
                UE_LOG(LogTemp,Display,TEXT("TetherRail frame=%llu actual=%d speed=0 tension=0 blocked=1 stop=occluded a=%d"),GFrameCounter,L.Offset,int(Supply.Lit(0)));
            continue;
        }
        const FVector Along=SampleNow.Axis;
        FTransform AnchorPose;FVector AnchorSize;
        auto* AnchorBody=Material(Q.Base,AnchorPose,AnchorSize);
        const auto* SupportItem=UI.B.Parts.Find(L.Hosts[L.Slider]);
        auto* Support=SupportItem?SupportItem->Body.Get():nullptr;
        const FVector VA=AnchorBody&&AnchorBody->IsSimulatingPhysics()?AnchorBody->GetPhysicsLinearVelocityAtPoint(A*6.4)/6.4:FVector::ZeroVector;
        const FVector VB=Support&&Support->IsSimulatingPhysics()?Support->GetPhysicsLinearVelocityAtPoint(B*6.4)/6.4:FVector::ZeroVector;
        double Integrated=0.;
        const int Steps=FMath::CeilToInt(H*480.);
        const double Step=H/Steps;
        const int Origin=L.Offset;
        double S=0.,Force=0.;
        for(int T=0;T<Steps;++T)
        {
            FVector Gap=B-A+Along*S;
            double Len=Gap.Size(),G=Gap.GetSafeNormal().Dot(Along);
            const double StretchRate=(VB-VA).Dot(Gap.GetSafeNormal())+RailVelocity*G;
            Force=!Block&&Q.Kind==2&&Len>Q.Rest?FMath::Max(0.,.40*Hard*(Len-Q.Rest)+.015*StretchRate):0.;
            Integrated+=Force*Step;
            const double V=RailVelocity-Force*G/.03584*Step;
            RailVelocity=FMath::Sign(V)*FMath::Max(0.,FMath::Abs(V)-400.*Step);
            if(!Block&&Q.Kind==1&&FMath::Abs(G)>.001&&RailVelocity*G>0.)
                RailVelocity=FMath::Sign(RailVelocity)*FMath::Min(FMath::Abs(RailVelocity),FMath::Max(0.,Q.Rest-Len)/(FMath::Abs(G)*Step));
            S+=RailVelocity*Step;
        }
        if(Integrated>0.&&AnchorBody!=Support)
        {
            auto ReactionJ=N*(Integrated*1.e6*6.4);
            if(AnchorBody&&AnchorBody->IsSimulatingPhysics())AnchorBody->AddImpulseAtLocation(ReactionJ,A*6.4);
            if(Support&&Support->IsSimulatingPhysics())Support->AddImpulseAtLocation(-ReactionJ,B*6.4);
        }
        RailFraction+=1000.*S;
        int Request=int(RailFraction);RailFraction-=Request;
        int SlideSign=Request>=0?1:-1;
        int Cap=SlideSign>0?FreeCircuit::Stroke-L.Offset:L.Offset;
        int Amount=FMath::Min(FMath::Abs(Request),Cap);
        FString Why;
        Passive=ImpactBlade.IsValid()&&Origin==BeforePush.Offset&&SlideSign>0;
        int Done=Amount?SweepStep(Amount,(L.Nodes[L.Slider].Dir+(SlideSign<0?2:0))%4,Why):0;
        Passive=false;
        if(Done)
        {
            const int Next=L.Offset+SlideSign*Done;
            L.Nodes[L.Slider]=L.AtTravel(Next);L.Offset=Next;
            if(Pin&&Selected==L.Slider)Site=L.Nodes[L.Slider];
            Returning=true;ImpactBlade.Reset();
            Refresh(TEXT("tether"),false);
        }
        if((Done!=Amount&&Why!=TEXT("Separating"))||(Request&&FMath::Abs(Request)>=Cap))
        {RailVelocity=RailFraction=0.;}
        if(Returning&&FMath::Abs(RailVelocity)<.001)
        {Returning=false;ImpactBlade.Reset();Parent.Save();}
        if((Done||GFrameCounter%24==0)&&FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
            UE_LOG(LogTemp,Display,TEXT("TetherRail frame=%llu actual=%d speed=%.3f tension=%.3f blocked=%d stop=%s a=%d"),GFrameCounter,L.Offset,RailVelocity,Force,int(Block),Why.IsEmpty()?TEXT("free"):*Why,int(Supply.Lit(0)));
    }
}
void FRoomWire::DrawLines(FRoomDraw& D) const
{
    using namespace Room;
    auto DrawLink=[&](const FLineLink& Q,bool Previewing,bool Highlight)
    {
        FVector A,B;UBoxComponent* Leaf;bool Block;
        if(!Resolve(Q,A,B,Leaf,Block))return;
        const double Length=FVector::Dist(A,B);
        const double Extra=FMath::Max(0.,Q.Rest-Length);
        const auto Tint=Block?Coral:Q.Kind==1?Gold:Jade;
        auto Screen=[&](FVector X){auto V=D.HUD.Project(X*6.4);return Pt(V.X/D.S,V.Y/D.S);};
        Pt Last=Screen(A);
        for(int I=1;I<=16;++I)
        {
            double F=I/16.;
            Pt Next=Screen(A+(B-A)*F-FVector(0.,0.,FMath::Min(Extra*.5,70.)*4.*F*(1.-F)));
            if(!Previewing||I%2){D.Stroke(Last,Next,Ink,4.f);D.Stroke(Last,Next,Tint,Highlight?3.f:1.8f);}
            Last=Next;
        }
        for(auto Point:{Screen(A),Screen(B)})D.Round(Point.X-4,Point.Y-4,8,8,4,Tint);
        if(Highlight)
            D.Left(FString::Printf(TEXT("#%d %s · %s   %.1f / %.1f mm   %s   档 %d"),FMath::Abs(Q.EndId),Q.Rail()?TEXT("滑铜"):TEXT("门板"),Q.Kind==1?TEXT("限长绳"):TEXT("橡胶带"),Length,Q.Rest,
                 Block?TEXT("遮挡停拉"):Extra>.2?TEXT("松弛"):TEXT("拉紧"),Q.Stiff),38,195,16,Tint,480);
    };
    if(Rigging)
    {
        D.Round(20,100,530,158,10,Base);
        FHitResult Hit;
        FVector Eye=UI.P.GetPawnViewLocation();
        const auto Look=UI.P.GetControlRotation().Vector();
        FCollisionQueryParams Query(SCENE_QUERY_STAT(RigSight),false,&UI.P);
        FString Target=TEXT("未命中");
        if(UI.P.GetWorld()->LineTraceSingleByChannel(Hit,Eye,Eye+Look*3500.*UI.P.GetBodyScale()*6.4,ECC_Visibility,Query))
        {
            int Wood=UI.B.WoodUnder(Hit.GetComponent());
            if(Wood>0)Target=FString::Printf(TEXT("%s #%d"),UI.B.Articulated(Wood)?TEXT("门板"):TEXT("固定木件"),Wood);
            else if(L.Slider>=0&&FindBody(Hit.GetComponent())==L.Slider)Target=FString::Printf(TEXT("滑铜 #%d"),L.Slider+1);
            else Target=TEXT("不可挂接");
            if(PendingLine.Base&&!PendingLine.EndId)
            {
                auto* Anchor=UI.B.Parts.Find(PendingLine.Base);
                if(Anchor&&Anchor->Body.IsValid())
                {
                    auto* Body=Anchor->Body.Get();
                    auto V=D.HUD.Project(Body->GetComponentLocation()+Body->GetComponentQuat().RotateVector(PendingLine.A)*6.4);
                    Pt From(V.X/D.S,V.Y/D.S),To(D.MX,D.MY);
                    D.Round(From.X-5,From.Y-5,10,10,5,Gold);
                    for(int J=0;J<18;J+=2)D.Stroke(From+(To-From)*(J/18.),From+(To-From)*((J+1)/18.),Gold,1.8f);
                }
            }
        }
        D.Round(D.MX-4,D.MY-4,8,8,4,Ink);D.Round(D.MX-2,D.MY-2,4,4,2,Cream);
        D.Round(D.MX-83,D.MY+32,166,32,8,Base);
        D.Text(Target,D.MX,D.MY+48,16,Cream,154);
        D.Left(PendingLine.EndId?TEXT("预览 · 回车安装或换挂同一端    3 推荐长度"):PendingLine.Base?TEXT("第二点 · 选另一木件或滑铜"):TEXT("第一点 · 选木料   1 橡胶带   2 普通绳"),38,121,17,Cream,490);
        D.Left(TEXT("左键选点    ↑↓ 长度    Shift 微调    ←→ 软硬"),38,146,15,Mist,480);
        D.Left(TEXT("Tab 选带    Delete 拆下    Ctrl Z / Y    右键退一步    Esc 退出"),38,169,15,Mist,490);
        D.Left(RigMessage.IsEmpty()?FString::Printf(TEXT("待装 %s   已挂 %d 条"),PendingLine.Kind==2?TEXT("橡胶带"):TEXT("限长绳"),Lines.Num()):RigMessage,38,226,15,Gold,480);
    }
    for(int J=0;J<Lines.Num();++J)DrawLink(Lines[J],false,Rigging&&!PendingLine.EndId&&J==Index);
    if(Rigging&&PendingLine.EndId)DrawLink(PendingLine,true,true);
}



#include "PhysicsEngine/BodyInstance.h"
#include "Components/StaticMeshComponent.h"
namespace Mech01
{
    UStaticMeshComponent* Face(USceneComponent*,FVector,FVector,uint32,int,FQuat);
}
bool FDeskPower::MotorOn(int Id)const
{
    if(!Session||!Session->Wire)return false;
    auto& Wire=*Session->Wire;
    const auto* M=Wire.L.FindDrive(Id);
    if(!M)return false;
    auto Test=[&](int J){return FreeCircuit::Polarity(Wire.Supply,M->Leads[J],M->Leads[J+1]);};
    return Test(0)||Test(2)||Wire.Sliding;
}
bool FDeskPower::Equipped(int Id)const
{
    return Session&&Session->Wire&&Session->Wire->L.FindDrive(Id)!=nullptr;
}
bool FRoomWire::FitsDrive(const Arm& M) const
{
    auto* Pivot=UI.B.Hinges.Find(M.Key);
    if(!Pivot||UI.B.Severed.Contains(M.Key))return false;
    const auto& A=(*Pivot)->Installed;
    return A.Active()&&A.Post==M.Stand&&A.Board==M.Shaft&&UI.B.Parts.Contains(A.Post)&&UI.B.Parts.Contains(A.Board);
}
bool FRoomWire::LeadsFit(const Arm& M,const Layout& To)const
{
    if(!FitsDrive(M))return false;
    for(int J=0;J<4;++J)if(M.Leads[J]>=0)
    {
        const auto& P=To.Nodes[M.Leads[J]];
        if(!P.Present)return false;
    }
    return true;
}
void FRoomWire::ResetHardware(DriveLive& V)
{
    for(auto& Piece:V.Deco)if(Piece.IsValid())Piece->DestroyComponent();
    for(int I=0;I<4;++I){V.Cable[I].Reset();V.Pad[I].Reset();}
    V.Deco.Reset();
}
void FRoomWire::DropDrives()
{
    for(auto& It:Drives)ResetHardware(It.Value);
    Drives.Reset();
}
void FRoomWire::SyncRotor(const Arm& M,DriveLive& V,UBoxComponent* Body)
{
    auto* Pivot=UI.B.Hinges.FindChecked(M.Key).Get();
    const auto& Link=Pivot->Installed;
    const double CopperCoil=M.Bars[1]?M.CopperMM3(1)*8.96:0.;
    const double Bands=((M.Bars[2]?1.:0.)+(M.Bars[3]?1.:0.))*775.*8.96;
    V.Inertia=Pivot->BalanceAxis(CopperCoil,M.Diameter[1],Bands);
    UE_LOG(LogTemp,Display,TEXT("MotorAxis frame=%llu id=%d stand=%d shaft=%d body=%u blade=%d mass=%.4f J=%.11f expected=%.11f"),
        GFrameCounter,M.Key,M.Stand,M.Shaft,Body->GetUniqueID(),Link.First(),Body->GetMass(),V.Inertia,Pivot->Inertia);
}
void FRoomWire::StepDrives(double Dt)
{
    using namespace FreeCircuit;
    if(UI.P.bHarbor||UI.Transition||!UI.InWorld||!UI.B.Leased()||UI.B.bReadOnly||Parent.Vault.ReadOnly||Dt<=0.)return;
    for(auto It=Drives.CreateIterator();It;++It)
    {
        auto& V=It.Value();
        if(!L.FindDrive(It.Key())||!FitsDrive(V.Drawn))
        {
            if(V.Axle.IsValid()&&FitsDrive(V.Drawn))
            {
                Arm Bare=V.Drawn;Bare.Bars={};
                SyncRotor(Bare,V,V.Axle.Get());
            }
            ResetHardware(V);It.RemoveCurrent();
        }
    }
    // A conducting bridge between both feed rails cuts the common source
    // for all motor branches. An open lead belongs only to its own machine.
    auto Connected=[&](const Arm& M,int Index)
    {
        const int Id=M.Leads[Index];
        if(Id<0||Id==Hand||!L.Nodes[Id].Present)return -1;
        auto* Leaf=UI.B.Parts.FindChecked(M.Shaft).Body.Get();
        if(!Leaf||LeadDistance(M,Index)>290.)return -1;
        return Id;
    };
    bool Tripped=Supply.Protected;
    for(const auto& M:L.Drives)if(FitsDrive(M)&&M.Leads[2]!=Hand&&M.Leads[3]!=Hand&&Polarity(Supply,Connected(M,2),Connected(M,3)))
    {
        const auto& Driver=*UI.B.Hinges.FindChecked(M.Key);
        auto* Axle=UI.B.Parts.FindChecked(M.Shaft).Body.Get();
        const auto* Base=UI.B.Parts.FindChecked(M.Stand).Body.Get();
        if(Axle&&Base&&Axle!=Base&&Driver.Reading().Joint)
        {
            const auto& Axis=Driver.Installed;
            const auto At=Base->GetComponentTransform().TransformPosition(Driver.HubUU()-Driver.RootUU());
            auto Normal=Base->GetComponentQuat().RotateVector(Driver.Stator().RotateVector(Axis.W()));
            const auto Offset=Axis.W()*((70.-.5*Axis.Blank(UI.B.Parts.FindChecked(M.Shaft).Size).Z)*6.4);
            if(FVector::Distance(At+Base->GetComponentQuat().RotateVector(Driver.Stator().RotateVector(Offset)),
                Axle->GetComponentTransform().TransformPosition(Offset))>=1.8*6.4||
                Normal.Dot(Axle->GetComponentQuat().RotateVector(Axis.W()))<=.995||!LeadsFit(M,L))continue;
            const auto X=(Base->GetComponentQuat()*Driver.Stator()).UnrotateVector(Axle->GetComponentQuat().RotateVector(Axis.U()));
            const double Phase=FMath::RadiansToDegrees(FMath::Atan2(X.Dot(Axis.V()),X.Dot(Axis.U())));
            if(Commutator(M,Phase).Fault)Tripped=true;
        }
    }
    for(const auto& M:L.Drives)
    {
        if(!FitsDrive(M))continue;
        auto& V=Drives.FindOrAdd(M.Key);
        if(V.Last==GFrameCounter)continue;
        V.Last=GFrameCounter;
        const auto& Link=*UI.B.Hinges.FindChecked(M.Key);
        const auto& Record=UI.B.Parts.FindChecked(M.Shaft);
        auto* Body=Record.Body.Get();
        auto* Stand=UI.B.Parts.FindChecked(M.Stand).Body.Get();
        if(!Body||!Stand||!Body->IsSimulatingPhysics()||!Link.Reading().Joint)continue;
        if(V.Axle.Get()!=Body||V.Seat.Get()!=Stand||!(V.Drawn==M)||FMath::Abs(Link.Inertia-V.Inertia)>1.e-11)
        {
            ResetHardware(V);
            if(V.Axle.Get()!=Body)V.Initial=false;
            V.Drawn=M;V.Axle=Body;V.Seat=Stand;
            SyncRotor(M,V,Body);DrawHardware(M,V,Body,Stand);
        }
        const FTransform Station=Stand->GetComponentTransform(),Turn=Body->GetComponentTransform();
        for(int I=0;I<4;++I)if(M.Leads[I]>=0&&V.Cable[I].IsValid())
        {
            const int Key=M.Leads[I];
            const FVector Start=TerminalPoint(M,I);
            const auto Pose=Transport(Key);
            const FVector End=SiteMM(Key)+Pose.GetRotation().GetAxisZ()*10.;
            const auto Diff=End-Start;
            const bool Reaches=Diff.Size()<=290.&&Key!=Hand;
            auto* Strip=V.Cable[I].Get();
            const FVector Mid=Start+Diff.GetClampedToMaxSize(290.)*.5;
            Strip->SetWorldLocationAndRotation(Mid*6.4,FQuat::FindBetweenNormals(FVector::ForwardVector,Diff.GetSafeNormal()));
            Strip->SetWorldScale3D(FVector(FMath::Min(290.,Diff.Size()),1.5,1.5)*.064);
            if(auto* EndPad=V.Pad[I].Get())
            {
                EndPad->SetWorldLocationAndRotation(End*6.4,Pose.GetRotation());EndPad->SetVisibility(Reaches);
            }
        }
        const auto& RigAxis=Link.Installed;
        const FVector Axis=Station.TransformVectorNoScale(Link.Stator().RotateVector(RigAxis.W()));
        const FVector FieldAxis=Station.TransformVectorNoScale(Link.Stator().RotateVector(RigAxis.U()));
        const FVector Side=Station.TransformVectorNoScale(Link.Stator().RotateVector(RigAxis.V()));
        const FVector X=Turn.TransformVectorNoScale(RigAxis.U());
        const FVector Magnetic=Turn.TransformVectorNoScale(-RigAxis.V());
        const double Deg=FMath::RadiansToDegrees(FMath::Atan2(X.Dot(Side),X.Dot(FieldAxis)));
        const double Previous=V.Initial?V.Angle:Deg;
        const double Delta=std::remainder(Deg-Previous,360.);
        V.Angle=Deg;V.Unwrapped+=Delta;V.Initial=true;
        const bool Mobile=Stand->IsSimulatingPhysics();
        const FVector WR=Body->GetPhysicsAngularVelocityInRadians(),WS=Mobile?Stand->GetPhysicsAngularVelocityInRadians():FVector::ZeroVector;
        V.Speed=Axis.Dot(WR-WS);
        const double W=V.Speed;
        const FVector Origin=Station.TransformPosition(Link.HubUU()-Link.RootUU());
        const FVector Offset=RigAxis.W()*((70.-.5*RigAxis.Blank(Record.Size).Z)*6.4);
        const double Rho=(Turn.TransformPosition(Offset)-(Origin+Station.TransformVectorNoScale(Link.Stator().RotateVector(Offset)))).Size()/6.4;
        const bool Valid=Rho<1.8&&Axis.Dot(Turn.TransformVectorNoScale(RigAxis.W()))>.995&&LeadsFit(M,L);
        const double Coupling=Valid?FMath::Square(FMath::Max(0.,1.-FMath::Square(Rho/(1.5*M.Diameter[0])))):0.;
        auto Lead=[&](int I){return Connected(M,I);};
        int S=Polarity(Supply,Lead(0),Lead(1)),P=Polarity(Supply,Lead(2),Lead(3));
        const auto Old=V.Switch;
        V.Switch=Valid?Commutator(M,Deg):BrushState{};
        const bool PrevFault=V.Fault;
        V.Fault=Tripped||(V.Switch.Fault&&P);
        if(V.Fault)S=P=0;
        const bool Changed=PrevFault!=V.Fault||S!=V.Field||P!=V.Brush||Old.H!=V.Switch.H||Old.Fault!=V.Switch.Fault;
        V.Field=S;V.Brush=P;
        const int Steps=FMath::Max(1,FMath::CeilToInt(FMath::Abs(Delta)));
        double Torque=0.;int Gaps=0;
        for(int I=1;I<=Steps;++I)
        {
            const double Sweep=Delta*(double(I)/Steps-1.);
            const auto Sw=Valid?Commutator(M,Deg+Sweep):BrushState{};
            if(!Sw.H)++Gaps;
            const FVector R=FQuat(Axis,FMath::DegreesToRadians(Sweep)).RotateVector(Magnetic);
            Torque+=Field(M,Sw.Fault?0:S,P,Sw.H,Axis.Dot(R.Cross(FieldAxis)),Coupling,W).Torque/Steps;
        }
        const auto Exact=Field(M,S,P,V.Switch.H,Axis.Dot(Magnetic.Cross(FieldAxis)),Coupling,W);
        V.Electro=Torque;
        double Aero=.00014;
        for(auto& Mount:Link.Installed.Mounts)
        {
            const auto Size=UI.B.Parts.FindChecked(Mount.Id).Size;
            Aero+=.000115*(Size.X*Size.Y/4320.)*std::pow(FMath::Max(Size.X,Size.Y)/180.,3.);
        }
        const double Brake=.011*(.0033+Aero*FMath::Abs(W));
        double Eff=V.Inertia;
        if(Mobile)
        {
            const auto N=Stand->BodyInstance.GetMassSpaceToWorldSpace().GetRotation().UnrotateVector(Axis);
            const auto Diag=Stand->BodyInstance.GetBodyInertiaTensor();
            const double Inverse=(N*N).Dot(FVector(1./FMath::Max(1.,Diag.X),1./FMath::Max(1.,Diag.Y),1./FMath::Max(1.,Diag.Z)))*4.096e13;
            Eff=1./(1./FMath::Max(Eff,1.e-10)+Inverse);
        }
        V.Drag=FMath::Min(Brake,Eff*.88/Dt)*W;
        // Include dry bearing friction without reversing a coasting rotor.
        // No stored impulse is applied when an obstacle is taken away.
        const double Predicted=W+(Torque-V.Drag)*Dt/FMath::Max(1.e-10,Eff);
        V.Drag+=FMath::Clamp(Predicted*Eff/Dt,-.000010,.000010);
        const double Applied=Torque-V.Drag;
        double Sent=0.;
        if(FMath::Abs(Applied)>1e-10&&(FMath::Abs(Torque)>1.e-9||Body->IsAnyRigidBodyAwake()))
        {
            if(FMath::Abs(Torque)>1e-8&&FMath::Abs(W)<.15)Body->WakeRigidBody();
            Body->AddTorqueInRadians(Axis*(Applied*4.096e13),NAME_None,false);
            if(Mobile)Stand->AddTorqueInRadians(-Axis*(Applied*4.096e13),NAME_None,false);
            Sent=Applied;
        }
        if(PrevFault!=V.Fault)UE_LOG(LogTemp,Display,TEXT("MotorCutout frame=%llu id=%d tripped=%d"),GFrameCounter,M.Key,int(V.Fault));
        if(Changed||(GFrameCounter%6==0&&FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))))
        {
            auto Vec=[](const FVector& Xp){return FString::Printf(TEXT("%.7f,%.7f,%.7f"),Xp.X,Xp.Y,Xp.Z);};
            const auto Q=Station.GetRotation();
            if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
            {
                for(auto* Rigid:{Body,Stand})
                {
                    const auto Rot=Rigid->GetComponentQuat();
                    const bool Dynamic=Rigid->IsSimulatingPhysics();
                    const auto Angular=Dynamic?Rigid->GetPhysicsAngularVelocityInRadians():FVector::ZeroVector;
                    const auto Linear=Dynamic?Rigid->GetPhysicsLinearVelocity()/6.4:FVector::ZeroVector;
                    const auto Wlocal=Rigid->BodyInstance.GetMassSpaceToWorldSpace().GetRotation().UnrotateVector(Angular);
                    const double Joules=.5*(Linear.SizeSquared()*Rigid->GetMass()*1.e-12+(Wlocal*Wlocal).Dot(Rigid->BodyInstance.GetBodyInertiaTensor())/4.096e13);
                    UE_LOG(LogTemp,Display,TEXT("BearingBody frame=%llu link=%d body=%u sim=%d xyz=%s q=%.8f,%.8f,%.8f,%.8f com=%s mg=%.3f v=%s w=%s j=%.10f"),
                         GFrameCounter,M.Key,Rigid->GetUniqueID(),int(Dynamic),*Vec(Rigid->GetComponentLocation()/6.4),Rot.X,Rot.Y,Rot.Z,Rot.W,
                         *Vec(Rigid->GetCenterOfMass()/6.4),Rigid->GetMass(),*Vec(Linear),*Vec(Angular),Joules);
                }
            }
            const int Contact=Lead(0);
            UE_LOG(LogTemp,Display,TEXT("MobilePower frame=%llu link=%d moving=%d base=%u rotor=%u axis=%s p=%s q=%.8f,%.8f,%.8f,%.8f wr=%s ws=%s relative=%.8f drive=%.11f reaction=%.11f torque=%.11f host=%d end=%s range=%.4f field=%d brush=%d"),
                GFrameCounter,M.Key,int(Mobile),Stand->GetUniqueID(),Body->GetUniqueID(),*Vec(Axis),*Vec(Station.GetLocation()/6.4),Q.X,Q.Y,Q.Z,Q.W,
                *Vec(WR),*Vec(WS),W,Sent,Mobile?-Sent:0.,Torque,Contact>=0?L.Hosts[Contact]:0,*Vec(Contact<0?FVector::ZeroVector:SiteMM(Contact)),
                M.Leads[0]<0?0.:LeadDistance(M,0),S,P);
            UE_LOG(LogTemp,Display,TEXT("LeadReach frame=%llu link=%d len=%.4f,%.4f,%.4f,%.4f hosts=%d,%d,%d,%d"),
                GFrameCounter,M.Key,LeadDistance(M,0),LeadDistance(M,1),LeadDistance(M,2),LeadDistance(M,3),
                M.Leads[0]<0?-1:L.Hosts[M.Leads[0]],M.Leads[1]<0?-1:L.Hosts[M.Leads[1]],
                M.Leads[2]<0?-1:L.Hosts[M.Leads[2]],M.Leads[3]<0?-1:L.Hosts[M.Leads[3]]);
        }
        V.Still=FMath::Abs(W)<.15&&FMath::Abs(Torque)>.00001?V.Still+Dt:0.;
        if(Changed||((GFrameCounter%2==0||(Gaps>0&&FMath::Abs(Delta)>.1))&&FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))))
        {
            const auto& Q=Link.Reading();
            UE_LOG(LogTemp,Display,TEXT("MotorStep frame=%llu world=%s id=%d body=%u base=%u shaft=%d blade=%d dt=%.6f deg=%.6f total=%.6f w=%.6f a=%d b=%d h=%d field=%d brush=%d fault=%d steps=%d gaps=%d rho=%.5f Is=%.6f Ir=%.6f K=%.7f torque=%.10f loss=%.10f J=%.11f hit=%d hits=%u stuck=%d slide=%d"),
                GFrameCounter,*UI.B.CircuitWorldId(),M.Key,Body->GetUniqueID(),Stand->GetUniqueID(),M.Shaft,Link.Installed.First(),Dt,Deg,V.Unwrapped,W,
                V.Switch.Left,V.Switch.Right,V.Switch.H,S,P,int(V.Fault),Steps,Gaps,Rho,Exact.Is,Exact.Ir,Exact.K,Torque,V.Drag,V.Inertia,Q.HitId,Q.TimberHits,int(V.Still>.28),L.Offset);
        }
    }
}


void FRoomWire::DrawHardware(const Arm& M,DriveLive& V,UBoxComponent* Body,UBoxComponent* Stand)
{
    const auto& Part=UI.B.Parts.FindChecked(M.Shaft);
    const auto& Pivot=*UI.B.Hinges.FindChecked(M.Key);
    const auto& Axis=Pivot.Installed;
    const auto Q=Axis.Frame();
    const auto Len=Axis.Blank(Part.Size).Z;
    const auto StationQ=Pivot.Stator()*Q;
    const FVector Ref=Pivot.HubUU()/6.4-StationQ.GetAxisZ()*(.5*Len);
    const FVector Zero=Pivot.RootUU()/6.4;
    constexpr uint32 Ore=0xe57235,Amber=0xffbb62,Varnish=0x66341d,Wood=0xaf8050;
    auto PartBox=[&](bool Spin,FVector P,FVector D,uint32 Color,FQuat Rot=FQuat::Identity)
    {
        auto* Node=Mech01::Face(Spin?Body:Stand,(Spin?Q:StationQ).RotateVector(P)+(Spin?Axis.W()*(-.5*Len):Ref-Zero),D,Color,0,(Spin?Q:StationQ)*Rot);
        if(Node)V.Deco.Add(Node);
    };
    auto Line=[&](bool Spin,FVector A,FVector B,double W,uint32 Tint)
    {
        const auto T=B-A;if(T.Size()<.01)return;
        PartBox(Spin,(A+B)*.5,FVector(T.Size()+.03,W,W),Tint,FQuat::FindBetweenNormals(FVector::ForwardVector,T.GetSafeNormal()));
    };
    for(int J=0;J<2;++J)
    {
        const double Side=J?-1.:1.;
        if(M.Bars[0])
        {
            PartBox(false,FVector(Side*36.,0.,39.),FVector(5.,8.,78.),Wood);
            const double R=M.Diameter[0]*.5;
            for(int I=0;I<20;++I)
            {
                auto At=[&](int K){return FVector(34.*Side,R*FMath::Cos(K*PI*.1),70.+R*FMath::Sin(K*PI*.1));};
                Line(false,At(I),At(I+1),2.3+M.Turns[0]*.07,I%4?Ore:Amber);
            }
        }
        if(M.Bars[J+2])
        {
            const double Phi=FMath::DegreesToRadians(M.Phase*15.+180.*J);
            auto At=[&](double Deg){return FVector(11.*FMath::Cos(Phi+Deg*PI/180.),11.*FMath::Sin(Phi+Deg*PI/180.),25.);};
            for(int I=0;I<12;++I)
            {
                const FVector A=At(-87.+14.5*I),B=At(-87.+14.5*(I+1));
                PartBox(true,(A+B)*.5,FVector((A-B).Size(),1.4,10.),J?Ore:Amber,(B-A).Rotation().Quaternion());
            }
            const int End=J?M.B:M.A;
            if(End&&M.Bars[1])Line(true,At(0.),FVector(End==1?9.:-9.,0.,70.-M.Diameter[1]*.5),1.35,J?Ore:Amber);
        }
        if(M.Bars[J+4])
        {
            const double Phi=J?(M.Brush==2?12.:180.):0.;
            const auto Ray=FVector(FMath::Cos(Phi*PI/180.),FMath::Sin(Phi*PI/180.),0.);
            const double Z=J&&M.Brush==1?38.:25.;
            Line(false,Ray*20.,Ray*20.+FVector(0.,0.,Z),3.,Varnish);
            Line(false,Ray*20.+FVector(0.,0.,Z),Ray*11.65+FVector(0.,0.,Z),1.5,Amber);
        }
    }
    if(M.Bars[1])
    {
        const double R=M.Diameter[1]*.5;
        for(int I=0;I<24;++I)
        {
            auto At=[&](int K){return FVector(R*FMath::Cos(K*PI/12.),0.,70.+R*FMath::Sin(K*PI/12.));};
            Line(true,At(I),At(I+1),2.5+M.Turns[1]*.075,I%5?Amber:Varnish);
        }
    }
    for(int J=0;J<4;++J)if(M.Leads[J]>=0&&M.Leads[J]!=Hand)
    {
        const auto Tint=J%2?0x298c93u:0xdf6935u;
        auto* Lead=Mech01::Face(Stand,FVector::ZeroVector,FVector(1.,1.5,1.5),Tint,0,FQuat::Identity);
        auto* Patch=Mech01::Face(Stand,FVector::ZeroVector,FVector(5.,5.,1.),Tint,0,FQuat::Identity);
        V.Cable[J]=Lead;V.Pad[J]=Patch;
        if(Lead)V.Deco.Add(Lead);
        if(Patch)V.Deco.Add(Patch);
    }
}


void FRoomWire::PickDrive(bool Next)
{
    TArray<int> Order;
    const int Cross=UI.B.AimId();
    int Focus=0;
    for(auto& Item:UI.B.Hinges)
    {
        const auto& A=Item.Value->Installed;
        if(A.Active()&&!UI.B.Severed.Contains(A.LinkId)&&FVector::Dist(UI.P.GetPawnViewLocation(),Item.Value->Reading().Center*6.4)<3500.*6.4*UI.P.GetBodyScale())
        {
            Order.Add(A.LinkId);if(A.Contains(Cross))Focus=A.LinkId;
        }
    }
    Order.Sort();
    DriveId=Order.Num()?Next?Order[(Order.IndexOfByKey(DriveId)+1)%Order.Num()]:Focus?Focus:Order[0]:0;
    SetStep(0);
}
void FRoomWire::SetStep(int N)
{
    StepPart=N;Proposal=Arm{};ContactId=-1;Until=0.;
    if(!DriveId||!UI.B.Hinges.Contains(DriveId))return;
    const auto& A=UI.B.Hinges.FindChecked(DriveId)->Installed;
    if(auto* Present=L.FindDrive(DriveId))Proposal=*Present;
    else{Proposal.Key=DriveId;Proposal.Stand=A.Post;Proposal.Shaft=A.Board;}
    if(N==6){ContactId=Proposal.Leads[Terminal];if(ContactId<0)TurnDial(1);}
    UE_LOG(LogTemp,Display,TEXT("DriveChoice frame=%llu link=%d shaft=%d tab=%d"),GFrameCounter,DriveId,A.Board,N+1);
    if(N>=7)
    {
        ArmIndex=0;AnchorWood=0;OutputId=0;ChooseClip(1,false);
        if(!OutputId)ChooseClip(1,true);
        FirstPick=true;
    }
}
void FRoomWire::TurnDial(int Delta)
{
    TArray<int> Choices;
    for(int I=0;I<FreeCircuit::PieceCount;++I)
        if(!L.Rail(I)&&L.Nodes[I].Present&&FreeCircuit::Copper(I)&&Reach(I))Choices.Add(I);
    if(Choices.Num())ContactId=Choices[(Choices.IndexOfByKey(ContactId)+Delta+Choices.Num())%Choices.Num()];
}
void FRoomWire::Work(bool Remove)
{
    if(!FitsDrive(Proposal)){Tell(TEXT("请先对准支座和木轴用 Y、Y、U、Y 装整周轴"));return;}
    if(UI.B.bDirty||UI.B.bReadOnly||Parent.Vault.ReadOnly||UI.Transition||UI.P.bHarbor)
    {Tell(TEXT("请等木件保存完再操作"));return;}
    if(FVector::Dist(UI.P.GetPawnViewLocation(),UI.B.Hinges.FindChecked(DriveId)->Reading().Center*6.4)>3500.*6.4*UI.P.GetBodyScale())
    {Tell(TEXT("请走近木轴"));return;}
    const int N=StepPart;
    if(N>=7){FitWood(Remove);return;}
    const auto& Ax=UI.B.Hinges.FindChecked(DriveId)->Installed;
    const auto Rod=Ax.Blank(UI.B.Parts.FindChecked(Ax.Board).Size);
    if(!Remove&&(!Ax.Continuous||Rod.Z<70.+(N==0?Proposal.Diameter[0]:Proposal.Diameter[1])*.5+3.||
       FMath::Sqrt(Rod.X*Rod.X+Rod.Y*Rod.Y)*.5>=10.3))
    {Tell(TEXT("电刷内半径 10.3 mm，线包需轴向空间 · 可改用细长整周轴"));return;}
    Layout To=L;
    auto* Found=To.FindDrive(DriveId);
    Arm M=Found?*Found:Proposal;
    if(N==6)
    {
        if(!M.Bars[Terminal<2?0:Terminal+2]){Tell(TEXT("先装这个端子所属的线圈或触片"));return;}
        if(!Remove&&(ContactId<0||L.Rail(ContactId)||!L.Nodes[ContactId].Present||!Reach(ContactId)||!InSight(ContactId)))
        {Tell(TEXT("选可见的固定铜件接线，先用 Ctrl+J 摆好线路"));return;}
        if(!Remove&&FVector::Dist(TerminalPoint(M,Terminal),SiteMM(ContactId)+Transport(ContactId).GetRotation().GetAxisZ()*10.)>290.)
        {Tell(TEXT("引线超过 290 mm，请把接线件移近"));return;}
        M.Leads[Terminal]=Remove?-1:ContactId;
    }
    else
    {
        M.Bars[N]=0;
        if(Remove)
        {
            if(N==0)M.Leads[0]=M.Leads[1]=-1;
            if(N==1||N==2)M.A=0;
            if(N==1||N==3)M.B=0;
            if(N>=4)M.Leads[N-2]=-1;
        }
        else
        {
            if(N<2)
            {
                M.Turns[N]=Proposal.Turns[N];M.Diameter[N]=Proposal.Diameter[N];
                M.Gauge[N]=Proposal.Gauge[N];M.Sense[N]=Proposal.Sense[N];
            }
            if(N==2||N==3)
            {
                M.Phase=Proposal.Phase;
                if(N==2)M.A=Proposal.A;
                else M.B=Proposal.B;
                if((M.A||M.B)&&!M.Bars[1]){Tell(TEXT("先装转子绕组，或选不接引线"));return;}
            }
            if(N==5)M.Brush=Proposal.Brush;
            if(Found)*Found=M;
            auto Used=To.Reservation();
            int Need=M.Required(N);
            for(int I=0;I<24&&Need;++I)if(!Used[I]&&!Parent.Box.Saved().Pieces[I].Present())
            {M.Bars[N]|=1<<I;--Need;}
            if(Need){Tell(FString::Printf(TEXT("短铜还差 %d 件 · 减少匝数或线径，或取回别处的铜"),Need));return;}
        }
    }
    if(!FitsDrive(M)){Tell(TEXT("承载轴已分离 · 重新选择轴或装回"));return;}
    for(int Jack=0;Jack<4;++Jack)if(M.Leads[Jack]>=0&&!To.Nodes[M.Leads[Jack]].Present)
    {Tell(FString::Printf(TEXT("端子 %d 的接线件已移走 · 用 7 重选或拔线"),Jack+1));return;}
    if(Found)*Found=M;else if(M.Mask())To.Drives.push_back(M);
    if(!M.Mask()&&Found)To.Drives.erase(To.Drives.begin()+(Found-To.Drives.data()));
    if(!Change(To,Remove?TEXT("unwind"):TEXT("fabricate"),-1))return;
    UE_LOG(LogTemp,Display,TEXT("MotorPart frame=%llu link=%d step=%d remove=%d cut=%d short=%d long=%d material=%d ends=%d,%d,%d,%d A=%d B=%d brush=%d"),
        GFrameCounter,DriveId,N+1,int(Remove),L.Worked(),StockLeft(0),StockLeft(2),N<6&&!Remove?M.CopperMM3(N):0,
        M.Leads[0]+1,M.Leads[1]+1,M.Leads[2]+1,M.Leads[3]+1,M.A,M.B,M.Brush);
    SetStep(N);
    Tell(Remove?TEXT("已拆回 · 原铜件按号退回"):N==6?TEXT("引线已接好 · Tab 换端子"):TEXT("已加工并安装 · 按数字选下一件"));
}
void FDeskPower::ReleaseGuide(FKey K)
{
    if(Session&&Session->Wire&&!Session->Wire->ButtonsDown.IsEmpty())Session->Wire->ControlGuide(K,false);
}
void FRoomWire::ReturnGuides()
{
    if(ButtonsDown.IsEmpty())return;
    const auto Keys=ButtonsDown.Array();
    for(int Code:Keys)ControlGuide(Code==32?EKeys::SpaceBar:FKey(FName(*FString::Chr(TCHAR(Code)))),false);
}
bool FRoomWire::ControlGuide(FKey K,bool Press,bool Assign)
{
    const auto Name=K.ToString();
    const int Code=K==EKeys::SpaceBar?32:Name.Len()==1?int(Name[0]):0;
    if(Code!=32&&!Layout::Button(Code))return false;
    if(Assign&&Press&&Code!=32)
    {
        int I=L.Slider;
        if(!L.Rail(I)){Tell(TEXT("先用 Ctrl+J 放滑铜，L 选择轨道"));return true;}
        if(!ButtonsDown.IsEmpty()||Sliding||L.Offset){Tell(TEXT("先松开控制键，Shift+F 退回断位再绑定"));return true;}
        if(!Reach(I)||!InSight(I)){Tell(TEXT("请靠近并看向选中的滑铜再绑定"));return true;}
        auto To=L;
        To.Controls[I]=L.Controls[I]==Code?0:Code;
        if(Change(To,TEXT("assign"),-1))
        {
            UE_LOG(LogTemp,Display,TEXT("GuideBind frame=%llu rail=%d key=%d"),GFrameCounter,I,L.Controls[I]);
            Tell(FString::Printf(TEXT("滑铜 #%d  %s"),I+1,L.Controls[I]?*Name:TEXT("已解除按键")));
        }
        return true;
    }
    bool Bound=false;
    for(int Hot:L.Controls)if(Hot&&(Code==32||Hot==Code)){Bound=true;break;}
    if(!Bound||(!Press&&!ButtonsDown.Contains(Code)))return false;
    const int Saved=L.Slider;
    if(Press)ButtonsDown.Add(Code);else ButtonsDown.Remove(Code);
    for(int I=0;I<int(L.Controls.size());++I)
    {
        const int Hot=L.Controls[I];
        if(!Hot||!L.Rail(I)||(Code!=32&&Code!=Hot))continue;
        const bool On=ButtonsDown.Contains(32)||ButtonsDown.Contains(Hot);
        FocusGuide(I);
        if(On&&!Reach(I))Tell(TEXT("滑铜已超出操作距离，请走近"));
        else Push(On?FreeCircuit::Stroke:0,0,true);
        UE_LOG(LogTemp,Display,TEXT("GuideInput frame=%llu key=%d down=%d rail=%d aim=%d travel=%d moving=%d"),
            GFrameCounter,Code,int(Press),I,int(On),L.Offset,int(Sliding));
    }
    FocusGuide(Saved);
    return true;
}
bool FRoomWire::DriveKey(FKey K,bool Ctrl,bool Shift)
{
    if(!Ctrl&&ControlGuide(K,true,Shift))return true;
    if(Ctrl&&!ButtonsDown.IsEmpty()){End();return false;}
    if(!ButtonsDown.IsEmpty()&&K!=EKeys::Escape&&K!=EKeys::RightMouseButton&&K!=EKeys::L&&K!=EKeys::Q&&K!=EKeys::Z&&!Ctrl)return true;
    if(Sliding&&K!=EKeys::F&&K!=EKeys::L&&K!=EKeys::Escape&&K!=EKeys::RightMouseButton)return true;
    if(K==EKeys::Escape||K==EKeys::RightMouseButton){End();return true;}
    if(Ctrl&&(K==EKeys::Z||K==EKeys::Y)){History(K==EKeys::Y);SetStep(StepPart);return true;}
    if(Ctrl){End();return false;}
    if(K==EKeys::Q){PickDrive(true);return true;}
    if(K==EKeys::L&&L.Slider>=0)
    {
        for(int J=1;J<=int(L.Parked.size());++J)
        {
            int I=(L.Slider+J)%int(L.Parked.size());
            if(L.Rail(I)){FocusGuide(I);Tell(FString::Printf(TEXT("当前滑铜 #%d"),I+1));Render();Note(TEXT("selectGuide"));break;}
        }
        return true;
    }
    if(K==EKeys::F)
    {
        if(L.Slider<0){Tell(TEXT("先用随身布线做一只滑铜开关"));return true;}
        Push(Shift||(Sliding?Goal==FreeCircuit::Stroke:L.Offset==FreeCircuit::Stroke)?0:FreeCircuit::Stroke);return true;
    }
    const FKey Slots[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight};
    for(int J=0;J<8;++J)if(K==Slots[J]){if(J==6)Terminal=0;SetStep(J);return true;}
    if(!DriveId)return true;
    if(StepPart==8)
    {
        if(K==EKeys::M){SocketFace=FMath::Abs(SocketFace)%3+1;Clip.X=Clip.Y=Clip.Z=0;Until=0.;return true;}
        if(K==EKeys::X){SocketFace=SocketFace?-SocketFace:-3;Until=0.;return true;}
        if(K==EKeys::T){Lean=FMath::Clamp(Lean+(Shift?-5:5),-85,85);Until=0.;return true;}
        if(K==EKeys::Y){Twist=(Twist+(Shift?345:15))%360;if(Twist>180)Twist-=360;Until=0.;return true;}
    }
    if(K==EKeys::C&&StepPart==7&&OutputId)
    {
        Clip.Form=1-Clip.Form;Until=0.;return true;
    }
    if(K==EKeys::Nine)
    {
        if(StepPart==8&&!SetInstalled)ChooseAnchor(1);else SetStep(8);
        Until=0.;return true;
    }
    if(K==EKeys::Enter||K==EKeys::Delete){Work(K==EKeys::Delete);return true;}
    if(StepPart>=7)
    {
        if(K==EKeys::E){if(FirstPick)OutputId=0;FirstPick=false;ChooseClip(1,true);Until=0.;return true;}
        if(K==EKeys::Tab)
        {
            const int Limit=StepPart==7?5:3;Dial=(Dial+(Shift?Limit-1:1))%Limit;
            Until=0.;return true;
        }
        int Coarse=int(K==EKeys::Right)-int(K==EKeys::Left);
        int Fine=int(K==EKeys::Up)-int(K==EKeys::Down);
        if(Coarse||Fine)
        {
            FirstPick=false;
            if(!Dial)ChooseClip(Coarse+Fine,SetInstalled);
            else
            {
                int* Vals[]={&Clip.X,&Clip.Y,&Clip.Z,&Clip.Degrees};
                auto& X=*Vals[Dial-1];const int Limit=Dial==4?180:60000;
                X=FMath::Clamp(X+Fine+Coarse*(Dial==4?15:10),-Limit,Limit);
            }
            Until=0.;return true;
        }
    }
    if(K==EKeys::Tab){Terminal=(Terminal+(Shift?3:1))%4;SetStep(6);return true;}
    int D=int(K==EKeys::Right)-int(K==EKeys::Left);
    int H=int(K==EKeys::Up)-int(K==EKeys::Down);
    int N=StepPart;Until=0.;
    if(N<2)
    {
        Proposal.Diameter[N]=FMath::Clamp(Proposal.Diameter[N]+4*D,32,44);
        Proposal.Turns[N]=FMath::Clamp(Proposal.Turns[N]+4*H,8,40);
        if(K==EKeys::T)Proposal.Gauge[N]=Proposal.Gauge[N]==14?6:Proposal.Gauge[N]+2;
        if(K==EKeys::R)Proposal.Sense[N]*=-1;
    }
    if(N==2||N==3)
    {
        int& Lead=N==2?Proposal.A:Proposal.B;
        Lead=(Lead+D+3)%3;
        Proposal.Phase=FMath::Clamp(Proposal.Phase+H,-3,3);
    }
    if(N==5)Proposal.Brush=(Proposal.Brush+D+3)%3;
    if(N==6&&D)TurnDial(D);
    if(K==EKeys::Z)Zoom=!Zoom;
    if(K==EKeys::U&&UI.B.Hinges.Contains(DriveId))UI.B.Hinges.FindChecked(DriveId)->Act(TEXT("PivotTap"));
    if(K==EKeys::I||K==EKeys::O||K==EKeys::N||K==EKeys::V||K==EKeys::PageUp||K==EKeys::PageDown||K==EKeys::Home||K==EKeys::F8)return false;
    return true;
}


void FRoomWire::ShowMotor(FRoomDraw& D)const
{
    using namespace Room;
    if(!Winding)return;
    const float X=26.f,Y=94.f;
    D.Round(X,Y,466,401,14,RGB(0x102828,.965f));
    D.Left(TEXT("动力传递   /   轴与绕线"),X+18,Y+16,21,Cream,296);
    D.Left(FString::Printf(TEXT("短铜 %d   长铜 %d"),StockLeft(0),StockLeft(2)),X+300,Y+20,15,Gold,156);
    if(!FitsDrive(Proposal))
    {
        D.Left(TEXT("先退出工具，在寝室造整周轴"),X+18,Y+80,19,Gold,422);
        D.Left(TEXT("支座 104×104×20，顶面居中放 12×12×150 的木轴"),X+18,Y+124,16,Cream,432);
        D.Left(TEXT("空手看支座 Y，看木轴 Y，再 U 切居中、Y 确认"),X+18,Y+160,16,Cream,432);
        D.Left(TEXT("Esc 退出    Q 换轴    站近一点再试"),X+18,Y+251,16,Mist,432);return;
    }
    const auto& M=Proposal;
    const auto* V=Drives.Find(DriveId);
    const auto& A=UI.B.Hinges.FindChecked(DriveId)->Installed;
    D.Left(FString::Printf(TEXT("轴 %d   #%d → #%d  %s%s   夹件 %d   Q 换轴   9 关节"),DriveId,M.Stand,M.Shaft,A.Face>0?TEXT("+"):TEXT("−"),A.Axis==2?TEXT("Z"):A.Axis==0?TEXT("X"):TEXT("Y"),A.Mounts.Num()),X+18,Y+53,15,Mist,429);
    const TCHAR* Names[]={TEXT("固定线圈"),TEXT("转子线圈"),TEXT("半环 A"),TEXT("半环 B"),TEXT("电刷 1"),TEXT("电刷 2"),TEXT("接端子"),TEXT("夹装")};
    for(int I=0;I<8;++I)
    {
        const float Lx=X+14+110*(I%4),Ly=Y+83+(I/4)*34;
        bool Made=I<6?M.Bars[I]!=0:I==6?M.Leads[0]>=0&&M.Leads[1]>=0&&M.Leads[2]>=0&&M.Leads[3]>=0:A.Mounts.Num()>0;
        D.Round(Lx,Ly,105,29,5,StepPart==I?Jade:RGB(0x214441));
        D.Left(FString::Printf(TEXT("%d %s%s"),I+1,Names[I],Made?TEXT(" ·"):TEXT("")),Lx+5,Ly+5,14,StepPart==I?Ink:Made?Gold:Cream,98);
    }
    const int N=StepPart;
    FString What,Guide;
    if(N<2)
    {
        What=FString::Printf(TEXT("Ø%d mm   %d 匝   线径 %.1f mm   %s   木槽隔匝"),M.Diameter[N],M.Turns[N],M.Gauge[N]*.1,M.Sense[N]>0?TEXT("正绕"):TEXT("反绕"));
        Guide=TEXT("←→ 均径    ↑↓ 匝数    T 线径    R 绕向");
    }
    if(N==2||N==3)
    {
        const int End=N==2?M.A:M.B;
        What=FString::Printf(TEXT("弧铜 174°    绝缘缝 6°    %s    相位 %+d°"),End==1?TEXT("接 R1"):End==2?TEXT("接 R2"):TEXT("未接"),M.Phase*15);
        Guide=TEXT("←→ 选转子端   建议 A 接 R1、B 接 R2    ↑↓ 相位");
    }
    if(N==4||N==5)
    {
        What=FString::Printf(TEXT("触宽 2°    固定到支座    %s"),N==4?TEXT("+X"):M.Brush==0?TEXT("−X 正位"):M.Brush==1?TEXT("抬离"):TEXT("错位 · 可能短接"));
        Guide=N==4?TEXT("转轴接触面与半环同高"):TEXT("←→ 改刷位   同片接入两极触发保护");
    }
    if(N==6)
    {
        const TCHAR* End[]={TEXT("定子 S1"),TEXT("定子 S2"),TEXT("刷 1"),TEXT("刷 2")};
        What=FString::Printf(TEXT("%s  →  铜 #%d      现接  %d / %d / %d / %d"),End[Terminal],ContactId+1,M.Leads[0]+1,M.Leads[1]+1,M.Leads[2]+1,M.Leads[3]+1);
        Guide=TEXT("Tab 换端子    ←→ 选标记铜件    0 表示尚未连接");
        if(ContactId>=0&&L.Nodes[ContactId].Present)
        {
            auto P=D.HUD.Project((SiteMM(ContactId)+FVector(0.,0.,11.))*6.4);
            const float CX=P.X/D.S,CY=P.Y/D.S;
            D.Round(CX-6,CY-6,12,12,6,Gold);
            D.Round(CX+12,CY-16,118,30,5,Base);
            D.Left(FString::Printf(TEXT("铜 #%d"),ContactId+1),CX+19,CY-12,16,Cream,100);
        }
    }
    if(N>=7)
    {
        if(OutputId&&UI.B.Parts.Contains(OutputId))
        {
            const auto& Part=UI.B.Parts.FindChecked(OutputId);
            const auto S=Part.Size;
            const TCHAR* Values[]={TEXT("木件"),TEXT("U"),TEXT("V"),TEXT("轴向"),TEXT("角度")};
            What=FString::Printf(TEXT("%s #%d   %d×%d×%d   %s    [%s]"),N==8?TEXT("活动"):SetInstalled?TEXT("改夹"):TEXT("新增"),OutputId,S.X,S.Y,S.Z,
                *FString::Printf(TEXT("%+d / %+d / %+d  %d°"),Clip.X,Clip.Y,Clip.Z,Clip.Degrees),Values[Dial]);
            Guide=N==8?FString::Printf(TEXT("9 换承载件 #%d    Tab 选 U/V    E 已装    回车装"),AnchorWood):
                TEXT("Tab 逐项    ←→ 换件 / 粗移    ↑↓ 微调    E 已装");
            const auto& Rod=UI.B.Parts.FindChecked(A.Board);
            const auto* Pivot=UI.B.Hinges.FindChecked(DriveId).Get();
            auto Screen=[&](FVector Xp){auto T=D.HUD.Project(Xp*6.4);return Pt(T.X/D.S,T.Y/D.S);};
            const auto Root=Rod.Body->GetComponentTransform();
            FQuat Basis=A.Frame();FVector Zero=Root.GetLocation()/6.4;
            if(N==8&&SocketFace&&UI.B.Parts.Contains(AnchorWood))
            {
                FWoodAxis C;C.Continuous=true;C.Post=A.Board;C.PivotMember=AnchorWood;C.Port=SocketFace;C.Lean=Lean;C.BearingYaw=Twist;
                C.Along=Clip.X;C.Across=Clip.Y;
                FVector Point;FQuat Face;
                if(C.Socket(A,A.Blank(Rod.Size),FVector(UI.B.Parts.FindChecked(AnchorWood).Size),Point,Face))
                {
                    Basis=Face;
                    Zero+=Root.GetRotation().RotateVector(Point);
                }
            }
            auto Pos=[&](FVector V0){return Screen(Zero+Root.GetRotation().RotateVector(Basis.RotateVector(V0)));};
            auto O=Clip.At(A.Blank(Rod.Size).Z,Clip.SizeOf(FVector(S)).Z);
            if(N==7)
            {
                Guide=TEXT("C 切原形 / 等体积木球   E 已装   Tab 调点");
                if(Clip.Form)What=FString::Printf(TEXT("木球 #%d  R %.2f mm  %+d / %+d / %+d  %s"),OutputId,Clip.Radius(FVector(S)),Clip.X,Clip.Y,Clip.Z,Values[Dial]);
            }
            if(N==8&&SocketFace)
            {
                O=FVector(0.,0.,S.Z*.5+.35+.5*FMath::Abs(FMath::Tan(Lean*PI/180.))*FMath::Sqrt(double(S.X*S.X+S.Y*S.Y)));
                D.Stroke(Pos(FVector::ZeroVector),Pos(O*2.),Gold,2.f);
                What=FString::Printf(TEXT("承载 #%d  →  #%d   %s%s   %+d / %+d   斜 %d°   转 %d°"),AnchorWood,OutputId,SocketFace<0?TEXT("−"):TEXT("+"),
                    FMath::Abs(SocketFace)==1?TEXT("U"):FMath::Abs(SocketFace)==2?TEXT("V"):TEXT("W"),Clip.X,Clip.Y,Lean,Twist);
                Guide=TEXT("9 换承载   M 换面   X 翻面   T 倾斜   Y 方位   Tab 调点");
            }
            const auto Q=Clip.Rotation();
            const auto Xi=Q.RotateVector(FVector(.5*S.X,0.,0.)),Yi=Q.RotateVector(FVector(0.,.5*S.Y,0.));
            double R=0.;
            if(Clip.Form)
            {
                const double Rad=Clip.Radius(FVector(S));
                R=Rad+O.Size2D();
                for(int J=0;J<32;++J)for(int I=0;I<3;++I)
                {
                    auto Spot=[&](double Theta)
                    {
                        auto Point=O;Point[I]+=Rad*FMath::Cos(Theta);Point[(I+1)%3]+=Rad*FMath::Sin(Theta);return Pos(Point);
                    };
                    D.Stroke(Spot(PI*J/16.),Spot(PI*(J+1)/16.),Jade,1.5f);
                }
            }
            else for(double Sign:{-1.,1.})for(double K:{-1.,1.})
            {
                const auto Node=O+Xi*Sign+Yi*K;
                R=FMath::Max(R,Node.Size2D());
                const auto Z=FVector::UpVector*S.Z*.5;
                auto Tint=N==8?Gold:Jade;
                D.Stroke(Pos(Node+Z),Pos(Node-Z),Tint,1.6f);
                for(double Side:{-1.,1.})D.Stroke(Pos(Node+Z*Side),Pos(O+Z*Side+(Sign==K?Xi*Sign-Yi*K:Yi*K-Xi*Sign)),Tint,2.f);
            }
            auto Ring=[&](double T){return Pos(FVector(R*FMath::Cos(T),R*FMath::Sin(T),O.Z));};
            for(int J=0;J<40;J++)D.Stroke(Ring(PI*J/20.),Ring(PI*(J+1)/20.),Gold,1.15f);
            const auto Mark=SetInstalled?Pos(O):Screen(Part.Box.GetCenter()/6.4);
            D.Round(Mark.X-5,Mark.Y-5,10,10,5,Gold);
            const auto At=Pos(O);
            D.Round(At.X-4,At.Y-4,8,8,4,Jade);
            D.Left(FString::Printf(TEXT("R %.1f"),R),At.X+8,At.Y-15,14,Cream,98);
        }
        else
        {
            What=TEXT("放稳要装的木件，或按 E 选已装件");
            Guide=TEXT("8 固定到轴    9 选活动接点    Q 换整周轴");
        }
    }

    D.Left(What,X+18,Y+158,17,Cream,433);
    D.Left(Guide,X+18,Y+187,15,Mist,433);
    D.Left(N<6?FString::Printf(TEXT("耗铜 %d mm³ · 占 %d 短铜    回车确认    Delete 拆回"),M.CopperMM3(N),M.Required(N)):N>=7?TEXT("回车确认    Delete 单卸    黄圈为扫掠范围"):TEXT("回车确认    Delete 卸下    Ctrl+Z / Y 撤销与重做"),X+18,Y+215,15,Gold,427);
    D.Round(X+14,Y+249,438,82,8,RGB(0x081b1b));
    bool Out=false;
    if(auto* Wired=const_cast<Layout&>(L).FindDrive(DriveId))for(int J=0;J<4;++J)if(Wired->Leads[J]>=0&&LeadDistance(*Wired,J)>290.)Out=true;
    const TCHAR* State=Out?TEXT("超距断开 · 靠近恢复"):!V?TEXT("无电轴"):V->Fault?TEXT("短接保护"):!V->Field?TEXT("定子断电"):!V->Brush?TEXT("电刷断电"):!M.A||!M.B?TEXT("半环未接"):M.Brush==1?TEXT("电刷抬离"):!V->Switch.H?TEXT("绝缘缝 · 可轻拨"):V->Still>.28?TEXT("受阻"):TEXT("已接通");
    if(!V)
    {
        const auto& R=UI.B.Hinges.FindChecked(DriveId)->Reading();
        D.Left(TEXT("无电轴    可手推或由其他木件带动"),X+26,Y+261,16,Gold,413);
        D.Left(FString::Printf(TEXT("%+.1f°    %+.1f 转/分    电驱 0"),R.Angle,R.Speed/6.),X+26,Y+292,17,Cream,413);
    }
    else
    {
    D.Left(FString::Printf(TEXT("%s     定子 %s   电刷 %s   换向 %+d"),State,!V||!V->Field?TEXT("开路"):V->Field>0?TEXT("+−"):TEXT("−+"),!V||!V->Brush?TEXT("开路"):V->Brush>0?TEXT("+−"):TEXT("−+"),V?V->Switch.H:0),X+26,Y+261,16,V&&V->Fault?Coral:Jade,413);
    D.Left(FString::Printf(TEXT("%+.2f 圈    %+.1f 转/分    %+.3f mN·m"),V?V->Unwrapped/360.:0.,V?V->Speed*30./PI:0.,V?V->Electro*1000.:0.),X+26,Y+292,17,Cream,413);
    }
    D.Left(Until>FPlatformTime::Seconds()?Notice:TEXT("F 滑铜   L 换轨   U 轻拨   Z 放大   Esc 退出"),X+18,Y+344,16,Gold,428);
    D.Left(TEXT("8 固定   9 活动   Ctrl+J 布线   木件撤销请先退出"),X+18,Y+372,14,Mist,432);
    if(L.Slider>=0)
    {
        FString Keys;
        for(int I=0;I<int(L.Controls.size());++I)if(L.Controls[I])
            Keys+=FString::Printf(TEXT("   %c #%d  %d"),L.Controls[I],I+1,L.Travel(I)/1000);
        if(!Keys.IsEmpty())
        {
            auto* Support=UI.B.Parts.FindChecked(Proposal.Stand).Body.Get();
            if(Support)
            {
                const auto Pos=Support->GetComponentLocation()/6.4;
                D.Round(X,Y+482,468,42,10,RGB(0x112628,.92f));
                D.Left(FString::Printf(TEXT("座 #%d  X %.1f   Y %.1f   朝向 %+.1f°"),Proposal.Stand,Pos.X,Pos.Y,Support->GetComponentRotation().Yaw),X+18,Y+503,16,Cream,432);
            }
        }
        D.Round(X,Y+404,468,69,10,RGB(0x112628,.92f));
        D.Left(FString::Printf(TEXT("滑铜 #%d   %d mm%s"),L.Slider+1,L.Offset/1000,*Keys),X+18,Y+424,16,Gold,433);
        D.Left(TEXT("Shift+J / K 绑定或解除   按住推，松开退   空格合用"),X+18,Y+451,15,Mist,433);
    }
}


// Switching between independent drives never changes the shared wiring.
void FRoomWire::ChooseClip(int Delta,bool Installed)
{
    if(!FitsDrive(Proposal))return;
    const auto& A=UI.B.Hinges.FindChecked(DriveId)->Installed;
    TArray<int32> Choices;
    for(auto& Pair:UI.B.Parts)
    {
        const int N=Pair.Key;
        const bool On=A.Clamped(N);
        if(Installed)
        {
            if(StepPart==7&&On)Choices.Add(N);
            if(StepPart==8)
            {
                auto* C=UI.B.OnBoard(N);
                if(C&&C->Installed.PinJoint()&&C->Installed.Post==A.Board)Choices.Add(N);
            }
        }
        else if(!UI.B.BusyWood(N)&&(Pair.Value.Group||!UI.B.WouldLose(N))&&
            FVector::Dist(Pair.Value.Box.GetCenter(),UI.P.GetPawnViewLocation())<=3500.*6.4*UI.P.GetBodyScale())
            Choices.Add(N);
    }
    Choices.Sort();
    int At=Choices.IndexOfByKey(OutputId);
    if(At<0)At=Delta<0?0:-1;
    OutputId=Choices.Num()?Choices[(At+Delta+Choices.Num())%Choices.Num()]:0;
    SetInstalled=Installed;Dial=0;Clip=FTimberClip{};Clip.Id=OutputId;
    if(StepPart==7&&Installed)
    {
        if(auto* C=A.Mounts.FindByPredicate([&](const auto& T){return T.Id==OutputId;}))Clip=*C;
    }
    if(StepPart==8)
    {
        SocketFace=3;Lean=Twist=0;
        ArmIndex=A.Mounts.Num();ChooseAnchor(0);
        if(Installed)if(auto* C=UI.B.OnBoard(OutputId))
        {
            const auto& R=C->Installed;
            Clip.X=R.Along;Clip.Y=R.Across;Clip.Z=R.Height;AnchorWood=R.PivotMember;SocketFace=R.Port;Lean=R.Lean;Twist=R.BearingYaw;
        }
    }
}
void FRoomWire::ChooseAnchor(int Next)
{
    if(!FitsDrive(Proposal))return;
    const auto& A=UI.B.Hinges.FindChecked(DriveId)->Installed;
    ArmIndex=(ArmIndex+Next)%(A.Mounts.Num()+1);
    if(!ArmIndex){AnchorWood=A.Board;Clip.X=Clip.Y=Clip.Z=0;return;}
    const auto& C=A.Mounts[ArmIndex-1];
    AnchorWood=C.Id;Clip.X=Clip.Y=Clip.Z=0;
}
void FRoomWire::FitWood(bool Remove)
{
    if(!FitsDrive(Proposal)||!UI.B.Parts.Contains(OutputId))
    {Tell(TEXT("请先放稳独立木件，或 E 选已装件"));return;}
    auto& Builder=UI.B;
    auto ParentAxis=Builder.Hinges.FindChecked(DriveId);
    auto Next=ParentAxis->Installed;
    auto& Part=Builder.Parts.FindChecked(OutputId);
    if(UI.Power.MotorOn(DriveId)||!ParentAxis->Paused())
    {Tell(TEXT("先断开电源，等木轴停稳再操作"));return;}
    if(Remove&&!SetInstalled){Tell(TEXT("先按 E 选已装件，核准编号再卸"));return;}
    if(!Remove&&!SetInstalled&&FVector::Dist(Part.Box.GetCenter(),UI.P.GetPawnViewLocation())>3500.*UI.P.GetBodyScale()*6.4)
    {Tell(TEXT("原木料超出手长，请靠近再装"));return;}
    if(!Remove&&!SetInstalled&&Builder.BusyWood(OutputId)){Tell(TEXT("此件已被占用"));return;}
    FString Reason;
    bool Ok=false;
    if(StepPart==8)
    {
        if(Remove)
        {
            auto* H=Builder.OnBoard(OutputId);
            if(!H||!H->Installed.PinJoint()||H->Installed.Post!=Next.Board){Tell(TEXT("接点已变化"));return;}
            Builder.PivotTool=Builder.Hinges.FindChecked(H->Installed.LinkId);
            Ok=H->Restore(FWoodAxis(),Reason);
        }
        else
        {
            if(SetInstalled||Part.Group){Tell(TEXT("请先拆回活动件，组合件请用 8 固定"));return;}
            FWoodAxis S;S.Continuous=true;S.LinkId=Builder.NextLink;S.Post=Next.Board;S.Board=OutputId;
            S.Axis=2;S.Span=0;S.Face=1;S.PivotMember=AnchorWood;
            S.Port=SocketFace;S.Lean=Lean;S.BearingYaw=Twist;
            S.Along=Clip.X;S.Across=Clip.Y;S.Height=SocketFace?0:Clip.Z;
            auto Prior=Builder.PivotTool;
            Builder.PivotTool=MakeShared<FWoodPivot>(UI.P);
            Ok=Builder.PivotTool->Restore(S,Reason);
            if(!Ok)Builder.PivotTool=Prior;
        }
        if(Ok)Builder.Commit(UI.P,TEXT("随轴活动接点"),2);
    }
    else
    {
        auto Related=[&](int Id){return Id==OutputId||(Part.Group&&Builder.Parts.FindChecked(Id).Group==Part.Group);};
        for(auto& Pair:Builder.Hinges)
        {
            auto& Other=Pair.Value->Installed;
            if(Other.Post==Next.Board&&Other.PinJoint()&&Related(Other.PivotMember))
            {Tell(FString::Printf(TEXT("请先在 9 中拆活动接点 %d"),Other.LinkId));return;}
        }
        Next.Mounts.RemoveAll([&](const auto& C){return Related(C.Id);});
        if(!Remove)
        {
            for(auto& P:Builder.Parts)if(Related(P.Key))
            {
                if(!Next.Clamped(P.Key)&&!ParentAxis->Installed.Clamped(P.Key)&&Builder.BusyWood(P.Key))
                {Tell(TEXT("组内有件已被另一机构占用"));return;}
                auto T=Clip;T.Id=P.Key;
                auto Center=Clip.Rotation().RotateVector((P.Value.Box.GetCenter()-Part.Box.GetCenter())/6.4);
                T.X+=FMath::RoundToInt(Center.X);T.Y+=FMath::RoundToInt(Center.Y);
                T.Z+=FMath::RoundToInt(Center.Z+(Part.Size.Z-P.Value.Size.Z)*.5);
                Next.Mounts.Add(T);
            }
        }
        auto Problem=Builder.ClipError(Next);
        if(!Problem.IsEmpty())Reason=Problem;
        else Ok=ParentAxis->AttachSet(Next,Reason);
    }
    UE_LOG(LogTemp,Display,TEXT("DriveWork frame=%llu mode=%d link=%d wood=%d owner=%d remove=%d ok=%d x=%d y=%d z=%d angle=%d stock=%lld seq=%lld reason=%s"),
        GFrameCounter,StepPart+1,DriveId,OutputId,AnchorWood,int(Remove),int(Ok),Clip.X,Clip.Y,Clip.Z,Clip.Degrees,Builder.BalanceMM3,UI.WorldSequence(),*Reason);
    if(!Ok){Tell(Reason);return;}
    if(Remove)SetStep(StepPart);
    else{SetInstalled=true;Dial=0;}
    Tell(Remove?TEXT("已单独卸回 · 保留其余夹件"):StepPart==8?TEXT("接点可独立转动 · 9 继续"):TEXT("已固定 · 8 继续加件，E 换已装件"));
}



FTransform FRoomWire::Transport(int I)const
{
    if(I<0||I>=FreeCircuit::FieldSize||!L.Hosts[I])return FTransform::Identity;
    return CarryMap(L.Hosts[I]);
}
FTransform FRoomWire::CarryMap(int Key)const
{
    const auto* Part=UI.B.Parts.Find(Key);
    if(!Part||!Part->Body.IsValid())return FTransform::Identity;
    auto T=Part->Body->GetComponentTransform();const auto R=T.GetRotation();
    return FTransform(R,T.GetLocation()/6.4-R.RotateVector(Part->Box.GetCenter()/6.4));
}
bool FRoomWire::Plate(int Key,FBox& Box)const
{
    if(const auto* Part=UI.B.Parts.Find(Key)){Box=Part->Box;return true;}
    return false;
}
void FDeskPower::BindRig(int Id,bool Free)
{
    if(!Session||!Session->Wire)return;
    auto& W=*Session->Wire;
    auto& B=Session->UI.B;
    FBox Wood(ForceInit);
    if(!W.Plate(Id,Wood)||W.Sliding||Session->Vault.ReadOnly||B.bReadOnly)return;
    auto Prev=W.L;
    int Count=0;
    for(int I=0;I<FreeCircuit::FieldSize;++I)if(W.L.Nodes[I].Present)
    {
        if(Free)
        {
            if(W.L.Hosts[I]==Id){W.L.Hosts[I]=0;++Count;}
            continue;
        }
        const auto Bounds=FRoomWire::Bounds(FreeCircuit::Body(I,W.L.Nodes[I]));
        const auto Gap=Bounds.Max.ComponentMin(Wood.Max)-Bounds.Min.ComponentMax(Wood.Min);
        if(Gap.X>.01&&Gap.Y>.01&&FMath::Abs(Bounds.Min.Z-Wood.Max.Z)<.1&&!W.L.Hosts[I])
        {W.L.Hosts[I]=Id;++Count;}
    }
    if(Count)
    {
        W.Remember(W.Undo,Prev);W.Redo.Reset();W.Refresh(TEXT("carrier"),true);
    }
    B.PanelText=FString::Printf(TEXT("%s %d 件 · 木料 #%d"),Free?TEXT("解开承载"):TEXT("固定铜路到"),Count,Id);
    UE_LOG(LogTemp,Display,TEXT("WireCarry frame=%llu action=bind host=%d count=%d detach=%d"),GFrameCounter,Id,Count,int(Free));
}
DeskCircuit::Supply FRoomWire::SolveLive(const Layout& Live)const
{
    using namespace FreeCircuit;
    if(!Live.Mounted())return Solve(Live);
    DeskCircuit::Supply S;
    for(int I=0;I<DeskCircuit::NodeCount;++I)S.Nets[I]=I;
    struct FPatch
    {
        FVector Center,Half;
        FQuat Q;
        double Span(FVector N)const{return Q.UnrotateVector(N).GetAbs().Dot(Half);}
    };
    auto Get=[&](int I)
    {
        auto T=Transport(I);
        const auto Box=Bounds(Body(I,Live.Nodes[I]));
        return FPatch{T.TransformPosition(Box.GetCenter()/6.4),Box.GetExtent()/6.4,T.GetRotation()};
    };
    auto JoinFace=[](const FPatch& A,const FPatch& B)
    {
        const auto D=B.Center-A.Center;
        auto Test=[&](FVector N)
        {
            if(FMath::Abs(FMath::Abs(D.Dot(N))-A.Span(N)-B.Span(N))>.015)return false;
            const auto R=B.Q.UnrotateVector(N).GetAbs();if(R.GetMax()<.9999999)return false;
            for(auto V:{A.Q.GetAxisX(),A.Q.GetAxisY(),A.Q.GetAxisZ(),B.Q.GetAxisX(),B.Q.GetAxisY(),B.Q.GetAxisZ()})
                if(FMath::Abs(N.Dot(V))<.001&&FMath::Abs(D.Dot(V))>=A.Span(V)+B.Span(V)-.00001)return false;
            return true;
        };
        return Test(A.Q.GetAxisX())||Test(A.Q.GetAxisY())||Test(A.Q.GetAxisZ());
    };
    for(int I=0;I<PieceCount;++I)if(Copper(I)&&Live.Nodes[I].Present)
    {
        const auto A=Get(I);auto Stock=Body(I,Live.Nodes[I]);
        for(int J=0;J<I;++J)if(Copper(J)&&Live.Nodes[J].Present)
        {
            const bool Touch=Live.Hosts[I]==Live.Hosts[J]?Contact(Stock,Body(J,Live.Nodes[J]))==Relation::Face:JoinFace(A,Get(J));
            if(Touch)S.Join(I,J);
        }
        for(int J=Source;J<FieldSize;++J)if(Live.Nodes[J].Present)
        {
            const auto& P=Live.Nodes[J];auto T=Transport(J);
            FVector N=T.TransformVectorNoScale(FVector(DX(P.Dir),DY(P.Dir),0.));
            FVector Y=T.TransformVectorNoScale(FVector(-DY(P.Dir),DX(P.Dir),0.));
            for(int K=0;K<2;++K)
            {
                bool Touch=false;
                if(Live.Hosts[I]==Live.Hosts[J])Touch=TouchPad(P,K,Stock);
                else
                {
                    auto Start=T.TransformPosition(MM(P)+FVector(0.,0.,5.))+N*30.+Y*(K?20.:-20.);
                    auto D=A.Center-Start;
                    const auto Axis=T.GetRotation().GetAxisZ();
                    Touch=A.Q.UnrotateVector(N).GetAbs().GetMax()>.9999999&&FMath::Abs(D.Dot(N)-A.Span(N))<=.015&&
                        FMath::Abs(D.Dot(Y))<A.Span(Y)+8.&&FMath::Abs(D.Dot(Axis))<A.Span(Axis)+5.;
                    for(const auto& V:{A.Q.GetAxisX(),A.Q.GetAxisY(),A.Q.GetAxisZ()})
                        if(FMath::Abs(N.Dot(V))<.001&&FMath::Abs(D.Dot(V))>=A.Span(V)+8.*FMath::Abs(Y.Dot(V))+5.*FMath::Abs(Axis.Dot(V))-1.e-5)Touch=false;
                }
                if(Touch)S.Join(I,PoleP+(J-Source)*2+K);
            }
        }
    }
    S.Protected=S.Nets[PoleP]==S.Nets[PoleN];
    for(int J=0;J<2;++J)if(Live.Nodes[LampOne+J].Present)S.Lamps[J]=S.Evaluate(LampA+J*2,LampA+J*2+1);
    return S;
}


FVector FRoomWire::TerminalPoint(const Arm& M,int J)const
{
    auto& Pivot=*UI.B.Hinges.FindChecked(M.Key);
    const auto& Axis=Pivot.Installed;
    const auto& Part=UI.B.Parts.FindChecked(M.Shaft);
    const double X=(J&1)?-1.:1.;
    const FVector Tip=J<2?FVector(X*34.,0.,70.-M.Diameter[0]*.5):FVector((J==3&&M.Brush==2)?19.56:X*20.,(J==3&&M.Brush==2)?4.16:0.,J==3&&M.Brush==1?38.:25.);
    const auto Off=Pivot.Stator()*Axis.Frame();
    auto Local=(Pivot.HubUU()-Pivot.RootUU())/6.4+Off.RotateVector(Tip-FVector(0.,0.,.5*Axis.Blank(Part.Size).Z));
    return UI.B.Parts.FindChecked(M.Stand).Body->GetComponentTransform().TransformPosition(Local*6.4)/6.4;
}
double FRoomWire::LeadDistance(const Arm& M,int J)const
{
    const int I=M.Leads[J];if(I<0||!FitsDrive(M))return -1.;
    return FVector::Dist(TerminalPoint(M,J),SiteMM(I)+Transport(I).GetRotation().GetAxisZ()*10.);
}

void FRoomWire::FocusGuide(int I)
{
    if(!L.Rail(I)||I==L.Slider)return;
    if(L.Slider>=0)
    {
        auto& A=GuideMotion.FindOrAdd(L.Slider);
        A.Before=BeforePush;A.Stop=Goal;A.History=Replay;A.Wood=ImpactWood;
        A.Moving=Sliding;A.Return=Returning;A.Contact=Passive;
        A.Velocity=RailVelocity;A.Residual=RailFraction;A.HandStep=Motor;A.FreeStep=Coast;A.Blade=ImpactBlade;
    }
    auto A=GuideMotion.FindRef(I);GuideMotion.Remove(I);
    BeforePush=A.Before;Goal=A.Stop;Replay=A.History;ImpactWood=A.Wood;
    Sliding=A.Moving;Returning=A.Return;Passive=A.Contact;
    RailVelocity=A.Velocity;RailFraction=A.Residual;Motor=A.HandStep;Coast=A.FreeStep;ImpactBlade=A.Blade;
    L.Focus(I);
}

void FDeskPower::ExcludeCarried(const TSet<int>& Members,FCollisionQueryParams& Query)const
{
    if(!Session||!Session->Wire)return;
    auto& W=*Session->Wire;
    for(int I=0;I<FreeCircuit::FieldSize;++I)if(Members.Contains(W.L.Hosts[I]))W.SkipSelf(Query,I);
}

#include "Chaos/MassProperties.h"
#include "Physics/PhysicsInterfaceTypes.h"
#include "Chaos/ChaosEngineInterface.h"
void FRoomWire::SyncSeats()
{
    using namespace FreeCircuit;
    if(UI.P.bHarbor)return;
    for(auto& Edge:UI.B.Hinges)
    {
        auto& Pivot=*Edge.Value;
        const int Id=Pivot.Installed.Board;
        auto* Node=UI.B.Parts.Find(Id);
        if(!Node||!Node->Body.IsValid()||!Pivot.Installed.Continuous)continue;
        FString Signature=FString::FromInt(Node->Body->GetUniqueID());
        bool Extra=false;
        for(const auto& M:L.Drives)if(M.Stand==Id&&FitsDrive(M))
        {
            Extra=true;
            Signature+=FString::Printf(TEXT("/s%d:%d,%d,%d,%d"),M.Key,M.Mask(),M.CopperMM3(0),M.Diameter[0],M.Brush);
        }
        for(int J=0;J<PieceCount;++J)if(L.Hosts[J]==Id&&L.Nodes[J].Present&&J!=Hand)
        {
            Extra=true;auto SiteOn=L.Nodes[J];Signature+=FString::Printf(TEXT("/%d:%d,%d,%d"),J,SiteOn.X,SiteOn.Y,SiteOn.Z);
        }
        if(!Extra&&!SeatMass.Contains(-Id))continue;
        if(SeatMass.FindRef(-Id)==Signature)continue;
        if(Extra)SeatMass.Add(-Id,Signature);else SeatMass.Remove(-Id);
        if(auto* M=L.FindDrive(Edge.Key))
        {
            auto& V=Drives.FindOrAdd(Edge.Key);
            SyncRotor(*M,V,Node->Body.Get());
        }
        else Pivot.BalanceAxis();
    }
    for(int Key:UI.B.FrameMembers)
    {
        auto* Part=UI.B.Parts.Find(Key);
        if(!Part||!Part->Body.IsValid()||!UI.B.Unbolted.Contains(Key)||!Part->Body->IsSimulatingPhysics())
        {SeatMass.Remove(Key);continue;}
        auto* Support=Part->Body.Get();
        TArray<Chaos::FMassProperties> Items;
        const auto Home=Part->Box.GetCenter()/6.4;
        auto Add=[&](double Mass,FVector Pos,FVector Size,FQuat Q=FQuat::Identity)
        {
            if(Mass<=0.)return;
            auto& Props=Items.AddDefaulted_GetRef();
            Props.RotationOfMass=Chaos::FRotation3(Q);
            Props.CenterOfMass=Pos*6.4;Props.Volume=Size.X*Size.Y*Size.Z*6.4*6.4*6.4;Props.Mass=Mass;
            auto J=(FVector(Size.SizeSquared())-Size*Size)*(Mass*40.96/12.);
            Props.InertiaTensor=Chaos::FMatrix33(J.X,J.Y,J.Z);
        };
        Add(Part->VolumeMM3*.6,FVector::ZeroVector,FVector(Part->Size));
        FString Signature=FString::FromInt(Support->GetUniqueID());
        for(int I=0;I<PieceCount;++I)if(L.Hosts[I]==Key&&L.Nodes[I].Present&&I!=Hand)
        {
            const auto P=L.Nodes[I];auto D=Bounds(Body(I,P)).GetSize()/6.4;
            Add(D.X*D.Y*D.Z*(Copper(I)?8.96:.6),MM(P)+FVector(0.,0.,D.Z*.5)-Home,D);
            Signature+=FString::Printf(TEXT("/%d:%d,%d,%d,%d,%d"),I,P.X,P.Y,P.Z,P.Dir,P.Retract);
        }
        for(const auto& M:L.Drives)if(M.Stand==Key&&FitsDrive(M))
        {
            auto& Pivot=*UI.B.Hinges.FindChecked(M.Key);
            auto Q=Pivot.Stator()*Pivot.Installed.Frame();
            auto Start=(Pivot.HubUU()-Pivot.RootUU())/6.4-Q.GetAxisZ()*(Pivot.Installed.Blank(UI.B.Parts.FindChecked(M.Shaft).Size).Z*.5);
            for(int J=0;J<2;++J)
            {
                const double X=J?-1.:1.;
                if(M.Bars[0])Add(M.CopperMM3(0)*4.48,Start+Q.RotateVector(FVector(34.*X,0.,70.)),FVector(4.,M.Diameter[0],M.Diameter[0]),Q);
                if(M.Bars[J+4])Add(M.CopperMM3(J+4)*8.96,Start+Q.RotateVector(FVector(16.*X,0.,25.)),FVector(8.,3.,4.),Q);
            }
            Signature+=FString::Printf(TEXT("/m%d:%d,%d,%d"),M.Key,M.Mask(),M.CopperMM3(0),M.Diameter[0]);
        }
        if(SeatMass.FindRef(Key)==Signature&&FMath::Abs(Support->GetMass()-Support->BodyInstance.GetMassOverride())<1.)continue;
        SeatMass.Add(Key,Signature);
        const auto Sum=Chaos::Combine(Items);
        const auto& MX=Sum.InertiaTensor;
        const FVector Diagonal(MX.M[0][0],MX.M[1][1],MX.M[2][2]);
        auto& BI=Support->BodyInstance;
        BI.SetMassOverride(float(Sum.Mass),true);
        FPhysicsCommand::ExecuteWrite(BI.GetPhysicsActor(),[&](const FPhysicsActorHandle& Handle)
        {
            FPhysicsInterface::SetMassSpaceInertiaTensor_AssumesLocked(Handle,Diagonal);
            FPhysicsInterface::SetMass_AssumesLocked(Handle,float(Sum.Mass));
            FPhysicsInterface::SetComLocalPose_AssumesLocked(Handle,FTransform(Sum.RotationOfMass,Sum.CenterOfMass));
        });
        UE_LOG(LogTemp,Display,TEXT("SeatMass frame=%llu id=%d wood=%.3f total=%.3f components=%d"),GFrameCounter,Key,Part->VolumeMM3*.6,Support->GetMass(),Items.Num());
    }
}


// Resolve the actual material on a compound collider. Store positions
// in that piece, then map each end to its current dynamic owner.
UBoxComponent* FRoomWire::Material(int Id,FTransform& T,FVector& Half)const
{
    const auto* Raw=UI.B.Parts.Find(Id);
    if(!Raw||!Raw->Body.IsValid())return nullptr;
    if(UI.B.OnSpindle(Id))
    {
        for(const auto& It:UI.B.Hinges)
        {
            const auto& H=It.Value->Installed;
            const auto* C=H.Mounts.FindByPredicate([&](const auto& Item){return Item.Id==Id;});
            if(!C)continue;
            const auto& ParentWood=UI.B.Parts.FindChecked(H.Board);
            auto* Root=ParentWood.Body.Get();
            if(!Root)return nullptr;
            auto Dim=C->SizeOf(FVector(Raw->Size));
            const auto Q=H.Frame()*C->Rotation();
            const auto Center=H.Frame().RotateVector(C->At(H.Blank(ParentWood.Size).Z,Dim.Z));
            T=FTransform(Q,Center*6.4)*Root->GetComponentTransform();
            Half=Dim*.5;
            return Root;
        }
        return nullptr;
    }
    auto* Root=Raw->Body.Get();
    T=Root->GetComponentTransform();Half=Root->GetScaledBoxExtent()/6.4;return Root;
}
int FRoomWire::PieceAt(int BodyId,FVector World,FVector& Local)const
{
    FTransform T;FVector H;
    if(!Material(BodyId,T,H))return 0;
    Local=T.InverseTransformPosition(World)/6.4;
    if((Local.GetAbs()-H).GetMax()<=.1)return BodyId;
    for(const auto& Pair:UI.B.Hinges)if(Pair.Value->Installed.Board==BodyId)
    {
        for(const auto& C:Pair.Value->Installed.Mounts)if(Material(C.Id,T,H))
        {
            const FVector Test=T.InverseTransformPosition(World)/6.4;
            if(C.Form?Test.Size()<=H.X+.15:(Test.GetAbs()-H).GetMax()<=.15){Local=Test;return C.Id;}
        }
    }
    return 0;
}

