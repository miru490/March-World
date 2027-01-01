#include "WoodPivot.h"
#include "Windows/WindowsHWrapper.h"
#ifdef RGB
#undef RGB
#endif
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "StudyBuilder.h"
#include "StudyCharacter.h"
#include "StudyGameMode.h"
#include "StudyUnits.h"
#include "StudyWood.h"
#include "RoomStudio.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodyInstance.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"

namespace TimberTurning
{
    static bool Sphere(UBoxComponent* Root,const FBearingBar& Block,FVector Origin,int WoodId)
    {
        auto* Owner=Root->GetOwner();
        auto* Mode=Owner->GetWorld()->GetAuthGameMode<AStudyGameMode>();
        if(!Mode)return false;
        auto* Skin=NewObject<UProceduralMeshComponent>(Owner);
        Skin->SetMobility(EComponentMobility::Movable);Skin->SetupAttachment(Root);
        Skin->SetRelativeLocationAndRotation(Block.Bounds.GetCenter()-Origin,Block.Rotation);
        Skin->SetCollisionEnabled(ECollisionEnabled::NoCollision);Skin->SetCastShadow(true);
        Skin->SetLightingChannels(true,true,false);
        TArray<FVector> P,N;TArray<int32> Tris;TArray<FVector2D> UV;
        const double R=Block.Bounds.GetExtent().X;
        constexpr int Slices=40,Bands=24;
        for(int Y=0;Y<=Bands;++Y)for(int X=0;X<=Slices;++X)
        {
            double A=Y*UE_DOUBLE_PI/Bands,B=X*2.*UE_DOUBLE_PI/Slices;
            const FVector Axis(FMath::Sin(A)*FMath::Cos(B),FMath::Sin(A)*FMath::Sin(B),FMath::Cos(A));
            P.Add(Axis*R);N.Add(Axis);UV.Emplace(double(X)/Slices,double(Y)/Bands);
            if(X&&Y)
            {
                int D=Y*(Slices+1)+X,C=D-1,F=D-Slices-1,E=F-1;
                if(Y>1)Tris.Append({E,F,C});
                if(Y<Bands)Tris.Append({F,D,C});
            }
        }
        Skin->CreateMeshSection(0,P,Tris,N,UV,TArray<FColor>(),TArray<FProcMeshTangent>(),false);
        auto* Finish=UMaterialInstanceDynamic::Create(Mode->WoodMaterial(),Skin);
        const float Diam=R/3.2;
        Finish->SetVectorParameterValue(TEXT("Dims"),FLinearColor(Diam,Diam,Diam));
        Finish->SetVectorParameterValue(TEXT("GrainAxis"),FLinearColor(0,1,2));
        Finish->SetVectorParameterValue(TEXT("BoardSlice"),FLinearColor(.12f*WoodId,.06f*WoodId,.17f));
        Skin->SetMaterial(0,Finish);Skin->RegisterComponent();
        return true;
    }
}
namespace Mech01{UStaticMeshComponent* Face(USceneComponent*,FVector,FVector,uint32,int,FQuat);}
namespace PlankPivot
{
    constexpr double Unit=StudyUnits::UUPerCm/10.;
    FVector Basis(int I)
    {
        FVector Axis=FVector::ZeroVector;
        Axis[I]=1.;
        return Axis;
    }
    FString Vec(FVector V){return FString::Printf(TEXT("%.5f,%.5f,%.5f"),V.X,V.Y,V.Z);}
    bool Usable(UBoxComponent* Box)
    {
        return IsValid(Box)&&Box->IsRegistered()&&Box->IsPhysicsCollisionEnabled()&&Box->IsQueryCollisionEnabled()&&
            Box->GetCollisionResponseToChannel(ECC_Pawn)==ECR_Block&&Box->GetCollisionResponseToChannel(ECC_Visibility)==ECR_Block;
    }
    bool Standing(const AStudyCharacter& P,const UBoxComponent* Box){return P.GetMovementBaseObject()==Box;}
    FString Id(int I){return FString::Printf(TEXT("#%d"),I);}
}

FWoodPivot::FWoodPivot(AStudyCharacter& Owner):P(Owner),B(Owner.Builder)
{
    Trace=FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"));
}

bool FWoodPivot::Enabled()
{
    // The ordinary player can use bearings. A QA environment never
    // borrows player access if the explicit QA launch is malformed.
    ::SetLastError(ERROR_SUCCESS);
    if(::GetEnvironmentVariableW(TEXT("WORLDUE_QA_DIR"),nullptr,0)==0&&::GetLastError()==ERROR_ENVVAR_NOT_FOUND)return true;
    return false;
}
bool FWoodPivot::Active()const{return Installed.Active();}
bool FWoodPivot::Member(int I)const{return Active()&&Installed.Contains(I);}
bool FWoodPivot::Panel(int I)const{return Active()&&Installed.Board==I;}
void FWoodPivot::Say(const FString& Text,bool Error,double Duration)
{
    Toast=Text;Alert=Error;Until=FPlatformTime::Seconds()+Duration;
    if(Trace)UE_LOG(LogTemp,Display,TEXT("PivotNote frame=%llu warn=%d text=%s"),GFrameCounter,int(Error),*Text);
}
void FWoodPivot::ResetDraft(){Draft=FWoodAxis();DraftSeq=0;FirstPick=0;}
bool FWoodPivot::Cancel()
{
    if(!Draft.Post)return false;
    ResetDraft();Say(Active()?TEXT("取消改装，原连接保留"):TEXT("已取消装轴，木件保持原状"));
    Log(TEXT("Cancel"));return true;
}
bool FWoodPivot::Pickable(int Id,bool AsBoard)
{
    using namespace PlankPivot;
    const auto* A=B.Parts.Find(Id);
    if(!A||!Usable(A->Body.Get())){Say(AsBoard?TEXT("请对准自建的单块门板"):TEXT("请对准自己搭的门柱或固定件"),true);return false;}
    if(B.Released.Contains(Id)){Say(TEXT("散木请先复固再装轴"),true);return false;}
    if(A->Group&&AsBoard){Say(TEXT("活动端请选单件，组合件在 8 中夹装"));return false;}
    if(Standing(P,A->Body.Get())){Say(TEXT("先从这块木料上走下来"),true);return false;}
    if(A->Box.ComputeSquaredDistanceToPoint(P.GetPawnViewLocation())>FMath::Square(B.ReachMM*Unit))
    {Say(TEXT("离木件太远，请走近"),true);return false;}
    if(AsBoard)
    {
        if(Id==Draft.Post){Say(TEXT("另选一件木料作为活动板"),true);return false;}
        if(int Lost=B.WouldLose(Id)){Say(FString::Printf(TEXT("木件 #%d 依赖这块板，先补支撑"),Lost),true);return false;}
    }
    return true;
}

FWoodPivot::FGeometry FWoodPivot::Geometry(const FWoodAxis& A)const
{
    using namespace PlankPivot;
    FGeometry G;
    const auto* L=B.Parts.Find(A.Board);
    if(!L||!A.Valid())return G;
    G.Center=L->Box.GetCenter();
    G.Base=B.Parts.FindChecked(A.Post).Box.GetCenter();
    G.Span=L->Box.GetSize()[A.Span];
    G.Length=L->Box.GetSize()[A.Axis];
    G.Depth=L->Box.GetSize()[A.Depth()];
    if(A.Continuous)
    {
        const auto S=A.PinJoint()?FVector(L->Size):A.Stock(L->Size);
        G.FullTurn=true;G.Free=A.U();G.Direction=A.V();G.Line=A.W();
        G.Length=S.Z*Unit;G.Span=S.X*Unit;G.Depth=S.Y*Unit;
        if(A.PinJoint())
        {
            if(auto* Root=B.OnBoard(A.Post))
            {
                G.Base=Root->Actual.Center;
                const auto& R=Root->Installed;
                if(!B.Parts.Contains(A.PivotMember))return G;
                FVector At;FQuat Rot;
                if(!A.Socket(R,R.Blank(B.Parts.FindChecked(A.Post).Size),FVector(B.Parts.FindChecked(A.PivotMember).Size),At,Rot))return G;
                G.Bind=Rot*A.Frame().Inverse();
                const double Slant=FMath::Abs(FMath::Tan(FMath::DegreesToRadians(double(A.Lean))));
                const double Gap=.35+.5*Slant*FMath::Sqrt(S.X*S.X+S.Y*S.Y);
                G.Center=G.Base+(At+Rot.GetAxisZ()*(Gap+.5*S.Z))*Unit;
            }
        }
        else G.Center=A.Hub(B.Parts.FindChecked(A.Post).Box,L->Size);
        G.Pin=G.Center;G.Hand=G.Center+G.Free*(.47*G.Span);return G;
    }
    G.Free=Basis(A.Span)*-A.Edge;
    G.Direction=Basis(A.Depth())*A.Face;
    G.Line=G.Free.Cross(G.Direction);
    // The hinge passes through the chosen corner, not through the centre of
    // the board. Its back edge can clear a post even at a flush side joint.
    G.Pin=G.Center-G.Free*(.5*G.Span)+G.Direction*(.5*G.Depth);
    if(A.Assembly)
    {
        const auto* Post=B.Parts.Find(A.Post);
        FWoodBearingKit Preview;
        if(Post&&Preview.Layout(A,Post->Box,L->Box))G.Pin=Preview.Reference;
    }
    if(!A.Assembly)G.Pin[A.Axis]+=double(A.StationUM)*.001*Unit;
    G.Hand=G.Center+G.Free*(.36*G.Span);
    return G;
}

