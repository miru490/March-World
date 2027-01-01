#include "StudyBuilder.h"
#include "StudyCharacter.h"
#include "StudyUnits.h"
#include "Components/BoxComponent.h"
#include "Misc/CommandLine.h"

namespace
{
    FString DesignTriple(FIntVector V)
    {
        return FString::Printf(TEXT("%d,%d,%d"), V.X, V.Y, V.Z);
    }

    FString SlotList(const FStudyPresetStore& Store)
    {
        return DesignTriple(Store.Values[0]) + TEXT("|") + DesignTriple(Store.Values[1]) +
            TEXT("|") + DesignTriple(Store.Values[2]);
    }

    FString DesignPoint(const FVector& Point)
    {
        const FVector V = Point / (StudyUnits::UUPerCm / 10.);
        return FString::Printf(TEXT("%.6f,%.6f,%.6f"), V.X, V.Y, V.Z);
    }
}

FString FStudyBuilder::Dimensions(FIntVector V)
{
    return V.X ? FString::Printf(TEXT("%d × %d × %d mm"), V.X, V.Y, V.Z) : FString(TEXT("空"));
}

#include "StudyCatalog.inl"

void FStudyBuilder::LogDesign(const AStudyCharacter& Player, const FString& Key, int32 Slot, EPrompt Prior,
    const TCHAR* Result, int32 Sample, FIntVector Before, const FString& Old) const
{
    if (!FParse::Param(FCommandLine::Get(), TEXT("WorldTrace"))) return;
    static const TCHAR* States[] = { TEXT("Idle"), TEXT("SavePick"), TEXT("ClearPick"), TEXT("Overwrite"), TEXT("Clear") };
    UE_LOG(LogTemp, Display, TEXT("PresetEvent key=%s slot=%d state=%s next=%s result=%s sample=%d before=%s after=%s old=%s slots=%s seq=%lld cost=%lld stock=%lld worldseq=%lld axis=%d step=%d snap=%d scale=%.9f hit=%.6f reach=%.6f eye=%s nearpoint=%s aim=%d"),
        *Key, Slot, States[int(Prior)], States[int(Prompt)], Result, Sample, *DesignTriple(Before), *DesignTriple(SizeMM),
        *Old, *SlotList(Presets), Presets.Sequence, CostMM3(), BalanceMM3, Sequence, Axis + 1, StepMM, bSnap,
        Player.GetBodyScale(), HitDistanceMM, ReachMM, *DesignPoint(Eye),
        HitDistanceMM >= 0 ? *DesignPoint(HitPoint) : TEXT("none"), TargetId);
}

void FStudyBuilder::DesignFeedback(FString Text, FString Detail, bool Error)
{
    DesignMessage = MoveTemp(Text);
    DesignDetail = MoveTemp(Detail);
    bDesignError = Error;
    DesignUntil = FPlatformTime::Seconds() + (Prompt != EPrompt::Idle ? 8. : 3.);
}

void FStudyBuilder::CancelDesign(AStudyCharacter& Player, const TCHAR* Why)
{
    if (Prompt == EPrompt::Idle) return;
    const EPrompt Prior = Prompt;
    Prompt = EPrompt::Idle;
    DesignFeedback((SelectedSlot >= 7 || bSelecting) ? TEXT("已取消图纸操作") : TEXT("已取消方案操作"));
    SelectedSlot = 0;
    const FString Key(Why);
    const int32 Slot = Key == TEXT("Four") ? 4 : Key == TEXT("Five") ? 5 : Key == TEXT("Six") ? 6 : 0;
    LogDesign(Player, Key, Slot, Prior, TEXT("Cancelled"), 0, SizeMM, SlotList(Presets));
}

void FStudyBuilder::ExpireDesign(AStudyCharacter& Player)
{
    if (DesignMessage.IsEmpty() || FPlatformTime::Seconds() < DesignUntil) return;
    if (Prompt != EPrompt::Idle) CancelDesign(Player, TEXT("Timeout"));
    else
    {
        DesignMessage.Reset();
        DesignDetail.Reset();
    }
}

