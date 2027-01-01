// Included only by StudyBuilder. Immutable triangle index of E01, joined by stable ID.
// All narrow phase calculations below use logical mm, not transformed AABBs.
namespace DormSurface
{
    #include "DormDigest.inl"
    struct FFace { FVector V[3]; bool Top; };
    struct FSheet
    {
        const SceneRates::FPart* Part=nullptr;
        FBox Bounds{ForceInit};
        TArray<FFace> Faces;
        uint64 Bit=0;
    };
    struct FIndex
    {
        TArray<FSheet> All;
        bool Good=false;
        FIndex()
        {
            TArray<uint8> Bytes;
            if(!FFileHelper::LoadFileToArray(Bytes,*(FPaths::ProjectContentDir()/TEXT("SceneData/Surface.bin"))))return;
            FSHAHash Sum;
            FSHA1::HashBuffer(Bytes.GetData(),Bytes.Num(),Sum.Hash);
            if(!Sum.ToString().Equals(SurfaceSHA,ESearchCase::IgnoreCase))return;
            TMap<FString,const SceneRates::FPart*> Pending;
            for(const auto& P:SceneRates::Parts)Pending.Add(P.Id,&P);
            int32 Offset=0;
            while(Offset<Bytes.Num())
            {
                auto Pull=[&](void* To,int32 Count){FMemory::Memcpy(To,Bytes.GetData()+Offset,Count);Offset+=Count;};
                ANSICHAR Id[80]; int32 Count;
                Pull(Id,80); Pull(&Count,4);
                auto& S=All.AddDefaulted_GetRef();
                if(!Pending.RemoveAndCopyValue(ANSI_TO_TCHAR(Id),S.Part))return;
                const auto& P=*S.Part;
                S.Bit=P.Unit<0?0:1ULL<<P.Unit;
                S.Bounds=FBox::BuildAABB(FVector(P.X,P.Y,P.Z),FVector(P.SX,P.SY,P.SZ)*.5);
                S.Faces.SetNum(Count);
                for(auto& F:S.Faces)
                {
                    for(FVector& V:F.V){double A[3];Pull(A,24);V=FVector(A[0],A[1],A[2]);}
                    F.Top=Bytes[Offset++]!=0;
                }
            }
            const int32 Total=All.Num();
            const int32 Retired=All.RemoveAll([](const FSheet& S){return DormMapK::Retired(S.Part->Id);});
            Good=Pending.IsEmpty() && Total==596 && Retired==8 && All.Num()==588;
            UE_LOG(LogTemp,Display,TEXT("DormGeometry sha1=%s registered=%d valid=%d"),SurfaceSHA,All.Num(),int(Good));
        }
    };
    const FIndex& Index() { static FIndex Data;return Data; }

