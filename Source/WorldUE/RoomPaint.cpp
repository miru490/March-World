#include "RoomStudio.h"
#include "MechBench.h"
#include "WoodPivot.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "Engine/Canvas.h"
#include "Misc/CommandLine.h"
#include "Kismet/GameplayStatics.h"

using namespace Room;

namespace
{
    FString Qty(int64 N)
    {
        if(N>=1000000)return FString::Printf(TEXT("%.1fM"),N/1.e6);
        if(N>=10000)return FString::Printf(TEXT("%.1fk"),N/1000.);
        return FString::Printf(TEXT("%lld"),N);
    }
}
void FRoomUI::DrawSlot(FRoomDraw& D,int Id,float X,float Y,float Side,int BarIndex,bool Mark,bool Hover,bool Large)
{
    const Design* Item=Bag.Find(Id);
    const float Gap=Large?10:8;
    const float R=Large?9:7;
    const Col Fill=Mark?RGB(0x584532):Hover?RGB(0x31504b):Item?RGB(0x1d3432):RGB(0x142726);
    D.Frame(X,Y,Side,Side,R,Fill,Mark?Gold:Hover?Jade:Item?RGB(0x596a5f):RGB(0x354843),Mark?2:1);
    if(Item)
    {
        const int64 N=Item->Plan.Cost?B.BalanceMM3/Item->Plan.Cost:0;
        D.Icon(Item->Plan,X+Side*.5,Y+Side*.49,Side-2.4*Gap,Side-2.9*Gap);
        D.Right(Qty(N),X+Side-6,Y+Side-10,Large?16:14,N?Cream:Coral,Side-8);
        if(!Item->Single())
            D.Text(TEXT("组"),X+10,Y+Side-10,11,Jade);
        if(!BarIndex && Bag.Slot(Id))D.Text(FString::FromInt(Bag.Slot(Id)),X+12,Y+12,15,Gold);
    }
    else D.Text(TEXT("·"),X+Side*.5,Y+Side*.5,23,Hair);
    if(BarIndex)D.Left(Hint(FString::Printf(TEXT("Slot%d"),BarIndex)),X+6,Y+10,14,Mark?Gold:Mist,Side-11);
}
void FRoomUI::Paint(AStudyHUD& Hud,UCanvas* Canvas)
{
    // Losing application activation pauses Play without changing the page.
    // Use the menu's existing close boundary while gameplay ticks are paused.
    // Active play still finishes its keyboard/physics frame before ResolveExit.
    if(P.PendingExitFrame && GFrameCounter>=P.PendingExitFrame &&
       (Transition || Page!=Page::Play || UGameplayStatics::IsGamePaused(&P)))
    {
        P.ResolveExit();
        return;
    }
    if(!MenuReady && Studio)Studio->AtMain();
    const double Now=FPlatformTime::Seconds();
    FRoomDraw D(Hud,Canvas,Page==Page::Play?Opt.Scale:FMath::Min(Opt.Scale,1.1f));
    const float W=D.W,H=D.H,M=D.MX,Y=D.MY;
    Studio->ViewportReady(D);
    if(W<=1 || H<=1)return;
    const Col Glass=RGB(0x102322,Opt.Alpha);
    auto Strip=[&](float Top,float Width,const FString& Caption,const Col& Color,float Size=17)
    {
        D.Round(M-Width/2,Top,Width,36,10,Glass);
        D.Text(Caption,M,Top+18,Size,Color,Width-24);
    };
    if(Transition)
    {
        D.Rect(0,0,W,H,RGB(0x11242a,.73));
        D.Text(P.bHarbor?TEXT("三月的书房"):TEXT("寝 室"),M,Y-9,28,Cream);
        D.Rect(M-46,Y+28,92,2,Gold);
        return;
    }
    const bool Unwritten=B.bDirty||B.bReadOnly;
    if(B.bExitPrompt)
    {
        D.Rect(0,0,W,H,RGB(0x071013,.68));
        D.Frame(M-260,Y-100,520,200,18,Base,Hair);
        D.Text(B.IsLoose()?TEXT("木件尚未固定"):TEXT("世界未保存"),M,Y-54,27,Gold);
        D.Text(B.IsLoose()?TEXT("下次打开时，活动木件会回到原固定位置。"):TEXT("放弃将丢失最后一次保存后的改动。"),M,Y-6,17,Cream);
        D.Text(TEXT("Esc  留下      F5  重试      F10  确认退出"),M,Y+52,18,Jade);
        return;
    }
    if(Page!=Page::Play)
    {
        Panels(D);return;
    }
    if(Unwritten)Strip(12,580,B.bDirty?TEXT("世界未保存   ·   F5 重试"):B.SaveMessage,Coral);
    if(B.bNumber)
    {
        D.Frame(M-305,Y-114,610,228,14,Base,Hair);
        D.Left(B.bMoving?TEXT("变换位移   /   mm"):TEXT("临时尺寸   /   mm"),M-273,Y-78,23,Cream);
        D.Right(B.bMoving?TEXT("−20000 至 20000"):TEXT("1 至 2000"),M+273,Y-78,15,Mist);
        for(int I=0;I<3;I++)
        {
            float X=M+183*(I-1);
            bool On=I==B.NumberAxis;
            D.Left(FString::Printf(TEXT("%c    原值 %s"),TEXT("XYZ")[I],*B.NumberStart[I]),X-84,Y-38,14,On?Gold:Mist,164);
            D.Frame(X-85,Y-21,170,44,7,On?Gold:Ink,On?Gold:Hair);
            D.Text(B.NumberText[I]+(On?TEXT(" |"):TEXT("")),X,Y+1,20,On?Ink:Cream,152);
        }
        D.Text(B.NumberError.IsEmpty()?TEXT("仅更新预览，不改背包里的方案。"):B.NumberError,M,Y+49,16,B.NumberError.IsEmpty()?Mist:Coral,520);
        D.Text(TEXT("Tab 换栏      ")+Hint(TEXT("ApplySize"))+TEXT(" 应用      Esc 返回"),M,Y+85,17,Jade);
        return;
    }
    if(!Unwritten && Studio->HasUnsaved())Strip(12,580,Studio->Warnings()+TEXT(" · F5 重试"),Coral);
    if(B.PanelMode){B.DrawFrame(D);return;}
    if(Power.Editing()){FRoomDraw Bench(Hud,Canvas);Power.Paint(Bench);return;}
    if(Display.Prompt()){Display.Paint(D);Display.Feedback(D);return;}
    if(!Opt.HUD&&!Unwritten&&!Studio->HasUnsaved())Display.Feedback(D);
    if(!Opt.HUD&&!B.bNumber)
    {
        if(B.IsHolding() && B.LiveHand() && B.Landing.Id && B.Landing.Frame+1>=GFrameCounter)
        {
            B.LastOutline=B.Landing;B.LastOutline.Frame=GFrameCounter;
        }
        if(P.bTrace && B.Typing.LastTime>0 && Now-B.Typing.LastTime<.12)
            UE_LOG(LogTemp,Display,TEXT("KeyHidden frame=%llu"),GFrameCounter);
        return;
    }
    if(P.Mech)
    {
        P.Mech->Paint(D);
        if(P.Mech->Active())return;
    }
    if(Equipped() || B.bSelecting || B.bMeasuring)B.DrawPreview(Hud,Canvas);
    if(Power.Wiring()){FRoomDraw Tools(Hud,Canvas);Power.Paint(Tools);return;}
    if(!Unwritten && Now<B.SaveUntil && !B.SaveMessage.IsEmpty())D.RightStatusEnd=105.f;
    P.ExplorerView.Paint(P,D,Opt.Reticle);
    if(Display.Busy()){Display.Paint(D);Display.Feedback(D);return;}
    if(B.PlayerProfile()&&B.CircuitWorldId().StartsWith(TEXT("ED01CA70"))&&Opt.Help&&!P.bHarbor&&
       !Power.Wiring()&&!Power.Editing()&&!B.bNumber&&!B.PanelMode&&Context()==Room::Bare&&Opt.HUD)
    {
        const float Left=D.W-464.f, CardTop=D.StatusRow(true,133.f);
        D.Round(Left,CardTop,444,133,11,RGB(0x0c2324,.93f));
        D.Left(TEXT("电动车    /    双路驱动"),Left+17,CardTop+21,18,Gold,410);
        D.Left(TEXT("Ctrl+G、Home、→ 选 #2，R 松开，Esc 收起"),Left+17,CardTop+53,16,Cream,410);
        D.Left(TEXT("Ctrl+B   空格双驱    按 K 或 J 再松空格，左或右转"),Left+17,CardTop+81,15,Cream,410);
        D.Left(TEXT("先按回空格再松单键    全松断电，提前留滑行距离"),Left+17,CardTop+109,15,Cream,410);
    }
    const bool PlainHints=!P.bHarbor && Context()==Room::Bare && Opt.Help;
    const auto& T=B.Typing;
    const auto* GM=P.GetWorld()->GetAuthGameMode<AStudyGameMode>();
    const bool Near=GM && GM->Deck.bNear;
    const bool Fresh=T.LastTime>0 && Now-T.LastTime<2.;
    const float GoalHeight=T.bSuccess&&B.PortalOpen&&!Fresh?34.f:(Near||Fresh||!T.Line.IsEmpty())?65.f:34.f;
    if(PlainHints)
    {
        D.LeftStatusEnd=(Opt.Goal||Fresh)?((T.bCaps||T.bShift||!T.bNum||T.bScroll)?173.f:76.f+GoalHeight):74.f;
        Power.Paint(D);
    }
    if(Opt.Help&&B.Count>0&&!B.bSelecting)
    {
        const float Row=D.StatusRow(false,33.f);
        const FString Commands=Hint(TEXT("Assembly"))+TEXT(" 机架")+(PlainHints ?
            TEXT("     ")+Hint(TEXT("Wind"))+TEXT(" 轴与绕线     ")+Hint(TEXT("Tether"))+TEXT(" 挂绳 / 弹性带") : FString());
        const float Width=PlainHints?392.f:158.f;
        D.Round(20,Row,Width,33,9,Base);
        D.Left(Commands,33,Row+16,15,Cream,Width-24.f);
    }
    if(B.Released.Num()||B.Hinges.Num())
    {
        const int32 Id=B.IsLoose()?B.LooseId:B.AimId();
        const FString What=B.IsHolding()?TEXT("手中"):B.IsLoose()?TEXT("已选"):B.Released.Contains(Id)?TEXT("散木"):B.Articulated(Id)?TEXT("板"):B.ByWood(Id)?TEXT("柱"):TEXT("木");
        const float Row=D.StatusRow(false,40.f);
        D.Round(20,Row,302,40,9,Base);
        const FString TargetText=Id?FString::Printf(TEXT("%s #%d"),*What,Id):TEXT("瞄准木件");
        D.Left(FString::Printf(TEXT("轴 %d   板 %d   散木 %d   %s"),B.Hinges.Num(),B.BoardCount(),B.Released.Num()-int(B.IsHolding()),*TargetText),33,Row+20,15,Cream,279);
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")) && T.LastTime>0 && Now-T.LastTime<.12)
        UE_LOG(LogTemp,Display,TEXT("KeyEcho frame=%llu wall=%.9f line=%s last=%s won=%d"),GFrameCounter,Now,*T.Hex(),*T.LastKeys,int(T.bSuccess));
    D.Round(20,20,198,48,12,Glass);
    D.Wood(44,45);
    D.Left(FStudyBuilder::Volume(B.BalanceMM3),65,44,19,Cream,142);
    if(Equipped() || B.FreeCount()<20)
    {
        D.Round(232,20,143,48,12,Glass);
        D.Text(FString::Printf(TEXT("还可放 %d 件"),B.FreeCount()),303,44,15,Mist);
    }
    D.Round(W-198,20,178,48,12,Glass);
    float Ratio=P.GetBodyScale();
    D.Left(TEXT("身高"),W-183,44,14,Mist);
    D.Right(FString::Printf(TEXT("%.2f mm"),1730.*Ratio),W-34,44,18,Gold,107);
    if(P.bHarbor){D.Round(20,77,190,34,10,Glass);D.Left(P.Night?TEXT("三月的书房    日落后"):TEXT("三月的书房    夕照"),36,94,15,Gold);}
    else if(Opt.Goal || Fresh)
    {
        const float HH=GoalHeight;
        D.Round(20,76,226,HH,10,Glass);
        D.Left(T.bSuccess?(B.PortalOpen?TEXT("完成   march world"):TEXT("输入正确 · 待保存")):(T.Matches()?TEXT("踩 Enter 确认"):Fresh&&T.Feedback==TEXT("请检查拼写和空格")?TEXT("请检查拼写和空格"):TEXT("目标   march world")),36,93,16,T.bSuccess?Jade:Gold);
        if(HH>40)
        {
            D.Left(T.Line.Right(19).Replace(TEXT(" "),TEXT("·"))+TEXT("_"),36,121,18,Cream,162);
            D.Right(T.LastKeys.Left(6),234,121,13,Jade,40);
        }
        if(Near && (T.bCaps||T.bShift||!T.bNum||T.bScroll))
        {
            D.Round(20,145,226,28,6,Glass);
            D.Text(FString(T.bCaps?TEXT("CAPS "):TEXT(""))+(T.bShift?TEXT("SHIFT "):TEXT(""))+(!T.bNum?TEXT("NUM 关 "):TEXT(""))+(T.bScroll?TEXT("SCR"):TEXT("")),133,159,13,Gold);
        }
    }
    if(!Unwritten && Now<B.SaveUntil && !B.SaveMessage.IsEmpty())
    {
        D.Round(W-242,75,222,30,9,Glass);
        D.Text(B.SaveMessage,W-131,90,14,Jade,208);
    }
    FString Title, Guide;
    Col Tone=Cream;
    auto Key=[&](const TCHAR* Id,const TCHAR* Desc){return Hint(Id)+TEXT(" ")+Desc+TEXT("    ");};
    if(B.IsLoose())
    {
        if(B.IsHolding())
        {
            const bool Blocked=B.Reason!=TEXT("Clear")||B.StuckAtContact();
            Title=Blocked?GuideText(B.LooseHint):B.LandingLine();
            if(Title.IsEmpty())Title=TEXT("移动视角，带着木件走");
            Tone=Blocked?Coral:B.LandingSafe()?Jade:Gold;
            Guide=Key(TEXT("Fit"),TEXT("空中摆正"))+Key(TEXT("Drop"),TEXT("松手"))+Key(TEXT("Cancel"),TEXT("还原到试放前"));
        }
        else
        {
            Title=B.bPinReady?TEXT("已停稳 · 核对轮廓后重新固定"):B.GripLine;
            if(Title.IsEmpty() || (!B.bPinReady && B.Reason!=TEXT("Moving") && !B.LooseHint.IsEmpty()))Title=GuideText(B.LooseHint);
            Guide=Key(TEXT("Select"),TEXT("放开选择"))+Key(TEXT("Grip"),TEXT("拿起"))+Key(TEXT("Pin"),TEXT("复固"))+Key(TEXT("Cancel"),TEXT("还原"));
            if(!B.bGripReady && !B.LiftLine.IsEmpty() && B.LiftLine.Contains(TEXT("身高不足")))Title=B.LiftLine;
            Tone=B.bPinReady?Jade:Gold;
        }
    }
    else if(B.bMeasuring){Title=B.MeasureReadout;Guide=GuideText(B.MeasureDetail);Tone=Jade;}
    else if(B.bMoving)
    {
        Title=B.bValidMove?B.ActionLine():GuideText(B.MoveHint);
        Guide=FString::Printf(TEXT("%s 轴 %c    %s 步长 %d mm    %s 位移    %s 旋转    %s 提交"),*Hint(TEXT("Axis")),TEXT("XYZ")[B.MoveAxis],*Hint(TEXT("Step")),B.MoveStep,*Hint(TEXT("Edit")),*Hint(TEXT("Rotate")),*Hint(TEXT("MoveYes")));
        Tone=B.bValidMove?Jade:Coral;
    }
    else if(B.bSelecting)
    {
        Title=B.Selection.Num()==1?B.LiftLine:B.ActionLine();
        if(B.Selection.IsEmpty())Guide=Key(TEXT("PickPart"),TEXT("选择木件"))+Key(TEXT("Select"),TEXT("返回"));
        else if(B.SelectedGroup())Guide=Key(TEXT("Assembly"),TEXT("机架"))+Key(TEXT("Release"),TEXT("整体释放"))+Key(TEXT("Move"),TEXT("变换"))+Key(TEXT("Split"),TEXT("拆组"))+Key(TEXT("Member"),TEXT("增减"))+Key(TEXT("SaveCard"),TEXT("另存"))+Key(TEXT("Sample"),TEXT("复制"));
        else Guide=Key(TEXT("PickPart"),TEXT("增减"))+Key(TEXT("Group"),TEXT("成组"))+Key(TEXT("Move"),TEXT("变换"))+(B.Selection.Num()==1?Key(TEXT("Release"),TEXT("解除固定")):TEXT(""));
    }
    else if(B.ScenePick)
    {
        Title=B.Target;Tone=Gold;
        if(B.SceneAim&0xffffff)Title=(B.bWholeChair?TEXT("整把剩余   /   "):TEXT("单件   /   "))+Title;
        Guide=Key(TEXT("Take"),TEXT("确认取材"))+Key(TEXT("Cancel"),TEXT("取消"))+((B.SceneAim&0xffffff)?Key(TEXT("Scope"),TEXT("改范围后重选")):TEXT(""));
    }
    else if(InspectId)
    {
        Title=AskRecycle?B.Target:B.LiftLine;
        Guide=AskRecycle?Key(TEXT("RecycleYes"),TEXT("确认回收"))+Key(TEXT("Cancel"),TEXT("保留")):
            Key(TEXT("Sample"),TEXT("取样"))+Key(TEXT("Move"),TEXT("变换"))+Key(TEXT("Release"),TEXT("解除固定"))+Key(TEXT("Recycle"),TEXT("回收"));
        Tone=AskRecycle?Coral:Gold;
    }
    else if(Equipped())
    {
        const int64 Cost=B.PlanSlot?B.CurrentPlan().Cost:B.CostMM3();
        const FString Dims=B.PlanSlot?FString::Printf(TEXT("%d 件   %d°"),B.CurrentPlan().Parts.Num(),B.Turn*90):B.Dimensions(B.SizeMM);
        Title=ItemName+TEXT("    ")+Dims+TEXT("    ")+FStudyBuilder::Volume(Cost);
        Tone=B.bCanPlace?Jade:Coral;
        if(Cost>B.BalanceMM3)Guide=FString::Printf(TEXT("还差 %lld mm³    "),Cost-B.BalanceMM3)+(B.PlanSlot?Key(TEXT("Bag"),TEXT("编辑")):Key(TEXT("Edit"),TEXT("改尺寸")));
        else if(!B.bCanPlace)Guide=GuideText(B.Status);
        else if(B.Aligning())Guide=Key(TEXT("Place"),TEXT("确认齐边"))+Key(TEXT("Cancel"),TEXT("取消齐边"));
        else Guide=Key(TEXT("Place"),TEXT("放置"))+Key(TEXT("Cancel"),TEXT("收起"))+(B.PlanSlot?Key(TEXT("Rotate"),TEXT("旋转")):Key(TEXT("Edit"),TEXT("改尺寸")))+(Opt.SnapHint?Key(TEXT("Snap"),(B.PlanSlot?B.bPlanSnap:B.bSnap)?TEXT("居中开"):TEXT("居中关")):TEXT(""));
    }
    else
    {
        Title=B.Target;
        if(B.AimId())Guide=Key(TEXT("Inspect"),TEXT("查看木件"))+Key(TEXT("Sample"),TEXT("取样"))+Key(TEXT("Select"),TEXT("选择"));
        else if(B.SceneAim)Guide=Key(TEXT("Inspect"),TEXT("预选取材"))+((B.SceneAim&0xffffff)?Key(TEXT("Scope"),B.bWholeChair?TEXT("当前整椅"):TEXT("当前单件")):TEXT(""));
        else if(Opt.Help)Guide=Key(TEXT("Bag"),TEXT("背包"))+Key(TEXT("Design"),TEXT("方案"))+
            Key(TEXT("ImportGlb"),TEXT("导入 GLB"))+(Display.Count()?Key(TEXT("EditGlb"),TEXT("调整摆件")):Key(TEXT("Help"),TEXT("操作一览")));
    }
    if(!B.Notice.IsEmpty() && !B.ScenePick && !InspectId && !(Equipped() && B.Reason==TEXT("NotEnough")) && !(B.IsHolding() && B.Reason!=TEXT("Clear"))){Title=GuideText(B.Notice);Tone=B.ErrorHit.IsEmpty()?Gold:Coral;}
    bool LinkPrompt=false,LinkWarn=false;
    if(!B.IsLoose()&&Context()==Room::Bare&&B.Released.Contains(B.AimId())&&!Unwritten)
    {
        Title=FString::Printf(TEXT("散木 #%d · 左键选中"),B.AimId());
        Guide=TEXT("选中后可拿起、复固或还原");
    }
    if(B.PivotTool && !Unwritten)LinkPrompt=B.PivotTool->Paint(D,Title,Guide,LinkWarn);
    if(LinkPrompt)Tone=LinkWarn?Coral:Jade;
    if(P.GrowthBlocked()){Title=TEXT("上方或身旁受阻，换个位置再长大");Tone=Coral;}
    const bool Small=Ratio<.06;
    const float Side=Small?43:56, Pad=Small?5:6, Total=9*(Side+Pad)-Pad;
    const float Bottom=H-Side-19;
    if(!P.TransitPrompt.IsEmpty() && !Unwritten && (!B.IsLoose()||(!B.IsHolding()||B.Reason==TEXT("Clear"))))
    {
        if(!B.IsLoose()||Title.IsEmpty())Title=P.bHarbor?TEXT("昨日的寝室"):(B.PortalOpen?TEXT("显示器   /   三月"):TEXT("显示器   /   等待保存"));
        Guide=P.TransitPrompt;
    }
    const bool Fading=!LinkPrompt&&P.TransitPrompt.IsEmpty()&&Opt.Fade && Context()==Bare && Now-LastAction>4 && !B.SceneAim && !B.AimId();
    if((!Title.IsEmpty()||!Guide.IsEmpty()) && (!Fading || !B.Notice.IsEmpty()))
    {
        const float Top=Small? ((Unwritten||Studio->HasUnsaved())?56:19):Bottom-83;
        const float Height=Title.IsEmpty()||Guide.IsEmpty()?38:63;
        const float X=Small?M-260:M-301, Width=2*(M-X);
        D.Round(X,Top,Width,Height,12,Glass);
        if(!Title.IsEmpty())D.Text(Title,M,Top+20,18,Tone,Width-24);
        if(!Guide.IsEmpty())D.Text(Guide,M,Top+(Title.IsEmpty()?19:45),15,Mist,Width-24);
    }
    if(P.bTrace && (GFrameCounter%30==0 || (B.ScenePick && GFrameCounter%3==0)))
        UE_LOG(LogTemp,Display,TEXT("RoomHUD frame=%llu hand=%d scale=%.9f stock=%lld slot=%d title=%s guide=%s"),
            GFrameCounter,int(Context()),P.GetBodyScale(),B.BalanceMM3,Slot,*Title,*Guide);
    if(Fading && Small)return;
    D.Alpha=Fading?.42f:1.f;
    D.Round(M-Total/2-8,Bottom-8,Total+16,Side+16,12,Glass);
    for(int i=0;i<9;i++) DrawSlot(D,Bag.Bar[i],M-Total/2+i*(Side+Pad),Bottom,Side,i+1,Slot==i+1,false,false);
    if(!Small)
    {
        D.Round(M-Total/2-89,Bottom+6,73,Side-12,10,Glass);
        D.Text(Equipped()?TEXT("收起"):TEXT("空手"),M-Total/2-52,Bottom+Side*.5,16,Equipped()?Mist:Gold);
        D.Round(M+Total/2+16,Bottom+6,96,Side-12,10,Glass);
        D.Text(Hint(TEXT("Bag"))+TEXT("  背包"),M+Total/2+64,Bottom+Side*.5,16,Cream,84);
    }
}
void FRoomUI::Panels(FRoomDraw& D)
{
    if(Studio)Studio->Draw(D);
}
