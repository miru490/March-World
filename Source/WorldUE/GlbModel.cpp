#include "GlbModel.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonSerializer.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageCore.h"
#include "Misc/Base64.h"
#if USE_DRACO_LIBRARY
THIRD_PARTY_INCLUDES_START
#include "draco/mesh/mesh.h"
#include "draco/core/decoder_buffer.h"
#include "draco/compression/decode.h"
THIRD_PARTY_INCLUDES_END
#endif

namespace MarchGlb::Reader
{
using Obj=TSharedPtr<FJsonObject>;
using Value=TSharedPtr<FJsonValue>;
using Values=TArray<Value>;
constexpr int32 MaxVertices=1600000;
constexpr int32 MaxTriangles=2400000;
constexpr int32 MaxNodes=16384;
constexpr int32 MaxParts=1024;

static Obj Object(const Value& V)
{
    return V && V->Type==EJson::Object?V->AsObject():nullptr;
}
static Obj Child(const Obj& Parent,const TCHAR* Name)
{
    return Parent?Object(Parent->Values.FindRef(Name)):nullptr;
}
static const Values& Array(const Obj& Parent,const TCHAR* Name)
{
    static const Values Empty;
    const Values* A=nullptr;
    return Parent && Parent->TryGetArrayField(Name,A)?*A:Empty;
}
static Obj Entry(const Obj& P,const TCHAR* Name,int32 I)
{
    const Values& A=Array(P,Name);
    return A.IsValidIndex(I)?Object(A[I]):nullptr;
}
static FString Str(const Obj& P,const TCHAR* Key)
{
    FString S;
    if(P)P->TryGetStringField(Key,S);
    return S;
}
static double Num(const Value& V,double Fallback)
{
    if(!V||V->Type!=EJson::Number)return Fallback;
    const double N=V->AsNumber();
    return FMath::IsFinite(N)&&FMath::Abs(N)<1.e12?N:Fallback;
}
static double Get(const Obj& P,const TCHAR* Key,double Fallback)
{
    return P?Num(P->Values.FindRef(Key),Fallback):Fallback;
}
static int32 Int(const Value& V,int32 Fallback=-1)
{
    if(!V)return Fallback;
    const double N=Num(V,-1);
    return N>=0 && N<=MAX_int32 && int32(N)==N?int32(N):-1;
}
static int32 Index(const Obj& P,const TCHAR* Key,int32 Fallback=-1)
{
    return P?Int(P->Values.FindRef(Key),Fallback):Fallback;
}
static double Elem(const Values& A,int32 I,double Fallback=0.)
{
    return A.IsValidIndex(I)?Num(A[I],Fallback):Fallback;
}
static FVector Vector(const Values& A,double D=0.)
{
    return FVector(Elem(A,0,D),Elem(A,1,D),Elem(A,2,D));
}
static FLinearColor Color(const Values& A,double D=1.)
{
    return FLinearColor(Elem(A,0,D),Elem(A,1,D),Elem(A,2,D),Elem(A,3,1.));
}
template<typename T> static T Read(const uint8* Ptr)
{
    T N;
    FMemory::Memcpy(&N,Ptr,sizeof(N));
    return N;
}
static int32 Width(int32 T)
{
    switch(T)
    {
    case 5120: case 5121:return 1;
    case 5122: case 5123:return 2;
    case 5125: case 5126:return 4;
    default:return 0;
    }
}
static double Number(const uint8* Ptr,int32 T,bool Normalized)
{
    switch(T)
    {
    case 5120:return Normalized?FMath::Max(-1.,Read<int8>(Ptr)/127.):Read<int8>(Ptr);
    case 5121:return Normalized?*Ptr/255.:*Ptr;
    case 5122:return Normalized?FMath::Max(-1.,Read<int16>(Ptr)/32767.):Read<int16>(Ptr);
    case 5123:return Normalized?Read<uint16>(Ptr)/65535.:Read<uint16>(Ptr);
    case 5125:return Read<uint32>(Ptr);
    case 5126:return Read<float>(Ptr);
    default:return 0.;
    }
}
struct FView
{
    const uint8* Ptr=nullptr;
    int32 Length=0,Stride=0;
};
struct FAccess
{
    const uint8* Start=nullptr;
    int32 Count=0,Stride=0,Type=0,Dims=0,Size=0;
    bool Normalized=false;
    TArray<uint8> Packed;
    double At(int32 I,int32 K=0) const
    {
        return Number(Start+int64(I)*Stride+K*Size,Type,Normalized);
    }
    FVector V(int32 I) const{return FVector(At(I),At(I,1),At(I,2));}
};
struct FNode
{
    FMatrix World=FMatrix::Identity;
    int32 Parent=-1;
    uint8 Visited=0;
    bool Visible=false;
};
static FVector Convert(const FVector& V)
{
    // glTF viewer faces -Z, up +Y. In the room the same view faces -X, up +Z.
    return FVector(V.Z,-V.X,V.Y);
}
static FMatrix Transform(const Obj& Node)
{
    const auto& Matrix=Array(Node,TEXT("matrix"));
    if(Matrix.Num()==16)
    {
        FMatrix M;
        for(int I=0;I<16;++I)M.M[I/4][I%4]=Elem(Matrix,I);
        return M;
    }
    const auto& Q=Array(Node,TEXT("rotation"));
    FQuat Rot(Elem(Q,0),Elem(Q,1),Elem(Q,2),Elem(Q,3,1));
    Rot.Normalize();
    return FTransform(Rot,Vector(Array(Node,TEXT("translation"))),Vector(Array(Node,TEXT("scale")),1)).ToMatrixWithScale();
}

struct FReader
{
    FModel& Out;
    const FStop& Stop;
    IImageWrapperModule& Module;
    Obj Root;
    TArray<uint8> Data;
    const uint8* Binary=nullptr;
    int32 Length=0;
    TArray<FNode> Nodes;
    TMap<int32,int32> Surfaces;
    // Accessor numbers are local to this primitive's Draco extension.
    TMap<int32,TArray<uint8>> Expanded;
    int64 Work=0,ByteLimit=0;
    FReader(FModel& Result,const FStop& Cancel,IImageWrapperModule& Codec,int64 Budget)
        :Out(Result),Stop(Cancel),Module(Codec),ByteLimit(Budget){}
    bool Fail(FString Message)
    {
        if(Out.Error.IsEmpty())Out.Error=MoveTemp(Message);
        return false;
    }
    bool Load(const FString& Path);
    bool Graph();
    bool Compression(const Obj& Prim,const Obj& Def,const Obj& Attr);
    bool Visit(int32 N,int32 Depth);
    bool View(int32 Id,FView& V);
    bool Access(int32 Id,int32 Min,int32 Max,FAccess& A,int32 Required=0);
    bool Material(int32 Id,int32& Result);
    bool Map(const Obj& Info,bool ColorMap,FMap& Target,int32 Alpha=0);
    bool Image(const Obj& Src,FImageData& Target,bool Probe);
    bool UploadPlan();
    bool Part(int32 N,const Obj& Prim,const Values& Weights);
    bool Skin(int32 Id,const Obj& Attr,TArray<FMatrix>& Bones,int32 Count,FAccess* J,FAccess* W);
};

bool FReader::Load(const FString& Path)
{
    if(!FPaths::GetExtension(Path).Equals(TEXT("glb"),ESearchCase::IgnoreCase))return Fail(TEXT("请选择 .glb 模型文件"));
    TUniquePtr<IFileHandle> File(IPlatformFile::GetPlatformPhysical().OpenRead(*Path));
    if(!File)return Fail(TEXT("无法打开文件，请检查路径或读取权限"));
    const int64 Size=File->Size();
    if(Size<28 || Size>256ll*1024*1024)return Fail(TEXT("文件为空或超过 256 MB"));
    Data.SetNumUninitialized(int32(Size));
    if(!File->Read(Data.GetData(),Size))return Fail(TEXT("文件读取未完成"));
    File.Reset();
    const uint8* P=Data.GetData();
    if(Read<uint32>(P)!=0x46546c67 || Read<uint32>(P+4)!=2 || Read<uint32>(P+8)!=Size ||
       Read<uint32>(P+16)!=0x4e4f534a)return Fail(TEXT("需要完整的 GLB 2.0 文件"));
    const uint32 JSONBytes=Read<uint32>(P+12);
    if(JSONBytes<2 || JSONBytes>16u*1024*1024 || (JSONBytes&3) || 28ll+JSONBytes>Size)
        return Fail(TEXT("模型描述损坏或超过 16 MB"));
    const uint8* Chunk=P+20+JSONBytes;
    const uint32 BinSize=Read<uint32>(Chunk);
    if(Read<uint32>(Chunk+4)!=0x004e4942 || 28ll+JSONBytes+BinSize>Size || !BinSize)
        return Fail(TEXT("未找到 GLB 内嵌几何数据"));
    Binary=Chunk+8;
    // Limit nesting and allocation pressure before constructing the engine DOM.
    int32 Depth=0,Tokens=0;
    bool Quoted=false;
    for(uint32 I=20;I<20+JSONBytes;++I)
    {
        const uint8 C=P[I];
        if(Quoted && C=='\\'){++I;continue;}
        if(C=='"')Quoted=!Quoted;
        else if(!Quoted)
        {
            if(C=='{'||C=='['){++Depth;++Tokens;}
            if(C=='}'||C==']')--Depth;
            if(C==',')++Tokens;
            if(Depth<0||Depth>96||Tokens>1000000)return Fail(TEXT("模型描述超出读取限制"));
        }
    }
    if(Depth||Quoted)return Fail(TEXT("模型描述不完整"));
    FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(P+20),JSONBytes);
    auto Parser=TJsonReaderFactory<>::Create(FString(Text.Length(),Text.Get()));
    if(!FJsonSerializer::Deserialize(Parser,Root)||!Root||Str(Child(Root,TEXT("asset")),TEXT("version"))!=TEXT("2.0"))
        return Fail(TEXT("无法解析 glTF 2.0 场景"));
    const auto Buffer=Entry(Root,TEXT("buffers"),0);
    Length=Index(Buffer,TEXT("byteLength"));
    if(Length<=0||uint32(Length)>BinSize||Array(Root,TEXT("buffers")).Num()!=1||Buffer->HasField(TEXT("uri")))
        return Fail(TEXT("请导出几何与贴图均内嵌的单文件 GLB"));
    for(auto& Ext:Array(Root,TEXT("extensionsRequired")))
    {
        const FString K=Ext->Type==EJson::String?Ext->AsString():FString();
        if(K==TEXT("KHR_draco_mesh_compression"))continue;
        if(K.Contains(TEXT("meshopt")))return Fail(TEXT("请关闭 Meshopt 压缩后重新导出 GLB"));
        if(K==TEXT("KHR_texture_basisu"))return Fail(TEXT("请改用内嵌 PNG / JPEG 贴图后导出"));
        if(K==TEXT("EXT_mesh_gpu_instancing"))continue;
        if(!K.StartsWith(TEXT("KHR_materials_"))&&K!=TEXT("KHR_texture_transform")&&K!=TEXT("KHR_mesh_quantization")&&K!=TEXT("KHR_lights_punctual"))
            return Fail(TEXT("此文件需要额外的 glTF 扩展"));
    }
    if(Stop->Load()||!Graph())return false;
    FBox Bounds(ForceInit);
    for(const auto& Piece:Out.Parts)for(const auto& V:Piece.Section.ProcVertexBuffer)Bounds+=V.Position;
    if(!Bounds.IsValid||Bounds.GetSize().GetMax()<1.e-9||Out.TriangleCount==0)
        return Fail(TEXT("当前场景中没有可显示的三角网格"));
    const FVector Center(Bounds.GetCenter().X,Bounds.GetCenter().Y,Bounds.Min.Z);
    Out.SizeMM=Bounds.GetSize()*1000.;
    for(auto& Piece:Out.Parts)
    {
        auto& S=Piece.Section;
        S.SectionLocalBox.Init();
        for(auto& V:S.ProcVertexBuffer)
        {
            V.Position=(V.Position-Center)*1000.;
            S.SectionLocalBox+=V.Position;
        }
        S.bEnableCollision=false;
    }
    Out.Bytes+=int64(Out.VertexCount)*sizeof(FProcMeshVertex)+int64(Out.TriangleCount)*12;
    return UploadPlan();
}

