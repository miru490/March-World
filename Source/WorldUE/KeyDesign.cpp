#include "KeyDesign.h"
#include "DormScene.h"

#include "StudyUnits.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace StudyKeyView
{
    constexpr double U = StudyUnits::UUPerCm / 10.;
    constexpr double Pitch = DormKeys::Pitch, Gap = 1.6, Top = DormKeys::Top, Height = 3.6, TravelMM = DormKeys::Stroke;
    constexpr double Left = -8.75 * Pitch;
    constexpr uint32 Paper = 0xF6EBD3, Porcelain = 0xC6DED6, Ink = 0x133238;
    constexpr uint32 Teal = 0x19666A, Blue = 0x365467, Persimmon = 0xD3603F;
    constexpr uint32 Down = 0x7AFFAE, Gold = 0xE4A657;

    static FColor KeyColor(uint32 Rgb) { return FColor(0xFF000000u | Rgb); }

    static void Dye(UMaterialInstanceDynamic* Mat, uint32 Rgb)
    {
        Mat->SetVectorParameterValue(TEXT("Color"), FLinearColor::FromSRGBColor(KeyColor(Rgb)));
    }

    // The origin is the centre of M. Measure KLE-style widths from the left
    // edge of the typing block. A tall key is emitted in its upper row only.
    static TArray<FKeyCap> Layout(bool Full)
    {
        TArray<FKeyCap> Result;
        const double Rows[] = {4.5,3.,2.,1.,0.,-1.};
        int32 Row = 0;
        double Col = 0.;
        auto Put = [&](const FString& Id, const FString& Mark, double W=1., uint32 Tint=Paper, double H=1.)
        {
            const double Y = Left + (Col + W * .5) * Pitch;
            Col += W;
            if (!Full && Id != TEXT("N") && Id != TEXT("M") && Id != TEXT("Comma") && Id != TEXT("Space")) return;
            FKeyCap& K = Result.AddDefaulted_GetRef();
            K.Id = Id;
            K.Label = Mark;
            K.Center = DormKeys::At((Rows[Row] - (H - 1.) * .5) * Pitch, Y, -Height * .5);
            K.Size = FVector(H * Pitch - Gap, W * Pitch - Gap, Height);
            K.Finish = !Full && Id == TEXT("Space") ? Blue : Tint;
            K.bDark = K.Finish == Ink || K.Finish == Teal || K.Finish == Blue;
            K.Row = Row;
        };
        auto Letters = [&](const TCHAR* Sequence)
        {
            for (; *Sequence; ++Sequence)
            {
                const FString Letter = FString::Chr(*Sequence);
                Put(Letter, Letter);
            }
        };
        auto Pad = [&](int32 First)
        {
            Col = 19.;
            for (int32 I=First; I<First+3; ++I)
            {
                const FString Digit = FString::FromInt(I);
                Put(TEXT("Num")+Digit, Digit, 1., Porcelain);
            }
        };

        Put(TEXT("Esc"),TEXT("Esc"),1.,Persimmon);
        Col=2.;
        for (int32 N=1; N<=12; ++N)
        {
            const FString KeyName = TEXT("F")+FString::FromInt(N);
            if (N==5 || N==9) Col+=.5;
            Put(KeyName,KeyName,1.,N>=5 && N<=8 ? Teal : Blue);
        }
        Col=15.5;
        Put(TEXT("PrintScreen"),TEXT("PrtSc"),1.,Blue);
        Put(TEXT("ScrollLock"),TEXT("ScrLk"),1.,Blue);
        Put(TEXT("Pause"),TEXT("Pause"),1.,Blue);

        Row=1; Col=0.;
        Put(TEXT("Backtick"),TEXT("`  ~"));
        const TCHAR* Shifted = TEXT("!@#$%^&*()");
        for (int32 N=0; N<10; ++N)
        {
            const FString Digit = FString::FromInt((N+1)%10);
            Put(Digit,Digit+TEXT("  ")+FString::Chr(Shifted[N]));
        }
        Put(TEXT("Minus"),TEXT("-  _"));
        Put(TEXT("Equal"),TEXT("=  +"));
        Put(TEXT("Backspace"),TEXT("Backspace"),2.,Gold);
        Col=15.5;
        Put(TEXT("Insert"),TEXT("Ins"),1.,Porcelain);
        Put(TEXT("Home"),TEXT("Home"),1.,Porcelain);
        Put(TEXT("PageUp"),TEXT("PgUp"),1.,Porcelain);
        Col=19.;
        Put(TEXT("NumLock"),TEXT("Num"),1.,Teal);
        Put(TEXT("NumDivide"),TEXT("/"),1.,Blue);
        Put(TEXT("NumMultiply"),TEXT("*"),1.,Blue);
        Put(TEXT("NumMinus"),TEXT("-"),1.,Blue);

        Row=2; Col=0.;
        Put(TEXT("Tab"),TEXT("Tab"),1.5,Blue);
        Letters(TEXT("QWERTYUIOP"));
        Put(TEXT("LeftBracket"),TEXT("[  {"));
        Put(TEXT("RightBracket"),TEXT("]  }"));
        Put(TEXT("Backslash"),TEXT("\\  |"),1.5);
        Col=15.5;
        Put(TEXT("Delete"),TEXT("Del"),1.,Porcelain);
        Put(TEXT("End"),TEXT("End"),1.,Porcelain);
        Put(TEXT("PageDown"),TEXT("PgDn"),1.,Porcelain);
        Pad(7);
        Put(TEXT("NumPlus"),TEXT("+"),1.,Blue,2.);

        Row=3; Col=0.;
        Put(TEXT("CapsLock"),TEXT("Caps"),1.75,Teal);
        Letters(TEXT("ASDFGHJKL"));
        Put(TEXT("Semicolon"),TEXT(";  :"));
        Put(TEXT("Quote"),TEXT("'  \""));
        Put(TEXT("Enter"),TEXT("Enter"),2.25,Gold);
        Pad(4);

        Row=4; Col=0.;
        Put(TEXT("LeftShift"),TEXT("Shift"),2.25,Teal);
        Letters(TEXT("ZXCVBNM"));
        Put(TEXT("Comma"),TEXT(",  <"));
        Put(TEXT("Period"),TEXT(".  >"));
        Put(TEXT("Slash"),TEXT("/  ?"));
        Put(TEXT("RightShift"),TEXT("Shift"),2.75,Teal);
        Col=16.5;
        Put(TEXT("Up"),TEXT("Up"),1.,Teal);
        Pad(1);
        Put(TEXT("NumEnter"),TEXT("Enter"),1.,Teal,2.);

        Row=5; Col=0.;
        Put(TEXT("LeftCtrl"),TEXT("Ctrl"),1.25,Blue);
        Put(TEXT("LeftWin"),TEXT("Win"),1.25,Blue);
        Put(TEXT("LeftAlt"),TEXT("Alt"),1.25,Blue);
        Put(TEXT("Space"),TEXT("S P A C E"),6.25,Porcelain);
        Put(TEXT("RightAlt"),TEXT("Alt"),1.25,Blue);
        Put(TEXT("RightWin"),TEXT("Win"),1.25,Blue);
        Put(TEXT("Menu"),TEXT("Menu"),1.25,Blue);
        Put(TEXT("RightCtrl"),TEXT("Ctrl"),1.25,Blue);
        Col=15.5;
        Put(TEXT("Left"),TEXT("Left"),1.,Teal);
        Put(TEXT("Down"),TEXT("Down"),1.,Teal);
        Put(TEXT("Right"),TEXT("Right"),1.,Teal);
        Col=19.;
        Put(TEXT("Num0"),TEXT("0"),2.,Porcelain);
        Put(TEXT("NumDecimal"),TEXT("."),1.,Porcelain);
        check(Result.Num()==(Full ? 104 : 4));
        return Result;
    }

    static void FitText(UTextRenderComponent* Field,const FString& Text,double WidthMM)
    {
        Field->SetText(FText::AsCultureInvariant(*Text));
        Field->SetXScale(1.f);
        const double Width = Field->GetTextLocalSize().Y;
        if (Width > WidthMM*U) Field->SetXScale(float(WidthMM*U / Width));
    }

    struct FParts
    {
        AActor* Owner;
        USceneComponent* Root;

        UBoxComponent* Shape(const FVector& Center,const FVector& Size,const FString& Id=FString()) const
        {
            UBoxComponent* Box = NewObject<UBoxComponent>(Owner);
            Box->SetupAttachment(Root);
            Box->SetMobility(Id.IsEmpty() ? EComponentMobility::Static : EComponentMobility::Movable);
            Box->SetRelativeLocation(Center*U);
            Box->InitBoxExtent(Size*.5*U);
            Box->SetCollisionProfileName(Id.IsEmpty() ? TEXT("BlockAll") : TEXT("BlockAllDynamic"));
            Box->CanCharacterStepUpOn = ECB_Yes;
            Box->SetGenerateOverlapEvents(false);
            Box->SetCanEverAffectNavigation(false);
            Box->ComponentTags.Add(Id.IsEmpty() ? TEXT("KeyCase") : TEXT("KeyCap"));
            if (!Id.IsEmpty()) Box->ComponentTags.Add(FName(*Id));
            Box->RegisterComponent();
            return Box;
        }

        // Render-only skin. No extra collision, traces or moving components.
        UMaterialInstanceDynamic* Mold(UBoxComponent* Parent,const FKeyCap* Key,int32 Ordinal) const
        {
            const FVector Size=Parent->GetUnscaledBoxExtent()*(2./U);
            const bool Bushings=Ordinal==-2;
            const FString Name=Key ? FString::Printf(TEXT("SM_Key_%d_%d"),
                FMath::RoundToInt32(Size.X*100.),FMath::RoundToInt32(Size.Y*100.)) : (Bushings?TEXT("SM_Bushings"):TEXT("SM_Bedplate"));
            const auto Path=FString::Printf(TEXT("/Game/Atelier/%s.%s"),*Name,*Name);
            UStaticMesh* ShapeAsset=LoadObject<UStaticMesh>(nullptr,*Path);
            auto* Master=ShapeAsset?ShapeAsset->GetMaterial(0):nullptr;
            const FName Want(Key?TEXT("M_Doubleshot"):TEXT("M_Bedplate"));
            const FBox Bounds=ShapeAsset?ShapeAsset->GetBoundingBox():FBox(ForceInit);
            const bool Fits=Bushings ?
                Bounds.IsValid && Bounds.Min.Z/U>.419 && Bounds.Max.Z/U<2.13 &&
                    Bounds.Min.X/U>-63. && Bounds.Max.X/U<63. &&
                    Bounds.Min.Y/U>-225. && Bounds.Max.Y/U<225. :
                Bounds.IsValid && (Bounds.GetSize()/U).Equals(Size,.001) && Bounds.GetCenter().IsNearlyZero(.003);
            if(!Master || Master->GetFName()!=Want || !Fits)
            {
                UE_LOG(LogTemp,Error,TEXT("Atelier keyboard package or bounds mismatch %s"),*Path);
                return nullptr;
            }
            UStaticMeshComponent* Shell=NewObject<UStaticMeshComponent>(Owner);
            Shell->SetupAttachment(Parent);
            Shell->SetMobility(Parent->Mobility);
            Shell->SetStaticMesh(ShapeAsset);
            Shell->SetCollisionProfileName(TEXT("NoCollision"));
            Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Shell->SetGenerateOverlapEvents(false);
            Shell->SetCanEverAffectNavigation(false);
            auto* Surface=UMaterialInstanceDynamic::Create(Master,Shell);
            if(!Surface)return nullptr;
            if(Key)
            {
                Dye(Surface,Key->Finish);
                Surface->SetVectorParameterValue(TEXT("Ink"),FLinearColor::FromSRGBColor(KeyColor(Key->bDark?0xFFF6DE:0x102934)));
                Surface->SetVectorParameterValue(TEXT("SizeIdx"),FLinearColor(Size.X,Size.Y,float(Ordinal)));
                Surface->SetScalarParameterValue(TEXT("Thumb"),Key->Id==TEXT("Space")?1.f:0.f);
                const bool IndexBar=Key->Id==TEXT("F")||Key->Id==TEXT("J")||Key->Id==TEXT("Num5");
                Surface->SetScalarParameterValue(TEXT("Homeline"),IndexBar?1.f:0.f);
                Surface->SetScalarParameterValue(TEXT("Touch"),Key->Label.Len()==1?1.f:.38f);
            }
            Shell->SetMaterial(0,Surface);
            Shell->RegisterComponent();
            const bool Valid=Shell->IsRegistered() && !Shell->IsCollisionEnabled() && Shell->GetAttachParent()==Parent;
            UE_LOG(LogTemp,Display,TEXT("AtelierCap id=%s idx=%d mesh=%s material=%s valid=%d collision=%d width=%.5f depth=%.5f height=%.5f"),
                Key?*Key->Id:(Bushings?TEXT("Sockets"):TEXT("Tray")),Ordinal,*Name,*Master->GetName(),int(Valid),int(Shell->GetCollisionEnabled()),Bounds.GetSize().Y/U,Bounds.GetSize().X/U,Bounds.GetSize().Z/U);
            return Valid ? Surface : nullptr;
        }

        UTextRenderComponent* Print(USceneComponent* Parent,const FVector& Center, const FString& Text,
            uint32 Tint, double EmMM, double WidthMM, bool OnTop=false) const
        {
            UTextRenderComponent* Field = NewObject<UTextRenderComponent>(Owner);
            Field->SetupAttachment(Parent);
            Field->SetMobility(EComponentMobility::Movable);
            Field->SetRelativeLocation(Center*U);
            // Text local axes are +X (front), -Y (right) and +Z (up).
            Field->SetRelativeRotation(FRotator(OnTop ? 90. : 0.,0.,0.));
            Field->SetHorizontalAlignment(EHTA_Center);
            Field->SetVerticalAlignment(EVRTA_TextCenter);
            Field->SetWorldSize(float(EmMM*U));
            Field->SetTextRenderColor(KeyColor(Tint));
            Field->SetCastShadow(false);
            Field->SetCollisionProfileName(TEXT("NoCollision"));
            Field->SetGenerateOverlapEvents(false);
            Field->SetCanEverAffectNavigation(false);
            FitText(Field,Text,WidthMM);
            Field->RegisterComponent();
            return Field;
        }
    };
}

