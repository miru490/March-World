#include "RoomUI.h"
#include "MechBench.h"
#include "WoodPivot.h"
#include "RoomStudio.h"
#include "StudyGameMode.h"
#include "StudyCharacter.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"

using namespace Room;

FRoomUI::FRoomUI(AStudyCharacter& Player):P(Player),B(Player.Builder),Display(*this){}
AStudyController* FRoomUI::Controller() const {return Cast<AStudyController>(P.GetController());}
bool FRoomUI::BPlan() const {return B.PlanSlot!=0;}
void FRoomUI::Notice(const FString& Text){B.Message(Text);}
const FString& FRoomUI::ProgressDirectory() const {return B.WorldDirectory;}
int64 FRoomUI::WorldSequence() const {return B.Sequence;}

void FRoomUI::InitKeys()
{
    Keys.Reset();
    FString Section=TEXT("移动与观察");
    auto Add=[&](FString Id,FString Name,FKey K,uint32 Mask=Walking,bool Hold=false,FString Prefix=FString(),FString Extra=FString())
    {
        FString Chord=Prefix+K.ToString();
        Keys.Add(Binding{Id,Name,Section,Chord,Extra,Chord,Mask,K,Hold,false,Extra});
    };
    Add(TEXT("Front"),TEXT("前进"),EKeys::W,Walking,true);
    Add(TEXT("Back"),TEXT("后退"),EKeys::S,Walking,true);
    Add(TEXT("Left"),TEXT("向左走"),EKeys::A,Walking,true);
    Add(TEXT("Right"),TEXT("向右走"),EKeys::D,Walking,true);
    Add(TEXT("Jump"),TEXT("跳跃"),EKeys::SpaceBar);
    Add(TEXT("Shrink"),TEXT("连续缩小"),EKeys::Q,Walking&~(Held|Loose),true);
    Add(TEXT("Grow"),TEXT("连续长大"),EKeys::E,Walking&~(Held|Loose),true);
    Add(TEXT("Tenth"),TEXT("一成身高"),EKeys::Zero,Walking&~(Held|Loose));
    Add(TEXT("Half"),TEXT("一半身高"),EKeys::L,Walking&~(Held|Loose));
    Add(TEXT("Reset"),TEXT("回到门口"),EKeys::R);
    Add(TEXT("Down"),TEXT("看向脚前"),EKeys::V,Building|Measure);
    Add(TEXT("Perspective"),TEXT("切换第一 / 第三人称"),EKeys::Home,Walking,false,{},TEXT("Shift+V"));
    Add(TEXT("Observe"),TEXT("锁定 / 跟随镜距"),EKeys::End,Walking,false,{},TEXT("Shift+B"));
    Add(TEXT("Closer"),TEXT("拉近镜头"),EKeys::MouseScrollUp,Walking,false,TEXT("Ctrl+"),EKeys::Equals.ToString());
    Add(TEXT("Farther"),TEXT("拉远镜头"),EKeys::MouseScrollDown,Walking,false,TEXT("Ctrl+"),EKeys::Hyphen.ToString());
    Add(TEXT("Shoulder"),TEXT("切换左右肩"),EKeys::X,Walking,false,TEXT("Ctrl+"));
    Add(TEXT("TurnL"),TEXT("左转 90°"),EKeys::Left);
    Add(TEXT("TurnR"),TEXT("右转 90°"),EKeys::Right);
    Add(TEXT("Square"),TEXT("摆正视角"),EKeys::N);
    Add(TEXT("Fine"),TEXT("切换微调精度"),EKeys::Period);
    Add(TEXT("YawL"),TEXT("视角微调 · 左"),EKeys::I);
    Add(TEXT("YawR"),TEXT("视角微调 · 右"),EKeys::O);
    Add(TEXT("PitchU"),TEXT("视角微调 · 上"),EKeys::PageUp);
    Add(TEXT("PitchD"),TEXT("视角微调 · 下"),EKeys::PageDown);
    Add(TEXT("Lift"),TEXT("跳高档位"),EKeys::J);
    Add(TEXT("Stride"),TEXT("助跑档位"),EKeys::K);
    Section=TEXT("快捷栏与方案");
    Add(TEXT("Bag"),TEXT("背包"),EKeys::Tab,Building);
    Add(TEXT("Design"),TEXT("方案"),EKeys::B,Building);
    Add(TEXT("SaveCard"),TEXT("另存方案"),EKeys::P,Bare|Plank|Kit|Select|Inspect);
    Add(TEXT("Next"),TEXT("下一格"),EKeys::MouseScrollDown,Building&~Transforming);
    Add(TEXT("Prev"),TEXT("上一格"),EKeys::MouseScrollUp,Building&~Transforming);
    const FKey Digits[]={EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight,EKeys::Nine};
    for(int i=1;i<=9;i++)Add(FString::Printf(TEXT("Slot%d"),i),FString::Printf(TEXT("快捷格 %d"),i),Digits[i-1],Building);
    Add(TEXT("Sample"),TEXT("取样或复制选组"),EKeys::MiddleMouseButton,Bare|Select|Inspect|Plank|Kit);
    Add(TEXT("Place"),TEXT("放置方案"),EKeys::LeftMouseButton,Plank|Kit);
    Add(TEXT("Inspect"),TEXT("查看 / 预选取材"),EKeys::LeftMouseButton,Bare);
    Add(TEXT("Scope"),TEXT("切换椅子取材范围"),EKeys::F,Bare|Take);
    Add(TEXT("Take"),TEXT("确认取材"),EKeys::Enter,Take);
    Add(TEXT("Recycle"),TEXT("预选回收"),EKeys::Delete,Inspect);
    Add(TEXT("RecycleYes"),TEXT("确认回收"),EKeys::Enter,Reclaim);
    Add(TEXT("Edit"),TEXT("精确输入"),EKeys::F4,Plank|Bare|Transforming);
    Add(TEXT("ApplySize"),TEXT("数字面板确认"),EKeys::Enter,Number);
    Add(TEXT("Fit"),TEXT("适配身高"),EKeys::T,Plank|Bare|Held);
    Add(TEXT("Snap"),TEXT("居中吸附"),EKeys::G,Bare|Plank|Kit);
    Add(TEXT("AlignX"),TEXT("齐边 X"),EKeys::H,Transforming|Plank|Kit);
    Add(TEXT("AlignY"),TEXT("齐边 Y"),EKeys::Y,Transforming|Plank|Kit);
    Add(TEXT("AlignZ"),TEXT("齐底"),EKeys::Z,Plank);
    Add(TEXT("Rotate"),TEXT("旋转组合 / 变换"),EKeys::Z,Kit|Transforming);
    Section=TEXT("木件与变换");
    Add(TEXT("Cancel"),TEXT("收起 / 取消 / 还原"),EKeys::RightMouseButton);
    Add(TEXT("Select"),TEXT("进入或退出选择"),EKeys::C,Building|Loose);
    Add(TEXT("PickPart"),TEXT("增减选择"),EKeys::LeftMouseButton,Select);
    Add(TEXT("Member"),TEXT("增减组内成员"),EKeys::T,Select);
    Add(TEXT("Group"),TEXT("成组"),EKeys::X,Select);
    Add(TEXT("Split"),TEXT("拆组"),EKeys::U,Select);
    Add(TEXT("Move"),TEXT("开始变换"),EKeys::M,Select|Inspect);
    Add(TEXT("MoveYes"),TEXT("提交变换"),EKeys::LeftMouseButton,Transforming);
    Add(TEXT("Plus"),TEXT("增加位移"),EKeys::Up,Transforming);
    Add(TEXT("Minus"),TEXT("减少位移"),EKeys::Down,Transforming);
    Add(TEXT("Axis"),TEXT("切换变换轴"),EKeys::F6,Transforming);
    Add(TEXT("Step"),TEXT("切换位移步长"),EKeys::F7,Transforming);
    Add(TEXT("WheelIncrease"),TEXT("滚动增加位移"),EKeys::MouseScrollUp,Transforming);
    Add(TEXT("WheelDecrease"),TEXT("滚动减少位移"),EKeys::MouseScrollDown,Transforming);
    Add(TEXT("Release"),TEXT("解除固定"),EKeys::Enter,Select|Inspect);
    Add(TEXT("Grip"),TEXT("拿起木件"),EKeys::LeftMouseButton,Loose);
    Add(TEXT("Drop"),TEXT("松开木件"),EKeys::LeftMouseButton,Held);
    Add(TEXT("Pin"),TEXT("重新固定"),EKeys::Enter,Loose);
    Section=TEXT("工具与历史");
    Add(TEXT("Measure"),TEXT("两点测距"),EKeys::F3,Bare|Plank|Select|Measure);
    Add(TEXT("Point"),TEXT("测量点"),EKeys::LeftMouseButton,Measure);
    Add(TEXT("Undo"),TEXT("撤销上次编辑"),EKeys::Z,Building,false,TEXT("Ctrl+"));
    Add(TEXT("Redo"),TEXT("重做编辑"),EKeys::Y,Building,false,TEXT("Ctrl+"));
    Add(TEXT("Hide"),TEXT("显示或隐藏界面"),EKeys::F8);
    Add(TEXT("Settings"),TEXT("按键与设置"),EKeys::F1);
    Add(TEXT("Help"),TEXT("操作一览"),EKeys::F2);
    Add(TEXT("ImportGlb"),TEXT("导入 GLB 模型"),EKeys::O,Bare|Plank|Kit|Take|Inspect,false,TEXT("Ctrl+"));
    Add(TEXT("EditGlb"),TEXT("调整已放置的摆件"),EKeys::M,Bare|Plank|Kit|Take|Inspect,false,TEXT("Ctrl+"));
    Section=TEXT("三月 · 拍摄");
    Add(TEXT("Wave"),TEXT("挥手打招呼"),EKeys::F6,Bare);
    Add(TEXT("Bow"),TEXT("轻鞠躬"),EKeys::F7,Bare);
    Add(TEXT("Portrait"),TEXT("正面 / 跟拍"),EKeys::F,Bare,false,TEXT("Ctrl+"));
    Section=TEXT("寝室 · 实验桌");
    Add(TEXT("DeskPower"),TEXT("铜与光"),EKeys::L,Bare,false,TEXT("Ctrl+"));
    Add(TEXT("RoomWire"),TEXT("随身布线"),EKeys::J,Bare|Plank|Kit,false,TEXT("Ctrl+"));
    if(FWoodPivot::Enabled())
    {
        Section=TEXT("木件 · 转轴");
        Add(TEXT("PivotPick"),TEXT("装轴 / 确认"),EKeys::Y,Bare|Inspect|Select);
        Add(TEXT("PivotPush"),TEXT("推开 / 换轴边"),EKeys::Z,Bare|Inspect);
        Add(TEXT("PivotPull"),TEXT("拉回 / 翻开向"),EKeys::X,Bare|Inspect);
        Add(TEXT("PivotRemove"),TEXT("拆轴 / 退回重选"),EKeys::BackSpace,Bare|Inspect);
        Add(TEXT("PivotTap"),TEXT("轻推 / 放置轴销"),EKeys::U,Bare|Inspect);
        Add(TEXT("PivotKind"),TEXT("选择装法 / 拔销"),EKeys::M,Bare);
        Add(TEXT("PivotUpper"),TEXT("装卸上轴套"),EKeys::Up,Bare);
        Add(TEXT("PivotLower"),TEXT("装卸下轴套"),EKeys::Down,Bare);
        Add(TEXT("Tether"),TEXT("挂绳与弹性带"),EKeys::R,Bare,false,TEXT("Ctrl+"));
        Add(TEXT("AxisAdd"),TEXT("在当前木件加轴"),EKeys::H,Bare|Inspect,false,TEXT("Ctrl+"));
        Add(TEXT("Wind"),TEXT("轴与绕线"),EKeys::B,Bare,false,TEXT("Ctrl+"));
        Add(TEXT("Assembly"),TEXT("自由装配与机架"),EKeys::G,Bare|Inspect|Loose|Select,false,TEXT("Ctrl+"));
        Add(TEXT("AxisCycle"),TEXT("轮选当前木件的轴"),EKeys::K,Bare|Inspect,false,TEXT("Ctrl+"));
    }
}

