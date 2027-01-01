#include "RoomStudio.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SWindow.h"
#include "Windows/WindowsApplication.h"
#include "Windows/WindowsHWrapper.h"

// Observe only the client coordinates from this viewport. Do not warp the
// system pointer. UE still dispatches the button, wheel and keyboard edges.
struct FRoomPointer final: IWindowsMessageHandler
{
    HWND Window=nullptr;
    FVector2D Pixel=FVector2D(-1,-1);
    TWeakPtr<FWindowsApplication> Platform;
    void Bind(AStudyCharacter& P)
    {
        if(!FSlateApplication::IsInitialized())return;
        auto App=StaticCastSharedPtr<FWindowsApplication>(FSlateApplication::Get().GetPlatformApplication());
        auto* Viewport=P.GetWorld()->GetGameViewport();
        auto Win=Viewport?Viewport->GetWindow():nullptr;
        if(App)
        {
            if(Win && Win->GetNativeWindow())Window=(HWND)Win->GetNativeWindow()->GetOSWindowHandle();
            UE_LOG(LogTemp,Display,TEXT("PanelReceiver native=%p"),Window);
            Platform=App;
            App->AddMessageHandler(*this);
        }
    }
    ~FRoomPointer()
    {
        if(auto A=Platform.Pin())A->RemoveMessageHandler(*this);
    }
    virtual bool ProcessMessage(HWND H,uint32 Msg,WPARAM WP,LPARAM LP,int32& Out) override
    {
        if((H==Window || !Window) && (Msg==WM_MOUSEMOVE||Msg==WM_LBUTTONDOWN||Msg==WM_LBUTTONUP||
            Msg==WM_RBUTTONDOWN||Msg==WM_RBUTTONUP||Msg==WM_LBUTTONDBLCLK))
        {
            if(!Window && ::GetAncestor(H,GA_ROOT)==H)Window=H;
            if(Window==H)Pixel=FVector2D(int16(LOWORD(LP)),int16(HIWORD(LP)));
        }
        return false;
    }
};

