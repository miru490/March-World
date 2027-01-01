#include "RoomStudio.h"
#include "Engine/Canvas.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"

using namespace Room;

namespace
{
    const FString AxisName=TEXT("XYZ");
    FString Num(int V){return FString::FromInt(V);}
    FString Exact(int64 V){return FString::Printf(TEXT("%lld mm³"),V);}
    FString Cell(int I){return TEXT("cell")+Num(I);}
    FString EdgeName(int I,int Side)
    {
        return FString::Printf(TEXT("%c   %s"),TEXT("XYZ")[I],!Side?TEXT("居中"):Side<0?TEXT("低边"):TEXT("高边"));
    }
}
void FRoomStudio::Zone(const FString& Id,float X,float Y,float W,float H)
{
    Regions.Add(Region{Id,FBox2D(Pt(X,Y),Pt(X+W,Y+H))});
}
void FRoomStudio::Button(FRoomDraw& D,const FString& Id,const FString& Label,float X,float Y,float W,float H,int Style)
{
    bool Disabled=Style<0;
    if(!Disabled)Zone(Id,X,Y,W,H);
    bool Over=!Disabled && Regions.Last().Bounds.IsInside(Mouse);
    auto Bg=Disabled?Ink:Style==1?Gold:Style==2?RGB(0x325e52):Style==3?RGB(0x543c32):Pine;
    auto Edge=Disabled?RGB(0x253c39):Style==1?Gold:Style==2?Jade:Style==3?Coral:Hair;
    auto Text=Disabled?Dim:Style==1?Dark:Style==3?Coral:Cream;
    if(Over){Bg=Style==1?Paper:RGB(0x396054);Edge=Style==1?Paper:Gold;}
    if(Pressed==Id)Y+=1;
    D.Frame(X,Y,W,H,8,Bg,Edge,Over?1.7f:1.f);
    if(Id==TEXT("name")&&Label.Len()>18)
    {
        int Mid=(Label.Len()+1)/2;
        if(Label[Mid]>=0xdc00 && Label[Mid]<=0xdfff)++Mid;
        D.Text(Label.Left(Mid),X+W*.5f,Y+H*.28f,14,Text,W-11);
        D.Text(Label.Mid(Mid),X+W*.5f,Y+H*.72f,14,Text,W-11);
    }
    else D.Text(Label,X+W*.5f,Y+H*.5f,16,Text,W-11);
}
void FRoomStudio::Shell(FRoomDraw& D,const FString& Caption,const FString& Subtitle)
{
    D.Round(70,73,1140,590,20,RGB(0x071011,.53));
    D.Frame(70,64,1140,590,19,Base,Hair,1);
    D.Left(Caption,101,103,26,Cream);
    D.Left(Subtitle,286,104,16,Mist,460);
    D.Wood(891,103);
    D.Left(B.Volume(B.BalanceMM3),915,103,17,Gold,142);
    Button(D,TEXT("back"),TEXT("返回  Esc"),1073,84,106,38);
    D.Rect(100,140,1080,1,Hair);
}
void FRoomStudio::Draw(FRoomDraw& D)
{
    PixelScale=D.S;PixelW=D.Canvas->ClipX;PixelH=D.Canvas->ClipY;
    ValidateDisplay();Point();
    Regions.Reset();
    const double Now=FPlatformTime::Seconds();
    if(U.Page!=Page::Main && U.Page!=Page::Light)D.Rect(0,0,D.W,D.H,RGB(0x041313,.63));
    D.Pad=Pt(D.MX-640,D.MY-360);
    if(U.Page==Page::Bag)BagPage(D);
    else if(U.Page==Page::Choose)Choices(D);
    else if(U.Page==Page::Basic)Basic(D);
    else if(U.Page==Page::Shop)Bench(D);
    else if(U.Page==Page::Options)Controls(D);
    else if(U.Page==Page::Help)HelpPage(D);
    else if(U.Page==Page::Light)LightPage(D);
    else Front(D);
    if(Editor)
    {
        Regions.Reset();
        D.Rect(-D.Pad.X,-D.Pad.Y,D.W,D.H,RGB(0x071516,.85));
        D.Round(368,229,544,258,18,Base);
        D.Text(Writing==TEXT("filter")?TEXT("搜索动作或键名"):TEXT("给方案起名   ·   1–32 字"),640,278,22,Cream);
        Button(D,TEXT("textOK"),TEXT("完成"),645,407,160,44,1);
        Button(D,TEXT("textCancel"),TEXT("取消"),475,407,160,44);
        if(AcceptEditor || Writing.IsEmpty())EndText(AcceptEditor);
    }
    if(Answer)
    {
        Regions.Reset();
        D.Rect(-D.Pad.X,-D.Pad.Y,D.W,D.H,RGB(0x071516,.75));
        D.Frame(316,254,648,212,18,Base,Hair);
        if(Answer!=5)D.Text(Prompt,640,320,21,Cream,584);
        if(Answer==5)CloseGuard(D);
        else if(Answer==3)
        {
            Button(D,TEXT("yes"),TEXT("另存一份"),374,382,170,45,1);
            Button(D,TEXT("discard"),TEXT("放弃"),555,382,170,45,3);
            Button(D,TEXT("cancel"),TEXT("继续编辑"),736,382,170,45);
        }
        else
        {
            Button(D,TEXT("cancel"),TEXT("取消"),455,379,176,45);
            Button(D,TEXT("yes"),TEXT("确认"),649,379,176,45,1);
        }
    }
    if(HasUnsaved()||B.bDirty||Now<FlashUntil)
    {
        FString Message=B.bDirty?TEXT("世界未保存 · F5 重试"):U.Display.Unsaved()?TEXT("摆件布局未保存 · F5 重试"):
            U.Power.Unsaved()?TEXT("实验桌未保存 · F5 重试"):ShelfFile.Dirty?TEXT("方案未保存 · F5 重试"):ConfigFile.Dirty?TEXT("设置未保存 · F5 重试"):Flash;
        D.Frame(365,39,550,37,9,Dark,Hair);
        D.Text(Message,640,57,16,(B.bDirty||HasUnsaved())?Coral:Gold,524);
    }
    if(!DrawTime)
    {
        DrawTime=Now;
        UE_LOG(LogTemp,Display,TEXT("RoomPanel first=%d frame=%llu ms=%.5f width=%.0f height=%.0f scale=%.6f stock=%lld seq=%lld"),
            int(U.Page),GFrameCounter,1000.*(FPlatformTime::Seconds()-U.Opened),PixelW,PixelH,PixelScale,B.BalanceMM3,B.Sequence);
    }
}
void FRoomStudio::BagPage(FRoomDraw& D)
{
    D.Round(174,66,932,601,24,RGB(0x051011,.54));
    D.Frame(174,57,932,604,20,Base,Hair);
    D.Left(TEXT("背包"),210,100,27,Cream);
    D.Wood(305,99,1.05f);D.Left(TEXT("共用木料"),326,99,15,Mist);
    D.Left(B.Volume(B.BalanceMM3),398,99,17,Gold,177);
    Button(D,TEXT("undo"),TEXT("撤销"),592,80,72,38,Past.Num()?0:-1);
    Button(D,TEXT("redo"),TEXT("重做"),672,80,72,38,Future.Num()?0:-1);
    Button(D,TEXT("make"),TEXT("＋  新建方案"),793,79,145,41,1);
    Button(D,TEXT("exit"),P.bHarbor?TEXT("返回书房"):TEXT("返回寝室"),950,79,119,41);
    D.Rect(209,136,861,1,Hair);
    D.Left(TEXT("我的方案   ")+Num(Count()),210,163,17,Cream);
    const int Pages=FMath::Max(1,(U.Bag.Cards.Num()+26)/27);
    if(Pages>1)
    {
        Button(D,TEXT("older"),TEXT("‹"),362,148,38,31,Sheet?0:-1);
        D.Text(Num(Sheet+1)+TEXT(" / ")+Num(Pages),449,163,16,Gold);
        Button(D,TEXT("newer"),TEXT("›"),498,148,38,31,Sheet+1<Pages?0:-1);
    }
    D.Right(U.Display.Status(),750,163,14,U.Display.Missing()?Gold:Mist,200);
    Button(D,TEXT("glbEdit"),FString::Printf(TEXT("调整摆件  %d"),U.Display.Count()),766,146,127,34,U.Display.Count()?0:-1);
    Button(D,TEXT("glbOpen"),TEXT("导入 GLB   ")+U.Hint(TEXT("ImportGlb")),903,146,166,34,2);
    const float Side=87;
    for(int I=0;I<36;I++)
    {
        const int Key=I<27?Sheet*27+I:10000+I-27;
        float X=211+(I%9)*96,Y=I<27?188+(I/9)*95:510;
        Zone(Cell(Key),X,Y,Side,Side);
        bool On=Regions.Last().Bounds.IsInside(Mouse);
        U.DrawSlot(D,At(Key),X,Y,Side,I<27?0:I-26,Source==Key||((Fresh||Picked)&&Key<10000&&At(Key)==(Fresh?Fresh:Picked)),On,true);
    }
    D.Left(TEXT("快捷栏"),210,487,17,Cream);
    D.Right(TEXT("拖换格子     ·     Shift + 点击放入空位     ·     右键移出"),1068,487,14,Mist);
    if(const auto* Item=U.Bag.Find(Picked))
    {
        D.Left(Item->Name,212,628,17,Gold,208);
        D.Left(Source>=0?TEXT("点目标格放入 · Esc 取消"):TEXT("拖动或按快捷格键"),432,628,14,Mist,213);
        Button(D,TEXT("use"),TEXT("拿到手上"),681,609,119,38,1);
        Button(D,TEXT("edit"),TEXT("编辑"),812,609,119,38);
        Button(D,TEXT("erase"),TEXT("清除"),943,609,119,38,3);
    }
    else D.Left(TEXT("悬停查看详情   ·   拖入快捷栏，或点选再点目标格   ·   Ctrl + Z 撤销整理"),211,628,15,Mist,842);
    FString Over=Hit();
    if(Hover!=Over){Hover=Over;HoverAt=FPlatformTime::Seconds();}
    if(Drag&&Pressed.StartsWith(TEXT("cell")))
    {
        if(auto* Item=U.Bag.Find(At(FCString::Atoi(*Pressed.Mid(4)))))
        {
            D.Frame(Mouse.X-38,Mouse.Y-37,76,74,10,Pine,Gold);
            D.Icon(Item->Plan,Mouse.X,Mouse.Y,59,56);
        }
    }
    else if(Over.StartsWith(TEXT("cell")) && FPlatformTime::Seconds()-HoverAt>.26 && !Answer)
    {
        if(const auto* Item=U.Bag.Find(At(FCString::Atoi(*Over.Mid(4)))))
        {
            float X=FMath::Clamp(Mouse.X-155.,42.,910.),Y=Mouse.Y>340?Mouse.Y-194:Mouse.Y+58;
            int I=U.Bag.Slot(Item->Id);
            D.Frame(X,Y,323,132,11,Dark,Hair);
            if(Item->Name.Len()>18)
            {
                int Mid=(Item->Name.Len()+1)/2;
                if(Item->Name[Mid]>=0xdc00&&Item->Name[Mid]<=0xdfff)++Mid;
                D.Left(Item->Name.Left(Mid),X+16,Y+14,15,Gold,290);
                D.Left(Item->Name.Mid(Mid),X+16,Y+32,15,Gold,290);
            }
            else D.Left(Item->Name,X+16,Y+22,18,Gold,290);
            D.Left(BoundsOf(Item->Plan.Parts),X+16,Y+52,16,Cream,290);
            D.Left(Num(Item->Plan.Parts.Num())+TEXT(" 件    ·    ")+Exact(Item->Plan.Cost),X+16,Y+82,15,Mist,290);
            D.Left(FString::Printf(TEXT("可做 %lld %s"),B.BalanceMM3/Item->Plan.Cost,Item->Single()?TEXT("块"):TEXT("套")),X+16,Y+110,16,Jade,171);
            D.Right(I?TEXT("快捷格 ")+Num(I):TEXT("未上栏"),X+304,Y+110,15,Mist);
        }
    }
}
void FRoomStudio::Choices(FRoomDraw& D)
{
    D.Frame(150,108,980,504,20,Base,Hair);
    D.Left(TEXT("方案"),191,157,28,Cream);
    D.Left(TEXT("设计不消耗木料"),279,158,16,Mist);
    Button(D,TEXT("shelf"),TEXT("背包"),868,135,98,42);
    Button(D,TEXT("exit"),P.bHarbor?TEXT("返回书房"):TEXT("返回寝室"),977,135,111,42);
    for(int I=0;I<2;I++)
    {
        const int X=190+462*I;
        Zone(I?TEXT("shop"):TEXT("basic"),X,205,438,342);
        bool Over=Regions.Last().Bounds.IsInside(Mouse);
        D.Frame(X,205,438,342,15,I?Pine:Paper,Over?Gold:Hair,Over?3:1);
        List Pieces;
        if(!I)Pieces.Add({{100,58,29},0,0,0});
        else
        {
            // Exploded geometry code for the entry icon, never appended to a draft.
            Pieces.Add({{92,50,9},0,0,30000000});
            Pieces.Add({{12,50,20},-39000000,0,0});
            Pieces.Add({{12,50,20},39000000,0,0});
        }
        D.Sketch(Pieces,Lens(Span(Pieces),{X+219.,324},230,157,32,27,Over?1.06:1),-1,true);
        D.Left(I?TEXT("自定义方案"):TEXT("基础方案"),X+31,464,26,I?Cream:Ink);
        D.Left(I?TEXT("进入工作台，把木件接成作品。"):TEXT("从一个长方体开始，调整尺寸和比例。"),X+31,507,16,I?Mist:Pine,340);
        D.Round(X+356,441,48,48,24,I?Gold:Pine);
        D.Text(TEXT("→"),X+380,465,26,I?Dark:Cream);
    }
    D.Text(TEXT("存入背包后，两间房都能用这份方案。"),640,580,15,Mist);
}
void FRoomStudio::ShowStats(FRoomDraw& D,int64 Cost,int N,float Y)
{
    D.Left(TEXT("单份用料"),895,Y,15,Mist);D.Right(Exact(Cost),1169,Y,16,Cream,182);
    D.Left(TEXT("当前可做"),895,Y+30,15,Mist);
    D.Right(FString::Printf(TEXT("%lld %s"),Cost?B.BalanceMM3/Cost:0,N>1?TEXT("套"):TEXT("块")),1169,Y+30,18,Jade,181);
    if(Cost>B.BalanceMM3)D.Right(TEXT("还差 ")+Exact(Cost-B.BalanceMM3),1169,Y+58,15,Coral,270);
    else D.Right(TEXT("制作方案无需扣料"),1169,Y+58,15,Mist);
    Button(D,TEXT("save"),Editing?TEXT("另存一份"):TEXT("存入背包"),895,578,Editing?136:274,48,Cost&&Invalid.IsEmpty()?1:-1);
    if(Editing)Button(D,TEXT("replace"),TEXT("覆盖原方案"),1042,578,127,48,Cost&&Invalid.IsEmpty()?0:-1);
}
void FRoomStudio::Basic(FRoomDraw& D)
{
    Shell(D,TEXT("基础方案"),TEXT("木材    /    1–2000 mm    /    整毫米"));
    D.Left(TEXT("几何体"),105,183,18,Mist);
    D.Frame(101,211,182,146,13,Pine,Gold);
    List Parts;Parts.Add({Size,0,0,0});
    List Box;Box.Add({{75,49,32},0,0,0});
    D.Sketch(Box,Lens(Span(Box),{192,272},100,71,32,27,1));
    D.Text(TEXT("木长方体"),192,327,17,Cream);
    D.Left(TEXT("点数值直接键入"),104,416,15,Mist);
    D.Left(TEXT("Tab 切换输入栏"),104,444,15,Mist);
    D.Left(TEXT("＋ / − 逐格调整"),104,472,15,Mist);
    D.Left(TEXT("等比时按最小整数步进"),104,500,15,Mist,175);
    D.Frame(307,164,556,456,14,Ink,Hair);
    Zone(TEXT("surface"),307,164,556,456);
    for(int I=-6;I<=6;I++)
    {
        D.Stroke({585.+I*37,234},{585.+I*37,533},RGB(0x31504b,.5));
        D.Stroke({354,385.+I*24},{818,385.+I*24},RGB(0x31504b,.5));
    }
    // Zoom is limited by projected extents, so it cannot cover the controls.
    View=Lens(Span(Parts),{585,378},300,224,Yaw,Tilt,FMath::Min(Zoom,1.56));
    D.Sketch(Parts,View,-1,true);
    Button(D,TEXT("zero"),TEXT("还原视角"),740,177,106,35);
    D.Left(TEXT("按住拖转   ·   滚轮缩放"),329,194,15,Mist);
    D.Text(BoundsOf(Parts),585,583,20,Cream,491);
    D.Left(TEXT("名称"),895,177,15,Mist);
    Button(D,TEXT("name"),Title,895,198,274,40);
    for(int I=0;I<3;I++)
    {
        float Y=263+I*50;
        D.Left(I==0?TEXT("长 X"):I==1?TEXT("宽 Y"):TEXT("高 Z"),895,Y+19,16,Cream);
        Button(D,TEXT("s")+Num(2*I),TEXT("−"),950,Y,38,38);
        Button(D,TEXT("e")+Num(I),Digits[I]+(Field==I?TEXT(" |"):TEXT("")),996,Y,123,38,Field==I?2:0);
        Button(D,TEXT("s")+Num(2*I+1),TEXT("＋"),1127,Y,42,38);
    }
    Button(D,TEXT("ratio"),Proportional?TEXT("已锁定比例    ·    点击解锁"):TEXT("锁定当前比例"),895,417,274,37,Proportional?2:0);
    if(Invalid.Len())D.Text(Invalid,1031,467,14,Coral,274);
    ShowStats(D,CostOf(Parts),1,490);
}
void FRoomStudio::Bench(FRoomDraw& D)
{
    Shell(D,TEXT("自定义方案"),TEXT("建造模式    /    虚拟用料    /    ")+Num(Work.Parts.Num())+TEXT(" 件"));
    Button(D,TEXT("groups"),GroupsShown?TEXT("全部方案    ⇄"):TEXT("基础木件    ⇄"),100,156,209,36,GroupsShown?2:0);
    TArray<const Design*> Materials;
    for(const auto& Q:U.Bag.Cards)if(Q.Id && (Q.Single()||GroupsShown))Materials.Add(&Q);
    BrushOffset=FMath::Clamp(BrushOffset,0,FMath::Max(0,Materials.Num()-5));
    for(int i=0;i<5 && i+BrushOffset<Materials.Num();i++)
    {
        const auto& Card=*Materials[i+BrushOffset];
        const int Y=202+i*74;
        Zone(TEXT("b")+Num(Card.Id),100,Y,209,66);
        const bool On=Card.Id==Brush&&Placing;
        D.Frame(100,Y,209,66,8,On?RGB(0x524433):Pine,On?Gold:Regions.Last().Bounds.IsInside(Mouse)?Jade:Hair);
        D.Icon(Card.Plan,134,Y+33,49,42);
        D.Left(Card.Name,167,Y+20,16,Cream,134);
        D.Left(BoundsOf(Card.Plan.Parts),167,Y+46,14,Mist,132);
    }
    if(!Materials.Num())D.Left(TEXT("先新建一个基础方案"),103,240,15,Gold,205);
    Button(D,TEXT("brushless"),TEXT("↑"),100,583,46,36,BrushOffset?0:-1);
    Button(D,TEXT("brushmore"),TEXT("↓"),263,583,46,36,BrushOffset+5<Materials.Num()?0:-1);
    D.Text(Num(BrushOffset+1)+TEXT(" / ")+Num(Materials.Num()),204,601,15,Mist);
    Button(D,TEXT("undo"),TEXT("撤销"),332,160,79,36,Earlier.Num()?0:-1);
    Button(D,TEXT("redo"),TEXT("重做"),419,160,79,36,Later.Num()?0:-1);
    Button(D,TEXT("bottom"),TEXT("看底面"),623,160,97,36);
    Button(D,TEXT("zero"),TEXT("还原视角"),729,160,125,36);
    D.Frame(332,209,522,365,12,Ink,Hair);
    Zone(TEXT("surface"),332,209,522,365);
    for(int i=-7;i<=7;i++)
    {
        D.Stroke({593.+i*32,256},{593.+i*32,530},RGB(0x31504b,.5));
        D.Stroke({362,392.+i*19},{824,392.+i*19},RGB(0x31504b,.5));
    }
    if(Work.Parts.IsEmpty())
    {
        D.Text(TEXT("从一块木头开始"),593,370,24,Gold);
        D.Text(TEXT("左边选木件，点击这里放下"),593,414,16,Mist);
    }
    else
    {
        View=Lens(Span(Work.Parts),{593,391},297,197,Yaw,Tilt,FMath::Min(Zoom,1.53));
        D.Sketch(Work.Parts,View,Work.Index,Work.Parts.Num()<=64);
        D.Left(Placing?TEXT("点击表面接件"):TEXT("点击选中木件"),349,231,15,Gold);
        D.Right(TEXT("拖转 · 滚轮缩放"),837,231,14,Mist);
        D.Text(BoundsOf(Work.Parts),593,551,16,Cream,464);
    }
    D.Left(TEXT("设落地面 · 整件翻转"),333,605,15,Mist);
    for(int i=0;i<3;i++)Button(D,TEXT("g")+Num(i),TEXT("绕 ")+AxisName.Mid(i,1),546+104*i,586,94,37,Work.Parts.Num()?0:-1);
    Button(D,TEXT("name"),Title,895,155,274,36);
    Button(D,TEXT("brush"),TEXT("接件"),895,201,132,36,Placing?2:0);
    Button(D,TEXT("free"),TEXT("移动 / 编辑"),1037,201,132,36,Placing?0:2);
    if(Placing)
    {
        const TCHAR* Faces[]={TEXT("−X"),TEXT("+X"),TEXT("−Y"),TEXT("+Y"),TEXT("底"),TEXT("顶")};
        D.Left(TEXT("接到选中件的哪一面"),895,257,15,Mist);
        for(int i=0;i<6;i++)Button(D,TEXT("f")+Num(i),Faces[i],895+i*46,276,42,34,Face==i?2:0);
        Button(D,TEXT("edgeu"),EdgeName((Face/2+1)%3,AlignU),895,320,132,35);
        Button(D,TEXT("edgev"),EdgeName((Face/2+2)%3,AlignV),1037,320,132,35);
        D.Left(BoundsOf(Stamp),895,375,15,Cream,268);
        for(int I=0;I<3;I++)Button(D,TEXT("r")+Num(I),TEXT("转 ")+AxisName.Mid(I,1),895+94*I,394,86,33);
        Button(D,TEXT("add"),Work.Parts.Num()?TEXT("按面与齐边接上"):TEXT("放在中央"),895,435,274,37,Brush?2:-1);
    }
    else
    {
        const bool Has=Work.Parts.IsValidIndex(Work.Index);
        Button(D,TEXT("nextpiece"),Has?TEXT("选中 #")+Num(Work.Index+1)+TEXT("  ›"):TEXT("未选择"),895,246,135,34,Has?0:-1);
        Button(D,TEXT("step"),TEXT("步长 ")+Num(StepMM)+TEXT(" mm"),1038,246,131,34);
        for(int I=0;I<3;I++)
        {
            int Y=290+I*38;
            D.Left(AxisName.Mid(I,1),895,Y+15,16,Gold);
            Button(D,TEXT("m")+Num(2*I),TEXT("−"),917,Y,37,33,Has?0:-1);
            D.Text(Has?FString::SanitizeFloat(Center(Work.Parts[Work.Index])[I],0):TEXT("—"),1006,Y+16,15,Cream,91);
            Button(D,TEXT("m")+Num(2*I+1),TEXT("+"),1059,Y,37,33,Has?0:-1);
            Button(D,TEXT("r")+Num(I),TEXT("转 ")+AxisName.Mid(I,1),1103,Y,66,33,Has?0:-1);
        }
        Button(D,TEXT("copy"),TEXT("复制"),895,412,132,35,Has?0:-1);
        Button(D,TEXT("remove"),TEXT("删除"),1037,412,132,35,Has?3:-1);
        D.Left(TEXT("坐标以 mm 显示，")+U.Hint(TEXT("Rotate"))+TEXT(" 旋转选中件"),895,466,14,Mist,273);
    }
    ShowStats(D,CostOf(Work.Parts),Work.Parts.Num(),490);
}
