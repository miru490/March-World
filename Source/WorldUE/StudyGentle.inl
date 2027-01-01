// Full-size conservative sweep. Every point of a rotating prism stays
// within the initial prism expanded by its maximum corner arc. A second
// sweep along the camera cone encloses every intermediate centre sightline.
bool FStudyBuilder::ClearArc(AStudyCharacter& Player,UBoxComponent* Body,FVector A,FQuat QA,FVector B,FQuat QB) const
{
    using namespace StudyHand;
    const FVector H=Body->GetScaledBoxExtent();
    const double Margin=H.Size()*QA.AngularDistance(QB);
    const FVector Envelope=H+FVector(Margin);
    const FVector Cap=Player.GetActorLocation();
    if(Far(A-Eye,QA,Envelope)>ReachMM*U || Far(B-Eye,QA,Envelope)>ReachMM*U ||
       SweepPerson(A-Cap,B-Cap,QA,Envelope,*Player.GetCapsuleComponent())<.001*U)return false;
    const FVector Ext=QA.GetAxisX().GetAbs()*Envelope.X+QA.GetAxisY().GetAbs()*Envelope.Y+QA.GetAxisZ().GetAbs()*Envelope.Z;
    const FBox Swept(A.ComponentMin(B)-Ext,A.ComponentMax(B)+Ext);
    if(ApproachesHome(Swept) || Swept.Min.Z<0. || Swept.Max.Z>2900.*U ||
        Swept.Max.X>3000.*U || Swept.Min.X< -3000.*U ||
        Swept.Max.Y>1500.*U || Swept.Min.Y< -1500.*U)return false;
    UWorld* World=Player.GetWorld();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(AssistPath),false,&Player);
    Query.AddIgnoredComponent(Body);
    const auto Solid=FCollisionShape::MakeBox(Envelope);
    if(World->OverlapBlockingTestByChannel(A,QA,ECC_Pawn,Solid,Query) ||
       World->OverlapBlockingTestByChannel(B,QA,ECC_Pawn,Solid,Query) ||
       World->SweepTestByChannel(A,B,QA,ECC_Pawn,Solid,Query) ||
       World->OverlapBlockingTestByChannel(A,QA,ECC_Visibility,Solid,Query) ||
       World->OverlapBlockingTestByChannel(B,QA,ECC_Visibility,Solid,Query) ||
       World->SweepTestByChannel(A,B,QA,ECC_Visibility,Solid,Query))return false;
    const double R=FVector::Distance(A,B)*.5;
    if(R>.0001*U && World->SweepTestByChannel(Eye,(A+B)*.5,FQuat::Identity,ECC_Visibility,
        FCollisionShape::MakeSphere(R),Query))return false;
    return !World->LineTraceTestByChannel(Eye,B,ECC_Visibility,Query);
}

bool FStudyBuilder::SameIntent(FVector Goal) const
{
    return SetDown.Id==LooseId && SetDown.Surface.IsValid() &&
        (Goal-SetDown.Intent).Size()<.0003*ReachMM*StudyHand::U &&
        (Forward-SetDown.Direction).Size()<.0015 && !bCarryPaused && !bExitPrompt;
}