void FRoomUI::Defaults()
{
    const FIntVector Sizes[]={{100,50,10},{120,12,6},{15,15,70},{60,60,5},{38,22,18},{6,6,6}};
    const TCHAR* Titles[]={TEXT("薄木板"),TEXT("长木条"),TEXT("木柱"),TEXT("方板"),TEXT("短方木"),TEXT("小方块")};
    Bag={};
    for(int i=0;i<6;i++)
    {
        Design Card;
        Card.Id=Bag.Next++;
        Card.Name=Titles[i];
        const FIntVector D=Sizes[i];
        Card.Plan.Parts.Add(FStudyPlanPart{D,0,0,0});
        Card.Plan.Cost=int64(D.X)*D.Y*D.Z;
        Bag.Bar[i]=Card.Id;
        Bag.Cards.Add(MoveTemp(Card));
    }
}
void FRoomUI::Start()
{
    Opt.Gentle=!FParse::Param(FCommandLine::Get(),TEXT("NoGentle"));
    B.GentleEnabled=Opt.Gentle;
    InitKeys();
    Defaults();
    Page=Page::Main;
    B.bActive=false;
    Studio=MakeShared<FRoomStudio>(*this);
    Studio->Start();
    LastAction=FPlatformTime::Seconds();
    UE_LOG(LogTemp,Display,TEXT("RoomUI ready=1 actions=%d cards=%d hand=0 frame=%llu"),Keys.Num(),Bag.Cards.Num(),GFrameCounter);
}
void FRoomUI::Stop(){Power.Stop();Display.Stop();if(Studio)Studio->Stop();Studio.Reset();}
void FRoomUI::DropPrompt()
{
    InspectId=0; AskRecycle=false;
    B.ClearScenePreview();
}
void FRoomUI::ClearInputs()
{
    P.DesignDown.Reset();P.ResizeInput=0;P.RequestedScale=0;
    P.ConsumeMovementInputVector();P.StopJumping();
    Routed.Reset();
    if(auto* PC=Controller())
    {
        PC->FlushPressedKeys();
        if(PC->PlayerInput)PC->PlayerInput->DiscardPlayerInput();
    }
}
void FRoomUI::Focus(bool Active)
{
    if(!Active){B.ClearAxisPick();Power.Blur();if(B.PivotTool)B.PivotTool->Cancel();}
    DropPrompt();
    if(Studio)Studio->Focus(Active);
    if(MenuReady)UGameplayStatics::SetGamePaused(&P,!Active || Page!=Page::Play);
    if(!Active){ClearInputs();Physical.Reset();}
}
uint32 FRoomUI::Context() const
{
    if(B.bNumber)return Number;
    if(B.IsHolding())return Held;
    if(B.IsLoose())return Loose;
    if(B.bMeasuring)return Measure;
    if(B.bMoving)return Transforming;
    if(B.bSelecting)return Select;
    if(B.ScenePick)return Take;
    if(InspectId)return AskRecycle?Reclaim:Inspect;
    if(B.PlanSlot)return Kit;
    return Equipped()?Plank:Bare;
}
FString FRoomUI::Pretty(const FString& Key)
{
    static const TMap<FString,FString> Labels={
        {TEXT("LeftMouseButton"),TEXT("左键")},{TEXT("RightMouseButton"),TEXT("右键")},
        {TEXT("MiddleMouseButton"),TEXT("中键")},{TEXT("ThumbMouseButton"),TEXT("侧键 1")},{TEXT("ThumbMouseButton2"),TEXT("侧键 2")},
        {TEXT("MouseScrollUp"),TEXT("上滚")},{TEXT("MouseScrollDown"),TEXT("下滚")},
        {TEXT("Equals"),TEXT("=")},{TEXT("Hyphen"),TEXT("-")},
        {TEXT("One"),TEXT("1")},{TEXT("Two"),TEXT("2")},{TEXT("Three"),TEXT("3")},{TEXT("Four"),TEXT("4")},{TEXT("Five"),TEXT("5")},
        {TEXT("Six"),TEXT("6")},{TEXT("Seven"),TEXT("7")},{TEXT("Eight"),TEXT("8")},{TEXT("Nine"),TEXT("9")},{TEXT("Zero"),TEXT("0")},
        {TEXT("SpaceBar"),TEXT("空格")},{TEXT("Left"),TEXT("←")},{TEXT("Right"),TEXT("→")},{TEXT("Up"),TEXT("↑")},{TEXT("Down"),TEXT("↓")},
        {TEXT("PageUp"),TEXT("PgUp")},{TEXT("PageDown"),TEXT("PgDn")},{TEXT("Period"),TEXT(".")}};
    FString A,V;
    if(Key.Split(TEXT("+"),&A,&V))return A+TEXT("+")+Pretty(V);
    if(const auto* L=Labels.Find(Key))return *L;
    return Key;
}
FString FRoomUI::Hint(const FString& Action) const
{
    for(const auto& K:Keys)if(K.Id==Action)return Pretty(K.Main);
    return TEXT("—");
}
void FRoomUI::Tick()
{
    if(Page==Page::Play&&InWorld&&!Transition)Display.Tick();
    if(Page==Page::Play&&InWorld&&!Transition&&!P.bHarbor)Power.Tick(*this);
    if(Page==Page::Play&&InWorld&&!Transition)B.UpdateGroup(P);
    if(InspectId && (B.AimId()!=InspectId || B.Sequence!=InspectSeq || B.IsLoose()))DropPrompt();
    if(!B.bActive)B.bActive=true;
    if(B.PlanSlot==0 && Slot && (!Bag.Find(Bag.Bar[Slot-1]) || !Bag.Find(Bag.Bar[Slot-1])->Single()))Slot=0;
}
void FRoomUI::BareHands()
{
    if(B.IsLoose())return;
    DropPrompt();
    B.ClearMeasure();B.DropEdges();B.EndPlan(P,TEXT("Hands"));
    B.LeaveSelection(P,TEXT("Hands"));B.CloseNumber(TEXT("Hands"));
    Slot=0;Temp=false;ItemName.Reset();
    B.Notice.Reset();B.bActive=true;B.Update(P,0);
}
void FRoomUI::Choose(int Index)
{
    if(B.IsLoose())return;
    const int PrevSlot=Slot;
    BareHands();
    const Design* D=Index>0 && Index<=9 && PrevSlot!=Index?Bag.Find(Bag.Bar[Index-1]):nullptr;
    if(D)
    {
        Slot=Index;ItemName=D->Name;
        if(D->Single())B.SizeMM=D->Plan.Parts[0].Size;
        else
        {
            B.Clipboard=D->Plan;B.PlanSlot=FStudyBuilder::Temporary;B.bPlanSnap=B.bSnap;
            B.ResetTransform();B.RefreshPlan(P,true);
        }
    }
    B.Update(P,0);
    UE_LOG(LogTemp,Display,TEXT("ShelfSelect frame=%llu index=%d id=%d dims=%d,%d,%d cost=%lld stock=%lld"),GFrameCounter,Slot,D?D->Id:0,B.SizeMM.X,B.SizeMM.Y,B.SizeMM.Z,D?D->Plan.Cost:0,B.BalanceMM3);
}
void FRoomUI::Cancel()
{
    if(B.bNumber){B.CloseNumber(TEXT("Cancel"));return;}
    if(B.IsLoose() || B.bSelecting || B.bMeasuring || B.Aligning())
    {
        const bool Returning=B.IsLoose()&&B.PortalOpen&&B.Typing.bSuccess&&!P.bHarbor;
        B.OnKey(P,EKeys::RightMouseButton);
        if(Returning&&!B.IsLoose() && B.bSelecting)
        {
            B.LeaveSelection(P,TEXT("AfterSuccess"));
            B.Message(TEXT("木件已还原   ·   现在可以走向显示器"));
        }
        return;
    }
    BareHands();
}
void FRoomUI::Sample()
{
    if(B.PlanSlot)BareHands();
    B.Update(P,0);
    if(!B.AimId()){B.Message(TEXT("请对准自己放下的木件"));return;}
    DropPrompt();
    B.OnKey(P,EKeys::MiddleMouseButton);
    if(B.bSelecting)return;
    Slot=0;Temp=true;ItemName=TEXT("临时样品");
    for(const auto& D:Bag.Cards)
    {
        if(B.PlanSlot ? D.Plan.Parts==B.CurrentPlan().Parts : D.Single() && B.SizeMM==D.Plan.Parts[0].Size)
        {
            Slot=Bag.Slot(D.Id);Temp=Slot==0;ItemName=D.Name;break;
        }
    }
    B.Message(TEXT("已取样 · ")+ItemName);
}
void FRoomUI::Act(const Binding& A)
{
    const FString& Id=A.Id;
    const FKey K=A.Canonical;
    if(B.PivotTool&&(Id==TEXT("RoomWire")||Id==TEXT("DeskPower")))B.PivotTool->Cancel();
    if(Id==TEXT("AxisAdd")&&B.OnBoard(B.AimId())&&B.OnBoard(B.AimId())->Installed.PoweredType())
    {
        Power.OpenWiring(*this);Power.WireKey(EKeys::Invalid,true,true);return;
    }
    if(Id==TEXT("Assembly"))
    {
        int Choice=B.IsLoose()?B.LooseId:B.Selection.Num()?B.Selection.Array()[0]:B.AimId();
        if(B.IsLoose())B.Park(P);
        BareHands();if(B.PivotTool)B.PivotTool->Cancel();
        if(B.FrameInput(P,EKeys::Invalid)&&B.Parts.Contains(Choice))
        {
            B.FrameTarget=Choice;
            if(B.OnSpindle(Choice))for(auto& H:B.Hinges)if(H.Value->Installed.Clamped(Choice))B.FrameTarget=H.Value->Installed.Board;
        }
        return;
    }
    if(Id==TEXT("Wind"))
    {
        if(B.PivotTool)B.PivotTool->Cancel();
        Power.OpenWiring(*this);Power.WireKey(EKeys::Invalid,true,false);return;
    }
    if(Id==TEXT("Tether"))
    {
        if(B.PivotTool)B.PivotTool->Cancel();
        Power.OpenWiring(*this);Power.WireKey(EKeys::Invalid,false,false);return;
    }
    if(Power.Wiring() && Id.StartsWith(TEXT("Pivot")))return;
    if(B.IsLoose()&&Id==TEXT("Select")){B.Park(P);return;}
    if(B.PivotTool&&B.RouteAxis(P,Id))return;
    if(B.PivotTool&&B.PivotTool->Act(Id))return;
    if(!B.PivotTool&&Id.StartsWith(TEXT("Pivot"))){B.Message(TEXT("目前请回到寝室装轴"));return;}
    if(P.ExplorerView.Control(P,Id))return;
    if(Id==TEXT("RoomWire")){Power.OpenWiring(*this);return;}
    if(Id==TEXT("DeskPower")){Power.Open(*this);return;}
    if(Id==TEXT("ImportGlb")||Id==TEXT("EditGlb")){Display.Open(Id==TEXT("EditGlb"));return;}
    if(Id==TEXT("Settings")){Studio->Settings(Page::Play);return;}
    if(Id==TEXT("Help")){Studio->SetHelp(Page::Play);return;}
    if(Id==TEXT("Hide")){Opt.HUD=!Opt.HUD;Studio->WriteConfig();return;}
    if(Id==TEXT("Bag")||Id==TEXT("Design")||Id==TEXT("SaveCard"))
    {
        if(Id==TEXT("SaveCard"))Studio->Import();
        else Open(Id==TEXT("Bag")?Page::Bag:Page::Choose);
        return;
    }
    if(Id==TEXT("Cancel")){Cancel();return;}
    if(Id==TEXT("Reset")){P.Home();BareHands();return;}
    if(Id==TEXT("Lift")){P.CycleJump();B.Message(FString::Printf(TEXT("跳高 · 档位 %d"),P.JumpPreset()+1));return;}
    if(Id==TEXT("Stride")){P.CycleStride();B.Message(FString::Printf(TEXT("助跑 · 档位 %d"),P.StridePreset()+1));return;}
    if(Id.StartsWith(TEXT("Slot"))){Choose(Id[4]-'0');return;}
    if(Id==TEXT("Next") || Id==TEXT("Prev"))
    {
        int Delta=(Id==TEXT("Next"))!=Opt.Reverse?1:-1;
        int Index=Slot;
        do{Index=(Index+Delta+10)%10;}while(Index && !Bag.Bar[Index-1]);
        Choose(Index);return;
    }
    if(Id==TEXT("Undo") || Id==TEXT("Redo"))
    {
        BareHands();B.Recall(P,Id==TEXT("Redo"));return;
    }
    if(Id==TEXT("Edit")){DropPrompt();if(!B.bMoving)B.Axis=0;Older.Reset();Newer.Reset();B.NumberKey(P,EKeys::F4);return;}
    if(Id==TEXT("Sample")){Sample();return;}
    if(Id==TEXT("Inspect"))
    {
        if(P.Painting())return;
        B.Update(P,0);
        if(B.AimId())
        {
            if(B.Released.Contains(B.AimId())){B.ResumeFree(P,B.AimId());return;}
            InspectId=B.AimId(); InspectSeq=B.Sequence;B.Notice.Reset();return;
        }
        if(!B.SceneHit.IsEmpty())B.OnKey(P,EKeys::RightMouseButton);
        else B.Message(B.Status);
        return;
    }
    if(Id==TEXT("Recycle")){AskRecycle=true;return;}
    if(InspectId && (Id==TEXT("RecycleYes") || Id==TEXT("Move") || Id==TEXT("Release")))
    {
        B.Update(P,0);
        const int Expected=InspectId;
        const bool OK=B.AimId()==InspectId && B.Sequence==InspectSeq && B.AimId()!=0;
        DropPrompt();
        if(!OK){B.Message(TEXT("目标已变，请重新选择"));return;}
        if(Id==TEXT("RecycleYes")){B.OnKey(P,EKeys::RightMouseButton);return;}
        B.OnKey(P,EKeys::C);
        if(B.bSelecting && B.AimId()==Expected)B.OnKey(P,EKeys::LeftMouseButton);
        if(!B.Selection.Contains(Expected))return;
    }
    if(Id==TEXT("Axis")){B.OnKey(P,B.MoveAxis==0?EKeys::Two:B.MoveAxis==1?EKeys::Three:EKeys::One);return;}
    if(Id==TEXT("Step")){B.OnKey(P,EKeys::Tab);return;}
    if(Id==TEXT("Select") && !B.bSelecting)BareHands();
    if(Id==TEXT("Fit")&&B.IsHolding()){B.SquareHeld(P);return;}
    if(Id==TEXT("Fit")){Slot=0;Temp=true;ItemName=TEXT("随身尺寸");}
    if(Id==TEXT("Measure"))DropPrompt();
    if(Id==TEXT("Take") && !B.ScenePick)return;
    if(Id==TEXT("Release") && (!B.bSelecting || B.Selection.IsEmpty())) {B.Message(TEXT("请选中木件或组合"));return;}
    if(Id==TEXT("Place") && !Equipped())return;
    P.BuildInput(K);
    P.DesignReleased(K);
}
bool FRoomUI::Input(const FInputKeyEventArgs& E,FKey& Relay)
{
    FKey K=E.Key;
    bool Press=E.Event==IE_Pressed || E.Event==IE_DoubleClick;
    bool Wheel=K==EKeys::MouseScrollUp || K==EKeys::MouseScrollDown;
    if(P.bInputSuspended || !MenuReady || Transition)return true;
    if(E.Event==IE_Axis)return Page!=Page::Play || B.bNumber || Display.Prompt() || Power.Editing();
    if(E.Event==IE_Released)
    {
        Physical.Remove(K);
        Power.ReleaseGuide(K);
        if(Routed.RemoveAndCopyValue(K,Relay))return Routed.FindKey(Relay)!=nullptr;
        if(Page!=Page::Play)PanelKey(K,false);
        return true;
    }
    if(!Press || (!Wheel && Physical.Contains(K)))return true;
    if(!Wheel)Physical.Add(K);
    if((K.IsMouseButton() || Wheel) && (P.OnResumeFrame()||FPlatformTime::Seconds()<P.GuardUntil))return true;
    if(Studio && (Studio->Record>=0 || Studio->Testing) && K==EKeys::F5)return true;

    if(K==EKeys::F5){if(B.PanelMode&&!B.bDirty){B.SaveFrame(P);return true;}P.RetrySave();Studio->Retry();if(Studio->Answer==5 && !B.bDirty && !Studio->HasUnsaved() && !B.IsLoose() && Studio->Warnings().IsEmpty())Studio->Leave(Studio->ToMenu);return true;}
    if(B.bExitPrompt)
    {
        if(K==EKeys::F10)P.DiscardAndExit();
        else if(K==EKeys::Escape)P.ExitGame();
        return true;
    }
    LastAction=FPlatformTime::Seconds();
    if(Page!=Page::Play){PanelKey(K,true);return true;}
    if(K.IsModifierKey())return true;
    const bool Ctrl=Physical.Contains(EKeys::LeftControl)||Physical.Contains(EKeys::RightControl);
    const bool Shift=Physical.Contains(EKeys::LeftShift)||Physical.Contains(EKeys::RightShift);
    const bool Alt=Physical.Contains(EKeys::LeftAlt)||Physical.Contains(EKeys::RightAlt);
    if(Alt&&K==EKeys::F4)return false;
    if(B.PanelMode&&!Alt)
    {
        const auto* A=Keys.FindByPredicate([](const Binding& V){return V.Id==TEXT("Assembly");});
        if(A&&(A->Main==Chord(K)||A->Alt==Chord(K))){B.FrameInput(P,EKeys::Escape);return true;}
        if(B.FrameInput(P,K,Ctrl,Shift))return true;
    }
    if(Power.Editing())
    {
        const auto* Action=Keys.FindByPredicate([](const Binding& A){return A.Id==TEXT("DeskPower");});
        if(Action && (Action->Main==Chord(K)||Action->Alt==Chord(K)))Power.Close();
        else if(!Alt)Power.Key(K,Ctrl,Shift);
        return true;
    }
    if(Power.Wiring()&&!Alt)
    {
        const auto* Tool=Keys.FindByPredicate([](const Binding& A){return A.Id==TEXT("RoomWire");});
        if(Tool&&(Tool->Main==Chord(K)||Tool->Alt==Chord(K))){Power.CloseWiring();return true;}
        const auto* Band=Keys.FindByPredicate([](const Binding& A){return A.Id==TEXT("Tether");});
        if(Band&&(Band->Main==Chord(K)||Band->Alt==Chord(K))){Power.CloseWiring();return true;}
        const auto* WindTool=Keys.FindByPredicate([](const Binding& A){return A.Id==TEXT("Wind");});
        if(WindTool&&(WindTool->Main==Chord(K)||WindTool->Alt==Chord(K))){Power.CloseWiring();return true;}
        if(Power.WireKey(K,Ctrl,Shift))return true;
    }
    if(Alt&&Display.Busy())return true;
    if(Display.Busy()&&Display.Key(K,Shift,Ctrl))return true;
    if(P.Mech&&!Ctrl&&!Shift&&!Alt&&P.Mech->Press(K))return true;
    if(K==EKeys::Escape&&B.PivotTool&&B.PivotTool->Cancel())return true;
    if(K==EKeys::Escape)
    {
        if(B.IsLoose())Open(Page::Pause);
        else if(B.bNumber||B.bSelecting||B.bMeasuring||Equipped()||B.ScenePick||InspectId)Cancel();
        else Open(Page::Pause);
        return true;
    }
    FString Chord;
    if(Ctrl)Chord+=TEXT("Ctrl+");
    if(Shift)Chord+=TEXT("Shift+");
    if(Alt)Chord+=TEXT("Alt+");
    Chord+=K.ToString();
    const auto Mask=Context();
    auto* Match=Keys.FindByPredicate([&](const Binding& D){return (D.Mask&Mask)!=0 && (D.Main==Chord||D.Alt==Chord);});
    if(Display.Busy()&&Match&&!(Match->Continuous||Match->Id==TEXT("Hide")||Match->Id==TEXT("Perspective")||
        Match->Id==TEXT("Closer")||Match->Id==TEXT("Farther")||Match->Id==TEXT("Shoulder")||
        Match->Id==TEXT("Down")||Match->Id==TEXT("Square")||Match->Id==TEXT("PitchU")||Match->Id==TEXT("PitchD")||
        Match->Id==TEXT("YawL")||Match->Id==TEXT("YawR")||Match->Id==TEXT("Fine")))return true;
    if(P.Mech&&P.Mech->Active()&&(!Match||P.Mech->Filter(Match->Id)))return true;
    if(P.bTrace)
        UE_LOG(LogTemp,Display,TEXT("RoomInput frame=%llu key=%s action=%s ctx=%u slot=%d hit=%d scene=%s stock=%lld seq=%lld"),
            GFrameCounter,*Chord,Match?*Match->Id:TEXT("-"),Mask,Slot,B.AimId(),*B.SceneHit,B.BalanceMM3,B.Sequence);
    if(B.bNumber)
    {
        if(Match)
        {
            B.NumberKey(P,EKeys::Enter);
            if(!B.bNumber&&!B.bMoving){Slot=0;Temp=true;ItemName=TEXT("临时尺寸");}
        }
        else if(!Alt && !Shift && K!=EKeys::Enter)Digits(K,Ctrl);
        return true;
    }
    if(!Match)
    {
        if(B.IsLoose() && (K==EKeys::Tab || K==EKeys::MouseScrollUp || K==EKeys::MouseScrollDown))
            B.Message(TEXT("松手后按 C 留场，或右键还原木件"));
        return true;
    }
    if(Match->Continuous || Match->Id==TEXT("Jump"))
    {
        if(Match->Canonical==EKeys::Q||Match->Canonical==EKeys::E)DropPrompt();
        Relay=Match->Canonical;
        bool Duplicate=Routed.FindKey(Relay)!=nullptr;Routed.Add(K,Relay);
        if(Duplicate)return true;
        return false;
    }
    const int64 Stock=B.BalanceMM3;
    Act(*Match);
    // Material actions emit once at their validated contact, before retargeting.
    if(Stock!=B.BalanceMM3 && (Match->Id==TEXT("Undo")||Match->Id==TEXT("Redo")))
        P.SoundEvent(ERoomCue::History,P.GetPawnViewLocation()/6.4,Match->Id);
    return true;
}
void FRoomUI::Open(Room::Page NewPage)
{
    if(NewPage!=Page::Play)Power.Close();
    if(NewPage!=Page::Play){if(B.PanelMode)B.FrameInput(P,EKeys::Escape);B.ClearAxisPick();Power.CloseWiring();if(B.PivotTool)B.PivotTool->Cancel();}
    if(NewPage!=Page::Play)Display.Flush();
    DropPrompt();ClearInputs();
    Page=NewPage;Opened=FPlatformTime::Seconds();
    Studio->Changed();
    P.SoundTick(0);
    UGameplayStatics::SetGamePaused(&P,Page!=Page::Play);
    UE_LOG(LogTemp,Display,TEXT("RoomPage frame=%llu id=%d paused=%d at=%.8f"),GFrameCounter,int(Page),int(UGameplayStatics::IsGamePaused(&P)),Opened);
}
void FRoomUI::PanelKey(FKey K,bool Press)
{
    if(Studio)Studio->Key(K,Press);
}
