#include "SamuraiGameMode.h"
#include "SamuraiBattleResultWidget.h"
#include "SamuraiCameraComponent.h"
#include "Combat/SamuraiCombatComponent.h"
#include "Combat/SamuraiCombatAttributeSet.h"
#include "Enemy/SamuraiEnemyCharacter.h"
#include "Kismet/GameplayStatics.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "SamuraiCharacter.h"
#include "SamuraiHUD.h"
#include "SamuraiValidationDriver.h"
#include "SamuraiShowcaseDriver.h"
#include "SamuraiCameraTrackingDriver.h"
#include "Combat/SamuraiCombatValidationDriver.h"
#include "Combat/SamuraiActionValidationDriver.h"
#include "Combat/SamuraiSkillValidationDriver.h"
#include "Combat/SamuraiGuardValidationDriver.h"
#include "Combat/SamuraiAirborneValidationDriver.h"
#include "Enemy/SamuraiEnemyValidationDriver.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/World.h"

ASamuraiGameMode::ASamuraiGameMode()
{
    PrimaryActorTick.bCanEverTick = true;
    DefaultPawnClass = ASamuraiCharacter::StaticClass();
    PlayerControllerClass = APlayerController::StaticClass();
    HUDClass = ASamuraiHUD::StaticClass();
}

void ASamuraiGameMode::NotifyCombatDeath(AActor* Victim)
{
    if (!bEnableBattleResults || bBattleResolved || !IsValid(Victim)) return;
    // Resolve on the next frame so simultaneous lethal contacts deterministically
    // produce defeat instead of depending on actor tick order.
    GetWorldTimerManager().SetTimerForNextTick(this,&ASamuraiGameMode::ResolveBattle);
}

void ASamuraiGameMode::ResolveBattle()
{
    if (!bEnableBattleResults || bBattleResolved) return;
    ASamuraiCharacter* Player=Cast<ASamuraiCharacter>(UGameplayStatics::GetPlayerPawn(this,0));
    APlayerController* PC=UGameplayStatics::GetPlayerController(this,0);
    if (!Player || !PC) return;
    const bool Dead=Player->CombatAttributes->GetHealth()<=0.f;
    bool HasEnemy=false,LivingEnemy=false;
    for (TActorIterator<ASamuraiEnemyCharacter> It(GetWorld());It;++It) { HasEnemy=true;LivingEnemy|=!It->IsDead(); }
    if (!Dead && (!HasEnemy || LivingEnemy)) return;
    bBattleResolved=true;bPlayerWon=!Dead;ResolvedAt=GetWorld()->GetRealTimeSeconds();
    for (TActorIterator<ASamuraiEnemyCharacter> It(GetWorld());It;++It) if (!It->IsDead()) It->SetAIEnabled(false);
    Player->Combat->ReleaseAction(ESamuraiActionId::Block);
    Player->Combat->CancelCurrentAction();
    Player->SetMovementInput(FVector2D::ZeroVector);Player->ConsumeMovementInputVector();
    PC->SetIgnoreMoveInput(true);PC->SetIgnoreLookInput(true);
    PC->SetInputMode(FInputModeUIOnly());
}

void ASamuraiGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!bBattleResolved || bRestarting) return;
    ASamuraiCharacter* Player=Cast<ASamuraiCharacter>(UGameplayStatics::GetPlayerPawn(this,0));
    APlayerController* PC=UGameplayStatics::GetPlayerController(this,0);
    if (!Player || !PC) return;
    const float Age=static_cast<float>(GetWorld()->GetRealTimeSeconds()-ResolvedAt);
    auto& PP=Player->SamuraiCamera->PostProcessSettings;
    PP.bOverride_ColorSaturation=true;
    const float Saturation=1.f-FMath::SmoothStep(0.f,.4f,Age);
    PP.ColorSaturation=FVector4(Saturation,Saturation,Saturation,1.f);
    Player->SamuraiCamera->PostProcessBlendWeight=1.f;
    if (!ResultWidget && Age>=.55f)
    {
        ResultWidget=CreateWidget<USamuraiBattleResultWidget>(PC);
        ResultWidget->bVictory=bPlayerWon;
        ResultWidget->SetIsFocusable(true);
        ResultWidget->AddToViewport(100);
        PC->bShowMouseCursor=true;
        FInputModeUIOnly Input;Input.SetWidgetToFocus(ResultWidget->TakeWidget());
        Input.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);PC->SetInputMode(Input);
    }
}

