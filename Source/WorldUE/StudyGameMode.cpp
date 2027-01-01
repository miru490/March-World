#include "StudyGameMode.h"
#include "MarchSession.h"

#include "StudyCharacter.h"
#include "RoomUI.h"
#include "StudyUnits.h"
#include "GameFramework/PhysicsVolume.h"
#include "GameFramework/WorldSettings.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "Misc/CommandLine.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

const FVector AStudyGameMode::SpawnPoint = FVector(-254, 8, 92) * StudyUnits::UUPerCm;
const FRotator AStudyGameMode::InitialView(-6, 0, 0);

AStudyGameMode::AStudyGameMode()
{
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.bStartWithTickEnabled=true;
    PrimaryActorTick.TickGroup=TG_PostPhysics;
    PlayerControllerClass=AStudyController::StaticClass();
    DefaultPawnClass = AStudyCharacter::StaticClass();
    HUDClass = AStudyHUD::StaticClass();
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Shape(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> GroundShadow(TEXT("/Engine/BasicShapes/Plane.Plane"));
    ContactShape=GroundShadow.Object;
    Cube = Shape.Object;
    Paint = Material.Object;
}

void AStudyGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    AWorldSettings* Settings = GetWorld()->GetWorldSettings();
    Settings->WorldToMeters = 100 * StudyUnits::UUPerCm;
    Settings->bGlobalGravitySet = true;
    Settings->GlobalGravityZ = StudyUnits::Gravity;
    GetWorld()->GetDefaultPhysicsVolume()->TerminalVelocity = StudyUnits::TerminalSpeed;
    UE_LOG(LogTemp, Display, TEXT("StudyUnits uuPerCm=%.0f gravity=%.2f terminal=%.2f"),
        StudyUnits::UUPerCm, GetWorld()->GetGravityZ(), GetWorld()->GetDefaultPhysicsVolume()->TerminalVelocity);
    bHarbor=GetWorld()->GetMapName().EndsWith(TEXT("SixthRoom"));
    if(bHarbor)
    {
        auto* Trip=GetWorld()->GetGameInstance<UMarchSession>();
        const bool Test=false;
        if((!Trip||!Trip->Loading||!Trip->TargetStudy)&&!Test)
        {
            ErrorMessage=TEXT("必须从已解锁的进度进入书房");
            UE_LOG(LogTemp,Error,TEXT("Unauthorized gallery load"));
            FPlatformMisc::RequestExit(false);return;
        }
    }
    if(!bHarbor && (!GetWorld()->GetMapName().EndsWith(TEXT("NorthWindow")) || !Scene.Init(GetWorld())))
    {
        ErrorMessage=TEXT("寝室登记失败，已停止加载");
        UE_LOG(LogTemp,Error,TEXT("DormInit failed, abort before opening any world"));
        FPlatformMisc::RequestExit(false);
        return;
    }
    if(bHarbor)
    {
        // WoodMesh() uses Cube in SixthRoom. Substitute the local-UV
        // blank on this room's game mode only. Deck.Start is dorm-only.
        Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Atelier/SM_Board.SM_Board"));
        TimberFinish=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Atelier/M_AmberLeaf.M_AmberLeaf"));
        ContactInk=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Atelier/M_AmberShadow.M_AmberShadow"));
        if(!Cube || !TimberFinish || !ContactShape || !ContactInk ||
           !Cube->GetBoundingBox().GetCenter().IsNearlyZero(.0001) ||
           !Cube->GetBoundingBox().GetSize().Equals(FVector(100.),.001) ||
           TimberFinish->GetFName()!=TEXT("M_AmberLeaf") || ContactInk->GetFName()!=TEXT("M_AmberShadow"))
        {
            ErrorMessage=TEXT("书房木作材质不完整");
            UE_LOG(LogTemp,Error,TEXT("Study material or UV blank not available"));
            return;
        }
        UE_LOG(LogTemp,Display,TEXT("StudyTimber finish=%s shadow=%s form=%s surfaces=1"),
               *GetNameSafe(TimberFinish),*GetNameSafe(ContactInk),*GetNameSafe(Cube));
    }
    if(!bHarbor)
    {
        if(!Scene.InstallFinish(GetWorld())){ErrorMessage=TEXT("寝室材质或灯光未备齐");FPlatformMisc::RequestExit(false);return;}
        TimberForm=LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Atelier/SM_Board.SM_Board"));
        TimberFinish=TimberForm?TimberForm->GetMaterial(0):nullptr;
        if(!TimberForm || !TimberFinish || TimberFinish->GetFName()!=TEXT("M_Ash") ||
            !TimberForm->GetBoundingBox().GetCenter().IsNearlyZero(.0001) ||
            !TimberForm->GetBoundingBox().GetSize().Equals(FVector(100.),.001))
        {
            UE_LOG(LogTemp,Error,TEXT("Atelier wood surface missing or incorrect dimensions"));
            ErrorMessage=TEXT("寝室木件材质或尺寸异常");FPlatformMisc::RequestExit(false);return;
        }
        UE_LOG(LogTemp,Display,TEXT("ArtTimber shape=%s material=%s sides=6 local=1"),*GetNameSafe(TimberForm),*GetNameSafe(TimberFinish));
        Deck.Start(GetWorld(),Cube,Paint,true);
    }
    Start = GetWorld()->SpawnActor<APlayerStart>(bHarbor?FVector(-3000,0,866)*6.4:SpawnPoint, InitialView);
    UE_LOG(LogTemp, Display, TEXT("WorldUE 0.0.13 | Study | map=%s | start=%s"), *MapName, *GetNameSafe(Start));
}

void AStudyGameMode::Tick(float Dt)
{
    Super::Tick(Dt);
    if(bHarbor)return;
    const auto* PC=GetWorld()->GetFirstPlayerController();
    if (auto* P=PC?Cast<AStudyCharacter>(PC->GetPawn()):nullptr)
    {
        if(P->Builder.Leased() && P->UI && P->UI->InWorld && !P->UI->Transition && P->UI->Page==Room::Page::Play && !GetWorld()->IsPaused())
        {
            Deck.Update(*P,Dt);
            if(P->PendingExitFrame && GFrameCounter>=P->PendingExitFrame)
            {
                UE_LOG(LogTemp,Display,TEXT("CloseBoundary postPhysics=1 frame=%llu loose=%d wall=%.9f"),
                       GFrameCounter,P->Builder.LooseId,FPlatformTime::Seconds());
                P->ResolveExit();
            }
        }
    }
}

AActor* AStudyGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
    return Start ? Start.Get() : Super::ChoosePlayerStart_Implementation(Player);
}

void AStudyHUD::DrawHUD()
{
    Super::DrawHUD();
    const AStudyCharacter* Player = Cast<AStudyCharacter>(GetOwningPawn());
    if (!Canvas || !Player)
    {
        return;
    }

    if(auto* Session=GetWorld()->GetGameInstance<UMarchSession>();Session&&Player->Builder.LockedQA())
    {
        if(!Session->Recorder)Session->BeginEvidence(Session->Folder);
        Session->EvidenceTick();
    }
    if(Player->UI)Player->UI->Paint(*this,Canvas);
}
