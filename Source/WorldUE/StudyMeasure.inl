// Included inside FStudyBuilder. The ruler never enters a world snapshot.
bool bMeasuring = false;
FString MeasureReadout, MeasureDetail;
bool MeasureKey(AStudyCharacter& Player, FKey Key);
void UpdateMeasure(AStudyCharacter& Player);
void DrawMeasure(AHUD& HUD, UCanvas* Surface) const;
void ClearMeasure();

private:
    struct FRulerEnd
    {
        TWeakObjectPtr<UPrimitiveComponent> Shape;
        FTransform Pose = FTransform::Identity;
        FVector Extent = FVector::ZeroVector;
        FVector Point = FVector::ZeroVector;
        FVector Normal = FVector::ZeroVector;
        int32 Item = INDEX_NONE;
        int32 Timber = 0;
    };
    FRulerEnd RulerA, RulerB, RulerAim;
    int32 RulerCount = 0;
    double RulerScale = 0.;
    void RulerLog(const TCHAR* Action, const FString& Code, double Scale) const;
public:
