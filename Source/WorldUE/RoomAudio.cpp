#include "ListenSynth.h"
#include "MarchSession.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "StudyCharacter.h"
#include "RoomStudio.h"
#include "StudyGameMode.h"
#include "Components/CapsuleComponent.h"
#include "AudioDevice.h"
#include "Engine/World.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Containers/Queue.h"

// The sound node uses corner-based plan coordinates. Physics and gameplay use centred mm.
namespace North {
static FVector World(FVector P){return FVector(P.X-3000.,1500.-P.Y,P.Z)*6.4;}
static FVector Plan(FVector P){return {P.X/6.4+3000.,1500.-P.Y/6.4,P.Z/6.4};}
static FName Id(AActor* A){return A&&A->Tags.Num()?A->Tags[0]:NAME_None;}
}
namespace Listen
{
    // Only room tone, fixtures and exterior sounds. The unmotivated hall footsteps
    // remain in the source archive but have no entry or playback clock here.
    static constexpr int Sources=7;
    struct FStem
    {
        const TCHAR* Name;
        FVector Pos;
        double Radius,Width,Level;
    };
    static const FStem Layout[]={
        {TEXT("tower"),{565,1855,136.5},1520,.52,.175},
        {TEXT("air"),{3000,1500,1700},8000,.05,.076},
        {TEXT("outside"),{6060,905,1630},3000,.54,.155},
        {TEXT("lamps"),{3240,1406.67,2776},2950,.16,.018},
        {TEXT("rain"),{6060,905,1630},3150,.47,.43},
        {TEXT("glass"),{6060,905,1630},1650,.58,.34},
        {TEXT("pass"),{6060,905,1630},3540,.45,.14}
    };
    static_assert(UE_ARRAY_COUNT(Layout)==Sources);
    // Tower, air, breeze, fixtures, rain bed, drops, traffic.
    static constexpr double State[6][Sources]={
        {1,1,   .78,1,0,0,.76},
        {1,.89, .64,0,0,0,.48},
        {1,1.03,1.1,0,0,0,1},
        {1,.94, .72,0,0,0,.86},
        {1,.94, .45,0,1,1,.32},
        {1,.72, .22,0,0,0,.18}
    };
    struct FSnd
    {
        TArray<float> Data;
        void Load(const FString& Key)
        {
            TArray<uint8> B;
            const FString File=FPaths::ProjectContentDir()/TEXT("Acoustics")/(Key+TEXT(".wav"));
            // Our packed source format has a 44-byte little-endian PCM header.
            auto Read=[&](int At){uint32 V;FMemory::Memcpy(&V,B.GetData()+At,4);return V;};
            if(!FFileHelper::LoadFileToArray(B,*File)||B.Num()<48||B.Num()%2||
                FMemory::Memcmp(B.GetData(),"RIFF",4)||FMemory::Memcmp(B.GetData()+8,"WAVEfmt ",8)||
                Read(16)!=16||Read(20)!=0x00010001||Read(24)!=48000||Read(32)!=0x00100002||
                FMemory::Memcmp(B.GetData()+36,"data",4)||Read(40)!=uint32(B.Num()-44))
            {
                UE_LOG(LogTemp,Error,TEXT("DormWave missing or invalid %s"),*File);
                Data.AddZeroed(4800);return;
            }
            Data.SetNumUninitialized((B.Num()-44)/2);
            const auto* P=reinterpret_cast<const int16*>(B.GetData()+44);
            for(int i=0;i<Data.Num();++i)Data[i]=P[i]/32768.f;
            UE_LOG(LogTemp,Display,TEXT("DormWave name=%s n=%d"),*Key,Data.Num());
        }
        float At(double Pos) const
        {
            int i=int(Pos);
            return FMath::Lerp(Data[i],Data[i+1==Data.Num()?0:i+1],float(Pos-i));
        }
    };
    struct FSource
    {
        float L=0,R=0,Dark=0;
    };
    struct FControl
    {
        int32 Epoch=0;
        bool Crossing=false;
        float Room=0,Self=0,Wet=0;
        FSource S[Sources];
    };
    enum EGround { Deck, Bedding, Wood, Mat, Keys, Paper, Carpet, Shell, Boards, GroundCount };
    static const TCHAR* const Floors[]={
        TEXT("deck"),TEXT("quilt"),TEXT("wood"),TEXT("mat"),TEXT("keys"),
        TEXT("paper"),TEXT("carpet"),TEXT("shell"),TEXT("boards")
    };
    enum EBank { Take, Place, Recover, Strike, Down, Up, Grip, Drop, Latch, History, BankCount };
    static const TCHAR* const Banks[]={
        TEXT("take"),TEXT("place"),TEXT("recover"),TEXT("strike"),TEXT("down"),
        TEXT("up"),TEXT("grip"),TEXT("drop"),TEXT("latch"),TEXT("history")
    };
    struct FEvent {const TCHAR* Name; EBank Bank; double Level, Pitch;};
    static constexpr FEvent Events[]={
        {TEXT("Take"),Take,.78,1.}, {TEXT("Place"),Place,.78,1.},
        {TEXT("Recover"),Recover,.78,1.}, {TEXT("TimberHit"),Strike,1.,1.},
        {TEXT("FootDown"),Down,.78,1.}, {TEXT("WoodDown"),Down,.76,.93},
        {TEXT("SpringUp"),Up,.54,1.}, {TEXT("Pick"),Grip,.72,1.},
        {TEXT("Drop"),Drop,.53,.98}, {TEXT("Release"),Latch,.55,.91},
        {TEXT("Pin"),Latch,.72,1.03}, {TEXT("History"),History,.57,1.},
        {TEXT("Preview"),Place,.78,1.}
    };
    static_assert(UE_ARRAY_COUNT(Events)==int(ERoomCue::Count));
    static int GroundType(const FString& Key);
    static_assert(UE_ARRAY_COUNT(Floors)==GroundCount && UE_ARRAY_COUNT(Banks)==BankCount);
    static constexpr int Variants=5, ContactCount=GroundCount*3*Variants;
    static constexpr int ClipCount=ContactCount+BankCount*Variants;
    struct FToe
    {
        int Id=0,Index=0,Epoch=0,Hold=0;
        bool Edge=false,Switch=false,Started=false;
        double P=0,Rate=1;
        float Gain=0,Pan=0;
    };
    // Separate lines keep contact and ambience returns on the correct side of their mutes.
    struct FEchoPair
    {
        float A[2048]={},B[2048]={};
        float DampingL=0,DampingR=0;
        int Write=0;
        void Apply(float& L,float& R,float Wet)
        {
            int W=Write;Write=(W+1)&2047;
            const float AL=A[(W-1217)&2047], BR=B[(W-1469)&2047];
            DampingL+=.32f*(AL-DampingL);DampingR+=.31f*(BR-DampingR);
            A[W]=L+.28f*DampingR+.18f*DampingL;
            B[W]=R+.28f*DampingL-.18f*DampingR;
            const float VL=.38f*B[(W-347)&2047]+.23f*A[(W-721)&2047]+.36f*DampingL;
            const float VR=.36f*A[(W-463)&2047]+.26f*B[(W-893)&2047]+.36f*DampingR;
            L+=Wet*VL;R+=Wet*VR;
        }
    };
    struct FMark {int Id; int64 Frame; double Wall; int Epoch; bool Folded=false;};
}
struct FListening
{
    Listen::FSnd Mono[Listen::Sources];
    double Phase[Listen::Sources]={};
    TQueue<Listen::FControl,EQueueMode::Spsc> Inbox;
    TQueue<Listen::FMark,EQueueMode::Spsc> Marks;
    Listen::FControl Now,Goal;
    std::atomic<int64> Clock{0};
    Listen::FSnd Samples[Listen::ClipCount];
    Listen::FToe Playing[8];
    TQueue<Listen::FToe,EQueueMode::Spsc> Hits;
    int Slot=0,ActiveEpoch=0;
    int64 LastKey=-48000;
    Listen::FEchoPair Home,Floor;
    float Low[Listen::Sources]={};
    FRandomStream Chance;
    double Factor[Listen::Sources]={};
    double Delay[Listen::Sources]={};
    void Load(int32 Seed){
        for(int k=0;k<Listen::ContactCount;++k)
        {
            int Group=k/(3*Listen::Variants);
            Samples[k].Load(FString::Printf(TEXT("%s%s_%d_%d"),Group<Listen::Paper?TEXT(""):TEXT("S/"),
                Listen::Floors[Group],k/Listen::Variants%3,k%Listen::Variants));
            // Round the first 18 ms of hard contacts once at load time. Leave
            // the felt and fabric beds alone and never filter a switch closure.
            if(Group==Listen::Deck||Group==Listen::Wood||Group==Listen::Mat||
               Group==Listen::Paper||Group==Listen::Shell)
            {
                float LowPass=0;
                auto& Data=Samples[k].Data;
                for(int i=0;i<Data.Num();++i)
                {
                    LowPass+=.238f*(Data[i]-LowPass);
                    Data[i]=(.30f*Data[i]+.70f*LowPass)*(.32f+.68f*FMath::Min(1.f,i/864.f));
                }
            }
        }
        for(int i=0;i<Listen::BankCount;++i)
            for(int v=0;v<Listen::Variants;++v)
                Samples[Listen::ContactCount+i*Listen::Variants+v].Load(
                    FString::Printf(TEXT("S/%s_%d"),Listen::Banks[i],v));
        Chance.Initialize(Seed);
        Delay[6]=48000.*Chance.FRandRange(7,16);
        // Preserve the existing random phases of all six continuous sources
        // after removing the initial hall-delay draw from the old bank.
        (void)Chance.FRand();
        for(int i=0;i<Listen::Sources;++i){
            Factor[i]=1.;
            Mono[i].Load(Listen::Layout[i].Name);
            if(i<6)Phase[i]=Chance.FRand()*Mono[i].Data.Num();
            UE_LOG(LogTemp,Display,TEXT("DormLoop name=%s phase=%.3f delay=%.2f seed=%d"),Listen::Layout[i].Name,Phase[i],Delay[i],Seed);
        }
    }
    void Render(float* Out,int N)
    {
        int64 Start=Clock.load();
        while(Inbox.Dequeue(Goal)){}
        if(ActiveEpoch!=Goal.Epoch)
        {
            // Keep the continuous ambience clock only. An old contact must not
            // become a step in the destination, even on very fast level changes.
            ActiveEpoch=Goal.Epoch;
            LastKey=-48000;
            for(auto& Voice:Playing)Voice.Id=0;
            Floor={};
            Marks.Enqueue({0,Start,FPlatformTime::Seconds(),ActiveEpoch});
        }
        Listen::FToe H;
        while(Hits.Dequeue(H))
        {
            if(H.Epoch!=ActiveEpoch || Goal.Self<=0 || Goal.Crossing)continue;
            // Give only near-cap board steps a short window. A real switch edge
            // wins regardless of the order of the movement and post-physics ticks.
            if(H.Switch)
            {
                LastKey=Start;
                for(auto& V:Playing)
                    if(V.Id&&V.Edge&&!V.Started)
                    {
                        Marks.Enqueue({V.Id,Start,FPlatformTime::Seconds(),ActiveEpoch,true});
                        V.Id=0;
                    }
            }
            if(H.Edge && Start-LastKey<4320)
            {
                Marks.Enqueue({H.Id,Start,FPlatformTime::Seconds(),ActiveEpoch,true});
                continue;
            }
            Playing[Slot]=H;
            Slot=(Slot+1)%UE_ARRAY_COUNT(Playing);
        }
        for(int i=0;i<N;i+=2)
        {
            Now.Room+=(Goal.Room-Now.Room)*.0014f;
            Now.Self+=(Goal.Self-Now.Self)*.0014f;
            float L=0,R=0;
            for(int j=0;j<Listen::Sources;++j)
            {
                auto& P=Now.S[j];const auto& Q=Goal.S[j];
                const float Slew=Goal.Crossing?.00021f:(j==4||j==5)?.000083f:.00040f;
                P.L+=(Q.L-P.L)*Slew;P.R+=(Q.R-P.R)*Slew;
                // Finish the mono glide explicitly, avoiding a one-LSB stereo residue.
                if(Q.L==Q.R&&FMath::Abs(P.L-P.R)<.00006f)P.L=P.R=(P.L+P.R)*.5f;
                if(Delay[j]>0){Delay[j]-=1.;continue;}
                float V=Mono[j].At(Phase[j]);
                Phase[j]+=Factor[j];
                if(Phase[j]>=Mono[j].Data.Num())
                {
                    Phase[j]-=Mono[j].Data.Num();
                    if(j>=5)
                    {
                        Delay[j]=48000.*(j==5?Chance.FRandRange(.05f,.42f):Chance.FRandRange(13.f,38.f));
                        Factor[j]=Chance.FRandRange(.937f,1.071f);
                    }
                }
                P.Dark+=(Q.Dark-P.Dark)*.000164f;
                Low[j]+=.108f*(V-Low[j]);
                V+=(Low[j]-V)*P.Dark;
                L+=P.L*V;R+=P.R*V;
            }
            float FL=0,FR=0;
            for(auto& Voice:Playing)
                if(Voice.Id)
                {
                    if(!Voice.Started)
                    {
                        if(Goal.Self<=0 || Goal.Crossing){Voice.Id=0;continue;}
                        if(Voice.Hold>0){--Voice.Hold;continue;}
                        Voice.Started=true;
                        Marks.Enqueue({Voice.Id,Start+i/2,FPlatformTime::Seconds(),Voice.Epoch});
                    }
                    auto& Clip=Samples[Voice.Index];
                    const float V=Clip.At(Voice.P)*Voice.Gain;
                    FL+=V*(.70f-Voice.Pan); FR+=V*(.70f+Voice.Pan);
                    Voice.P+=Voice.Rate;
                    if(Voice.P>=Clip.Data.Num())Voice.Id=0;
                }
            Now.Wet+=(Goal.Wet-Now.Wet)*.00041f;
            Home.Apply(L,R,Now.Wet);Floor.Apply(FL,FR,Now.Wet);
            float Fade=FMath::Min(1.f,float(Start+i/2)/35000.f);
            Out[i]=FMath::Clamp(L*Now.Room*Fade+FL*Now.Self,-.989f,.989f);
            Out[i+1]=FMath::Clamp(R*Now.Room*Fade+FR*Now.Self,-.989f,.989f);
        }
        Clock.store(Start+N/2);
    }
};
void UListenSynth::Prepare(int32 Seed)
{
    // All sources, delays and smoothing coefficients use the same 48 kHz
    // timeline. UE performs any final resampling for the selected device.
    SetSampleRate(48000);
    NumChannels=2;
    Duration=INDEFINITELY_LOOPING_DURATION;
    bLooping=true;
    bCanProcessAsync=true;
    VirtualizationMode=EVirtualizationMode::PlayWhenSilent;
    Mix=MakeShared<FListening,ESPMode::ThreadSafe>();
    Mix->Load(Seed);
}
int32 UListenSynth::OnGeneratePCMAudio(TArray<uint8>& OutAudio,int32 Count)
{
    OutAudio.SetNumUninitialized(Count*sizeof(float),EAllowShrinking::No);
    float* Out=reinterpret_cast<float*>(OutAudio.GetData());
    if(Count&1)Out[Count-1]=0;
    Mix->Render(Out,Count&~1);
    return Count;
}
struct FRoomSession
{
    FRandomStream Stride;
    int32 Epoch=0;
    bool Valid=false;
    int Order=0,PreviousVariant=-1,Steps=0;
    int PreviousCue[Listen::BankCount]={};
    uint64 ChordFrame=0;
    int ChordCount=0;
    TSet<FName> FootKeys;
    FRoomSession(){for(auto& I:PreviousCue)I=-1;}
    FName LastFloor;
    FVector Foot=FVector::ZeroVector;
    double Gap=0,Still=0,Next=0;
    TSet<FName> Unknown;
    double NextRay=0;
    float Cover[Listen::Sources]={};
    FName Hit[Listen::Sources];
    double Report=0,Probe=0;