bool FWoodPivot::Check(const FWoodAxis& A,FString& Why,bool CheckPlayer)const
{
    using namespace PlankPivot;
    auto No=[&](const FString& Msg){Why=Msg;return false;};
    if(!A.Valid())return No(TEXT("先选两个不同的木件"));
    if(!B.Leased()||B.bReadOnly||B.IsLoose()||P.bHarbor)return No(TEXT("请先松手，按 C 留场后在寝室装轴"));
    auto* S=B.Parts.Find(A.Post);
    auto* L=B.Parts.Find(A.Board);
    if(B.Released.Contains(A.Post)||B.Released.Contains(A.Board))return No(TEXT("先把散木复固再挂轴"));
    if(B.Severed.Contains(A.LinkId))return No(TEXT("此接点已断开 · 先撤销分离或拆回独立件"));
    if(Active()&&Installed.LinkId!=A.LinkId)return No(TEXT("改装身份已变化，请取消重选"));
    if(A.LinkId<=0||A.LinkId>=MAX_int32)return No(TEXT("转轴编号不可用"));
    if(auto* Existing=B.Hinges.Find(A.LinkId);Existing&&Existing->Get()!=this)return No(TEXT("转轴编号已使用"));
    if(!S||!L||!Usable(S->Body.Get())||!Usable(L->Body.Get()))return No(TEXT("木件已经变化，请重新选取"));
    if(L->Group)return No(TEXT("活动端属刚接组合，可在夹装中整组固定，或解组后单独装轴"));
    if(P.UI&&P.UI->Power.OnTimber(L->Box))return No(TEXT("门板上有电气样件，请先移走再装轴"));
    if(S->Body->IsSimulatingPhysics()&&!B.ActiveSupport(A.Post))return No(TEXT("承载端没有有效关节"));
    if(B.Articulated(A.Post)&&A.Assembly&&(!A.Pin||!A.Lower||!A.Upper))
        return No(TEXT("活动支座需装齐两套和销，再松夹"));
    if(B.ActiveSupport(A.Post)&&!NearReference(A.Post))return No(TEXT("承载件转动中 · 在机架 T 临夹后安装"));
    if(B.OnSpindle(A.Post)||B.OnSpindle(A.Board))return No(TEXT("夹件由主轴承载 · 请在轴与绕线选 9 加活动接点"));
    if(A.PinJoint())
    {
        auto* Root=B.OnBoard(A.Post);
        if(!Root||!B.JointRootOK(A,Root->Installed))return No(TEXT("活动接点必须落在所选承载件的端面内"));
    }

    for(const auto& It:B.Hinges)
    {
        const auto& R=It.Value->Installed;
        if(R.LinkId==A.LinkId)continue;
        if(R.Board==A.Post&&R.Post==A.Board)return No(TEXT("反接将失去固定支撑，请换一个支座"));
        if(R.Board!=A.Board)continue;
        if(A.Assembly||R.Assembly)return No(TEXT("轴套占用这条轴线 · 两点支承请用简化轴"));
        if(!A.SameLine(R))return No(TEXT("两轴不共线或开向冲突 · 请选择同一沿、同一面"));
        if(FMath::Abs(A.StationUM-R.StationUM)<2000)return No(TEXT("装点重合 · 按上下键分开至少 2 mm"));

    }
    if(!A.Continuous&&!A.Assembly&&A.Axis==2)
    {
        const int I=A.Axis;
        double Z=L->Box.GetCenter()[I]+A.StationUM*.001*Unit;
        if(Z<S->Box.Min[I]-.01*Unit||Z>S->Box.Max[I]+.01*Unit||FMath::Abs(A.StationUM)>(L->Size[I]*500-990))
            return No(TEXT("装点超出共同轴段 · 请调节高度或移动支座"));
    }
    auto Candidate=B.Axes();
    Candidate.RemoveAll([&](const FWoodAxis& R){return R.LinkId==A.LinkId;});
    Candidate.Add(A);
    TArray<int32> Loose;B.Released.GetKeys(Loose);
    if(!B.StableGraph(B.Parts,Candidate,Loose))return No(TEXT("机构缺少固定根或承托冲突，请检查两端"));

    if(CheckPlayer&&(Standing(P,S->Body.Get())||Standing(P,L->Body.Get())))return No(TEXT("离开木件再装轴"));
    if(int Lost=B.WouldLose(A.Board))return No(FString::Printf(TEXT("移开此板会让 #%d 悬空"),Lost));
    if(A.Continuous)
    {
        for(const auto& C:A.Mounts)
        {
            const auto* Part=B.Parts.Find(C.Id);
            if(!Part||!Part->Body.IsValid()||B.Released.Contains(C.Id)||Standing(P,Part->Body.Get())||P.UI->Power.OnTimber(Part->Box))
                return No(TEXT("待夹件已占用，请先移开器材或松手"));
        }
        if(A.PoweredType())
        {
            const auto Problem=B.ClipError(A);
            if(!Problem.IsEmpty())return No(Problem);
        }
        if(!B.MountCompatible(B.Parts,A))return No(TEXT("检查轴根是否在支座面内、夹件是否贴合及端点能否独立承载"));
        return true;
    }
    const auto G=Geometry(A);
    if(G.Depth<2.*Unit||G.Span<12.*Unit||G.Length<12.*Unit||G.Depth*1.3>G.Span)
        return No(TEXT("请选扁长门板，厚度至少 2 mm，宽高至少 12 mm"));
    const double Gap=FMath::Clamp(G.Span*.24,12.*Unit,120.*Unit);
    const FVector Separation=((L->Box.GetCenter()-S->Box.GetCenter()).GetAbs()-
        L->Box.GetExtent()-S->Box.GetExtent()).ComponentMax(FVector::ZeroVector);
    if(Separation.Size()>Gap)
        return No(FString::Printf(TEXT("两件相隔太远，间隙需在 %.1f mm 以内"),Gap/Unit));
    if(A.Assembly)
    {
        FWoodBearingKit Preview;
        if(!Preview.Layout(A,S->Box,L->Box))return No(TEXT("请避开出生点，板宽至少 24 mm，柱板重叠至少 24 mm 且达到板高 42%"));
    }
    return true;
}

bool FWoodPivot::Ready(const FWoodAxis& A,FString& Why)const
{
    using namespace PlankPivot;
    const auto* L=B.Parts.Find(A.Board);
    if(!L||!L->Body.IsValid()){Why=TEXT("门板已变化");return false;}
    if(B.TouchesPlayer(P,L->Box)||Standing(P,L->Body.Get()))
    {Why=TEXT("原位有人，请先走出门洞，连接保持不变");return false;}
    FCollisionQueryParams Query(SCENE_QUERY_STAT(TimberHingeHome),false,&P);
    Query.AddIgnoredActor(L->Body->GetOwner());
    if(!B.ClearLive(L->Box,A.Board)||P.GetWorld()->OverlapBlockingTestByChannel(L->Box.GetCenter(),FQuat::Identity,ECC_Pawn,
        FCollisionShape::MakeBox(L->Box.GetExtent()-FVector(.025*Unit)),Query))
    {Why=TEXT("原位被占用，请先移开障碍再拆装");return false;}
    return true;
}

bool FWoodPivot::ClearFor(const FBox& Box)const
{
    if(!Active())return true;
    if(!Leaf.IsValid()||!Leaf->Plank.IsValid())return false;
    if(Installed.Assembly)
    {
        // A block must fit both today's pose and the closed pose restored
        // on the next boot. Reserve the collar walls as well as the timber.
        for(const auto& Bar:Kit.Moving)
            if(Bar.Bounds.ExpandBy(-.01*PlankPivot::Unit).Intersect(Box))return false;
        for(auto* Part:{Leaf->Rack.Get(),Leaf->Spindle.Get()})if(Part)
        {
            TInlineComponentArray<UPrimitiveComponent*> Shapes(Part);
            for(auto* Shape:Shapes)
                if(Shape->IsPhysicsCollisionEnabled()&&Shape->OverlapComponent(Box.GetCenter(),FQuat::Identity,
                    FCollisionShape::MakeBox(Box.GetExtent()-FVector(.01*PlankPivot::Unit))))return false;
        }
    }
    // Do not treat the empty corners of a rotated AABB as actual wood.
    return !Leaf->Plank->OverlapComponent(Box.GetCenter(),FQuat::Identity,
        FCollisionShape::MakeBox(Box.GetExtent()-FVector(.01*PlankPivot::Unit)));
}

void FWoodPivot::SelectEdge()
{
    const auto& S=B.Parts.FindChecked(Draft.Post);
    const auto& L=B.Parts.FindChecked(Draft.Board);
    Draft.Span=L.Size.X>L.Size.Y?0:1;
    Draft.Axis=2;
    const FVector Delta=S.Box.GetCenter()-L.Box.GetCenter();
    Draft.Edge=Delta[Draft.Span]<0.?-1:1;
    Draft.Face=P.GetPawnViewLocation()[Draft.Depth()]<L.Box.GetCenter()[Draft.Depth()]?1:-1;
    Cursor=Draft.Edge;
    if(!Draft.LinkId)Draft.LinkId=B.NextLink;
    const double Shared=(FMath::Max(L.Box.Min.Z,S.Box.Min.Z)+FMath::Min(L.Box.Max.Z,S.Box.Max.Z))*.5;
    Draft.StationUM=FMath::RoundToInt((Shared-L.Box.GetCenter().Z)*1000./PlankPivot::Unit);
}

void FWoodPivot::Pick()
{
    auto& U=*P.UI;
    if(B.bDirty||B.bReadOnly||!B.Leased()||B.IsLoose()){Say(TEXT("请先保存，再松手并按 C 放开选择"),true);return;}
    B.Update(P,0);
    const int Id=B.TargetId;
    if(Active()&&!Draft.Post)
    {
        if(Installed.Continuous){Say(TEXT("整周轴 · Ctrl+B 加工绕组，退格拆轴"),false);return;}
        if(!Member(Id)){Say(TEXT("瞄准新门柱装轴，或瞄准已有板改装"),true);return;}
        U.BareHands();
        Draft=Installed;Cursor=Draft.Edge;DraftSeq=B.Sequence;
        Say(TEXT("改装预览 · 确认时门板将重新装夹"));
        Log(TEXT("Adjust"));return;
    }
    if(!Draft.Post)
    {
        int Base=Id,Board=0;
        if(B.bSelecting)
        {
            if(B.Selection.Num()>2){Say(TEXT("只选择一根门柱和一块门板"),true);return;}
            if(B.Selection.Num()==1)Base=*B.Selection.CreateConstIterator();
            if(B.Selection.Num()==2)
            {
                Base=B.Selection.Contains(FirstPick)?FirstPick:0;
                for(int Candidate:B.Selection)if(Candidate!=Id&&!Base)Base=Candidate;
                for(int Candidate:B.Selection)if(Candidate!=Base)Board=Candidate;
            }
        }
        if(!Pickable(Base,false))return;
        U.BareHands();Draft.Post=Base;DraftSeq=B.Sequence;
        Toast.Reset();Log(TEXT("Post"));
        if(!Board)return;
        if(!Pickable(Board,true))return;
        Draft.Board=Board;SelectEdge();Log(TEXT("Preview"));return;
    }
    if(DraftSeq!=uint64(B.Sequence)){ResetDraft();Say(TEXT("作品已变化，请重新选取"),true);return;}
    if(!Draft.Board)
    {
        if(!Pickable(Id,true))return;
        Draft.Board=Id;SelectEdge();Toast.Reset();Log(TEXT("Preview"));return;
    }
    FString Why;
    if(!Check(Draft,Why)||!Ready(Draft,Why)){Say(Why,true);Log(TEXT("Reject"),TEXT("Geometry"));return;}
    const double Max=PlankPivot::Unit*B.ReachMM;
    for(int Key:{Draft.Post,Draft.Board})
        if(B.Parts.FindChecked(Key).Box.ComputeSquaredDistanceToPoint(P.GetPawnViewLocation())>Max*Max)
        {Say(TEXT("请走近门板和门柱再确认"),true);return;}
    const bool Changing=Active(),Identical=Draft==Installed;
    if(!Build(Draft,Why)){Say(Why,true);return;}
    ResetDraft();U.BareHands();
    if(!Identical)B.Commit(P,Changing?TEXT("调整转轴"):TEXT("安装转轴"),2);
    if(!B.bDirty)Say(Installed.Continuous?TEXT("整周轴已装 · Ctrl+B 制作铜件"):Installed.Assembly?(Values.Engaged==3?TEXT("轴销穿过两套 · 只靠接触限位"):TEXT("支承不完整 · 试推看偏移")):
                      TEXT("转轴已装好 · 试着推开门"),false,1.25);
    Log(TEXT("Mount"));
}

bool FWoodPivot::Restore(const FWoodAxis& Spec,FString& Why)
{
    // No save here. The loader or the journal publishes the exact validated
    // snapshot only after the replacement body and constraint are usable.
    if(!Spec.Active()&&!Active())return true;
    if(Spec.Active()&&Active()&&Spec.Board!=Installed.Board){Why=TEXT("MountMismatch");return false;}
    if(Spec.Active()?!Build(Spec,Why):!Fix(Why))return false;
    ResetDraft();Toast.Reset();Log(Spec.Active()?TEXT("Restore"):TEXT("RestoreFixed"));
    return true;
}