bool FStudyBuilder::HandleDesign(AStudyCharacter& Player, FKey Key)
{
    const int32 Slot = Key == EKeys::Four ? 4 : Key == EKeys::Five ? 5 : Key == EKeys::Six ? 6 : 0;
    const bool Start = Key == EKeys::P || Key == EKeys::Delete;
    const bool Pick = Key == EKeys::MiddleMouseButton;
    if (!Start && !Slot && !Pick)
    {
        if (Prompt == EPrompt::Idle) return false;
        CancelDesign(Player, *Key.ToString());
        // A click dismisses the question. It must not place or dismantle a part.
        return Key == EKeys::LeftMouseButton || Key == EKeys::RightMouseButton;
    }

    const EPrompt Prior = Prompt;
    const FIntVector Before = SizeMM;
    const FString Old = SlotList(Presets);
    auto End = [&](const TCHAR* Result, int32 Sample = 0)
    {
        LogDesign(Player, Key.ToString(), Slot, Prior, Result, Sample, Before, Old);
        return true;
    };
    if (bReadOnly || bExitPrompt || !bActive)
        return End(bReadOnly ? TEXT("ReadOnly") : bExitPrompt ? TEXT("ExitPrompt") : TEXT("Inactive"));

    const bool Confirming = Prior == EPrompt::Overwrite || Prior == EPrompt::Clear;
    if (Prior != EPrompt::Idle && (Start || Pick || (Confirming && Slot != SelectedSlot)))
    {
        CancelDesign(Player, *Key.ToString());
        return true;
    }
    if (Pick)
    {
        // The existing nearest-hit trace clears TargetId before visibility and range checks.
        // Placement and removal restrictions on an otherwise visible part are irrelevant.
        Update(Player, 0);
        const FPart* Part = Parts.Find(TargetId);
        if (!Part || !Part->Body.IsValid())
        {
            if (HitDistanceMM < 0 || HitDistanceMM > ReachMM || Reason == TEXT("Occluded"))
            {
                DesignFeedback(HitDistanceMM < 0 ? TEXT("取样失败 · 未瞄准表面") :
                    HitDistanceMM > ReachMM ? TEXT("取样失败 · 超出触及距离") : TEXT("取样失败 · 视线受阻"), {}, true);
                return End(HitDistanceMM < 0 ? TEXT("NoSurface") :
                    HitDistanceMM > ReachMM ? TEXT("OutOfReach") : TEXT("Occluded"));
            }
            DesignFeedback(TEXT("只能取样自己放置的木块"), {}, true);
            return End(TEXT("NotOwned"));
        }
        const int32 Sample = TargetId;
        SizeMM = Part->Size;
        DesignFeedback(FString::Printf(TEXT("已取样木块 #%d"), Sample), Dimensions(SizeMM));
        const bool Done = End(TEXT("Sampled"), Sample);
        Update(Player, 0);
        return Done;
    }
    if (Presets.bReadOnly && Key == EKeys::P)
    {
        DesignFeedback(TEXT("方案只读，原文件已保护"), {}, true);
        return End(TEXT("ReadOnly"));
    }
    if (Start)
    {
        Prompt = Key == EKeys::P ? EPrompt::SavePick : EPrompt::ClearPick;
        DesignFeedback(Key == EKeys::P ? TEXT("保存草稿 · 选择 4 / 5 / 6") : TEXT("清空规格 4–6   或   图纸 7–9"),
            Key == EKeys::P ? TEXT("再按 P 取消") : TEXT("再按 Delete 取消"));
        return End(TEXT("Waiting"));
    }

    const FIntVector Stored = Presets.Values[Slot - 4];
    if (Prior == EPrompt::Idle)
    {
        if (!Stored.X)
        {
            DesignFeedback(FString::Printf(TEXT("方案 %d · 空槽"), Slot));
            return End(TEXT("Empty"));
        }
        SizeMM = Stored;
        Update(Player, 0);
        DesignFeedback(FString::Printf(TEXT("已调用方案 %d"), Slot), Dimensions(SizeMM));
        return End(TEXT("Called"));
    }

    if (Presets.bReadOnly) { Prompt = EPrompt::Idle; SelectedSlot = 0; DesignFeedback(TEXT("规格只读，原件保留"), {}, true); return End(TEXT("ReadOnly")); }
    const bool Clearing = Prior == EPrompt::ClearPick || Prior == EPrompt::Clear;
    const FIntVector NewValue = Clearing ? FIntVector::ZeroValue : SizeMM;
    if (Stored.X && !Confirming && Stored != NewValue)
    {
        SelectedSlot = Slot;
        Prompt = Clearing ? EPrompt::Clear : EPrompt::Overwrite;
        DesignFeedback(Clearing ? FString::Printf(TEXT("再按 %d 清空 · Delete 取消"), Slot) : FString::Printf(TEXT("再按 %d 覆盖 · P 取消"), Slot),
            Clearing ? Dimensions(Stored) : Dimensions(Stored) + TEXT("  →  ") + Dimensions(NewValue));
        return End(TEXT("Confirm"));
    }
    SelectedSlot = 0;
    Prompt = EPrompt::Idle;
    if (Stored == NewValue)
    {
        DesignFeedback(Clearing ? TEXT("该方案已是空槽") : TEXT("规格相同，已保留原方案"));
        return End(TEXT("Unchanged"));
    }
    if (false || !Presets.Save(Slot - 4, NewValue))
    {
        DesignFeedback(TEXT("方案未保存 · 原方案保留"), TEXT("检查写入权限后重新操作"), true);
        return End(TEXT("WriteFailed"));
    }
    DesignFeedback(Clearing ? FString::Printf(TEXT("已清空方案 %d"), Slot) : FString::Printf(TEXT("已保存方案 %d"), Slot),
        Clearing ? FString() : Dimensions(NewValue));
    return End(Clearing ? TEXT("Cleared") : TEXT("Saved"));
}
