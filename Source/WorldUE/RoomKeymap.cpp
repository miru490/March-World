#include "RoomStudio.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"

using namespace Room;
namespace
{
    bool Allowed(const Binding& A,const FString& Code)
    {
        FString K=Code;
        bool Mod=false;
        for(const auto* Token:{TEXT("Ctrl+"),TEXT("Shift+"),TEXT("Alt+")})if(K.RemoveFromStart(Token))Mod=true;
        FKey Key{FName(*K)};
        if(!Key.IsValid()||Key.IsAnalog()||Key.IsGamepadKey()||Key.IsModifierKey()||Key.ToString()!=K)return false;
        if(Key==EKeys::Escape||Key==EKeys::F5||Key==EKeys::F9||Key==EKeys::F10||Key==EKeys::Tilde||
            (Code.Contains(TEXT("Alt+")) && (Key==EKeys::F4 || Key==EKeys::Tab || Key==EKeys::Enter)))return false;
        if(A.Continuous&&(Mod||Key==EKeys::MouseScrollUp||Key==EKeys::MouseScrollDown))return false;
        if(A.Id==TEXT("Jump")&&(Key==EKeys::MouseScrollUp||Key==EKeys::MouseScrollDown))return false;
        if(A.Mask==Room::Number)
        {
            if(Key==EKeys::Tab||Key==EKeys::BackSpace||Key==EKeys::Delete||Key==EKeys::F4||
               Key==EKeys::RightMouseButton||Key==EKeys::Hyphen||Key==EKeys::Equals||
               Key==EKeys::Add||Key==EKeys::Subtract||Key==EKeys::Z||Key==EKeys::Y||
               FRoomUI::Pretty(K).IsNumeric()||K.StartsWith(TEXT("NumPad")))return false;
        }
        return true;
    }
    bool Conflict(const Binding& A,const Binding& B)
    {
        return (A.Mask&B.Mask) && (A.Main==B.Main||A.Main==B.Alt||(!A.Alt.IsEmpty()&&(A.Alt==B.Main||A.Alt==B.Alt)));
    }
    FString Both(const Binding& K)
    {
        return FRoomUI::Pretty(K.Main)+(K.Alt.IsEmpty()?FString():TEXT(" / ")+FRoomUI::Pretty(K.Alt));
    }
}
FString FRoomUI::Chord(FKey K) const
{
    FString S;
    if(Physical.Contains(EKeys::LeftControl)||Physical.Contains(EKeys::RightControl))S+=TEXT("Ctrl+");
    if(Physical.Contains(EKeys::LeftShift)||Physical.Contains(EKeys::RightShift))S+=TEXT("Shift+");
    if(Physical.Contains(EKeys::LeftAlt)||Physical.Contains(EKeys::RightAlt))S+=TEXT("Alt+");
    return S+K.ToString();
}
FString FRoomUI::GuideText(FString Text) const
{
    if(Text.IsEmpty())return Text;
    Text.ReplaceInline(TEXT("右键"),*Hint(TEXT("Cancel")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("左键"),*Hint(B.IsHolding()?TEXT("Drop"):B.IsLoose()?TEXT("Grip"):B.bMeasuring?TEXT("Point"):B.bMoving?TEXT("MoveYes"):B.bSelecting?TEXT("PickPart"):TEXT("Place")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("按 U "),*(TEXT("按 ")+Hint(TEXT("Split"))+TEXT(" ")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("按 X "),*(TEXT("按 ")+Hint(TEXT("Group"))+TEXT(" ")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("按 F "),*(TEXT("按 ")+Hint(TEXT("Scope"))+TEXT(" ")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("按 C "),*(TEXT("按 ")+Hint(TEXT("Select"))+TEXT(" ")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("按 V "),*(TEXT("按 ")+Hint(TEXT("Down"))+TEXT(" ")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("G 关闭"),*(Hint(TEXT("Snap"))+TEXT(" 关闭")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("Enter"),*Hint(B.IsLoose()?TEXT("Pin"):TEXT("Release")),ESearchCase::CaseSensitive);
    Text.ReplaceInline(TEXT("I / O 与翻页键"),*(Hint(TEXT("YawL"))+TEXT(" / ")+Hint(TEXT("YawR"))+TEXT(" 与 ")+Hint(TEXT("PitchU"))+TEXT(" / ")+Hint(TEXT("PitchD"))),ESearchCase::CaseSensitive);
    return Text;
}
void FRoomUI::Digits(FKey K,bool Ctrl)
{
    Edits S;S.At=B.NumberAxis;
    for(int I=0;I<3;I++){S.Values[I]=B.NumberText[I];S.Changed[I]=B.NumberChanged[I];}
    if(Ctrl)
    {
        if(K!=EKeys::Z&&K!=EKeys::Y)return;
        auto& From=K==EKeys::Z?Older:Newer;auto& To=K==EKeys::Z?Newer:Older;
        if(!From.Num())return;
        To.Add(S);auto Old=From.Pop();B.NumberAxis=Old.At;
        for(int I=0;I<3;I++){B.NumberText[I]=Old.Values[I];B.NumberChanged[I]=Old.Changed[I];}
        B.NumberError.Reset();return;
    }
    if(K!=EKeys::Tab && !K.IsMouseButton())
    {
        Older.Add(S);Newer.Reset();if(Older.Num()>64)Older.RemoveAt(0);
    }
    B.NumberKey(P,K);
}
bool FRoomStudio::BindPress(const FString& Id,FKey Key) const
{
    const FString Code=U.Chord(Key);
    for(const auto& A:U.Keys)if(A.Id==Id)return A.Main==Code||A.Alt==Code;
    return false;
}
bool FRoomStudio::CheckMap(const TArray<Binding>& R) const
{
    if(R.Num()!=U.Keys.Num())return false;
    for(int i=0;i<R.Num();i++)
    {
        if(R[i].Id!=U.Keys[i].Id||R[i].Main.IsEmpty()||R[i].Main==R[i].Alt||!Allowed(R[i],R[i].Main)||
           (R[i].Alt.Len()&&!Allowed(R[i],R[i].Alt)))return false;
        for(int j=0;j<i;j++)if(Conflict(R[i],R[j]))return false;
    }
    return true;
}
TArray<int> FRoomStudio::Matches() const
{
    TArray<int> Fav,Other;
    for(int I=0;I<Remap.Num();I++)
    {
        const auto& A=Remap[I];
        if(ShowChanged&&!A.Remapped())continue;
        if(Filter.Len() && !(A.Label+TEXT(" ")+Both(A)+TEXT(" ")+A.Section+TEXT(" ")+A.Main+TEXT(" ")+A.Alt+TEXT(" ")+A.Default).Contains(Filter))continue;
        (A.Favorite?Fav:Other).Add(I);
    }
    Fav.Append(Other);return Fav;
}
void FRoomStudio::SetHelp(Page Return)
{
    HelpFrom=Return;HelpTop=0;U.Open(Page::Help);
}
void FRoomStudio::Settings(Page Return,int Section)
{
    OptionsFrom=Return;Tab=Section;
    Record=ConflictIndex=-1;
    Filter.Reset();Testing=ShowChanged=Modified=false;KeyTop=0;
    Remap=U.Keys;NextOpt=U.Opt;
    U.Open(Page::Options);
}
void FRoomStudio::ResetTab()
{
    Options Clean;
    if(Tab==0)
    {
        for(auto& A:Remap){A.Main=A.Default;A.Alt=A.DefaultAlt;A.Favorite=false;}
        NextOpt.Invert=NextOpt.Reverse=false;NextOpt.Sensitivity=1;Filter.Reset();KeyTop=0;ShowChanged=false;
    }
    else if(Tab==1)
    {
        NextOpt.Window=0;NextOpt.Pixels=FIntPoint(1280,720);NextOpt.Quality=Clean.Quality;NextOpt.Vsync=false;NextOpt.Limit=60;
    }
    else if(Tab==2){NextOpt.Volume=Clean.Volume;NextOpt.Effects=Clean.Effects;NextOpt.Ambience=Clean.Ambience;NextOpt.Mute=false;}
    else if(Tab==3)
    {
        NextOpt.Scale=1;NextOpt.Alpha=Clean.Alpha;
        NextOpt.Help=NextOpt.Fade=NextOpt.Goal=NextOpt.Reticle=NextOpt.HUD=true;
    }
    else
    {
        NextOpt.Fov=86;NextOpt.Gentle=NextOpt.SnapHint=true;
        NextOpt.Third=Clean.Third;NextOpt.Distance=Clean.Distance;NextOpt.LeftShoulder=Clean.LeftShoulder;
    }
    Modified=true;
    if(Tab==2)P.SoundTick(0);
}
void FRoomStudio::RestoreKey(int Index)
{
    if(!Remap.IsValidIndex(Index))return;
    auto Copy=Remap;
    Copy[Index].Main=Copy[Index].Default;Copy[Index].Alt=Copy[Index].DefaultAlt;
    if(CheckMap(Copy)){Remap=MoveTemp(Copy);Modified=true;}
    else Toast(TEXT("默认键已被占用，请先调整冲突项或恢复整页"));
}
bool FRoomStudio::Capture(FKey K)
{
    if(U.Page!=Page::Options||(!Testing&&Record<0))return false;
    Point();
    if(K.IsModifierKey())return true;
    if(K==EKeys::Escape || (K==EKeys::LeftMouseButton && Hit()==TEXT("stop")))
    {Record=ConflictIndex=-1;Testing=false;ClearDrag();return true;}
    FString Code=U.Chord(K);
    if(Testing)
    {
        LastTest=U.Pretty(Code)+TEXT("   →   ");
        for(const auto& D:Remap)if(D.Main==Code||D.Alt==Code)LastTest+=D.Label+TEXT("    ");
        if(LastTest.EndsWith(TEXT("→   ")))LastTest+=TEXT("未绑定");
        return true;
    }
    if(ConflictIndex>=0)
    {
        if(K==EKeys::LeftMouseButton)
        {
            FString Id=Hit();
            if(Id==TEXT("again")){ConflictIndex=-1;return true;}
            if(Id==TEXT("trade")&&CanTrade && CheckMap(SwapTrial))
            {
                Remap=SwapTrial;Modified=true;
                Record=ConflictIndex=-1;
                Toast(TEXT("已互换，应用后生效"));
            }
        }
        return true;
    }
    const auto& Target=Remap[Record];
    if(!Allowed(Target,Code)){Toast(Target.Continuous?TEXT("请选择能持续按住的普通单键"):TEXT("保留键或该动作不支持，请换一个键"));return true;}
    if((BackupKey?Target.Main:Target.Alt)==Code){Toast(TEXT("主键与备用键不能相同"));return true;}
    auto Trial=Remap;
    FString& Rebind=BackupKey?Trial[Record].Alt:Trial[Record].Main;
    const FString Last=Rebind;
    Rebind=Code;
    for(int I=0;I<Trial.Num();I++)if(Record!=I && Conflict(Trial[Record],Trial[I]))
    {
        Suggest=Code;ConflictIndex=I;
        if(Trial[I].Main==Code)Trial[I].Main=Last;else Trial[I].Alt=Last;
        CanTrade=CheckMap(Trial);SwapTrial=MoveTemp(Trial);
        UE_LOG(LogTemp,Display,TEXT("BindingConflict action=%s key=%s other=%s swap=%d"),*Target.Id,*Code,*Remap[I].Id,int(CanTrade));
        return true;
    }
    if(!CheckMap(Trial)){Toast(TEXT("检查到冲突，未更改"));return true;}
    UE_LOG(LogTemp,Display,TEXT("BindingEdit action=%s key=%s backup=%d"),*Target.Id,*Code,int(BackupKey));
    Remap=MoveTemp(Trial);Record=-1;Modified=true;
    return true;
}
void FRoomStudio::KeyRows(FRoomDraw& D)
{
    auto Results=Matches();
    constexpr int Lines=7;
    KeyTop=FMath::Clamp(KeyTop,0,FMath::Max(0,Results.Num()-Lines));
    Button(D,TEXT("filter"),Filter.IsEmpty()?TEXT("搜索动作或键名…"):Filter,295,156,240,39);
    Button(D,TEXT("clear"),TEXT("×"),542,156,36,39);
    Button(D,TEXT("changes"),TEXT("只看改动"),594,156,123,39,ShowChanged?2:0);
    Button(D,TEXT("try"),TEXT("试按"),726,156,97,39);
    Button(D,TEXT("prev"),TEXT("‹"),946,156,42,39,KeyTop?0:-1);
    D.Text(FString::Printf(TEXT("%d / %d"),KeyTop+int(Results.Num()>0),Results.Num()),1041,174,15,Mist);
    Button(D,TEXT("next"),TEXT("›"),1092,156,42,39,KeyTop+Lines<Results.Num()?0:-1);
    for(int J=0;J<Lines && KeyTop+J<Results.Num();J++)
    {
        int I=Results[KeyTop+J];
        auto& A=Remap[I];
        int Y=211+J*45;
        const bool ModifiedKey=A.Remapped();
        FString S=FString::FromInt(I);
        Button(D,TEXT("star")+S,A.Favorite?TEXT("★"):TEXT("☆"),295,Y,38,36,A.Favorite?2:0);
        D.Left(A.Label,348,Y+18,16,ModifiedKey?Gold:Cream,157);
        D.Left(A.Section,510,Y+18,14,Dim,122);
        Button(D,TEXT("primary")+S,U.Pretty(A.Main),645,Y,156,36,ModifiedKey?2:0);
        Button(D,TEXT("spare")+S,A.Alt.Len()?U.Pretty(A.Alt):TEXT("＋ 备用"),810,Y,154,36);
        Button(D,TEXT("erasekey")+S,TEXT("×"),970,Y,36,36,A.Alt.IsEmpty()?-1:0);
        Button(D,TEXT("default")+S,TEXT("恢复"),1016,Y,118,36,ModifiedKey?0:-1);
    }
    if(!Results.Num())D.Text(TEXT("没有匹配项"),720,354,19,Mist);
    D.Left(TEXT("点击星标置顶    ·    Esc 返回    F5 重试    F10 退出确认"),295,548,14,Mist,844);
}
void FRoomStudio::HelpPage(FRoomDraw& D)
{
    Shell(D,TEXT("操作一览"),P.bHarbor?TEXT("在裸木面与地板上搭建，走近西墙的画可回寝室。"):TEXT("寝室 · 电脑按键控制动作。实体键需要踩下，或让木件落到键面。"));
    int Total=(U.Keys.Num()+17)/18;
    HelpTop=FMath::Clamp(HelpTop,0,Total-1);
    for(int i=0;i<18 && HelpTop*18+i<U.Keys.Num();i++)
    {
        int X=105+550*(i/9),Y=180+i%9*42;
        const auto& A=U.Keys[HelpTop*18+i];
        D.Left(A.Label,X,Y,16,Cream,192);
        D.Left(A.Section,X+188,Y,14,Mist,116);
        D.Right(Both(A),X+495,Y,16,Gold,185);
        D.Rect(X,Y+20,500,1,RGB(0x244540));
    }
    D.Left(TEXT("Esc 逐层返回    ·    存储失败按 F5    ·    落空可还原，木料不重复计算"),105,600,15,Mist,679);
    Button(D,TEXT("prev"),TEXT("上一页"),864,579,106,40,HelpTop>0?0:-1);
    D.Text(FString::Printf(TEXT("%d / %d"),HelpTop+1,Total),1020,598,17,Cream);
    Button(D,TEXT("next"),TEXT("下一页"),1073,579,106,40,HelpTop+1<Total?0:-1);
}
