#include "SamuraiGameMode.h"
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
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Engine/World.h"

ASamuraiGameMode::ASamuraiGameMode()
{
    DefaultPawnClass = ASamuraiCharacter::StaticClass();
    PlayerControllerClass = APlayerController::StaticClass();
    HUDClass = ASamuraiHUD::StaticClass();
}

void ASamuraiGameMode::BeginPlay()
{
    Super::BeginPlay();
#if !UE_BUILD_SHIPPING
    if (FParse::Param(FCommandLine::Get(), TEXT("SamuraiAirborneValidate")))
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
