#pragma once
#include "CoreMinimal.h"

// Stable material identities and a closed, axis-aligned reference. Positions,
// dimensions and volume are owned by FStudyBuilder's original FPart entries.
// Local offsets, in mm, from the spindle end. Z denotes the inboard
// face. A mount uses the selected timber itself at any clocking angle.
struct FTimberClip
{
    int32 Id=0,X=0,Y=0,Z=0,Degrees=0;
    int32 Form=0;
    // Same wood pool and density as the box. No extra part is created.
    double Radius(FVector Stock)const
    {
        return Form?FMath::Pow(Stock.X*Stock.Y*Stock.Z*3./(4.*UE_DOUBLE_PI),1./3.):0.;
    }
    FVector SizeOf(FVector Stock)const{return Form?FVector(2.*Radius(Stock)):Stock;}
    bool operator==(const FTimberClip&)const=default;
    bool Valid()const
    {
        return (Form==0||Form==1)&&Id>0&&X>=-60000&&X<=60000&&Y>=-60000&&Y<=60000&&Z>=-60000&&Z<=60000&&Degrees>=-180&&Degrees<=180;
    }
    FVector At(double Length,double Thick)const{return FVector(X,Y,(Length+Thick)*.5+Z);}
    FQuat Rotation()const{return FQuat(FVector::UpVector,FMath::DegreesToRadians(double(Degrees)));}
};


struct FWoodAxis
{
    int32 Post=0,Board=0;
    int32 Axis=2,Span=1,Edge=-1,Face=1;
    int32 Assembly=0,Lower=0,Upper=0,Pin=0;
    bool Continuous=false;
    TArray<FTimberClip> Mounts;
    // PivotMember is the actual material owning a moving bearing. Post
    // identifies the parent's solver body, even when this is a clamp.
    int32 Port=0,Lean=0,BearingYaw=0;
    int32 PivotMember=0,Along=0,Across=0,Height=0;
    bool PoweredType()const{return Continuous;}
    bool PinJoint()const{return Continuous&&PivotMember>0;}
    bool Clamped(int Id)const{return Id>0&&Mounts.ContainsByPredicate([&](const auto& T){return T.Id==Id;});}
    int32 First()const{return Mounts.IsEmpty()?0:Mounts[0].Id;}
    FVector W()const{FVector V(0.);V[Axis]=Face;return V;}
    FVector U()const{FVector V(0.);V[Span]=1.;return V;}
    FVector V()const{return W().Cross(U());}
    FQuat Frame()const{return FRotationMatrix::MakeFromXZ(U(),W()).ToQuat();}
    static FVector Stock(const FIntVector& S)
    {
        if(S.X>S.Z&&S.X>=S.Y)return FVector(S.Y,S.Z,S.X);
        if(S.Y>S.Z)return FVector(S.Z,S.X,S.Y);
        return FVector(S);
    }
    FVector Blank(const FIntVector& D)const{return !Continuous?FVector(D[Span],D[Depth()],D[Axis]):PinJoint()?FVector(D):Stock(D);}
    static FQuat PortFrame(int Code)
    {
        int N=FMath::Abs(Code)-1;
        FVector Up(0.),Right(0.);Up[N]=Code>0?1.:-1.;Right[(N+1)%3]=1.;
        return FRotationMatrix::MakeFromXZ(Right,Up).ToQuat();
    }
    // Input in the carrier's own coordinates. The normal selects a face,
    // the two offsets select an actual point on that face.
    bool Socket(const FWoodAxis& Root,const FVector& StockSize,FVector MountSize,FVector& At,FQuat& Q)const
    {
        if(!PinJoint()||Post!=Root.Board)return false;
        const auto* C=Root.Mounts.FindByPredicate([&](const auto& T){return T.Id==PivotMember;});
        if(!C&&PivotMember!=Root.Board)return false;
        if(C&&C->Form)
        {
            MountSize=C->SizeOf(MountSize);
            if(Port?(Along||Across):(Along!=C->X||Across!=C->Y))return false;
        }
        if(!Port)
        {
            At=Root.Frame().RotateVector(FVector(Along,Across,StockSize.Z*.5+Height));
            Q=Root.Frame();
            if(!C)return !Height&&FMath::Abs(Along)<=StockSize.X*.5&&FMath::Abs(Across)<=StockSize.Y*.5;
            const auto X=C->Rotation().UnrotateVector(FVector(Along-C->X,Across-C->Y,0.));
            return C->Z+MountSize.Z==Height&&FMath::Abs(X.X)<=MountSize.X*.5&&FMath::Abs(X.Y)<=MountSize.Y*.5;
        }
        if(!C)MountSize=StockSize;
        const auto Roll=Root.Frame()*(C?C->Rotation():FQuat::Identity);
        const auto Point=C?Root.Frame().RotateVector(C->At(StockSize.Z,MountSize.Z)):FVector::ZeroVector;
        const int N=FMath::Abs(Port)-1;
        if(FMath::Abs(Along)>MountSize[(N+1)%3]*.5||FMath::Abs(Across)>MountSize[(N+2)%3]*.5)return false;
        const auto FaceFrame=Roll*PortFrame(Port);
        At=Point+FaceFrame.RotateVector(FVector(Along,Across,.5*MountSize[N]));
        Q=FaceFrame*FQuat(FVector::UpVector,FMath::DegreesToRadians(double(BearingYaw)))*
            FQuat(FVector::RightVector,FMath::DegreesToRadians(double(Lean)));
        return true;
    }
    FVector Size(const FIntVector& S)const{return Frame().RotateVector(PinJoint()?FVector(S):Stock(S)).GetAbs();}
    FVector Hub(const FBox& Base,const FIntVector& SizeMM)const
    {
        return Base.GetCenter()+W()*(Base.GetExtent()[Axis]+Stock(SizeMM).Z*3.2)+(U()*Along+V()*Across)*6.4;
    }
    FString Pack()const
    {
        FString S=FString::Printf(TEXT("AXIS 4 %d %d %d %d %d %d %d %d %d %d"),Post,Board,Axis,Face,LinkId,Along,Across,Height,PivotMember,Mounts.Num());
        if(!Continuous)S=FString::Printf(TEXT("AXIS 6 %d %d %d %d %d %d %d %d %d %d %d %d %d"),
            Post,Board,Axis,Span,Edge,Face,Assembly,Lower,Upper,Pin,LinkId,StationUM,Mounts.Num());
        if(Port)S=FString::Printf(TEXT("AXIS 5 %d %d %d %d %d %d %d %d %d %d %d %d %d"),Post,Board,Axis,Face,LinkId,Along,Across,Height,PivotMember,Mounts.Num(),Port,Lean,BearingYaw);
        const bool Shaped=Mounts.ContainsByPredicate([](const auto& C){return C.Form!=0;});
        if(Shaped)S[5]=!Continuous?'9':Port?'8':'7';
        for(const auto& C:Mounts)
        {
            S+=FString::Printf(TEXT(" %d %d %d %d %d"),C.Id,C.X,C.Y,C.Z,C.Degrees);
            if(Shaped)S+=FString::Printf(TEXT(" %d"),C.Form);
        }
        return S;
    }


