#include "GlbDisplay.h"
#include "GlbModel.h"
#include "RoomUI.h"
#include "StudyCharacter.h"
#include "StudyUnits.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Async/Async.h"
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#endif

namespace GlbLayout
{
using FRow=FGlbDisplay::FItem;
constexpr double Units=StudyUnits::UUPerCm/10.;

static bool ValidSource(const FString& File)
{
    if(File.Len()<7||File.Len()>32000||!FChar::IsAlpha(File[0])||File[1]!=':'||
       File[2]!='/'||File.Mid(2).Contains(TEXT(":"))||File.Contains(TEXT("\\"))||
       File.Contains(TEXT("/../"))||File.Contains(TEXT("/./"))||
       !FPaths::GetExtension(File).Equals(TEXT("glb"),ESearchCase::IgnoreCase))return false;
    for(TCHAR C:File)if(C<' '||C==127)return false;
    return true;
}
static bool LocalDrive(const FString& File)
{
#if PLATFORM_WINDOWS
    if(!ValidSource(File))return false;
    const auto Root=File.Left(2)+TEXT("\\");
    const UINT Type=::GetDriveTypeW(*Root);
    return Type==DRIVE_FIXED||Type==DRIVE_REMOVABLE||Type==DRIVE_RAMDISK;
#else
    return false;
#endif
}
static bool Scalar(const FJsonObject& Row,const TCHAR* Key,double Low,double High,double& Result)
{
    return Row.TryGetNumberField(Key,Result)&&FMath::IsFinite(Result)&&Result>=Low&&Result<=High;
}
static bool Decode(const FString& Data,TArray<FRow>& Items)
{
    if(Data.Len()>1600000)return false;
    TSharedPtr<FJsonObject> Document;
    if(!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Data),Document)||!Document)return false;
    const TArray<TSharedPtr<FJsonValue>>* Records=nullptr;
    if(!Document->TryGetArrayField(TEXT("items"),Records)||Records->Num()>48)return false;
    TArray<FRow> Next;
    for(const auto& Value:*Records)
    {
        if(!Value||Value->Type!=EJson::Object)return false;
        auto Obj=Value->AsObject();
        FRow& Row=Next.AddDefaulted_GetRef();
        if(!Obj||!Obj->TryGetStringField(TEXT("file"),Row.File)||!ValidSource(Row.File)||
           !Scalar(*Obj,TEXT("span"),.1,12000.,Row.Span)||!Scalar(*Obj,TEXT("lift"),-12000.,12000.,Row.Lift)||
           !Scalar(*Obj,TEXT("yaw"),-360.,360.,Row.Rotation.Yaw)||!Scalar(*Obj,TEXT("pitch"),-360.,360.,Row.Rotation.Pitch)||
           !Scalar(*Obj,TEXT("roll"),-360.,360.,Row.Rotation.Roll)||!Scalar(*Obj,TEXT("x"),-1.e6,1.e6,Row.Point.X)||
           !Scalar(*Obj,TEXT("y"),-1.e6,1.e6,Row.Point.Y)||!Scalar(*Obj,TEXT("z"),-1.e6,1.e6,Row.Point.Z))return false;
        Row.Point*=Units;
        Row.Name=FPaths::GetBaseFilename(Row.File);
    }
    Items=MoveTemp(Next);
    return true;
}
static FString Encode(const TArray<FRow>& Items)
{
    FString Text;
    auto Json=TJsonWriterFactory<TCHAR,TCondensedJsonPrintPolicy<TCHAR>>::Create(&Text);
    Json->WriteObjectStart();
    Json->WriteArrayStart(TEXT("items"));
    for(const auto& Row:Items)
    {
        Json->WriteObjectStart();
        Json->WriteValue(TEXT("file"),Row.File);
        Json->WriteValue(TEXT("span"),Row.Span);
        Json->WriteValue(TEXT("lift"),Row.Lift);
        Json->WriteValue(TEXT("yaw"),Row.Rotation.Yaw);
        Json->WriteValue(TEXT("pitch"),Row.Rotation.Pitch);
        Json->WriteValue(TEXT("roll"),Row.Rotation.Roll);
        Json->WriteValue(TEXT("x"),Row.Point.X/Units);
        Json->WriteValue(TEXT("y"),Row.Point.Y/Units);
        Json->WriteValue(TEXT("z"),Row.Point.Z/Units);
        Json->WriteObjectEnd();
    }
    Json->WriteArrayEnd();
    Json->WriteObjectEnd();
    Json->Close();
    return Text;
}
}

