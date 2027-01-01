bool FStudyBuilder::SceneOK(const AStudyCharacter& Player) const
{
    const auto* S=FDormScene::Get(Player.GetWorld());
    if(Player.bHarbor)return Player.bGalleryOK;
    return S && S->bReady && S->Gone==Removed && DormSurface::Index().Good && S->Intact();
}

void FStudyBuilder::ClearWarning()
{
    for(auto& Item:WarningPaint)if(auto* Mat=Item.Key.Get())Mat->SetVectorParameterValue(TEXT("Color"),Item.Value);
    WarningPaint.Reset();
    ErrorHit.Reset();
}
void FStudyBuilder::ShowRejected(int32 Id)
{
    ClearWarning();
    ErrorHit=SceneHit;
    if(const auto* P=Parts.Find(Id); P && P->Body.IsValid())
    {
        // Both the continuous ash surface and the ISM gallery strips are
        // immediate render children of the authenticated timber collider.
        TInlineComponentArray<UStaticMeshComponent*> AllMeshes(P->Body->GetOwner());
        for(auto* Mesh:AllMeshes)
        {
            if(Mesh->GetAttachParent()!=P->Body.Get())continue;
            if(auto* Mat=Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)))
            {
                WarningPaint.Emplace(Mat,Mat->K2_GetVectorParameterValue(TEXT("Color")));
                Mat->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f,.055f,.015f));
            }
        }
    }
    UE_LOG(LogTemp,Display,TEXT("DormRefusal hit=%s board=%d highlighted=%d"),*ErrorHit,Id,WarningPaint.Num());
}
void FStudyBuilder::ClearScenePreview()
{
    if(ScenePick)
    {
        if(auto* S=FDormScene::Get(DormWorld.Get()))S->Highlight(0);
        UE_LOG(LogTemp,Display,TEXT("DormCancel frame=%llu hit=%s mask=%lld seq=%lld"),GFrameCounter,*PickHit,int64(ScenePick),Sequence);
    }
    bWholeChair=false;WholeIndex=-1;
    ScenePick=0;
    PickHit.Reset();
    SceneHint.Reset();
}

bool FStudyBuilder::ValidateScene(AStudyCharacter& Player,TMap<int32,FPart>& Layout,uint64 Next,
    bool History,FString& Error) const
{
    if(!SceneOK(Player) || !SceneRates::Valid(Next)){Error=TEXT("Scene");return false;}
    if(History && !Player.bHarbor)
    {
        if((Removed&~Next) && DormSurface::RestoresInto(Player,Removed&~Next)){Error=TEXT("Player");return false;}
        // Check only the scene units the history operation actually brings
        // back. A clear edit elsewhere in the room must remain undoable.
        const uint64 ComingBack=Removed&~Next;
        if(ComingBack)for(const auto& Mount:Axes())
        {
            const auto& Piece=Parts.FindChecked(Mount.Board);
            if(!Piece.Body.IsValid()){Error=TEXT("AxisScene");return false;}
            const FTransform Pose=Piece.Body->GetComponentTransform();
            FWoodBearingKit Metal;
            if(Mount.Assembly&&!Metal.Layout(Mount,Parts.FindChecked(Mount.Post).Box,Piece.Box))
            {Error=TEXT("AxisScene");return false;}
            for(const auto& Sheet:DormSurface::Index().All)
            {
                if(!(Sheet.Bit&ComingBack))continue;
                auto Cuts=[&](const FBox& Original,bool Live)
                {
                    const FVector C=Live?Pose.TransformPosition(Original.GetCenter()-Piece.Box.GetCenter()):Original.GetCenter();
                    const FTransform T(Live?Pose.GetRotation():FQuat::Identity,C/MM);
                    const FBox Local=FBox::BuildAABB(FVector::ZeroVector,Original.GetExtent()/MM-FVector(.01));
                    if(!Sheet.Bounds.Intersect(Local.TransformBy(T)))return false;
                    for(const auto& Face:Sheet.Faces)
                    {
                        DormSurface::FFace Relative{};
                        for(int I=0;I<3;++I)Relative.V[I]=T.InverseTransformPosition(Face.V[I]);
                        if(DormSurface::Cuts(Relative,Local))return true;
                    }
                    return DormSurface::Inside(Sheet,T.GetLocation());
                };
                // ValidateLayout checks the closed board separately. Inspect
                // its actual oriented body and both poses of the hardware.
                bool Blocked=Cuts(Piece.Box,true);
                for(const auto& Part:Metal.Moving)Blocked|=Cuts(Part.Bounds,true)||Cuts(Part.Bounds,false);
                for(const auto& Part:Metal.Seats)Blocked|=Cuts(Part.Bounds,false);
                if(Mount.Pin)Blocked|=Cuts(FBox::BuildAABB(Metal.Pin,FVector(Metal.Radius,Metal.Radius,Metal.ShaftHalf)),false);
                if(Blocked){Error=TEXT("AxisScene");return false;}
            }
        }
        const auto* S=FDormScene::Get(Player.GetWorld());
        const auto* Floor=S->Find(Player.GetCharacterMovement()->CurrentFloor.HitResult.GetComponent());
        if(Floor && Floor->Unit>=0 && (Next&(1ULL<<Floor->Unit))){Error=TEXT("Standing");return false;}
    }
    return ValidateLayout(Player,Layout,Error,nullptr,Next);
}

