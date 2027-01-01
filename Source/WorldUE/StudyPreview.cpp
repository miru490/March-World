#include "StudyBuilder.h"
#include "StudyUnits.h"

#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "GameFramework/HUD.h"
#include "GlobalRenderResources.h"

void FStudyBuilder::DrawLanding(AHUD& HUD,UCanvas* Surface) const
{
    const auto& L=Landing;
    if(!L.Id || L.Id!=LooseId || bCarryPaused || L.Frame+1<GFrameCounter)return;
    LastOutline=L; LastOutline.Frame=GFrameCounter;
    const double U=StudyUnits::UUPerCm/10.;
    auto V=[U](const FVector& A){return FString::Printf(TEXT("%.12f,%.12f,%.12f"),A.X/U,A.Y/U,A.Z/U);};
    if(FParse::Param(FCommandLine::Get(),TEXT("WorldTrace")))
        UE_LOG(LogTemp,Display,TEXT("DropPreview frame=%llu id=%d center=%s q=%.15g,%.15g,%.15g,%.15g predicted=%s support=%d top=%.12f risk=%s aligned=%d phase=%s costUs=%.3f plane=%d surface=%s item=%d lo=%s hi=%s gap=%.10f shift=%s offset=%.10f angle=%.12f clearance=%d candidate=%d computed=%llu"),
            GFrameCounter,L.Id,*V(L.Center),L.Rotation.X,L.Rotation.Y,L.Rotation.Z,L.Rotation.W,*V(L.Predicted),L.Support,
            L.Plane?L.Base.Max.Z/U:-1.,*L.Risk,int(L.Aligned),*L.Phase,L.Cost,int(L.Plane),*GetNameSafe(L.Surface.Get()),L.Item,
            *V(L.Base.Min),*V(L.Base.Max),L.Gap/U,*V(L.Shift),L.Offset/U,L.Angle,int(L.Room),int(L.CanSettle),L.Frame);
    if(!L.Plane || Reason!=TEXT("Clear") || StuckAtContact())return;
    const bool Safe=L.Risk==TEXT("Safe"),Edge=L.Risk==TEXT("Edge");
    const FLinearColor Color=Safe?FLinearColor(.26f,1.f,.66f):Edge?FLinearColor(1.f,.61f,.12f):FLinearColor(.92f,.81f,.7f);
    const float S=FMath::Max(.75f,Surface->ClipX/1280.f);
    auto Segment=[&](FVector A,FVector B)
    {
        if(FVector::DotProduct(A-Eye,Forward)<=Near || FVector::DotProduct(B-Eye,Forward)<=Near)return;
        const FVector P=HUD.Project(A),Q=HUD.Project(B);
        const double Length=(P-Q).Size2D();
        if(Length<1.)return;
        const int N=Safe?1:FMath::Clamp(int(Length/((Edge?15.:8.)*S)),1,128);
        for(int I=0;I<N;I++)
        {
            const auto From=P+(Q-P)*(double(I)/N);
            const auto To=P+(Q-P)*((I+(Safe?1.:Edge?.60:.30))/N);
            HUD.DrawLine(From.X,From.Y,To.X,To.Y,FLinearColor(.01f,.025f,.02f,.66f),3.4f*S);
            HUD.DrawLine(From.X,From.Y,To.X,To.Y,Color,1.65f*S);
        }
    };
    // Project the four corners of the lowest face, retaining actual yaw.
    const int Vertical=FMath::Abs(L.Rotation.GetAxisZ().Z)>.7?2:FMath::Abs(L.Rotation.GetAxisX().Z)>.7?0:1;
    FVector Points[4];
    for(int I=0;I<4;I++)
    {
        FVector Vtx=L.Half;
        Vtx[Vertical]*=L.Rotation.UnrotateVector(FVector::UpVector)[Vertical]>0.?-1.:1.;
        Vtx[(Vertical+1)%3]*=I&1?1.:-1.;
        Vtx[(Vertical+2)%3]*=I&2?1.:-1.;
        Points[I]=L.Predicted+L.Rotation.RotateVector(Vtx);
        Points[I].Z=L.Base.Max.Z;
    }
    Segment(Points[0],Points[1]); Segment(Points[1],Points[3]);
    Segment(Points[3],Points[2]); Segment(Points[2],Points[0]);
}

