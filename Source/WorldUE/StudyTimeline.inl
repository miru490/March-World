// One in-memory timeline of immutable DORM snapshots. No actor pointers,
// scratch previews or library slots. The history is never serialized.
void FStudyBuilder::HistoryTrace(const TCHAR* Action,const FString& Result,int32 Effect,int32 To) const
{
    int64 Bytes=Journal.GetAllocatedSize();
    for(const auto& Step:Journal) Bytes+=Step.Logical.GetAllocatedSize()+Step.Title.GetAllocatedSize();
    UE_LOG(LogTemp,Display,TEXT("HistoryEvent action=%s result=%s cursor=%d depth=%d bytes=%lld seq=%lld next=%d nextgroup=%d stock=%lld pieces=%d affected=%d target=%d removed=%lld remaining=%lld"),
        Action,*Result,Cursor,FMath::Max(0,Journal.Num()-1),Bytes,Sequence,NextId,NextGroup,BalanceMM3,Count,Effect,To,
        int64(Removed),SceneRates::P-SceneRates::Credit(Removed));
}

FString FStudyBuilder::NextEdit(bool Redo) const
{
    if(Redo?Cursor+1>=Journal.Num():Cursor<=0)return TEXT("空");
    const auto& Item=Journal[Cursor+int(Redo)];
    return FString::Printf(TEXT("%s %d 件"),*Item.Title,Item.Affected);
}

void FStudyBuilder::SealHistory()
{
    const int32 To=PendingCursor;
    const TCHAR* Action=HistoryIntent();
    if(!bDirty)
    {
        if(To>=0) Cursor=To;
        else
        {
            Journal.SetNum(Cursor+1,EAllowShrinking::No);
            Journal.Add(FVersion{CommittedBytes,PendingTitle,PendingCount});
            ++Cursor;
            if(Cursor>32)
            {
                Journal.RemoveAt(0,1,EAllowShrinking::No);
                --Cursor;
            }
        }
    }
    HistoryTrace(Action,bDirty?TEXT("Pending"):TEXT("Saved"),PendingCount,To);
    if(!bDirty)
    {
        PendingCursor=-1;
        PendingTitle.Reset();
        PendingCount=0;
    }
}

