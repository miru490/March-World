#include "RoomStudio.h"
#include "MarchSession.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "GlobalRenderResources.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/DateTime.h"

using namespace Room;
namespace
{
    FString LocalStamp(FDateTime Time)
    {
        const auto Stamp=Time+(FDateTime::Now()-FDateTime::UtcNow());
        return Stamp.ToString(TEXT("%Y-%m-%d    %H:%M"));
    }
}
void FRoomStudio::AtMain()
{
    if(!U.Controller()||U.MenuReady)return;
    U.MenuReady=true;
    // The game pauses immediately in the main menu. Prime the display model
    // here as well, even on systems where there is no subsequent camera tick.
    if(!P.bHarbor&&P.ExplorerView.Ready&&U.Opt.Third)
    {
        P.ExplorerView.Reset();
        P.ExplorerView.Pose(P,0,true,false);
        UE_LOG(LogTemp,Display,TEXT("SurveyTitle visible=%d frame=%llu"),int(P.ExplorerView.Visible),GFrameCounter);
    }
    U.Open(Page::Main);
    if(auto* Trip=Cast<UMarchSession>(P.GetGameInstance());Trip && Trip->FailureInjected){Toast(TEXT("未能安全进入，已保留原进度"));Trip->FailureInjected=false;}
    if(ConfigFile.Source==TEXT("Protected"))Toast(TEXT("设置文件异常，已保留并采用安全默认值"));
    if(ConfigFile.Source==TEXT("Backup"))Toast(TEXT("设置已从备份恢复"));
    UE_LOG(LogTemp,Display,TEXT("RoomMenu pid=%u ready=1 paused=%d worlds=%d frame=%llu"),FPlatformProcess::GetCurrentProcessId(),
        int(UGameplayStatics::IsGamePaused(&P)),B.Worlds.Num(),GFrameCounter);
}
void FRoomStudio::Enter(int Slot)
{
    if(U.Transition||U.InWorld || !B.Leased())return;
    if(Slot>9999){Toast(TEXT("没有可用进度位置，请先备份现有进度"));return;}
    for(const auto& World:B.Worlds) if(World.Slot==Slot && World.Valid && World.Harbor!=P.bHarbor)
    {
        P.RequestRoom(World.Harbor,true,Slot);return;
    }
    U.Display.Stop();
    U.Power.Stop();
    U.InWorld=true;
    B.EnterWorld(P,Slot);
    LoadShelf();
    P.SetEnvironment(P.bHarbor?int(B.StudyNight):B.DormLight);
    U.Open(Page::Play);
    if(ShelfFile.Source==TEXT("Protected")||ShelfFile.Source==TEXT("Backup"))
        B.Message(ShelfFile.Source==TEXT("Protected")?TEXT("方案库异常，已保留原件并加载初始样式"):TEXT("方案库已从备用记录恢复"));
    if((Slot>0||B.PlayerProfile()) && B.ActiveSource==TEXT("New")&&!B.bReadOnly)B.SaveNow(P);
    B.TraceState(P,TEXT("Arrive"));
}
FString FRoomStudio::Warnings() const
{
    TArray<FString> Messages;
    if(B.bDirty)Messages.Add(TEXT("世界未保存"));
    if(U.Display.Unsaved())Messages.Add(TEXT("摆件布局未保存"));
    if(U.Power.Unsaved())Messages.Add(TEXT("实验桌未保存"));
    if(ShelfFile.Dirty)Messages.Add(TEXT("方案未保存"));
    if(ConfigFile.Dirty)Messages.Add(TEXT("设置未保存"));
    if((U.Page==Page::Shop||U.Page==Page::Basic)&&ChangedWork)Messages.Add(TEXT("草稿未保存"));
    if(U.Page==Page::Options&&Modified)Messages.Add(TEXT("设置未应用"));
    return FString::Join(Messages,TEXT("   /   "));
}
void FRoomStudio::SavePause()
{
    if(!U.InWorld)return;
    Retry();
    if(!B.bReadOnly)B.SaveNow(P);
    if(!Warnings().IsEmpty())Toast(Warnings());
    else if(B.bReadOnly)Toast(B.SaveMessage);
    else Toast(B.Released.Num()?TEXT("已保存 · 重开时散件从原位重新释放"):TEXT("世界已保存"));
    UE_LOG(LogTemp,Display,TEXT("PauseSave seq=%lld dirty=%d loose=%d held=%d paused=%d"),B.Sequence,int(B.bDirty),B.LooseId,int(B.IsHolding()),int(UGameplayStatics::IsGamePaused(&P)));
}
void FRoomStudio::Leave(bool Main,bool Discard)
{
    if(U.Transition)return;
    if(PendingVideo)RollbackVideo();
    EndText(false);Record=ConflictIndex=-1;Testing=false;
    ToMenu=Main;
    // A close request can share an input frame with the last placement.
    // Settle the writer before deciding whether to show the retry dialog.
    U.Display.Flush();
    U.Power.Flush();
    const FString W=Warnings();
    if(!Discard && (!W.IsEmpty() || B.IsLoose()))
    {
        if(U.Page==Page::Play)U.Open(Page::Pause);
        Modal(W,5);
        UE_LOG(LogTemp,Display,TEXT("StudyExit action=prompt loose=%d window=%d dirty=%d plans=%d options=%d"),B.LooseId,int(P.bClosingWindow),int(B.bDirty),int(ShelfFile.Dirty),int(ConfigFile.Dirty));
        return;
    }
    if(B.IsLoose())
    {
        P.Home();
        if(B.IsLoose()){Toast(TEXT("还原受阻，已停止退出"));return;}
    }
    U.Transition=true;
    UE_LOG(LogTemp,Display,TEXT("RoomLeave to=%s discard=%d seq=%lld stock=%lld dirty=%d"),Main?TEXT("Menu"):TEXT("Desktop"),int(Discard),B.Sequence,B.BalanceMM3,int(B.bDirty));
    if(Main)
    {
        U.ClearInputs();
        UGameplayStatics::OpenLevel(&P,FName(TEXT("/Game/Maps/NorthWindow")),true);
    }
    else P.FinishExit();
}
void FRoomStudio::CloseGuard(FRoomDraw& D)
{
    const bool Unsaved=!Warnings().IsEmpty();
    D.Text(Unsaved?Warnings():TEXT("木件还在试放"),640,281,22,Coral,614);
    D.Text(B.IsLoose()?TEXT("重开后木件会回到解除前的位置，人物从门口出发。"):
        TEXT("离开将丢失未保存的改动。可先留下，完成保存后再离开。"),640,326,16,Cream,618);
    Button(D,TEXT("cancel"),TEXT("留下   Esc"),359,382,160,44);
    if(B.bDirty||HasUnsaved())Button(D,TEXT("retry"),TEXT("重试   F5"),529,382,145,44,2);
    Button(D,TEXT("confirmleave"),FString(Unsaved?TEXT("放弃并"):TEXT("还原并"))+(ToMenu?TEXT("返回主菜单"):TEXT("退出"))+TEXT("   F10"),686,382,235,44,3);
}
void FRoomStudio::FrontKey(const FString& Id)
{
    const bool Has=B.Worlds.Num() && B.Worlds[0].Valid;
    if(Id==TEXT("start")){Enter(Has?B.Worlds[0].Slot:B.FreeSlot);return;}
    if(Id==TEXT("new")){Enter(B.FreeSlot);return;}
    if(Id==TEXT("vehicle")&&B.PlayerProfile()&&!U.InWorld)
    {
        const int Slot=B.OpenVehicle(P);
        if(Slot<0)Toast(TEXT("无法创建示例，请检查可用空间或重新解压完整游戏"));
        else Enter(Slot);
        return;
    }
    if(Id.StartsWith(TEXT("hide-"))&&U.Page==Page::Worlds&&B.PlayerProfile())
    {
        const int Index=FCString::Atoi(*Id.Mid(5));
        if(!B.Worlds.IsValidIndex(Index)||!B.Worlds[Index].Vehicle)return;
        const int Slot=B.Worlds[Index].Slot;
        if(PendingSample==Slot&&FPlatformTime::Seconds()<RetireDeadline)
        {
            const bool OK=B.RetireVehicle(P,Slot);
            PendingSample=-1;OldTop=0;
            Toast(OK?TEXT("示例已移出列表，保留备份"):TEXT("未能移出，原进度已保留"));
        }
        else{PendingSample=Slot;RetireDeadline=FPlatformTime::Seconds()+5.;Toast(TEXT("再按一次移出该示例，其他世界不变"));}
        return;
    }
    if(Id==TEXT("quit")){Leave(false);return;}
    if(Id==TEXT("worlds")){OldTop=0;U.Open(Page::Worlds);return;}
    if(Id.StartsWith(TEXT("world-"))){int I=FCString::Atoi(*Id.Mid(6));if(B.Worlds.IsValidIndex(I))Enter(B.Worlds[I].Slot);return;}
    if(Id==TEXT("older")){OldTop=FMath::Max(0,OldTop-6);return;}
    if(Id==TEXT("newer")){if(OldTop+6<B.Worlds.Num())OldTop+=6;return;}
    if(Id==TEXT("options")||Id==TEXT("keys")){Settings(U.Page);return;}
    if(Id==TEXT("other")){Settings(U.Page,1);return;}
    if(Id==TEXT("about")){U.Open(Page::About);return;}
    if(Id==TEXT("resume")){U.Open(Page::Play);return;}
    if(Id==TEXT("return-dorm") && P.bHarbor && B.PortalOpen)
    {
        if(B.IsLoose()){Toast(TEXT("请先继续游戏并还原或固定活动木件"));return;}
        if(B.bDirty||HasUnsaved()){Toast(TEXT("请按 F5 保存更改再返回"));return;}
        // Reselectable tools are not a physical item. Cancel explicitly before changing rooms.
        U.BareHands();
        P.RequestRoom(false,false,B.CurrentSlot);
        return;
    }
    if(Id==TEXT("saveworld")){SavePause();return;}
    if(Id==TEXT("help")){SetHelp(U.Page);return;}
    if(Id==TEXT("home")){Leave(true);return;}
}
void FRoomStudio::Front(FRoomDraw& D)
{
    if(U.Page==Page::Main)
    {
        const bool Has=B.Worlds.Num()&&B.Worlds[0].Valid;
        const float Start=-D.Pad.X;
        // Scrim on the left; the centre aisle and window remain live scenery.
        const float Fade=740-Start;
        for(int I=0;I<20;++I)
        {
            auto C=[](float T){return RGB(0x091c1e,.91f*(1-FMath::SmoothStep(.08f,.99f,T)));};
            float X1=D.S*Fade*I/20.f,X2=D.S*Fade*(I+1)/20.f,Y1=D.H*D.S;
            Pt TL(X1,0),TR(X2,0),BR(X2,Y1),BL(X1,Y1);
            FCanvasTriangleItem A(TL,TR,BL,GWhiteTexture),Z(BL,TR,BR,GWhiteTexture);
            A.BlendMode=Z.BlendMode=SE_BLEND_Translucent;
            A.TriangleList[0].V0_Color=A.TriangleList[0].V2_Color=Z.TriangleList[0].V0_Color=C(I/20.f);
            Z.TriangleList[0].V1_Color=Z.TriangleList[0].V2_Color=A.TriangleList[0].V1_Color=C((I+1)/20.f);
            D.Canvas->DrawItem(A);D.Canvas->DrawItem(Z);
        }
        const float X=97;
        if(B.PlayerProfile())
        {
            D.Left(TEXT("M  A  R  C  H       W  O  R  L  D"),X+3,82,15,Gold);
            D.Left(TEXT("世  界"),X,151,82,Cream);
            D.Rect(X+3,217,48,2,Gold);
            D.Left(TEXT("从一间寝室开始"),X+69,217,18,Cream);
            Button(D,TEXT("start"),Has?TEXT("继续最近的世界     Enter"):TEXT("继续游戏    暂无进度"),X,258,348,49,Has?1:-1);
            Button(D,TEXT("new"),TEXT("空白世界     N"),X,317,348,49,Has?0:1);
            Button(D,TEXT("vehicle"),TEXT("体验示例     电动车     V"),X,376,348,49,2);
            D.Left(Has?TEXT("最近保存   ")+LocalStamp(B.Worlds[0].Time):B.Worlds.Num()?TEXT("旧进度异常，已保留原件"):TEXT("第一次按回车进入空白世界"),X+5,452,15,Cream,347);
            Button(D,TEXT("worlds"),TEXT("我的进度"),X,482,168,44);
            Button(D,TEXT("options"),TEXT("设置"),X+180,482,168,44);
            Button(D,TEXT("about"),TEXT("制作信息"),X,537,168,44);
            Button(D,TEXT("quit"),TEXT("退出游戏"),X+180,537,168,44);
            D.Left(TEXT("0.0.13   /   OPEN03-R2   ·   本地候选"),X,626,15,Mist,350);
            D.Left(TEXT("资源许可待确认，请勿外发"),X,655,15,Gold,352);
            return;
        }
        D.Left(TEXT("M  A  R  C  H      W  O  R  L  D"),X+4,109,15,Gold);
        D.Left(TEXT("世  界"),X,181,86,Cream);
        D.Rect(X+4,251,48,2,Gold);
        D.Left(TEXT("看 见 自 己    /    尺度探索"),X+70,251,17,Cream);
        Button(D,TEXT("start"),Has?TEXT("继续游戏     →"):TEXT("开始游戏     →"),X,302,295,55,1);
        D.Left(Has?TEXT("最近保存   ")+LocalStamp(B.Worlds[0].Time):
            B.Worlds.Num()?TEXT("旧进度异常，已保留原件"):TEXT("从门口开始一段探索"),X+7,379,15,Has?Cream:Gold,290);
        if(B.Worlds.Num())
        {
            Button(D,TEXT("worlds"),TEXT("我的进度"),X,412,143,43);
            Button(D,TEXT("new"),TEXT("新世界"),X+152,412,143,43);
        }
        Button(D,TEXT("options"),TEXT("设置"),X,B.Worlds.Num()?466:412,295,43);
        Button(D,TEXT("about"),TEXT("制作信息"),X,B.Worlds.Num()?520:466,143,43);
        Button(D,TEXT("quit"),TEXT("退出游戏"),X+152,B.Worlds.Num()?520:466,143,43);
        D.Left(U.Hint(TEXT("Wave"))+TEXT(" 挥手     ")+U.Hint(TEXT("Bow"))+TEXT(" 鞠躬     ")+U.Hint(TEXT("Portrait"))+TEXT(" 正面 / 跟拍"),X+3,601,15,Cream,364);
        D.Left(TEXT("0.0.13    ·    三月回声    /    三月 · 整身 10"),X+3,633,14,Mist,340);
        return;
    }
    if(U.Page==Page::Worlds)
    {
        Shell(D,TEXT("我的进度"),TEXT("世界进度分开保存，方案与设置共用"));
        for(int I=0;I<6 && I+OldTop<B.Worlds.Num();I++)
        {
            const auto& R=B.Worlds[I+OldTop];int Y=171+I*64;
            D.Left(R.Label,113,Y+20,19,Cream);
            D.Left(R.Valid?LocalStamp(R.Time):TEXT("异常 · 原件保留"),300,Y+20,16,R.Valid?Mist:Coral);
            D.Left(FString::Printf(TEXT("%d 件     %s"),R.Count,*B.Volume(R.Stock)),580,Y+20,16,Gold,263);
            if(R.Vehicle&&B.PlayerProfile())
                Button(D,TEXT("hide-")+FString::FromInt(I+OldTop),PendingSample==R.Slot&&FPlatformTime::Seconds()<RetireDeadline?TEXT("确认移出"):TEXT("移出示例"),862,Y,118,42,3);
            Button(D,TEXT("world-")+FString::FromInt(I+OldTop),R.Valid?TEXT("进入"):TEXT("检查进度"),995,Y,157,42);
            D.Rect(112,Y+52,1041,1,Hair);
        }
        Button(D,TEXT("older"),TEXT("上一页"),110,583,118,42,OldTop?0:-1);
        Button(D,TEXT("newer"),TEXT("下一页"),242,583,118,42,OldTop+6<B.Worlds.Num()?0:-1);
        Button(D,TEXT("new"),TEXT("新世界"),989,583,164,42,1);
        return;
    }
    if(U.Page==Page::About)
    {
        // Credits share the menu's centered 1280 x 720 virtual canvas.
        const FString EpicMark=TEXT("March World uses Unreal® Engine. Unreal® is a trademark or registered trademark of Epic Games, Inc. in the United States of America and elsewhere.");
        const int32 BreakAt=EpicMark.Find(TEXT(" of Epic Games, Inc."),ESearchCase::CaseSensitive);
        D.Frame(149,82,982,556,22,Base,Hair);
        D.Text(TEXT("世 界"),640,153,46,Cream);
        D.Text(TEXT("M A R C H    W O R L D    /    0.0.13"),640,209,18,Gold);
        D.Text(TEXT("看见自己 · 两间屋子，一片港口"),640,255,19,Cream);
        D.Text(TEXT("三月 · 整身 10    ·    Unreal Engine 5.9    ·    Win64"),640,292,17,Mist);
        D.Rect(220,328,840,1,Hair);
        D.Text(EpicMark.Left(BreakAt),640,370,21,Cream,904);
        D.Text(EpicMark.Mid(BreakAt+1),640,404,21,Cream,904);
        D.Text(TEXT("Unreal® Engine, Copyright 1998 – 2027, Epic Games, Inc. All rights reserved."),640,463,21,Cream,904);
        Button(D,TEXT("back"),TEXT("返回"),536,536,208,53);
        return;
    }
    D.Frame(416,69,448,582,23,Base,Hair);
    D.Text(TEXT("已暂停"),640,119,29,Cream);
    FString Note=B.Released.Num()?TEXT("散件已暂停 · 重开时从原位重新释放"):B.bReadOnly?B.SaveMessage:
        FString::Printf(TEXT("%d 件木作      /      %s"),B.Count,*B.Volume(B.BalanceMM3));
    D.Text(Note,640,163,16,B.IsLoose()?Gold:Mist,393);
    Button(D,TEXT("resume"),TEXT("继续游戏"),466,199,348,50,1);
    Button(D,TEXT("saveworld"),TEXT("保存世界"),466,262,348,43,B.bReadOnly?-1:0);
    Button(D,TEXT("keys"),TEXT("按键设置"),466,316,348,43);
    Button(D,TEXT("other"),TEXT("其他设置"),466,370,348,43);
    Button(D,TEXT("help"),TEXT("操作帮助"),466,424,348,43);
    if(P.bHarbor && B.PortalOpen)
        Button(D,TEXT("return-dorm"),TEXT("返回寝室   ·   结束本房撤销"),466,473,348,42,2);
    else D.Rect(476,493,328,1,Hair);
    Button(D,TEXT("home"),TEXT("返回主菜单"),466,522,348,43);
    Button(D,TEXT("quit"),TEXT("退出游戏"),466,577,348,43);
}