UPhysicsConstraintComponent* FWoodPivot::MakeJoint(APlayerTimber* Actor,UBoxComponent* Body,UBoxComponent* Fixed,const FGeometry& G)
{
    auto* Link=NewObject<UPhysicsConstraintComponent>(Actor);
    if(!Link)return nullptr;
    const FQuat BasisRotation=FQuat::FindBetweenNormals(FVector::ForwardVector,G.Line);
    const FQuat Offset(FVector::ForwardVector,G.FullTurn?0.:FMath::DegreesToRadians(55.));
    Link->SetWorldLocationAndRotation(G.Pin,BasisRotation);
    Link->SetLinearXLimit(LCM_Locked,0);
    Link->SetLinearYLimit(LCM_Locked,0);
    Link->SetLinearZLimit(LCM_Locked,0);
    Link->SetAngularSwing1Limit(ACM_Locked,0);
    Link->SetAngularSwing2Limit(ACM_Locked,0);
    Link->SetAngularTwistLimit(G.FullTurn?ACM_Free:ACM_Limited,G.FullTurn?0.f:55.f);
    Link->ConstraintInstance.AngularRotationOffset=Offset.Rotator();
    Link->SetProjectionEnabled(false);Link->SetDisableCollision(false);
    Link->RegisterComponent();
    Link->SetConstrainedComponents(Body,NAME_None,Fixed,NAME_None);
    UPrimitiveComponent *One=nullptr,*Two=nullptr;
    FName NameA,NameB;
    Link->GetConstrainedComponents(One,NameA,Two,NameB);
    if(!Link->ConstraintInstance.IsValidConstraintInstance()||One!=Body||Two!=Fixed)
    {Link->DestroyComponent();return nullptr;}
    // Derive both local frames from the same legal reference pose, not the
    // live world of a parent which might already have rotated a fraction.
    Link->SetConstraintReferenceFrame(EConstraintFrame::Frame1,FTransform(BasisRotation,G.Pin-G.Center));
    Link->SetConstraintReferenceFrame(EConstraintFrame::Frame2,FTransform(G.Bind*BasisRotation*Offset,G.Pin-G.Base));
    return Link;
}
void FWoodPivot::RegisterLink(const FWoodAxis& A,APlayerTimber* Actor,const FGeometry& G,UPhysicsConstraintComponent* Joint)
{
    Installed=A;Actual=G;Leaf=Actor;Bearing=Joint;
    B.NextLink=FMath::Max(B.NextLink,A.LinkId+1);
    B.Hinges.Add(A.LinkId,B.PivotTool);
    auto* Lead=B.OnBoard(A.Board);
    Actor->Mechanism=B.Hinges.FindChecked(Lead->Installed.LinkId);
    Actor->Hinge=Lead->Bearing;
    B.ClearAxisPick();Values=FWoodAxisReading();
    LastKick=LastHit=-60.;Peak=MaxDrift=0.;
    PadHits=SeatHits=0;LastSeat=LastPad=FVector::ZeroVector;
    Actor->Plank->WakeRigidBody();
    if(auto* Parent=B.Parts.FindChecked(A.Post).Body.Get();Parent&&Parent->IsSimulatingPhysics())Parent->WakeRigidBody();
    B.Audit();ReadState();Snapshot(TEXT("attach"));
}
bool FWoodPivot::NearReference(int32 Id)const
{
    const auto* Part=B.Parts.Find(Id);
    if(!Part||!Part->Body.IsValid())return false;
    auto* Body=Part->Body.Get();
    if(B.Vises.Contains(Id))return true;
    return
        (!Body->IsSimulatingPhysics()||Body->GetPhysicsAngularVelocityInRadians().Size()<.06);
}
void FWoodPivot::MoveStation(int Sign)
{
    if(!Draft.Active()||Draft.Assembly)return;
    const auto& Post=B.Parts.FindChecked(Draft.Post).Box;
    const auto& PanelBox=B.Parts.FindChecked(Draft.Board).Box;
    const int I=Draft.Axis;
    const double C=PanelBox.GetCenter()[I];
    const double Min=(FMath::Max(PanelBox.Min[I],Post.Min[I])-C)/PlankPivot::Unit+1.;
    const double Max=(FMath::Min(PanelBox.Max[I],Post.Max[I])-C)/PlankPivot::Unit-1.;
    if(Max<=Min){Say(TEXT("两件没有足够的轴向重叠"),true);return;}
    const double Step=FMath::Clamp((Max-Min)/6.,2.,50.);
    Draft.StationUM=FMath::RoundToInt(FMath::Clamp(Draft.StationUM*.001+Step*Sign,Min,Max)*1000.);
    Toast.Reset();Log(TEXT("Station"));
}
void FWoodPivot::Snapshot(const TCHAR* Op)const
{
    if(!Active()||!Leaf.IsValid())return;
    auto* Body=Leaf->Plank.Get();
    const auto* Base=B.Parts.Find(Installed.Post);
    auto* Parent=Base?Base->Body.Get():nullptr;
    if(!Body||!Parent)return;
    using namespace PlankPivot;
    const auto TP=Parent->GetComponentTransform(),TB=Body->GetComponentTransform();
    const FVector AP=TP.TransformPosition(Actual.Pin-Actual.Base)/Unit;
    const FVector AB=TB.TransformPosition(Actual.Pin-Actual.Center)/Unit;
    const FVector DP=TP.TransformVectorNoScale(Actual.Bind.RotateVector(Actual.Line));
    const FVector DB=TB.TransformVectorNoScale(Actual.Line);
    UPrimitiveComponent *One=nullptr,*Two=nullptr; FName A,Bone;
    if(Bearing.IsValid())Bearing->GetConstrainedComponents(One,A,Two,Bone);
    const bool Bound=Bearing.IsValid()&&Bearing->ConstraintInstance.IsValidConstraintInstance()&&One==Body&&Two==Parent;
    const auto Rot=TB.GetRotation();
    UE_LOG(LogTemp,Display,TEXT("AxisState op=%s frame=%llu link=%d post=%d board=%d parentBody=%u body=%u parentSim=%d sim=%d slept=%d kind=%d joint=%d constraint=%u engaged=%d station=%d localP=%s localB=%s anchorP=%s anchorB=%s axisP=%s axisB=%s errorMM=%.6f relDeg=%.6f rate=%.6f center=%s q=%.7f,%.7f,%.7f,%.7f count=%d boards=%d stock=%lld seq=%lld"),
        Op,GFrameCounter,Installed.LinkId,Installed.Post,Installed.Board,Parent->GetUniqueID(),Body->GetUniqueID(),
        int(Parent->IsSimulatingPhysics()),int(Body->IsSimulatingPhysics()),int(!Body->IsAnyRigidBodyAwake()),
        Installed.Assembly,int(Bound),Bearing.IsValid()?Bearing->GetUniqueID():0u,Values.Engaged,Installed.StationUM,
        *Vec((Actual.Pin-Actual.Base)/Unit),*Vec((Actual.Pin-Actual.Center)/Unit),*Vec(AP),*Vec(AB),*Vec(DP),*Vec(DB),
        FVector::Dist(AP,AB),Values.Angle,Values.Speed,*Vec(TB.GetLocation()/Unit),Rot.X,Rot.Y,Rot.Z,Rot.W,
        B.Hinges.Num(),B.BoardCount(),B.BalanceMM3,B.Sequence);
}


