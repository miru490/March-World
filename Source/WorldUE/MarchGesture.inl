// Body04 joint overlays. Include inside FMarchPlayer::Apply after Spine and
// before Chest. GestureTime is seconds, GestureWeight is the cancellation fade.
// Feet, hip, root motion and procedural breathing stay under the normal driver.
const double GestureT=FMath::Max(0.,double(GestureTime));
const double GestureMix=Title||UseTool||P.Builder.IsHolding()?0.:
    FMath::Clamp(double(GestureWeight),0.,1.)*(1.-FMath::SmoothStep(.01,.34,W+A+Landing));
auto GestureEnvelope=[GestureT](double Begin,double Crest,double Release,double End)
{
    return FMath::SmoothStep(Begin,Crest,GestureT)*(1.-FMath::SmoothStep(Release,End,GestureT));
};
const double Hello=GestureKind==1?GestureMix:0.;
const double Bow=GestureKind==2?GestureMix:0.;
const double Raise=Hello*GestureEnvelope(.04,.72,1.95,2.54);
const double Sweep=Hello*GestureEnvelope(.66,.84,1.82,2.05);
const double WavePhase=(GestureT-.73)*(2.*PI/.588);
const double Flutter=Sweep*FMath::Sin(WavePhase);
const double Dip=Bow*GestureEnvelope(.06,.82,1.14,2.08);
const double Nod=Bow*GestureEnvelope(.02,.72,1.21,2.15);
const double HeadTip=Hello*GestureEnvelope(.14,.76,1.90,2.42);
const double Acknowledge=Hello*GestureEnvelope(.04,.35,.37,.72);
if(Raise>0.||Dip>0.)
{
    Spine=Spine*FRotator(-17.*Dip-1.6*Raise,-3.5*Raise,1.2*Raise-.65*Flutter).Quaternion();
}
const FQuat GestureHead=FRotator(-6.5*Nod-3.8*Acknowledge+1.2*HeadTip,
    3.2*HeadTip,-5.0*HeadTip+.55*Flutter).Quaternion();
auto GestureArm=[&](int32 SideIndex,FQuat& UpperPose,FQuat& LowerPose,FQuat& HandLocal)
{
    const double SideSign=SideIndex==1?1.:-1.;
    if(Bow>0.)
    {
        // Let the forearms hang from the moving shoulders, with a slight lag
        // on the return. All rotations are in torso space, retaining bone length.
        const double Hang=Bow*GestureEnvelope(.13,.88,1.21,2.16);
        UpperPose=UpperPose*FRotator(10.5*Dip,0.,-SideSign*3.5*Dip).Quaternion();
        LowerPose=LowerPose*FRotator(16.*Hang,0.,-SideSign*3.1*Dip).Quaternion();
        HandLocal=HandLocal*FRotator(-3.*Hang,0.,0.).Quaternion();
        return;
    }
    if(Hello<=0.)return;
    if(SideIndex==0)
    {
        UpperPose=UpperPose*FRotator(3.0*Raise,0.,2.8*Raise).Quaternion();
        LowerPose=LowerPose*FRotator(5.0*Raise,0.,2.8*Raise).Quaternion();
        return;
    }
    // The right sleeve follows bones 7 and 8. Open the shoulder first and
    // keep the wrist outside the hair silhouette throughout both sweeps.
    const double Curl=Hello*GestureEnvelope(.15,.78,1.91,2.44);
    const double Present=Hello*GestureEnvelope(.28,.78,1.94,2.36);
    // Spread the bend between shoulder and elbow; align the broad palm axis
    // with the screen in a frontal or three-quarter view.
    const FQuat UpperTarget=FRotator(70.,20.,-20.).Quaternion();
    const FQuat LowerTarget=FRotator(143.,35.,9.).Quaternion();
    const FQuat OpenHand=FRotator(156.,29.,10.).Quaternion();
    const FQuat ForearmSwing=FRotator(0.,0.,-8.*Flutter).Quaternion();
    const FQuat PalmSwing=FRotator(0.,0.,-6.*Sweep*FMath::Sin(WavePhase-.46)).Quaternion();
    UpperPose=FQuat::Slerp(UpperPose,Spine*UpperTarget,Raise);
    LowerPose=Spine*ForearmSwing*FQuat::Slerp(Spine.Inverse()*LowerPose,LowerTarget,Curl);
    // The hand is relative to the lower arm in the parent solver. A delayed
    // palm arc keeps the hand attached to the cuff without a wrist translation.
    HandLocal=FQuat::Slerp(HandLocal,LowerTarget.Inverse()*PalmSwing*OpenHand,Present);
};
