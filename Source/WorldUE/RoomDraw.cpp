#include "RoomDraw.h"
#include "StudyGameMode.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "CanvasItem.h"
#include "GlobalRenderResources.h"

using namespace Room;
Lens::Lens(const FBox& Bounds,Pt CenterPoint,double W,double H,double Yaw,double Tilt,double Zoom)
{
    const double Y=FMath::DegreesToRadians(Yaw), T=FMath::DegreesToRadians(Tilt);
    Right=FVector(cos(Y),sin(Y),0);
    Up=FVector(-sin(Y)*sin(T),cos(Y)*sin(T),cos(T));
    Toward=Right.Cross(Up);
    Target=Bounds.IsValid?Bounds.GetCenter():FVector::ZeroVector;At=CenterPoint;
    FVector D=Bounds.IsValid?Bounds.GetSize():FVector(80,60,50);
    Scale=Zoom*FMath::Min(W/FMath::Max(1.,Right.GetAbs().Dot(D)),H/FMath::Max(1.,Up.GetAbs().Dot(D)));
}
FRoomDraw::FRoomDraw(AStudyHUD& In,UCanvas* Surface,float Scale):HUD(In),Canvas(Surface)
{
    S=FMath::Max(.1f,Scale*FMath::Min(Canvas->ClipX/1280.f,Canvas->ClipY/720.f));
    W=Canvas->ClipX/S;H=Canvas->ClipY/S;MX=W*.5f;MY=H*.5f;
}
void FRoomDraw::Rect(float X,float Y,float Width,float Height,C Color)
{
    Color.A*=Alpha; HUD.DrawRect(Color,S*(X+Pad.X),S*(Y+Pad.Y),S*Width,S*Height);
}
void FRoomDraw::Stroke(V A,V B,C Color,float Weight)
{
    Color.A*=Alpha;
    HUD.DrawLine(S*(A.X+Pad.X),S*(A.Y+Pad.Y),S*(B.X+Pad.X),S*(B.Y+Pad.Y),Color,FMath::Max(.8f,Weight*S));
}
void FRoomDraw::Tri(V A,V B,V D,C Color)
{
    Color.A*=Alpha;
    FCanvasTriangleItem Item((A+Pad)*S,(B+Pad)*S,(D+Pad)*S,GWhiteTexture);
    Item.BlendMode=SE_BLEND_Translucent;Item.SetColor(Color);
    Canvas->DrawItem(Item);
}
void FRoomDraw::Round(float X,float Y,float Width,float Height,float Radius,C Color)
{
    const float R=FMath::Min(Radius,.5f*FMath::Min(Width,Height));
    if(R<1){Rect(X,Y,Width,Height,Color);return;}
    if(Width>2*R)Rect(X+R,Y,Width-2*R,Height,Color);
    if(Height>2*R){Rect(X,Y+R,R,Height-2*R,Color);Rect(X+Width-R,Y+R,R,Height-2*R,Color);}
    const int N=R<6?3:6;
    for(int i=0;i<4;i++)
    {
        V CenterPoint(X+(i==0||i==3?Width-R:R),Y+(i<2?Height-R:R));
        V A=CenterPoint+V(i==0?R:i==2?-R:0,i==1?R:i==3?-R:0);
        for(int j=1;j<=N;j++)
        {
            double Rad=(i+double(j)/N)*UE_DOUBLE_HALF_PI;
            V B=CenterPoint+V(cos(Rad),sin(Rad))*R;Tri(CenterPoint,A,B,Color);A=B;
        }
    }
}
void FRoomDraw::Frame(float X,float Y,float Width,float Height,float Radius,C Color,C Edge,float Weight)
{
    if(Color.A>.99f && Alpha>.99f)
    {
        Round(X,Y,Width,Height,Radius,Edge);
        Round(X+Weight,Y+Weight,Width-2*Weight,Height-2*Weight,Radius-Weight,Color);
        return;
    }
    Round(X,Y,Width,Height,Radius,Color);
    Stroke({X+Radius,Y},{X+Width-Radius,Y},Edge,Weight);
    Stroke({X+Radius,Y+Height},{X+Width-Radius,Y+Height},Edge,Weight);
    Stroke({X,Y+Radius},{X,Y+Height-Radius},Edge,Weight);
    Stroke({X+Width,Y+Radius},{X+Width,Y+Height-Radius},Edge,Weight);
}
struct FRoomLabel: FCanvasTextItem
{
    using FCanvasTextItem::FCanvasTextItem;
    double Width() const {return GetTextSize(1).X;}
};
void FRoomDraw::Text(const FString& Label,float X,float Y,float Size,C Color,float MaxW,int Align)
{
    if(Label.IsEmpty())return;
    Color.A*=Alpha;
    FSlateFontInfo Font=GEngine->GetMediumFont()->GetLegacySlateFontInfo();
    Font.Size=FMath::Max(1,FMath::RoundToInt(.72f*S*Size));
    FRoomLabel Item(V((X+Pad.X)*S,(Y+Pad.Y)*S),FText::FromString(Label),Font,Color);
    double Width=Item.Width();
    if(MaxW>0 && Width>MaxW*S)
    {
        const float Factor=float(MaxW*S/Width);
        Item.Scale=V(Factor,Factor);
        Width=MaxW*S;
    }
    Item.Position.X-=Align==0?.5*Width:Align>0?Width:0;
    Item.bCentreY=true;
    Canvas->DrawItem(Item);
}
void FRoomDraw::Sketch(const TArray<FStudyPlanPart>& Parts,const Lens& L,int Mark,bool Grain,int Ghost)
{
    struct Face { double Z; int Id,Axis; V P[4]; };
    TArray<Face,TInlineAllocator<24>> Faces;
    // Depth sorting by face centre alone can draw the near end of a leg
    // through a wide seat. Find separating planes between small assemblies
    // first. Use the plane order only for pairs whose projections may overlap.
    TArray<int> Layer;
    const int N=Parts.Num();
    if(N>1 && N<=96)
    {
        Layer.Init(0,N);
        TArray<TArray<int>> Front;
        TArray<int> Degree,Ready;
        Front.SetNum(N);Degree.Init(0,N);
        for(int i=0;i<N;i++)for(int j=i+1;j<N;j++)
        {
            FVector Delta=Center(Parts[j])-Center(Parts[i]), Width=Half(Parts[j])+Half(Parts[i]);
            if(FMath::Abs(Delta.Dot(L.Right))>Width.Dot(L.Right.GetAbs())||FMath::Abs(Delta.Dot(L.Up))>Width.Dot(L.Up.GetAbs()))continue;
            int Sign=0;
            for(int a=0;a<3;a++)
            {
                if(FMath::Abs(Delta[a])<Width[a]-.01 || FMath::Abs(L.Toward[a])<1.e-5)continue;
                int Rank=Delta[a]*L.Toward[a]>0?1:-1;
                if(Sign==-Rank){Sign=0;break;}
                Sign=Rank;
            }
            if(Sign){int Back=Sign>0?i:j,Nearer=Sign>0?j:i;Front[Back].Add(Nearer);++Degree[Nearer];}
        }
        for(int i=0;i<N;i++)if(!Degree[i])Ready.Add(i);
        while(Ready.Num())
        {
            int A=Ready.Pop();
            for(int J:Front[A]){Layer[J]=FMath::Max(Layer[J],Layer[A]+1);if(!--Degree[J])Ready.Add(J);}
        }
    }
    // Each face is projected from the same mm coordinates used by the ray picker.
    for(int i=0;i<Parts.Num();i++)
    {
        const FVector Centre=Center(Parts[i]), Hf=Half(Parts[i]);
        for(int d=0;d<3;d++)
        {
            if(FMath::Abs(L.Toward[d])<.00001)continue;
            const int u=(d+1)%3,v=(d+2)%3;
            FVector M=Centre;
            M[d]+=L.Toward[d]>0?Hf[d]:-Hf[d];
            Face& F=Faces.AddDefaulted_GetRef();
            F.Id=i;F.Axis=d;F.Z=(M-L.Target).Dot(L.Toward)+(Layer.Num()?Layer[i]*100000.:0.);
            for(int j=0;j<4;j++)
            {
                FVector Q=M;
                Q[u]+=(j==1||j==2)?Hf[u]:-Hf[u];Q[v]+=j>=2?Hf[v]:-Hf[v];
                F.P[j]=L.Project(Q);
            }
        }
    }
    Faces.Sort([](const Face& A,const Face& B){return A.Z<B.Z;});
    for(const Face& F:Faces)
    {
        const auto* P=F.P;
        C Paint=F.Axis==2?RGB(0xf5d19c):F.Axis==0?RGB(0xbc8053):RGB(0xe3a972);
        if(F.Id==Ghost)Paint=RGB(0x69ddc1,.65f);
        else if(F.Id==Mark) Paint=F.Axis==2?RGB(0xffebb0):F.Axis==1?Gold:RGB(0xe69055);
        Tri(P[0],P[1],P[2],Paint);Tri(P[2],P[3],P[0],Paint);
        if(Grain && F.Id!=Ghost)
        {
            const bool Across=(P[1]-P[0]).Size()>(P[3]-P[0]).Size();
            const double Breadth=FMath::Min((P[1]-P[0]).Size(),(P[3]-P[0]).Size());
            const int Bands=FMath::Min(7,int(Breadth/12));
            for(int k=1;k<=Bands;k++)
            {
                double T=(k+.14*sin(4.*k))/(1.+Bands);
                const V A=FMath::Lerp(P[0],P[Across?3:1],T),B=FMath::Lerp(P[Across?1:3],P[2],T);
                const double Start=.035+.12*(k%4),Finish=1.-.056*(k%3);
                const C GrainColor=FMath::Lerp(Paint,RGB(0x7a391c),.16f);
                Stroke(FMath::Lerp(A,B,Start),FMath::Lerp(A,B,Finish),GrainColor,1.f);
            }
        }
        for(int k=0;k<4;k++)Stroke(P[k],P[(k+1)%4],F.Id==Mark?Jade:RGB(0x6b4028,Grain?.67f:.45f),F.Id==Mark?2:Grain?1:.7f);
    }
}
void FRoomDraw::Icon(const FStudyPlan& Plan,float X,float Y,float Width,float Height)
{
    if(Plan.Parts.IsEmpty())return;
    Sketch(Plan.Parts,Lens(Span(Plan.Parts),V(X,Y),Width,Height,31,27,1));
}
void FRoomDraw::Wood(float X,float Y,float A)
{
    for(int i=1;i>=0;i--)
    {
        float Z=Y+(i?4:-3)*A;
        Tri({X-12*A,Z},{X+5*A,Z-6*A},{X+12*A,Z-3*A},i?RGB(0xbd8350):Gold);
        Tri({X-12*A,Z},{X-5*A,Z+3*A},{X+12*A,Z-3*A},i?RGB(0xbd8350):Gold);
        Stroke({X-5*A,Z+4*A},{X+12*A,Z-2*A},RGB(0xc5844a),2*A);
    }
}
