#include "RoomStudio.h"
#include "StudyCharacter.h"
#include "String/LexFromString.h"

using namespace Room;
namespace
{
    constexpr int BarBase=10000;
    constexpr int MaxLibrary=27*40;
    bool ValidName(const FString& Name)
    {
        if(Name.IsEmpty() || Name.Len()>32 || Name.TrimStartAndEnd()!=Name)return false;
        for(TCHAR C:Name)if(C<' '||C=='|'||C==127)return false;
        return true;
    }
    bool Int(const FString& S,int64 Min,int64 Max,int64& Value)
    {
        if(S.IsEmpty()||S.Len()>16||!LexTryParseString(Value,*S))return false;
        return Value>=Min && Value<=Max && FString::Printf(TEXT("%lld"),Value)==S;
    }
    bool Touch(const FStudyPlanPart& L,const FStudyPlanPart& R)
    {
        const int64 A[3]={L.X,L.Y,L.Z},B[3]={R.X,R.Y,R.Z};
        int Faces=0;
        for(int I=0;I<3;I++)
        {
            int64 X=L.Size[I]*500000LL,Y=R.Size[I]*500000LL;
            const int64 Overlap=FMath::Min(A[I]+X,B[I]+Y)-FMath::Max(A[I]-X,B[I]-Y);
            if(Overlap < -10000)return false;
            if(Overlap<=10000)++Faces;
        }
        return Faces==1;
    }
}
bool FRoomStudio::Validate(FStudyPlan& Plan,FString& Error,bool Strict) const
{
    if(Plan.Parts.Num()==1)
    {
        auto& Q=Plan.Parts[0];
        for(int I=0;I<3;I++)if(Q.Size[I]<1||Q.Size[I]>2000){Error=TEXT("单边应为 1–2000 mm");return false;}
        Q.X=Q.Y=Q.Z=0;
        Plan.Cost=int64(Q.Size.X)*Q.Size.Y*Q.Size.Z;
        return true;
    }
    if(!FStudyPlanStore::Normalize(Plan,Error))
    {
        if(Error==TEXT("Overlap"))Error=TEXT("有木件互相重叠，请移动后再存");
        else if(Error==TEXT("Volume"))Error=TEXT("组合超过方案容量 1,000 L");
        else if(Error==TEXT("Count"))Error=TEXT("请放入 1–4096 件木材");
        else Error=TEXT("组合超出房间尺寸或部件限值");
        return false;
    }
    if(!Strict)return true; // Older designs can have separate feet. Placement validates every root.
    TSet<int> Seen;TArray<int> Stack;
    Stack.Add(0);Seen.Add(0);
    while(!Stack.IsEmpty())
    {
        int I=Stack.Pop();
        for(int J=0;J<Plan.Parts.Num();J++)
            if(!Seen.Contains(J) && Touch(Plan.Parts[I],Plan.Parts[J])){Stack.Add(J);Seen.Add(J);}
    }
    if(Seen.Num()!=Plan.Parts.Num()){Error=TEXT("有木件未连接，请让面与面贴合");return false;}
    return true;
}

