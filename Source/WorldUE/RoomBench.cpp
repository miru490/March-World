#include "RoomStudio.h"
#include "StudyCharacter.h"
#include "StudyUnits.h"

using namespace Room;
namespace
{
    int GCD(int A,int B){while(B){int R=A%B;A=B;B=R;}return A;}
    int64& Axis(FStudyPlanPart& P,int A){return A==0?P.X:A==1?P.Y:P.Z;}
    int64 Pos(const FStudyPlanPart& P,int A){return A==0?P.X:A==1?P.Y:P.Z;}
    void RotatePart(FStudyPlanPart& Q,int A,bool All)
    {
        int J=(A+1)%3,K=(A+2)%3;
        Swap(Q.Size[J],Q.Size[K]);
        if(All){Swap(Axis(Q,J),Axis(Q,K));Axis(Q,J)*=-1;}
    }
}
int64 FRoomStudio::CostOf(const List& Parts)
{
    int64 V=0;
    for(auto& Q:Parts)V+=int64(Q.Size.X)*Q.Size.Y*Q.Size.Z;
    return V;
}
FString FRoomStudio::BoundsOf(const List& Parts)
{
    if(!Parts.Num())return TEXT("空白");
    FVector D=Span(Parts).GetSize();
    auto Format=[](double V){return FString::SanitizeFloat(V,0);};
    return Format(D.X)+TEXT(" × ")+Format(D.Y)+TEXT(" × ")+Format(D.Z)+TEXT(" mm");
}
void FRoomStudio::HomeView(){Yaw=33;Tilt=26;Zoom=1;}
void FRoomStudio::Edit(const Design* D,bool Custom)
{
    ReturnPage=U.Page;
    HomeView();Field=-1;Typing=false;Invalid.Reset();Proportional=false;
    Title=D?D->Name:Custom?TEXT("新作品"):TEXT("新木件");
    Editing=D?D->Id:0;
    Earlier.Reset();Later.Reset();InputPast.Reset();InputFuture.Reset();
    Work={};Stamp.Reset();GroupsShown=false;Brush=0;BrushOffset=0;StepMM=1;Face=5;AlignU=AlignV=0;Placing=true;
    if(Custom)
    {
        if(D){Work.Parts=D->Plan.Parts;Work.Index=0;}
        for(const auto& Q:U.Bag.Cards)if(Q.Id&&Q.Single()){UseBrush(Q.Id);break;}
        if(D)Placing=false;
    }
    else
    {
        Size=D?D->Plan.Parts[0].Size:FIntVector(100,50,10);
        UpdateSize();
    }
    ChangedWork=false;
    U.Open(Custom?Page::Shop:Page::Basic);
}
void FRoomStudio::Import()
{
    Design Copy;Copy.Name=TEXT("我的作品");
    if(B.bSelecting && !B.Selection.IsEmpty())
    {
        for(int Id:B.Selection)if(B.Parts.Contains(Id))Copy.Plan.Parts.Add(B.PlanMember(Id));
    }
    else if(U.InspectId && B.Parts.Contains(U.InspectId))
    {
        const int Group=B.GroupOf(U.InspectId);
        for(auto& Q:B.Parts)if(Group?Q.Value.Group==Group:Q.Key==U.InspectId)Copy.Plan.Parts.Add(B.PlanMember(Q.Key));
    }
    else if(B.PlanSlot)Copy.Plan=B.CurrentPlan();
    else Copy.Plan.Parts.Add({B.SizeMM,0,0,0});
    if(Copy.Plan.Parts.IsEmpty())return;
    Edit(&Copy,!Copy.Single());ChangedWork=true;
}
void FRoomStudio::UpdateSize()
{
    for(int i=0;i<3;i++)Digits[i]=FString::FromInt(Size[i]);
    Invalid.Reset();
}
void FRoomStudio::PickNumber(int I){Field=I;Typing=false;}
void FRoomStudio::EndInput(){Field=-1;Typing=false;}
void FRoomStudio::Step(int A,int Dir)
{
    if(!Invalid.IsEmpty()){Toast(Invalid);return;}
    InputPast.Add(Snapshot());InputFuture.Reset();
    FIntVector Next=Size;
    if(Proportional)Next+=Ratio*Dir;
    else Next[A]+=Dir;
    if(Next.GetMin()<1 || Next.GetMax()>2000){Toast(TEXT("整毫米尺寸需在 1–2000 以内"));return;}
    Size=Next;UpdateSize();ChangedWork=true;EndInput();
}
void FRoomStudio::Numeric(FKey K)
{
    if(K==EKeys::Tab){PickNumber((Field+1)%3);return;}
    if(Field<0)return;
    if(K==EKeys::Enter){EndInput();return;}
    int Digit=INDEX_NONE;
    const FKey D[]={EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight,EKeys::Nine};
    const FKey N[]={EKeys::NumPadZero,EKeys::NumPadOne,EKeys::NumPadTwo,EKeys::NumPadThree,EKeys::NumPadFour,EKeys::NumPadFive,EKeys::NumPadSix,EKeys::NumPadSeven,EKeys::NumPadEight,EKeys::NumPadNine};
    for(int i=0;i<10;i++)if(K==D[i]||K==N[i])Digit=i;
    if(Digit<0 && K!=EKeys::BackSpace && K!=EKeys::Delete)return;
    InputPast.Add(Snapshot());InputFuture.Reset();
    if(InputPast.Num()>128)InputPast.RemoveAt(0);
    FString& S=Digits[Field];
    if(!Typing || K==EKeys::Delete)S.Reset();
    Typing=true;ChangedWork=true;
    if(K==EKeys::BackSpace && S.Len())S.LeftChopInline(1);
    if(Digit>=0 && S.Len()<8)S.AppendChar('0'+Digit);
    int V=FCString::Atoi(*S);
    if(V<1 || V>2000){Invalid=TEXT("单边需为 1–2000 的整数");return;}
    if(Proportional)
    {
        const int Unit=Ratio[Field],Count=V/Unit,Max=2000/Ratio.GetMax();
        if(V%Unit||Count>Max)
        {
            Invalid=FString::Printf(TEXT("精确等比可选 %d 或 %d mm"),FMath::Clamp(Count,1,Max)*Unit,FMath::Clamp(Count+1,1,Max)*Unit);return;
        }
        Size=Ratio*Count;
        for(int i=0;i<3;i++)if(i!=Field)Digits[i]=FString::FromInt(Size[i]);
    }
    else
    {
        FIntVector Proposed;
        for(int i=0;i<3;i++)
        {
            Proposed[i]=FCString::Atoi(*Digits[i]);
            if(Proposed[i]<1||Proposed[i]>2000){Invalid=TEXT("请填完三边 · 各 1–2000 mm");return;}
        }
        Size=Proposed;
    }
    Invalid.Reset();
}
void FRoomStudio::UseBrush(int Id)
{
    if(const auto* D=U.Bag.Find(Id);D&&D->Plan.Parts.Num())
    {
        Brush=Id;Stamp=D->Plan.Parts;PaintSize=Stamp[0].Size;Placing=true;
    }
}
void FRoomStudio::RememberWork()
{
    if(Earlier.Num()>=48)Earlier.RemoveAt(0);
    Earlier.Add(Work);Later.Reset();ChangedWork=true;Invalid.Reset();
}
void FRoomStudio::Append(int Target,int Surface,const FVector* Position)
{
    if(!Brush){Toast(TEXT("请先在基础方案中保存木件"));return;}
    if(Stamp.IsEmpty() || Stamp.Num()>4096-Work.Parts.Num()){Toast(TEXT("单套最多 4096 件"));return;}
    int64 ShiftBy[3]{};
    for(int A=0;A<3;++A)
    {
        int64 Lo=MAX_int64,Hi=MIN_int64;
        for(const auto& Part:Stamp)
        {
            const int64 H=int64(Part.Size[A])*500000LL;
            Lo=FMath::Min(Lo,Pos(Part,A)-H);Hi=FMath::Max(Hi,Pos(Part,A)+H);
        }
        ShiftBy[A]=-(Lo+Hi)/2;
        if(!Work.Parts.Num())continue;
        if(!Work.Parts.IsValidIndex(Target)||Surface<0||Surface>=6){Toast(TEXT("请选择承接木件的表面"));return;}
        const auto& Anchor=Work.Parts[Target];
        const int64 BasePos=Pos(Anchor,A),HalfSize=int64(Anchor.Size[A])*500000LL;
        if(A==Surface/2)ShiftBy[A]=BasePos+((Surface%2)?HalfSize-Lo:-HalfSize-Hi);
        else
        {
            const int Edge=A==(Surface/2+1)%3?AlignU:AlignV;
            if(Edge)ShiftBy[A]=BasePos+(Edge<0?-HalfSize-Lo:HalfSize-Hi);
            else ShiftBy[A]+=Position?FMath::Clamp(FMath::RoundToInt64((*Position)[A])*1000000LL,BasePos-HalfSize,BasePos+HalfSize):BasePos;
        }
    }
    RememberWork();
    for(auto Child:Stamp)
    {
        for(int A=0;A<3;A++)Axis(Child,A)+=ShiftBy[A];
        Work.Parts.Add(Child);
    }
    const auto& Q=Work.Parts.Last();
    Work.Index=Target>=0?Target:0;
    UE_LOG(LogTemp,Display,TEXT("Workbench action=add index=%d target=%d surface=%d size=%d,%d,%d nm=%lld,%lld,%lld cost=%lld world=%lld stock=%lld"),
        Work.Parts.Num()-1,Target,Surface,Q.Size.X,Q.Size.Y,Q.Size.Z,Q.X,Q.Y,Q.Z,CostOf(Work.Parts),B.Sequence,B.BalanceMM3);
}
void FRoomStudio::Turn(int A,bool Whole)
{
    if(Whole && Work.Parts.Num())
    {
        RememberWork();for(auto& Q:Work.Parts)RotatePart(Q,A,true);
    }
    else if(Placing)
    {
        for(auto& Q:Stamp)RotatePart(Q,A,true);
        if(Stamp.Num())PaintSize=Stamp[0].Size;
    }
    else if(Work.Parts.IsValidIndex(Work.Index))
    {
        RememberWork();RotatePart(Work.Parts[Work.Index],A,false);
    }
}
void FRoomStudio::Change(int A,int Direction)
{
    if(!Work.Parts.IsValidIndex(Work.Index))return;
    auto& Q=Work.Parts[Work.Index];
    int64 V=Pos(Q,A)+int64(Direction)*StepMM*1000000LL;
    if(FMath::Abs(V)>10000000000LL){Toast(TEXT("超过工作台边界"));return;}
    RememberWork();Axis(Q,A)=V;
}
int FRoomStudio::PickFace(Pt Point,int& Surface,FVector& Position) const
{
    const FVector Origin3D=View.RayBase(Point);
    int Id=-1;
    double Best=-1.e15;
    for(int i=0;i<Work.Parts.Num();i++)
    {
        const auto& Q=Work.Parts[i];
        const FVector HalfSize=Half(Q),D=Center(Q)-Origin3D;
        double Near=-1.e15,Far=1.e15;
        int Dir=-1;
        for(int j=0;j<3;j++)
        {
            double Unit=View.Toward[j];
            if(FMath::Abs(Unit)<1.e-8)
            {
                if(FMath::Abs(D[j])>HalfSize[j]){Far=-1.e16;break;}
                continue;
            }
            double Low=(D[j]-HalfSize[j])/Unit,High=(D[j]+HalfSize[j])/Unit;
            if(Low>High)Swap(Low,High);
            Near=FMath::Max(Near,Low);
            if(High<Far){Far=High;Dir=j*2+(Unit>0);}
        }
        if(Near<=Far && Far>Best && Dir>=0)
        {
            Id=i;Best=Far;Surface=Dir;Position=Origin3D+View.Toward*Far;
        }
    }
    return Id;
}
void FRoomStudio::BenchKey(const FString& Id)
{
    int Arg=FCString::Atoi(*Id.Mid(1));
    if(Id==TEXT("groups")){BrushOffset=0;GroupsShown=!GroupsShown;return;}
    if(Id==TEXT("free")){Placing=false;return;}
    if(Id==TEXT("brush")){Placing=true;return;}
    if(Id==TEXT("ratio"))
    {
        if(!Invalid.IsEmpty()){Toast(Invalid);return;}
        const int Divisor=GCD(Size.X,GCD(Size.Y,Size.Z));
        Ratio=FIntVector(Size.X/Divisor,Size.Y/Divisor,Size.Z/Divisor);
        Proportional=!Proportional;EndInput();return;
    }
    if(Id==TEXT("copy")&&Work.Parts.IsValidIndex(Work.Index)&&Work.Parts.Num()<4096)
    {
        auto Q=Work.Parts[Work.Index];Q.X+=int64(Q.Size.X)*1000000;
        RememberWork();Work.Index=Work.Parts.Add(Q);Placing=false;return;
    }
    if(Id==TEXT("remove")&&Work.Parts.IsValidIndex(Work.Index))
    {
        RememberWork();Work.Parts.RemoveAt(Work.Index);Work.Index=FMath::Min(Work.Index,Work.Parts.Num()-1);return;
    }
    if(Id==TEXT("step")){StepMM=StepMM==1?5:StepMM==5?10:1;return;}
    if(Id==TEXT("add")){Append(Work.Index,Face,nullptr);return;}
    if(Id==TEXT("surface") && U.Page==Page::Shop)
    {
        int Dir=-1;FVector Position;
        const int I=PickFace(Mouse,Dir,Position);
        if(Placing)Append(I,Dir,&Position);
        else if(I>=0){Work.Index=I;Face=Dir;}
        return;
    }
    if(Id==TEXT("edgeu")){AlignU=AlignU==0?-1:AlignU==-1?1:0;return;}
    if(Id==TEXT("edgev")){AlignV=AlignV==0?-1:AlignV==-1?1:0;return;}
    if(Id==TEXT("bottom")){Tilt=-55;return;}
    if(Id==TEXT("zero")){HomeView();return;}
    if(Id==TEXT("nextpiece")&&Work.Parts.Num()){Work.Index=(Work.Index+1)%Work.Parts.Num();return;}
    if(Id==TEXT("brushmore")){BrushOffset+=5;return;}
    if(Id==TEXT("brushless")){BrushOffset=FMath::Max(0,BrushOffset-5);return;}
    if(Id.Len()<2||!FChar::IsDigit(Id[1]))return;
    if(Id[0]=='b')UseBrush(Arg);
    if(Id[0]=='f')Face=Arg;
    if(Id[0]=='r')Turn(Arg,false);
    if(Id[0]=='g')Turn(Arg,true);
    if(Id[0]=='e')PickNumber(Arg);
    if(Id[0]=='m')Change(Arg/2,Arg%2?1:-1);
    if(Id[0]=='s')Step(Arg/2,Arg%2?1:-1);
}