FRoomStudio::FRoomStudio(FRoomUI& RoomUI):U(RoomUI),B(U.B),P(U.P){}
void FRoomStudio::Start()
{
    Pointer=MakeShared<FRoomPointer>();
    Pointer->Bind(P);
    LoadConfig();
}
void FRoomStudio::Stop(){EndText(false);Pointer.Reset();}
void FRoomStudio::Retry(){if(ShelfFile.Dirty)WriteShelf();if(ConfigFile.Dirty)WriteConfig();U.Display.Retry();U.Power.Retry();}
void FRoomStudio::Focus(bool Active)
{
    ClearDrag();Source=-1;
    if(Answer!=5 && Answer!=3)Answer=0;
    Record=ConflictIndex=-1;Testing=false;
    if(!Active)RollbackVideo();
    if(!Active && Editor.IsValid())EndText(false);
}
void FRoomStudio::ClearDrag()
{
    Pressed.Reset();Drag=false;RightHeld=false;Tag.Reset();
}
bool FRoomStudio::Ctrl() const{return U.Physical.Contains(EKeys::LeftControl)||U.Physical.Contains(EKeys::RightControl);}
bool FRoomStudio::Shift() const{return U.Physical.Contains(EKeys::LeftShift)||U.Physical.Contains(EKeys::RightShift);}
void FRoomStudio::Changed()
{
    ClearDrag();Regions.Reset();Answer=0;Source=-1;Hover.Reset();Flash.Reset();DrawTime=0;
    EndText(false);
    auto* PC=U.Controller();if(!PC)return;
    if(U.Page==Page::Play)
    {
        PC->bShowMouseCursor=false;
        PC->SetInputMode(FInputModeGameOnly().SetConsumeCaptureMouseDown(false));
        B.Update(P,0);
    }
    else
    {
        if(Pointer)Pointer->Bind(P);
        PC->bShowMouseCursor=true;
        PC->SetInputMode(FInputModeGameAndUI().SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock).SetHideCursorDuringCapture(false));
    }
}
FRoomStudio::Pt FRoomStudio::ClientPixel() const {return Pointer?Pointer->Pixel:Pt(-1,-1);}
void FRoomStudio::Point()
{
    if(!Pointer)return;
    const Pt Raw=Pointer->Pixel;
    Mouse=Pt(640,360)+(Raw-Pt(PixelW,PixelH)*.5)/PixelScale;
    if(!Pressed.IsEmpty())
    {
        const Pt Delta=Mouse-Previous;
        if((Mouse-AtPress).Size()>6)Drag=true;
        if(Drag && Pressed==TEXT("surface"))
        {
            Yaw=FMath::Fmod(Yaw+Delta.X*.42,360.);
            Tilt=FMath::Clamp(Tilt-Delta.Y*.42,-89.,89.);
        }
    }
    Previous=Mouse;
}
FString FRoomStudio::Hit() const
{
    for(int i=Regions.Num()-1;i>=0;i--)if(Regions[i].Bounds.IsInside(Mouse))return Regions[i].Id;
    return FString();
}
void FRoomStudio::Toast(const FString& Text)
{
    Flash=Text;FlashUntil=FPlatformTime::Seconds()+2.55;
}
void FRoomStudio::Modal(const FString& Question,int Mode)
{
    ClearDrag();Prompt=Question;Answer=Mode;Regions.Reset();
}
void FRoomStudio::Confirm()
{
    const int Choice=Answer;Answer=0;Regions.Reset();
    if(Choice==4)ApplySettings(true);
    if(Choice==1)Save(true);
    if(Choice==2)Erase();
    if(Choice==3)Save(false);
}
void FRoomStudio::Back()
{
    if(Editor){EndText(false);return;}
    if(PendingVideo){RollbackVideo();return;}
    if(Answer){P.bClosingWindow=false;Answer=0;Regions.Reset();return;}
    if(U.Page==Page::Light)
    {
        P.PreviewLight=-1;
        P.SetEnvironment(P.bHarbor?int(B.StudyNight):B.DormLight);
        U.Open(Page::Options);return;
    }
    if(U.Page==Page::Main){return;}
    if(U.Page==Page::About || U.Page==Page::Worlds){U.Open(Page::Main);return;}
    if(!Pressed.IsEmpty()){ClearDrag();return;}
    if(U.Page==Page::Bag && Source>=0){Source=-1;Picked=Fresh=0;return;}
    if(U.Page==Page::Basic || U.Page==Page::Shop)
    {
        if(ChangedWork){Modal(TEXT("保留这次编辑吗？"),3);return;}
        U.Open(ReturnPage);return;
    }
    if(U.Page==Page::Options){U.Open(OptionsFrom);return;}
    if(U.Page==Page::Help){U.Open(HelpFrom);return;}
    if(U.Page==Page::Choose){U.Open(Page::Bag);return;}
    U.Open(Page::Play);
}
void FRoomStudio::Wheel(int Step)
{
    if(U.Page==Page::Options && !Tab){KeyTop-=Step*3;return;}
    if(U.Page==Page::Help){HelpTop-=Step;return;}
    if(U.Page==Page::Bag)
    {
        Sheet=FMath::Clamp(Sheet-Step,0,FMath::Max(0,U.Bag.Cards.Num()-1)/27);return;
    }
    if(U.Page!=Page::Shop && U.Page!=Page::Basic)return;
    const FString Id=Hit();
    if(Id==TEXT("surface"))Zoom=FMath::Clamp(Zoom*FMath::Pow(1.15,Step),.45,2.4);
    else if(U.Page==Page::Basic && Id.StartsWith(TEXT("e")) && Id.Len()==2) this->Step(Id[1]-'0',Step);
    else if(U.Page==Page::Shop && Mouse.X<341)BrushOffset=FMath::Max(0,BrushOffset-Step);
}
void FRoomStudio::Key(FKey K,bool Down)
{
    if(Editor)
    {
        if(Down && K==EKeys::Escape)EndText(false);
        if(Down && K==EKeys::LeftMouseButton){Point();if(Hit()==TEXT("textOK"))EndText(true);else if(Hit()==TEXT("textCancel"))EndText(false);}
        return;
    }
    if(Down && Capture(K))return;
    if(Down && K==EKeys::Escape){Back();return;}
    if(Down && (K==EKeys::MouseScrollUp||K==EKeys::MouseScrollDown))
    {
        if(!Answer){Point();Wheel(K==EKeys::MouseScrollUp?1:-1);}return;
    }
    if(K==EKeys::LeftMouseButton||K==EKeys::RightMouseButton)
    {
        Point();
        const auto Id=Hit();
        const bool Right=K==EKeys::RightMouseButton;
        if(Down)
        {
            Pressed=Id;Previous=AtPress=Mouse;RightHeld=Right;Drag=false;
            UE_LOG(LogTemp,Display,TEXT("PanelClick phase=down page=%d x=%.2f y=%.2f target=%s button=%s frame=%llu"),
                int(U.Page),Mouse.X,Mouse.Y,*Id,*K.ToString(),GFrameCounter);
            return;
        }
        if(Pressed.IsEmpty()||RightHeld!=Right)return;
        const FString First=Pressed;const bool Moved=Drag;
        ClearDrag();
        UE_LOG(LogTemp,Display,TEXT("PanelClick phase=up page=%d x=%.2f y=%.2f from=%s target=%s drag=%d frame=%llu"),
            int(U.Page),Mouse.X,Mouse.Y,*First,*Id,int(Moved),GFrameCounter);
        // Only surfaces and inventory cells have a drag action. In a
        // normal button a small excursion back inside is still a click.
        if(Moved && (First==TEXT("surface")||First.StartsWith(TEXT("cell"))))
        {
            if(First.StartsWith(TEXT("cell"))&&Id.StartsWith(TEXT("cell"))&&!Right)
                Exchange(FCString::Atoi(*First.Mid(4)),FCString::Atoi(*Id.Mid(4)));
            return;
        }
        if(First!=Id)return;
        if(Id.StartsWith(TEXT("cell")))ChangeCell(FCString::Atoi(*Id.Mid(4)),Right);
        else if(Right)Back();else Activate(Id);
        return;
    }
    if(!Down || K.IsModifierKey())return;
    if(Answer)
    {
        if(Answer==5 && K==EKeys::F10)Leave(ToMenu,true);
        else if(K==EKeys::Enter && Answer!=5)Confirm();
        return;
    }
    if(U.Page==Page::Main || U.Page==Page::Pause)
    {
        if(U.Page==Page::Main&&B.PlayerProfile())
        {
            if(K==EKeys::N){FrontKey(TEXT("new"));return;}
            if(K==EKeys::V){FrontKey(TEXT("vehicle"));return;}
        }
        if(K==EKeys::Enter)FrontKey(U.Page==Page::Main?TEXT("start"):TEXT("resume"));
        else if(BindPress(TEXT("Settings"),K))Settings(U.Page);
        else if(BindPress(TEXT("Help"),K))SetHelp(U.Page);
        return;
    }
    if(U.Page==Page::Options||U.Page==Page::Help)
    {
        if(K==EKeys::PageDown||K==EKeys::PageUp)Wheel(K==EKeys::PageDown?-1:1);
        if((U.Page==Page::Help&&BindPress(TEXT("Help"),K))||(U.Page==Page::Options&&BindPress(TEXT("Settings"),K)))Back();
        return;
    }
    if(Ctrl()&&(K==EKeys::Z||K==EKeys::Y)){Undo(K==EKeys::Y);return;}
    if(U.Page==Page::Bag)
    {
        if(BindPress(TEXT("ImportGlb"),K)){U.Display.Open(false);return;}
        if(BindPress(TEXT("EditGlb"),K)){U.Display.Open(true);return;}
        const FString Id=Hit();
        int I=Id.StartsWith(TEXT("cell"))?At(FCString::Atoi(*Id.Mid(4))):0;
        if(!I)I=Picked;
        for(const auto& A:U.Keys)if(A.Id.StartsWith(TEXT("Slot"))&&(A.Main==U.Chord(K)||A.Alt==U.Chord(K)))
        {if(I)Assign(I,A.Id[4]-'1');return;}
        if(BindPress(TEXT("Bag"),K)){U.Open(Page::Play);return;}
        if(BindPress(TEXT("Design"),K)){U.Open(Page::Choose);return;}
        if(K==EKeys::Delete && I){Picked=I;Activate(TEXT("erase"));return;}
        if(K==EKeys::Enter && I){ChooseCard(I);return;}
        if(K==EKeys::PageDown || K==EKeys::PageUp)Wheel(K==EKeys::PageDown?-1:1);
    }
    if(U.Page==Page::Choose && BindPress(TEXT("Design"),K)){U.Open(Page::Play);return;}

    if(U.Page==Page::Basic)Numeric(K);
    if(U.Page==Page::Shop)
    {
        if(BindPress(TEXT("Rotate"),K))Turn(2,false);
        if(K==EKeys::Delete)BenchKey(TEXT("remove"));
        if(K==EKeys::Enter)BenchKey(TEXT("add"));
    }
}
void FRoomStudio::Activate(FString Id)
{
    if(Id==TEXT("back")||Id==TEXT("cancel")){Back();return;}
    if(Id==TEXT("yes")){Confirm();return;}
    if(Id==TEXT("confirmleave")){Leave(ToMenu,true);return;}
    if(Id==TEXT("retry")){Retry();P.RetrySave();if(Warnings().IsEmpty() && !B.IsLoose())Leave(ToMenu);return;}
    if(Id==TEXT("discard")){ChangedWork=false;U.Open(ReturnPage);return;}
    if(Answer)return;
    if(U.Page==Page::Main||U.Page==Page::Pause||U.Page==Page::Worlds||U.Page==Page::About){FrontKey(Id);return;}
    if(U.Page==Page::Light)
    {
        if(Id.StartsWith(TEXT("sky")))PreviewWeather(FCString::Atoi(*Id.Mid(3)));
        if(Id==TEXT("keep"))ConfirmWeather();
        return;
    }
    if(U.Page==Page::Options){OptionButton(Id);return;}
    if(U.Page==Page::Help){if(Id==TEXT("next"))HelpTop++;if(Id==TEXT("prev"))HelpTop--;return;}
    if(Id==TEXT("exit")){U.Open(Page::Play);return;}
    if(U.Page==Page::Bag&&(Id==TEXT("glbOpen")||Id==TEXT("glbEdit"))){U.Display.Open(Id==TEXT("glbEdit"));return;}
    if(Id==TEXT("undo")||Id==TEXT("redo")){Undo(Id==TEXT("redo"));return;}
    if(Id==TEXT("shelf")){U.Open(Page::Bag);return;}
    if(Id==TEXT("make")){U.Open(Page::Choose);return;}
    if(Id==TEXT("basic")||Id==TEXT("shop")){Edit(nullptr,Id==TEXT("shop"));return;}
    if(Id==TEXT("older")){Wheel(1);return;}
    if(Id==TEXT("newer")){Wheel(-1);return;}
    if(Id==TEXT("use")){ChooseCard(Picked);return;}
    if(Id==TEXT("edit"))
    {
        if(const auto* D=U.Bag.Find(Picked))Edit(D,!D->Single());
        return;
    }
    if(Id==TEXT("name")){StartText(Id);return;}
    if(Id==TEXT("save")){Save(false);return;}
    if(Id==TEXT("replace")){Modal(TEXT("覆盖原方案？  ")+Affected(Editing),1);return;}
    if(Id==TEXT("erase")){Modal(TEXT("清除方案？  ")+Affected(Picked),2);return;}
    if(U.Page==Page::Basic||U.Page==Page::Shop)BenchKey(Id);
}
void FRoomStudio::StartText(const FString& Role)
{
    if(Editor)return;
    auto* ViewportClient=P.GetWorld()->GetGameViewport();if(!ViewportClient)return;
    ClearDrag();EndInput();
    Writing=Role;
    TWeakObjectPtr<AStudyCharacter> Owner=&P;
// Keep Slate construction metadata independent of the build directory.
    TextLayer=MakeTDecl<SBox>("SBox","WorldUE/RoomStudio.cpp",__LINE__,RequiredArgs::MakeRequiredArgs()) <<= SBox::FArguments().HAlign(HAlign_Center).VAlign(VAlign_Center)
    [
        MakeTDecl<SBox>("SBox","WorldUE/RoomStudio.cpp",__LINE__,RequiredArgs::MakeRequiredArgs()) <<= SBox::FArguments().WidthOverride(380).HeightOverride(54)
        [
            MakeTDecl<SEditableTextBox>("SEditableTextBox","WorldUE/RoomStudio.cpp",__LINE__,RequiredArgs::MakeRequiredArgs()).Expose(Editor) <<= SEditableTextBox::FArguments()
            .Text(FText::FromString(Role==TEXT("filter")?Filter:Title))
            .Font(FCoreStyle::GetDefaultFontStyle("Regular",18))
            .SelectAllTextWhenFocused(true)
            .ClearKeyboardFocusOnCommit(false)
            .OnTextCommitted_Lambda([Owner](const FText&,ETextCommit::Type Type)
            {
                if(Owner.IsValid()&&Owner->UI&&Owner->UI->Studio)
                {
                    auto& S=*Owner->UI->Studio;
                    if(Type==ETextCommit::OnEnter)S.AcceptEditor=true;
                    else if(Type==ETextCommit::OnCleared)S.Writing.Reset();
                }
            })
        ]
    ];
    ViewportClient->AddViewportWidgetContent(TextLayer.ToSharedRef(),300);
    FSlateApplication::Get().SetKeyboardFocus(Editor,EFocusCause::SetDirectly);
}
void FRoomStudio::EndText(bool Accept)
{
    if(!Editor)return;
    AcceptEditor=false;
    FString S=Editor->GetText().ToString().TrimStartAndEnd();
    if(Accept && Writing==TEXT("filter")){Filter=S.Left(32);KeyTop=0;}
    else if(Accept && !SetName(S))return;
    if(auto* ViewportClient=P.GetWorld()->GetGameViewport())ViewportClient->RemoveViewportWidgetContent(TextLayer.ToSharedRef());
    Editor.Reset();TextLayer.Reset();Writing.Reset();
    if(FSlateApplication::IsInitialized())FSlateApplication::Get().SetAllUserFocusToGameViewport();
    U.Physical.Reset();ClearDrag();
}
bool FRoomStudio::SetName(FString S)
{
    if(S.IsEmpty()||S.Len()>32||S.Contains(TEXT("|"))){Toast(TEXT("名称限 1–32 字，不含竖线"));return false;}
    Title=S;ChangedWork=true;return true;
}
