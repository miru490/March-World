#include "StudyTyping.h"

FString FStudyTypedLine::Hex() const
{
    if (Line.IsEmpty()) return TEXT("-");
    constexpr const TCHAR* Digits = TEXT("0123456789ABCDEF");
    FString Out;
    Out.Reserve(Line.Len()*2);
    for (const TCHAR C : Line)
    {
        Out.AppendChar(Digits[(C>>4)&15]);
        Out.AppendChar(Digits[C&15]);
    }
    return Out;
}

bool FStudyTypedLine::ParseHex(const FString& Encoded)
{
    Line.Reset();
    if (Encoded.Equals(TEXT("-"))) return true;
    if (Encoded.IsEmpty() || (Encoded.Len()&1) || Encoded.Len()>2*Limit) return false;
    auto Nibble=[](TCHAR C)->int32
    {
        if (C>='0' && C<='9') return C-'0';
        if (C>='A' && C<='F') return C-'A'+10;
        return -1;
    };
    for (int32 I=0; I<Encoded.Len(); I+=2)
    {
        const int32 A=Nibble(Encoded[I]), B=Nibble(Encoded[I+1]);
        const int32 V=16*A+B;
        if (A<0 || B<0 || V<32 || V>126) return false;
        Line.AppendChar(TCHAR(V));
    }
    return true;
}

namespace StudyKeyboardText
{
    TCHAR Printable(const FString& Id, bool Shift, bool Caps, bool Num)
    {
        if (Id.Len()==1)
        {
            const TCHAR C=Id[0];
            if (C>='A' && C<='Z') return Caps!=Shift ? C : TCHAR(C-'A'+'a');
            if (C>='0' && C<='9') return Shift ? TEXT(")!@#$%^&*(")[C-'0'] : C;
        }
        if (Num && Id.Len()==4 && Id.StartsWith(TEXT("Num")) && Id[3]>='0' && Id[3]<='9') return Id[3];
        if (Num && Id==TEXT("NumDecimal")) return '.';
        struct FKeyPair { const TCHAR* Id; TCHAR Lower, Upper; };
        static const FKeyPair Keys[]={
            {TEXT("Space"),' ',' '},{TEXT("Backtick"),'`','~'},{TEXT("Minus"),'-','_'},
            {TEXT("Equal"),'=','+'},{TEXT("LeftBracket"),'[','{'},{TEXT("RightBracket"),']','}'},
            {TEXT("Backslash"),'\\','|'},{TEXT("Semicolon"),';',':'},{TEXT("Quote"),'\'','"'},
            {TEXT("Comma"),',','<'},{TEXT("Period"),'.','>'},{TEXT("Slash"),'/','?'},
            {TEXT("NumPlus"),'+','+'},{TEXT("NumMinus"),'-','-'},{TEXT("NumMultiply"),'*','*'},
            {TEXT("NumDivide"),'/','/'}
        };
        for (const auto& Pair : Keys) if (Id==Pair.Id) return Shift ? Pair.Upper : Pair.Lower;
        return 0;
    }
}

const TCHAR* FStudyTyping::Advance(const TArray<FString>& Down, const TArray<FString>& Up, bool AllowChange)
{
    if (Up.Num())
    {
        for (const FString& Id : Up) Held.Remove(Id);
        ReleasedKeys=FString::Join(Up,TEXT(","));
    }
    TArray<FString> New;
    for (const FString& Id : Down)
        if (!Held.Contains(Id)) { Held.Add(Id); New.Add(Id); }
    HeldKeys=FString::Join(Held,TEXT(","));
    bShift=Held.Contains(TEXT("LeftShift")) || Held.Contains(TEXT("RightShift"));
    if (New.IsEmpty()) return Down.IsEmpty() ? TEXT("Up") : TEXT("Held");
    LastKeys=FString::Join(New,TEXT(","));
    LastTime=FPlatformTime::Seconds();
    if (!AllowChange)
    {
        Feedback=TEXT("当前不能输入");
        return TEXT("Blocked");
    }

    // Resolve all modifiers first, then classify the entire group. No order
    // between two printable keys in the same step is inferred from array order.
    if (New.Contains(TEXT("CapsLock"))) bCaps=!bCaps;
    if (New.Contains(TEXT("NumLock"))) bNum=!bNum;
    if (New.Contains(TEXT("ScrollLock"))) bScroll=!bScroll;
    FString Edit;
    TCHAR Glyph=0;
    for (const FString& Id : New)
    {
        const TCHAR Ch=StudyKeyboardText::Printable(Id,bShift,bCaps,bNum);
        if (!Ch && Id!=TEXT("Backspace") && Id!=TEXT("Esc") &&
            Id!=TEXT("Enter") && Id!=TEXT("NumEnter")) continue;
        if (!Edit.IsEmpty())
        {
            Feedback=TEXT("同时按键冲突，请松开后重试");
            return TEXT("Conflict");
        }
        Edit=Id;
        Glyph=Ch;
    }
    if (Edit.IsEmpty())
    {
        Feedback=TEXT("按下");
        return TEXT("Key");
    }
    if (Edit==TEXT("Esc"))
    {
        Line.Reset();
        bSuccess=false;
        Feedback=TEXT("已清行");
        return TEXT("Clear");
    }
    if (bSuccess)
    {
        Feedback=TEXT("已完成，踩 Esc 重新开始");
        return TEXT("Locked");
    }
    // A complete line remains editable until a new physical return stroke.
    if (Edit==TEXT("Enter") || Edit==TEXT("NumEnter"))
    {
        if (!Matches())
        {
            Feedback=TEXT("请检查拼写和空格");
            return TEXT("Mismatch");
        }
        bSuccess=true;
        Feedback=TEXT("已确认");
        return TEXT("Confirm");
    }
    if (Edit==TEXT("Backspace"))
    {
        if (!Line.IsEmpty()) Line.LeftChopInline(1);
        Feedback=TEXT("退格");
    }
    else if (Glyph)
    {
        if (Line.Len()>=Limit)
        {
            Feedback=TEXT("本行已满，请退格或清行");
            return TEXT("Full");
        }
        Line.AppendChar(Glyph);
        Feedback=Glyph==' ' ? TEXT("输入空格") : TEXT("已输入");
    }
    else
    {
        Feedback=TEXT("本行还不匹配");
        return TEXT("Mismatch");
    }
    if (Matches()) Feedback=TEXT("踩 Enter 确认");
    return Glyph ? TEXT("Text") : TEXT("Erase");
}