    // Separating axes: box normals, triangle normal, and all nine edge pairs.
    bool Cuts(const FFace& F,const FBox& Box)
    {
        const FVector Center=Box.GetCenter(), R=Box.GetExtent();
        FVector V[3]={F.V[0]-Center,F.V[1]-Center,F.V[2]-Center};
        auto Gap=[&](const FVector& N)
        {
            const double H=R|N.GetAbs();
            const double A=V[0]|N,B=V[1]|N,C=V[2]|N;
            return FMath::Min3(A,B,C)>H || FMath::Max3(A,B,C)<-H;
        };
        if(Gap(FVector::UpVector)||Gap(FVector::RightVector)||Gap(FVector::ForwardVector)||
           Gap((V[1]-V[0])^(V[2]-V[0])))return false;
        for(int I=0;I<3;++I)
        {
            const FVector E=V[(I+1)%3]-V[I];
            if(Gap(E^FVector::UpVector)||Gap(E^FVector::RightVector)||Gap(E^FVector::ForwardVector))return false;
        }
        return true;
    }
    // A closed mesh can fully enclose a small box without cutting any of its faces.
    bool Inside(const FSheet& S,const FVector& Point)
    {
        if(!S.Bounds.IsInside(Point))return false;
        double Angle=0;
        for(const auto& F:S.Faces)
        {
            const FVector A=(F.V[0]-Point).GetSafeNormal(), B=(F.V[1]-Point).GetSafeNormal(), C=(F.V[2]-Point).GetSafeNormal();
            Angle+=FMath::Atan2(A|(B^C),1.+(A|B)+(B|C)+(C|A));
        }
        return FMath::Abs(Angle)>3.141592654;
    }
    bool Overlap(const FBox& BoxUU,uint64 Taken)
    {
        const FBox Box(BoxUU.Min/MM+FVector(.01),BoxUU.Max/MM-FVector(.01));
        for(const auto& S:Index().All)
        {
            if((S.Bit&Taken)||!S.Bounds.Intersect(Box))continue;
            if(S.Part->bBox)return true;
            for(const auto& F:S.Faces)if(Cuts(F,Box))return true;
            if(Inside(S,Box.GetCenter()))return true;
        }
        return false;
    }
    bool RestoresInto(const AStudyCharacter& Player,uint64 Bits)
    {
        const auto* Cap=Player.GetCapsuleComponent();
        const double R=Cap->GetScaledCapsuleRadius()/MM;
        const FVector C=Cap->GetComponentLocation()/MM,D(0,0,Cap->GetScaledCapsuleHalfHeight()/MM-R);
        const FBox Bounds(C-D-FVector(R),C+D+FVector(R));
        for(const auto& S:Index().All)
        {
            if(!(S.Bit&Bits)||!S.Bounds.Intersect(Bounds))continue;
            if(Inside(S,C))return true;
            for(const auto& F:S.Faces)
            {
                const FVector* V=F.V;
                for(FVector P:{C-D,C+D})
                    if(FVector::DistSquared(P,FMath::ClosestPointOnTriangleToPoint(P,V[0],V[1],V[2]))<R*R)return true;
                for(int I=0;I<3;++I)
                {
                    FVector X,Y;
                    FMath::SegmentDistToSegmentSafe(C-D,C+D,V[I],V[(I+1)%3],X,Y);
                    if(FVector::DistSquared(X,Y)<R*R)return true;
                }
                FVector Hit,N;
                if(FMath::SegmentTriangleIntersection(C-D,C+D,V[0],V[1],V[2],Hit,N))return true;
            }
        }
        return false;
    }
    // Clip the projected triangle to the board footprint. No area from lines,
    // back faces, the void of a ring, or the space under a chair.
    bool Patch(const FFace& Face,const FBox& Box)
    {
        FVector A[10],B[10]; for(int I=0;I<3;++I)A[I]=Face.V[I];
        int N=3;
        for(int Side=0;Side<4;++Side)
        {
            const int Axis=Side/2;
            const double Edge=Side%2?Box.Max[Axis]:Box.Min[Axis];
            int M=0;
            for(int I=0;I<N;++I)
            {
                FVector P=A[I],Q=A[(I+1)%N];
                double From=P[Axis]-Edge,To=Q[Axis]-Edge;
                if(Side%2){From=-From;To=-To;}
                if(From>=0)B[M++]=P;
                if((From>0 && To<0)||(From<0 && To>0))B[M++]=P+(Q-P)*(From/(From-To));
            }
            if(M<3)return false;
            N=M;
            for(int I=0;I<N;++I)A[I]=B[I];
        }
        FBox Region(A,N);
        double Area=0.;
        for(int I=1;I+1<N;++I)Area+=((A[I]-A[0])^(A[I+1]-A[0])).Z;
        return FMath::Abs(Area)>1.e-10 && Region.GetSize().X>.01 && Region.GetSize().Y>.01;
    }
    const TCHAR* Base(const FBox& BoxUU,uint64 Taken)
    {
        FBox Box(BoxUU.Min/MM,BoxUU.Max/MM);
        Box.Max.Z=Box.Min.Z+.01;
        Box.Min.Z-=.01;
        const FBox Tray=DormKeys::ShellMM();
        if (Tray.Max.Z>=Box.Min.Z && Tray.Max.Z<=Box.Max.Z &&
            FMath::Min(Tray.Max.X,Box.Max.X)-FMath::Max(Tray.Min.X,Box.Min.X)>.01 &&
            FMath::Min(Tray.Max.Y,Box.Max.Y)-FMath::Max(Tray.Min.Y,Box.Min.Y)>.01)return TEXT("KeyCase");
        for(const auto& S:Index().All)
        {
            if((S.Bit&Taken)||!S.Bounds.Intersect(Box))continue;
            for(const auto& F:S.Faces)
                if(F.Top && F.V[0].Z>=Box.Min.Z && F.V[0].Z<=Box.Max.Z && Patch(F,Box))return S.Part->Id;
        }
        return nullptr;
    }
    // Return only the height of an actual flat triangle at the hit location.
    bool HitTop(const SceneRates::FPart& Part,const FVector& HitUU,FBox& Guide)
    {
        const FVector H=HitUU/MM;
        for(const auto& S:Index().All)if(S.Part==&Part)
        {
            for(const auto& F:S.Faces)
            {
                if(!F.Top || FMath::Abs(F.V[0].Z-H.Z)>.01)continue;
                const FVector P=FMath::ClosestPointOnTriangleToPoint(H,F.V[0],F.V[1],F.V[2]);
                if(FVector::DistSquared(P,H)>.0001)continue;
                Guide=FBox(S.Bounds.Min*MM,S.Bounds.Max*MM);
                const double Plane=F.V[0].Z;
                Guide.Max.Z=(FMath::Abs(Plane-FMath::RoundToDouble(Plane))<.0001 ? FMath::RoundToDouble(Plane):Plane)*MM;
                return true;
            }
            break;
        }
        return false;
    }
}
