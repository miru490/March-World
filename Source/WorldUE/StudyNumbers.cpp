#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "InputKeyEventArgs.h"
#include "StudyUnits.h"
#include "Misc/CommandLine.h"
#include "Misc/ScopeExit.h"

#include "RoomUI.h"

bool AStudyController::InputKey(const FInputKeyEventArgs& P)
{
    auto* User=Cast<AStudyCharacter>(GetPawn());
    if(!User || !User->UI)return Super::InputKey(P);
    if(User->bTrace && P.Event!=IE_Axis)
        UE_LOG(LogTemp,Display,TEXT("OrderTrace phase=Raw frame=%llu key=%s event=%d"),GFrameCounter,*P.Key.ToString(),int(P.Event));
    FInputKeyEventArgs Logical=P;
    if(User->UI->Input(P,Logical.Key))return true;
    return Super::InputKey(Logical);
}

void FStudyBuilder::CloseNumber(const TCHAR* Why)
{
    if(!bNumber)return;
    bNumber=false;
    UE_LOG(LogTemp,Display,TEXT("NumberEvent action=Close result=%s move=%d axis=%d seq=%lld"),Why,int(bMoving),NumberAxis+1,Sequence);
}

void FStudyBuilder::NumberKey(AStudyCharacter& Player,FKey Key)
{
    auto Log=[&](const TCHAR* Result){
        UE_LOG(LogTemp,Display,TEXT("NumberEvent action=%s result=%s move=%d axis=%d preview=%d,%d,%d value=%s/%s/%s shift=%lld,%lld,%lld seq=%lld stock=%lld"),
            *Key.ToString(),Result,int(bMoving),NumberAxis+1,SizeMM.X,SizeMM.Y,SizeMM.Z,*NumberText[0],*NumberText[1],*NumberText[2],
            Shift[0],Shift[1],Shift[2],Sequence,BalanceMM3);};
    if(!bNumber)
    {
        if(!bActive || bDirty || IsLoose() || bMeasuring || bReadOnly || PlanSlot || Prompt!=EPrompt::Idle || (bSelecting&&!bMoving))
        { Message(TEXT("请在建造或 M 变换中输入参数")); Log(TEXT("Busy"));return; }
        bNumber=true;
        NumberAxis=bMoving?MoveAxis:Axis;
        NumberError.Reset();
        for(int i=0;i<3;++i)
        {
            NumberStart[i]=bMoving?FString::SanitizeFloat(Shift[i]/1.e6,0):FString::FromInt(SizeMM[i]);
            NumberText[i]=NumberStart[i];
            NumberChanged[i]=false;
        }
        Log(TEXT("Open"));return;
    }
    if(Key==EKeys::RightMouseButton||Key==EKeys::Escape||Key==EKeys::F4)
    { CloseNumber(TEXT("Cancel"));return; }
    if(Key.IsMouseButton() || Key==EKeys::MouseScrollUp || Key==EKeys::MouseScrollDown)return;
    auto Fail=[&](const TCHAR* Code,const TCHAR* Hint){NumberError=Hint;Log(Code);};
    if(Key==EKeys::Enter)
    {
        FIntVector Proposed=SizeMM;
        int64 Delta[3]{};
        bool Changed=false;
        for(int i=0;i<3;++i)
        {
            if(!NumberChanged[i])continue;
            Changed=true;
            const auto& T=NumberText[i];
            NumberAxis=i;
            const int Begin=bMoving && (T.StartsWith(TEXT("-")) || T.StartsWith(TEXT("+")))?1:0;
            if(T.Len()<=Begin)return Fail(TEXT("Empty"),TEXT("请填写整数，可按 Esc 取消"));
            int64 Value=0;
            for(int j=Begin;j<T.Len();++j)
            {
                if(T[j]<'0'||T[j]>'9')return Fail(TEXT("Syntax"),TEXT("仅接受整数，请退格修改"));
                Value=Value*10+T[j]-'0';
                if(Value>(bMoving?20000:2000))return Fail(TEXT("Range"),bMoving?TEXT("位移限 ±20000 mm"):TEXT("尺寸限 1–2000 mm"));
            }
            if(bMoving)Delta[i]=T.StartsWith(TEXT("-"))?-Value:Value;
            else if(Value<1)return Fail(TEXT("Range"),TEXT("尺寸至少 1 mm"));
            else Proposed[i]=int32(Value);
        }
        if(!Changed){CloseNumber(TEXT("Unchanged"));return;}
        if(bMoving)
        {
            for(int A=0;A<3;A++)if(NumberChanged[A])
            {
                if(A<2){ Align[A]=Reference[A]=0; Guides[A].Init(); }
                Manual[A]=Delta[A]*StudyUnits::NanometresPerMM;
            }
            MoveAxis=NumberAxis;
            RefreshMove(Player,true);
        }
        else {SizeMM=Proposed;Axis=NumberAxis;Update(Player,0);}
        Log(TEXT("Preview"));
        CloseNumber(TEXT("Applied"));
        Message(TEXT("已更新预览   左键才会提交"));
        return;
    }
    if(Key==EKeys::Tab){NumberAxis=(NumberAxis+1)%3;NumberError.Reset();return;}
    if(Key.IsModifierKey())return;
    if(!NumberChanged[NumberAxis]){NumberChanged[NumberAxis]=true;NumberText[NumberAxis].Reset();}
    auto& Text=NumberText[NumberAxis];
    NumberError.Reset();
    if(Key==EKeys::BackSpace || Key==EKeys::Delete)
    {
        if(Key==EKeys::Delete)Text.Reset(); else if(Text.Len())Text.LeftChopInline(1);
        return;
    }
    if(Text.Len()>=16){Text=TEXT("?");return Fail(TEXT("Overflow"),TEXT("输入过长，请用 Delete 清空重填"));}
    const FKey Digits[]={EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight,EKeys::Nine};
    const FKey Pad[]={EKeys::NumPadZero,EKeys::NumPadOne,EKeys::NumPadTwo,EKeys::NumPadThree,EKeys::NumPadFour,EKeys::NumPadFive,EKeys::NumPadSix,EKeys::NumPadSeven,EKeys::NumPadEight,EKeys::NumPadNine};
    for(int i=0;i<10;++i)if(Key==Digits[i] || Key==Pad[i]){Text.AppendChar(TCHAR('0'+i));return;}
    if(bMoving && !Text.Len() && (Key==EKeys::Hyphen || Key==EKeys::Subtract || Key==EKeys::Add || Key==EKeys::Equals))
    {Text=Key==EKeys::Hyphen||Key==EKeys::Subtract?TEXT("-"):TEXT("+");return;}
    Text+=TEXT("?");
    Fail(TEXT("Syntax"),TEXT("非法字符   退格修改或 Delete 重填"));
}
