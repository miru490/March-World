// Derived from stored, immutable geometry. Neither drafts nor previews consume capacity.
FStudyBuilder::FCard FStudyBuilder::Card(int32 Slot) const
{
    check(Slot>=4 && Slot<=9);
    FCard Info;
    const FStudyPlan* Plan=Slot>=7?&Plans.Slots[Slot-7]:nullptr;
    const FIntVector Value=Plan?FIntVector::ZeroValue:Presets.Values[Slot-4];
    Info.N=Plan?Plan->Parts.Num():int32(Value.X>0);
    if(!Info.N)return Info;
    Info.Cost=Plan?Plan->Cost:int64(Value.X)*Value.Y*Value.Z;
    auto Include=[&](int64 X,int64 Y,int64 Z,FIntVector Size){
        Info.Bounds+=FBox::BuildAABB(FVector(double(X),double(Y),double(Z))/1.e6,FVector(Size)*.5);};
    if(Plan)
        for(const auto& P:Plan->Parts)Include(P.X,P.Y,P.Z,P.Size);
    else Include(0,0,0,Value);
    const FVector D=Info.Bounds.GetSize();
    auto Pretty=[](double X){return FString::SanitizeFloat(FMath::RoundToDouble(X*1.e6)/1.e6,0);};
    Info.Dims=Pretty(D.X)+TEXT(" × ")+Pretty(D.Y)+TEXT(" × ")+Pretty(D.Z);
    const int64 Room=FMath::Min(FreeCount(),MAX_int32-NextId)/Info.N;
    const int64 Limit=Plan?FMath::Min<int64>(Room,MAX_int32-NextGroup):Room;
    Info.Copies=Info.Cost>0?int32(FMath::Min<int64>(Limit,BalanceMM3/Info.Cost)):0;
    if(Info.Cost>BalanceMM3)Info.Limit=FString::Printf(TEXT("缺 %lld mm³"),Info.Cost-BalanceMM3);
    else if(!Limit)Info.Limit=FreeCount()<Info.N?TEXT("件数不足"):TEXT("编号不足");
    else if(bReadOnly)Info.Limit=TEXT("只读");
    return Info;
}

void FStudyBuilder::ShowLibrary(bool Open)
{
    bCatalog=Open;
    UE_LOG(LogTemp,Display,TEXT("Catalog action=%s seq=%lld next=%d nextgroup=%d stock=%lld free=%d selection=%d moving=%d plan=%d loose=%d dirty=%d"),
        Open?TEXT("Open"):TEXT("Close"),Sequence,NextId,NextGroup,BalanceMM3,FreeCount(),Selection.Num(),int(bMoving),PlanSlot,LooseId,int(bDirty));
    if(Open)for(int32 Slot=4;Slot<=9;++Slot)
    {
        const auto Info=Card(Slot);
        UE_LOG(LogTemp,Display,TEXT("CatalogSlot slot=%d count=%d cost=%lld possible=%d bounds=%s limit=%s"),
            Slot,Info.N,Info.Cost,Info.Copies,*Info.Dims,*Info.Limit);
    }
}