bool FReader::View(int32 Id,FView& V)
{
    const Obj B=Entry(Root,TEXT("bufferViews"),Id);
    const int32 Start=Index(B,TEXT("byteOffset"),0),Len=Index(B,TEXT("byteLength"));
    const int32 Stride=Index(B,TEXT("byteStride"),0);
    if(!B||Index(B,TEXT("buffer"))!=0||Start<0||Len<=0||int64(Start)+Len>Length||
        Stride<0||Stride>252||(Stride%4)!=0)return Fail(TEXT("模型数据区间无效"));
    V={Binary+Start,Len,Stride};
    return true;
}

bool FReader::Access(int32 Id,int32 Min,int32 Max,FAccess& A,int32 Required)
{
    const Obj P=Entry(Root,TEXT("accessors"),Id);
    const FString Type=Str(P,TEXT("type"));
    A.Dims=Type==TEXT("SCALAR")?1:Type==TEXT("VEC2")?2:Type==TEXT("VEC3")?3:Type==TEXT("VEC4")?4:Type==TEXT("MAT4")?16:0;
    A.Type=Index(P,TEXT("componentType"));
    A.Size=Width(A.Type);
    A.Count=Index(P,TEXT("count"));
    if(A.Dims<Min||A.Dims>Max||A.Size==0||A.Count<=0||A.Count>(Min==1?MaxTriangles*3:MaxVertices)||
        (Required && Required!=A.Count))return Fail(TEXT("顶点、法线或索引数据不匹配"));
    P->TryGetBoolField(TEXT("normalized"),A.Normalized);
    const int32 Element=A.Dims*A.Size;
    Work+=int64(A.Count)*Element;
    if(Work>768ll*1024*1024)return Fail(TEXT("模型展开后过大，请减少实例或面数"));
    if(const auto* Bytes=Expanded.Find(Id))
    {
        if(Bytes->Num()!=int64(A.Count)*Element)return Fail(TEXT("解压后的属性长度不匹配"));
        A.Stride=Element;
        A.Start=Bytes->GetData();
        return true;
    }
    FView Main;
    const int32 Offset=Index(P,TEXT("byteOffset"),0);
    if(P->HasField(TEXT("bufferView")))
    {
        if(!View(Index(P,TEXT("bufferView")),Main))return false;
        A.Stride=Main.Stride?Main.Stride:Element;
        if(Offset<0||A.Stride<Element||int64(A.Count-1)*A.Stride+Offset+Element>Main.Length)
            return Fail(TEXT("网格数据超出有效范围"));
        A.Start=Main.Ptr+Offset;
    }
    const Obj Sparse=Child(P,TEXT("sparse"));
    if(A.Start&&!Sparse)return true;
    if(int64(A.Count)*Element>128ll*1024*1024)return Fail(TEXT("稀疏数据过大"));
    A.Packed.SetNumZeroed(A.Count*Element);
    if(A.Start)for(int32 I=0;I<A.Count;++I)FMemory::Memcpy(A.Packed.GetData()+I*Element,A.Start+I*A.Stride,Element);
    A.Start=A.Packed.GetData();A.Stride=Element;
    if(!Sparse)return true;
    const Obj Ind=Child(Sparse,TEXT("indices")),Val=Child(Sparse,TEXT("values"));
    const int32 Count=Index(Sparse,TEXT("count")),Code=Index(Ind,TEXT("componentType"));
    const int32 IW=Width(Code),IO=Index(Ind,TEXT("byteOffset"),0),VO=Index(Val,TEXT("byteOffset"),0);
    FView IndexView,ValuesView;
    if(Count<=0||Count>A.Count||(Code!=5121&&Code!=5123&&Code!=5125)||IO<0||VO<0||
        !View(Index(Ind,TEXT("bufferView")),IndexView)||!View(Index(Val,TEXT("bufferView")),ValuesView)||
        int64(Count)*IW+IO>IndexView.Length||int64(Count)*Element+VO>ValuesView.Length)
        return Fail(TEXT("稀疏网格范围无效"));
    int32 Prev=-1;
    for(int32 K=0;K<Count;++K)
    {
        const double Dest=Number(IndexView.Ptr+IO+K*IW,Code,false);
        if(Dest<=Prev||Dest>=A.Count)return Fail(TEXT("稀疏顶点编号无效"));
        Prev=int32(Dest);
        FMemory::Memcpy(A.Packed.GetData()+Prev*Element,ValuesView.Ptr+VO+K*Element,Element);
    }
    return true;
}

