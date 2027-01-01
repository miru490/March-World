#include "StudyBuilder.h"

FString FStudyBuilder::FocusLine() const
{
    const FString FaceName=SurfaceAxis>=0 ? FString::Printf(TEXT("%s%c 面"),SurfaceSign>0?TEXT("+"):TEXT("-"),TEXT("XYZ")[SurfaceAxis]):FString();
    if(const auto* P=Parts.Find(TargetId))
        return FString::Printf(TEXT("虚线 #%d  %s  %s  %s"),TargetId,
            P->Group? *FString::Printf(TEXT("组 %d"),P->Group):TEXT("散件"),*FaceName,*Dimensions(P->Size));
    if(HitDistanceMM>ReachMM) return FString::Printf(TEXT("超距 %.2f mm   走近再瞄准"),HitDistanceMM-ReachMM);
    if(Reason==TEXT("Occluded")) return TEXT("视线被挡   退后或换一侧");
    return FaceName.IsEmpty()?TEXT("请瞄准可见表面"):FString::Printf(TEXT("房间  %s    距离 %.2f mm"),*FaceName,HitDistanceMM);
}

FString FStudyBuilder::ActionLine() const
{
    if (bMoving || PlanSlot)
    {
        FString Body=FString::Printf(TEXT("%s %d 件  %d°   Δ %.3f / %.3f / %.3f mm"),
             PlanSlot?TEXT("造"):TEXT("移"),PlanSlot?PlanBoxes.Num():Selection.Num(),Turn*90,
             double(Shift[0])/1e6,double(Shift[1])/1e6,double(Shift[2])/1e6);
        if(Conflict.X) Body += TEXT("   冲突 ")+ConflictLabel();
        return Body;
    }
    if(bSelecting)
    {
        FBox Span(ForceInit);
        for(int32 Id:Selection) if(const auto* P=Parts.Find(Id)) Span+=P->Box;
        if(!Span.IsValid) return TEXT("实线为已选   点整组或逐件选择   F3 量距");
        const FVector V=Span.GetSize()/6.4;
        return FString::Printf(TEXT("实线 %d 件   范围 %.2f × %.2f × %.2f mm   用料 %lld mm³"),
            Selection.Num(),V.X,V.Y,V.Z,SelectedVolume());
    }
    if(PlaceConflict) return FString::Printf(TEXT("粉线 #%d 挡住新件   调整落点或尺寸"),PlaceConflict);
    if(!Preview.IsValid) return TEXT("F3 量距   C 选择   V 看脚前");
    const auto P=Preview.GetCenter()/6.4;
    return FString::Printf(TEXT("新件中心 %.2f / %.2f / %.2f mm   %s"),P.X,P.Y,P.Z,
        Aligning()?TEXT("齐边"):bSnap&&TargetId?TEXT("居中"):TEXT("按命中点"));
}
