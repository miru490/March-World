#pragma once
#include "RoomUI.h"

namespace Room
{
    using Col=FLinearColor;
    using Pt=FVector2D;
    inline Col RGB(int C,float A=1)
    {
        Col L=Col::FromSRGBColor(FColor(C>>16,(C>>8)&255,C&255));
        L.A=A;
        return L;
    }
    inline const Col Cream=RGB(0xfff6e5),Gold=RGB(0xffd493),Jade=RGB(0x91e3c6),Coral=RGB(0xff9e82),
        Mist=RGB(0xbad0c9),Dim=RGB(0x8fa9a4),Ink=RGB(0x102423),Pine=RGB(0x1e3835),
        Base=RGB(0x142c2b),Dark=RGB(0x0c1e20),Hair=RGB(0x45635d),Paper=RGB(0xefe6cf);
    inline FVector Center(const FStudyPlanPart& Q){return FVector(Q.X,Q.Y,Q.Z)/1.e6;}
    inline FVector Half(const FStudyPlanPart& Q){return FVector(Q.Size.X,Q.Size.Y,Q.Size.Z)*.5;}
    inline FBox Span(const TArray<FStudyPlanPart>& Parts)
    {
        FBox Box(ForceInit);
        for(const auto& Q:Parts)Box+=FBox::BuildAABB(Center(Q),Half(Q));
        return Box;
    }
    struct Lens
    {
        FVector Right,Up,Toward,Target;
        Pt At;
        double Scale;
        Lens(const FBox& Bounds,Pt CenterPoint,double W,double H,double Yaw,double Tilt,double Zoom);
        Pt Project(FVector V) const {V-=Target;return At+Pt(V.Dot(Right),-V.Dot(Up))*Scale;}
        FVector RayBase(Pt P) const {return Target+((P.X-At.X)*Right-(P.Y-At.Y)*Up)/Scale;}
    };
}
struct FRoomDraw
{
    using C=FLinearColor;
    using V=FVector2D;
    AStudyHUD& HUD;
    UCanvas* Canvas;
    float S, W, H, MX, MY;
    // Last occupied edges in HUD units. A fresh draw context is made each frame.
    float LeftStatusEnd=178.f, RightStatusEnd=68.f;
    float StatusRow(bool RightSide,float Height)
    {
        float& Edge=RightSide ? RightStatusEnd : LeftStatusEnd;
        const float Row=Edge+6.f;
        Edge=Row+Height;
        return Row;
    }
    float Alpha=1;
    V Pad=V(0,0);
    explicit FRoomDraw(AStudyHUD& In,UCanvas* Surface,float Scale=1);
    void Rect(float X,float Y,float Width,float Height,C Color);
    void Stroke(V A,V B,C Color,float Weight=1);
    void Tri(V A,V B,V D,C Color);
    void Round(float X,float Y,float Width,float Height,float Radius,C Color);
    void Frame(float X,float Y,float Width,float Height,float Radius,C Color,C Edge,float Weight=1);
    void Text(const FString& Label,float X,float Y,float Size,C Color,float MaxW=0,int Align=0);
    void Left(const FString& Label,float X,float Y,float Size,C Color,float MaxW=0){Text(Label,X,Y,Size,Color,MaxW,-1);}
    void Right(const FString& Label,float X,float Y,float Size,C Color,float MaxW=0){Text(Label,X,Y,Size,Color,MaxW,1);}
    void Sketch(const TArray<FStudyPlanPart>& Parts,const Room::Lens& L,int Mark=-1,bool Grain=false,int Ghost=-1);
    void Icon(const FStudyPlan& Plan,float X,float Y,float Width,float Height);
    void Wood(float X,float Y,float A=1);
};