bool FWoodPivot::Build(const FWoodAxis& A,FString& Why)
{
    using namespace PlankPivot;
    auto* W=P.GetWorld();
    auto* Mode=W?W->GetAuthGameMode<AStudyGameMode>():nullptr;
    if(!Mode||!Check(A,Why)||!Ready(A,Why))return false;
    TArray<FWoodPivot*> Rebind;
    if(Active()&&!(Installed==A)&&(Installed.Continuous||Installed.Mounts.Num()||A.Mounts.Num()))
    {
        if(P.UI->Power.MotorOn(A.LinkId)||!BoundedSlow())
        {Why=TEXT("先断开电路并等轴停稳");return false;}
        for(auto& It:B.Hinges)if(It.Value->Installed.Post==A.Board)
        {
            auto* Child=It.Value.Get();const auto& Joint=Child->Installed;
            if(!Child->Bearing.IsValid()||!Child->Leaf.IsValid()||!Child->Leaf->Plank.IsValid()||
               (Joint.PinJoint()&&!B.JointRootOK(Joint,A))||!NearReference(A.Board)||A.Axis!=Installed.Axis||A.Face!=Installed.Face||
               A.Along!=Installed.Along||A.Across!=Installed.Across)
            {Why=FString::Printf(TEXT("先临夹承载件或卸相关接点 %d"),Joint.LinkId);return false;}
            Rebind.Add(Child);
        }
        for(const auto& C:Installed.Mounts)if(!A.Clamped(C.Id))
        {
            const auto& OldWing=B.Parts.FindChecked(C.Id);
            FCollisionQueryParams Query(SCENE_QUERY_STAT(BladeHome),false,&P);
            Query.AddIgnoredActor(Leaf.Get());
            if(B.TouchesPlayer(P,OldWing.Box)||W->OverlapBlockingTestByChannel(OldWing.Box.GetCenter(),FQuat::Identity,ECC_Pawn,
                FCollisionShape::MakeBox(OldWing.Box.GetExtent()-FVector(.02*Unit)),Query))
            {Why=TEXT("木件原位被占用，先让开");return false;}
        }
    }
    if(!Active()&&!B.OnBoard(A.Board))
    {
        for(auto& It:B.Hinges)if(It.Value->Installed.Post==A.Board&&!B.Severed.Contains(It.Key))
        {
            auto* Child=It.Value.Get();
            if(!Child->Bearing.IsValid()||!Child->Leaf.IsValid()||!Child->Leaf->Plank.IsValid()||
                !NearReference(Child->Installed.Board))
            {Why=TEXT("先在机架临夹随动件，再改变承载方式");return false;}
            Rebind.Add(Child);
        }
    }
    auto& Item=B.Parts.FindChecked(A.Board);
    UBoxComponent* Old=Item.Body.Get();
    UBoxComponent* Fixed=B.Parts.FindChecked(A.Post).Body.Get();
    const auto G=Geometry(A);
    const auto Reference=Fixed->GetComponentTransform();
    FQuat SpawnRot=Reference.GetRotation()*G.Bind;
    FVector SpawnPoint=Reference.TransformPosition(G.Center-G.Base);
    if(Active()&&Installed.Post==A.Post&&Installed.Board==A.Board&&
       A.Axis==Installed.Axis&&A.Face==Installed.Face&&A.Port==Installed.Port&&A.Along==Installed.Along&&
       A.Across==Installed.Across&&A.Lean==Installed.Lean&&A.BearingYaw==Installed.BearingYaw)
    {
        SpawnRot=Old->GetComponentQuat();SpawnPoint=Old->GetComponentLocation();
    }
    if(auto* OldPivot=B.OnBoard(A.Board))
    {
        const bool Shared=B.Incident(A.Board).Num()>1||OldPivot!=this;
        if(!A.Continuous&&!OldPivot->Installed.Continuous&&!A.Assembly&&!OldPivot->Installed.Assembly&&A.Mounts==Installed.Mounts)
        {
            auto* SharedActor=Cast<APlayerTimber>(Old->GetOwner());
            if(!SharedActor||SharedActor->Plank.Get()!=Old){Why=TEXT("主刚体不符");return false;}
            if(Active()&&!A.SameLine(Installed)&&!NearReference(A.Board))
            {Why=TEXT("改沿前请先将板关回");return false;}
            auto* Created=MakeJoint(SharedActor,Old,Fixed,G);
            if(!Created){Why=TEXT("新增连接未就绪，原轴保留");return false;}
            if(Bearing.IsValid())Bearing->DestroyComponent();
            RegisterLink(A,SharedActor,G,Created);return true;
        }
        if(Shared&&!A.Continuous&&(A.Assembly||OldPivot->Installed.Assembly||B.OnBoard(A.Board,A.LinkId))){Why=TEXT("换装实体轴套前请先卸下关联的外轴或冗余支承");return false;}
    }
    FWoodBearingKit Next;
    if(A.Assembly&&(!Next.Layout(A,B.Parts.FindChecked(A.Post).Box,Item.Box)||
        !Next.Clear(W,Leaf.Get(),Fixed,Old)))
    {Why=TEXT("轴套或支架处有障碍，请让开或换个方向");return false;}
    auto* Actor=W->SpawnActor<APlayerTimber>();
    if(!Actor){Why=TEXT("创建失败，原木件不变");return false;}
    auto Abort=[&](){
        if(IsValid(Actor))Actor->Destroy();
        Why=TEXT("未能装好转轴，原木件保持不变");return false;
    };
    UBoxComponent* Body=nullptr;
    const FVector ActualSize=A.Continuous?A.Size(Item.Size)*Unit:Item.Box.GetSize();
    TArray<FBearingBar> Blocks;
    double Weight=Item.VolumeMM3*.6;
    if(A.Continuous||A.Mounts.Num())
    {
        FCollisionQueryParams Test(SCENE_QUERY_STAT(DriveLayout),false,&P);
        Test.AddIgnoredActor(Old->GetOwner());
        for(auto& C:A.Mounts)Test.AddIgnoredActor(B.Parts.FindChecked(C.Id).Body->GetOwner());
        auto FreeAt=[&](const FBox& At,const FQuat& Q,bool Round=false)
        {
            const auto Live=SpawnPoint+SpawnRot.RotateVector(At.GetCenter()-G.Center);
            return !B.TouchesPlayer(P,FBox::BuildAABB(Live,At.GetExtent()))&&!W->OverlapBlockingTestByChannel(Live,SpawnRot*Q,ECC_Pawn,
                Round?FCollisionShape::MakeSphere(At.GetExtent().X-.035*Unit):FCollisionShape::MakeBox(At.GetExtent()-FVector(.035*Unit)),Test);
        };
        if(!FreeAt(FBox::BuildAABB(G.Center,ActualSize*.5),FQuat::Identity))
        {Abort();Why=TEXT("轴或接点实际位置被占用，请换面或移动轴心");return false;}
        for(const auto& C:A.Mounts)
        {
            const auto& Wood=B.Parts.FindChecked(C.Id);
            auto Q=A.Frame()*C.Rotation();
            const FVector Formed=C.SizeOf(FVector(Wood.Size));
            auto At=FBox::BuildAABB(G.Center+A.Frame().RotateVector(C.At(G.Length/Unit,Formed.Z))*Unit,Formed*(.5*Unit));
            if(!FreeAt(At,Q,C.Form!=0))
            {Abort();Why=FString::Printf(TEXT("夹件 #%d 会撞到现场物体，先移开障碍或改夹点"),C.Id);return false;}
            Blocks.Add(FBearingBar{At,0,Q,C.Form!=0});Weight+=Wood.VolumeMM3*.6;
        }
    }
    if(Blocks.Num()||(A.Continuous&&!A.PinJoint()))
    {
        auto* Compound=NewObject<UBearingTimberBox>(Actor);
        auto Physical=Blocks;
        if(A.Assembly)Physical.Append(Next.Moving);
        Compound->ConfigureCompound(FBox::BuildAABB(G.Center,ActualSize*.5),Physical);
        // A small journal relief belongs to the bearing face alone. Keep
        // the rest of each body collidable, including both sets of clamps.
        if(A.Continuous&&!A.PinJoint())Compound->Relieve(A.Axis,A.Face,.12*Unit);
        Body=Compound;
    }
    else if(A.Assembly)
    {
        auto* Sleeves=NewObject<UBearingTimberBox>(Actor);
        Sleeves->ConfigureCompound(Item.Box,Next.Moving);
        Body=Sleeves;
    }
    else Body=NewObject<UBoxComponent>(Actor);
    Body->SetMobility(EComponentMobility::Movable);
    Body->SetCollisionProfileName(TEXT("PhysicsActor"));
    Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Body->SetCollisionObjectType(ECC_PhysicsBody);
    Body->SetCollisionResponseToAllChannels(ECR_Block);
    Body->CanCharacterStepUpOn=A.Axis!=2&&A.Edge<0?ECB_Yes:ECB_No;
    Body->SetNotifyRigidBodyCollision(true);
    Body->SetUseCCD(true);
    Body->SetAngularDamping(A.Continuous?.03f:2.2f);
    Body->SetLinearDamping(.75f);
    auto* Surface=NewObject<UPhysicalMaterial>(Body);
    if(A.Continuous)
    {
        // A motor close to the commutator slot can start with very little
        // angular momentum. Leave time for the applied torque to build it.
        Surface->SleepAngularVelocityThreshold=.001f;
        Surface->SleepLinearVelocityThreshold=.01f;
        Surface->SleepCounterThreshold=90;
        Body->BodyInstance.SleepFamily=ESleepFamily::Custom;
        Body->BodyInstance.CustomSleepThresholdMultiplier=.001f;
    }
    Surface->Friction=A.Assembly?.0025f:.035f;
    Surface->StaticFriction=A.Assembly?.003f:.05f;Surface->Restitution=0.f;
    Surface->bOverrideFrictionCombineMode=Surface->bOverrideRestitutionCombineMode=true;
    Surface->FrictionCombineMode=Surface->RestitutionCombineMode=EFrictionCombineMode::Min;
    Body->SetPhysMaterialOverride(Surface);
    Body->BodyInstance.SetMassOverride(float(Weight),true);
    Body->BodyInstance.SetPositionSolverIterationCount(24);
    Body->BodyInstance.SetVelocitySolverIterationCount(8);
    if(StudyWood::Create(W,Mode->WoodMesh(),Mode->WoodMaterial(),G.Center,ActualSize,A.Board,false,Body)!=Body||
       !Usable(Body)||!Body->GetComponentLocation().Equals(G.Center,.01*Unit)||
       !(Body->GetScaledBoxExtent()*2.).Equals(ActualSize,.01*Unit))return Abort();
    Actor->Plank=Body;
    for(int Index=0;Index<Blocks.Num();++Index)
    {
        const auto& Block=Blocks[Index];
        if(Block.Spherical)
        {
            if(!TimberTurning::Sphere(Body,Block,G.Center,A.Mounts[Index].Id))return Abort();
            continue;
        }
        if(!Mech01::Face(Body,(Block.Bounds.GetCenter()-G.Center)/Unit,Block.Bounds.GetSize()/Unit,0xb07947,A.Mounts[Index].Id,Block.Rotation))return Abort();
    }
    if(A.Assembly&&!Next.Install(Actor,A,G.Center))return Abort();
    if(A.Assembly&&Fixed->IsSimulatingPhysics())
    {
        // Weld only the support hardware to the actual moving parent.
        // The collars remain part of the separate moving panel. No hinge
        // or kinematic drive is created between these two bodies.
        int Count=0;
        for(auto* Stand:{Actor->Rack.Get(),Actor->Spindle.Get()})
        {
            if(!Stand)return Abort();
            TInlineComponentArray<UPrimitiveComponent*> Shapes(Stand);
            for(auto* Shape:Shapes)if(Shape->IsPhysicsCollisionEnabled())
            {
                const FVector Local=Shape->GetComponentLocation()-G.Base;
                Shape->SetWorldLocationAndRotation(Fixed->GetComponentTransform().TransformPosition(Local),
                    Fixed->GetComponentQuat(),false,nullptr,ETeleportType::TeleportPhysics);
                Shape->WeldTo(Fixed);
                if(!Shape->IsWelded()||Shape->GetBodyInstance()!=Fixed->GetBodyInstance()||Shape->GetAttachParent()!=Fixed)
                {Why=TEXT("未能将轴座装到承载板，保持原状");return Abort();}
                ++Count;
            }
        }
        UE_LOG(LogTemp,Display,TEXT("AxisHardware frame=%llu link=%d post=%d board=%d parentBody=%u body=%u welded=%d"),
            GFrameCounter,A.LinkId,A.Post,A.Board,Fixed->GetUniqueID(),Body->GetUniqueID(),Count);
    }
    if(!A.Continuous)FWoodBearingKit::Grip(Body,G.Hand-G.Center,G.Direction,G.Depth,G.Span,G.Length);
    Body->SetWorldLocationAndRotation(SpawnPoint,SpawnRot,false,nullptr,ETeleportType::TeleportPhysics);
    Body->SetSimulatePhysics(true);
    if(!Body->IsSimulatingPhysics())return Abort();
    const double Cap=A.Continuous?18.:A.Axis==2?5.5:FMath::Clamp(2.35*FMath::Sqrt(3.*FMath::Abs(W->GetGravityZ())/G.Span),9.,48.);
    Body->SetPhysicsMaxAngularVelocityInRadians(float(Cap));
    UPhysicsConstraintComponent* Made=nullptr;
    if(!A.Assembly)
    {
        Made=MakeJoint(Actor,Body,Fixed,G);
        if(!Made)return Abort();
    }
    TArray<UPhysicsConstraintComponent*> NewJoints;
    auto CancelNew=[&](){for(auto* Joint:NewJoints)Joint->DestroyComponent();return Abort();};
    for(auto* Child:Rebind)
    {
        auto* Connection=Child->MakeJoint(Child->Leaf.Get(),Child->Leaf->Plank.Get(),Body,Child->Actual);
        if(!Connection)return CancelNew();
        NewJoints.Add(Connection);
    }
    auto* Original=Old->GetOwner();
    B.WakeNear(Old->Bounds.GetBox(),A.Board);
    if(!Original->Destroy())return CancelNew();
    for(int I=0;I<NewJoints.Num();++I)
    {
        auto* Child=Rebind[I];
        if(Child->Bearing.IsValid())Child->Bearing->DestroyComponent();
        Child->Bearing=NewJoints[I];Child->Leaf->Hinge=NewJoints[I];
    }
    for(const auto& C:Installed.Mounts)if(!A.Clamped(C.Id))
    {
        auto* Part=B.Parts.FindChecked(C.Id).Body.Get();
        Part->GetOwner()->SetActorHiddenInGame(false);
        Part->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    }
    for(const auto& C:A.Mounts)
    {
        auto* Part=B.Parts.FindChecked(C.Id).Body.Get();
        if(!Installed.Clamped(C.Id))B.WakeNear(Part->Bounds.GetBox(),C.Id);
        Part->GetOwner()->SetActorHiddenInGame(true);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
    B.Ids.Remove(TWeakObjectPtr<UPrimitiveComponent>(Old));
    Item.Body=Body;
    B.Ids.Add(TWeakObjectPtr<UPrimitiveComponent>(Body),A.Board);
    B.CheckedId=B.TargetId=0;B.LiftSequence=-1;
    Kit=MoveTemp(Next);
    B.Unbolted.Remove(A.Board);
    const bool ClampAgain=B.Vises.Contains(A.Board);
    RegisterLink(A,Actor,G,Made);
    if(ClampAgain)B.SetVise(P,A.Board,true);
    if(B.InRig(A.Board)||B.CrossPins.ContainsByPredicate([&](const auto& E){return E.In(A.Board);}))B.RefreshBonds(P);
    if(A.Continuous)
    {
        BalanceAxis();
        for(auto& C:A.Mounts)
            UE_LOG(LogTemp,Display,TEXT("DriveClamp frame=%llu link=%d shaft=%d wood=%d body=%u x=%d y=%d z=%d twist=%d"),
                GFrameCounter,A.LinkId,A.Board,C.Id,Body->GetUniqueID(),C.X,C.Y,C.Z,C.Degrees);
    }
    return true;
}

bool FWoodPivot::AttachSet(const FWoodAxis& Spec,FString& Why)
{
    if(!Active()||B.bDirty||B.bReadOnly||Spec==Installed||Spec.LinkId!=Installed.LinkId)
    {Why=TEXT("没有可以提交的变更");return false;}
    B.PivotTool=B.Hinges.FindChecked(Installed.LinkId);
    if(!Build(Spec,Why))return false;
    B.Commit(P,TEXT("调整轴上夹装"),2);
    UE_LOG(LogTemp,Display,TEXT("DriveEdit frame=%llu id=%d count=%d shaft=%d stock=%lld dirty=%d"),
        GFrameCounter,Installed.LinkId,Installed.Mounts.Num(),Installed.Board,B.BalanceMM3,int(B.bDirty));
    return true;
}

bool FWoodPivot::Fix(FString& Why)
{
    using namespace PlankPivot;
    if(!Active())return false;
    if(B.Vises.Contains(Installed.Board)){Why=TEXT("请先 T 松开待卸件的临时夹具");return false;}
    if(Installed.Mounts.Num()){Why=TEXT("先在轴与绕线中逐件卸回夹件");return false;}
    if(Installed.Continuous&&P.UI->Power.Equipped(Installed.LinkId))
    {Why=TEXT("请先在轴与绕线中拆回铜件");return false;}
    if(auto* Remaining=B.OnBoard(Installed.Board,Installed.LinkId))
    {
        if(!Leaf.IsValid()||!Bearing.IsValid()||!Remaining->Bearing.IsValid()||
           !Remaining->Bearing->ConstraintInstance.IsValidConstraintInstance())
        {Why=TEXT("另一处支承未就绪，保留当前连接");return false;}
        Snapshot(TEXT("release"));
        Bearing->DestroyComponent();Bearing.Reset();
        B.Hinges.Remove(Installed.LinkId);
        Leaf->Mechanism=B.Hinges.FindChecked(Remaining->Installed.LinkId);
        Leaf->Hinge=Remaining->Bearing;
        Leaf->Plank->WakeRigidBody();
        B.ClearAxisPick();Installed=FWoodAxis();Leaf.Reset();Values=FWoodAxisReading();ResetDraft();
        Remaining->ReadState();Remaining->Snapshot(TEXT("survive"));B.Audit();return true;
    }
    if(B.Incident(Installed.Board).Num()>1)
    {Why=TEXT("这是最后一处根支撑 · 请先卸外轴或补同轴支承");Snapshot(TEXT("root-refused"));return false;}
    if(!Ready(Installed,Why))return false;
    Snapshot(TEXT("release"));
    auto& Item=B.Parts.FindChecked(Installed.Board);
    auto* Original=Item.Body.Get();
    auto* Mode=P.GetWorld()->GetAuthGameMode<AStudyGameMode>();
    if(!Mode||!Usable(Original))return false;
    auto* Fixed=StudyWood::Create(P.GetWorld(),Mode->WoodMesh(),Mode->WoodMaterial(),
        Item.Box.GetCenter(),Item.Box.GetSize(),Installed.Board);
    const FBox OldBounds=Original->Bounds.GetBox();
    if(!Usable(Fixed)||!Fixed->GetComponentLocation().Equals(Item.Box.GetCenter(),.01*Unit)||
       !Original->GetOwner()->Destroy())
    {
        if(IsValid(Fixed))Fixed->GetOwner()->Destroy();
        Why=TEXT("原位复固失败，保留当前连接");return false;
    }
    B.WakeNear(OldBounds,Installed.Board);
    B.Ids.Remove(TWeakObjectPtr<UPrimitiveComponent>(Original));
    B.Ids.Add(TWeakObjectPtr<UPrimitiveComponent>(Fixed),Installed.Board);
    Item.Body=Fixed;
    B.Severed.Remove(Installed.LinkId);B.Hinges.Remove(Installed.LinkId);B.ClearAxisPick();Bearing.Reset();Installed=FWoodAxis();Leaf.Reset();Values=FWoodAxisReading();Kit=FWoodBearingKit();
    B.CheckedId=B.TargetId=0;B.LiftSequence=-1;ResetDraft();
    B.Audit();return true;
}

bool FWoodPivot::CanReach(const FVector& Grip)const
{
    const FVector Eye=P.GetPawnViewLocation(),ToHand=Grip-Eye;
    if(ToHand.Size()>Values.Reach*PlankPivot::Unit||P.GetControlRotation().Vector().Dot(ToHand.GetSafeNormal())<.16)return false;
    FHitResult H;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PivotGrip),false,&P);
    return P.GetWorld()->LineTraceSingleByChannel(H,Eye,Grip,ECC_Visibility,Query)&&
           !H.bStartPenetrating&&H.GetActor()==Leaf.Get();
}