void ASamuraiGameMode::RestartBattle()
{
    if (!bBattleResolved || bRestarting) return;
    bRestarting=true;
    if (ResultWidget) ResultWidget->RemoveFromParent();
    if (APlayerController* PC=UGameplayStatics::GetPlayerController(this,0))
    {
        PC->bShowMouseCursor=false;PC->ResetIgnoreMoveInput();PC->ResetIgnoreLookInput();PC->SetInputMode(FInputModeGameOnly());
    }
    UGameplayStatics::SetGlobalTimeDilation(this,1.f);
    UGameplayStatics::OpenLevel(this,FName(*UGameplayStatics::GetCurrentLevelName(this,true)));
}

void ASamuraiGameMode::BeginPlay()
{
    Super::BeginPlay();
#if !UE_BUILD_SHIPPING
    if (FParse::Param(FCommandLine::Get(), TEXT("SamuraiEnemyValidate")))
    {
        FActorSpawnParameters Parameters;
        Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GetWorld()->SpawnActor<ASamuraiEnemyValidationDriver>(FVector(0.f,-75000.f,-50.f), FRotator::ZeroRotator, Parameters);
    }
    else if (FParse::Param(FCommandLine::Get(), TEXT("SamuraiAirborneValidate")))
    {
        FActorSpawnParameters Parameters;
        Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GetWorld()->SpawnActor<ASamuraiAirborneValidationDriver>(FVector(0.f,-65000.f,0.f), FRotator::ZeroRotator, Parameters);
    }
    else if (FParse::Param(FCommandLine::Get(), TEXT("SamuraiGuardValidate")))
    {
        FActorSpawnParameters Parameters;
        Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GetWorld()->SpawnActor<ASamuraiGuardValidationDriver>(FVector(0.f,-65000.f,-50.f), FRotator::ZeroRotator, Parameters);
    }
    else if (FParse::Param(FCommandLine::Get(), TEXT("SamuraiSkillValidate")))
    {
        FActorSpawnParameters Parameters;
        Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GetWorld()->SpawnActor<ASamuraiSkillValidationDriver>(FVector(0.f,-55000.f,-50.f), FRotator::ZeroRotator, Parameters);
    }
    else if (FParse::Param(FCommandLine::Get(), TEXT("SamuraiActionValidate")))
    {
        FActorSpawnParameters Parameters;
        Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GetWorld()->SpawnActor<ASamuraiActionValidationDriver>(FVector(0.f,-45000.f,-50.f), FRotator::ZeroRotator, Parameters);
    }
    else if (FParse::Param(FCommandLine::Get(), TEXT("SamuraiCombatValidate")))
    {
        FActorSpawnParameters Parameters;
        Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GetWorld()->SpawnActor<ASamuraiCombatValidationDriver>(FVector(0.f,-35000.f,-50.f), FRotator::ZeroRotator, Parameters);
    }
    else if (FParse::Param(FCommandLine::Get(), TEXT("Samurai3CValidate")))
    {
        // Create the fixture at its final location. Spawning a broad floor at
        // origin can base the player on it before the driver's first tick.
        FActorSpawnParameters Parameters;
        Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GetWorld()->SpawnActor<ASamuraiValidationDriver>(FVector(0.f,-15000.f,-50.f), FRotator::ZeroRotator, Parameters);
    }
    else if (FParse::Param(FCommandLine::Get(), TEXT("SamuraiCameraTrackValidate")))
    {
        FActorSpawnParameters Parameters;
        Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        GetWorld()->SpawnActor<ASamuraiCameraTrackingDriver>(FVector(0.f,-25000.f,-50.f), FRotator::ZeroRotator, Parameters);
    }
    else if (FParse::Param(FCommandLine::Get(), TEXT("Samurai3CShowcase")))
        GetWorld()->SpawnActor<ASamuraiShowcaseDriver>();
#endif
}
