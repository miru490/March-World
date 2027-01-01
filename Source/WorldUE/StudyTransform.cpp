#include "StudyBuilder.h"
#include "StudyUnits.h"

namespace
{
    constexpr double UUmm = StudyUnits::UUPerCm / 10.;
    constexpr int64 Nm = StudyUnits::NanometresPerMM;
}

void FStudyBuilder::ResetTransform()
{
    Align = Reference = Conflict = FIntPoint::ZeroValue;
    Turn = 0;
    for (int32 I=0; I<3; ++I) Manual[I] = Shift[I] = 0;
    Guides[0] = Guides[1] = EnvelopeBox = FBox(ForceInit);
    Oriented.Reset();
    Pivot = Destination = RawFoot = FVector::ZeroVector;
    Offset = FIntVector::ZeroValue;
    PlanExtent.Reset();
    bPlanFresh = bPreviewFresh = false;
}

// The order of the caller's array is the identity mapping. In particular the
// first part of a blueprint must never change when a different foot turns left.
void FStudyBuilder::Orient(const TArray<FStudyPlanPart>& Source)
{
    Oriented = Source;
    for (auto& Part : Oriented)
    {
        for (int32 I=0; I<Turn; ++I)
        {
            const int64 OldX = Part.X;
            Part.X = -Part.Y;
            Part.Y = OldX;
        }
        if (Turn & 1) Swap(Part.Size.X,Part.Size.Y);
    }
}

// Evaluate both locks against the same rotated bounds, before translation.
// All endpoints are integers in the snapshot's coordinate system.
void FStudyBuilder::FitEnvelope(const FVector& Base)
{
    check(!Oriented.IsEmpty());
    int64 Low[3]{MAX_int64,MAX_int64,MAX_int64}, High[3]{MIN_int64,MIN_int64,MIN_int64};
    for (const auto& Part : Oriented)
    {
        const int64 At[3]{Part.X,Part.Y,Part.Z};
        for (int32 I=0; I<3; ++I)
        {
            const int64 Half = int64(Part.Size[I]) * (Nm/2);
            Low[I] = FMath::Min(Low[I],At[I]-Half);
            High[I] = FMath::Max(High[I],At[I]+Half);
        }
    }
    FVector Lo,Hi;
    for (int32 I=0; I<3; ++I)
    {
        const int64 Center = StudyUnits::ToNanometres(Base[I]);
        Shift[I] = Manual[I];
        if (I<2 && Align[I] && Guides[I].IsValid)
        {
            const bool Plus = Align[I]>0;
            const int64 Edge = StudyUnits::ToNanometres(Plus ? Guides[I].Max[I] : Guides[I].Min[I]);
            Shift[I] = Edge - Center - (Plus ? High[I] : Low[I]);
        }
        Offset[I] = FMath::RoundToInt(double(Shift[I])/Nm); // legacy telemetry only
        Lo[I] = double(Center + Shift[I] + Low[I])*UUmm/Nm;
        Hi[I] = double(Center + Shift[I] + High[I])*UUmm/Nm;
    }
    EnvelopeBox = FBox(Lo,Hi);
    auto Span = [&](int32 I){ return FString::SanitizeFloat(double(High[I]-Low[I])/Nm,0); };
    PlanExtent = Span(0)+TEXT(" × ")+Span(1)+TEXT(" × ")+Span(2)+TEXT(" mm");
}

FBox FStudyBuilder::Transformed(int32 Index, const FVector& Base) const
{
    const FStudyPlanPart& P = Oriented[Index];
    const FVector At = FVector(
        double(StudyUnits::ToNanometres(Base.X)+Shift[0]+P.X),
        double(StudyUnits::ToNanometres(Base.Y)+Shift[1]+P.Y),
        double(StudyUnits::ToNanometres(Base.Z)+Shift[2]+P.Z))*UUmm/Nm;
    return FBox::BuildAABB(At,FVector(P.Size)*(.5*UUmm));
}

FString FStudyBuilder::TransformInfo() const
{
    return FString::Printf(TEXT("turn=%d shift=%lld,%lld,%lld align=%d,%d ref=%d,%d conflict=%d,%d"),
        Turn,Shift[0],Shift[1],Shift[2],Align.X,Align.Y,Reference.X,Reference.Y,Conflict.X,Conflict.Y);
}

FString FStudyBuilder::ConflictLabel() const
{
    if (!Conflict.X) return {};
    return Conflict.Y ? FString::Printf(TEXT("#%d  /  #%d   "),Conflict.X,Conflict.Y)
        : FString::Printf(TEXT("#%d   "),Conflict.X);
}

FString FStudyBuilder::EdgeLabel() const
{
    FString Out;
    for (int32 I=0; I<2; ++I)
    {
        if (I) Out += TEXT("      ");
        Out += I ? TEXT("Y ") : TEXT("X ");
        if (!Align[I]) { Out += TEXT("自由"); continue; }
        Out += Align[I]>0 ? TEXT("＋ ") : TEXT("− ");
        Out += Reference[I] ? FString::Printf(TEXT("#%d"),Reference[I]) : TEXT("台面");
    }
    return Out;
}