void FStudyBuilder::DrawPreview(AHUD& HUD, UCanvas* Surface) const
{
    if (!Surface || !bActive) return;
    if (bMeasuring) { DrawMeasure(HUD,Surface); return; }
    const float S = FMath::Max(.8f, FMath::Min(Surface->ClipX / 1280.f, Surface->ClipY / 720.f));
    const FLinearColor Tint = (bMoving ? bValidMove : bCanPlace) ? FLinearColor(.16f, 1.f, .54f) : FLinearColor(1.f, .14f, .08f);
    const FLinearColor Ink(.012f, .04f, .04f);
    auto DrawBox = [&](const FBox& Box, bool bTarget, bool bSelected = false, bool bBad = false)
    {
        if (!Box.IsValid) return;
        FVector P[8];
        for (int32 I = 0; I < 8; ++I)
            P[I] = FVector(I & 1 ? Box.Max.X : Box.Min.X, I & 2 ? Box.Max.Y : Box.Min.Y, I & 4 ? Box.Max.Z : Box.Min.Z);
        auto Screen = [&HUD](const FVector& V)
        {
            const FVector Q = HUD.Project(V);
            return FVector2D(Q.X,Q.Y);
        };
        auto Depth = [&](const FVector& V) { return FVector::DotProduct(V - Eye, Forward) - Near; };
        auto Edge = [&](FVector A, FVector B, int32 D)
        {
            const double DA = Depth(A), DB = Depth(B);
            if (DA < 0 && DB < 0) return;
            if (DA < 0) A = FMath::Lerp(A, B, DA / (DA - DB));
            else if (DB < 0) B = FMath::Lerp(A, B, DA / (DA - DB));
            const FVector2D L = Screen(A), R = Screen(B);
            if (bTarget)
            {
                const auto Color = bBad ? FLinearColor(1.f,.24f,.70f) : bSelected ? FLinearColor(.07f,.94f,1.f) : FLinearColor(1.f,.68f,.2f);
                const float Width = bBad ? 4.f : bSelected ? 3.2f : 1.5f;
                if (bSelected || !bSelecting) HUD.DrawLine(L.X,L.Y,R.X,R.Y,Ink,(Width+1.5f)*S);
                if (bSelected || bBad) HUD.DrawLine(L.X,L.Y,R.X,R.Y,Color,Width*S);
                else
                {
                    const int N=FMath::Clamp(FMath::CeilToInt((R-L).Size()/(15*S)),1,150);
                    for(int J=0;J<N;++J)
                    {
                        const auto A0=L+(R-L)*(double(J)/N), A1=L+(R-L)*((J+.55)/N);
                        HUD.DrawLine(A0.X,A0.Y,A1.X,A1.Y,Color,2.4f*S);
                    }
                }
                return;
            }
            const float Width = D == (bMoving ? MoveAxis : Axis) ? 3.2f : 1.6f;
            HUD.DrawLine(L.X,L.Y,R.X,R.Y,Ink,(Width+1.5f)*S);
            HUD.DrawLine(L.X,L.Y,R.X,R.Y,Tint,Width*S);
        };

        // Draw only the faces the eye can see. Clip before projecting as a miniature
        // player can be much smaller than a single plank.
        if (!bTarget)
        {
            for (int32 D = 0; D < 3; ++D)
            {
                if (Eye[D] >= Box.Min[D] && Eye[D] <= Box.Max[D]) continue;
                const int32 O = Eye[D] > Box.Max[D] ? 1 << D : 0;
                const int32 U = 1 << ((D + 1) % 3), V = 1 << ((D + 2) % 3);
                const int32 Face[] = {O,O|U,O|U|V,O|V};
                FVector2D Poly[8];
                int32 N = 0;
                for (int32 J=0; J<4; ++J)
                {
                    const FVector& A = P[Face[J]];
                    const FVector& B = P[Face[(J+1)%4]];
                    const double DA = Depth(A), DB = Depth(B);
                    if (DA >= 0) Poly[N++] = Screen(A);
                    if ((DA >= 0) != (DB >= 0))
                        Poly[N++] = Screen(FMath::Lerp(A,B,DA/(DA-DB)));
                }
                for (int32 J=2; J<N; ++J)
                {
                    FCanvasTriangleItem Item(Poly[0],Poly[J-1],Poly[J],GWhiteTexture);
                    Item.BlendMode = SE_BLEND_Translucent;
                    Item.SetColor(Tint.CopyWithNewOpacity(D == 2 ? .27f : (D == 0 ? .16f : .21f)));
                    Surface->DrawItem(Item);
                }
            }
        }
        for (int32 D = 0; D < 3; ++D)
        {
            for (int32 I=0; I<8; ++I)
            {
                const int32 Mask = 1 << D;
                if (!(I & Mask)) Edge(P[I],P[I|Mask],D);
            }
        }
    };
    auto Marker = [&](const FVector& Point)
    {
        if (FVector::DotProduct(Point-Eye,Forward)<Near) return;
        const FVector Center = HUD.Project(Point);
        const float D = (FVector::Dist(Point,Eye) > 800. * StudyUnits::UUPerCm / 10. ? 6.f : 10.f)*S;
        for (int32 I : {-1,1}) for (int32 J : {-1,1})
        {
            HUD.DrawLine(Center.X+D*I,Center.Y,Center.X,Center.Y+D*J,Ink,4*S);
            HUD.DrawLine(Center.X+D*I,Center.Y,Center.X,Center.Y+D*J,FLinearColor(1.f,.82f,.28f),2*S);
        }
    };
    auto DrawGuides = [&]()
    {
        auto Stroke = [&](FVector A, FVector B, FLinearColor Color)
        {
            const double Da = FVector::DotProduct(A-Eye,Forward)-Near;
            const double Db = FVector::DotProduct(B-Eye,Forward)-Near;
            if (Da<0 && Db<0) return;
            if (Da<0) A = FMath::Lerp(A,B,Da/(Da-Db));
            if (Db<0) B = FMath::Lerp(A,B,Da/(Da-Db));
            const auto L = HUD.Project(A), R = HUD.Project(B);
            HUD.DrawLine(L.X,L.Y,R.X,R.Y,Ink,6*S);
            HUD.DrawLine(L.X,L.Y,R.X,R.Y,Color,3.4f*S);
        };
        for (int32 D=0; D<2; ++D)
        {
            if (!Guides[D].IsValid || !Align[D]) continue;
            auto Rim = [&](const FBox& Bounds,FLinearColor Color)
            {
                FVector A = Bounds.Max;
                if (Align[D]<0) A[D] = Bounds.Min[D];
                FVector B = A;
                B[1-D] = Bounds.Min[1-D];
                Stroke(A,B,Color);
            };
            Rim(Guides[D],FLinearColor(1.f,.73f,.05f));
            Rim(EnvelopeBox,FLinearColor(.1f,.92f,1.f));
        }
        if (bMoving)
        {
            Stroke(FVector(Pivot.X,Pivot.Y,EnvelopeBox.Min.Z),FVector(Pivot.X,Pivot.Y,EnvelopeBox.Max.Z),
                FLinearColor(1.f,.87f,.24f));
            Marker(Destination);
        }
        if (Conflict.X)
        {
            if (PlanSlot && PlanBoxes.IsValidIndex(Conflict.X-NextId))
                DrawBox(PlanBoxes[Conflict.X-NextId],true,false,true);
            else if (const auto* Problem = Candidate.Find(Conflict.X))
                DrawBox(Problem->Box,true,false,true);
            if (const auto* Other = Parts.Find(Conflict.Y)) DrawBox(Other->Box,true);
        }
    };
    if (PlanSlot)
    {
        for (const FBox& Box : PlanBoxes) DrawBox(Box,false);
        if (AnchorDistanceMM>=0)
        {
            Marker(AnchorPoint);
            DrawGuides();
        }
        return;
    }
    if (IsLoose())
    {
        if(IsHolding()){DrawLanding(HUD,Surface);return;}
        if (PinBox.IsValid) DrawBox(PinBox,true,true,!bPinReady);
        return;
    }
    if (bSelecting)
    {
        for (int32 Id : Selection) DrawBox(Parts.FindChecked(Id).Box, true, true);
        if (const FPart* Aim = Parts.Find(TargetId)) DrawBox(Aim->Box,true);
        if (!bMoving && SelectedGroup())
        {
            const FBox& Foot = Parts.FindChecked(FootId()).Box;
            Marker(FVector(Foot.GetCenter().X,Foot.GetCenter().Y,Foot.Min.Z));
        }
        if (bMoving)
        {
            if (MoveReason!=TEXT("Zero"))
                for (int32 Id : Selection)
                    if (const auto* P = Candidate.Find(Id)) DrawBox(P->Box,false);
            DrawGuides();
        }
        return;
    }
    if (const FPart* Hit = Parts.Find(TargetId)) DrawBox(Hit->Box, true);
    if (const FPart* Bad=Parts.Find(PlaceConflict)) DrawBox(Bad->Box,true,false,true);
    // Don't cover the whole room with an oversized, rejected volume.
    if (bCanPlace || (Preview.IsValid && !Preview.IsInsideOrOn(Eye) &&
        Preview.GetSize().GetMax() <= 4. * ReachMM * StudyUnits::UUPerCm / 10.))
        DrawBox(Preview, false);
    if (Aligning() && Preview.IsValid && Face >= 0 && AnchorDistanceMM >= 0)
    {
        Marker(AnchorPoint);
        for (int32 AxisIndex=0; AxisIndex<3; ++AxisIndex)
        {
            if (!Flush[AxisIndex] || Face == AxisIndex) continue;
            const int32 Span = 3-Face-AxisIndex;
            FVector A = AnchorPoint;
            A[AxisIndex] = Flush[AxisIndex] > 0 ? Preview.Max[AxisIndex] : Preview.Min[AxisIndex];
            FVector B = A;
            A[Span] = Preview.Min[Span];
            B[Span] = Preview.Max[Span];
            if (FVector::DotProduct(A-Eye,Forward)<Near || FVector::DotProduct(B-Eye,Forward)<Near) continue;
            const FVector L = HUD.Project(A), R = HUD.Project(B);
            HUD.DrawLine(L.X,L.Y,R.X,R.Y,Ink,5*S);
            HUD.DrawLine(L.X,L.Y,R.X,R.Y,FLinearColor(1.f,.79f,.15f),3*S);
        }
    }
}