bool FRoomStudio::DecodeShelf(const FString& Data)
{
    Shelf Next;
    TArray<FString> Lines,F;
    Data.ParseIntoArrayLines(Lines,false);
    if(Lines.Num()<2)return false;
    Lines[0].ParseIntoArrayWS(F);
    int64 High,Length;
    if(F.Num()!=2||!Int(F[0],1,MAX_int32,High)||!Int(F[1],0,MaxLibrary,Length))return false;
    Next.Next=int(High);
    int Cursor=2,Total=0;
    TSet<int> Unique;
    for(int I=0;I<Length;I++)
    {
        if(!Lines.IsValidIndex(Cursor))return false;
        Lines[Cursor++].ParseIntoArray(F,TEXT("|"),false);
        Design& D=Next.Cards.AddDefaulted_GetRef();
        if(F.Num()==1&&F[0]==TEXT("-"))continue;
        int64 Id,Parts;
        if(F.Num()!=3||!Int(F[0],1,High-1,Id)||Unique.Contains(int(Id))||!Int(F[1],1,4096,Parts)||!ValidName(F[2]))return false;
        D.Id=int(Id);D.Name=F[2];Unique.Add(D.Id);
        Total+=Parts;
        if(Total>65536)return false;
        for(int J=0;J<Parts;J++)
        {
            if(!Lines.IsValidIndex(Cursor))return false;
            Lines[Cursor++].ParseIntoArrayWS(F);
            int64 V[6];
            if(F.Num()!=6)return false;
            for(int K=0;K<6;K++)
                if(!Int(F[K],K<3?1:-20000000000LL,K<3?2000:20000000000LL,V[K]))return false;
            D.Plan.Parts.Add(FStudyPlanPart{FIntVector(int(V[0]),int(V[1]),int(V[2])),V[3],V[4],V[5]});
        }
        FString Why;
        List Before=D.Plan.Parts;
        if(!Validate(D.Plan,Why,false) || Before!=D.Plan.Parts)return false;
    }
    if(Cursor!=Lines.Num())return false;
    Lines[1].ParseIntoArrayWS(F);
    if(F.Num()!=9)return false;
    for(int I=0;I<9;I++)
    {
        int64 Id=0;
        if(!Int(F[I],0,High-1,Id) || (Id && (!Unique.Contains(int(Id))||Next.Slot(int(Id)))))return false;
        Next.Bar[I]=int(Id);
    }
    U.Bag=MoveTemp(Next);
    return true;
}
void FRoomStudio::LoadShelf()
{
    if(!B.Leased())return;
    U.Defaults();
    ShelfFile.Open(B.WorldDirectory,TEXT("Shelf"),[this](const FString& S){return DecodeShelf(S);});
    int Imported=0;
    if(ShelfFile.Missing())
    {
        for(int I=0;I<6;I++)
        {
            Design D;
            if(I<3)
            {
                if(B.Presets.Values[I].X<1)continue;
                D.Plan.Parts.Add(FStudyPlanPart{B.Presets.Values[I],0,0,0});
            }
            else D.Plan=B.Plans.Slots[I-3];
            FString Why;
            if(!D.Plan.Parts.Num()||!Validate(D.Plan,Why,false))continue;
            D.Id=U.Bag.Next++;
            D.Name=FString::Printf(TEXT("旧%s %d"),I<3?TEXT("规格"):TEXT("图纸"),I+4);
            U.Bag.Cards.Add(D);++Imported;
        }
        if(Imported)WriteShelf();
    }
    if(ShelfFile.Source==TEXT("Protected"))Toast(TEXT("方案库损坏，原件保留，已载入初始样式"));
    if(ShelfFile.Source==TEXT("Backup"))Toast(TEXT("已从备份恢复方案库"));
    UE_LOG(LogTemp,Display,TEXT("ShelfLoad count=%d next=%d imported=%d"),Count(),U.Bag.Next,Imported);
}
bool FRoomStudio::WriteShelf()
{
    if(!B.Leased())return false;
    const auto& S=U.Bag;
    FString Out=FString::Printf(TEXT("%d %d\n"),S.Next,S.Cards.Num());
    for(int I=0;I<9;I++)Out+=FString::Printf(TEXT("%d%s"),S.Bar[I],I==8?TEXT(""):TEXT(" "));
    for(const auto& D:S.Cards)
    {
        if(!D.Id){Out+=TEXT("\n-");continue;}
        Out+=FString::Printf(TEXT("\n%d|%d|%s"),D.Id,D.Plan.Parts.Num(),*D.Name);
        for(const auto& Q:D.Plan.Parts)Out+=FString::Printf(TEXT("\n%d %d %d %lld %lld %lld"),Q.Size.X,Q.Size.Y,Q.Size.Z,Q.X,Q.Y,Q.Z);
    }
    bool OK=ShelfFile.Save(Out);
    UE_LOG(LogTemp,Display,TEXT("ShelfWrite ok=%d sequence=%lld cards=%d next=%d slots=%d,%d,%d,%d,%d,%d,%d,%d,%d world=%lld stock=%lld"),
        int(OK),ShelfFile.Sequence,Count(),S.Next,S.Bar[0],S.Bar[1],S.Bar[2],S.Bar[3],S.Bar[4],S.Bar[5],S.Bar[6],S.Bar[7],S.Bar[8],B.Sequence,B.BalanceMM3);
    if(!OK)Toast(TEXT("方案未保存 · F5 重试"));
    return OK;
}
int FRoomStudio::Count() const
{
    int N=0; for(const auto& D:U.Bag.Cards)if(D.Id)N++; return N;
}
int FRoomStudio::At(int Cell) const
{
    if(Cell>=BarBase && Cell<BarBase+9)return U.Bag.Bar[Cell-BarBase];
    return U.Bag.Cards.IsValidIndex(Cell)?U.Bag.Cards[Cell].Id:0;
}
int FRoomStudio::Locate(int Id) const
{
    return U.Bag.Cards.IndexOfByPredicate([Id](const Design& D){return Id && D.Id==Id;});
}
FString FRoomStudio::Affected(int Id) const
{
    int I=U.Bag.Slot(Id);
    return I?FString::Printf(TEXT("会影响快捷格 %d，已放置的作品不变"),I):TEXT("未上快捷栏，已放置的作品不变");
}
void FRoomStudio::Remember()
{
    if(Past.Num()>=32)Past.RemoveAt(0);
    Past.Add(U.Bag);Future.Reset();
    U.BareHands();
}
bool FRoomStudio::Assign(int Id,int Target)
{
    if(!U.Bag.Find(Id) || Target<0 || Target>=9)return false;
    if(U.Bag.Bar[Target]==Id)return false;
    Remember();
    for(int& Item:U.Bag.Bar)if(Item==Id)Item=0;
    U.Bag.Bar[Target]=Id;
    Source=-1;Fresh=0;Picked=Id;
    return WriteShelf();
}
void FRoomStudio::Exchange(int From,int To)
{
    if(From==To||!At(From)||To<0||To>=BarBase+9)return;
    if(To>=BarBase && From<BarBase){Assign(At(From),To-BarBase);return;}
    if(From>=BarBase && To<BarBase)
    {
        if(At(To))Assign(At(To),From-BarBase);
        else Toast(TEXT("移出快捷栏请点右键"));
        return;
    }
    Remember();
    if(From>=BarBase)Swap(U.Bag.Bar[From-BarBase],U.Bag.Bar[To-BarBase]);
    else
    {
        if(To>=MaxLibrary)return;
        if(!U.Bag.Cards.IsValidIndex(To))U.Bag.Cards.SetNum(To+1);
        U.Bag.Cards.Swap(From,To);
    }
    Picked=At(To);Source=-1;Fresh=0;
    WriteShelf();
}
void FRoomStudio::ChangeCell(int Cell,bool Right)
{
    int Id=At(Cell);
    if(Right)
    {
        if(Cell>=BarBase && Id)
        {
            Remember();U.Bag.Bar[Cell-BarBase]=0;
            WriteShelf();
        }
        Source=-1;Fresh=Picked=0;return;
    }
    if(Shift() && Id && Cell<BarBase)
    {
        if(U.Bag.Slot(Id)){Toast(TEXT("此方案已在快捷栏"));return;}
        for(int i=0;i<9;i++)if(!U.Bag.Bar[i]){Assign(Id,i);return;}
        Toast(TEXT("快捷栏已满，请拖到指定位置"));return;
    }
    if(Source>=0)
    {
        if(Source!=Cell)Exchange(Source,Cell);
        Source=-1;return;
    }
    Fresh=0;Source=Id?Cell:-1;Picked=Id;
}
void FRoomStudio::Undo(bool Forward)
{
    if(U.Page==Page::Bag)
    {
        auto& A=Forward?Future:Past;auto& D=Forward?Past:Future;
        if(!A.Num()){Toast(TEXT("没有更多整理记录"));return;}
        D.Add(U.Bag);
        const int Next=U.Bag.Next;U.Bag=A.Pop();U.Bag.Next=FMath::Max(U.Bag.Next,Next);
        Picked=Fresh=0;Source=-1;Sheet=FMath::Min(Sheet,FMath::Max(0,U.Bag.Cards.Num()-1)/27);
        U.BareHands();WriteShelf();return;
    }
    if(U.Page==Page::Basic)
    {
        auto& A=Forward?InputFuture:InputPast;auto& D=Forward?InputPast:InputFuture;
        if(!A.Num())return;
        auto S=A.Pop();D.Add(Snapshot());
        Field=S.Axis;Size=S.Values;Invalid=S.Problem;
        for(int i=0;i<3;++i)Digits[i]=S.Text[i];
        Typing=true;return;
    }
    if(U.Page!=Page::Shop)return;
    auto& A=Forward?Later:Earlier;auto& D=Forward?Earlier:Later;
    if(!A.Num())return;
    D.Add(Work);Work=A.Pop();ChangedWork=true;Invalid.Reset();
}
void FRoomStudio::ChooseCard(int Id)
{
    const auto* D=U.Bag.Find(Id);if(!D)return;
    U.BareHands();
    U.Slot=U.Bag.Slot(Id);U.Temp=U.Slot==0;U.ItemName=D->Name;
    if(D->Single())B.SizeMM=D->Plan.Parts[0].Size;
    else
    {
        B.Clipboard=D->Plan;B.PlanSlot=FStudyBuilder::Temporary;B.bPlanSnap=B.bSnap;
        B.ResetTransform();B.RefreshPlan(P,true);
    }
    B.Update(P,0);U.Open(Page::Play);
}
void FRoomStudio::Save(bool Overwrite)
{
    if(!Invalid.IsEmpty()){Toast(Invalid);return;}
    const bool Custom=U.Page==Page::Shop;
    if(!ValidName(Title)){Toast(TEXT("请填写 1–32 字名称，不含竖线"));return;}
    Design D;D.Name=Title;
    if(Custom)D.Plan.Parts=Work.Parts;
    else D.Plan.Parts.Add({Size,0,0,0});
    FString Why;
    if(!Validate(D.Plan,Why,true)){Toast(Why);return;}
    int AtIndex=Overwrite?Locate(Editing):U.Bag.Cards.IndexOfByPredicate([](const Design& Q){return !Q.Id;});
    if(Overwrite && AtIndex<0){Toast(TEXT("原方案已移除"));return;}
    if(AtIndex<0)AtIndex=U.Bag.Cards.Num();
    int N=D.Plan.Parts.Num();
    for(const auto& V:U.Bag.Cards)if(!Overwrite||V.Id!=Editing)N+=V.Plan.Parts.Num();
    if(N>65536 || AtIndex>=MaxLibrary || U.Bag.Next==MAX_int32){Toast(TEXT("方案库已满，请整理后重试"));return;}
    Remember();
    D.Id=Overwrite?Editing:U.Bag.Next++;
    if(AtIndex==U.Bag.Cards.Num())U.Bag.Cards.Add(D);
    else U.Bag.Cards[AtIndex]=D;
    Sheet=AtIndex/27;Source=-1;Fresh=Picked=D.Id;ChangedWork=false;
    UE_LOG(LogTemp,Display,TEXT("ShelfEdit action=%s id=%d position=%d page=%d count=%d cost=%lld world=%lld stock=%lld"),
        Overwrite?TEXT("Replace"):TEXT("Save"),D.Id,AtIndex,Sheet+1,D.Plan.Parts.Num(),D.Plan.Cost,B.Sequence,B.BalanceMM3);
    U.Open(Page::Bag);
    if(WriteShelf())Toast(TEXT("已存入背包 · 拖到下方快捷格，或按对应键"));
}
void FRoomStudio::Erase()
{
    int Index=Locate(Picked);if(Index<0)return;
    Remember();
    for(int& Id:U.Bag.Bar)if(Id==Picked)Id=0;
    U.Bag.Cards[Index]=Design{};
    while(U.Bag.Cards.Num()&&!U.Bag.Cards.Last().Id)U.Bag.Cards.Pop();
    Sheet=FMath::Min(Sheet,FMath::Max(0,U.Bag.Cards.Num()-1)/27);
    Source=-1;Fresh=Picked=0;
    if(WriteShelf())Toast(TEXT("方案已清除，两间房的作品都还在"));
}