void FKeyDesign::Build(UWorld* World, UStaticMesh* Cube, UMaterialInterface* Paint, bool Full)
{
    using namespace StudyKeyView;
    if (!ensure(World && Cube && Paint && Keys.IsEmpty())) return;
    AActor* Stand = World->SpawnActor<AActor>();
    if (!ensure(Stand)) return;
    USceneComponent* Root = NewObject<USceneComponent>(Stand);
    Stand->SetRootComponent(Root);
    Root->SetMobility(EComponentMobility::Static);
    Root->RegisterComponent();
    const FParts Parts{Stand,Root};
    auto* Room=FDormScene::Get(World);
    const FBox Shell=DormKeys::ShellMM();
    const double Width=Shell.GetSize().Y, Depth=Shell.GetSize().X;
    const double Mid=Shell.GetCenter().Y, X=Shell.GetCenter().X;

    // A flat tray, including its painted edge, has one continuous collision face.
    UBoxComponent* Tray = Parts.Shape(Shell.GetCenter(),Shell.GetSize());
    if(!Parts.Mold(Tray,nullptr,-1) || (Full && !Parts.Mold(Tray,nullptr,-2)))
    {
        UE_LOG(LogTemp,Error,TEXT("Keyboard base finish missing"));
        FPlatformMisc::RequestExit(false);return;
    }
    Parts.Print(Tray,{-2.75*Pitch,-9.5*Pitch,.55},TEXT("M W    /    0 1"),0xFFDC92,6.,72.,true);
    Keys = Layout(Full);
    for (FKeyCap& K : Keys)
    {
        // Retain the mint punctuation key from F.
        if(Full && K.Id==TEXT("Comma")) { K.Finish=0xAEDBD6; K.bDark=false; }
        UE_LOG(LogTemp,Display,TEXT("KeyFinish id=%s rgb=%06X"),*K.Id,K.Finish);
        K.Box = Parts.Shape(K.Center,K.Size,K.Id);
        const int32 Cell=Full ? int32(&K-Keys.GetData()) :
            K.Id==TEXT("N")?80:K.Id==TEXT("M")?81:K.Id==TEXT("Comma")?82:94;
        K.Skin=Parts.Mold(K.Box,&K,Cell);
        if(!K.Skin)
        {
            UE_LOG(LogTemp,Error,TEXT("Keyboard molded finish failed on %s"),*K.Id);
            Keys.Reset();FPlatformMisc::RequestExit(false);return;
        }
        if(Room)Room->Caps.Add(K.Skin);
        UE_LOG(LogTemp,Display,TEXT("KeyShape id=%s row=%d label=\"%s\" x=%.6f y=%.6f z=%.6f sx=%.6f sy=%.6f sz=%.6f top=%.6f travel=%.6f axis=-Z yaw=180 collision=%s index=%d"),
            *K.Id,K.Row,*K.Label,K.Center.X,K.Center.Y,K.Center.Z,K.Size.X,K.Size.Y,K.Size.Z,Top,TravelMM,
            *GetNameSafe(K.Box),int32(&K-Keys.GetData()));
    }

    // Keep the E01 screen and case. Only text components sit in front of its face.
    UStaticMeshComponent* Display=nullptr;
    UStaticMeshComponent* Led=nullptr;
    if(Room) for(const auto& Part:SceneRates::Parts)
    {
        if(!FCString::Strcmp(Part.Id,TEXT("Gate.screen")))Display=Room->Component(Part);
        if(!FCString::Strcmp(Part.Id,TEXT("Gate.led")))Led=Room->Component(Part);
    }
    if(!Display || !Led)
    {
        UE_LOG(LogTemp,Error,TEXT("Dorm display is missing"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    const FVector ScreenOrigin=Display->GetComponentLocation()/U+FVector(1.55,0.,0.);
    Lamp = UMaterialInstanceDynamic::Create(Paint,Led);
    Led->SetMaterial(0,Lamp);
    Dye(Lamp,Gold);
    UE_LOG(LogTemp,Display,TEXT("DormKeyboard case=%s tray=%.6f,%.6f,%.6f size=%.6f,%.6f,1 display=Gate.screen face=%.5f,%.5f,%.5f led=Gate.led"),
        *GetNameSafe(Tray),X,Mid,Shell.GetCenter().Z,Depth,Width,ScreenOrigin.X,ScreenOrigin.Y,ScreenOrigin.Z);
    UE_LOG(LogTemp,Display,TEXT("KeyDeck n=%d pitch=%.3f gap=%.3f screen=Gate.screen footGuard=1"),
        Keys.Num(),Pitch,Gap);
}

bool DormKeys::TravelBox(const FBox& BoxUU)
{
    static const auto Keys=StudyKeyView::Layout(true);
    FBox Q(BoxUU.Min/6.4,BoxUU.Max/6.4);
    const FBox Tray=ShellMM();
    if(Tray.Intersect(Q.ExpandBy(-.01)))return true;
    for(const auto& K:Keys)
    {
        FBox H=FBox::BuildAABB(K.Center,K.Size*.5);
        H.Min.Z-=Stroke;
        if(H.Intersect(Q))return true;
    }
    return false;
}

void FKeyDesign::Travel(int32 Index,double DepthMM,bool Lit)
{
    using namespace StudyKeyView;
    if (!Keys.IsValidIndex(Index)) return;
    FKeyCap& K = Keys[Index];
    if (!IsValid(K.Box)) return;
    const FVector Position = K.Center - FVector(0.,0.,FMath::Clamp(DepthMM,0.,TravelMM));
    K.Box->SetWorldLocation(Position*U,false,nullptr,ETeleportType::TeleportPhysics);
    if (K.bLit != Lit)
    {
        K.bLit = Lit;
        Dye(K.Skin,Lit ? Down : K.Finish);
        K.Skin->SetVectorParameterValue(TEXT("Ink"),FLinearColor::FromSRGBColor(KeyColor(K.bDark&&!Lit ? 0xFFF6DE : 0x102934)));
        K.Skin->SetScalarParameterValue(TEXT("Down"),Lit?1.f:0.f);
    }
}

void FKeyDesign::Power(bool On)
{
    using namespace StudyKeyView;
    if (!IsValid(Lamp) || bLightGreen==On) return;
    bLightGreen=On;
    Dye(Lamp,On ? Down : Gold);
}