bool FReader::Visit(int32 N,int32 Depth)
{
    auto& State=Nodes[N];
    if(State.Visited==2)return true;
    if(State.Visited||Depth>192)return Fail(TEXT("场景层级循环或过深"));
    State.Visited=1;
    const auto Node=Entry(Root,TEXT("nodes"),N);
    FMatrix M=Transform(Node);
    if(State.Parent>=0)
    {
        if(!Visit(State.Parent,Depth+1))return false;
        const auto& Parent=Nodes[State.Parent];
        M=M*Parent.World;
        State.Visible=Parent.Visible;
    }
    for(int32 I=0;I<16;++I)
    {
        const double X=M.M[I/4][I%4];
        if(!FMath::IsFinite(X)||FMath::Abs(X)>1.e10)return Fail(TEXT("场景变换超出有效范围"));
    }
    State.World=M;State.Visited=2;
    return true;
}

bool FReader::Graph()
{
    const auto& List=Array(Root,TEXT("nodes"));
    if(List.IsEmpty()||List.Num()>MaxNodes)return Fail(TEXT("场景为空或节点过多"));
    Nodes.SetNum(List.Num());
    for(int32 I=0;I<List.Num();++I)
    {
        const auto Node=Object(List[I]);
        if(!Node)return Fail(TEXT("场景节点无效"));
        for(const auto& K:Array(Node,TEXT("children")))
        {
            const int32 J=Int(K);
            if(!Nodes.IsValidIndex(J)||Nodes[J].Parent!=-1)return Fail(TEXT("模型部件层级无效"));
            Nodes[J].Parent=I;
        }
    }
    const auto Scene=Entry(Root,TEXT("scenes"),Index(Root,TEXT("scene"),0));
    if(Scene)
    {
        for(const auto& V:Array(Scene,TEXT("nodes")))
        {
            const int32 I=Int(V);
            if(!Nodes.IsValidIndex(I)||Nodes[I].Parent!=-1)return Fail(TEXT("场景根节点无效"));
            Nodes[I].Visible=true;
        }
    }
    else if(Array(Root,TEXT("scenes")).IsEmpty())
    {
        for(auto& N:Nodes)N.Visible=N.Parent==-1;
    }
    else return Fail(TEXT("找不到默认场景"));
    for(int32 I=0;I<Nodes.Num();++I)if(!Visit(I,0))return false;
    for(int32 I=0;I<Nodes.Num();++I)
    {
        if(Stop->Load())return false;
        if(!Nodes[I].Visible)continue;
        const Obj Node=Object(List[I]);
        if(!Node->HasField(TEXT("mesh")))continue;
        const Obj Mesh=Entry(Root,TEXT("meshes"),Index(Node,TEXT("mesh")));
        if(!Mesh)return Fail(TEXT("缺少网格数据"));
        const auto& Weights=Array(Node->HasField(TEXT("weights"))?Node:Mesh,TEXT("weights"));
        const auto& Prims=Array(Mesh,TEXT("primitives"));
        if(Prims.IsEmpty())return Fail(TEXT("缺少模型部件"));
        const Obj Instances=Child(Child(Node,TEXT("extensions")),TEXT("EXT_mesh_gpu_instancing"));
        const FMatrix Base=Nodes[I].World;
        FAccess T,R,S;
        int32 Repeats=1;
        if(Instances)
        {
            const Obj Attr=Child(Instances,TEXT("attributes"));
            if(!Attr||Node->HasField(TEXT("skin")))return Fail(TEXT("请将蒙皮实例展开后再导出"));
            Repeats=0;
            auto Component=[&](const TCHAR* Key,FAccess& DataSet,int32 Dim)
            {
                if(!Attr->HasField(Key))return true;
                if(!Access(Index(Attr,Key),Dim,Dim,DataSet,Repeats))return false;
                Repeats=DataSet.Count;
                return true;
            };
            if(!Component(TEXT("TRANSLATION"),T,3)||!Component(TEXT("ROTATION"),R,4)||!Component(TEXT("SCALE"),S,3)||
               Repeats<1||int64(Repeats)*Prims.Num()>MaxParts)return Fail(TEXT("实例数量或变换无效"));
        }
        for(int32 J=0;J<Repeats;++J)
        {
            if(Instances)
            {
                FQuat Q=R.Start?FQuat(R.At(J),R.At(J,1),R.At(J,2),R.At(J,3)):FQuat::Identity;
                const FVector Shift=T.Start?T.V(J):FVector::ZeroVector,Scale=S.Start?S.V(J):FVector::OneVector;
                if(Q.ContainsNaN()||Shift.ContainsNaN()||Scale.ContainsNaN())return Fail(TEXT("实例变换无效"));
                Q.Normalize();
                Nodes[I].World=FTransform(Q,Shift,Scale).ToMatrixWithScale()*Base;
            }
            for(const auto& P:Prims)if(Stop->Load()||!Part(I,Object(P),Weights))return false;
        }
        Nodes[I].World=Base;
    }
    return true;
}

