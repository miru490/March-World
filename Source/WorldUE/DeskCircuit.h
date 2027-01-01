#pragma once
// 04-ELEC-01. Pure C++ to let the same solver run in the game and in a small
// deterministic test. The board is a game fixture. Units are integer mm.
#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace DeskCircuit
{
constexpr int Columns=11, Rows=9, Pitch=20, Height=9, HistoryDepth=32;
constexpr int KitSizes[]={24,10,10,4}; // Cu, wood, long Cu, long wood
constexpr int PieceCount=KitSizes[0]+KitSizes[1]+KitSizes[2]+KitSizes[3];
constexpr int WoodCount=KitSizes[1]+KitSizes[3];
constexpr int PoleP=PieceCount, PoleN=PoleP+1, LampA=PoleN+1, LampB=LampA+2, NodeCount=LampB+2;

enum class Material { Cu, Wood };
enum class Feed { Free, Positive, Negative, Fault };
enum class Result { Open, SingleEnd, SameEnd, Powered, Protected };
struct Cell
{
    int X=-1, Y=-1;
    bool Vertical=false;
    bool Present() const {return X>=0;}
    bool operator==(const Cell& B) const {return X==B.X && Y==B.Y && Vertical==B.Vertical;}
};
constexpr int Bin(int Id)
{
    return Id<KitSizes[0]?0:Id<KitSizes[0]+KitSizes[1]?1:Id<PieceCount-KitSizes[3]?2:3;
}
constexpr bool Long(int Id){return Bin(Id)>=2;}
constexpr Material Stock(int Id){return Bin(Id)%2?Material::Wood:Material::Cu;}
constexpr int WoodIndex(int Id){return Id-KitSizes[0]-(Long(Id)?KitSizes[2]:0);}
constexpr int CenterX(int X){return Pitch*(X-Columns/2);}
constexpr int CenterY(int Y){return Pitch*(Y-Rows/2);}

// Axis-aligned material solids, not bounds around arbitrary meshes. These are
// the actual rectangular cores rendered on the board. A raised decorative
// cap and the visual bevel on it have no conductive faces.
struct Solid
{
    int X0,Y0,Z0, X1,Y1,Z1;
    bool Contains(int X,int Y) const
    {
        return X>=X0 && X<X1 && Y>=Y0 && Y<Y1;
    }
};
constexpr int Lower(int A,int B) {return A<B?A:B;}
constexpr int Higher(int A,int B) {return A>B?A:B;}
constexpr int Overlap(int L,int H,int L2,int H2){return Lower(H,H2)-Higher(L,L2);}
enum class Relation { Apart, Face, Penetration };
constexpr Relation Contact(Solid A,Solid B)
{
    const int X=Overlap(A.X0,A.X1,B.X0,B.X1);
    const int Y=Overlap(A.Y0,A.Y1,B.Y0,B.Y1);
    const int Z=Overlap(A.Z0,A.Z1,B.Z0,B.Z1);
    if(X<0||Y<0||Z<0)return Relation::Apart;
    const int Flat=int(X==0)+int(Y==0)+int(Z==0);
    return Flat==0?Relation::Penetration:Flat==1?Relation::Face:Relation::Apart;
}
constexpr Solid Block(int Id,Cell C)
{
    const int X=CenterX(C.X),Y=CenterY(C.Y);
    const int A=Pitch/2+(Long(Id)&&!C.Vertical?Pitch:0);
    const int B=Pitch/2+(Long(Id)&&C.Vertical?Pitch:0);
    return {X-A,Y-B,0,X+A,Y+B,Height};
}
constexpr bool Inside(Solid S)
{
    return S.X0>=-Columns*Pitch/2 && S.X1<=Columns*Pitch/2 &&
           S.Y0>=-Rows*Pitch/2 && S.Y1<=Rows*Pitch/2;
}

// The two faces of a lamp are independent. They never union its nets. In the
// two-lamp tray the two blue return pads are ends of one visible, fixed rail.
struct Port
{
    int Node,Row;
    bool Left;
    Solid Pad() const {return Block(0,{Left?-1:Columns,Row});}
    bool Touches(Solid S) const
    {
        const Solid A=Pad();
        return (Left?S.X0==A.X1:S.X1==A.X0) &&
            Overlap(A.Y0,A.Y1,S.Y0,S.Y1)>0 && Overlap(A.Z0,A.Z1,S.Z0,S.Z1)>0;
    }
};
struct Fixture
{
    std::array<Port,7> Pins{};
    int NumPins=0, Lamps=1;
    explicit Fixture(bool Dual)
    {
        if(!Dual)
        {
            Pins[0]={PoleP,3,true}; Pins[1]={PoleN,6,true};
            Pins[2]={LampA,3,false}; Pins[3]={LampA+1,6,false};
            NumPins=4;
        }
        else
        {
            Lamps=2;
            Pins[0]={PoleP,4,true}; Pins[1]={PoleN,0,true}; Pins[2]={PoleN,8,true};
            Pins[3]={LampA,3,false}; Pins[4]={LampA+1,0,false};
            Pins[5]={LampB,5,false}; Pins[6]={LampB+1,8,false};
            NumPins=7;
        }
    }
};
struct Layout
{
    bool Dual=false;
    std::array<Cell,PieceCount> Pieces{};
    bool operator==(const Layout& B) const {return Dual==B.Dual && Pieces==B.Pieces;}
    int Find(int X,int Y) const
    {
        for(int I=0;I<PieceCount;++I)
            if(Pieces[I].Present() && Block(I,Pieces[I]).Contains(CenterX(X),CenterY(Y)))return I;
        return -1;
    }
    int FirstFree(int Kind) const
    {
        for(int I=0;I<PieceCount;++I)if(Bin(I)==Kind&&!Pieces[I].Present())return I;
        return -1;
    }
    bool Fits(int Id,Cell C) const
    {
        if(Id<0||Id>=PieceCount||C.X<0||C.Y<0||C.X>=Columns||C.Y>=Rows||(!Long(Id)&&C.Vertical))return false;
        const Solid A=Block(Id,C);
        if(!Inside(A))return false;
        for(int I=0;I<PieceCount;++I)if(I!=Id&&Pieces[I].Present() &&
            Contact(A,Block(I,Pieces[I]))==Relation::Penetration)return false;
        return true;
    }
    bool Valid() const
    {
        for(const Cell& P:Pieces)
            if(P.Present()?(P.X>=Columns||P.Y<0||P.Y>=Rows):!(P==Cell{}))return false;
        for(int I=0;I<PieceCount;++I)if(Pieces[I].Present()&&!Fits(I,Pieces[I]))return false;
        return true;
    }
};

// Sole source of the lit state. Every structural edit rebuilds this small
// graph from scratch so splitting, bypasses and recovery require no latch.
struct Supply
{
    std::array<int,NodeCount> Nets{};
    std::array<Result,2> Lamps{Result::Open,Result::Open};
    bool Protected=false;
    bool Lit(int I) const {return Lamps[I]==Result::Powered;}
    Feed Classify(int I) const
    {
        if(Nets[I]==Nets[PoleP])return Protected?Feed::Fault:Feed::Positive;
        return Nets[I]==Nets[PoleN]?Feed::Negative:Feed::Free;
    }
    Result Evaluate(int A,int B) const
    {
        if(Protected)return Result::Protected;
        if(Nets[A]==Nets[B])return Result::SameEnd;
        const Feed L=Classify(A),R=Classify(B);
        if(L==Feed::Free&&R==Feed::Free)return Result::Open;
        if(L==Feed::Free||R==Feed::Free)return Result::SingleEnd;
        return L!=R?Result::Powered:Result::SameEnd;
    }
    void Join(int A,int B)
    {
        const int Old=Nets[B], Next=Nets[A];
        if(Old!=Next)for(int& N:Nets)if(N==Old)N=Next;
    }
};
inline Supply Solve(const Layout& Live,const Fixture& Rig)
{
    Supply S;
    for(int I=0;I<NodeCount;++I)S.Nets[I]=I;
    for(int I=0;I<PieceCount;++I)
    {
        if(!Live.Pieces[I].Present()||Stock(I)!=Material::Cu)continue;
        const Solid A=Block(I,Live.Pieces[I]);
        for(int J=0;J<I;++J)
            if(Live.Pieces[J].Present()&&Stock(J)==Material::Cu&&
                Contact(A,Block(J,Live.Pieces[J]))==Relation::Face)S.Join(I,J);
        for(int J=0;J<Rig.NumPins;++J)
            if(Rig.Pins[J].Touches(A))S.Join(I,Rig.Pins[J].Node);
    }
    S.Protected=S.Nets[PoleP]==S.Nets[PoleN];
    for(int I=0;I<Rig.Lamps;++I)S.Lamps[I]=S.Evaluate(LampA+I*2,LampA+I*2+1);
    return S;
}

// A starting construction, never consulted by the solver. All the blocks
// in it can be picked up, returned to the kit, repositioned and rotated.
inline Layout Example(bool Dual)
{
    Layout L;L.Dual=Dual;
    auto Put=[&](int X,int Y,bool Bar=false,bool Vertical=false)
    {
        const int I=L.FirstFree(Bar?2:0);
        if(I>=0)L.Pieces[I]={X,Y,Vertical};
    };
    auto Line=[&](int Row)
    {
        Put(1,Row,true);Put(4,Row,true);Put(7,Row,true);Put(9,Row);Put(10,Row);
    };
    if(!Dual)
    {
        Put(1,3,true); Put(3,3); Put(4,3);
        Put(6,3); Put(7,3); Put(9,3,true);
        Line(6);
    }
    else
    {
        Line(0);Line(8);
        Put(1,4,true);Put(3,4);Put(4,4);
        Put(6,4);Put(7,4,true,true);
        for(int X=8;X<=10;++X){Put(X,3);Put(X,5);}
    }
    return L;
}
// Identity is the slot in the physical kit. One location per slot, including
// the reserve. No material counters, preview or derived nets are persisted.
inline std::string Pack(const Layout& L)
{
    std::string V=L.Dual?"EC1B":"EC1A";
    for(const auto& C:L.Pieces)
    {
        if(!C.Present()){V+="---";continue;}
        V+=char('A'+C.X);V+=char('1'+C.Y);V+=C.Vertical?'V':'H';
    }
    return V;
}
inline bool Read(const std::string& V,Layout& L)
{
    if(V.size()!=4+PieceCount*3 || V.compare(0,3,"EC1")!=0||(V[3]!='A'&&V[3]!='B'))return false;
    Layout Next;Next.Dual=V[3]=='B';
    for(int I=0;I<PieceCount;++I)
    {
        const int K=4+I*3;
        if(V.compare(K,3,"---")==0)continue;
        if(V[K]<'A'||V[K]>='A'+Columns||V[K+1]<'1'||V[K+1]>='1'+Rows||
            (V[K+2]!='H'&&V[K+2]!='V'))return false;
        Next.Pieces[I]={V[K]-'A',V[K+1]-'1',V[K+2]=='V'};
    }
    if(!Next.Valid())return false;
    L=Next;return true;
}

class Tray
{
    Layout Placed=Example(false);
    std::array<bool,PieceCount> InRoom{};
    std::vector<Layout> Past,Future;
    int Held=-1;
    bool Turn=false;
    static void Keep(std::vector<Layout>& Stack,const Layout& L)
    {
        if(Stack.size()>=HistoryDepth)Stack.erase(Stack.begin());
        Stack.push_back(L);
    }
    bool Commit(const Layout& Next)
    {
        if(!Next.Valid())return false;
        for(int I=0;I<PieceCount;++I)if(InRoom[I]&&Next.Pieces[I].Present())return false;
        Cancel();
        if(Next==Placed)return false;
        Keep(Past,Placed);Placed=Next;Future.clear();return true;
    }
public:
    bool Reserve(const std::array<bool,PieceCount>& Slots)
    {
        if(Slots==InRoom)return true;
        for(int I=0;I<PieceCount;++I)if(Slots[I]&&(Placed.Pieces[I].Present()||I==Held))return false;
        InRoom=Slots;Past.clear();Future.clear();return true;
    }
    bool Borrowed(int I) const {return InRoom[I];}
    const Layout& Saved() const {return Placed;}
    int Hand() const {return Held;}
    bool Picked() const {return Held>=0&&Placed.Pieces[Held].Present();}
    bool Rotated() const {return Turn;}
    bool CanUndo() const {return Held>=0||!Past.empty();}
    bool CanRedo() const {return Held<0&&!Future.empty();}
    Layout Active() const
    {
        Layout L=Placed;
        if(Held>=0)L.Pieces[Held]=Cell{};
        return L;
    }
    Supply Power() const {return Solve(Active(),Fixture(Placed.Dual));}
    int Remaining(int Kind) const
    {
        int Count=0;
        for(int I=0;I<PieceCount;++I)
            if(I!=Held&&Bin(I)==Kind&&!Placed.Pieces[I].Present()&&!InRoom[I])++Count;
        return Count;
    }
    bool Restore(const std::string& Data)
    {
        Layout L;
        if(!Read(Data,L))return false;
        for(int I=0;I<PieceCount;++I)if(InRoom[I]&&L.Pieces[I].Present())return false;
        Cancel();Past.clear();Future.clear();Placed=L;return true;
    }
    void Cancel(){Held=-1;Turn=false;}
    bool Take(int Kind)
    {
        if(Picked())return false;
        for(int I=0;I<PieceCount;++I)
            if(!InRoom[I]&&Bin(I)==Kind&&!Placed.Pieces[I].Present()){Held=I;Turn=false;return true;}
        return false;
    }
    bool Lift(int X,int Y)
    {
        if(Held>=0)return false;
        Held=Placed.Find(X,Y);
        if(Held<0)return false;
        Turn=Placed.Pieces[Held].Vertical;return true;
    }
    bool Rotate()
    {
        if(Held<0||!Long(Held))return false;
        Turn=!Turn;return true;
    }
    bool CanPlace(int X,int Y) const
    {
        return Held>=0&&Placed.Fits(Held,{X,Y,Turn});
    }
    bool Place(int X,int Y)
    {
        if(!CanPlace(X,Y))return false;
        Layout Next=Placed;Next.Pieces[Held]={X,Y,Turn};
        // Putting a lifted piece back on its old spot is still a valid release.
        if(Placed==Next){Cancel();return true;}
        return Commit(Next);
    }
    bool Store(int X,int Y)
    {
        if(Held>=0&&!Picked()){Cancel();return true;}
        const int I=Held>=0?Held:Placed.Find(X,Y);
        if(I<0)return false;
        Layout Next=Placed;Next.Pieces[I]=Cell{};return Commit(Next);
    }
    bool Empty(){Layout L;L.Dual=Placed.Dual;return Commit(L);}
    bool Sample(bool Dual,Layout& L) const
    {
        const auto Seed=Example(Dual);
        L=Layout{};L.Dual=Dual;
        for(int I=0;I<PieceCount;++I)if(Seed.Pieces[I].Present())
        {
            int J=0;
            while(J<PieceCount&&(Bin(J)!=Bin(I)||InRoom[J]||L.Pieces[J].Present()))++J;
            if(J==PieceCount)return false;
            L.Pieces[J]=Seed.Pieces[I];
        }
        return true;
    }
    bool Reset(bool Dual){Layout L;return Sample(Dual,L)&&Commit(L);}
    bool Recall(bool Redo)
    {
        if(Held>=0)
        {
            if(Redo)return false;
            Cancel();return true;
        }
        auto& From=Redo?Future:Past;
        if(From.empty())return false;
        Keep(Redo?Past:Future,Placed);
        Placed=From.back();From.pop_back();return true;
    }
};
}

