#include "RoomStudio.h"
#include "DormScene.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "Camera/CameraComponent.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "UnrealEngine.h"
#include "DynamicRHI.h"
#include "Misc/CommandLine.h"

using namespace Room;
namespace
{
    const TCHAR* Tabs[]={TEXT("键鼠"),TEXT("画面"),TEXT("声音"),TEXT("界面"),TEXT("玩法")};
    const TCHAR* Modes[]={TEXT("窗口"),TEXT("无边框全屏"),TEXT("独占全屏")};
    const TCHAR* QualityNames[]={TEXT("流畅"),TEXT("平衡"),TEXT("精细")};
    EWindowMode::Type VideoMode(int I){return I==1?EWindowMode::WindowedFullscreen:I==2?EWindowMode::Fullscreen:EWindowMode::Windowed;}
    void SetInt(const TCHAR* Name,int V){if(auto* C=IConsoleManager::Get().FindConsoleVariable(Name))C->Set(V,ECVF_SetByCode);}
    int ReadInt(const TCHAR* Name){if(auto* C=IConsoleManager::Get().FindConsoleVariable(Name))return C->GetInt();return -1;}
    FString Percent(float V){return FString::Printf(TEXT("%d %%"),FMath::RoundToInt(100.f*V));}
    FString Toggle(bool V){return V?TEXT("开启"):TEXT("关闭");}
    TArray<int> Pack(const Options& S)
    {
        return {FMath::RoundToInt(S.Sensitivity*100),int(S.Invert),int(S.Reverse),S.Pixels.X,S.Pixels.Y,S.Window,S.Quality,S.Limit,
            int(S.Vsync),FMath::RoundToInt(S.Volume*100),FMath::RoundToInt(S.Effects*100),int(S.Mute),
            FMath::RoundToInt(S.Scale*100),FMath::RoundToInt(S.Alpha*100),int(S.Reticle),int(S.Fade),int(S.Help),int(S.Goal),int(S.HUD),
            FMath::RoundToInt(S.Fov),int(S.Gentle),int(S.SnapHint),FMath::RoundToInt(S.Ambience*100),
            int(S.Third),int(S.LeftShoulder),S.Distance+5};
    }
}
bool FRoomStudio::WriteConfig()
{
    if(!B.Leased())return false;
    FString Text=FString::JoinBy(Pack(U.Opt),TEXT(" "),[](int N){return FString::FromInt(N);});
    for(const auto& A:U.Keys)
        Text+=FString::Printf(TEXT("\n%s|%s|%s|%d"),*A.Id,*A.Main,*A.Alt,int(A.Favorite));
    return ConfigFile.Save(Text);
}
bool FRoomStudio::ReadConfig(const FString& Data)
{
    TArray<FString> Lines,Fields;
    Data.ParseIntoArrayLines(Lines,false);
    const int SavedCount=Lines.Num()-1;
    const bool Legacy=SavedCount==75;
    if(!Legacy && SavedCount!=80 && SavedCount!=82 && SavedCount!=85 &&
       SavedCount!=86 && SavedCount!=87 && SavedCount!=90 && SavedCount!=93 && SavedCount!=95 && SavedCount!=96 &&
       SavedCount!=98 && SavedCount!=99 && SavedCount!=U.Keys.Num())return false;
    Lines[0].ParseIntoArrayWS(Fields);
    if(Legacy && Fields.Num()!=22 && Fields.Num()!=23)return false;
    if(Fields.Num()==22)Fields.Add(TEXT("75"));
    if(Fields.Num()==23){Fields.Add(TEXT("1"));Fields.Add(TEXT("0"));Fields.Add(TEXT("5"));}
    if(Fields.Num()!=26)return false;
    const int Low[]={20,0,0,0,0,0,0,0,0,0,0,0,80,40,0,0,0,0,0,65,0,0,0,0,0,0};
    const int High[]={300,1,1,8192,8192,2,2,240,1,100,100,1,110,100,1,1,1,1,1,105,1,1,100,1,1,11};
    int V[26];
    for(int i=0;i<26;i++)
    {
        if(Fields[i].Len()>6||!Fields[i].IsNumeric())return false;
        V[i]=FCString::Atoi(*Fields[i]);
        if(FString::FromInt(V[i])!=Fields[i]||V[i]<Low[i]||V[i]>High[i])return false;
    }
    if((V[3]||V[4]) && (V[3]<960 || V[4]<540))return false;
    if(V[7]!=0 && V[7]<15)return false;
    TArray<Binding> Updated=U.Keys;
    const TSet<FString> NewActions={TEXT("Perspective"),TEXT("Observe"),TEXT("Closer"),TEXT("Farther"),TEXT("Shoulder"),TEXT("ImportGlb"),TEXT("EditGlb"),TEXT("Wave"),TEXT("Bow"),TEXT("Portrait"),TEXT("DeskPower"),TEXT("RoomWire")};
    TSet<FString> Seen;
    for(int Row=1;Row<Lines.Num();++Row)
    {
        Lines[Row].ParseIntoArray(Fields,TEXT("|"),false);
        if(Fields.Num()!=4 || Seen.Contains(Fields[0]) || (Legacy && NewActions.Contains(Fields[0])))return false;
        Seen.Add(Fields[0]);
        const int i=Updated.IndexOfByPredicate([&Fields](const Binding& A){return A.Id==Fields[0];});
        if(i==INDEX_NONE)return false;
        if(Fields.Num()!=4||Fields[0]!=Updated[i].Id||Fields[1].Len()>60||Fields[2].Len()>60||(Fields[3]!=TEXT("1")&&Fields[3]!=TEXT("0")))return false;
        Updated[i].Main=Fields[1];Updated[i].Alt=Fields[2];Updated[i].Favorite=Fields[3]==TEXT("1");
    }
    // Old options may use Ctrl+O or Ctrl+M for another action. Preserve those bindings.
    // Missing IDs inherit defaults. Never displace a saved action.
    for(int32 I=0;I<Updated.Num();++I)
    {
        auto& Action=Updated[I];
        const bool PivotKey=Action.Id.StartsWith(TEXT("Pivot"));
        bool Expected=true;
        if(Action.Id==TEXT("Assembly"))Expected=SavedCount>=100;
        else if(Action.Id==TEXT("Wind"))Expected=SavedCount>=99;
        else if(Action.Id==TEXT("AxisAdd")||Action.Id==TEXT("AxisCycle"))Expected=SavedCount>=98;
        else if(Action.Id==TEXT("Tether"))Expected=SavedCount>=96;
        else if(SavedCount==75)Expected=!NewActions.Contains(Action.Id)&&!PivotKey;
        else if(I<85)Expected=I<SavedCount;
        else if(Action.Id==TEXT("DeskPower"))Expected=SavedCount==86||SavedCount==87||SavedCount>=95;
        else if(Action.Id==TEXT("RoomWire"))Expected=SavedCount==87||SavedCount>=95;
        else if(PivotKey)Expected=SavedCount==93||SavedCount>=95||
            (SavedCount==90 && Action.Id!=TEXT("PivotKind") && Action.Id!=TEXT("PivotUpper") && Action.Id!=TEXT("PivotLower"));
        if(Seen.Contains(Action.Id)!=Expected)return false;
        if(Expected)continue;
        auto Free=[&](const FString& Code)
        {
            for(int32 J=0;J<Updated.Num();++J)
                if(J!=I && (Seen.Contains(Updated[J].Id)||J<I) && (Action.Mask&Updated[J].Mask)&&(Updated[J].Main==Code||Updated[J].Alt==Code))return false;
            return true;
        };
        if(!Action.Alt.IsEmpty()&&!Free(Action.Alt))Action.Alt.Reset();
        if(!Free(Action.Main))
        {
            for(char Ch='A';Ch<='Z';++Ch)
            {
                const FString Code=FString::Printf(TEXT("Ctrl+Shift+%c"),TCHAR(Ch));
                if(Free(Code)){Action.Main=Code;break;}
            }
        }
    }
    if(!CheckMap(Updated))
    {
        UE_LOG(LogTemp,Display,TEXT("OptionsRead legacy=%d conflict=1"),int(Legacy));
        return false;
    }
    UE_LOG(LogTemp,Display,TEXT("OptionsRead legacy=%d loaded=%d total=%d"),int(Legacy),Seen.Num(),Updated.Num());
    auto& S=U.Opt;
    S.Sensitivity=V[0]/100.f;S.Invert=V[1]!=0;S.Reverse=V[2]!=0;S.Pixels=FIntPoint(V[3],V[4]);S.Window=V[5];S.Quality=V[6];S.Limit=V[7];S.Vsync=V[8]!=0;
    S.Volume=V[9]/100.f;S.Effects=V[10]/100.f;S.Mute=V[11]!=0;S.Scale=V[12]/100.f;S.Alpha=V[13]/100.f;
    S.Reticle=V[14]!=0;S.Fade=V[15]!=0;S.Help=V[16]!=0;S.Goal=V[17]!=0;S.HUD=V[18]!=0;
    S.Fov=V[19];S.Gentle=V[20]!=0;S.SnapHint=V[21]!=0;S.Ambience=V[22]/100.f;
    S.Third=V[23]!=0;S.LeftShoulder=V[24]!=0;S.Distance=V[25]-5;
    U.Keys=MoveTemp(Updated);return true;
}
void FRoomStudio::LoadConfig()
{
    if(!B.Leased())return;
    FScreenResolutionArray ModesFound;
    if(GDynamicRHI && RHIGetAvailableResolutions(ModesFound,true))
        for(const auto& R:ModesFound)if(R.Width>=960 && R.Height>=540 && R.Width<=8192 && R.Height<=8192)
            Resolutions.AddUnique(FIntPoint(R.Width,R.Height));
    Resolutions.AddUnique(FIntPoint(1280,720));
    Resolutions.Sort([](FIntPoint A,FIntPoint C){return A.X==C.X?A.Y<C.Y:A.X<C.X;});
    ConfigFile.Open(B.WorldDirectory,TEXT("Options"),[this](const FString& S){return ReadConfig(S);});
    if(ConfigFile.Source==TEXT("Protected"))Toast(TEXT("设置损坏，已保留原件并启用默认值"));
    if(ConfigFile.Source==TEXT("Backup"))Toast(TEXT("已从备份恢复设置"));
    if(U.Opt.Pixels.X && !Resolutions.Contains(U.Opt.Pixels)){U.Opt.Pixels=FIntPoint(1280,720);U.Opt.Window=0;}
    if(FParse::Param(FCommandLine::Get(),TEXT("NoGentle")))U.Opt.Gentle=false;
    UpdateGame(true);
}
void FRoomStudio::UpdateGame(bool Startup)
{
    auto& S=U.Opt;
    P.Eyes->SetFieldOfView(S.Fov);B.GentleEnabled=S.Gentle;
    if(Startup)RestoreVideo=true;
    if(S.Limit>0)SetInt(TEXT("t.MaxFPS"),S.Limit);
    else if(!Startup && !FParse::Param(FCommandLine::Get(),TEXT("WorldProbe")))SetInt(TEXT("t.MaxFPS"),120);
    SetInt(TEXT("r.VSync"),int(S.Vsync));
    int32 RenderScale=S.Quality==0?70:S.Quality==1?85:(P.bHarbor?120:100);

    SetInt(TEXT("r.ScreenPercentage"),RenderScale);
    SetInt(TEXT("r.TemporalAA.Quality"),S.Quality);
    // 03-ART-12A: read only the applied values, including changes of room.
    const auto CurrentScalar=[](const TCHAR* Name)
    {
        if (const auto* Var=IConsoleManager::Get().FindConsoleVariable(Name))return Var->GetFloat();
        return -1.f;
    };
    UE_LOG(LogTemp,Display,TEXT("ArtPipeline room=%d aa=%d quality=%d render=%d taaUp=%d samples=%d history=%.2f weight=%.5f sharp=%.4f tsr=%.2f csm=%d local=%d filter=%d gi=%d reflect=%d vs=%d frame=%llu"),
        int(P.bHarbor),ReadInt(TEXT("r.AntiAliasingMethod")),ReadInt(TEXT("r.TemporalAA.Quality")),
        ReadInt(TEXT("r.ScreenPercentage")),ReadInt(TEXT("r.TemporalAA.Upsampling")),ReadInt(TEXT("r.TemporalAASamples")),
        CurrentScalar(TEXT("r.TemporalAA.HistoryScreenPercentage")),CurrentScalar(TEXT("r.TemporalAACurrentFrameWeight")),
        CurrentScalar(TEXT("r.Tonemapper.Sharpen")),CurrentScalar(TEXT("r.TSR.History.ScreenPercentage")),
        ReadInt(TEXT("r.Shadow.MaxCSMResolution")),ReadInt(TEXT("r.Shadow.MaxResolution")),ReadInt(TEXT("r.Shadow.FilterMethod")),
        ReadInt(TEXT("r.DynamicGlobalIlluminationMethod")),ReadInt(TEXT("r.ReflectionMethod")),ReadInt(TEXT("r.Shadow.Virtual.Enable")),GFrameCounter);
    // End of 03 render readback.
    UE_LOG(LogTemp,Display,TEXT("RoomOptions startup=%d sense=%.2f invert=%d reverse=%d fov=%.2f gentle=%d help=%d goal=%d hud=%d snap=%d reticle=%d scale=%.2f alpha=%.2f fade=%d audio=%.3f vsync=%d fps=%d render=%d aa=%d width=%d height=%d modes=%d bindings=%d"),
        int(Startup),S.Sensitivity,int(S.Invert),int(S.Reverse),P.Eyes->FieldOfView,int(B.GentleEnabled),int(S.Help),int(S.Goal),int(S.HUD),int(S.SnapHint),int(S.Reticle),S.Scale,S.Alpha,int(S.Fade),
        S.Mute?0.:S.Volume*S.Effects,ReadInt(TEXT("r.VSync")),ReadInt(TEXT("t.MaxFPS")),ReadInt(TEXT("r.ScreenPercentage")),ReadInt(TEXT("r.TemporalAA.Quality")),S.Pixels.X,S.Pixels.Y,Resolutions.Num(),U.Keys.Num());
    for(const auto& A:U.Keys)if(A.Remapped()||A.Favorite)
        UE_LOG(LogTemp,Display,TEXT("RoomBinding id=%s main=%s alt=%s favorite=%d"),*A.Id,*A.Main,A.Alt.IsEmpty()?TEXT("-"):*A.Alt,int(A.Favorite));
}
void FRoomStudio::ViewportReady(FRoomDraw& D)
{
    // BeginPlay can precede UGameEngine creating and sizing its game window.
    // A persisted request made there was overwritten by the startup dimensions.
    if(!InitialDraw)InitialDraw=GFrameCounter+1;
    const FIntPoint SizeNow(FMath::RoundToInt(D.W*D.S),FMath::RoundToInt(D.H*D.S));
    if(SizeNow!=SeenPixels || (LastVideoRequest && GFrameCounter==LastVideoRequest+6))
    {
        SeenPixels=SizeNow;
        UE_LOG(LogTemp,Display,TEXT("RoomViewport frame=%llu actual=%d,%d mode=%d fps=%d vsync=%d quality=%d scale=%.3f"),
            GFrameCounter,SeenPixels.X,SeenPixels.Y,int(GSystemResolution.WindowMode),ReadInt(TEXT("t.MaxFPS")),ReadInt(TEXT("r.VSync")),ReadInt(TEXT("r.ScreenPercentage")),D.S);
    }
    if(!RestoreVideo || GFrameCounter<InitialDraw+3 || !P.GetWorld()->GetGameViewport()->GetWindow())return;
    RestoreVideo=false;
    const auto& S=U.Opt;
    if(S.Pixels.X && (VideoMode(S.Window)!=GSystemResolution.WindowMode ||
        (S.Window!=1 && SizeNow!=S.Pixels)))
    {
        FSystemResolution::RequestResolutionChange(S.Pixels.X,S.Pixels.Y,VideoMode(S.Window));
        UE_LOG(LogTemp,Display,TEXT("RoomDisplay restore=%d,%d mode=%d from=%d,%d frame=%llu"),
            S.Pixels.X,S.Pixels.Y,S.Window,SizeNow.X,SizeNow.Y,GFrameCounter);
    }
    LastVideoRequest=GFrameCounter;
    if(S.Limit>0)SetInt(TEXT("t.MaxFPS"),S.Limit);
    if(S.Vsync)SetInt(TEXT("r.VSync"),1);
}
void FRoomStudio::PreviewSound(bool Test)
{
    if(FParse::Param(FCommandLine::Get(),TEXT("NoSound")))return;
    const auto& S=Test?NextOpt:U.Opt;
    const float Gain=S.Mute?0.f:S.Volume*S.Effects;
    if(Gain<=.0001f){if(Test)UE_LOG(LogTemp,Display,TEXT("RoomAudio gain=0 silent=1"));return;}
    // Preview the first actual Place take, centred, using the current uncommitted settings.
    P.SoundTick(0);
    const bool Played=P.SoundEvent(ERoomCue::Preview,P.GetPawnViewLocation()/6.4,TEXT("Options"));
    if(Test)UE_LOG(LogTemp,Display,TEXT("RoomAudio gain=%.4f playing=%d cue=place_0"),Gain,int(Played));
}
void FRoomStudio::ApplySettings(bool Confirmed)
{
    if(!CheckMap(Remap)){Toast(TEXT("存在按键冲突，设置没有变更"));return;}
    if(!Confirmed && (NextOpt.Pixels!=U.Opt.Pixels||NextOpt.Window!=U.Opt.Window))
    {
        OldPixels=FIntPoint(GSystemResolution.ResX,GSystemResolution.ResY);
        OldMode=int(GSystemResolution.WindowMode);
        if(!NextOpt.Pixels.X)NextOpt.Pixels=FIntPoint(1280,720);
        PendingVideo=true;ConfirmBefore=FPlatformTime::Seconds()+15.;
        FSystemResolution::RequestResolutionChange(NextOpt.Pixels.X,NextOpt.Pixels.Y,VideoMode(NextOpt.Window));
        UE_LOG(LogTemp,Display,TEXT("RoomDisplay request=%d,%d mode=%d was=%d,%d at=%.6f"),NextOpt.Pixels.X,NextOpt.Pixels.Y,NextOpt.Window,OldPixels.X,OldPixels.Y,FPlatformTime::Seconds());
        Modal(TEXT("保留新的显示设置？"),4);return;
    }
    PendingVideo=false;
    if(NextOpt.Third!=U.Opt.Third||NextOpt.Distance!=U.Opt.Distance)P.ExplorerView.Reset();
    U.Keys=Remap;U.Opt=NextOpt;
    UpdateGame(false);
    P.SoundTick(0);
    Modified=false;
    if(WriteConfig())Toast(TEXT("已应用并保存"));
    else Toast(TEXT("设置未保存，按 F5 重试"));
}
void FRoomStudio::RollbackVideo()
{
    if(!PendingVideo)return;
    PendingVideo=false;Answer=0;
    FSystemResolution::RequestResolutionChange(OldPixels.X,OldPixels.Y,EWindowMode::Type(OldMode));
    NextOpt.Pixels=U.Opt.Pixels;NextOpt.Window=U.Opt.Window;
    UE_LOG(LogTemp,Display,TEXT("RoomDisplay reverted=%d,%d at=%.6f"),OldPixels.X,OldPixels.Y,FPlatformTime::Seconds());
    Toast(TEXT("已恢复上一种显示方式"));
}
void FRoomStudio::ValidateDisplay()
{
    if(PendingVideo && FPlatformTime::Seconds()>=ConfirmBefore)RollbackVideo();
    if(PendingVideo)Prompt=FString::Printf(TEXT("保留新的显示设置？  %d 秒后恢复"),FMath::CeilToInt32(ConfirmBefore-FPlatformTime::Seconds()));
}
void FRoomStudio::OptionButton(const FString& Id)
{
    if(Id.StartsWith(TEXT("tab"))){Tab=FCString::Atoi(*Id.Mid(3));P.SoundTick(0);return;}
    if(Id==TEXT("apply")){ApplySettings();return;}
    if(Id==TEXT("reset")){ResetTab();return;}
    if(Id==TEXT("try")){Testing=true;LastTest.Reset();return;}
    if(Id==TEXT("filter")){StartText(Id);return;}
    if(Id==TEXT("clear")){Filter.Reset();KeyTop=0;return;}
    if(Id==TEXT("changes")){ShowChanged=!ShowChanged;KeyTop=0;return;}
    if(Id==TEXT("prev")||Id==TEXT("next")){KeyTop+=Id==TEXT("prev")?-7:7;return;}
    if(Id.StartsWith(TEXT("primary"))||Id.StartsWith(TEXT("spare")))
    {
        BackupKey=Id.StartsWith(TEXT("spare"));Record=FCString::Atoi(*Id.Mid(BackupKey?5:7));
        ConflictIndex=-1;Regions.Reset();return;
    }
    if(Id.StartsWith(TEXT("star"))){int I=FCString::Atoi(*Id.Mid(4));Remap[I].Favorite=!Remap[I].Favorite;Modified=true;return;}
    if(Id.StartsWith(TEXT("erasekey"))){Remap[FCString::Atoi(*Id.Mid(8))].Alt.Reset();Modified=true;return;}
    if(Id.StartsWith(TEXT("default"))){RestoreKey(FCString::Atoi(*Id.Mid(7)));return;}
    if(Id==TEXT("sound")){PreviewSound(true);return;}
    if(Id==TEXT("showhud")){NextOpt.HUD=true;Modified=true;return;}
    if(Id==TEXT("weather"))
    {
        if(Modified){Toast(TEXT("先应用或取消上面的设置再看环境"));return;}
        U.Open(Page::Light);PreviewWeather(P.bHarbor?int(B.StudyNight):B.DormLight);return;
    }
    if(!Id.StartsWith(TEXT("opt")))return;
    int I=FCString::Atoi(*Id.Mid(3));
    int Sign=I%2?1:-1;I/=2;
    auto& S=NextOpt;Modified=true;
    auto Adjust=[&](float& V,float Step,float Low,float High){V=FMath::Clamp(V+Sign*Step,Low,High);};
    if(Tab==0)
    {
        if(!I)Adjust(S.Sensitivity,.1f,.2f,3.f);
        if(I==1)S.Invert=!S.Invert;
        if(I==2)S.Reverse=!S.Reverse;
    }
    if(Tab==1)
    {
        if(!I)S.Window=(S.Window+Sign+3)%3;
        if(I==1)
        {
            const int N=Resolutions.Num();
            int Index=Resolutions.IndexOfByKey(S.Pixels.X?S.Pixels:FIntPoint(GSystemResolution.ResX,GSystemResolution.ResY));
            S.Pixels=Resolutions[(FMath::Max(0,Index)+Sign+N)%N];
        }
        if(I==2)S.Quality=(S.Quality+Sign+3)%3;
        if(I==3)
        {
            const TArray<int> Caps={15,30,45,60,90,120,144,240};
            int Index=Caps.IndexOfByKey(S.Limit?S.Limit:ReadInt(TEXT("t.MaxFPS")));
            S.Limit=Caps[(FMath::Max(Index,0)+Sign+Caps.Num())%Caps.Num()];
        }
        if(I==4)S.Vsync=!S.Vsync;
    }
    if(Tab==2)
    {
        if(!I)Adjust(S.Volume,.1f,0,1);
        if(I==1)S.Mute=!S.Mute;
        if(I==2)Adjust(S.Effects,.1f,0,1);
        if(I==3)Adjust(S.Ambience,.1f,0,1);
        P.SoundTick(0);
    }
    if(Tab==3)
    {
        if(!I)Adjust(S.Scale,.05f,.80f,1.10f);
        if(I==1)Adjust(S.Alpha,.05f,.40f,1.f);
        if(I==2)S.Reticle=!S.Reticle;
        if(I==3)S.Fade=!S.Fade;
        if(I==4)S.Help=!S.Help;
        if(I==5)S.Goal=!S.Goal;
        if(I==6)S.HUD=!S.HUD;
    }
    if(Tab==4)
    {
        if(!I)Adjust(S.Fov,5,65,105);
        if(I==1)S.Gentle=!S.Gentle;
        if(I==2)S.SnapHint=!S.SnapHint;
        if(I==3)S.Third=!S.Third;
        if(I==4)S.Distance=FMath::Clamp(S.Distance+Sign,-5,6);
        if(I==5)S.LeftShoulder=!S.LeftShoulder;
    }
}
void FRoomStudio::Controls(FRoomDraw& D)
{
    Shell(D,TEXT("个人设置"),Modified?TEXT("有未应用的修改    ·    返回会取消这些修改"):TEXT("本机设置    ·    所有世界和房间共用"));
    for(int I=0;I<5;I++)Button(D,TEXT("tab")+FString::FromInt(I),Tabs[I],104,157+I*53,161,43,I==Tab?2:0);
    if(Tab==0)
    {
        KeyRows(D);
        D.Left(TEXT("鼠标灵敏度"),105,437,15,Mist);
        Button(D,TEXT("opt0"),TEXT("−"),104,458,38,33);
        D.Text(Percent(NextOpt.Sensitivity),185,474,16,Gold,76);
        Button(D,TEXT("opt1"),TEXT("+"),227,458,38,33);
        Button(D,TEXT("opt3"),NextOpt.Invert?TEXT("纵向 · 反转"):TEXT("纵向 · 常规"),104,497,161,32);
        Button(D,TEXT("opt5"),NextOpt.Reverse?TEXT("滚轮 · 反转"):TEXT("滚轮 · 常规"),104,535,161,32);
    }
    else
    {
        const auto& S=NextOpt;
        auto Row=[&](int I,const FString& Name,const FString& Value,const FString& Note,bool On=true)
        {
            int Y=166+54*I;
            D.Left(Name,326,Y+18,18,Cream,181);
            D.Left(Note,526,Y+18,14,Mist,283);
            Button(D,TEXT("opt")+FString::FromInt(I*2),TEXT("−"),833,Y,42,36,On?0:-1);
            D.Text(Value,980,Y+18,17,On?Gold:Dim,183);
            Button(D,TEXT("opt")+FString::FromInt(I*2+1),TEXT("+"),1085,Y,42,36,On?0:-1);
            D.Rect(326,Y+44,801,1,RGB(0x25423d));
        };
        if(Tab==1)
        {
            Row(0,TEXT("显示方式"),Modes[S.Window],TEXT("改变后有 15 秒确认时间"));
            Row(1,TEXT("分辨率"),S.Window==1?TEXT("跟随桌面"):FString::Printf(TEXT("%d × %d"),S.Pixels.X?S.Pixels.X:GSystemResolution.ResX,S.Pixels.Y?S.Pixels.Y:GSystemResolution.ResY),TEXT("列出当前设备支持的尺寸"),S.Window!=1);
            Row(2,TEXT("画质"),QualityNames[S.Quality],TEXT("渲染比例与抗锯齿质量"));
            Row(3,TEXT("帧率上限"),FString::Printf(TEXT("%d FPS"),S.Limit?S.Limit:ReadInt(TEXT("t.MaxFPS"))),TEXT("上限受机器负载影响"));
            Row(4,TEXT("垂直同步"),Toggle(S.Vsync),TEXT("与显示器同步"));
            D.Left(FString::Printf(TEXT("当前客户区    %.0f × %.0f"),PixelW,PixelH),326,481,17,Mist);
            if(U.InWorld) Button(D,TEXT("weather"),TEXT("房间环境 · 现场查看"),848,460,266,44,2);
        }
        if(Tab==2)
        {
            Row(0,TEXT("总音量"),Percent(S.Volume),TEXT("仅影响本游戏"));
            Row(1,TEXT("静音"),Toggle(S.Mute),TEXT("保留原来的音量"));
            Row(2,TEXT("动作音量"),Percent(S.Effects),TEXT("脚步、实体键与木作"));
            Row(3,TEXT("环境音量"),Percent(S.Ambience),TEXT("当前房间的空间声"));
            Button(D,TEXT("sound"),TEXT("试听放置声"),326,399,170,43,2);
            D.Left(TEXT("试听近处放下木件的声音。应用后，两间屋子共用这组音量。"),326,485,16,Mist);
        }
        if(Tab==3)
        {
            Row(0,TEXT("界面缩放"),Percent(S.Scale),TEXT("按当前窗口居中缩放"));
            Row(1,TEXT("底色不透明度"),Percent(S.Alpha),TEXT("控制两间房的提示背景"));
            Row(2,TEXT("准星"),Toggle(S.Reticle),TEXT("标出角色眼前的实际瞄准点"));
            Row(3,TEXT("空手淡出"),Toggle(S.Fade),TEXT("空手闲置 4 秒后收淡快捷栏"));
            Row(4,TEXT("情境帮助"),Toggle(S.Help),TEXT("显示入门操作"));
            Row(5,TEXT("目标提示"),Toggle(S.Goal),TEXT("显示目标及当前输入"));
            Row(6,TEXT("显示界面"),Toggle(S.HUD),TEXT("安全提示始终保留 · ")+U.Hint(TEXT("Hide"))+TEXT(" 切换"));
        }
        if(Tab==4)
        {
            Row(0,TEXT("水平视野"),FString::Printf(TEXT("%.0f°"),S.Fov),TEXT("不改变触及距离"));
            Row(1,TEXT("轻放辅助"),Toggle(S.Gentle),TEXT("稳定靠近支撑面时微调手持姿态"));
            Row(2,TEXT("吸附提示"),Toggle(S.SnapHint),TEXT("显示居中状态，不改变碰撞"));
            Row(3,TEXT("观察视角"),S.Third?TEXT("第三人称"):TEXT("第一人称"),U.Hint(TEXT("Perspective"))+TEXT(" 随时切换，操作距离不变"));
            Row(4,TEXT("跟随镜距"),S.Distance==0?TEXT("标准"):FString::Printf(TEXT("× %.2f"),FMath::Pow(1.19,double(S.Distance))),
                U.Hint(TEXT("Closer"))+TEXT(" 拉近，")+U.Hint(TEXT("Farther"))+TEXT(" 拉远"),S.Third);
            Row(5,TEXT("镜头位置"),S.LeftShoulder?TEXT("左肩"):TEXT("右肩"),U.Hint(TEXT("Shoulder"))+TEXT(" 从另一侧观察落点"),S.Third);
            D.Left(U.Hint(TEXT("Observe"))+TEXT("  锁定镜距后缩小，可以看见自己变小。再按一次恢复跟随。"),326,525,16,Mist,796);
        }
    }
    Button(D,TEXT("reset"),TEXT("恢复本页默认"),105,587,164,43);
    Button(D,TEXT("back"),TEXT("取消"),878,587,125,43);
    Button(D,TEXT("apply"),TEXT("应用"),1017,587,145,43,1);
    if(Record>=0||Testing)
    {
        Regions.Reset();
        D.Rect(-D.Pad.X,-D.Pad.Y,D.W,D.H,RGB(0x071516,.74));
        D.Frame(310,218,660,284,16,Base,Hair);
        FString TitleLine=Testing?TEXT("试按键位"):Remap[Record].Label+(BackupKey?TEXT("   /   备用键"):TEXT("   /   主键"));
        D.Text(TitleLine,640,266,23,Gold);
        if(ConflictIndex>=0)
        {
            D.Text(U.Pretty(Suggest)+TEXT(" 已用于「")+Remap[ConflictIndex].Label+TEXT("」"),640,330,21,Cream,590);
            D.Text(CanTrade?TEXT("两项可以互换，应用后生效。"):TEXT("互换后仍有冲突，请选择其他键。"),640,375,16,Mist);
            Button(D,TEXT("again"),TEXT("重新选键"),559,424,162,44);
            if(CanTrade)Button(D,TEXT("trade"),TEXT("互换"),735,424,161,44,1);
        }
        else
        {
            D.Text(Testing&&LastTest.Len()?LastTest:TEXT("请按键盘、鼠标键或滚轮"),640,332,20,Cream,595);
            D.Text(Testing?TEXT("只试按，不执行动作"):Remap[Record].Continuous?TEXT("持续动作只能用可按住的单键"):TEXT("支持 Ctrl、Shift、Alt 与普通键组合"),640,376,16,Mist);
        }
        Button(D,TEXT("stop"),Testing?TEXT("结束试按"):TEXT("取消  Esc"),384,424,161,44);
    }
}