    float LastRoom=-1,LastSelf=-1;
};
void UMarchSession::CloseListener()
{
    if(IsValid(SoundOutput))
    {
        SoundOutput->Stop();
        SoundOutput->DestroyComponent();
        UE_LOG(LogTemp,Display,TEXT("RoomStream mode=Stop epoch=%d wall=%.9f"),SoundEpoch,FPlatformTime::Seconds());
    }
    SoundOutput=nullptr;
    SoundBed=nullptr;
}

void AStudyCharacter::SoundStart()
{
    if(Session||FParse::Param(FCommandLine::Get(),TEXT("NoSound")))return;
    auto* Trip=GetGameInstance<UMarchSession>();
    if(!Trip||!GetWorld()->GetAudioDevice())return;
    const bool Reuse=IsValid(Trip->SoundBed)&&IsValid(Trip->SoundOutput)&&Trip->SoundOutput->IsPlaying();
    if(!Reuse)
    {
        Trip->CloseListener();
        auto* Wave=NewObject<UListenSynth>(Trip);
        Wave->Prepare(bTrace?43129:int32(FPlatformTime::Cycles()));
        auto* Output=UGameplayStatics::CreateSound2D(Trip,Wave,1.f,1.f,0.f,nullptr,true,false);
        if(!Output)return;
        Trip->SoundBed=Wave;
        Trip->SoundOutput=Output;
    }
    Ear=Trip->SoundBed;
    Session=MakeShared<FRoomSession>();
    Session->Epoch=++Trip->SoundEpoch;
    Session->Stride.Initialize(bTrace?61322:int32(FPlatformTime::Cycles()));

    UE_LOG(LogTemp,Display,TEXT("RoomEar mode=Start room=%d track=%s world=%s wall=%.9f epoch=%d reuse=%d"),
        int(bHarbor),*GetNameSafe(Ear),*GetWorld()->GetMapName(),FPlatformTime::Seconds(),Session->Epoch,int(Reuse));
    SoundTick(0);
    if(!Reuse)
    {
        Trip->SoundOutput->Play();
        UE_LOG(LogTemp,Display,TEXT("RoomStream mode=Start epoch=%d wall=%.9f"),Session->Epoch,FPlatformTime::Seconds());
    }
}
void AStudyCharacter::SoundStop()
{
    if(!Session)return;
    auto* Trip=GetGameInstance<UMarchSession>();
    if(Trip&&Trip->Loading&&IsValid(Ear)&&Ear==Trip->SoundBed)
    {
        // The air stem alone bridges the gap. Never unmute a paused or silent departure.
        Listen::FControl Bridge;
        Bridge.Crossing=true;
        Bridge.Epoch=Session->Epoch;
        Bridge.Room=bInputSuspended ? 0.f : FMath::Max(0.f,Session->LastRoom);
        Bridge.S[1].L=Bridge.S[1].R=.048f;
        Ear->Mix->Inbox.Enqueue(Bridge);
        UE_LOG(LogTemp,Display,TEXT("RoomBridge epoch=%d gain=%.5f wall=%.9f"),
            Bridge.Epoch,Bridge.Room,FPlatformTime::Seconds());
    }
    else if(Trip&&Ear==Trip->SoundBed)Trip->CloseListener();
    Ear=nullptr;
    Session.Reset();
    UE_LOG(LogTemp,Display,TEXT("RoomEar mode=End room=%d world=%s wall=%.9f"),int(bHarbor),*GetWorld()->GetMapName(),FPlatformTime::Seconds());
}
FName AStudyCharacter::GroundName(UPrimitiveComponent* C) const
{
    if(!C)return NAME_None;
    if(C->ComponentHasTag(TEXT("KeyCap")))return C->ComponentTags.Num()>1?FName(*(TEXT("Keys.")+C->ComponentTags[1].ToString())):FName(TEXT("Keys.cap"));
    if(C->ComponentHasTag(TEXT("KeyCase")))return TEXT("Keys.base");
    if(Builder.WoodUnder(C))return TEXT("Player.board");
    if(auto* S=FDormScene::Get(GetWorld()))if(const auto* R=S->Find(C))return R->Id;
    if(bHarbor)
    {
        FName Name=North::Id(C->GetOwner());
        if(Name==TEXT("Tabletop"))return TEXT("Desk.top");
        if(Name==TEXT("Carpet"))return TEXT("Carpet");
        return FName(*(TEXT("Art.")+Name.ToString()));
    }
    return NAME_None;
}
bool AStudyCharacter::SoundEvent(ERoomCue Cue,FVector Source,const FString& Key,double Strength)
{
    const bool Preview=Cue==ERoomCue::Preview;
    if(!Session||!Ear||!UI||bInputSuspended||UI->Transition||Cue>=ERoomCue::Count)return false;
    if(Preview)
    {
        if(UI->Page!=Room::Page::Options||!UI->Studio||UI->Studio->Tab!=2)return false;
    }
    else if(!UI->InWorld||UI->Page!=Room::Page::Play)return false;
    auto& S=*Session;
    if(S.LastSelf<=0 || Strength<=0.)return false;
    auto& Bus=*Ear->Mix;
    const auto& Event=Listen::Events[int(Cue)];
    const FVector Offset=Preview?FVector::ZeroVector:Source-Eyes->GetComponentLocation()/6.4;
    const double D=Offset.Size();
    const auto RightAxis=FRotationMatrix(GetControlRotation()).GetUnitAxis(EAxis::Y);
    const double Direction=FVector::DotProduct(RightAxis,Offset)/FMath::Max(12.,Offset.Size2D());
    const double Radius=FMath::Max(235.,BodyScale*2250.);
    Listen::FToe H;
    int Variant=0;
    if(!Preview)
    {
        int& Prev=S.PreviousCue[Event.Bank];
        Variant=Prev<0?S.Stride.RandRange(0,Listen::Variants-1):
            (Prev+S.Stride.RandRange(1,Listen::Variants-1))%Listen::Variants;
        Prev=Variant;
    }
    H.Epoch=S.Epoch;
    H.Id=++S.Order;
    H.Index=Listen::ContactCount+int(Event.Bank)*Listen::Variants+Variant;
    H.Gain=float(Event.Level*Strength/(1.+FMath::Square(D/Radius)));
    H.Rate=Event.Pitch;
    H.Pan=float(FMath::Clamp(Direction*.33,-.40,.40));
    if(Event.Bank==Listen::Down||Event.Bank==Listen::Up)
    {
        const FName Cap(*Key);
        if(Cue==ERoomCue::FootDown)
        {
            S.FootKeys.Add(Cap);
            H.Switch=true;
        }
        else if(Cue==ERoomCue::SpringUp)H.Switch=S.FootKeys.Remove(Cap)>0;
        else S.FootKeys.Remove(Cap);
        if(S.ChordFrame!=GFrameCounter){S.ChordFrame=GFrameCounter;S.ChordCount=0;}
        // Several simultaneously moving caps may share one audio block.
        H.Gain/=float(++S.ChordCount);
    }
    Bus.Hits.Enqueue(H);
    if(bTrace)UE_LOG(LogTemp,Display,TEXT("ActionSound id=%d room=%d reason=%s target=%s voice=%d gain=%.6f pitch=%.4f pan=%.4f distance=%.4f frame=%llu wall=%.9f xyz=%.7f,%.7f,%.7f listener=%.7f,%.7f,%.7f bank=%s variant=%d epoch=%d"),
        H.Id,int(bHarbor),Event.Name,*Key,H.Index,H.Gain,H.Rate,H.Pan,D,GFrameCounter,FPlatformTime::Seconds(),
        Source.X,Source.Y,Source.Z,Source.X-Offset.X,Source.Y-Offset.Y,Source.Z-Offset.Z,Listen::Banks[Event.Bank],Variant,H.Epoch);
    return true;
}
void AStudyCharacter::StepReset()
{
    if(!Session)return;
    Session->Gap=0;Session->Still=0;Session->Valid=false;Session->Next=0;Session->LastFloor=NAME_None;
}
namespace Listen
{
    // Match full source IDs. E01 colour finishes are ambiguous (e.g. Tower.body
    // is painted with a textile preset). The generated table applies the physical
    // overrides, while objects created at run time have their own explicit roles.
    static int GroundType(const FString& Key)
    {
        if(Key==TEXT("Player.board")||Key==TEXT("Desk.top"))return Wood;
        if(Key==TEXT("Keys.base"))return Keys;
        if(Key==TEXT("Carpet"))return Carpet;
        if(Key.StartsWith(TEXT("Art.")))
        {
            if(Key==TEXT("Art.Paper"))return Paper;
            if(Key==TEXT("Art.Mat"))return Mat;
            if(Key==TEXT("Art.Deck")||Key==TEXT("Art.Room")||Key==TEXT("Art.EastBay"))return Boards;
            if(Key==TEXT("Art.Lamp")||Key==TEXT("Art.Glass")||Key==TEXT("Art.Clock")||
               Key==TEXT("Art.Cup")||Key==TEXT("Art.Hood")||Key==TEXT("Art.WallLamps"))return Shell;
            if(Key==TEXT("Art.Seat"))return Carpet;
            if(Key==TEXT("Art.Portrait")||Key==TEXT("Art.WallArt"))return Paper;
            return Wood;
        }
        struct FSurface {const TCHAR* Id; EGround Family;};
        static constexpr FSurface Registered[]={
            #include "RoomSurfaces.inl"
        };
        static_assert(UE_ARRAY_COUNT(Registered)==UE_ARRAY_COUNT(SceneRates::Parts));
        static const TMap<FName,EGround> Lookup=[](){
            TMap<FName,EGround> Out;
            Out.Reserve(UE_ARRAY_COUNT(Registered));
            for(const auto& Item:Registered)Out.Add(FName(Item.Id),Item.Family);
            return Out;
        }();
        if(const auto* Family=Lookup.Find(FName(*Key)))return *Family;
        return INDEX_NONE;
    }
}
void AStudyCharacter::Contact(int Action,FName Floor,double Impact)
{
    if(!Session||!Ear||!UI||bInputSuspended||UI->Transition||UI->Page!=Room::Page::Play)return;
    auto& S=*Session;
    if(Floor.IsNone())Floor=S.LastFloor;
    if(Action){S.Gap=0;S.Valid=false;S.Next=GetWorld()->GetTimeSeconds()+.125;}
    const double JumpScale=GetCharacterMovement()->JumpZVelocity/6.4;
    if(S.LastSelf<=0 || (Action==2&&Impact<JumpScale*.19))return;
    const FString Key=Floor.ToString();
    if(Key.StartsWith(TEXT("Keys.")) && Key!=TEXT("Keys.base"))return;
    int Type=Listen::GroundType(Key);
    if(Type==INDEX_NONE)
    {
        Type=bHarbor?Listen::Boards:Listen::Deck;
        if(!S.Unknown.Contains(Floor))
        {
            S.Unknown.Add(Floor);
            UE_LOG(LogTemp,Display,TEXT("DormUnknown support=%s fallback=%s"),*Key,Listen::Floors[Type]);
        }
    }
    auto V=GetCharacterMovement()->Velocity/6.4;
    auto Unit=V.GetSafeNormal2D();
    double ForwardDot=FVector::DotProduct(Unit,GetActorForwardVector());
    int Dir=Unit.IsNearlyZero()?0:ForwardDot<-.65?-1:ForwardDot>.65?1:2;
    double Effort=FMath::Clamp(V.Size2D()/(3500.*BodyScale),0.,1.);
    const double Power=Action==2?FMath::Clamp(.31+Impact/JumpScale*.80,.35,1.28):Action==1?.665:
        (.48+.39*Effort)*(Dir<0?.82:Dir==2?.91:1.);
    int Var=S.PreviousVariant<0?S.Stride.RandRange(0,Listen::Variants-1):
        (S.PreviousVariant+S.Stride.RandRange(1,Listen::Variants-1))%Listen::Variants;
    S.PreviousVariant=Var;
    Listen::FToe H;
    H.Epoch=S.Epoch;
    H.Id=++S.Order;H.Index=(Type*3+Action)*Listen::Variants+Var;
    const double Scale=FMath::Clamp(BodyScale,.008,1.);
    // Perceived weight falls smoothly. Preserve a near-field cue at 13.84 mm.
    H.Gain=float(Power*.92*FMath::Pow(Scale,.22)*S.Stride.FRandRange(.94f,1.03f));
    // At the smallest scale the airtime can be only 0.12 s. Keep the landing clear.
    if(Action==1)H.Gain*=float(.58+.42*FMath::Sqrt(Scale));
    H.Rate=(1.-.033*FMath::Loge(Scale))*S.Stride.FRandRange(.965f,1.034f)*(Action==2?.93:1.);
    if(!Action)
    {
        ++S.Steps;
        H.Pan=S.Steps%2?.042f:-.042f;
        if(!bHarbor&&Scale<.10&&(Key==TEXT("Player.board")||Key==TEXT("Keys.base")))
        {
            const FVector At=GetActorLocation()-FVector::UpVector*GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
            const double R=FMath::Clamp(2.+.055*V.Size2D(),3.,12.);
            H.Edge=FKeyDeck::InTravel(GetWorld(),FBox::BuildAABB(At,FVector(R,R,4.)*6.4));
            // A bridge can span many caps. Never hold every footfall on it.
            // Only a sole rolling off (or back onto) a nearby lip competes
            // with the switch. No input, key travel or collision changes.
            if(H.Edge)
            {
                const auto* Under=GetCharacterMovement()->CurrentFloor.HitResult.GetComponent();
                if(Under)
                {
                    const FBox Box=Under->Bounds.GetBox();
                    const FVector Lead=At+FVector(V.X,V.Y,0.)*(6.4*.058);
                    const bool Overhang=!Box.IsInsideOrOnXY(At);
                    if(Overhang||!Box.IsInsideOrOnXY(Lead))
                    {
                        // At a joint, an adjacent plank can still be under the
                        // leading foot. Only an exposed key can replace the step.
                        const FVector Point=Overhang?At:Lead;
                        FHitResult Found;
                        FCollisionQueryParams Q(SCENE_QUERY_STAT(RoomKeyEdge),false,this);
                        if(GetWorld()->LineTraceSingleByChannel(Found,Point+FVector::UpVector*6.4,
                            Point-FVector::UpVector*(6.4*7.),ECC_Visibility,Q) && Found.GetComponent() &&
                            Found.GetComponent()->ComponentHasTag(TEXT("KeyCap")))
                        {
                            // Two frames at 15 Hz plus one 1,024-frame render quantum.
                            // Only the candidate step waits. Keys always start immediately.
                            H.Hold=7680;
                            H.Gain*=.72f;
                        }
                    }
                }
            }
        }
    }
    if(bTrace)
    {
        FVector P=North::Plan((GetActorLocation()-FVector::UpVector*GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
        UE_LOG(LogTemp,Display,TEXT("DormContact id=%d t=%.5f wall=%.7f x=%.3f y=%.3f z=%.3f height=%.3f speed=%.3f vz=%.3f support=%s type=%s action=%s variant=%d gain=%.6f pitch=%.5f dir=%d edge=%d epoch=%d hold=%d"),
           H.Id,GetWorld()->GetTimeSeconds(),FPlatformTime::Seconds(),P.X,P.Y,P.Z,BodyScale*1730,V.Size2D(),V.Z,*Key,Listen::Floors[Type],Action==2?TEXT("land"):Action?TEXT("jump"):TEXT("step"),Var,H.Gain,H.Rate,Dir,int(H.Edge),H.Epoch,H.Hold);
    }
    Ear->Mix->Hits.Enqueue(H);
}
void AStudyCharacter::SoundTick(float Dt)
{
    if(!Session || !UI || !UI->Studio)return;
    auto& S=*Session;
    auto* M=GetCharacterMovement();
    const auto Foot=North::Plan((GetActorLocation()-FVector::UpVector*GetCapsuleComponent()->GetScaledCapsuleHalfHeight()));
    const double T=GetWorld()->GetTimeSeconds();
    const auto Floor=GroundName(M->CurrentFloor.HitResult.GetComponent());
    bool Ground=M->IsMovingOnGround()&&M->CurrentFloor.IsWalkableFloor()&&!Floor.IsNone()&&!bInputSuspended;
    if(Ground&&Dt>0)
    {
        S.LastFloor=Floor;
        const double Travel=S.Valid?FVector::Dist2D(S.Foot,Foot):0;
        if(Travel>BodyScale*.36)
        {
            auto Unit=M->Velocity.GetSafeNormal2D();
            const double Dot=FVector::DotProduct(Unit,GetActorForwardVector());
            const double Speed=FMath::Clamp(M->Velocity.Size2D()/M->MaxWalkSpeed,0.,1.);
            const double Length=BodyScale*(.91+.09*FMath::Sqrt(BodyScale))*(635+390*Speed)*(Dot<-.65?.82:Dot>.65?1.:.88);
            if(S.Still>.12)S.Gap=.47;
            S.Still=0;
            if(T>=S.Next-.126)
            {
                S.Gap+=Travel/Length;
                if(S.Gap>=1&&T>=S.Next)
                {
                    S.Gap=FMath::Min(S.Gap-1.,.39);
                    Contact(0,Floor,0);
                    S.Next=T+.126;
                }
            }
        }
        else S.Still+=Dt;
    }
    else S.Gap=0;
    S.Foot=Foot;S.Valid=Ground;
    const double Wall=FPlatformTime::Seconds();
    auto& Bus=*Ear->Mix;
    Listen::FMark A;
    while(Bus.Marks.Dequeue(A))
    {
        if(!bTrace||A.Epoch!=S.Epoch)continue;
        if(A.Folded)
        {
            UE_LOG(LogTemp,Display,TEXT("RoomFold id=%d sample=%lld wall=%.7f epoch=%d reason=Switch"),A.Id,(long long)A.Frame,A.Wall,A.Epoch);
        }
        else
        {
            UE_LOG(LogTemp,Display,TEXT("DormMix id=%d sample=%lld wall=%.7f epoch=%d"),A.Id,(long long)A.Frame,A.Wall,A.Epoch);
        }
    }
    Listen::FControl Send;
    Send.Epoch=S.Epoch;
    const bool Settings=UI->Page==Room::Page::Options && UI->Studio->Tab==2;
    const auto& Opt=Settings?UI->Studio->NextOpt:UI->Opt;
    const bool Pause=UI->Page!=Room::Page::Play && UI->Page!=Room::Page::Light && !Settings;
    const float Total=Opt.Mute||bInputSuspended||Pause?0.f:Opt.Volume;
    Send.Room=Total*Opt.Ambience;
    Send.Self=Total*Opt.Effects;
    if(S.LastRoom!=Send.Room || S.LastSelf!=Send.Self || Wall>=S.Report)
    {
        S.LastRoom=Send.Room;S.LastSelf=Send.Self;S.Report=Wall+1.;
        UE_LOG(LogTemp,Display,TEXT("AudioMix frame=%llu room=%d env=%d page=%d paused=%d app=%.3f focus=%d gain=%.4f action=%.4f ambient=%.4f wall=%.9f"),
            GFrameCounter,int(bHarbor),int(bHarbor?Night:Builder.DormLight),int(UI->Page),int(Pause),FApp::GetVolumeMultiplier(),int(FApp::HasFocus()),Total,Send.Self,Send.Room,Wall);
    }
    Send.Wet=bHarbor?.117f:.155f;
    FVector From=Eyes->GetComponentLocation();
    FVector Listener=North::Plan(From);
    auto View=GetControlRotation();
    FVector RightAxis=FRotationMatrix(View).GetUnitAxis(EAxis::Y);
    if(!bHarbor&&Wall>=S.NextRay)
    {
        S.NextRay=Wall+.062;
        for(int Source:{0,2})
        {
            FCollisionQueryParams Q(SCENE_QUERY_STAT(RoomOcclusion),true,this);
            const FVector Anchor=North::World(Listen::Layout[Source].Pos);
            auto Exclude=[&](const FString& Key){
                if(auto* Dorm=FDormScene::Get(GetWorld()))if(auto* Ptr=Dorm->Lookup(FName(*Key)))Q.AddIgnoredComponent(Ptr);
            };
            if(Source==0)
                for(const TCHAR* Name:{TEXT("Tower.body"),TEXT("Tower.front"),TEXT("Tower.power"),TEXT("Tower.split"),TEXT("Tower.vent0"),TEXT("Tower.vent1"),TEXT("Tower.vent2"),TEXT("Tower.vent3")})
                    Exclude(Name);
            if(Source==2)Exclude(TEXT("LightBig.pane"));
            FVector Side=FVector::CrossProduct((Anchor-From).GetSafeNormal(),FVector::UpVector).GetSafeNormal();
            int Blocks=0;FName What;
            for(int K:{-1,1,0})
            {
                FHitResult Found;
                FVector End=Anchor+6.4*K*(Source==2?287.:52.)*Side;
                if(GetWorld()->LineTraceSingleByChannel(Found,From,End,ECC_Visibility,Q))
                {
                    ++Blocks;What=North::Id(Found.GetActor());
                }
            }
            S.Cover[Source]=Blocks/3.f; S.Hit[Source]=What;
        }
    }
    for(int j=0;j<Listen::Sources;++j)
    {
        const auto& Def=Listen::Layout[j];
        // East bay position in centred millimetres, also used by HarborView.
        const FVector Anchor=bHarbor&&j==2?FVector(5050.,-350.,1740.)*6.4:North::World(Def.Pos);
        FVector Ray=Anchor-From;
        double D=Ray.Size()/6.4;
        double Side=FVector::DotProduct(RightAxis,Ray)/FMath::Max(Ray.Size2D(),6.4*250.);
        double Pan=Def.Width*Side;
        double GainNow=Def.Level/(1+FMath::Square(D/Def.Radius));
        if(bHarbor)
        {
            // Air remains centred, a faint exterior breeze follows the actual harbour opening.
            GainNow=0.;Pan=0.;
            if(j==1)GainNow=Night?.058:.076;
            if(j==2){GainNow=(Night?.038:.065)/(1.+FMath::Square(D/6200.));Pan=.36*Side;}
        }
        else GainNow*=Listen::State[FMath::Clamp(PreviewLight>=0?PreviewLight:Builder.DormLight,0,5)][j];
        int Path=(j>=4&&j<=6)?2:j;
        double Cover=bHarbor?0.:S.Cover[Path];
        FName HitId=S.Hit[Path];
        GainNow*=1.-.235*Cover;
        auto& P=Send.S[j];
        P.Dark=Cover*.865;
        P.L=GainNow*FMath::Sqrt(.5-.5*Pan);
        P.R=GainNow*FMath::Sqrt(.5+.5*Pan);
        if(bTrace&&Wall>=S.Probe)
            UE_LOG(LogTemp,Display,TEXT("DormSource name=%s t=%.5f wall=%.7f x=%.3f y=%.3f z=%.3f yaw=%.3f distance=%.3f pan=%.5f block=%.3f gain=%.6f hit=%s space=%d"),
                Def.Name,GetWorld()->GetTimeSeconds(),Wall,Listener.X,Listener.Y,Listener.Z,View.Yaw,D,Pan,Cover,GainNow,*HitId.ToString(),0);
    }
    if(Wall>=S.Probe)S.Probe=Wall+.15;
    Bus.Inbox.Enqueue(Send);
}
