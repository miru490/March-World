// A single decision card replaces four fixed-position banners. Reserve both the
// solid silhouette and the projected contact plane, including the near edge.
if (Build.IsLoose())
{
    const bool Held=Build.IsHolding(),Paused=Build.PausedCarry();
    const bool CanClick=!Paused && !Build.ClickGuard();
    const bool CanPick=!Held && CanClick && Build.bGripReady;
    const bool CanPin=!Held && !Paused && Build.bPinReady;
    const bool Jam=Held && !Paused && Build.StuckAtContact();
    const bool Drop=Held && CanClick && Build.LiveHand();
    const bool Safe=Held && Build.LandingSafe();
    const auto Tone=Jam?Red:Safe || CanPick || CanPin ? Green:Accent;
    const float Margin=24;
    const float Rows=Build.Notice.IsEmpty()?4.f:5.f;
    const float Height=Rows*27.f+19.f;
    FVector4 ItemBounds(1.e6,1.e6,-1.e6,-1.e6),GroundBounds=ItemBounds;
    Build.Framing(*this,ItemBounds,GroundBounds);
    // Keep measuring in physical pixels. Text and crosshair scale with S.
    auto Cover=[&](const FVector4& Area,float X,float Y,float Width,float Tall,float Pad)
    {
        const double OverX=FMath::Min(Area.Z/S+Pad,double(X+Width))-FMath::Max(Area.X/S-Pad,double(X));
        const double OverY=FMath::Min(Area.W/S+Pad,double(Y+Tall))-FMath::Max(Area.Y/S-Pad,double(Y));
        return FMath::Max(0.,OverX)*FMath::Max(0.,OverY);
    };
    auto Covered=[&](float X,float Y,float Width,float Tall,float Pad)
    {
        return Cover(ItemBounds,X,Y,Width,Tall,Pad)+Cover(GroundBounds,X,Y,Width,Tall,Pad);
    };
    auto Position=[&](int32 Dock)
    {
        float Width=Dock<2?476.f:Dock<6?372.f:304.f;
        float X=Dock<2?Mid-Width*.5f:Dock%2?W-Margin-Width:Margin;
        float Y=Dock<2?(Dock==0?H-Margin-Height:Margin):
            Dock%4>=2?H-Margin-Height:Margin;
        return FVector4(X,Y,Width,Height);
    };
    // Stick to one free area until it actually gets in the way. A modest
    // margin protects against vibration, small hand shifts and antialiasing.
    int32 Chosen=Build.HelpDock;
    double Best=1.e20;
    for(int32 Slot=0;Slot<10;++Slot)
    {
        const auto R=Position(Slot);
        const double Cost=Covered(R.X,R.Y,R.Z,R.W,Slot==Build.HelpDock?8.f:18.f);
        if(Cost<Best || (Cost==0. && Slot==Build.HelpDock))
        {
            Chosen=Slot;
            Best=Cost;
        }
    }
    Build.HelpDock=Chosen;
    const auto Card=Position(Chosen);
    const float Left=Card.X,Top=Card.Y,Width=Card.Z,X=Left+Width*.5f;
    const double BodyHeight=1730.*Player->GetBodyScale();
    const FString Title=FString::Printf(TEXT("%s #%d    ·    木件试放中    ·    %.2f mm"),
        Held?TEXT("手持"):TEXT("活动"),Build.LooseId,BodyHeight);
    FString Main,Guide,Controls;
    if(Paused)
    {
        Main=TEXT("操作已暂停");
        Guide=TEXT("回到寝室后，请重新瞄准");
    }
    else if(Held)
    {
        Main=Build.LandingLine();
        if(Main.IsEmpty())Main=TEXT("落点不确定");
        Guide=Build.LooseHint;
        if(!CanClick)Guide=TEXT("切窗保护中，请稍后再点");
        if(Drop && !Guide.Contains(TEXT("左键")))
            Controls=Safe?TEXT("左键松手    "):TEXT("左键自由松手    ");
    }
    else
    {
        Main=Build.LiftLine;
        Main.RemoveFromStart(FString::Printf(TEXT("活动 #%d   "),Build.LooseId));
        Guide=Build.GripLine;
        if(Build.bGripReady)
            Guide=CanPick?TEXT("已停稳   ·   左键拿起"):TEXT("已停稳   ·   切窗保护中");
        if(CanPin)Controls=TEXT("Enter 固定    ");
        else if(Build.Reason!=TEXT("Moving") && !Build.LooseHint.IsEmpty())
        {
            if(CanPick)Main=Build.LooseHint;
            else if(Build.Reason==TEXT("Tilt") || Build.Reason==TEXT("Air") || Build.Reason==TEXT("NoSupport"))
                Main+=Build.Reason==TEXT("Tilt")?TEXT("   ·   偏斜"):TEXT("   ·   承托不足");
        }
    }
    if(!Paused)Controls+=Jam?TEXT("R 复位"):TEXT("右键还原    R 复位");
    // Long localized strings use a conservative upper bound on the width of
    // one ideograph. The text rectangle stays inside the painted background.
    auto Row=[&](int Index,const FString& Text,FLinearColor Ink,float Size)
    {
        if(Text.IsEmpty())return;
        float Units=0;
        for(const TCHAR C:Text)Units+=C==' '?.42f:C>127?1.f:.72f;
        Label(*Text,Ink,X,Top+23.f+27.f*Index,FMath::Min(Size,(Width-24.f)/FMath::Max(Units,1.f)));
    };
    Box(Panel,Left,Top,Width,Height);
    Box(Tone,Left,Top,4.f,Height);
    Box(Rule,Left+16,Top+36,Width-32,1);
    Row(0,Title,Soft,16);
    Row(1,Main,Safe?Green:Light,18);
    Row(2,Guide,Tone,20);
    Row(3,Controls,CanPin?Green:Light,17);
    if(!Build.Notice.IsEmpty())Row(4,Build.Notice,Accent,16);
    // Secondary information yields to the hand and the active command card.
    auto FreeStrip=[&](float PX,float Span)
    {
        return Covered(PX,Margin,Span,44,12)==0. &&
            Cover(FVector4(Left*S,Top*S,(Left+Width)*S,(Top+Height)*S),PX,Margin,Span,44,8)==0.;
    };
    const bool ShowMode=FreeStrip(Margin,236),ShowStock=FreeStrip(W-Margin-298,298);
    if(ShowMode)
    {
        Box(Panel,Margin,Margin,236,44);
        Label(TEXT("寝室   /   选择     0.0.13"),Light,Margin+118,Margin+22,18);
    }
    if(ShowStock)
    {
        Box(Panel,W-Margin-298,Margin,298,44);
        Label(*FString::Printf(TEXT("木材    %s"),*FStudyBuilder::Volume(Build.BalanceMM3)),Light,W-Margin-149,Margin+22,18);
    }
    Box(Panel,Mid-3,H*.5f-3,6,6);
    Box(FLinearColor::White,Mid-2,H*.5f-2,4,4);
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
    {
        auto Bounds=[](const FVector4& R)
        {
            if(R.Z<R.X)return FString(TEXT("-"));
            return FString::Printf(TEXT("%.3f,%.3f,%.3f,%.3f"),R.X,R.Y,R.Z,R.W);
        };
        const FString Lines=(Title+TEXT("|")+Main+TEXT("|")+Guide+TEXT("|")+Controls+TEXT("|")+Build.Notice).Replace(TEXT(" "),TEXT("_"));
        UE_LOG(LogTemp,Display,TEXT("CarryCard frame=%llu id=%d size=%d,%d body=%s mark=%s aim=%.2f,%.2f dock=%d panel=%.2f,%.2f,%.2f,%.2f mode=%d stock=%d held=%d pause=%d pick=%d pin=%d drop=%d jam=%d text=%s"),
            GFrameCounter,Build.LooseId,int(Canvas->ClipX),int(Canvas->ClipY),*Bounds(ItemBounds),*Bounds(GroundBounds),
            Mid*S,H*.5f*S,Chosen,Left*S,Top*S,(Left+Width)*S,(Top+Height)*S,int(ShowMode),int(ShowStock),int(Held),
            int(Paused),int(CanPick),int(CanPin),int(Drop),int(Jam),*Lines);
    }
    return;
}