void FWoodPivot::Push(int Sign,bool Light)
{
    if(!Leaf.IsValid()||!Leaf->Plank.IsValid())return;
    ReadState();
    auto* Body=Leaf->Plank.Get();
    const double Now=P.GetWorld()->GetTimeSeconds();
    if(PlankPivot::Standing(P,Body))
    {Say(TEXT("请先走下翻板再施力"),true);Log(TEXT("StandingRefused"),TEXT("Underfoot"));return;}
    if(!Values.InReach)
    {
        Say(Values.Distance>Values.Reach?TEXT("离把手太远，走近或长大再试"):TEXT("把手被挡住了，请对准门板或换到旁边"),true);
        Log(TEXT("ReachRefused"),TEXT("OutOfReach"));return;
    }
    if(Now-LastKick<.26||!Body->IsSimulatingPhysics())return;
    if(Values.Runout>Actual.Span/PlankPivot::Unit)
    {Say(TEXT("门板已移出轴座，请对准门柱拆轴或重装"),true);return;}
    const FVector Force=Body->GetComponentQuat().RotateVector(Actual.Direction);
    double Delta=Light?.45:Installed.Assembly?(Sign>0?1.65:1.26):(Sign>0?2.1:1.92);
    if(!Installed.Continuous&&Installed.Axis!=2&&!Light)
    {
        // Gravitational work scales with height. Lift against gravity with
        // one impulse at the wood's current grip, never an angular target.
        const bool Lifting=Sign==Installed.Edge;
        Delta=Lifting?1.5+.62*FMath::Sqrt(3.*FMath::Abs(P.GetWorld()->GetGravityZ())/Actual.Span):1.05;
    }
    const double Tap=Installed.Continuous?Inertia*4.096e13*(Light?.8:1.25)/(.47*Actual.Span):
        Body->GetMass()*Actual.Span*Delta;
    const FVector Impulse=Force*(Sign*Tap);
    Body->WakeRigidBody();
    Body->AddImpulseAtLocation(Impulse,Values.Hand*PlankPivot::Unit);
    LastKick=Now;Peak=Values.Angle;
    Values.Blocked=false;Toast.Reset();
    UE_LOG(LogTemp,Display,TEXT("PivotImpulse frame=%llu mass=%.4f j=%s grip=%s light=%d"),
        GFrameCounter,Body->GetMass(),*PlankPivot::Vec(Impulse),*PlankPivot::Vec(Values.Hand),int(Light));
    Snapshot(Sign>0?TEXT("push"):TEXT("pull"));
    Log(Light?TEXT("Tap"):Sign>0?TEXT("Push"):TEXT("Pull"));
}

void APlayerTimber::NotifyHit(UPrimitiveComponent* Self,AActor* Other,UPrimitiveComponent* Peer,
    bool Moved,FVector Location,FVector Normal,FVector Impulse,const FHitResult& Result)
{
    Super::NotifyHit(Self,Other,Peer,Moved,Location,Normal,Impulse,Result);
    if(Self&&Peer&&FParse::Param(FCommandLine::Get(),TEXT("WorldTrace"))&&Impulse.SizeSquared()>1.)
        UE_LOG(LogTemp,Display,TEXT("BearingTouch frame=%llu body=%u peer=%u timber=%d copper=%d at=%s n=%s j=%s depth=%.7f"),
            GFrameCounter,Self->GetUniqueID(),Peer->GetUniqueID(),Peer->GetOwner()&&Peer->GetOwner()->IsA<APlayerTimber>()?1:0,
            int(Peer->ComponentHasTag(TEXT("CopperTrial"))),*PlankPivot::Vec(Location/6.4),*PlankPivot::Vec(Normal),
            *PlankPivot::Vec(Impulse),Result.PenetrationDepth/6.4);
    if(auto Target=Mechanism.Pin())Target->Hit(this,Peer,Location,Normal,Impulse);
}

void FWoodPivot::Hit(APlayerTimber* Sender,UPrimitiveComponent* Peer,const FVector& Location,const FVector& Normal,const FVector& Impulse)
{
    if(Sender!=Leaf.Get()||!Peer||!Active())return;
    const double Magnitude=Impulse.Size();
    if(P.UI && Sender->Plank.IsValid() && Peer->ComponentHasTag(TEXT("CopperTrial")))
        P.UI->Power.RecordImpact(Installed.Board,Sender->Plank.Get(),Peer,Location,Normal,Impulse);
    if(Trace && Peer->ComponentHasTag(TEXT("CopperTrial")) && Magnitude>1.)
        UE_LOG(LogTemp,Display,TEXT("TimberCircuitContact frame=%llu wood=%d at=%s impulse=%.6f"),
            GFrameCounter,Installed.Board,*PlankPivot::Vec(Location/PlankPivot::Unit),Magnitude);
    if(Peer->ComponentHasTag(TEXT("BearingAxle")))
    {
        if(!Values.AxleHits)UE_LOG(LogTemp,Display,TEXT("PivotContact frame=%llu peer=Axle id=0 board=%d at=%s impulse=%.6f"),
            GFrameCounter,Installed.Board,*PlankPivot::Vec(Location/PlankPivot::Unit),Magnitude);
        ++Values.AxleHits;Values.PinContactMM=Location/PlankPivot::Unit;return;
    }
    const bool Pad=Peer->ComponentHasTag(TEXT("BearingStop"));
    if(Pad||Peer->ComponentHasTag(TEXT("BearingSeat")))
    {
        auto& Point=Pad?LastPad:LastSeat;
        auto& Counter=Pad?PadHits:SeatHits;
        if(!Counter||FVector::DistSquared(Point,Location/PlankPivot::Unit)>FMath::Square(20.))
            UE_LOG(LogTemp,Display,TEXT("PivotContact frame=%llu peer=%s id=0 board=%d at=%s impulse=%.6f"),
                GFrameCounter,Pad?TEXT("Pad"):TEXT("Seat"),Installed.Board,*PlankPivot::Vec(Location/PlankPivot::Unit),Magnitude);
        ++Counter;Point=Location/PlankPivot::Unit;return;
    }
    const bool Pawn=Peer==P.GetCapsuleComponent();
    const int Key=B.Ids.FindRef(TWeakObjectPtr<UPrimitiveComponent>(Peer));
    if(!Pawn&&(!Key||Installed.Contains(Key)))return;
    // A vertical leaf can slide on a wooden sill. A contact directly below
    // the closed bottom face is support, not a lateral obstacle.
    if(Key && Installed.Axis==2)
    {
        const auto* SupportPart=B.Parts.Find(Key);
        const auto* MountedPart=B.Parts.Find(Installed.Board);
        if(SupportPart && MountedPart && SupportPart->Box.Max.Z<=MountedPart->Box.Min.Z+.01*PlankPivot::Unit &&
           Location.Z<=MountedPart->Box.Min.Z+.05*PlankPivot::Unit)return;
    }
    const double Now=P.GetWorld()->GetTimeSeconds();
    if(Trace&&Key&&Installed.Continuous&&ContactFrame!=GFrameCounter)
    {
        ContactFrame=GFrameCounter;
        UE_LOG(LogTemp,Display,TEXT("DriveContact frame=%llu link=%d board=%d peer=%d body=%u other=%u point=%s n=%s j=%s"),
            GFrameCounter,Installed.LinkId,Installed.Board,Key,Leaf->Plank->GetUniqueID(),Peer->GetUniqueID(),
            *PlankPivot::Vec(Location/PlankPivot::Unit),*PlankPivot::Vec(Normal),*PlankPivot::Vec(Impulse));
    }
    if(Now-LastHit>.22||Values.HitId!=Key)
        UE_LOG(LogTemp,Display,TEXT("PivotContact frame=%llu peer=%s id=%d board=%d at=%s impulse=%.6f"),
            GFrameCounter,Pawn?TEXT("Pawn"):TEXT("Wood"),Key,Installed.Board,*PlankPivot::Vec(Location/PlankPivot::Unit),Magnitude);
    if(Pawn)++Values.PawnHits;else ++Values.TimberHits;
    Values.HitId=Key;Values.Point=Location/PlankPivot::Unit;
    Values.Blocked=true;LastHit=Now;
}

void FWoodPivot::ReadState()
{
    using namespace PlankPivot;
    if(!Leaf.IsValid()||!Leaf->Plank.IsValid()||!Active())return;
    auto* Body=Leaf->Plank.Get();
    const FTransform T=Body->GetComponentTransform();
    const auto* Base=B.Parts.Find(Installed.Post);
    auto* Parent=Base?Base->Body.Get():nullptr;
    if(!Parent||Body!=B.Parts.FindChecked(Installed.Board).Body.Get())return;
    const FTransform PT=Parent->GetComponentTransform();
    const FVector ParentAt=PT.TransformPosition(Actual.Pin-Actual.Base);
    const FVector ParentLine=PT.TransformVectorNoScale(Actual.Bind.RotateVector(Actual.Line));
    const FVector Ref=PT.TransformVectorNoScale(Actual.Bind.RotateVector(Actual.Free));
    const FVector Front=PT.TransformVectorNoScale(Actual.Bind.RotateVector(Actual.Direction));
    const FVector V=T.TransformVectorNoScale(Actual.Free);
    const FVector At=T.TransformPosition(Actual.Pin-Actual.Center);
    const FVector Grip=T.TransformPosition(Actual.Hand-Actual.Center);
    const FVector BaseRate=Parent->IsSimulatingPhysics()?Parent->GetPhysicsAngularVelocityInDegrees():FVector::ZeroVector;
    auto& S=Values;
    S.Link=Installed;S.Center=T.GetLocation()/Unit;S.Pivot=ParentAt/Unit;
    S.Rotor=T.GetRotation();S.Normal=ParentLine;S.Hand=Grip/Unit;
    S.Angle=FMath::RadiansToDegrees(FMath::Atan2(V.Dot(Front),V.Dot(Ref)));
    S.Speed=(Body->GetPhysicsAngularVelocityInDegrees()-BaseRate).Dot(ParentLine);
    S.Runout=FVector::Dist(At,ParentAt)/Unit;
    S.Tilt=FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(T.TransformVectorNoScale(Actual.Line).Dot(ParentLine),-1.,1.)));
    S.Joint=Bearing.IsValid()&&Bearing->ConstraintInstance.IsValidConstraintInstance()&&!Bearing->IsBroken();
    if(Installed.Assembly)
    {
        auto ToRoom=[&](FVector At){return At.IsZero()?FVector::ZeroVector:T.TransformPosition(At-Actual.Center)/Unit;};
        S.PinMM=Installed.Pin?PT.TransformPosition(Kit.Pin-Actual.Base)/Unit:FVector::ZeroVector;
        S.LowerMM=ToRoom(Kit.Low);S.UpperMM=ToRoom(Kit.High);
        const FTransform Relative(PT.GetRotation().Inverse()*T.GetRotation(),Actual.Base+PT.InverseTransformPosition(T.GetLocation()));
        S.Engaged=Leaf->Spindle.IsValid()?Kit.Engaged(Installed,Relative,Actual.Center):0;
    }
    S.BracketHits=SeatHits;S.StopHits=PadHits;
    S.SeatContactMM=LastSeat;S.StopContactMM=LastPad;
    S.Connected=Installed.Assembly?S.Engaged==3:S.Joint;
    S.Open=S.Connected&&S.Angle>65.;
    S.Reach=2150.*P.GetBodyScale();
    S.Distance=FVector::Dist(P.GetPawnViewLocation(),Grip)/Unit;
    S.InReach=CanReach(Grip);
    const double Since=P.GetWorld()->GetTimeSeconds()-LastHit;
    S.Contact=Since<.18;
    if(S.Blocked&&(S.HitId?!B.Parts.Contains(S.HitId):Since>.65))S.Blocked=false;
    Peak=FMath::Max(Peak,S.Angle);MaxDrift=FMath::Max(MaxDrift,S.Runout);
}