void AStudyCharacter::SetEnvironment(int Preset)
{
    if(bHarbor)
    {
        Night=Preset==1;
        HarborLight(TEXT("Environment"));
    }
    else MonitorLight(FMath::Clamp(Preset,0,5));
    SoundTick(0);
}
void FRoomStudio::PreviewWeather(int Choice)
{
    P.PreviewLight=FMath::Clamp(Choice,0,P.bHarbor?1:5);
    P.SetEnvironment(P.PreviewLight);
    UE_LOG(LogTemp,Display,TEXT("Weather action=preview index=%d room=%d frame=%llu"),P.PreviewLight,int(P.bHarbor),GFrameCounter);
}
void FRoomStudio::ConfirmWeather()
{
    if(B.bDirty||B.bReadOnly||HasUnsaved()){Toast(TEXT("请先处理未保存的进度"));return;}
    const int Value=P.PreviewLight;
    if(Value<0)return;
    const bool Changed=Value!=(P.bHarbor?int(B.StudyNight):B.DormLight);
    if(P.bHarbor)B.StudyNight=Value==1;
    else B.DormLight=Value;
    P.PreviewLight=-1;
    if(Changed)B.SaveNow(P);
    UE_LOG(LogTemp,Display,TEXT("Weather action=apply index=%d room=%d seq=%lld dirty=%d frame=%llu"),Value,int(P.bHarbor),B.Sequence,int(B.bDirty),GFrameCounter);
    U.Open(Page::Options);
    Toast(B.bDirty?TEXT("环境尚未保存，请按 F5"):TEXT("本房间环境已应用"));
}
void FRoomStudio::LightPage(FRoomDraw& D)
{
    const TCHAR* House[]={TEXT("顶灯"),TEXT("清晨"),TEXT("午后"),TEXT("黄昏"),TEXT("阴雨"),TEXT("深夜")};
    const TCHAR* Study[]={TEXT("夕照"),TEXT("日落后")};
    const int N=P.bHarbor?2:6;
    const float W=136*N+374,X=640-W*.5f;
    D.Frame(X,583,W,94,17,Dark,Hair);
    D.Left(P.bHarbor?TEXT("三月的书房   /   暂停预览"):TEXT("寝室   /   暂停预览"),X+22,605,15,Mist);
    for(int I=0;I<N;++I)
        Button(D,TEXT("sky")+FString::FromInt(I),P.bHarbor?Study[I]:House[I],X+20+I*136,624,123,38,P.PreviewLight==I?2:0);
    Button(D,TEXT("back"),TEXT("取消   Esc"),X+W-342,624,133,38);
    Button(D,TEXT("keep"),TEXT("保留这个环境"),X+W-193,624,170,38,1);
}