bool FReader::Skin(int32 Id,const Obj& Attr,TArray<FMatrix>& Bones,int32 Count,FAccess* J,FAccess* W)
{
    const Obj Def=Entry(Root,TEXT("skins"),Id);
    const auto& Joints=Array(Def,TEXT("joints"));
    if(Joints.IsEmpty()||Joints.Num()>4096)return Fail(TEXT("人物骨架数据无效"));
    FAccess IBM;
    if(Def->HasField(TEXT("inverseBindMatrices"))&&
       (!Access(Index(Def,TEXT("inverseBindMatrices")),16,16,IBM)||IBM.Count<Joints.Num()))
        return Fail(TEXT("人物绑定矩阵无效"));
    Bones.Reserve(Joints.Num());
    for(int32 I=0;I<Joints.Num();++I)
    {
        const int32 Target=Int(Joints[I]);
        if(!Nodes.IsValidIndex(Target))return Fail(TEXT("人物关节编号无效"));
        FMatrix Local=FMatrix::Identity;
        if(IBM.Start)for(int32 K=0;K<16;++K)
        {
            const double X=IBM.At(I,K);
            if(!FMath::IsFinite(X)||FMath::Abs(X)>1.e10)return Fail(TEXT("人物姿势超出范围"));
            Local.M[K/4][K%4]=X;
        }
        Bones.Add(Local*Nodes[Target].World);
    }
    for(int32 S=0;S<2;++S)
    {
        const auto* JK=S?TEXT("JOINTS_1"):TEXT("JOINTS_0");
        const auto* WK=S?TEXT("WEIGHTS_1"):TEXT("WEIGHTS_0");
        if(S&&!Attr->HasField(JK)&&!Attr->HasField(WK))break;
        if(!Access(Index(Attr,JK),4,4,J[S],Count)||!Access(Index(Attr,WK),4,4,W[S],Count)||
            J[S].Normalized||(J[S].Type!=5121&&J[S].Type!=5123))return Fail(TEXT("人物蒙皮数据无效"));
    }
    return true;
}

// Select resolutions for all used images before decoding any of them. This
// keeps the budget independent of the order of the materials in the file.
bool FReader::UploadPlan()
{
    constexpr int64 MP=1024*1024;
    if(Out.Bytes>ByteLimit)return Fail(TEXT("展示内存不足，请先移除其他摆件"));
    auto Half=[](FImageData& Img)
    {
        Img.Width=FMath::Max(1,Img.Width/2);
        Img.Height=FMath::Max(1,Img.Height/2);
    };
    for(auto& Img:Out.Images)
    {
        if(Stop->Load()||!Image(Entry(Root,TEXT("images"),Img.Source),Img,true))return false;
        Out.RequestedPixels+=int64(Img.Width)*Img.Height;
        if(Out.RequestedPixels>512*MP)return Fail(TEXT("贴图解码总量过大，请分批导出"));
        while(FMath::Max(Img.Width,Img.Height)>8192)Half(Img);
    }
    for(;;)
    {
        int32 Best=INDEX_NONE;
        int64 MaxWeight=0,Texels=0;
        Out.UploadedPixels=0;
        for(int32 I=0;I<Out.Images.Num();++I)
        {
            const auto& Img=Out.Images[I];
            int32 W=Img.Width,H=Img.Height;
            const int64 Area=int64(W)*H;
            Out.UploadedPixels+=Area;
            // Prefer preserving color and cutout detail when sizes are tied.
            const int64 Weight=Area*(Img.Color?2:3);
            if(Weight>MaxWeight&&FMath::Max(W,H)>256){MaxWeight=Weight;Best=I;}
            for(;;)
            {
                Texels+=int64(W)*H;
                if(Img.Nearest||(W==1&&H==1))break;
                W=FMath::Max(1,W/2);H=FMath::Max(1,H/2);
            }
        }
        if(Out.UploadedPixels<=80*MP&&Out.Bytes+4*Texels<=ByteLimit)break;
        if(Best==INDEX_NONE)return Fail(TEXT("展示内存不足，请先移除其他摆件"));
        Half(Out.Images[Best]);
    }
    for(auto& Img:Out.Images)
        if(Stop->Load()||!Image(Entry(Root,TEXT("images"),Img.Source),Img,false))return false;
    if(Out.Reduced)
        Out.Warning=FString::Printf(TEXT("已缩小 %d 张贴图，原文件不变"),Out.Reduced)+
            (Out.Warning.IsEmpty()?FString():TEXT(" · ")+Out.Warning);
    return true;
}

// Keep fine masked strands visible at lower resolutions. Match the number
// of pixels above the alpha cutoff without thresholding the original texture.
static void PreserveMask(FImage& Img,int32 Cut,double Fraction)
{
    if(Cut<=0||Cut>255||Fraction<=0.||Fraction>=1.)return;
    auto Pixels=Img.AsBGRA8();
    int64 Histogram[256]={};
    for(const FColor& Pixel:Pixels)++Histogram[Pixel.A];
    const int64 Goal=FMath::RoundToInt64(Fraction*Pixels.Num());
    int64 Sum=0,Error=Pixels.Num();
    int32 Threshold=Cut;
    for(int32 V=255;V>0;--V)
    {
        Sum+=Histogram[V];
        const int64 Distance=FMath::Abs(Sum-Goal);
        if(Distance<Error||(Distance==Error&&FMath::Abs(V-Cut)<FMath::Abs(Threshold-Cut)))
        {
            Error=Distance;Threshold=V;
        }
    }
    if(Threshold>=Cut)return;
    const int32 Div=FMath::Max(Threshold,FMath::CeilToInt(Cut*.5f));
    for(FColor& Pixel:Pixels)Pixel.A=uint8(FMath::Min(255,(int32(Pixel.A)*Cut+Div/2)/Div));
}