void FStudyBuilder::TrySetDown(AStudyCharacter& Player,UBoxComponent* Body,const FVector& Goal)
{
    using namespace StudyHand;
    auto& A=SetDown;
    auto& L=Landing;
    const bool On=!(!GentleEnabled);
    const double Short=L.Half.GetMin()*2.;
    const double Range=ReachMM*U;
    const double DownCap=FMath::Min(.30*Short,.04*Range);
    const double RimCap=FMath::Min(.25*Short,.025*Range);
    const double TurnCap=FMath::Min(.09*Short,.01*Range);
    const double Skin=FMath::Min(.03*U,.004*Short);
    auto Stop=[&](const TCHAR* Code)
    {
        if(A.Locked || (Recording() && A.Id))
        {
            if(Recording())UE_LOG(LogTemp,Display,TEXT("GentleEnd frame=%llu id=%d reason=%s dwell=%.8f"),GFrameCounter,LooseId,Code,A.Stayed);
        }
        A=FSetDown();
    };
    if(!On || !L.CanSettle || Forward.Z>-.18 || !L.Surface.IsValid() || Reason==TEXT("Player") ||
        L.Gap>DownCap || L.Shift.Size()>RimCap || L.Offset>TurnCap || L.Angle>FMath::DegreesToRadians(3.))
        return Stop(TEXT("Limits"));
    if(A.Id && (!SameIntent(Goal) || L.Surface!=A.Surface || L.Item!=A.Item))Stop(TEXT("Change"));
    const FVector Finish(L.Center.X+L.Shift.X,L.Center.Y+L.Shift.Y,L.Base.Max.Z+L.Foot.Z+FMath::Min(Skin,FMath::Max(0.,L.Gap)));
    if(L.Center.Z<Finish.Z-.00001*U || L.Center.Z-Finish.Z>DownCap)return Stop(TEXT("Vertical"));
    FCollisionQueryParams Sight(SCENE_QUERY_STAT(DeckSight),false,&Player);
    Sight.AddIgnoredComponent(Body);
    if(Player.GetWorld()->LineTraceTestByChannel(Eye,FVector(Finish.X,Finish.Y,L.Base.Max.Z+.002*U),ECC_Visibility,Sight))
        return Stop(TEXT("Hidden"));
    if(!A.Id)
    {
        A.Id=LooseId; A.Intent=Goal; A.Direction=Forward; A.Surface=L.Surface; A.Item=L.Item;
        A.Start=L.Center; A.From=L.Rotation; A.End=Finish; A.To=L.Upright;
        A.Time=FPlatformTime::Seconds(); A.Stamp=GFrameCounter;
    }
    double DeltaTime=0.;
    if(A.Stamp!=GFrameCounter)
    {
        A.Stamp=GFrameCounter;
        const double Now=FPlatformTime::Seconds();
        DeltaTime=FMath::Clamp(Now-A.Time,0.,.07);
        A.Time=Now;
        A.Samples++;
        A.Stayed+=DeltaTime;
    }
    if(!A.Locked)
    {
        if((L.Center-A.Start).Size()>.0003*Range || L.Rotation.AngularDistance(A.From)>.0001)return Stop(TEXT("Shifting"));
        L.Phase=TEXT("Dwell");
        LooseHint=TEXT("保持低位，稍候可轻放    /    左键自由松手");
        if(A.Stayed<.20 || A.Samples<4)return;
        A.Locked=true;
        A.Start=L.Center; A.From=L.Rotation; A.End=Finish;
        const FVector Level(A.End.X,A.End.Y,A.Start.Z);
        if(!ClearArc(Player,Body,A.Start,A.From,Level,A.To) || !ClearArc(Player,Body,Level,A.To,A.End,A.To))
        {
            LooseHint=TEXT("对齐路径受阻，请稍微抬起或挪开");
            return Stop(TEXT("Blocked"));
        }
        DeltaTime=0.;
    }
    if(A.Progress<1.)
    {
        A.Progress=FMath::Min(1.,A.Progress+DeltaTime/.19);
        const double TurnAlpha=FMath::Min(1.,A.Progress*3.);
        const double Lower=FMath::Clamp((A.Progress-1./3.)*1.5,0.,1.);
        FVector To=FMath::Lerp(A.Start,A.End,TurnAlpha);
        To.Z=FMath::Lerp(A.Start.Z,A.End.Z,Lower);
        const FQuat Q=FQuat::Slerp(A.From,A.To,TurnAlpha).GetNormalized();
        if(!ClearArc(Player,Body,L.Center,L.Rotation,To,Q))return Stop(TEXT("Recheck"));
        Body->SetWorldLocationAndRotation(To,Q,false,nullptr,ETeleportType::TeleportPhysics);
        HandRotation=Body->GetComponentQuat();
        L=TraceLanding(Player,Body);
    }
    if(!L.CanSettle || L.Surface!=A.Surface || L.Item!=A.Item)return Stop(TEXT("Surface"));
    L.Aligned=A.Progress>=1. && L.Center.Equals(A.End,.0001*U) &&
        L.Rotation.AngularDistance(A.To)<.00001 && L.Risk==TEXT("Safe");
    L.Phase=L.Aligned?TEXT("Aligned"):TEXT("Aligning");
    LooseHint=L.Aligned?TEXT("已对齐，左键松手"):TEXT("轻放对齐中");
    if(Recording())
        UE_LOG(LogTemp,Display,TEXT("Gentle frame=%llu id=%d dwell=%.9f samples=%d t=%.8f start=%s finish=%s actual=%s support=%d zCap=%.9f xyCap=%.9f turnCap=%.9f delta=%.9f arc=%.9f"),
            GFrameCounter,LooseId,A.Stayed,A.Samples,A.Progress,*V(A.Start),*V(A.End),*V(L.Center),L.Support,DownCap/U,RimCap/U,TurnCap/U,DeltaTime,A.From.AngularDistance(A.To));
}