void FWoodPivot::SelectKind()
{
    if(!Draft.Active())return;
    Draft.StationUM=0;
    if(Draft.Assembly)
    {
        Draft.Assembly=0;
        Draft.Lower=Draft.Upper=Draft.Pin=0;
        Swap(Draft.Span,Draft.Axis);
        Draft.Edge=-1;
    }
    else if(Draft.Axis!=2)
    {
        Swap(Draft.Span,Draft.Axis);SelectEdge();
    }
    else Draft.Assembly=1;
    Cursor=Draft.Edge;
    Toast.Reset();
    Log(TEXT("Method"));
}

void FWoodPivot::FitPart(int Which)
{
    if(!Draft.Active()||!Draft.Assembly){Say(TEXT("请先预览门板，切换到零件装配"),true);return;}
    int& Slot=Which==0?Draft.Lower:Which==1?Draft.Upper:Draft.Pin;
    Slot=Slot==Cursor?0:Cursor;
    const int L=Draft.Lower,H=Draft.Upper,S=Draft.Pin;
    Draft.Edge=L&&L==H?L:S&&(S==L||S==H)?S:L?L:H?H:S?S:Cursor;
    Toast.Reset();Log(TEXT("Fitting"));
}

void FWoodPivot::Withdraw()
{
    if(!Active()||!Leaf.IsValid()||!Installed.Assembly)return;
    if(!Installed.Pin||!Leaf->Spindle.IsValid()){Say(TEXT("已拔销，按装轴键重新装夹"));return;}
    if(B.bDirty||B.bReadOnly||B.IsLoose()){Say(TEXT("请先完成保存"),true);return;}
    const FVector Eye=P.GetPawnViewLocation();
    if(B.Articulated(Installed.Post)||B.Incident(Installed.Board).Num()>1)
    {Say(TEXT("活动转接仍需这根销 · 先拆最外侧连接"),true);return;}
    const FVector Delta=Kit.Pin-Eye;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(WithdrawPin),false,&P);
    FHitResult Hit;
    const bool Visible=P.GetWorld()->LineTraceSingleByChannel(Hit,Eye,Kit.Pin,ECC_Visibility,Query)&&
        (Hit.GetActor()==Leaf->Spindle.Get()||Hit.GetActor()==Leaf.Get()||Hit.GetActor()==Leaf->Rack.Get());
    if(!Visible||Delta.Size()>2150.*P.GetBodyScale()*PlankPivot::Unit||
        Delta.GetSafeNormal().Dot(P.GetControlRotation().Vector())<.16)
    {Say(TEXT("走近金色轴销，换到能看到轴销的一侧"),true);return;}
    if(!Leaf->Spindle->Destroy()){Say(TEXT("未能拔出，原装配保留"),true);return;}
    Leaf->Spindle.Reset();Installed.Pin=0;
    Leaf->Plank->WakeRigidBody();ReadState();
    B.Commit(P,TEXT("拔出轴销"),2);
    Say(TEXT("轴销已取下，门板可自由偏移"));
    Log(TEXT("Withdraw"));
}

bool FWoodPivot::Act(const FString& Id)
{
    using namespace Room;
    auto& U=*P.UI;
    if(U.Display.Busy()||!U.InWorld||U.Transition)return false;
    if(Id==TEXT("Cancel")&&Cancel())return true;
    if(Id==TEXT("PivotPick")){Pick();return true;}
    if(Id==TEXT("PivotKind"))
    {
        if(Draft.Continuous){OffsetAxis=1-OffsetAxis;return true;}
        if(Draft.Active())SelectKind();
        else if(Active()&&Installed.Assembly)Withdraw();
        else Say(TEXT("先按 ")+U.Hint(TEXT("PivotPick"))+TEXT(" 选择门柱和门板"));
        return true;
    }
    if(Id==TEXT("PivotUpper")||Id==TEXT("PivotLower")){if(Draft.Continuous)
        {
            auto& D=OffsetAxis?Draft.Across:Draft.Along;
            D=FMath::Clamp(D+(Id==TEXT("PivotUpper")?1:-1),-1000,1000);return true;
        }
        else if(Draft.Active()&&!Draft.Assembly)MoveStation(Id==TEXT("PivotUpper")?1:-1);else FitPart(Id==TEXT("PivotUpper")?1:0);return true;}
    const bool PushKey=Id==TEXT("PivotPush"),PullKey=Id==TEXT("PivotPull");
    if(PushKey||PullKey||Id==TEXT("PivotTap"))
    {
        if(Draft.Active())
        {
            if(Id==TEXT("PivotTap")&&!Draft.Assembly&&(Draft.Axis==2||Draft.Continuous)&&!Active())
            {
                OffsetAxis=0;Draft.Along=Draft.Across=0;Draft.Axis=2;
                Draft.Continuous=!Draft.Continuous;
                if(Draft.Continuous){Draft.Span=0;Draft.Edge=-1;Draft.Face=1;Draft.StationUM=0;}
                else SelectEdge();
                Toast.Reset();Log(TEXT("ShaftPreview"));return true;
            }
            if(Draft.Continuous)
            {
                if(PushKey){Draft.Axis=(Draft.Axis+1)%3;Draft.Span=(Draft.Axis+1)%3;}
                if(PullKey)Draft.Face=-Draft.Face;
                Log(TEXT("DrivePreview"));return true;
            }
            if(Draft.Assembly&&Id==TEXT("PivotTap")){FitPart(2);return true;}
            if(PushKey)
            {
                Cursor*=-1;
                if(!Draft.Assembly||(!Draft.Lower&&!Draft.Upper&&!Draft.Pin))Draft.Edge=Cursor;
            }
            if(PullKey)Draft.Face*=-1;
            Toast.Reset();Log(TEXT("Preview"));return true;
        }
        if(Active()&&!Draft.Post)Push(PullKey?-1:1,Id==TEXT("PivotTap"));
        else Say(Draft.Post?TEXT("先选活动板"):TEXT("对准门柱，按 ")+U.Hint(TEXT("PivotPick"))+TEXT(" 开始装轴"));
        return true;
    }
    if(Id==TEXT("PivotRemove"))
    {
        if(Draft.Post)
        {
            if(Draft.Board&&!Active()){Draft.Board=0;Toast.Reset();Log(TEXT("Reselect"));}
            else Cancel();
            return true;
        }
        if(!Active()){Say(TEXT("当前没有活动连接"));return true;}
        if(B.bDirty||B.bReadOnly){Say(TEXT("请先完成保存"),true);return true;}
        B.Update(P,0);ReadState();
        if(!Member(B.AimId())&&!Values.InReach){Say(TEXT("走近并对准门板或固定件再拆轴"),true);return true;}
        FString Why;Log(TEXT("BeforeRemove"));
        if(!Fix(Why)){Say(Why,true);Log(TEXT("RemoveRefused"),TEXT("Occupied"));return true;}
        U.BareHands();B.Commit(P,TEXT("拆除转轴"),2);
        if(!B.bDirty)Say(TEXT("已拆选中轴 · 其余连接保留"));
        Log(TEXT("Remove"));
        return true;
    }
    if(Draft.Post)
    {
        if(Id==TEXT("Inspect")){Pick();return true;}
        if(Id.StartsWith(TEXT("Slot"))||Id==TEXT("Select")||Id==TEXT("Edit")||Id==TEXT("Reset")||
           Id==TEXT("Sample")||Id==TEXT("Next")||Id==TEXT("Prev")||Id==TEXT("Fit")||
           Id==TEXT("Measure")||Id==TEXT("Undo")||Id==TEXT("Redo")||Id==TEXT("Bag")||
           Id==TEXT("ImportGlb")||Id==TEXT("EditGlb")||Id==TEXT("Design"))ResetDraft();
    }
    if(Id==TEXT("Undo")||Id==TEXT("Redo")){Toast.Reset();return false;}
    if(!Active())return false;
    if(Id==TEXT("Reset")&&Leaf.IsValid()&&Leaf->Plank.IsValid())
    {
        const FVector Home=AStudyGameMode::SpawnPoint-FVector::UpVector*27.5*PlankPivot::Unit;
        if(Leaf->Plank->OverlapComponent(Home,FQuat::Identity,FCollisionShape::MakeCapsule(
            float(340.*PlankPivot::Unit),float(892.5*PlankPivot::Unit))))
        {Say(TEXT("活动板挡住出生点，请转开或先拆轴"),true);return true;}
    }
    if(Id==TEXT("Recycle")||Id==TEXT("RecycleYes")||Id==TEXT("Move")||Id==TEXT("Group")||Id==TEXT("Split")||Id==TEXT("Member"))
    {
        if(Member(U.InspectId)||(Id==TEXT("Member")&&Member(B.AimId()))||B.Selection.Contains(Installed.Board)||B.Selection.Contains(Installed.Post))
        {Say(TEXT("连接中的木件要先拆轴，再回收或编辑"),true);return true;}
    }
    return false;
}

void FWoodPivot::Tick()
{
    if(B.bSelecting&&B.Selection.Num()==1)FirstPick=*B.Selection.CreateConstIterator();
    if(!B.bSelecting||B.Selection.IsEmpty())FirstPick=0;
    if(Draft.Post&&(B.IsLoose()||B.bNumber||P.UI->Equipped()||DraftSeq!=uint64(B.Sequence)))Cancel();
    if(Active())ReadState();
    if(Trace&&GFrameCounter%6==0&&(Active()||Draft.Post)){Log(TEXT("Sample"));Snapshot(TEXT("sample"));}
}

void FWoodPivot::Log(const TCHAR* Name,const TCHAR* Reason)const
{
    using namespace PlankPivot;
    const auto& S=Values;
    const auto& D=Draft.Post?Draft:Installed;
    const auto* C=P.GetCapsuleComponent();
    const auto* Body=Leaf.IsValid()?Leaf->Plank.Get():nullptr;
    const FVector Feet=P.GetActorLocation()-FVector::UpVector*C->GetScaledCapsuleHalfHeight();
    const auto* Item=B.Parts.Find(D.Board);
    const FVector Home=Item?Item->Box.GetCenter():FVector::ZeroVector;
    const FVector Size=Item?Item->Box.GetSize():FVector::ZeroVector;

    const FString Live=FString::Printf(TEXT("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d"),Installed.Post,Installed.Board,
        Installed.Axis,Installed.Span,Installed.Edge,Installed.Face,Installed.Assembly,Installed.Lower,Installed.Upper,Installed.Pin);
    UE_LOG(LogTemp,Display,TEXT("PivotR2 op=%s reason=%s frame=%llu seconds=%.6f draft=%d post=%d board=%d edge=%d face=%d axis=%d span=%d assembly=%d lower=%d upper=%d pin=%d active=%d joint=%d paired=%d sim=%d pawnSim=%d woodSim=%d ccd=%d open=%d contact=%d blocked=%d hitId=%d woodHits=%u pawnHits=%u axleHits=%u angle=%.5f rate=%.5f peak=%.5f drift=%.5f maxDrift=%.5f tilt=%.5f center=%s pivot=%s normal=%s grip=%s hit=%s home=%s size=%s distance=%.5f reach=%.5f can=%d feet=%s height=%.5f radius=%.5f ground=%d aim=%d seen=%.3f count=%d stock=%lld used=%lld removed=%llu seq=%lld dirty=%d readonly=%d next=%d cursor=%d engaged=%d pinAt=%s lowAt=%s highAt=%s pinHit=%s seatHits=%u padHits=%u seatAt=%s padAt=%s installed=%s"),
        Name,Reason,GFrameCounter,double(P.GetWorld()->GetTimeSeconds()),int(Draft.Post!=0),D.Post,D.Board,D.Edge,D.Face,D.Axis,D.Span,
        D.Assembly,D.Lower,D.Upper,D.Pin,int(Active()),int(S.Joint),int(S.Connected),int(Body&&Body->IsSimulatingPhysics()),
        int(C->IsPhysicsCollisionEnabled()),int(Usable(const_cast<UBoxComponent*>(Body))),int(Body&&Body->BodyInstance.bUseCCD),
        int(S.Open),int(S.Contact),int(S.Blocked),S.HitId,S.TimberHits,S.PawnHits,S.AxleHits,
        S.Angle,S.Speed,Peak,S.Runout,MaxDrift,S.Tilt,*Vec(S.Center),*Vec(S.Pivot),*Vec(S.Normal),*Vec(S.Hand),*Vec(S.Point),
        *Vec(Home/Unit),*Vec(Size/Unit),S.Distance,S.Reach,int(S.InReach),*Vec(Feet/Unit),
        P.GetBodyScale()*1730.,C->GetScaledCapsuleRadius()/Unit,int(P.GetCharacterMovement()->IsMovingOnGround()),
        B.AimId(),B.HitDistanceMM,B.Count,B.BalanceMM3,B.Measure(),B.Removed,B.Sequence,int(B.bDirty),int(B.bReadOnly),B.NextId,
        Cursor,S.Engaged,*Vec(S.PinMM),*Vec(S.LowerMM),*Vec(S.UpperMM),*Vec(S.PinContactMM),
        SeatHits,PadHits,*Vec(LastSeat),*Vec(LastPad),*Live);
}