bool FStudyBuilder::SwitchWorld(AStudyCharacter& Player,int32 Index,FString& Error)
{
    using namespace StudyStore;
    if(!Journal.IsValidIndex(Index)) { Error=TEXT("Empty");return false; }
    if(!SceneOK(Player)) { Error=TEXT("Scene");return false; }
    const auto& Data=Journal[Index].Logical;
    FSnapshot State;
    // First entry of a fresh world precedes the first physical file.
    // Nothing taken, nothing built, no stock. Allocators never roll back.
    if(Data.IsEmpty()) State.World=WorldId;
    else if(!Decode(Data,MaxPieces,State,Error)) return false;
    if(State.World!=WorldId) { Error=TEXT("World");return false; }
    if(State.NextLink>NextLink||State.Next>NextId || State.NextGroup>NextGroup){Error=TEXT("HighWater");return false;}
    TMap<int32,FPart> Layout;
    Layout.Reserve(State.Pieces.Num());
    for(const FPiece& P:State.Pieces)
    {
        if(P.Gallery!=Player.bHarbor)continue;
        auto& Item=Layout.Add(P.Id);
        Item.Group=P.Group;
        Item.Size=P.Size;
        Item.VolumeMM3=int64(P.Size.X)*P.Size.Y*P.Size.Z;
        Item.Box=FBox::BuildAABB(P.Center,FVector(P.Size)*(.5*UnitsPerMM));
        if(const FPart* Old=Parts.Find(P.Id))
            if(Old->Size==P.Size && Old->Box.GetCenter().Equals(P.Center,.00000051*UnitsPerMM))
                Item.Body=Old->Body;
    }
    for(const auto& Pair:Parts)
    {
        const auto* Future=Layout.Find(Pair.Key);
        if(Pair.Value.Body.Get()==Player.GetMovementBaseObject() && (!Future || !Future->Body.IsValid()))
        {Error=TEXT("Standing");return false;}
    }
    // Existing canonical timber boxes are the unmounted stock positions.
    // When only the connections or free poses change, test the poses that
    // are actually going to be restored, not a parked source against a
    // conductor that has moved away with its carrier.
    if(!Player.bHarbor&&Axes()==State.Links&&Layout.Num()==Parts.Num()&&State.Stock==BalanceMM3&&
       State.Removed==Removed&&(State.Rig.Nodes.Num()||FrameMembers.Num()||CrossPins.Num()))
    {
        auto Current=FrameState(false);
        bool Same=true;
        for(const auto& Pair:Layout)if(!Parts.Contains(Pair.Key)||!Pair.Value.Body.IsValid()||
            Parts.FindChecked(Pair.Key).Body!=Pair.Value.Body||Parts.FindChecked(Pair.Key).Group!=Pair.Value.Group)Same=false;
        if(Same&&Current.Pack()!=State.Rig.Pack())
        {
            TSet<int> Affected;
            for(const auto& Row:State.Rig.Nodes)Affected.Add(Row.Id);
            for(const auto& Row:Current.Nodes)Affected.Add(Row.Id);
            FCollisionQueryParams Query(SCENE_QUERY_STAT(AssemblyRestore),false,nullptr);
            for(int Id:Affected)
            {
                auto* Part=Parts.Find(Id);
                if(!Part||!Part->Body.IsValid()){Error=TEXT("FrameBody");return false;}
                Query.AddIgnoredActor(Part->Body->GetOwner());
            }
            if(Player.UI)Player.UI->Power.ExcludeCarried(Affected,Query);
            auto* World=Player.GetWorld();
            for(int Id:Affected)
            {
                const auto& Item=Parts.FindChecked(Id);
                const auto* To=State.Rig.Nodes.FindByPredicate([&](const auto& R){return R.Id==Id;});
                const auto* Base=OnBoard(Id);
                if(!To&&Base)continue;
                const FVector Point=To?To->Center*UnitsPerMM:Item.Box.GetCenter();
                const FQuat Q=To?To->Rotation:FQuat::Identity;
                auto IsBlocked=[&](FVector Where,FVector Half,FQuat Orientation)
                {
                    return World->OverlapBlockingTestByChannel(Where,Orientation,ECC_Pawn,
                        FCollisionShape::MakeBox((Half-FVector(.12*UnitsPerMM)).ComponentMax(FVector(.001))),Query);
                };
                if(IsBlocked(Point,Item.Body->GetScaledBoxExtent(),Q)){Error=TEXT("AxisOverlap");return false;}
                if(Base)for(const auto& C:Base->Installed.Mounts)
                {
                    const auto& X=Base->Installed;
                    const auto D=Parts.FindChecked(C.Id).Size;
                    const auto Frame=Q*X.Frame();
                    if(IsBlocked(Point+Frame.RotateVector(C.At(X.Blank(Item.Size).Z,D.Z))*UnitsPerMM,
                        FVector(D)*(.5*UnitsPerMM),Frame*C.Rotation())){Error=TEXT("AxisOverlap");return false;}
                }
            }
            if(ApplyFrame(Player,State.Rig,Error))return true;
            FString Restore;ApplyFrame(Player,Current,Restore);return false;
        }
    }


    for(const auto& Pair:Layout)
        if(!Pair.Value.Body.IsValid()&&TouchesPlayer(Player,Pair.Value.Box)) {Error=TEXT("Player");return false;}
    if(!ValidateScene(Player,Layout,State.Removed,true,Error))return false;
    if(!Player.bHarbor)for(const auto& Link:State.Links)
        if(!MountCompatible(Layout,Link)){Error=TEXT("AxisLayout");return false;}
    TArray<int32> LocalFree;Released.GetKeys(LocalFree);
    for(int32 Id:LocalFree)
        if(!Layout.Contains(Id)||Layout.FindChecked(Id).Body!=Parts.FindChecked(Id).Body||Layout.FindChecked(Id).Group)
        {Error=TEXT("ActivePiece");return false;}
    if(!StableGraph(Layout,Player.bHarbor?TArray<FWoodAxis>{}:State.Links,LocalFree))
    {Error=TEXT("MovingSupport");return false;}
    if(Axes()!=State.Links)
    {
        // Installing, changing or removing a hinge is its own journal edit.
        // Never run a second topology/identity change under a hinge change.
        if(Player.bHarbor||!PivotTool||Layout.Num()!=Parts.Num()||State.Stock!=BalanceMM3||State.Removed!=Removed)
        {Error=TEXT("AxisIdentity");return false;}
        for(const auto& Pair:Layout)
        {
            const auto* Old=Parts.Find(Pair.Key);
            if(!Old||!Pair.Value.Body.IsValid()||Pair.Value.Body!=Old->Body||Old->Group!=Pair.Value.Group)
            {Error=TEXT("AxisMember");return false;}
        }
        if(!SyncHinges(Player,State.Links,Error))return false;
        DropEdges();EndPreview();Selection.Reset();Target.Reset();Notice.Reset();
        return true;
    }
    if(!Hinges.IsEmpty()||!Released.IsEmpty())
    {
        for(const auto& Pair:Layout)
        {
            if(Pair.Value.Body.IsValid())continue;
            if(BusyWood(Pair.Key)||!ClearLive(Pair.Value.Box))
            {Error=TEXT("AxisOverlap");return false;}
        }
    }
    auto* World=Player.GetWorld();
    auto* Mode=World->GetAuthGameMode<AStudyGameMode>();
    if(!Mode){Error=TEXT("Scene");return false;}
    TArray<UBoxComponent*> Staged;
    auto Retire=[](UBoxComponent* C)
    {
        auto* A=C->GetOwner();
        A->SetActorEnableCollision(false);
        A->SetActorHiddenInGame(true);
        A->Destroy();
    };
    const bool Forced=false;
    for(auto& Pair:Layout)
    {
        auto& Piece=Pair.Value;
        if(Piece.Body.IsValid()) continue;
        const auto& Shape=Piece.Box;
        UBoxComponent* Body=StudyWood::Create(World,Mode->WoodMesh(),Mode->WoodMaterial(),Shape.GetCenter(),Shape.GetSize(),Pair.Key);
        if(IsValid(Body)) Staged.Add(Body);
        if(!IsValid(Body) || !Body->IsRegistered() || !Body->IsCollisionEnabled() ||
           Body->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block ||
           Body->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block ||
           !Body->GetComponentLocation().Equals(Shape.GetCenter(),.0001*UnitsPerMM) ||
           !(Body->GetScaledBoxExtent()*2.).Equals(Shape.GetSize(),.001*UnitsPerMM) || Forced)
        {
            for(auto* Extra:Staged)Retire(Extra);
            Error=TEXT("CreateFailed");
            UE_LOG(LogTemp,Display,TEXT("HistoryRollback injected=%d retired=%d original=%d ids=%d"),int(Forced),Staged.Num(),Count,Ids.Num());
            Audit();return false;
        }
        Piece.Body=Body;
    }
    // Only here is the old, validated world retired. All changes are synchronous.
    ApplyScene(Player,State.Removed);
    if(bReadOnly || Removed!=State.Removed)
    {
        for(auto* Extra:Staged)Retire(Extra);
        Error=TEXT("Scene");
        return false;
    }
    DropEdges();
    EndPreview();
    Selection.Reset();
    for(const auto& Pair:Parts)
    {
        const auto* Same=Layout.Find(Pair.Key);
        if(!Same || Same->Body!=Pair.Value.Body){WakeNear(Pair.Value.Box,Pair.Key);Retire(Pair.Value.Body.Get());}
    }
    Parts=MoveTemp(Layout);
    Ids.Reset();
    for(const auto& Pair:Parts)Ids.Add(TWeakObjectPtr<UPrimitiveComponent>(Pair.Value.Body.Get()),Pair.Key);
    Count=Parts.Num();
    BalanceMM3=State.Stock;
    // Never replay State.Keyboard here. Undo/redo changes wood and reclaimed
    // units only. Commit() takes a fresh copy of the live keyboard state.
    CheckedId=TargetId=0;
    Target.Reset();Notice.Reset();
    Audit();
    return true;
}