int32 FGlbDisplay::Missing() const
{
    int32 N=0;
    for(const auto& Item:Placed)if(!Item.Shape.IsValid())++N;
    return N;
}

FString FGlbDisplay::Status() const
{
    if(Layout.ReadOnly)return TEXT("布局只读");
    if(Writing)return TEXT("正在保存摆件布局");
    if(Layout.Dirty)return TEXT("布局未保存 · F5 重试");
    if(Restoring)return TEXT("正在恢复摆件");
    if(const int32 N=Missing())return FString::Printf(TEXT("%d 件待找回 · 调整摆件"),N);
    return Count()?TEXT("摆件布局已保存"):TEXT("摆件布局自动保存");
}

void FGlbDisplay::StartLayout()
{
    // Slot zero can be used before the main world is ever written. Never force
    // a gameplay save just to create an id. Use the room and slot as identity.
    if(!UI.InWorld||UI.Transition||!UI.B.Leased()||UI.B.CurrentSlot<0||UI.B.CurrentSlot>9999)return;
    Started=true;
    const auto Key=FString::Printf(TEXT("Glb02_%04d_%s"),UI.B.CurrentSlot,UI.P.bHarbor?TEXT("Study"):TEXT("Dorm"));
    Layout.Open(UI.B.WorldDirectory,Key,[this](const FString& Data){return GlbLayout::Decode(Data,Placed);});
    if(UI.B.bReadOnly||Layout.Source==TEXT("Protected"))Layout.ReadOnly=true;
    if(Layout.ReadOnly)Problem(TEXT("摆件布局只读，原记录已保留"));
    RestoreIndex=0;
    Restoring=!Placed.IsEmpty();
    if(Restoring)NextRestore();
}

struct FGlbDisplay::FSave
{
    TFuture<FRoomVault> Future;
    int32 Recorded=0,Unavailable=0;
};

bool FGlbDisplay::SaveLayout()
{
    if(!Started||!UI.B.Leased()||Layout.ReadOnly||UI.B.bReadOnly)
    {
        Problem(TEXT("摆件布局只读，调整仅在本次有效"));
        return false;
    }
    // One writer owns the staging files. Coalesce edits into the latest
    // committed layout while it works. Never persist an unconfirmed draft.
    if(Writing){More=true;return true;}
    FString Text=GlbLayout::Encode(Placed);
    TArray<FItem> Verify;
    if(!GlbLayout::Decode(Text,Verify)||Verify.Num()!=Placed.Num())
    {
        Layout.Failed();
        Problem(TEXT("摆件布局未保存，按 F5 重试"));
        return false;
    }
    Writing=MakeShared<FSave>();
    Writing->Recorded=Count();
    Writing->Unavailable=Missing();
    Writing->Future=Async(EAsyncExecution::ThreadPool,[Vault=Layout,Data=MoveTemp(Text)]() mutable
    {
        Vault.Save(Data);
        return MoveTemp(Vault);
    });
    return true;
}

void FGlbDisplay::Flush(bool Wait)
{
    while(Writing&&(Wait||Writing->Future.IsReady()))
    {
        Layout=Writing->Future.Get();
        UE_LOG(LogTemp,Display,TEXT("GlbLayout action=%s key=%s count=%d missing=%d sequence=%lld"),
               Layout.Dirty?TEXT("failed"):TEXT("saved"),*Layout.Kind,Writing->Recorded,Writing->Unavailable,Layout.Sequence);
        Writing.Reset();
        if(More){More=false;SaveLayout();}
        else if(Layout.Dirty)Problem(TEXT("摆件布局未保存，按 F5 重试"));
        else if(UI.B.Notice.Contains(TEXT("正在保存布局")))
            UI.B.Message(UI.B.Notice.Replace(TEXT("正在保存布局"),TEXT("布局已保存")));
    }
}

