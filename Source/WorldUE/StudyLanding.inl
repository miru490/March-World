// Local, throwaway estimate. Never calls PinLayout or mutates the fixed graph.
// The shape sweep, not any ray, selects the first surface. Check its actual
// individual collision box (not an entire shelf batch) and its rim.
bool FStudyBuilder::ApproachesHome(const FBox& Swept) const
{
    const FVector D=Swept.GetSize()/MM;
    // Round outward for the whole corridor. The actual fixed test still uses exact nanometres.
    return BlocksHome(Swept,FIntVector(FMath::CeilToInt(D.X),FMath::CeilToInt(D.Y),FMath::CeilToInt(D.Z)));
}

FStudyBuilder::FLanding FStudyBuilder::TraceLanding(AStudyCharacter& Player,UBoxComponent* Box) const
{
    FLanding L;
    L.Frame=GFrameCounter;
    L.Id=LooseId;
    L.Center=L.Predicted=Box->GetComponentLocation();
    L.Rotation=Box->GetComponentQuat();
    L.Half=Box->GetScaledBoxExtent();
    const double Short=2.*L.Half.GetMin();
    FVector Axes[3]={L.Rotation.GetAxisX(),L.Rotation.GetAxisY(),L.Rotation.GetAxisZ()};
    FVector Snap[3]={FVector::ZeroVector,FVector::ZeroVector,FVector::ZeroVector};
    FIntVector Dims=FIntVector::ZeroValue;
    int32 Mask=0;
    for(int I=0;I<3;I++)
    {
        L.Extent+=Axes[I].GetAbs()*L.Half[I];
        const int J=FaceAxis(Axes[I]);
        if(Mask&(1<<J)){L.Line=TEXT("角度过大，落向不确定");return L;}
        Mask|=1<<J;
        Snap[I][J]=Axes[I][J]>0.?1.:-1.;
        Dims[J]=Parts.FindChecked(LooseId).Size[I];
    }
    if(FVector::DotProduct(FVector::CrossProduct(Snap[0],Snap[1]),Snap[2])<.99) return L;
    L.Upright=FQuat(FRotationMatrix::MakeFromXY(Snap[0],Snap[1]));
    L.Foot=FVector(Dims)*(.5*MM);
    L.Angle=L.Upright.AngularDistance(L.Rotation);
    for(int I=0;I<8;++I)
    {
        const FVector V=L.Half*FVector(I&1?1:-1,I&2?1:-1,I&4?1:-1);
        L.Offset=FMath::Max(L.Offset,(L.Upright.RotateVector(V)-L.Rotation.RotateVector(V)).Size());
    }
    UWorld* World=Player.GetWorld();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(StudyDrop),false,&Player);
    Query.AddIgnoredComponent(Box);
    FHitResult Hit;
    const FVector Down(0.,0.,-4000.*MM);
    if(!World->SweepSingleByChannel(Hit,L.Center,L.Center+Down,L.Rotation,ECC_Pawn,FCollisionShape::MakeBox(L.Half),Query))return L;
    auto* DeckComponent=Hit.GetComponent();
    if(!DeckComponent || Hit.ImpactNormal.Z<.999 || Hit.bStartPenetrating)return L;
    if(DeckComponent->ComponentHasTag(TEXT("KeyCap")) || DeckComponent->ComponentHasTag(TEXT("KeyCase")))
    {
        L.Risk=TEXT("Key");
        L.Line=TEXT("键盘上方 · 松手后按实际接触触发");
        return L;
    }
    const int32 BaseId=Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(DeckComponent));
    if(BaseId)
    {
        const FPart* Fixed=Parts.Find(BaseId);
        if(!Fixed || Mobile(BaseId) || Fixed->Body.Get()!=DeckComponent ||
           FMath::Abs(Hit.ImpactPoint.Z-Fixed->Box.Max.Z)>.01*MM)return L;
        L.Base=Fixed->Box;
    }
    else if(!RoomBox(DeckComponent,Hit.Item,L.Base,Hit.ImpactPoint))return L;
    L.Surface=DeckComponent;
    L.Support=BaseId;
    L.Item=Hit.Item;
    L.Gap=L.Center.Z-L.Extent.Z-L.Base.Max.Z;
    if(L.Gap<-.001*MM)return L;
    L.Plane=true;
    L.Predicted.Z=L.Base.Max.Z+L.Extent.Z;
    const FString SurfaceName=L.Support?FString::Printf(TEXT("#%d"),L.Support):
        L.Base.Max.Z<.01*MM ? TEXT("地面") : TEXT("室内台面");
    const FString Estimate=TEXT("预计落在 ")+SurfaceName+TEXT(" 上");
    auto Risk=[&](const TCHAR* ReasonText)
    {
        L.Line=TEXT("落点不确定   ·   ")+FString(ReasonText);return L;
    };
    const FBox Footprint=FBox::BuildAABB(L.Predicted,L.Extent);
    if(BlocksHome(Footprint,Dims))return Risk(TEXT("出生区域，请移开"));
    if(Footprint.Min.Z<-.001*MM || Footprint.Max.Z>2900.*MM ||
        FMath::Abs(Footprint.GetCenter().X)+L.Extent.X>3000.*MM ||
        FMath::Abs(Footprint.GetCenter().Y)+L.Extent.Y>1500.*MM)return Risk(TEXT("靠近寝室边界，无法判断"));
    if(IntersectsPlayer(Player,Footprint))return Risk(TEXT("离人物太近，请让开"));
    if(L.Angle>FMath::DegreesToRadians(4.))return Risk(TEXT("倾斜较大，可能翻转"));
    if(L.Gap>Short*.6)return Risk(TEXT("落差大，先低头靠近台面"));
    if(Reason==TEXT("Sight") || Reason==TEXT("Player"))return Risk(TEXT("视线或人物阻挡，请挪开"));
    const double Pad=FMath::Min(.5*MM,.02*Short);
    bool Fits=true,Over=true;
    for(int I=0;I<2;++I)
    {
        const double Lo=L.Base.Min[I]+L.Foot[I]+Pad;
        const double Hi=L.Base.Max[I]-L.Foot[I]-Pad;
        if(Lo>Hi)Fits=false;
        if(L.Center[I]<L.Base.Min[I] || L.Center[I]>L.Base.Max[I])Over=false;
        L.Shift[I]=FMath::Clamp(L.Center[I],FMath::Min(Lo,Hi),FMath::Max(Lo,Hi))-L.Center[I];
    }
    // A broad tool radius cannot see through a narrow slot. Include a real
    // near-side clearance test, raised above the contacted plane.
    const FVector Raised=L.Predicted+FVector(0,0,.002*MM);
    const auto Clearance=FCollisionShape::MakeBox(L.Extent+FVector(Pad,Pad,0.));
    // Decorations respond on Visibility only. Use the same two channels as
    // ValidateLayout. This is a veto, never evidence of vertical support.
    L.Room=!World->OverlapBlockingTestByChannel(Raised,FQuat::Identity,ECC_Pawn,Clearance,Query) &&
        !World->OverlapBlockingTestByChannel(Raised,FQuat::Identity,ECC_Visibility,Clearance,Query);
    if(!L.Room)return Risk(TEXT("紧邻障碍，横移留出空隙"));
    const bool HeldAgainstWall=Reason==TEXT("Block") && L.Gap>.02*MM;
    if(HeldAgainstWall)return Risk(TEXT("手持路径受阻，请绕开"));
    // A room component's bounding rectangle can enclose a bevel or hole.
    // Test both the assisted target and the unassisted preview against the
    // actual top patches. This does not veto a manual physical drop.
    const FBox DropBounds=FBox::BuildAABB(L.Predicted+L.Shift,L.Foot);
    L.CanSettle=Fits && Over && !BlocksHome(DropBounds,Dims) &&
        (BaseId || FStudyFlight::CoversTop(DeckComponent,DropBounds,L.Base.Max.Z));
    const bool Inside=Footprint.Min.X>=L.Base.Min.X && Footprint.Max.X<=L.Base.Max.X &&
        Footprint.Min.Y>=L.Base.Min.Y && Footprint.Max.Y<=L.Base.Max.Y;
    if(!Inside || !L.Shift.IsNearlyZero(.0001*MM))
    {
        L.Risk=TEXT("Edge");
        const FVector Ahead=FRotator(0.,Player.GetControlRotation().Yaw,0.).Vector();
        const double A=FVector::DotProduct(Ahead,L.Shift);
        const double B=FVector::DotProduct(FVector::CrossProduct(FVector::UpVector,Ahead),L.Shift);
        const TCHAR* Advice=!Fits?TEXT("换到更宽的台面"):FMath::Abs(A)>FMath::Abs(B)?
            (A>0.?TEXT("向前一点"):TEXT("向后一点")):(B>0.?TEXT("向右一点"):TEXT("向左一点"));
        L.Line=Estimate+TEXT("   ·   靠边，")+Advice;
        return L;
    }
    if(!BaseId && !FStudyFlight::CoversTop(DeckComponent,Footprint,L.Base.Max.Z))
        return Risk(TEXT("接近边缘或空隙，请移向平面中央"));
    if(L.Offset>FMath::Min(.1*MM,.02*Short))return Risk(TEXT("木件偏斜，落稳后需复查"));
    if(L.Gap>.35*Short)return Risk(TEXT("落差偏大，请再低一点"));
    L.Risk=TEXT("Safe");
    L.Line=Estimate+TEXT("   ·   预计可稳放");
    return L;
}
