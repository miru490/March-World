// R/E03: exactly the vertices/surfaces cooked from Lit.bin. Box sets replace their
// triangle soups only on the SAME five mesh batches for which R cooked simple boxes.
namespace HarborSurface
{
    struct FShape
    {
        int32 Mesh=0;
        FBox Bounds{ForceInit};
        TArray<DormSurface::FFace> Triangles;
    };
    struct FIndex
    {
        bool Good=false;
        TArray<FShape> Shapes;
        FIndex()
        {
            TArray<uint8> Data;
            if(!FFileHelper::LoadFileToArray(Data,*(FPaths::ProjectContentDir()/TEXT("SceneData/Harbor.bin"))) ||
               Data.Num()!=28126528 || FMemory::Memcmp(Data.GetData(),"HBR1",4) ||
               FSHA1::HashBuffer(Data.GetData(),Data.Num()).ToString()!=TEXT("80FDABE27C4AC0AAF8846549EE72EFE2144B28B1"))return;
            int32 Cursor=4,Total=0,Boxes=0;
            while(Cursor+60<=Data.Num())
            {
                uint32 Head[3];double B[6];
                FMemory::Memcpy(Head,Data.GetData()+Cursor,12);Cursor+=12;
                FMemory::Memcpy(B,Data.GetData()+Cursor,48);Cursor+=48;
                if(Head[0]>=64||Head[2]>uint32((Data.Num()-Cursor)/36))return;
                FShape& Part=Shapes.AddDefaulted_GetRef();
                Part.Mesh=int32(Head[0]);Part.Bounds=FBox(FVector(B[0],B[1],B[2]),FVector(B[3],B[4],B[5]));
                if(!Head[2]){++Boxes;continue;}
                Total+=int32(Head[2]);
                Part.Triangles.SetNum(Head[2]);
                for(auto& T:Part.Triangles)
                {
                    T.Top=Part.Mesh==48;
                    for(FVector& V:T.V)
                    {
                        float C[3];FMemory::Memcpy(C,Data.GetData()+Cursor,12);Cursor+=12;
                        V=FVector(C[0],C[1],C[2]);
                        T.Top&=FMath::Abs(V.Z-750.)<.001;
                    }
                }
            }
            Good=Shapes.Num()==3041 && Total==776224 && Boxes==8 && Cursor==Data.Num();
            UE_LOG(LogTemp,Display,TEXT("HarborBodies valid=%d solids=%d triangles=%d groups=%d"),int(Good),Boxes,Total,Shapes.Num());
        }
    };
    const FIndex& Index(){static FIndex S;return S;}
    bool Inside(const FShape& S,const FVector& Point)
    {
        if(!S.Bounds.IsInside(Point))return false;
        double Angle=0;
        for(const auto& F:S.Triangles)
        {
            FVector A=(F.V[0]-Point).GetSafeNormal(),B=(F.V[1]-Point).GetSafeNormal(),C=(F.V[2]-Point).GetSafeNormal();
            Angle+=FMath::Atan2(A|(B^C),1.+(A|B)+(B|C)+(C|A));
        }
        return FMath::Abs(Angle)>UE_DOUBLE_PI;
    }
    bool Overlap(const FBox& UU)
    {
        const FBox Box(UU.Min/MM+FVector(.01),UU.Max/MM-FVector(.01));
        if(!Index().Good)return true;
        for(const auto& S:Index().Shapes)
        {
            if(!S.Bounds.Intersect(Box))continue;
            if(S.Triangles.IsEmpty())return true;
            for(const auto& T:S.Triangles)if(DormSurface::Cuts(T,Box))return true;
            if(Inside(S,Box.GetCenter()))return true;
        }
        return false;
    }
    // E03's four deck solids meet the inlaid carpet at the same level.
    // The two top triangles of desk.top intersect in a 866 x 1926 flat rectangle.
    bool Plane(UPrimitiveComponent* C,FBox& Out)
    {
        auto* A=C?C->GetOwner():nullptr;
        if(!A||A->Tags.Num()!=3)return false;
        const FName Role=A->Tags[0];
        if(Role==TEXT("Deck")||Role==TEXT("Carpet"))Out=FBox(FVector(-5000,-4000,-32)*MM,FVector(5000,4000,0)*MM);
        else if(Role==TEXT("Tabletop"))Out=FBox(FVector(-133,737,690)*MM,FVector(733,2663,750)*MM);
        else return false;
        return true;
    }
    bool Hit(UPrimitiveComponent* C,const FVector& Point,FBox& Guide)
    {
        if(!Plane(C,Guide)||FMath::Abs(Guide.Max.Z-Point.Z)>.01*MM)return false;
        return Guide.GetClosestPointTo(Point).Equals(Point,.01*MM);
    }
    const TCHAR* Base(const FBox& B)
    {
        if(FMath::Abs(B.Min.Z)<=.01*MM)return TEXT("Deck");
        if(FMath::Abs(B.Min.Z-750*MM)>.01*MM)return nullptr;
        auto Span=[](double A,double C,double Lo,double Hi){return FMath::Min(C/MM,Hi)-FMath::Max(A/MM,Lo)>.01;};
        if(!Span(B.Min.X,B.Max.X,-133,733)||!Span(B.Min.Y,B.Max.Y,737,2663))return nullptr;
        for(const auto& S:Index().Shapes)
            if(S.Mesh==48)for(const auto& T:S.Triangles)
                if(T.Top && DormSurface::Patch(T,FBox(B.Min/MM,B.Max/MM)))return TEXT("Tabletop");
        return nullptr;
    }
    bool Reserved(const FBox& Box,bool Study)
    {
        const FBox B(Box.Min/MM+FVector(.01),Box.Max/MM-FVector(.01));
        if(Study)
            return B.Intersect(FBox(FVector(-4980,-375,0),FVector(-3290,375,1970)))||
                B.Intersect(FBox(FVector(410,1970,750),FVector(590,2170,1080)));
        // Clear the screen and one narrow route beside the headphone cup.
        return B.Intersect(FBox(FVector(-2448,-1264,884),FVector(-2340,-796,1148)))||
            B.Intersect(FBox(FVector(-2444,-984,743),FVector(-2229,-844,1050)));
    }
    bool Bounds(const FBox& B,bool Study)
    {
        const FVector Limit=(Study?FVector(5000,4000,3200):FVector(3000,1500,2900))*MM;
        return B.IsValid && !B.Min.ContainsNaN() && !B.Max.ContainsNaN() &&
            B.Min.Z>=-Epsilon && B.Max.Z<=Limit.Z+Epsilon && B.Min.X>=-Limit.X-Epsilon && B.Min.Y>=-Limit.Y-Epsilon &&
            B.Max.X<=Limit.X+Epsilon && B.Max.Y<=Limit.Y+Epsilon;
    }
}