bool FReader::Image(const Obj& Src,FImageData& Target,bool Probe)
{
    FView V;
    TArray<uint8> Inline;
    if(!Src)return Fail(TEXT("找不到模型贴图"));
    if(Src->HasField(TEXT("uri")))
    {
        const FString Uri=Str(Src,TEXT("uri"));
        int32 Comma=-1;
        if(!Uri.StartsWith(TEXT("data:image/"))||!Uri.FindChar(',',Comma)||
           !Uri.Left(Comma).EndsWith(TEXT(";base64"))||!FBase64::Decode(Uri.Mid(Comma+1),Inline))
            return Fail(TEXT("模型引用外部图片，请将贴图嵌入 GLB"));
        V.Ptr=Inline.GetData();V.Length=Inline.Num();
    }
    else if(!View(Index(Src,TEXT("bufferView")),V))return false;
    if(V.Length<8)return Fail(TEXT("贴图数据不完整"));
    const EImageFormat Format=Module.DetectImageFormat(V.Ptr,V.Length);
    if(Format!=EImageFormat::PNG && Format!=EImageFormat::JPEG)
        return Fail(TEXT("此贴图格式暂不支持，请内嵌 PNG / JPEG"));
    const auto Codec=Module.CreateImageWrapper(Format);
    if(!Codec||!Codec->SetCompressed(V.Ptr,V.Length))return Fail(TEXT("无法读取模型贴图"));
    const int64 X=Codec->GetWidth(),Y=Codec->GetHeight();
    if(X<=0||Y<=0||X>16384||Y>16384||X*Y>96ll*1024*1024)
        return Fail(TEXT("单张贴图过大，请先缩小到 8192 像素以内"));
    if(Probe){Target.Width=int32(X);Target.Height=int32(Y);return true;}
    FImage Mip;
    if(!Module.DecompressImage(V.Ptr,V.Length,Mip)||Mip.SizeX!=X||Mip.SizeY!=Y||Mip.NumSlices!=1)return Fail(TEXT("贴图解码失败"));
    const EGammaSpace Space=Target.Color?EGammaSpace::sRGB:EGammaSpace::Linear;
    if(Mip.Format==ERawImageFormat::BGRA8||Mip.Format==ERawImageFormat::G8)Mip.GammaSpace=Space;
    Mip.ChangeFormat(ERawImageFormat::BGRA8,Space);
    double Fraction=0.;
    if(Target.AlphaTest>0)
    {
        int64 Covered=0;
        for(const FColor& Pixel:Mip.AsBGRA8())if(Pixel.A>=Target.AlphaTest)++Covered;
        Fraction=double(Covered)/double(X*Y);
    }
    if(X!=Target.Width||Y!=Target.Height)
    {
        FImage Reduced;
        FImageCore::ResizeImageAllocDest(Mip,Reduced,Target.Width,Target.Height,ERawImageFormat::BGRA8,Space);
        Mip=MoveTemp(Reduced);
        ++Out.Reduced;
    }
    for(;;)
    {
        if(Stop->Load())return false;
        const int32 W=Mip.SizeX,H=Mip.SizeY;
        if(Mip.RawData.Num()!=int64(W)*H*4)return Fail(TEXT("贴图尺寸无效"));
        Out.Bytes+=Mip.RawData.Num();
        FImage Next;
        const bool Last=(W==1&&H==1)||Target.Nearest;
        if(!Last)FImageCore::ResizeImageAllocDest(Mip,Next,FMath::Max(1,W/2),FMath::Max(1,H/2),ERawImageFormat::BGRA8,Space);
        if(W!=X||H!=Y)PreserveMask(Mip,Target.AlphaTest,Fraction);
        Target.Mips.Add(MoveTemp(Mip.RawData));
        if(Last)break;
        Mip=MoveTemp(Next);
    }
    return true;
}

bool FReader::Map(const Obj& Info,bool ColorMap,FMap& Target,int32 Alpha)
{
    if(!Info)return true;
    const int32 Id=Index(Info,TEXT("index"));
    const auto Texture=Entry(Root,TEXT("textures"),Id);
    if(!Texture||Id>65535)return Fail(TEXT("纹理编号无效"));
    const Obj TransformDef=Child(Child(Info,TEXT("extensions")),TEXT("KHR_texture_transform"));
    const auto& Offset=Array(TransformDef,TEXT("offset"));
    const auto& Scale=Array(TransformDef,TEXT("scale"));
    const double Angle=Get(TransformDef,TEXT("rotation"),0.);
    const int32 Channel=Index(TransformDef,TEXT("texCoord"),Index(Info,TEXT("texCoord"),0));
    if(Channel<0||Channel>3)return Fail(TEXT("暂支持前四组 UV 坐标"));
    Target.ST=FLinearColor(Elem(Offset,0),Elem(Offset,1),Elem(Scale,0,1),Elem(Scale,1,1));
    Target.CS=FLinearColor(FMath::Cos(Angle),FMath::Sin(Angle),Channel,0);
    const int32 ImageId=Index(Texture,TEXT("source"));
    if(!Entry(Root,TEXT("images"),ImageId))return Fail(TEXT("找不到模型贴图"));
    const Obj Sampler=Entry(Root,TEXT("samplers"),Index(Texture,TEXT("sampler")));
    FImageData Img;
    Img.Source=ImageId;
    Img.Color=ColorMap;
    Img.AlphaTest=Alpha;
    Img.WrapS=Index(Sampler,TEXT("wrapS"),10497);Img.WrapT=Index(Sampler,TEXT("wrapT"),10497);
    Img.Nearest=Index(Sampler,TEXT("magFilter"))==9728;
    // UV transform belongs to the material, not the underlying texture.
    Target.Image=Out.Images.IndexOfByPredicate([&](const FImageData& Other)
    {
        return Other.Source==Img.Source&&Other.Color==Img.Color&&Other.Nearest==Img.Nearest&&
            Other.WrapS==Img.WrapS&&Other.WrapT==Img.WrapT&&Other.AlphaTest==Img.AlphaTest;
    });
    if(Target.Image==INDEX_NONE)
    {
        if(Out.Images.Num()>=512)return Fail(TEXT("模型使用的独立贴图过多"));
        Target.Image=Out.Images.Add(MoveTemp(Img));
    }
    return true;
}