    int32 LinkId=0,StationUM=0; // signed along the panel's reference axis, measured from its centre
    bool SameLine(const FWoodAxis& Other)const
    {
        return Axis==Other.Axis&&Span==Other.Span&&Edge==Other.Edge&&Face==Other.Face;
    }
    bool operator==(const FWoodAxis&) const=default;
    bool Active() const {return Post>0&&Board>0;}
    bool Contains(int Id) const {return Id>0&&(Id==Post||Id==Board||Clamped(Id)||Id==PivotMember);}
    int Depth() const {return 3-Axis-Span;}
    bool Valid() const
    {
        if(Continuous)
        {
            if(!Active()||Post==Board||Axis<0||Axis>2||Span!=(Axis+1)%3||Edge!=-1||(Face!=1&&Face!=-1)||
               Assembly||Lower||Upper||Pin||StationUM||PivotMember<0||PivotMember==Board||
               Along< -60000||Along>60000||Across< -60000||Across>60000||Height< -60000||Height>60000||
               (!PinJoint()&&Height)||Port< -3||Port>3||Lean< -89||Lean>89||BearingYaw< -180||BearingYaw>180||(!Port&&(Lean||BearingYaw))||(Port&&(!PinJoint()||Height)))return false;
            TSet<int> Seen;
            for(const auto& C:Mounts)
            {
                if(!C.Valid()||C.Id==Post||C.Id==Board||Seen.Contains(C.Id))return false;
                Seen.Add(C.Id);
            }
            return true;
        }
        if(PivotMember||Height||Across||Along||Port||Lean||BearingYaw)return false;
        TSet<int> Used;
        for(const auto& C:Mounts)
        {
            if(!C.Valid()||C.Id==Post||C.Id==Board||Used.Contains(C.Id))return false;
            Used.Add(C.Id);
        }
        const bool Vertical=Axis==2&&(Span==0||Span==1);
        const bool Flap=Span==2&&(Axis==0||Axis==1);
        return Active()&&Post!=Board&&(Vertical||Flap)&&
               FMath::Abs(Edge)==1&&FMath::Abs(Face)==1&&
               ((!Assembly&&!Lower&&!Upper&&!Pin)||(Assembly==1&&Axis==2&&
                    FMath::Abs(Lower)<=1&&FMath::Abs(Upper)<=1&&FMath::Abs(Pin)<=1));
    }
};

// All lengths below are world millimetres. Rotor is a world-space orientation.
// Last collisions are events, independent of a body going to sleep.
struct FWoodAxisReading
{
    FWoodAxis Link;
    FVector Center=FVector::ZeroVector,Pivot=FVector::ZeroVector,Normal=FVector::UpVector;
    FVector Hand=FVector::ZeroVector,Point=FVector::ZeroVector;
    FQuat Rotor=FQuat::Identity;
    double Angle=0.,Speed=0.,Runout=0.,Tilt=0.,Distance=0.,Reach=0.;
    int32 HitId=0,Engaged=0;
    FVector PinMM=FVector::ZeroVector,LowerMM=FVector::ZeroVector,UpperMM=FVector::ZeroVector;
    FVector PinContactMM=FVector::ZeroVector,SeatContactMM=FVector::ZeroVector,StopContactMM=FVector::ZeroVector;
    uint32 TimberHits=0,PawnHits=0,AxleHits=0,BracketHits=0,StopHits=0;
    bool Open=false,Connected=false,Joint=false,InReach=false,Contact=false,Blocked=false;
};