void FGlbDisplay::Retry()
{
    Flush();
    if(Layout.Dirty&&SaveLayout())
    {
        Flush();
        if(!Layout.Dirty){ErrorUntil=0;UI.B.Message(TEXT("摆件布局已保存"));}
    }
}

void FGlbDisplay::NextRestore()
{
    // Keep unreachable files in their original positions. Restoring or editing
    // another item must never overwrite a missing item's pose or drop its row.
    while(Placed.IsValidIndex(RestoreIndex))
    {
        const auto& Entry=Placed[RestoreIndex];
        if(GlbLayout::LocalDrive(Entry.File))
        {
            BeginFile(Entry.File);
            return;
        }
        ++RestoreIndex;
    }
    Restoring=false;
    if(Missing())Problem(FString::Printf(TEXT("%d 件未载入   ·   %s 调整摆件，按 Enter 找回文件"),Missing(),*UI.Hint(TEXT("EditGlb"))));
    else if(Layout.Source==TEXT("Backup"))UI.B.Message(TEXT("摆件布局已从备份恢复"));
    else if(!Layout.ReadOnly)UI.B.Message(FString::Printf(TEXT("已恢复 %d 件摆件   ·   %s 调整"),Count(),*UI.Hint(TEXT("EditGlb"))));
    UE_LOG(LogTemp,Display,TEXT("GlbLayout action=complete key=%s records=%d loaded=%d missing=%d source=%s"),
           *Layout.Kind,Count(),Count()-Missing(),Missing(),*Layout.Source);
}

void FGlbDisplay::RepeatPose(const FItem& From)
{
    Draft.Point=From.Point;
    Draft.Span=From.Span;
    Draft.Rotation=From.Rotation;
    Draft.Lift=From.Lift;
    Draft.Floor();
    Draft.Apply();
    if(auto* Mesh=Draft.Shape.Get())Mesh->SetVisibility(true);
    Ready=Locked=true;
    Axis=0;
}

void FGlbDisplay::Restored(bool Success)
{
    if(Success)
    {
        RepeatPose(Placed[RestoreIndex]);
        Placed[RestoreIndex]=Draft;
        Resident+=Draft.Bytes;
    }
    const auto& Item=Placed[RestoreIndex];
    UE_LOG(LogTemp,Display,TEXT("GlbLayout action=%s key=%s index=%d span=%.3f yaw=%.3f pitch=%.3f roll=%.3f lift=%.3f anchor=%.3f,%.3f,%.3f"),
        Success?TEXT("restored"):TEXT("unavailable"),*Layout.Kind,RestoreIndex,Item.Span,
        Item.Rotation.Yaw,Item.Rotation.Pitch,Item.Rotation.Roll,Item.Lift,Item.Point.X/GlbLayout::Units,
        Item.Point.Y/GlbLayout::Units,Item.Point.Z/GlbLayout::Units);
    Draft=FItem();
    Editing=-1;
    Ready=Locked=false;
    ++RestoreIndex;
    NextRestore();
}

void FGlbDisplay::RestoreOriginal()
{
    if(Placed.IsValidIndex(Editing)&&Placed[Editing].Shape==Draft.Shape)Placed[Editing].Apply();
    else Draft.Remove(); // new item or a tentative relink
}

bool FGlbDisplay::Changed() const
{
    if(!Placed.IsValidIndex(Editing))return false;
    const auto& Old=Placed[Editing];
    return Draft.Shape!=Old.Shape||!Old.Point.Equals(Draft.Point,.0001)||
        !Draft.Rotation.Equals(Old.Rotation,.00001)||!FMath::IsNearlyEqual(Old.Span,Draft.Span,.00001)||
        !FMath::IsNearlyEqual(Old.Lift,Draft.Lift,.00001);
}