bool FReader::Material(int32 Id,int32& Result)
{
    if(const auto* Cached=Surfaces.Find(Id)){Result=*Cached;return true;}
    const auto Def=Entry(Root,TEXT("materials"),Id);
    if(Id>=0&&!Def)return Fail(TEXT("材质编号无效"));
    FSurface& M=Out.Surfaces.AddDefaulted_GetRef();
    Result=Out.Surfaces.Num()-1;
    Surfaces.Add(Id,Result);
    if(!Def)return true;
    const Obj Ext=Child(Def,TEXT("extensions"));
    const Obj SG=Child(Ext,TEXT("KHR_materials_pbrSpecularGlossiness"));
    const Obj MR=Child(Def,TEXT("pbrMetallicRoughness"));
    const Obj Normal=Child(Def,TEXT("normalTexture"));
    const Obj AO=Child(Def,TEXT("occlusionTexture"));
    M.Tint=SG?Color(Array(SG,TEXT("diffuseFactor"))):Color(Array(MR,TEXT("baseColorFactor")));
    M.Glow=Color(Array(Def,TEXT("emissiveFactor")),0.)*float(Get(Child(Ext,TEXT("KHR_materials_emissive_strength")),TEXT("emissiveStrength"),1.));
    M.Properties=FLinearColor(SG?0.:Get(MR,TEXT("metallicFactor"),1.),SG?1.-Get(SG,TEXT("glossinessFactor"),1.):Get(MR,TEXT("roughnessFactor"),1.),
                              Normal?Get(Normal,TEXT("scale"),1.):0.,Get(AO,TEXT("strength"),1.));
    M.Options.R=float(Get(Def,TEXT("alphaCutoff"),.5));
    M.Options.G=Child(Ext,TEXT("KHR_materials_unlit"))?1.f:0.f;
    M.Options.A=float(Get(Child(Ext,TEXT("KHR_materials_transmission")),TEXT("transmissionFactor"),0.));
    Def->TryGetBoolField(TEXT("doubleSided"),M.TwoSided);
    const auto Alpha=Str(Def,TEXT("alphaMode"));
    M.Mode=Alpha==TEXT("BLEND")||M.Options.A>0.f?2:Alpha==TEXT("MASK")?1:0;
    if(Ext)for(const auto& Item:Ext->Values)
        if(Item.Key.ToView().StartsWith(TEXT("KHR_materials_"))&&Item.Key!=TEXT("KHR_materials_unlit")&&Item.Key!=TEXT("KHR_materials_emissive_strength"))
            Out.Warning=TEXT("部分扩展材质使用近似效果");
    const int32 Cut=M.Mode==1&&M.Tint.A>0?FMath::CeilToInt(FMath::Clamp(M.Options.R/M.Tint.A,0.f,1.f)*255.f):0;
    return Map(SG?Child(SG,TEXT("diffuseTexture")):Child(MR,TEXT("baseColorTexture")),true,M.Maps[0],Cut)&&
        Map(Child(MR,TEXT("metallicRoughnessTexture")),false,M.Maps[1])&&Map(Normal,false,M.Maps[2])&&
        Map(AO,false,M.Maps[3])&&Map(Child(Def,TEXT("emissiveTexture")),true,M.Maps[4]);
}


// Decode into the component type declared by the accessor. In particular an
// integer COLOR_0 or WEIGHTS_0 must be normalized only once, like a raw buffer.
#if USE_DRACO_LIBRARY
template<class T>
static bool ExpandValues(const draco::PointAttribute& Attr,int32 Count,TArray<uint8>& Bytes)
{
    const int32 Components=Attr.num_components();
    if(Components<1||Components>4)return false;
    if(!Attr.is_mapping_identity()&&Attr.indices_map_size()<size_t(Count))return false;
    Bytes.SetNumUninitialized(Count*Components*sizeof(T));
    T* Values=reinterpret_cast<T*>(Bytes.GetData());
    for(int32 I=0;I<Count;++I)
    {
        const auto Row=Attr.mapped_index(draco::PointIndex(I));
        if(Row.value()>=Attr.size()||!Attr.ConvertValue<T>(Row,int8(Components),Values+I*Components))return false;
    }
    return true;
}
#endif

bool FReader::Compression(const Obj& Prim,const Obj& Def,const Obj& Attr)
{
#if USE_DRACO_LIBRARY
    const Obj Keys=Child(Def,TEXT("attributes"));
    const int32 IA=Index(Prim,TEXT("indices"));
    const auto IndexDef=Entry(Root,TEXT("accessors"),IA);
    const int32 Count=Index(Entry(Root,TEXT("accessors"),Index(Attr,TEXT("POSITION"))),TEXT("count"));
    const int32 IndexCount=Index(IndexDef,TEXT("count"));
    const int32 Format=Index(IndexDef,TEXT("componentType"));
    if(!Keys||!Keys->HasField(TEXT("POSITION"))||Keys->Values.Num()>24||Count<=0||Count>MaxVertices-Out.VertexCount||
        IndexCount<=0||IndexCount%3||IndexCount/3>MaxTriangles-Out.TriangleCount||(Format!=5121&&Format!=5123&&Format!=5125))
        return Fail(TEXT("Draco 网格数量或索引格式无效"));
    FView V;
    if(!View(Index(Def,TEXT("bufferView")),V)||V.Length<11||V.Length>64*1024*1024||FMemory::Memcmp(V.Ptr,"DRACO",5)!=0)
        return Fail(TEXT("Draco 数据缺失或损坏"));
    draco::DecoderBuffer Stream;
    Stream.Init(reinterpret_cast<const char*>(V.Ptr),V.Length);
    draco::Decoder Codec;
    auto MeshData=Codec.DecodeMeshFromBuffer(&Stream);
    if(!MeshData.ok())return Fail(TEXT("无法解压 Draco 网格"));
    auto Mesh=MoveTemp(MeshData).value();
    if(!Mesh||Mesh->num_points()!=uint32(Count)||Mesh->num_faces()!=uint32(IndexCount/3))
        return Fail(TEXT("Draco 网格与描述不符"));
    TArray<uint8>& Tri=Expanded.Add(IA);
    Tri.SetNumUninitialized(IndexCount*Width(Format));
    for(int32 I=0;I<IndexCount/3;++I)
    {
        const auto& Face=Mesh->face(draco::FaceIndex(I));
        for(int32 K=0;K<3;++K)
        {
            const uint32 Vtx=Face[K].value();
            if(Vtx>=uint32(Count)||(Format==5121&&Vtx>255)||(Format==5123&&Vtx>65535))
                return Fail(TEXT("Draco 三角面索引越界"));
            FMemory::Memcpy(Tri.GetData()+(3*I+K)*Width(Format),&Vtx,Width(Format));
        }
    }
    int64 Unpacked=Tri.Num();
    for(const auto& Pair:Keys->Values)
    {
        if(Stop->Load())return false;
        const int32 Id=Int(Attr->Values.FindRef(Pair.Key)),Code=Int(Pair.Value);
        const Obj Meta=Entry(Root,TEXT("accessors"),Id);
        if(Code<0||!Meta||Expanded.Contains(Id)||Index(Meta,TEXT("count"))!=Count)return Fail(TEXT("Draco 顶点声明不匹配"));
        const auto* Source=Mesh->GetAttributeByUniqueId(uint32(Code));
        if(!Source)return Fail(TEXT("缺少 Draco 顶点属性"));
        const int32 Type=Index(Meta,TEXT("componentType"));
        Unpacked+=int64(Count)*Source->num_components()*Width(Type);
        if(Unpacked>192ll*1024*1024)return Fail(TEXT("Draco 网格展开后过大"));
        auto& Bytes=Expanded.Add(Id);
        bool OK=false;
        switch(Type)
        {
            case 5120:OK=ExpandValues<int8>(*Source,Count,Bytes);break;
            case 5121:OK=ExpandValues<uint8>(*Source,Count,Bytes);break;
            case 5122:OK=ExpandValues<int16>(*Source,Count,Bytes);break;
            case 5123:OK=ExpandValues<uint16>(*Source,Count,Bytes);break;
            case 5126:OK=ExpandValues<float>(*Source,Count,Bytes);break;
        }
        if(!OK)return Fail(TEXT("Draco 顶点格式不支持"));
    }
    return true;
#else
    return Fail(TEXT("此平台需关闭 Draco 压缩后再导出"));
#endif
}