void FStudyBuilder::Recall(AStudyCharacter& Player,bool Redo)
{
    ClearScenePreview();
    const double T=FPlatformTime::Seconds();
    const int32 To=Cursor+(Redo?1:-1);
    const TCHAR* Action=Redo?TEXT("Redo"):TEXT("Undo");
    auto Reject=[&](const FString& Code,const TCHAR* Detail){
        HistoryTrace(Action,Code,0,To);
        Message(Detail);
    };
    if(bDirty)return Reject(TEXT("Dirty"),TEXT("未保存，请先按 F5 重试"));
    if(!Leased() || bReadOnly)return Reject(TEXT("ReadOnly"),TEXT("只读寝室不能撤销或重做"));
    if(IsLoose() || bNumber || bMeasuring || bMoving || Aligning() || PlanSlot || bExitPrompt || Prompt!=EPrompt::Idle)
        return Reject(TEXT("Busy"),TEXT("请先完成或取消当前操作"));
    if(!Journal.IsValidIndex(To))return Reject(TEXT("Empty"),Redo?TEXT("没有可重做的步骤"):TEXT("没有可撤销的步骤"));
    FString Error;
    if(!SwitchWorld(Player,To,Error))
        return Reject(Error,(Error==TEXT("Standing") || Error==TEXT("Underfoot"))?TEXT("会移除脚下支撑，请走开"):
            Error==TEXT("Player")?TEXT("恢复位置有人，请先让开"):
            Error==TEXT("ActivePiece")?TEXT("本次撤销会替换散木，请先复固或还原相关木件"):
            Error==TEXT("MovingSupport")?TEXT("本次撤销将失去固定支撑，请先复固底座"):
            Error==TEXT("AxisOverlap")?TEXT("活动木件占用恢复位置，请先移开"):
            Error==TEXT("AxisScene")?TEXT("家具原位与门板或轴座相交，转开门板后重试"):TEXT("无法安全切换，原作品不变"));
    const auto Title=NextEdit(Redo);
    PendingCursor=To;
    Commit(Player,*Journal[FMath::Max(Cursor,To)].Title,Journal[FMath::Max(Cursor,To)].Affected);
    Message((Redo?FString(TEXT("重做  ")):FString(TEXT("撤销  ")))+Title);
    if(bActive)Update(Player,0);
    UE_LOG(LogTemp,Display,TEXT("HistoryTiming action=%s totalMs=%.6f count=%d"),Action,(FPlatformTime::Seconds()-T)*1000.,Count);
}
bool FStudyBuilder::Abandon(AStudyCharacter& Player)
{
    // Discard is distinct from undo. The most recent durable typing commit
    // may be later than the current wood cursor's own snapshot.
    FString Error;
    StudyStore::FSnapshot Durable;
    if(!CommittedBytes.IsEmpty() && !StudyStore::Decode(CommittedBytes,MaxPieces,Durable,Error))
    {
        HistoryTrace(TEXT("Discard"),Error,0,Cursor);
        return false;
    }
    if(!SwitchWorld(Player,Cursor,Error))
    {
        HistoryTrace(TEXT("Discard"),Error,0,Cursor);
        Message(TEXT("恢复受阻，仍有未保存的修改"));
        return false;
    }
    Typing=FStudyTyping();
    static_cast<FStudyTypedLine&>(Typing)=Durable.Keyboard;
    bDirty=false;
    PendingCursor=-1;
    PendingTitle.Reset();
    PendingCount=0;
    HistoryTrace(TEXT("Discard"),TEXT("Restored"),0,Cursor);
    TraceState(Player,TEXT("Discard"));
    return true;
}