bool FWoodPivot::Paint(FRoomDraw& D,FString& Title,FString& Guide,bool& Warn)
{
    using namespace Room;
    const auto& U=*P.UI;
    if(U.Display.Busy()||U.Transition)return false;
    const uint32 Mode=U.Context();
    const bool Selecting=Mode==Select;
    const bool Plain=Mode==Bare||Mode==Inspect;
    const bool Note=!Toast.IsEmpty()&&FPlatformTime::Seconds()<Until;
    if(!Plain&&!Selecting)return false;
    auto KeyName=[&](const TCHAR* Name)
    {
        const auto K=U.Hint(Name);
        return K==TEXT("Up")?FString(TEXT("↑")):K==TEXT("Down")?FString(TEXT("↓")):
               K==TEXT("BackSpace")?FString(TEXT("退格")):K;
    };
    auto Help=[&](const TCHAR* Name,const TCHAR* Label){return KeyName(Name)+TEXT(" ")+Label+TEXT("    ");};
    auto Point=[&](FVector At,Pt& Out)
    {
        const auto V=D.HUD.Project(At);
        Out=Pt(V.X/D.S,V.Y/D.S);
        return !Out.ContainsNaN()&&V.Z>0.&&Out.X>-D.W&&Out.X<D.W*2.&&Out.Y>-D.H&&Out.Y<D.H*2.;
    };
    auto Segment=[&](FVector From,FVector To,Col C,float Size)
    {
        Pt A,Z;if(Point(From,A)&&Point(To,Z))D.Stroke(A,Z,C,Size);
    };
    auto Ring=[&](FVector At,Col C,double Size)
    {
        Pt Q;if(!Point(At,Q))return;
        D.Frame(Q.X-Size,Q.Y-Size,Size*2.,Size*2.,Size,RGB(0x142a2a,.84),C,1.8);
        D.Round(Q.X-1.8,Q.Y-1.8,3.6,3.6,1.8,C);
    };
    auto Outline=[&](const FBox& Box,Col C)
    {
        for(int E=0;E<3;++E)
            for(int I=0;I<4;++I)
            {
                FVector L=Box.Min;L[(E+1)%3]=I&1?Box.Max[(E+1)%3]:Box.Min[(E+1)%3];
                L[(E+2)%3]=I&2?Box.Max[(E+2)%3]:Box.Min[(E+2)%3];
                FVector R=L;R[E]=Box.Max[E];Segment(L,R,C,1.45f);
            }
    };
    auto LiveOutline=[&](int32 Key,Col C)
    {
        auto* Piece=B.Parts.Find(Key);
        if(!Piece||!Piece->Body.IsValid())return;
        auto T=Piece->Body->GetComponentTransform();
        FVector H=Piece->Box.GetExtent();
        for(int E=0;E<3;++E)for(int I=0;I<4;++I)
        {
            FVector L=-H;L[(E+1)%3]*=I&1?-1.:1.;L[(E+2)%3]*=I&2?-1.:1.;
            FVector R=L;R[E]=H[E];
            Segment(T.TransformPosition(L),T.TransformPosition(R),C,1.2);
        }
    };
    const auto& S=Values;
    const int Target=B.AimId();
    const FString OriginalTitle=Title;
    bool Changes=false;
    const FWoodAxis& Show=Draft.Post?Draft:Installed;
    if(Plain&&!Draft.Post&&Target)
    {
        auto List=B.Incident(Target);
        if(List.Num())
        {
            const int32 At=List.IndexOfByKey(Installed.LinkId);
            if(At>=0&&List.Num()>1)
            {
                LiveOutline(Installed.Post==Target?Installed.Board:Installed.Post,RGB(0xffdf85,.86));
                Segment(S.Pivot*PlankPivot::Unit,S.Hand*PlankPivot::Unit,RGB(0xe8bc68,.8),1.3);
            }
            const float RowTop=D.StatusRow(false,70.f);
            D.Round(20,RowTop,392,70,10,Base);
            D.Left(FString::Printf(TEXT("轴 %d/%d · 号 %d   #%d → #%d   %+.1f mm"),At+1,List.Num(),Installed.LinkId,Installed.Post,Installed.Board,Installed.StationUM*.001),33,RowTop+20,16,Gold,354);
            const FString Tip=B.ArmedLink==Installed.LinkId?U.Hint(TEXT("PivotRemove"))+TEXT(" 再按一次拆此轴 · 移开取消"):
                U.Hint(TEXT("AxisAdd"))+TEXT(" 新增    ")+U.Hint(TEXT("AxisCycle"))+TEXT(" 轮选");
            D.Left(Tip,33,RowTop+47,14,Cream,356);
            for(int32 Key:List)
            {
                auto& Other=*B.Hinges.FindChecked(Key);
                Ring(Other.Reading().Pivot*PlankPivot::Unit,Key==Installed.LinkId?Gold:Mist,Key==Installed.LinkId?8.:3.);
            }
        }
    }
    // The mechanical readout moves out of the way during ordinary editing.
    if(Plain&&Show.Active()&&Show.Assembly&&(Draft.Post||Member(Target)||S.Distance<S.Reach*1.6))
    {
        auto Name=[&](int Side)->FString
        {
            if(!Side)return TEXT("未装");
            const auto Right=FRotationMatrix(P.GetControlRotation()).GetUnitAxis(EAxis::Y);
            return Right[Show.Span]*Side<0.?TEXT("左"):TEXT("右");
        };
        const float X=D.W-252,Y=D.StatusRow(true,196.f);
        const Col Ground=RGB(0x0f2928,.94f);
        const bool Match=Draft.Post?Show.Lower&&Show.Lower==Show.Upper&&Show.Lower==Show.Pin:S.Engaged==3;
        const auto Tone=Match?Jade:Gold;
        D.Round(X,Y,232,196,12,Ground);
        D.Left(TEXT("轴套装配"),X+15,Y+22,18,Cream);
        const FString State=Draft.Post?Name(Cursor)+TEXT("侧安装位"):
            FString::Printf(TEXT("已穿合 %d/2"),(S.Engaged&1)+(S.Engaged>>1));
        D.Right(State,X+217,Y+22,15,Tone,112);
        D.Rect(X+14,Y+41,204,1,RGB(0x385553));
        auto Row=[&](int I,const TCHAR* Key,const TCHAR* Part,int Pos)
        {
            const float At=Y+60+I*29;
            if(Draft.Post)D.Left(KeyName(Key),X+15,At,15,Gold,40);
            D.Left(Part,X+(Draft.Post?64:15),At,15,Mist);
            D.Right(Name(Pos),X+217,At,16,!Pos?Mist:Show.Pin&&Pos!=Show.Pin?Coral:Jade);
        };
        Row(0,TEXT("PivotUpper"),TEXT("上轴套"),Show.Upper);
        Row(1,TEXT("PivotLower"),TEXT("下轴套"),Show.Lower);
        Row(2,TEXT("PivotTap"),TEXT("轴销"),Show.Pin);
        D.Rect(X+14,Y+136,204,1,RGB(0x385553));
        D.Left(Draft.Post?Help(TEXT("PivotPush"),TEXT("换安装侧"))+Help(TEXT("PivotPull"),TEXT("翻向")):
            FString::Printf(TEXT("偏轴 %.2f mm    倾角 %.1f°"),S.Runout,S.Tilt),X+15,Y+155,14,Tone,202);
        D.Left(Draft.Post?TEXT("同一位置再按一次可卸下"):Show.Pin?Help(TEXT("PivotKind"),TEXT("拔出轴销")):
            Help(TEXT("PivotPick"),TEXT("重新装夹")),X+15,Y+178,14,Mist,202);
    }
    if(Draft.Post)
    {
        const auto* Post=B.Parts.Find(Draft.Post);if(!Post)return false;
        LiveOutline(Draft.Post,Gold);
        if(!Draft.Board)
        {
            Title=FString::Printf(TEXT("承载端  #%d    /    请对准另一块活动板"),Draft.Post);
            Guide=Help(TEXT("PivotPick"),TEXT("选择门板"))+Help(TEXT("Cancel"),TEXT("取消装轴"));
            if(const auto* T=B.Parts.Find(Target);T&&Target!=Draft.Post)LiveOutline(Target,Jade);
        }
        else
        {
            const auto G=Geometry(Draft);
            FString Why;
            const bool Good=Check(Draft,Why);
            Warn=!Good;
            const Col Tint=Good?Jade:Coral;
            LiveOutline(Draft.Board,Tint);
            const auto Span=G.Line*(G.Length*.53);
            const auto Ref=G.Pin-PlankPivot::Basis(Draft.Axis)*(Draft.StationUM*.001*PlankPivot::Unit);
            const FVector A=Ref-Span,Z=Ref+Span;
            Segment(A,Z,RGB(0x0d292a),4.3f);
            Segment(A,Z,Gold,2.2f);Ring(G.Pin,Gold,8.);
            const auto Origin=G.Pin+G.Line*(G.Length*.12);
            auto Arc=[&](double A0){return Origin+(G.Free*FMath::Cos(A0)+G.Direction*FMath::Sin(A0))*G.Span*.85;};
            for(int I=0;I<24;++I)Segment(Arc(.06*I),Arc(.06*(I+1)),Tint,2.1f);
            for(double Side:{-1.,1.})
                Segment(Arc(1.44),Arc(1.28)+G.Direction*(Side*.055*G.Span),Tint,2.2f);
            Ring(G.Hand,Tint,5.);
            if(Draft.Assembly)
            {
                FWoodBearingKit Fittings;
                if(const auto* L=B.Parts.Find(Draft.Board);L&&Fittings.Layout(Draft,Post->Box,L->Box))
                {
                    for(const auto& Bar:Fittings.Moving)Outline(Bar.Bounds,Jade);
                    for(const auto& Bar:Fittings.Seats)Outline(Bar.Bounds,RGB(0xeaa05d,.76f));
                    if(Draft.Pin)
                    {
                        FVector H=FVector::UpVector*Fittings.ShaftHalf;
                        Segment(Fittings.Pin-H,Fittings.Pin+H,Gold,3.4f);
                        Ring(Fittings.Pin+H,Gold,4.);
                    }
                }
            }
            if(Draft.Continuous)
            {
                auto Rim=[&](double V){return G.Center+(G.Free*FMath::Cos(V)+G.Direction*FMath::Sin(V))*44.*PlankPivot::Unit;};
                for(int I=0;I<32;++I)Segment(Rim(I*PI/16.),Rim((I+1)*PI/16.),Tint,2.f);
            }
            const bool Left=G.Free.Dot(FRotationMatrix(P.GetControlRotation()).GetUnitAxis(EAxis::Y))>=0.;
            const bool Fold=Draft.Axis!=2;
            const TCHAR* Side=Fold?(Draft.Edge<0?TEXT("下沿"):TEXT("上沿")):(Left?TEXT("左"):TEXT("右"));
            Title=Good?FString::Printf(TEXT("轴 %d · #%d → #%d    %s轴   %+.1f mm    %s"),Draft.LinkId,Draft.Post,Draft.Board,Side,Draft.StationUM*.001,
                G.Direction.Dot(P.GetControlRotation().Vector())>=0.?TEXT("向外开"):TEXT("向内开")):Why;
            Guide=Draft.Assembly?
                Help(TEXT("PivotPick"),TEXT("松夹"))+Help(TEXT("PivotKind"),TEXT("横轴翻板"))+Help(TEXT("Cancel"),TEXT("取消")):
                Help(TEXT("PivotPick"),TEXT("装轴"))+TEXT("↑↓ 移点    ")+Help(TEXT("PivotPush"),TEXT("换边"))+
                Help(TEXT("PivotPull"),TEXT("翻向"))+Help(TEXT("PivotKind"),Fold?TEXT("竖轴"):TEXT("零件"))+Help(TEXT("Cancel"),TEXT("取消"));
            if(Draft.Continuous)
            {
                if(Good)Title=FString::Printf(TEXT("整周轴 %d   #%d → #%d    %s%s   %s偏移 %+d / %+d mm"),Draft.LinkId,Draft.Post,Draft.Board,
                    Draft.Face>0?TEXT("+"):TEXT("−"),Draft.Axis==2?TEXT("Z"):Draft.Axis==0?TEXT("X"):TEXT("Y"),OffsetAxis?TEXT("V"):TEXT("U"),Draft.Along,Draft.Across);
                Segment(G.Center-G.Line*G.Length*.5,G.Center+G.Line*G.Length*.5,Jade,4.f);
                Ring(G.Center+G.Line*G.Length*.5,Gold,8.f);
                Guide=TEXT("Z 换面   X 翻向   M 选 U/V   ↑↓ 微调   Y 安装");
            }
            else if(!Draft.Assembly&&!Active()&&!Fold)Guide+=TEXT("    U 整周轴");
        }
        Changes=true;
    }
    else if(Active()&&Plain&&(Member(Target)||!Target))
    {
        if(S.InReach||Member(Target))Ring(S.Hand*PlankPivot::Unit,S.InReach?Gold:Coral,6.);
        if(S.InReach||Member(Target)||S.Distance<S.Reach*1.5||Note)
        {
            const FString Contact=Installed.Assembly&&!S.Connected?(S.Engaged?TEXT("单套支承"):TEXT("未穿合")):
                S.Blocked?(S.HitId?FString::Printf(TEXT("碰到 #%d"),S.HitId):TEXT("碰到角色")):
                S.Open?TEXT("已打开"):FMath::Abs(S.Angle)<4.?TEXT("已合上"):FMath::Abs(S.Speed)<.6?TEXT("半开"):TEXT("转动");
            Title=FString::Printf(TEXT("转轴  #%d · #%d     %.1f°    %s    %s"),Installed.Post,Installed.Board,S.Angle,*Contact,
                S.InReach?TEXT("把手可及"):TEXT("走近把手"));
            Guide=Help(TEXT("PivotPush"),TEXT("推"))+Help(TEXT("PivotPull"),TEXT("拉"))+Help(TEXT("PivotTap"),TEXT("轻推"))+
                Help(TEXT("PivotPick"),TEXT("改装"))+Help(TEXT("PivotRemove"),TEXT("拆轴"));
            if(Installed.Axis!=2)
            {
                const bool Floor=Installed.Edge<0;
                Title=FString::Printf(TEXT("翻板 #%d   %s轴    %.1f°    %s"),Installed.Board,Floor?TEXT("下沿"):TEXT("上沿"),
                    S.Angle,*Contact);
                Guide=Help(TEXT("PivotPush"),Floor?TEXT("放下"):TEXT("掀起"))+Help(TEXT("PivotPull"),Floor?TEXT("抬起"):TEXT("放回"))+
                    Help(TEXT("PivotPick"),TEXT("改装"))+Help(TEXT("PivotRemove"),TEXT("拆轴"));
            }
            Warn=S.Blocked||!S.Connected;Changes=true;
        }
    }
    else if(!Active()&&(Target||(Selecting&&!B.Selection.IsEmpty())))
    {
        Guide+=Help(TEXT("PivotPick"),B.Count<2?TEXT("装轴需两件"):TEXT("装轴 · 先选固定件"));
    }
    if(Active()&&!Draft.Post&&!B.Notice.IsEmpty()&&!U.InspectId&&Changes)
    {Title=OriginalTitle;Warn=!B.ErrorHit.IsEmpty();}
    if(Note){Title=Toast;Warn=Alert;Changes=true;}
    return Changes;
}