bool FReader::Part(int32 N,const Obj& Prim,const Values& Weights)
{
    const int32 Mode=Index(Prim,TEXT("mode"),4);
    if(!Prim||Mode<0||Mode>6)return Fail(TEXT("网格类型无效"));
    if(Mode<4){Out.Warning=TEXT("仅显示三角面，已跳过点线");return true;}
    const Obj Attr=Child(Prim,TEXT("attributes"));
    Expanded.Reset();
    if(auto Def=Child(Child(Prim,TEXT("extensions")),TEXT("KHR_draco_mesh_compression")))
    {
        if(Mode!=4||!Compression(Prim,Def,Attr))return Fail(TEXT("此 Draco 模型需要三角列表"));
    }
    FAccess Pos,Normal,Tangent,UV[4],Colors,Indices,Joints[2],WeightsByJoint[2];
    if(!Access(Index(Attr,TEXT("POSITION")),3,3,Pos))return false;
    const int32 Num=Pos.Count;
    if(Out.VertexCount+Num>MaxVertices||Out.Parts.Num()>=MaxParts)return Fail(TEXT("模型过大，请合并部件或减少顶点"));
    if(Prim->HasField(TEXT("indices"))&&(!Access(Index(Prim,TEXT("indices")),1,1,Indices)||
        (Indices.Type!=5121&&Indices.Type!=5123&&Indices.Type!=5125)||Indices.Normalized))return Fail(TEXT("三角面索引无效"));
    const int32 IndexCount=Indices.Start?Indices.Count:Num;
    const int32 FaceCount=Mode==4?IndexCount/3:IndexCount-2;
    if(FaceCount<=0||(Mode==4&&IndexCount%3)||Out.TriangleCount+FaceCount>MaxTriangles)
        return Fail(TEXT("三角面数量无效或超过上限"));
    auto Optional=[&](const TCHAR* Key,int32 Min,int32 Max,FAccess& A)
    {
        return !Attr->HasField(Key)||Access(Index(Attr,Key),Min,Max,A,Num);
    };
    if(!Optional(TEXT("NORMAL"),3,3,Normal)||!Optional(TEXT("TANGENT"),4,4,Tangent)||
       !Optional(TEXT("COLOR_0"),3,4,Colors))return false;
    for(int32 U=0;U<4;++U)if(!Optional(*FString::Printf(TEXT("TEXCOORD_%d"),U),2,2,UV[U]))return false;
    const Obj Node=Entry(Root,TEXT("nodes"),N);
    TArray<FMatrix> Bones;
    if(Node->HasField(TEXT("skin"))&&!Skin(Index(Node,TEXT("skin")),Attr,Bones,Num,Joints,WeightsByJoint))return false;
    struct FDelta{FAccess P,N,T;double Amount=0;};
    TArray<FDelta> Deltas;
    const auto& Morphs=Array(Prim,TEXT("targets"));
    for(int32 I=0;I<FMath::Min(Morphs.Num(),Weights.Num());++I)
    {
        const double Amount=Elem(Weights,I);
        if(Amount==0.)continue;
        if(Deltas.Num()>128)return Fail(TEXT("启用的形态键过多"));
        const Obj Def=Object(Morphs[I]);
        auto& D=Deltas.AddDefaulted_GetRef(); D.Amount=Amount;
        auto Delta=[&](const TCHAR* Key,FAccess& A){return Def&&(!Def->HasField(Key)||Access(Index(Def,Key),3,3,A,Num));};
        if(!Delta(TEXT("POSITION"),D.P)||!Delta(TEXT("NORMAL"),D.N)||!Delta(TEXT("TANGENT"),D.T))return false;
    }

    FPart& PartData=Out.Parts.AddDefaulted_GetRef();
    if(!Material(Index(Prim,TEXT("material")),PartData.Surface))return false;
    const auto& Surface=Out.Surfaces[PartData.Surface];
    for(const auto& Ref:Surface.Maps)
        if(Ref.Image>=0&&!UV[int32(Ref.CS.B)].Start)return Fail(TEXT("材质缺少相应的 UV 坐标"));
    auto& Verts=PartData.Section.ProcVertexBuffer;
    auto& Tris=PartData.Section.ProcIndexBuffer;
    Tris.Reserve(FaceCount*3);
    const FMatrix& World=Nodes[N].World;
    const bool Mirror=Bones.IsEmpty()&&World.Determinant()<0.;
    auto VertexIndex=[&](int32 I)
    {
        if(!Indices.Start)return I;
        const double V=Indices.At(I);
        return V<Num?int32(V):-1;
    };
    for(int32 Face=0;Face<FaceCount;++Face)
    {
        const int32 First=Mode==4?Face*3:Face;
        int32 A=VertexIndex(Mode==6?0:First),B=VertexIndex(First+1),C=VertexIndex(First+2);
        if(A<0||B<0||C<0)return Fail(TEXT("三角面引用了不存在的顶点"));
        if(A==B||B==C||C==A)continue;
        if(Mirror!=(Mode==5 && (Face&1)))Swap(B,C);
        Tris.Add(A);Tris.Add(B);Tris.Add(C);
    }
    if(Tris.IsEmpty()){Out.Parts.Pop();return true;}
    // Bounds, size, placement and the preview must all see the same vertices.
    // Some exporters keep orphan vertices or share an accessor between meshes.
    TArray<int32> Remap;
    Remap.Init(INDEX_NONE,Num);
    for(uint32 I:Tris)Remap[I]=0;
    int32 Referenced=0;
    for(int32& Dest:Remap)if(Dest==0)Dest=Referenced++;
    for(uint32& I:Tris)I=uint32(Remap[I]);
    Verts.SetNum(Referenced);
    TArray<uint8> Reversed;
    if(!Bones.IsEmpty())Reversed.SetNumUninitialized(Referenced);
    const FMatrix StaticNormals=World.TransposeAdjoint();
    for(int32 I=0;I<Num;++I)
    {
        if((I&8191)==0&&Stop->Load())return false;
        const int32 Dest=Remap[I];
        if(Dest==INDEX_NONE)continue;
        FProcMeshVertex& V=Verts[Dest];
        FVector P=Pos.V(I),Z=Normal.Start?Normal.V(I):FVector::ZeroVector,X=Tangent.Start?Tangent.V(I):FVector::ZeroVector;
        for(const auto& D:Deltas)
        {
            if(D.P.Start)P+=D.P.V(I)*D.Amount;
            if(D.N.Start)Z+=D.N.V(I)*D.Amount;
            if(D.T.Start)X+=D.T.V(I)*D.Amount;
        }
        if(P.ContainsNaN()||X.ContainsNaN()||Z.ContainsNaN())return Fail(TEXT("检测到无效的顶点坐标"));
        // Joint transforms are already in scene space, so don't apply mesh.World twice.
        FMatrix Pose=World;
        bool Flipped=Mirror;
        if(!Bones.IsEmpty())
        {
            FMatrix Blend;
            FMemory::Memzero(Blend);
            double Sum=0;
            for(int32 Set=0;Set<2&&Joints[Set].Start;++Set)for(int K=0;K<4;++K)
            {
                const int32 Joint=int32(Joints[Set].At(I,K));
                const double Influence=WeightsByJoint[Set].At(I,K);
                if(Influence==0.)continue;
                if(!Bones.IsValidIndex(Joint)||!FMath::IsFinite(Influence)||Influence<0.||Influence>1.001)
                    return Fail(TEXT("蒙皮权重或关节引用无效"));
                Sum+=Influence;
                Blend+=Bones[Joint]*Influence;
            }
            if(Sum>1.e-7)Pose=Blend*(1./Sum);
            Flipped=Pose.Determinant()<0.;
            Reversed[Dest]=uint8(Flipped);
        }
        V.Position=Convert(Pose.TransformPosition(P));
        if(V.Position.ContainsNaN()||V.Position.GetAbsMax()>1.e7)return Fail(TEXT("模型尺寸超出范围"));
        V.Normal=FVector::ZeroVector;
        if(Normal.Start)
        {
            const FMatrix& Normals=Bones.IsEmpty()?StaticNormals:Pose.TransposeAdjoint();
            V.Normal=Convert(Normals.TransformVector(Z)).GetSafeNormal(1.e-30)*(Flipped?-1.:1.);
        }
        V.Tangent=FProcMeshTangent(Convert(Pose.TransformVector(X)).GetSafeNormal(1.e-30),
            Tangent.Start&&((Tangent.At(I,3)>0.)!=Flipped));
        for(int32 U=0;U<4;++U)if(UV[U].Start)
        {
            const FVector2D Pair(UV[U].At(I,0),UV[U].At(I,1));
            if(Pair.ContainsNaN()||Pair.GetAbsMax()>1.e6)return Fail(TEXT("贴图坐标超出范围"));
            (U==0?V.UV0:U==1?V.UV1:U==2?V.UV2:V.UV3)=Pair;
        }
        if(Colors.Start)
        {
            const FLinearColor Paint(Colors.At(I),Colors.At(I,1),Colors.At(I,2),Colors.Dims==4?Colors.At(I,3):1.);
            if(!FMath::IsFinite(Paint.R+Paint.G+Paint.B+Paint.A))return Fail(TEXT("顶点颜色无效"));
            V.Color=Paint.ToFColor(false);
        }
    }
    // A skin can mirror just one limb. Use the handedness of the actual
    // blended joint frames, not the transform of the (ignored) mesh node.
    if(!Reversed.IsEmpty())for(int32 J=0;J<Tris.Num();J+=3)
    {
        const uint32 A=Tris[J],B=Tris[J+1],C=Tris[J+2];
        const int32 Negative=Reversed[A]+Reversed[B]+Reversed[C];
        bool Reverse=Negative>=2;
        if(Normal.Start&&Negative>0&&Negative<3)
        {
            const auto& VA=Verts[A];const auto& VB=Verts[B];const auto& VC=Verts[C];
            const auto Direction=(VC.Position-VA.Position)^(VB.Position-VA.Position);
            const double Dot=Direction|(VA.Normal+VB.Normal+VC.Normal);
            if(FMath::Abs(Dot)>1.e-20)Reverse=Dot<0.;
        }
        if(Reverse)Swap(Tris[J+1],Tris[J+2]);
    }
    // glTF requires flat faces in the absence of NORMAL. Split corners so a
    // shared position on a hard edge doesn't average unrelated face normals.
    if(!Normal.Start)
    {
        if(Tris.Num()>MaxVertices-Out.VertexCount)return Fail(TEXT("缺少法线，展开后顶点过多，请带法线重新导出"));
        TArray<FProcMeshVertex> Flat;
        Flat.Reserve(Tris.Num());
        for(int32 I=0;I<Tris.Num();++I)
        {
            auto& Corner=Flat.Add_GetRef(Verts[Tris[I]]);
            Corner.Tangent=FProcMeshTangent(FVector::ZeroVector,false);
            Tris[I]=I;
        }
        Verts=MoveTemp(Flat);
    }
    const bool NeedTangent=(!Normal.Start||!Tangent.Start)&&Surface.Maps[2].Image>=0;
    TArray<FVector> Bitangents;
    if(NeedTangent)Bitangents.SetNumZeroed(Verts.Num());
    const int32 Set=int32(Surface.Maps[2].CS.B);
    auto UVAt=[Set](const FProcMeshVertex& V){return Set==0?V.UV0:Set==1?V.UV1:Set==2?V.UV2:V.UV3;};
    if(!Normal.Start||NeedTangent)for(int32 J=0;J<Tris.Num();J+=3)
    {
        FProcMeshVertex& A=Verts[Tris[J]];
        FProcMeshVertex& B=Verts[Tris[J+1]];
        FProcMeshVertex& C=Verts[Tris[J+2]];
        const FVector E=B.Position-A.Position,F=C.Position-A.Position;
        if(!Normal.Start)
        {
            const FVector NormalSum=F^E;
            A.Normal+=NormalSum;B.Normal+=NormalSum;C.Normal+=NormalSum;
        }
        if(NeedTangent)
        {
            const auto S=UVAt(B)-UVAt(A),T=UVAt(C)-UVAt(A);
            const double Det=S.X*T.Y-S.Y*T.X;
            if(FMath::Abs(Det)<1.e-15)continue;
            const FVector X=(E*T.Y-F*S.Y)/Det,Y=(F*S.X-E*T.X)/Det;
            for(int32 K=0;K<3;++K)
            {
                Verts[Tris[J+K]].Tangent.TangentX+=X;
                Bitangents[Tris[J+K]]+=Y;
            }
        }
    }
    for(int32 I=0;I<Verts.Num();++I)
    {
        auto& V=Verts[I];
        if(!V.Normal.Normalize(1.e-30))V.Normal=FVector::UpVector;
        FVector& X=V.Tangent.TangentX;
        X-=V.Normal*(X|V.Normal);
        if(!X.Normalize(1.e-30)){FVector Y;V.Normal.FindBestAxisVectors(X,Y);}
        if(NeedTangent)V.Tangent.bFlipTangentY=((V.Normal^X)|Bitangents[I])<0.;
    }
    Out.VertexCount+=Verts.Num();Out.TriangleCount+=Tris.Num()/3;
    return true;
}
}

TSharedPtr<MarchGlb::FModel> MarchGlb::Decode(const FString& File,const FStop& Stop,IImageWrapperModule& Images,int64 Budget)
{
    const double Begin=FPlatformTime::Seconds();
    auto Model=MakeShared<FModel>();
    Reader::FReader Loader(*Model,Stop,Images,Budget);
    if(!Loader.Load(File)&&Model->Error.IsEmpty())Model->Error=TEXT("无法载入模型");
    Model->Seconds=FPlatformTime::Seconds()-Begin;
    return Model;
}
