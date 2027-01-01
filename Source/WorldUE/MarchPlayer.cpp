#include "MarchPlayer.h"
#include "StudyCharacter.h"
#include "SurveyView.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "StudyUnits.h"
#include "HAL/PlatformTime.h"
#include "Misc/SecureHash.h"
#include "Async/ParallelFor.h"

bool FMarchPlayer::Start(AStudyCharacter& P,UMaterialInstanceDynamic*& Paint)
{
 static_assert(sizeof(FPoint)==48);
 TArray<uint8> Bytes;
 FString File=FPaths::ProjectContentDir()/TEXT("March/MarchFull10.bin");
 if(!FFileHelper::LoadFileToArray(Bytes,*File) || Bytes.Num()<208 || Bytes.Num()>55000000)return false;
 uint32 H[4];FMemory::Memcpy(H,Bytes.GetData(),16);
 const int64 BaseSize=int64(208)+48*int64(H[1])+12*int64(H[2]);
 const int64 Channel=BaseSize+H[1];
 const bool Profiled=Bytes.Num()>=Channel;
 const bool HasIrisUV=Bytes.Num()==Channel+8+2178*8;
 uint32 EyeStart[2]={};
 if(HasIrisUV)FMemory::Memcpy(EyeStart,Bytes.GetData()+Channel,8);
 if(!HasIrisUV)return false;
 uint8 LoadedHash[20]; FSHA1::HashBuffer(Bytes.GetData(),Bytes.Num(),LoadedHash);
 const FString ContentHash=BytesToHex(LoadedHash,20);
 if(ContentHash==TEXT("CAD39DD0DA8406A0CCDB3BC7A861249E16551B2A"))return false;
 int32 Eyes[2]={0,0};
 FVector EyeSum=FVector::ZeroVector;
 TArray<FVector2D> Detail;
 if(H[0]!=0x3230504dU||!H[1]||H[1]>500000||!H[2]||H[2]>850000||H[3]!=16||
    (!Profiled && Bytes.Num()!=BaseSize))return false;
 for(int J=0;J<16;++J)
 {
  FVector3f At;FMemory::Memcpy(&At,Bytes.GetData()+16+J*12,12);
  if(At.ContainsNaN())return false;
  Pivot[J]=FVector(At);
 }
 Rest.SetNumUninitialized(H[1]);Indices.SetNumUninitialized(H[2]*3);
 FMemory::Memcpy(Rest.GetData(),Bytes.GetData()+208,H[1]*48);
 FMemory::Memcpy(Indices.GetData(),Bytes.GetData()+208+H[1]*48,H[2]*12);
 for(int32 Id:Indices)if(!Rest.IsValidIndex(Id))return false;
 TArray<FColor> Colors;TArray<FVector2D> Grain;
 V.Reserve(H[1]);N.Reserve(H[1]);Colors.Reserve(H[1]);Grain.Reserve(H[1]);
 FBox Bounds(ForceInit);
 FBox Pad[2]={FBox(ForceInit),FBox(ForceInit)};
 for(const FPoint& Point:Rest)
 {
  float Total=0;
  for(int J=0;J<4;++J)
  {
   if(Point.Joint[J]>=16 || !FMath::IsFinite(Point.Weight[J])||Point.Weight[J]<0)return false;
   Total+=Point.Weight[J];
  }
  if(!FMath::IsNearlyEqual(Total,1.f,.0001f)||Point.Position.ContainsNaN()||Point.Normal.ContainsNaN())return false;
  const FVector A(Point.Position);
  Bounds+=A;V.Add(A);N.Add(FVector(Point.Normal));
  Colors.Add(FColor(Point.RGBA[0],Point.RGBA[1],Point.RGBA[2],255));
  const uint8 Region=Profiled?Bytes[int32(BaseSize)+Grain.Num()]:0;
  FVector2D IrisUV(.25,.5);
  if(Region==8||Region==9)
  {
   if(Region>9||!HasIrisUV||Point.Joint[0]!=3||Point.Weight[0]!=1.f||Point.RGBA[3]!=255)return false;
   const int32 E=Region-8;
   const int64 K=int64(Grain.Num())-EyeStart[E];
   if(K<0||K>=1089)return false;
   FVector2f Pair; FMemory::Memcpy(&Pair,Bytes.GetData()+Channel+8+(E*1089+K)*8,8);
   if(Pair.ContainsNaN())return false;
   IrisUV=FVector2D((FMath::Clamp(double(Pair.X),.0005,.9995)+E)*.5,1.-FMath::Clamp(double(Pair.Y),.0005,.9995));
   EyeSum+=A;
   ++Eyes[E];
  }
  Detail.Add(IrisUV);
  if(Region>23 || (Region>9 && Region<16))return false;
  Grain.Add(FVector2D(double(Region&15),A.Z*.001));
  if(A.Z<.1 && (Point.Joint[0]==12||Point.Joint[0]==15))Pad[Point.Joint[0]==12?0:1]+=A;
 }
 if(HasIrisUV && (Eyes[0]!=1089||Eyes[1]!=1089))return false;
 IrisRest=EyeSum/double(Eyes[0]+Eyes[1]);
 if(!Pad[0].IsValid||!Pad[1].IsValid||Bounds.Max.Z<1575.||Bounds.Max.Z>1610.)return false;
 for(int J=0;J<2;++J)
 {
  Pads[J]=Pad[J].GetCenter();
  MaxX[J]=Pad[J].Max.X-Pivot[12+3*J].X;
  MinX[J]=Pad[J].Min.X-Pivot[12+3*J].X;
 }
 auto* Mat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Voyager/M_March.M_March"));
 if(!Mat)return false;
 ScaleToBody=1730./Bounds.Max.Z;
 bProbe=FParse::Param(FCommandLine::Get(),TEXT("MarchBones"));
 // Split only fully rigid triangles; duplicate boundary vertices have identical weights in the flexible section.
 TArray<int32> Set[17];
 for(int I=0;I<Indices.Num();I+=3)
 {
  const auto& A=Rest[Indices[I]]; const auto& B=Rest[Indices[I+1]]; const auto& C=Rest[Indices[I+2]];
  const bool Fixed=A.RGBA[3]==255&&B.RGBA[3]==255&&C.RGBA[3]==255&&A.Weight[0]>=.999999f&&B.Weight[0]>=.999999f&&C.Weight[0]>=.999999f&&
    A.Joint[0]==B.Joint[0]&&B.Joint[0]==C.Joint[0];
  Set[Fixed?A.Joint[0]:16].Append(Indices.GetData()+I,3);
 }
 Paint=UMaterialInstanceDynamic::Create(Mat,&P);
 if(!Paint)return false;
 int32 Sections=0;
 const int32 TotalVertices=V.Num(),TotalTriangles=Indices.Num()/3;
 for(int J=0;J<17;++J)
 {
  if(Set[J].IsEmpty())continue;
  TArray<int32> Map;Map.Init(INDEX_NONE,V.Num());
  TArray<FVector> Vert,Nor;TArray<FColor> Col;TArray<FVector2D> Uv,Uv1;TArray<FPoint> Dynamic;TArray<uint8> KeepVolume;
  for(int32& K:Set[J])
  {
   if(Map[K]==INDEX_NONE)
   {
    Map[K]=Vert.Num();Vert.Add(V[K]);Nor.Add(N[K]);Col.Add(Colors[K]);Uv.Add(Grain[K]);Uv1.Add(Detail[K]);
    if(J==16){Dynamic.Add(Rest[K]);KeepVolume.Add(Bytes[int32(BaseSize)+K]>>4);}
   }
   K=Map[K];
  }
  auto* Mesh=NewObject<UProceduralMeshComponent>(&P);
  Mesh->SetMobility(EComponentMobility::Movable);
  Mesh->SetCanEverAffectNavigation(false);Mesh->SetGenerateOverlapEvents(false);
  Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
  Mesh->SetCastShadow(!P.bHarbor);Mesh->SetVisibility(false);
  Mesh->SetupAttachment(P.GetRootComponent());Mesh->SetAbsolute(true,true,true);
  Mesh->CreateMeshSection(0,Vert,Set[J],Nor,Uv,Uv1,{}, {},Col,{},false);
  Mesh->SetMaterial(0,Paint);Mesh->RegisterComponent();++Sections;
  if(J==16)
  {
   Volume=MoveTemp(KeepVolume);Model=Mesh;Rest=MoveTemp(Dynamic);V=MoveTemp(Vert);N=MoveTemp(Nor);Indices=MoveTemp(Set[J]);
  }
  else Attached[J]=Mesh;
 }
 if(!Model.IsValid())return false;
 UE_LOG(LogTemp,Display,TEXT("MarchLoaded source=%s file=MarchFull10.bin sha1=%s irisL=%d irisR=%d scene=01 bones=16 vertices=%d triangles=%d sections=%d flex=%d materials=1 min=%.5f max=%.5f collision=%d"),
    HasIrisUV?TEXT("Face10Hair03Body04"):TEXT("F7Body03"),*ContentHash,Eyes[0],Eyes[1],TotalVertices,TotalTriangles,Sections,V.Num(),Bounds.Min.Z,Bounds.Max.Z,int(Model->GetCollisionEnabled()));
 return true;
}
void FMarchPlayer::Show(bool Visible)
{
 if(auto* Comp=Model.Get())Comp->SetVisibility(Visible);
 for(auto& Ref:Attached)if(auto* Comp=Ref.Get())Comp->SetVisibility(Visible);
}
bool FMarchPlayer::Covers(FVector From,FVector To,bool Exact) const
{
 for(int J=0;J<17;++J)
 {
  auto* Comp=J<16?Attached[J].Get():Model.Get();
  if(!Comp||!FMath::LineBoxIntersection(Comp->Bounds.GetBox(),From,To,To-From))continue;
  if(!Exact)return true;
  const auto T=Comp->GetComponentTransform();
  const FVector A=T.InverseTransformPosition(From),B=T.InverseTransformPosition(To);
  auto* Part=Comp->GetProcMeshSection(0);
  if(!Part)continue;
  const auto& Tri=Part->ProcIndexBuffer;const auto& Pts=Part->ProcVertexBuffer;
  FVector Hit,Normal;
  for(int I=0;I<Tri.Num();I+=3)
   if(FMath::SegmentTriangleIntersection(A,B,Pts[Tri[I]].Position,Pts[Tri[I+1]].Position,Pts[Tri[I+2]].Position,Hit,Normal))return true;
 }
 return false;
}
void FMarchPlayer::Apply(AStudyCharacter& P,const FSurveyView& S,const FQuat& Facing,double U,
 const FVector& LocalTravel,double Rise,double Turn,bool UseTool,bool Title,bool Trace)
{
 auto* Mesh=Model.Get();if(!Mesh)return;
 const double Started=FPlatformTime::Seconds();
 const double Ratio=ScaleToBody;
 double Unit=U*Ratio;
 double W=S.Speed*(1.-S.Air), A=S.Air, Landing=S.Landing;
 double Breath=FMath::Sin(S.Time*2.47)*(1.-S.Speed)*(1.-A);
 double Swing=FMath::Cos((S.Phase-.052)*2.*PI);
 double Spring=FMath::Cos((S.Phase-.162)*4.*PI);
 FVector Z=FVector::UpVector;
 FVector Hip=Pivot[1]+FVector(-13.*W-19.*Landing,-14.*W*Swing,-W*(59.+19.*Spring)-82.*Landing-10.*A);
 FQuat Waist=FRotator(-2.*W-6.*Landing,-5.*W*Swing,-3.*Swing*W).Quaternion();
 FQuat Spine=FRotator(-9.*W-12.*Landing-A*(7.-3.*Rise)+.66*Breath,5.2*Swing*W+5.7*A,-.68*S.Lean-2.*W*Swing).Quaternion();
 const int32 GestureKind=S.Gesture;
 const double GestureTime=S.GestureTime,GestureWeight=S.GestureWeight;
 #include "MarchGesture.inl"
 FVector Chest=Hip+Waist.RotateVector(Pivot[2]-Pivot[1])+Z*(3.6*Breath);
 FVector Neck=Chest+Spine.RotateVector(Pivot[3]-Pivot[2]);
 FTransform3f B[16];
 auto Bone=[&](int I,const FVector& Center,const FQuat& Q)
 {
  B[I]=FTransform3f(FQuat4f(Q),FVector3f(Center-Q.RotateVector(Pivot[I])));
 };
 Bone(0,FVector::ZeroVector,FQuat::Identity);Bone(1,Hip,Waist);Bone(2,Chest,Spine);
 Bone(3,Neck,Spine*GestureHead*FRotator(5.4*W+(2.+4.3*Rise)*A+6.*Landing+.38*Breath,FMath::Clamp(Turn*.23-3.8*W*Swing-4.*A,-12.,12.),.31*S.Lean).Quaternion());
 FVector Flat=LocalTravel;Flat.Z=0;
 if(Flat.Normalize())LastDirection=Flat;
 else Flat=LastDirection;
 const double SideStep=SideAmount(Flat,UseTool);
 const double TravelMM=Cycle(SideStep)/Ratio;
 FVector Soles[2];double Lift[2];
 for(int J=0;J<2;++J)
 {
  const int Th=10+3*J,Sh=Th+1,Fo=Th+2;
  const double Sign=J?1.:-1.;
  const FVector H=Hip+Waist.RotateVector(Pivot[Th]-Pivot[1]);
  const double T=FMath::Fmod(S.Phase+.5*J,1.);
  const double HalfPlant=.16-.057*SideStep;
  const double F=FMath::Clamp((T-2.*HalfPlant)/(1.-2.*HalfPlant),0.,1.);
  const double Flight=S.OnKey?FMath::Clamp((T-.414)/.492,0.,1.):F;
  const bool Stance=S.OnKey && (T<=.414 || T>=.906);
  const double Arc=Stance?0.:FMath::Square(FMath::Sin(PI*Flight));
  // Pendulum recovery and a translating stance segment. No root motion.
  // Stance translates at exactly the capsule's measured speed. A lateral
  // shuffle uses a shorter contact, wider tracks and a faster recovery.
  const double Step=T<2.*HalfPlant?(HalfPlant-T)*TravelMM:
    (FMath::SmoothStep(0.,1.,F)*2.-1.)*HalfPlant*TravelMM-(92.-66.*SideStep)*FMath::Sin(2.*PI*F);
  FVector Ankle=Pivot[Fo];
  Ankle.X+=W*(-Ankle.X+Flat.X*Step-15.);
  Ankle.Y+=W*((UseTool?1.:.25)*Flat.Y*Step+Sign*SideStep*126.);
  // Left and right soles must not swap tracks during an about-turn.
  Ankle.Y=Sign*FMath::Max(FMath::Lerp(Sign*Pivot[Fo].Y,78.,W),Sign*Ankle.Y);
  Ankle.X+=A*(Sign*174.+42.);
  Ankle.X+=W*SideStep*Sign*19.;
  const double AirLeg=S.Grounded?0.:A;
  double RollToe=W*Arc*(-26.+27.*F)+AirLeg*(-12.+Sign*9.-5.*Rise);
  FQuat SoleRot=FRotator(RollToe,0,0).Quaternion();
  double Heel=FMath::DegreesToRadians(RollToe);
  double Trial=FMath::Sin(Heel)*(Heel<0.?MaxX[J]:MinX[J])-181.*FMath::Cos(Heel);
  const double BaseHeight=-Trial;
  FVector Probe=S.Sole+Facing.RotateVector(FVector(Ankle.X+Pads[J].X-Pivot[Fo].X,Ankle.Y+Pads[J].Y-Pivot[Fo].Y,0.))*Unit;
  if(Stance)
  {
   FVector Want=Probe;
   const double Buffer=FMath::Min3(Unit*62.,S.KeySurface.GetExtent().X*.30,S.KeySurface.GetExtent().Y*.30);
   Want.X=FMath::Clamp(Probe.X,S.KeySurface.Min.X+Buffer,S.KeySurface.Max.X-Buffer);
   Want.Y=FMath::Clamp(Probe.Y,S.KeySurface.Min.Y+Buffer,S.KeySurface.Max.Y-Buffer);
   const FVector Adjust=Facing.UnrotateVector(Want-Probe)/Unit;
   Ankle+=Adjust.GetClampedToMaxSize(156.);
   Ankle.Y=Sign*FMath::Max(77.,Sign*Ankle.Y);
  }
  double Support=0.;
  if(!Title&&S.Grounded&&!Stance)
  {
   FHitResult Hit;
   FCollisionQueryParams Q(SCENE_QUERY_STAT(MarchFeet),false,&P);
   if(P.GetWorld()->LineTraceSingleByChannel(Hit,Probe+Z*140.*Unit,Probe-Z*114.*Unit,ECC_Pawn,Q)&&!Hit.bStartPenetrating&&Hit.ImpactNormal.Z>.94)
    Support=FMath::Clamp((Hit.ImpactPoint.Z-S.Sole.Z)/Unit,-64.,96.);
  }
  Ankle.Z=BaseHeight+Support+W*Arc*(S.OnKey?130.:(186.-49.*SideStep))+AirLeg*(153.-Sign*45.+35.*Rise);
  const FVector Axis=Ankle-H;
  const double L1=(Pivot[Sh]-Pivot[Th]).Size(),L2=(Pivot[Fo]-Pivot[Sh]).Size(),D=Axis.Size();
  const double X=(L1*L1-L2*L2+D*D)/(2.*D);
  FVector Pole=FVector::VectorPlaneProject(FVector(1.,Sign*.115,0.),Axis.GetSafeNormal()).GetSafeNormal();
  FVector Knee=H+Axis.GetSafeNormal()*X+Pole*FMath::Sqrt(FMath::Max(16.,L1*L1-X*X));
  const double Motion=FMath::Clamp(2.7*W+3.*A+3.*Landing+FMath::Abs(Support)*.1,0.,1.);
  Knee=FMath::Lerp(Pivot[Sh],Knee,Motion);
  Bone(Th,H,FQuat::FindBetweenNormals((Pivot[Sh]-Pivot[Th]).GetSafeNormal(),(Knee-H).GetSafeNormal()));
  Bone(Sh,Knee,FQuat::FindBetweenNormals((Pivot[Fo]-Pivot[Sh]).GetSafeNormal(),(Ankle-Knee).GetSafeNormal()));
  Bone(Fo,Ankle,SoleRot);
  Soles[J]=S.Sole+Facing.RotateVector((Ankle+SoleRot.RotateVector(Pads[J]-Pivot[Fo]))*Unit);
  Lift[J]=Ankle.Z-BaseHeight;
  const int Upper=4+J*3,Lower=Upper+1,Hand=Upper+2;
  double ArmTurn=Sign*Swing;
  double Pitch=W*(-14.+ArmTurn*32.)+A*(10.-Sign*29.+8.*Rise)+Landing*10.;
  double Bend=W*(41.+10.*ArmTurn)+A*(28.+10.*Rise-8.*Sign)+Landing*12.;
  double Spread=W*(4.6+FMath::Max(0.,-ArmTurn)*11.)+A*(17.-4.*Rise)+Landing*8.;
  // Give the dropping palm clearance only while it passes the pocket.
  Spread+=8.*FMath::SmoothStep(.045,.44,W)*(1.-FMath::SmoothStep(-.10,.63,ArmTurn));
  if(P.Builder.IsHolding()){Pitch=34.;Bend=40.;Spread=3.;}
  else if(UseTool&&J==1){Pitch=13.;Bend=27.;}
  FQuat UA=Spine*FRotator(Pitch,0.,-Sign*Spread).Quaternion();
  FQuat LA=UA*FRotator(Bend,-Sign*W*4.,Sign*W*2.).Quaternion();
  FQuat Palm=FRotator(-6.*W-7.*A,0.,0.).Quaternion();
  GestureArm(J,UA,LA,Palm);
  FVector Shoulder=Chest+Spine.RotateVector(Pivot[Upper]-Pivot[2]);
  FVector Elbow=Shoulder+UA.RotateVector(Pivot[Lower]-Pivot[Upper]);
  FVector Wrist=Elbow+LA.RotateVector(Pivot[Hand]-Pivot[Lower]);
  Bone(Upper,Shoulder,UA);Bone(Lower,Elbow,LA);Bone(Hand,Wrist,LA*Palm);
  if(Trace && GestureKind && J==1)
   UE_LOG(LogTemp,Display,TEXT("FilmPose kind=%d time=%.4f lift=%.4f dip=%.4f swing=%.4f hand=%.2f,%.2f,%.2f"),
    GestureKind,GestureTime,Raise,Dip,Flutter,Wrist.X,Wrist.Y,Wrist.Z);
 }
 // Short damped responses in body space. Integrate at bounded substeps so
 // switching focus or landing at 15 fps cannot catapult a hem through the mesh.
 const float Side=float(S.Lean);
 const float Drive=float(W);
 const float Breeze=float(FMath::Sin((S.Phase-.07)*2.*PI));
 const float Heave=float(A)*float(.5-.5*Rise);
 const FVector3f Goal[4]={
  FVector3f(-23.f*Drive-17.f*float(A),14.f*Drive*Breeze+Side*3.4f+1.5f*float(Breath),8.f*Drive+21.f*Heave-5.f*float(Landing)),
  FVector3f(4.f*Drive+3.f*float(A),5.f*Drive*Breeze+Side*.9f,4.f*Drive+6.f*Heave),
  FVector3f(-13.f*Drive-9.f*float(A),4.f*Drive*Breeze+Side*.82f,6.f*Drive+15.f*Heave),
  FVector3f(-2.5f*Drive,2.3f*Drive*Breeze+Side*.33f,4.f*Drive+7.f*Heave)};
 const float Rates[4]={20.f,23.f,25.f,28.f};
 float Remaining=float(FMath::Clamp(S.Time-LastTime,0.,.1));
 if(LastTime<0.||Title)
 {
  for(int I=0;I<4;++I){Locks[I]=Goal[I];Drift[I]=FVector3f::ZeroVector;}
  Remaining=0.f;
 }
 LastTime=S.Time;
 while(Remaining>1.e-6f)
 {
  const float Dt=FMath::Min(.00833f,Remaining);Remaining-=Dt;
  for(int I=0;I<4;++I)
  {
   const float K=Rates[I];
   Drift[I]+=((Goal[I]-Locks[I])*(K*K)-Drift[I]*(1.43f*K))*Dt;
   Locks[I]+=Drift[I]*Dt;
  }
 }
 // A tucked knee lifts the skirt at the front and takes up slack in the
 // short tether. The clasp on the thigh itself is still driven by ThighL.
 const float SplayL=FMath::SmoothStep(.15f,.392f,B[10].TransformVectorNoScale(FVector3f(0,0,1)).Y);
 const float SplayR=FMath::SmoothStep(.15f,.392f,-B[13].TransformVectorNoScale(FVector3f(0,0,1)).Y);
 const float LiftL=FMath::SmoothStep(.33f,.91f,-B[10].TransformVectorNoScale(FVector3f(0,0,1)).X);
 const float LiftR=FMath::SmoothStep(.33f,.91f,-B[13].TransformVectorNoScale(FVector3f(0,0,1)).X);
 // Once per pose, not inside every sleeve or leg vertex.
 FQuat4f RealBone[16], DualBone[16];
 for(int J=0;J<16;++J)
 {
  const auto& Tr=B[J];
  const auto D=Tr.GetTranslation();
  RealBone[J]=Tr.GetRotation();
  DualBone[J]=(FQuat4f(D.X,D.Y,D.Z,0.f)*RealBone[J])*.5f;
 }
 const int32 Span=6144;
 const int32 Chunks=FMath::DivideAndRoundUp(Rest.Num(),Span);
 // Only disjoint slices of the plain vertex buffers go to workers.
 ParallelFor(Chunks,[&](int32 Index)
 {
  const int32 End=FMath::Min(Rest.Num(),(Index+1)*Span);
  for(int32 I=Index*Span;I<End;++I)
  {
  const FPoint& X=Rest[I];const FTransform3f& Main=B[X.Joint[0]];
  FVector3f Pos,Nor;
  if(Volume[I] && X.Weight[1]>0)
  {
   const FQuat4f Reference=RealBone[X.Joint[0]];
   FQuat4f Real=Reference*X.Weight[0],Dual=DualBone[X.Joint[0]]*X.Weight[0];
   for(int K=1;K<4 && X.Weight[K]>0;++K)
   {
    const uint8 Id=X.Joint[K];
    const float Influence=((RealBone[Id]|Reference)<0.f?-1.f:1.f)*X.Weight[K];
    Real+=RealBone[Id]*Influence;
    Dual+=DualBone[Id]*Influence;
   }
   const float Scale=FMath::InvSqrt(FMath::Max(1.e-8f,Real.SizeSquared()));
   Real=Real*Scale;
   const auto Shift=(Dual*Scale)*Real.Inverse();
   Pos=Real.RotateVector(X.Position)+FVector3f(Shift.X,Shift.Y,Shift.Z)*2.f;
   Nor=Real.RotateVector(X.Normal);
  }
  else
  {
   Pos=Main.TransformPosition(X.Position)*X.Weight[0];Nor=Main.TransformVectorNoScale(X.Normal)*X.Weight[0];
   for(int K=1;K<4&&X.Weight[K]>0;++K)
   {
    Pos+=B[X.Joint[K]].TransformPosition(X.Position)*X.Weight[K];
    Nor+=B[X.Joint[K]].TransformVectorNoScale(X.Normal)*X.Weight[K];
   }
   if(X.Weight[1]>0)Nor.Normalize();
  }
  const uint8 Mask=X.RGBA[3];
  if(Mask!=255)
  {
   if(Mask<96)Pos+=Locks[0]*(float(Mask-1)/94.f);
   else if(Mask<126)Pos+=Locks[1]*(float(Mask-96)/29.f);
   else if(Mask<189)
   {
    const float Wide=FMath::SmoothStep(35.f,122.f,FMath::Abs(X.Position.Y));
    const bool LeftHem=X.Position.Y<0.f;
    const float Flare=(LeftHem?SplayL:SplayR)*Wide;
    Pos+=(Locks[2]+FVector3f(0,LeftHem?-35.f:35.f,5.6f)*Flare)*(float(Mask-126)/62.f);
   }
   else if(Mask==253)
   {
    const float T=FMath::SmoothStep(710.f,757.f,X.Position.Z)*(1.f-FMath::SmoothStep(785.f,876.f,X.Position.Z));
    Pos+=FVector3f(2.f,0,53.f)*(T*LiftL);
   }
   else
   {
    const float Front=FMath::SmoothStep(16.f,70.f,X.Position.X);
    const float Left=FMath::SmoothStep(-50.f,50.f,-X.Position.Y);
    const float T=FMath::Lerp(LiftR,LiftL,Left)*Front;
    Pos+=(Locks[3]+FVector3f(3.f,0,21.f)*T)*(float(Mask-189)/63.f);
   }
  }
  V[I]=FVector(Pos);N[I]=FVector(Nor);
  }
 });
 const FTransform Root(Facing,S.Sole,FVector(Unit));
 EyesWorld=Root.TransformPosition(FVector(B[3].TransformPosition(FVector3f(IrisRest))));
 for(int J=0;J<16;++J)
 {
  if(auto* Rigid=Attached[J].Get())Rigid->SetWorldTransform(FTransform(B[J])*Root,false,nullptr,ETeleportType::TeleportPhysics);
 }
 Mesh->SetWorldTransform(Root,false,nullptr,ETeleportType::TeleportPhysics);
 Mesh->UpdateMeshSection(0,V,N,{},{},{});
 if(Trace&&!Title&&bProbe)
 {
  FString Sample;Sample.Reserve(1664);
  for(const FTransform3f& Joint:B)
  {
   const FQuat4f Q=Joint.GetRotation();
   const FVector3f T=Joint.GetTranslation();
   Sample+=FString::Printf(TEXT(" %.7f %.7f %.7f %.7f %.5f %.5f %.5f"),Q.X,Q.Y,Q.Z,Q.W,T.X,T.Y,T.Z);
  }
  for(const FVector3f& D:Locks)Sample+=FString::Printf(TEXT(" %.4f %.4f %.4f"),D.X,D.Y,D.Z);
  UE_LOG(LogTemp,Display,TEXT("MarchJoints frame=%llu key=%d values%s"),GFrameCounter,int(S.OnKey),*Sample);
 }
 if(Trace&&!Title)UE_LOG(LogTemp,Display,TEXT("MarchPose frame=%llu scale=%.8f grounded=%d phase=%.5f stride=%.4f gait=%.5f air=%.4f rise=%.4f land=%.4f facing=%.4f sole=%.4f,%.4f,%.4f L=%.4f,%.4f,%.4f R=%.4f,%.4f,%.4f lift=%.3f,%.3f dt=%.3f cpu=%.4f"),
 GFrameCounter,P.GetBodyScale(),int(S.Grounded),S.Phase,SideStep,W,A,Rise,Landing,S.FaceYaw,S.Sole.X/6.4,S.Sole.Y/6.4,S.Sole.Z/6.4,
 Soles[0].X/6.4,Soles[0].Y/6.4,Soles[0].Z/6.4,Soles[1].X/6.4,Soles[1].Y/6.4,Soles[1].Z/6.4,Lift[0],Lift[1],P.GetWorld()->GetDeltaSeconds()*1000.,(FPlatformTime::Seconds()-Started)*1000.);
}