// DRIVE-01. Integrate each constituent in its installed frame. The hinge
// supplies the parallel-axis term. Only COM inertia goes to the solver.
#include "Chaos/MassProperties.h"
#include "DeskSession.h"
#include "Physics/PhysicsInterfaceTypes.h"
#include "Chaos/ChaosEngineInterface.h"
double FWoodPivot::BalanceAxis(double CoilMass,double Diameter,double RingMass)
{
    const auto& A=Installed;
    if(!A.Continuous||!Leaf.IsValid()||!Leaf->Plank.IsValid())return 0.;
    auto* Body=Leaf->Plank.Get();
    auto& BI=Body->BodyInstance;
    const double K=6.4;
    const auto& Wood=B.Parts.FindChecked(A.Board);
    const FVector Size=A.PinJoint()?FVector(Wood.Size):A.Stock(Wood.Size);
    TArray<Chaos::FMassProperties> Materials;
    const FQuat Frame=A.Frame();
    double Expected=0.;
    auto Mass=[&](double MG,FVector Local,FVector Principal,FQuat Orientation)
    {
        if(MG<=0.)return;
        auto& MP=Materials.AddDefaulted_GetRef();
        MP.Mass=MG;MP.Volume=MG*K*K*K/.6;
        MP.CenterOfMass=Frame.RotateVector(Local)*K;
        MP.RotationOfMass=Chaos::FRotation3(Frame*Orientation);
        MP.InertiaTensor=Chaos::FMatrix33(Principal.X*K*K,Principal.Y*K*K,Principal.Z*K*K);
        const auto Project=Orientation.UnrotateVector(FVector::UpVector);
        Expected+=Principal.Dot(Project*Project)+MG*(Local.X*Local.X+Local.Y*Local.Y);
    };
    auto Timber=[&](FVector D,FVector At,FQuat Q)
    {
        double MG=D.X*D.Y*D.Z*.6;
        const auto Sq=D*D;
        Mass(MG,At,(FVector(D.SizeSquared())-Sq)*(MG/12.),Q);
    };
    Timber(Size,FVector::ZeroVector,FQuat::Identity);
    for(const auto& C:A.Mounts)
    {
        FVector D(B.Parts.FindChecked(C.Id).Size);
        if(C.Form)
        {
            const double Radius=C.Radius(D),MG=D.X*D.Y*D.Z*.6;
            Mass(MG,C.At(Size.Z,2.*Radius),FVector(.4*MG*Radius*Radius),C.Rotation());
        }
        else Timber(D,C.At(Size.Z,D.Z),C.Rotation());
    }
    const double I=CoilMass*Diameter*Diameter/8.;
    Mass(CoilMass,FVector(0.,0.,70.-Size.Z*.5),FVector(I,2.*I,I),FQuat::Identity);
    const double R=RingMass*121.;
    Mass(RingMass,FVector(0.,0.,25.-Size.Z*.5),FVector(.5*R+RingMass*100./12.,.5*R+RingMass*100./12.,R),FQuat::Identity);
    // A rotor may also be the carrier of another motor. Only that
    // motor's stator and brushes are rigidly attached to this side.
    double FixedCopper=0.;
    if(P.UI&&P.UI->Power.Session&&P.UI->Power.Session->Wire)
    {
        auto& Wiring=*P.UI->Power.Session->Wire;
        auto FixedBox=[&](double MG,FVector Pos,FVector D,FQuat Orientation)
        {
            FixedCopper+=MG;
            Mass(MG,Frame.UnrotateVector(Pos),(FVector(D.SizeSquared())-D*D)*(MG/12.),Frame.Inverse()*Orientation);
        };
        for(const auto& Other:Wiring.L.Drives)if(Other.Stand==A.Board&&Wiring.FitsDrive(Other))
        {
            const auto& Driven=*B.Hinges.FindChecked(Other.Key);
            const auto& Mount=Driven.Installed;
            const auto FX=Driven.Stator()*Mount.Frame();
            const auto Origin=(Driven.HubUU()-Driven.RootUU())/K-FX.GetAxisZ()*(.5*Mount.Blank(B.Parts.FindChecked(Mount.Board).Size).Z);
            for(int J=0;J<2;J++)
            {
                const double Side=J?-1.:1.;
                if(Other.Bars[0])FixedBox(Other.CopperMM3(0)*4.48,Origin+FX.RotateVector(FVector(34.*Side,0.,70.)),
                    FVector(4.,Other.Diameter[0],Other.Diameter[0]),FX);
                if(Other.Bars[4+J])FixedBox(Other.CopperMM3(4+J)*8.96,Origin+FX.RotateVector(FVector(16.*Side,0.,25.)),FVector(8.,3.,4.),FX);
            }
        }
        for(int I0=0;I0<FreeCircuit::PieceCount;I0++)if(Wiring.L.Hosts[I0]==A.Board&&Wiring.L.Nodes[I0].Present&&Wiring.Hand!=I0)
        {
            auto Q0=Wiring.L.Nodes[I0];const auto D=Wiring.Bounds(FreeCircuit::Body(I0,Q0)).GetSize()/K;
            FixedBox(D.X*D.Y*D.Z*(FreeCircuit::Copper(I0)?8.96:.6),Wiring.MM(Q0)+FVector(0.,0.,D.Z*.5)-Wood.Box.GetCenter()/K,D,FQuat::Identity);
        }
    }
    const auto Sum=Chaos::Combine(Materials);
    const auto& MX=Sum.InertiaTensor;
    const FVector Diagonal(MX.M[0][0],MX.M[1][1],MX.M[2][2]);
    if(Diagonal.ContainsNaN()||Diagonal.GetMin()<=0.)return 0.;
    BI.SetMassOverride(float(Sum.Mass),true);
    FPhysicsCommand::ExecuteWrite(BI.GetPhysicsActor(),[&](const FPhysicsActorHandle& Handle)
    {
        FPhysicsInterface::SetMassSpaceInertiaTensor_AssumesLocked(Handle,Diagonal);
        FPhysicsInterface::SetMass_AssumesLocked(Handle,float(Sum.Mass));
        FPhysicsInterface::SetComLocalPose_AssumesLocked(Handle,FTransform(Sum.RotationOfMass,Sum.CenterOfMass));
    });
    auto Pose=BI.GetMassSpaceLocal();
    const FVector V=Pose.GetRotation().UnrotateVector(A.W());
    const double JC=(V*V).Dot(BI.GetBodyInertiaTensor());
    Inertia=(JC+Body->GetMass()*Pose.GetLocation().Cross(A.W()).SizeSquared())/4.096e13;
    UE_LOG(LogTemp,Display,TEXT("DriveAxis frame=%llu link=%d post=%d member=%d shaft=%d body=%u axis=%s center=%s clips=%d mass=%.5f COM=%s J=%.12f calculated=%.12f jCOM=%.12f"),
        GFrameCounter,A.LinkId,A.Post,A.PivotMember,A.Board,Body->GetUniqueID(),*PlankPivot::Vec(A.W()),*PlankPivot::Vec(Actual.Center/K),
        A.Mounts.Num(),Body->GetMass(),*PlankPivot::Vec(Pose.GetLocation()/K),Inertia,Expected*1e-12,JC/4.096e13);
    UE_LOG(LogTemp,Display,TEXT("NestedMass frame=%llu shaft=%d statorMG=%.4f massMG=%.4f"),GFrameCounter,A.Board,FixedCopper,Body->GetMass());
    return Inertia;
}


bool FWoodPivot::Reconnect()
{
    if(!Active()||!Leaf.IsValid()||!Leaf->Plank.IsValid())return false;
    auto* Stand=B.Parts.FindChecked(Installed.Post).Body.Get();
    if(!Stand)return false;
    if(B.Severed.Contains(Installed.LinkId))
    {
        if(Bearing.IsValid())Bearing->DestroyComponent();
        Bearing.Reset();Leaf->Hinge.Reset();Values.Joint=false;Values.Connected=false;
        return true;
    }
    if(Installed.Assembly)
    {
        for(auto* X:{Leaf->Rack.Get(),Leaf->Spindle.Get()})if(X&&X->GetRootComponent()&&!X->GetAttachParentActor())
            X->AttachToComponent(Stand,FAttachmentTransformRules::KeepWorldTransform);
        return true;
    }
    auto* Next=MakeJoint(Leaf.Get(),Leaf->Plank.Get(),Stand,Actual);
    if(!Next)return false;
    if(Bearing.IsValid())Bearing->DestroyComponent();
    Bearing=Next;Leaf->Hinge=Next;
    return true;
}

bool FWoodPivot::BoundedSlow()const
{
    return B.Vises.Contains(Installed.Board)||FMath::Abs(Values.Speed)<7.;
}