// R2 | Arbitrary work in the dorm. Coordinates are signed micrometres, with
// Z at the physical bottom, not a grid address or the visible pivot. Snapping
// is an input convenience. No solver or save depends on a desk or build origin.
#include <charconv>
#include <cmath>
#include <algorithm>
namespace FreeCircuit
{
using DeskCircuit::Solid;
using DeskCircuit::Supply;
using DeskCircuit::Material;
using DeskCircuit::Relation;
using DeskCircuit::Contact;
using DeskCircuit::PieceCount;
using DeskCircuit::PoleP;
using DeskCircuit::PoleN;
using DeskCircuit::LampA;
using DeskCircuit::LampB;
constexpr int U=1000, Step=20*U, Depth=10*U;
constexpr int Stroke=2*Step;
constexpr int Source=PieceCount, LampOne=Source+1, LampTwo=LampOne+1, FieldSize=LampTwo+1;
struct Pose
{
    int X=0,Y=0,Z=0,Dir=0;
    bool Present=false;
    int Retract=0; // trial telescoping bar, millimetres withdrawn from its 60 mm nominal length
    bool operator==(const Pose&) const = default;
};
constexpr int DX(int D){return (D&1)?0:(D&2)?-1:1;}
constexpr int DY(int D){return (D&1)?(D&2)?-1:1:0;}
// Direction in a freshly selected screen-relative basis. A rail runs from
// the far side toward the player, independently of either lamp facing.
constexpr int InitialHeading(int ViewRight,int Slot)
{
    if(Slot==8)return (ViewRight+1)%4;
    if(Slot==2||Slot==9)return (ViewRight+2)%4;
    return ViewRight;
}
constexpr bool Copper(int I){return I>=0&&I<PieceCount&&DeskCircuit::Stock(I)==Material::Cu;}
constexpr bool Device(int I){return I>=Source;}
constexpr bool ValidPose(int I,Pose P)
{
    if(I<0||I>=FieldSize)return false;
    if(!P.Present)return P==Pose{};
    if(P.Retract<0||P.Retract>40||(P.Retract&&(I>=PieceCount||DeskCircuit::Bin(I)!=2)))return false;
    return P.X>=-8000*U&&P.X<=8000*U&&P.Y>=-8000*U&&P.Y<=8000*U&&
        P.Z>=-1000*U&&P.Z<=6000*U&&P.Dir>=0&&P.Dir<4;
}
constexpr Solid Body(int I,Pose P)
{
    const bool DevicePart=Device(I),Bar=!DevicePart&&DeskCircuit::Long(I);
    const int Half=(60-P.Retract)*(U/2);
    const int W=DevicePart?30*U:(Bar&&!(P.Dir&1))?Half:10*U;
    const int H=DevicePart?30*U:(Bar&&(P.Dir&1))?Half:10*U;
    return {P.X-W,P.Y-H,P.Z,P.X+W,P.Y+H,P.Z+Depth};
}
// Two real boxes: foot and enclosed upper housing. Recessed terminals are
// faces of the foot. Only the exposed strip on the indicated edge conducts.
constexpr Solid Housing(int I,Pose P)
{
    const int D=(I==Source?15:17)*U;
    return {P.X-D,P.Y-D,P.Z+Depth,P.X+D,P.Y+D,P.Z+(I==Source?24:56)*U};
}
constexpr bool Interlock(int I,Pose A,int J,Pose B)
{
    if(Contact(Body(I,A),Body(J,B))==Relation::Penetration)return true;
    if(Device(I)&&Contact(Housing(I,A),Body(J,B))==Relation::Penetration)return true;
    if(Device(J)&&Contact(Body(I,A),Housing(J,B))==Relation::Penetration)return true;
    return Device(I)&&Device(J)&&Contact(Housing(I,A),Housing(J,B))==Relation::Penetration;
}
constexpr bool TouchPad(Pose P,int Pad,Solid Metal)
{
    const int A=DX(P.Dir),B=DY(P.Dir),Shift=(Pad?20:-20)*U;
    const int X=P.X+A*30*U-B*Shift,Y=P.Y+B*30*U+A*Shift;
    if(DeskCircuit::Overlap(P.Z,P.Z+Depth,Metal.Z0,Metal.Z1)<=0)return false;
    if(A!=0)return (A>0?Metal.X0:Metal.X1)==X&&
        DeskCircuit::Overlap(Y-8*U,Y+8*U,Metal.Y0,Metal.Y1)>0;
    return (B>0?Metal.Y0:Metal.Y1)==Y&&
        DeskCircuit::Overlap(X-8*U,X+8*U,Metal.X0,Metal.X1)>0;
}
inline bool RestsOn(const Solid& A,const Solid& B)
{
    return A.Z0==B.Z1 && Contact(A,B)==Relation::Face;
}


// MOTOR-01. Each occupied bit is one existing short bar. Offcuts travel
// with the individual part, and go back with it on disassembly.
struct Armature
{
    int Key=0,Stand=0,Shaft=0;
    std::array<int,6> Bars{};
    std::array<int,2> Turns{16,16},Diameter{40,40},Gauge{10,10},Sense{1,1};
    std::array<int,4> Leads{-1,-1,-1,-1};
    int A=0,B=0,Phase=0,Brush=0;
    bool operator==(const Armature&) const=default;
    int CopperMM3(int Part) const
    {
        if(Part>=2)return Part<4?775:520;
        const double Wire=Gauge[Part]*.1;
        return int(std::ceil((3.141592654*Diameter[Part]*Turns[Part]+(Part?160:600))*.785398164*Wire*Wire));
    }
    int Required(int Part) const{return (CopperMM3(Part)+3999)/4000;}
    int Mask()const{int M=0;for(int N:Bars)M|=N;return M;}
    bool Valid(int& Used)const
    {
        if(Key<=0||Stand<=0||Shaft<=0||Stand==Shaft||Phase< -3||Phase>3||Brush<0||Brush>2||
           A<0||B<0||A>2||B>2||(A&&!Bars[2])||(B&&!Bars[3])||((A||B)&&!Bars[1])||!Mask())return false;
        for(int J=0;J<2;J++)if(Turns[J]<8||Turns[J]>40||Turns[J]%4||Diameter[J]<32||Diameter[J]>44||
            Diameter[J]%4||Gauge[J]<6||Gauge[J]>14||Gauge[J]%2||(Sense[J]!=1&&Sense[J]!=-1))return false;
        for(int I=0;I<6;I++)
        {
            if(Bars[I]<0||Bars[I]>=1<<24||(Bars[I]&Used))return false;
            int Count=0;for(int V=Bars[I];V;V&=V-1)++Count;
            if(Count&&Count!=Required(I))return false;
            Used|=Bars[I];
        }
        for(int I=0;I<4;I++)if(Leads[I]<-1||(Leads[I]>=0&&(!Copper(Leads[I])||!Bars[I<2?0:I+2])))return false;
        return true;
    }
    template<class F> void Visit(F Fn)
    {
        Fn(Key);Fn(Stand);Fn(Shaft);
        for(auto* Pair:{&Turns,&Diameter,&Gauge,&Sense})for(auto& V:*Pair)Fn(V);
        for(auto& V:Bars)Fn(V);
        for(auto& V:Leads)Fn(V);
        Fn(A);Fn(B);Fn(Phase);Fn(Brush);
    }
};
struct BrushState
{
    int Left=0,Right=0,H=0;
    bool Fault=false;
};
inline BrushState Commutator(const Armature& M,double Deg)
{
    BrushState C;
    const double Axis=Deg+M.Phase*15.;
    auto ContactAt=[&](double At)
    {
        int Bits=0;
        for(int I=0;I<2;++I)
            if(M.Bars[2+I]&&std::abs(std::remainder(Axis+I*180.-At,360.))<88.)Bits|=1<<I;
        return Bits;
    };
    // Brush 1 fixed to +X. Brush 2 can be lifted or mounted on the wrong shoe.
    if(M.Bars[4])C.Left=ContactAt(0.);
    if(M.Bars[5]&&M.Brush!=1)C.Right=ContactAt(M.Brush==2?12.:180.);
    C.Fault=(C.Left&C.Right)!=0||C.Left==3||C.Right==3;
    if(C.Left&&C.Right&&M.A&&M.B)
    {
        if(M.A==M.B)C.Fault=true;
        if(!C.Fault)C.H=(C.Left==1?1:-1)*(M.A==1?1:-1);
    }
    return C;
}
inline int Polarity(const Supply& S,int First,int Second)
{
    if(First<0||Second<0||S.Protected)return 0;
    auto A=S.Classify(First),B=S.Classify(Second);
    using DeskCircuit::Feed;
    return A==Feed::Positive&&B==Feed::Negative?1:A==Feed::Negative&&B==Feed::Positive?-1:0;
}
struct Flux
{
    double Is=0.,Ir=0.,K=0.,Torque=0.;
};
inline Flux Field(const Armature& M,int Stator,int Rotor,int H,double Projection,double Coupling,double Omega)
{
    Flux V;
    auto Ratio=[&](int J){return (M.Diameter[J]/40.)*(M.Turns[J]/16.);};
    auto Resistance=[&](int J){return .25+.75*Ratio(J)*100./(M.Gauge[J]*M.Gauge[J]);};
    auto Limit=[](double X){return std::clamp(X,-1.25,1.25);};
    V.Is=Limit(Stator/Resistance(0));
    const double B=Coupling*M.Sense[0]*M.Turns[0]/16.*40./M.Diameter[0]*V.Is;
    V.K=std::clamp(.06*M.Sense[1]*M.Turns[1]/16.*std::pow(M.Diameter[1]/40.,2)*B*Projection,-.10,.10);
    if(H&&Rotor)V.Ir=Limit((Rotor*H-V.K*Omega)/Resistance(1));
    // The virtual source sets the mechanical scale, not a real-world rating.
    V.Torque=.011*V.K*V.Ir;
    return V;
}


struct Layout
{
    std::vector<Armature> Drives;
    std::array<int,FieldSize> Hosts{};
    // A guide can be operated by hand or assigned a momentary control.
    // Index by actual copper identity, independent of selection order.
    std::array<int,DeskCircuit::KitSizes[0]> Controls{};
    static constexpr bool Button(int Code)
    {
        return Code=='J'||Code=='K'||Code=='G'||Code=='H'||Code=='P'||Code=='B'||Code=='A'||Code=='D'||Code=='S'||Code=='W';
    }
    bool Mounted()const{for(int M:Hosts)if(M)return true;return false;}
    Armature* FindDrive(int Key){for(auto& M:Drives)if(M.Key==Key)return &M;return nullptr;}
    int Worked()const{int Bits=0;for(const auto& M:Drives)Bits|=M.Mask();return Bits;}
    std::array<Pose,FieldSize> Nodes{};
    int Slider=-1, Offset=0;
    // Every guide is identified by the copper prism it owns. The editor
    // can focus one, but all have separate motion and travel.
    std::array<int,DeskCircuit::KitSizes[0]> Parked{};
    bool Rail(int I)const{return I>=0&&I<int(Parked.size())&&(Slider==I||Parked[I]>0);}
    int Travel(int I)const{return I==Slider?Offset:Rail(I)?Parked[I]-1:0;}
    void Focus(int I)
    {
        if(I==Slider||I<0||I>=int(Parked.size()))return;
        if(Slider>=0)Parked[Slider]=1+Offset;
        Slider=I;Offset=Parked[I]?Parked[I]-1:0;Parked[I]=0;
    }
    bool operator==(const Layout&) const = default;
    void Clear(int I)
    {
        if(I>=0&&I<int(Parked.size())){Parked[I]=0;Controls[I]=0;}
        if(Slider==I)
        {
            Slider=-1;Offset=0;
            for(int J=0;J<int(Parked.size());++J)if(Parked[J]){Focus(J);break;}
        }
        Nodes[I]={};Hosts[I]=0;
        for(auto& M:Drives)for(int& End:M.Leads)if(End==I)End=-1;
    }
    Pose AtTravel(int T) const
    {
        Pose P=Nodes[Slider];
        P.X+=(T-Offset)*DX(P.Dir);P.Y+=(T-Offset)*DY(P.Dir);
        return P;
    }
    std::array<bool,PieceCount> Reservation() const
    {
        std::array<bool,PieceCount> Taken{};
        for(int I=0;I<PieceCount;++I)Taken[I]=Nodes[I].Present;
        const int Cut=Worked();
        for(int I=0;I<24;++I)if(Cut&(1<<I))Taken[I]=true;
        return Taken;
    }
    bool Fits(int Id,Pose Here) const
    {
        if(Id<0||Id>=FieldSize||!ValidPose(Id,Here)||!Here.Present)return false;
        for(int J=0;J<FieldSize;++J)if(Id!=J&&Nodes[J].Present&&Interlock(Id,Here,J,Nodes[J]))return false;
        return true;
    }
    bool Valid(const DeskCircuit::Layout& Bench) const
    {
        for(int I=0;I<int(Controls.size());++I)if(Controls[I]&&(!Button(Controls[I])||!Rail(I)))return false;
        for(int J=0;J<int(Parked.size());++J)if(Parked[J])
        {
            if(J==Slider||Slider<0||Parked[J]<1||Parked[J]>Stroke+1||!Nodes[J].Present)return false;
            auto P=Nodes[J];P.X-=(Parked[J]-1)*DX(P.Dir);P.Y-=(Parked[J]-1)*DY(P.Dir);
            if(!ValidPose(J,P))return false;
            P.X+=Stroke*DX(P.Dir);P.Y+=Stroke*DY(P.Dir);
            if(!ValidPose(J,P))return false;
        }
        int Cut=0;
        for(const auto& M:Drives)
        {
            if(!M.Valid(Cut))return false;
            for(const auto& Other:Drives)if(&M!=&Other&&(M.Key==Other.Key||M.Shaft==Other.Shaft))return false;
            for(int Lead:M.Leads)if(Lead>=0&&(!Nodes[Lead].Present||Rail(Lead)))return false;
        }
        for(int I=0;I<24;++I)if((Cut&(1<<I))&&(Bench.Pieces[I].Present()||Nodes[I].Present))return false;
        if(Slider<0)
        {
            if(Slider!=-1||Offset!=0)return false;
        }
        else if(Slider>=DeskCircuit::KitSizes[0]||Offset<0||Offset>Stroke||
            !Nodes[Slider].Present||!ValidPose(Slider,Nodes[Slider])||
            !ValidPose(Slider,AtTravel(0))||!ValidPose(Slider,AtTravel(Stroke)))return false;
        for(int I=0;I<FieldSize;++I)
        {
            if(!ValidPose(I,Nodes[I])||Hosts[I]<0||(Hosts[I]&&!Nodes[I].Present))return false;
            if(!Nodes[I].Present)continue;
            if(I<PieceCount&&Bench.Pieces[I].Present())return false;
            if(!Fits(I,Nodes[I]))return false;
        }
        return true;
    }
    int At(Pose P) const
    {
        for(int I=0;I<FieldSize;++I)if(Nodes[I].Present)
        {
            auto B=Body(I,Nodes[I]);
            if(P.Z>=B.Z0&&P.Z<B.Z1&&B.Contains(P.X,P.Y))return I;
        }
        return -1;
    }
    int Available(const DeskCircuit::Layout& Bench,int Bin) const
    {
        const auto Used=Reservation();
        for(int I=0;I<PieceCount;++I)if(!Used[I]&&!Bench.Pieces[I].Present()&&DeskCircuit::Bin(I)==Bin)return I;
        return -1;
    }
    // Input roots are sampled from the real room and fixed player timber.
    // Repeatedly add flat layers from below, never a side-only overhang.
    using Flags=std::array<bool,FieldSize>;
    Flags Supported(Flags Roots) const
    {
        bool More=true;
        while(More)
        {
            More=false;
            for(int I=0;I<FieldSize;++I)if(Nodes[I].Present&&!Roots[I])
                for(int J=0;J<PieceCount;++J)if(Roots[J]&&Nodes[J].Present&&
                    RestsOn(Body(I,Nodes[I]),Body(J,Nodes[J])))
                {
                    Roots[I]=true;More=true;break;
                }
        }
        return Roots;
    }
};

// Unordered pairs of copper solids and the actual oriented pads form
// the electrical graph. The load never bridges its own terminals.
inline Supply Solve(const Layout& L)
{
    Supply S;
    for(int I=0;I<DeskCircuit::NodeCount;++I)S.Nets[I]=I;
    for(int I=0;I<PieceCount;++I)if(Copper(I)&&L.Nodes[I].Present)
    {
        const Solid A=Body(I,L.Nodes[I]);
        for(int J=0;J<I;++J)if(Copper(J)&&L.Nodes[J].Present&&
            Contact(A,Body(J,L.Nodes[J]))==Relation::Face)S.Join(I,J);
        for(int D=Source;D<FieldSize;++D)if(L.Nodes[D].Present)
            for(int K=0;K<2;++K)if(TouchPad(L.Nodes[D],K,A))S.Join(I,PoleP+(D-Source)*2+K);
    }
    S.Protected=S.Nets[PoleP]==S.Nets[PoleN];
    for(int J=0;J<2;++J)if(L.Nodes[LampOne+J].Present)S.Lamps[J]=S.Evaluate(LampA+J*2,LampA+J*2+1);
    return S;
}
inline std::string Encode(const Layout& L)
{
    std::string R="W1";
    bool Variable=false;
    for(const auto& P:L.Nodes)if(P.Retract)Variable=true;
    if(L.Slider>=0||Variable)R=(Variable?"W3,":"W2,")+std::to_string(L.Slider)+","+std::to_string(L.Offset);
    for(int I=0;I<FieldSize;++I)if(L.Nodes[I].Present)
    {
        const auto& P=L.Nodes[I];
        for(int N:{I,P.X,P.Y,P.Z,P.Dir}){R+=',';R+=std::to_string(N);}
        if(Variable){R+=',';R+=std::to_string(P.Retract);}
    }
    for(int I=0;I<int(L.Parked.size());++I)if(L.Parked[I])R+="!R1,"+std::to_string(I)+","+std::to_string(L.Parked[I]-1);
    for(int I=0;I<int(L.Controls.size());++I)if(L.Controls[I])R+="!K1,"+std::to_string(I)+","+std::to_string(L.Controls[I]);
    for(int I=0;I<FieldSize;++I)if(L.Hosts[I])R+="!H1,"+std::to_string(I)+","+std::to_string(L.Hosts[I]);
    for(auto M:L.Drives)
    {
        R+="!M1";
        M.Visit([&](int N){R+=',';R+=std::to_string(N);});
    }
    return R;
}
inline bool Decode(const std::string& Text,const DeskCircuit::Layout& Bench,Layout& Out)
{
    if(Text.size()<2||Text.size()>800000||Text[0]!='W'||Text[1]<'1'||Text[1]>'3')return false;
    const char* At=Text.data()+2;
    const char* End=Text.data()+Text.size();
    Layout Candidate;
    if(Text[1]!='1')
    {
        for(int* N:{&Candidate.Slider,&Candidate.Offset})
        {
            if(At==End||*At++!=',')return false;
            auto Parsed=std::from_chars(At,End,*N);
            if(Parsed.ec!=std::errc())return false;
            At=Parsed.ptr;
        }
    }
    int Last=-1;
    while(At<End&&*At!='!')
    {
        int V[6]={};
        for(int J=0;J<(Text[1]=='3'?6:5);++J)
        {
            if(At==End||*At++!=',')return false;
            const auto Parsed=std::from_chars(At,End,V[J]);
            if(Parsed.ec!=std::errc())return false;
            At=Parsed.ptr;
        }
        if(V[0]<=Last||V[0]>=FieldSize)return false;
        Last=V[0];Candidate.Nodes[Last]={V[1],V[2],V[3],V[4],true,V[5]};
    }
    while(At<End)
    {
        if(End-At>=4&&At[0]=='!'&&(At[1]=='H'||At[1]=='R'||At[1]=='K')&&At[2]=='1'&&At[3]==',')
        {
            const bool Guide=At[1]=='R';int I=-1,Host=0;At+=4;
            auto First=std::from_chars(At,End,I);if(First.ec!=std::errc()||First.ptr==End||*First.ptr!=','||I<0||I>=FieldSize)return false;
            auto Second=std::from_chars(First.ptr+1,End,Host);if(Second.ec!=std::errc())return false;
            if(At[-3]=='K')
            {
                if(I>=int(Candidate.Controls.size())||Candidate.Controls[I]||!Layout::Button(Host))return false;
                Candidate.Controls[I]=Host;
            }
            else if(Guide)
            {
                if(I>=int(Candidate.Parked.size())||Candidate.Parked[I]||Host<0||Host>Stroke)return false;
                Candidate.Parked[I]=1+Host;
            }
            else
            {
                if(Candidate.Hosts[I]||Host<=0)return false;
                Candidate.Hosts[I]=Host;
            }
            At=Second.ptr;continue;
        }
        if(End-At<3||*At++!='!'||*At++!='M'||*At++!='1')return false;
        Armature M;
        bool Good=true;
        M.Visit([&](int& N)
        {
            if(!Good||At==End||*At++!=','){Good=false;return;}
            auto V=std::from_chars(At,End,N);
            if(V.ec!=std::errc()){Good=false;return;}
            At=V.ptr;
        });
        if(!Good)return false;
        Candidate.Drives.push_back(M);
    }
    if(!Candidate.Valid(Bench)||Encode(Candidate)!=Text)return false;
    Out=Candidate;return true;
}

// Exact translational sweep of two axis-aligned rectangular solids.
// Positive area on the two transverse axes is required for an obstacle.
// A side brush on a parallel conductor is allowed while sliding along it.
inline int Clearance(Solid From,Solid Stop,int Direction,int Cap,int Slop=0)
{
    const bool Y=(Direction&1)!=0;
    if(DeskCircuit::Overlap(From.Z0,From.Z1,Stop.Z0,Stop.Z1)<=Slop)return Cap;
    const int Across=Y?DeskCircuit::Overlap(From.X0,From.X1,Stop.X0,Stop.X1):
        DeskCircuit::Overlap(From.Y0,From.Y1,Stop.Y0,Stop.Y1);
    if(Across<=Slop)return Cap;
    int A=Y?From.Y0:From.X0,B=Y?From.Y1:From.X1;
    int C=Y?Stop.Y0:Stop.X0,D=Y?Stop.Y1:Stop.X1;
    if(Direction&2){if(C>=B)return Cap;return DeskCircuit::Lower(Cap,DeskCircuit::Higher(0,A-D));}
    if(D<=A)return Cap;
    return DeskCircuit::Lower(Cap,DeskCircuit::Higher(0,C-B));
}
// One impulse followed only by drag. Units here are millimetres and seconds,
// not degrees or ticks. Reaching a stop and bridging two electrodes are different events.
struct Glide
{
    double Speed=0.,Residue=0.;
    static double Launch(double AxialImpulse)
    {
        // The wood simulation uses .6 mass units/mm^3. Use the same convention
        // for a 20x20x10 copper core. Guide losses limit the transmitted speed.
        constexpr double CopperMass=20.*20.*10.*8.96;
        const double SpeedMM=std::abs(AxialImpulse)/(CopperMass*6.4);
        return SpeedMM<15.?0.:std::min(SpeedMM,240.);
    }
    int Advance(double Dt,int Remaining)
    {
        constexpr double Drag=400.;
        const double H=std::min({std::max(Dt,0.),.08,Speed/Drag});
        const double End=std::max(0.,Speed-H*Drag);
        const double Length=Residue+.5*(Speed+End)*H*U;
        Speed=End<.000001?0.:End;
        const int StepUM=static_cast<int>(Length);
        Residue=Length-StepUM;
        return std::min(Remaining,StepUM);
    }
};
struct RailStep
{
    double Speed=0.,Remainder=0.;
    // Bounded drive and braking in game mm/s. The world still sweeps this
    // proposed displacement and samples the collider before any solve.
    int Advance(double Dt,int Remaining)
    {
        double Time=Dt>.08?.08:Dt,Distance=Remainder;
        while(Time>1.e-8)
        {
            const double H=Time<1./240.?Time:1./240.;
            const double Old=Speed;
            const double Left=(Remaining-Distance)/U;
            const double Want=Left<.1?10.:Left>14.?152.:std::sqrt(2.*880.*Left);
            Speed+=std::clamp(Want-Old,-880.*H,880.*H);
            Distance+=.5*(Speed+Old)*H*U;
            Time-=H;
        }
        const int Whole=static_cast<int>(Distance);
        Remainder=Distance-Whole;
        return DeskCircuit::Lower(Remaining,Whole);
    }
};
// A mechanical driver may only push the touching face. End contacts and
// lateral brushes cannot be interchanged. No connection is made by the driver.
constexpr bool DriveFace(Solid From,Solid Driver,int Direction)
{
    if(Contact(From,Driver)!=Relation::Face)return false;
    return Direction==0?Driver.X1==From.X0:Direction==1?Driver.Y1==From.Y0:
           Direction==2?Driver.X0==From.X1:Direction==3&&Driver.Y0==From.Y1;
}
}