void FStudyBuilder::ApplyScene(AStudyCharacter& Player,uint64 Next)
{
    ClearScenePreview();
    if(Player.bHarbor){Removed=Next;CheckedId=0;bPlanFresh=bPreviewFresh=false;return;}
    auto* S=FDormScene::Get(Player.GetWorld());
    if(!S || !S->Apply(Next))
    {
        bReadOnly=true;
        SaveMessage=TEXT("场景登记异常，停止写入");
        UE_LOG(LogTemp,Error,TEXT("DormApply failed mask=%lld"),int64(Next));
        FPlatformMisc::RequestExit(false);
        return;
    }
    Removed=Next;
    CheckedId=0;
    bPlanFresh=bPreviewFresh=false;
}

void FStudyBuilder::SeeScene(AStudyCharacter& Player,UPrimitiveComponent* Hit)
{
    if(Player.bHarbor)
    {
        const auto* Actor=Hit?Hit->GetOwner():nullptr;
        if(Actor && Actor->Tags.Num()>=2)
        {
            const FName Role=Actor->Tags[0];
            Target=(Role==TEXT("Deck")||Role==TEXT("Carpet"))?TEXT("地板   ·   可建造"):Role==TEXT("Tabletop")?TEXT("书桌   ·   裸木面可建造"):
                Role==TEXT("Paper")?TEXT("未完的画稿   ·   保留"):Role==TEXT("Pencil")?TEXT("铅笔   ·   保留"):Role==TEXT("Portrait")?TEXT("昨日的寝室"):TEXT("书房陈设   ·   保留");
        }
        return;
    }
    const auto* Scene=FDormScene::Get(Player.GetWorld());
    const auto* Row=Scene?Scene->Find(Hit):nullptr;
    if(!Row)
    {
        if(Hit && (Hit->ComponentHasTag(TEXT("KeyCap")) || Hit->ComponentHasTag(TEXT("KeyCase"))))
        {
            SceneHit=Hit->ComponentHasTag(TEXT("KeyCap")) ? TEXT("KeyCap") : TEXT("KeyCase");
            Target=TEXT("实体键盘    ·    本轮保留");
        }
        return;
    }
    SceneHit=Row->Id;
    const int32 I=Row->Unit;
    if(I<0)
    {
        FString Name=TEXT("寝室设施");
        const FString Owner=Row->Owner;
        if(Owner==TEXT("Keys"))Name=TEXT("键盘");
        if(Owner==TEXT("Gate"))Name=TEXT("显示器");
        if(Owner==TEXT("Mat"))Name=TEXT("桌垫");
        if(Owner==TEXT("Tray"))Name=TEXT("小桌");
        Target=Name+TEXT("    ·    本轮保留");
    }
    else
    {
        const auto& Unit=SceneRates::Units[I];
        const bool Chair=I<24;
        if(!Chair || WholeIndex!=I/4){bWholeChair=false;WholeIndex=-1;}
        const uint64 Single=1ULL<<I;
        const uint64 Group=Chair?((15ULL<<(I&~3))&~Removed):Single;
        SceneAim=Chair && bWholeChair?Group:Single;
        const bool Pending=ScenePick==SceneAim && PickHit==SceneHit;
        if(Chair)
        {
            Target=FString::Printf(TEXT("%s   %s %s     %s %s %s"),(I%4==3?TEXT("椅架（含 10 件）"):Unit.Label),
                !bWholeChair?TEXT("›"):TEXT(" "),*Volume(Unit.MM3),
                bWholeChair?TEXT("›"):TEXT(" "),(Group==(15ULL<<(I&~3)))?TEXT("整椅"):TEXT("全部剩余"),*Volume(SceneRates::Credit(Group)));
            SceneHint=bWholeChair?TEXT("范围  整把剩余   ·   F 切到单件"):TEXT("范围  这一件   ·   F 切到整椅");
        }
        else
        {
            Target=FString::Printf(TEXT("%s    ·    整件可得 %s"),Unit.Label,*Volume(Unit.MM3));
        }
        if(!SceneHint.IsEmpty())SceneHint+=TEXT("    /    ");
        SceneHint+=Pending?TEXT("Enter 确认取材    右键取消"):TEXT("右键预选   ·   高亮后按 Enter 取材");
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")) && GFrameCounter%3==0)
        UE_LOG(LogTemp,Display,TEXT("DormAim frame=%llu hit=%s owner=%s unit=%d mask=%lld pick=%lld distance=%.8f reach=%.8f at=%.7f,%.7f,%.7f"),
            GFrameCounter,Row->Id,Row->Owner,I,int64(SceneAim),int64(ScenePick),HitDistanceMM,ReachMM,HitPoint.X/MM,HitPoint.Y/MM,HitPoint.Z/MM);
}

void FStudyBuilder::SceneAction(AStudyCharacter& Player,FKey Key)
{
    const bool Take=Key==EKeys::Enter;
    const double Start=FPlatformTime::Seconds();
    const int64 Before=BalanceMM3;
    const uint64 Old=Removed;
    const uint64 Bits=Take?ScenePick:SceneAim;
    const FString Expected=Take?PickHit:SceneHit;
    const auto* What=TEXT("Stale");
    const auto* Floor=FDormScene::Get(Player.GetWorld())->Find(Player.GetCharacterMovement()->CurrentFloor.HitResult.GetComponent());
    int32 Problem=0;
    double Applied=-1.;
    ON_SCOPE_EXIT {
        UE_LOG(LogTemp,Display,TEXT("DormEvent frame=%llu action=%s result=%s hit=%s mask=%lld old=%lld removed=%lld before=%lld stock=%lld used=%lld count=%d cursor=%d seq=%lld next=%d foot=%s target=%s problem=%d dist=%.7f reach=%.7f point=%.7f,%.7f,%.7f scale=%.9f dirty=%d applyMs=%.5f totalMs=%.5f at=%.9f"),
            GFrameCounter,Take?TEXT("Take"):TEXT("Select"),What,*Expected,int64(Bits),int64(Old),int64(Removed),Before,BalanceMM3,Measure(),Count,Cursor,Sequence,NextId,Floor?Floor->Id:TEXT("-"),*SceneHit,Problem,
            HitDistanceMM,ReachMM,HitPoint.X/MM,HitPoint.Y/MM,HitPoint.Z/MM,Player.GetBodyScale(),int(bDirty),Applied,1000.*(FPlatformTime::Seconds()-Start),Start);
        if(Take){
            if(Old==Removed && ErrorHit.IsEmpty())ErrorHit=Expected;
            ClearScenePreview();
        }
    };
    if(Take)Update(Player,0);
    if(!bActive || !Leased() || bDirty || bReadOnly || bExitPrompt || IsLoose() || bSelecting ||
        bNumber || bCatalog || bMeasuring || ChoosingSlot() || !SceneOK(Player) ||
        SceneAim!=Bits || Expected!=SceneHit || (Take && (ScenePick!=Bits || PickSequence!=Sequence)) ||
        HitDistanceMM<0 || HitDistanceMM>ReachMM || (Bits&Removed))
    { Message(TEXT("目标已变，请重新预选"));return; }
    if(!Bits){What=TEXT("Protected");Message(TEXT("本轮保留，不能取材"));return;}
    if(!Take)
    {
        PickSequence=Sequence;
        PickHit=SceneHit;
        ScenePick=Bits;
        DormWorld=Player.GetWorld();
        FDormScene::Get(Player.GetWorld())->Highlight(Bits);
        What=TEXT("Selected");
        ClearWarning();Notice.Reset();
        return;
    }
    const uint64 Next=Removed|Bits;
    if(!SceneRates::Valid(Next))
    { What=TEXT("ChairFrame");Message(TEXT("椅架仍在承重，按 F 选择整把剩余"));return; }
    if(Floor && Floor->Unit>=0 && (Bits&(1ULL<<Floor->Unit)))
    { What=TEXT("Underfoot");Message(TEXT("正站在上面，请先离开"));return; }
    const int64 Credit=SceneRates::Credit(Bits);
    if(Credit<=0 || BalanceMM3<0 || BalanceMM3>SceneRates::P-Credit || BalanceMM3+Measure()!=SceneRates::Credit(Old))
    { What=TEXT("Ledger");Message(TEXT("材料账异常，已停止取材"));return; }
    auto Layout=Parts;
    FString Error;
    FIntPoint Issue(0,0);
    if(!ValidateLayout(Player,Layout,Error,&Issue,Next)||!StableGraph(Layout,Axes(),[&](){TArray<int32> Local;Released.GetKeys(Local);return Local;}()))
    {
        Problem=Issue.X;
        What=Error==TEXT("NoSupport")?TEXT("NoSupport"):TEXT("Layout");
        if(Error==TEXT("NoSupport")) Message(FString::Printf(TEXT("木件 #%d 将悬空，请先补支撑"),Problem));
        else Message(FString::Printf(TEXT("木件 #%d 布局冲突（%s）"),Problem,*Error));
        ShowRejected(Problem); NoticeTime=3.f;
        return;
    }
    ApplyScene(Player,Next);
    if(Removed!=Next){ What=TEXT("Scene");return; }
    Applied=1000.*(FPlatformTime::Seconds()-Start);
    Parts=MoveTemp(Layout);
    BalanceMM3+=Credit;
    What=TEXT("Taken");
    Player.SoundEvent(ERoomCue::Take,HitPoint/MM,Expected);
    bWholeChair=false;
    Message(FString(TEXT("已取材   + "))+Volume(Credit));
    Audit();
    Commit(Player,TEXT("寝室取材"),FMath::CountBits64(Bits));
    TraceState(Player,TEXT("Take"));
}
