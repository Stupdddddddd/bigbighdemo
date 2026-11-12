#include "SamuraiValidationDriver.h"
#include "SamuraiCharacter.h"
#include "SamuraiCameraComponent.h"
#include "SamuraiAnimInstance.h"
#include "SamuraiFocusTarget.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Camera/CameraTypes.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"

ASamuraiValidationDriver::ASamuraiValidationDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    Floor = CreateDefaultSubobject<UBoxComponent>(TEXT("ValidationFloor"));
    SetRootComponent(Floor);
    // The analytic collider also avoids any render-mesh/derived-data dependency
    // in NullRHI fixed-step runs.
    Floor->InitBoxExtent(FVector(5000.f, 5000.f, 50.f));
    Floor->SetMobility(EComponentMobility::Movable);
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Floor->SetGenerateOverlapEvents(false);
    Floor->SetCanEverAffectNavigation(false);
}

void ASamuraiValidationDriver::Check(bool bCondition, const FString& Message)
{
    if (!bCondition) ++Failures;
    Results.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"), bCondition ? TEXT("true") : TEXT("false"), *Message));
    UE_LOG(LogTemp, Display, TEXT("Samurai3C CHECK %s: %s"), bCondition ? TEXT("PASS") : TEXT("FAIL"), *Message);
}

void ASamuraiValidationDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bFinished) return;
    if (!Character.IsValid())
    {
        APlayerController* PC = GetWorld()->GetFirstPlayerController();
        ASamuraiCharacter* Pawn = PC ? Cast<ASamuraiCharacter>(PC->GetPawn()) : nullptr;
        if (!Pawn)
        {
            Elapsed += DeltaSeconds;
            if (Elapsed > 15.f) { Check(false, TEXT("Samurai pawn spawned")); Finish(); }
            return;
        }
        Character = Pawn;
        UE_LOG(LogTemp, Display, TEXT("Samurai3C fixture setup: pawn=%s previousBase=%s floor=%s"),
            *Pawn->GetActorLocation().ToString(), *GetNameSafe(Pawn->GetMovementBaseObject()), *GetActorLocation().ToString());
        // This is an isolated fixture teleport, not gameplay movement. Detach
        // the previous base so UpdateBasedMovement cannot apply another offset.
        Pawn->SetBase(static_cast<UPrimitiveComponent*>(nullptr));
        Pawn->SetActorLocationAndRotation(FVector(0,-15000,96), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
        Pawn->GetCharacterMovement()->StopMovementImmediately();
        Pawn->GetCharacterMovement()->bForceNextFloorCheck = true;
        Pawn->SamuraiCamera->ResetCamera();
        Check(Pawn->GetMesh()->GetSkeletalMeshAsset() != nullptr, TEXT("GhostSamurai mesh loaded"));
        Check(Cast<USamuraiAnimInstance>(Pawn->GetMesh()->GetAnimInstance()) != nullptr, TEXT("Native locomotion graph instantiated"));
        Elapsed = 0.f;
    }
    ASamuraiCharacter* Pawn = Character.Get();
    Elapsed += DeltaSeconds;
    ++Samples;
    PeakSpeed = FMath::Max(PeakSpeed, Pawn->GetVelocity().Size2D());
    const FVector Pelvis = Pawn->GetMesh()->GetBoneLocation(TEXT("pelvis"), EBoneSpaces::ComponentSpace);
    if (Phase >= 1 && Phase <= 4) MaximumPelvisChange = FMath::Max(MaximumPelvisChange, FVector::Distance(Pelvis, InitialPelvis));
    if (Phase == 5) PeakJumpZ = FMath::Max(PeakJumpZ, Pawn->GetActorLocation().Z);

    if (Phase < 0 && Elapsed > 1.5f)
    {
        FHitResult FixtureHit;
        const FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SamuraiValidationFloor), false, Pawn);
        const bool bHitFixture = GetWorld()->LineTraceSingleByChannel(
            FixtureHit, FVector(0.f,-15000.f,300.f), FVector(0.f,-15000.f,-100.f),
            ECC_Visibility, QueryParams);
        const bool bFixtureReady = Floor->IsPhysicsStateCreated() && bHitFixture
            && FixtureHit.GetComponent() == Floor && FixtureHit.ImpactNormal.Z > 0.99f
            && FMath::Abs(FixtureHit.ImpactPoint.Z) < 0.5f;
        Check(bFixtureReady, TEXT("Isolated floor has a registered collider at Z=0"));
        UE_LOG(LogTemp, Display, TEXT("Samurai3C fixture: physics=%d hit=%s hitZ=%.3f pawn=%s velocity=%s movementMode=%d base=%s"),
            Floor->IsPhysicsStateCreated(), *GetNameSafe(FixtureHit.GetComponent()), FixtureHit.ImpactPoint.Z,
            *Pawn->GetActorLocation().ToString(), *Pawn->GetVelocity().ToString(),
            static_cast<int32>(Pawn->GetCharacterMovement()->MovementMode), *GetNameSafe(Pawn->GetMovementBaseObject()));
        Check(Pawn->GetCharacterMovement()->IsMovingOnGround(), TEXT("Capsule settles on collision floor"));
        InitialPelvis = Pelvis;
        Phase = 0; Elapsed = 0.f;
    }
    else if (Phase == 0 && Elapsed > 0.2f)
    {
        Pawn->SetMovementInput(FVector2D(0,1));
        PhaseStart = Pawn->GetActorLocation();
        PeakSpeed = 0.f; Phase = 1; Elapsed = 0.f;
    }
    else if (Phase == 1 && Elapsed > 1.f)
    {
        Check(PeakSpeed > Pawn->RunSpeed * 0.95f && PeakSpeed < Pawn->RunSpeed * 1.05f, TEXT("Run reaches calibrated animation speed"));
        Check(FVector::Dist2D(PhaseStart, Pawn->GetActorLocation()) > 380.f, TEXT("Run produces capsule displacement"));
        Pawn->SetMovementInput(FVector2D::ZeroVector);
        Phase = 2; Elapsed = 0.f;
    }
    else if (Phase == 2 && Elapsed > 0.25f)
    {
        Check(Pawn->GetVelocity().Size2D() < 5.f, TEXT("Release brakes within 250ms"));
        Pawn->SetSprintHeld(true); Pawn->SetMovementInput(FVector2D(0,1));
        PeakSpeed = 0.f; Phase = 3; Elapsed = 0.f;
    }
    else if (Phase == 3 && Elapsed > 1.f)
    {
        Check(PeakSpeed > Pawn->SprintSpeed * 0.95f, TEXT("Sprint reaches calibrated speed"));
        Pawn->SetSprintHeld(false); Pawn->SetMovementInput(FVector2D(0,-1));
        PhaseStart = Pawn->GetActorLocation();
        Phase = 4; Elapsed = 0.f;
    }
    else if (Phase == 4 && Elapsed > 0.7f)
    {
        Check(Pawn->GetVelocity().X < -Pawn->RunSpeed * 0.8f, TEXT("Rapid reversal changes travel direction"));
        Check(MaximumPelvisChange > 0.5f, TEXT("GhostSamurai animation evaluates changing poses"));
        Pawn->SetMovementInput(FVector2D::ZeroVector);
        Pawn->Jump();
        PhaseStart = Pawn->GetActorLocation(); PeakJumpZ = PhaseStart.Z;
        Phase = 5; Elapsed = 0.f;
    }
    else if (Phase == 5)
    {
        if (Elapsed > 0.12f) Pawn->StopJumping();
        if (Elapsed > 1.4f)
        {
            Check(PeakJumpZ > PhaseStart.Z + 65.f, TEXT("Jump achieves visible height"));
            Check(Pawn->GetCharacterMovement()->IsMovingOnGround(), TEXT("Jump returns to grounded locomotion"));
            ASamuraiFocusTarget* Target = GetWorld()->SpawnActor<ASamuraiFocusTarget>(Pawn->GetActorLocation()+FVector(550,0,-92), FRotator::ZeroRotator);
            FocusTarget = Target;
            Pawn->SamuraiCamera->SetFocusTarget(Target);
            Pawn->SetMovementInput(FVector2D(1,0));
            Phase = 6; Elapsed = 0.f;
        }
    }
    else if (Phase == 6 && Elapsed > 0.9f)
    {
        Check(Pawn->IsFocusMoving(), TEXT("Focus switches character into directional strafe"));
        FMinimalViewInfo View;
        Pawn->SamuraiCamera->GetCameraView(0.f, View);
        Check(!View.Location.ContainsNaN() && !View.Rotation.ContainsNaN() && View.FOV > 30.f && View.FOV < 120.f, TEXT("Focus camera outputs a finite bounded view"));
        Pawn->SetMovementInput(FVector2D::ZeroVector);
        FocusTarget->Destroy();
        Phase = 7; Elapsed = 0.f;
    }
    else if (Phase == 7 && Elapsed > 0.5f)
    {
        Check(!Pawn->IsFocusMoving(), TEXT("Destroyed focus target safely releases movement"));
        Pawn->SetMovementInput(FVector2D(0, 0.12f));
        PhaseStart = Pawn->GetActorLocation();
        PeakSpeed = 0.f; Phase = 8; Elapsed = 0.f;
    }
    else if (Phase == 8 && Elapsed > 1.2f)
    {
        Check(PeakSpeed > 40.f && PeakSpeed < 85.f, TEXT("Low analog input preserves a slow continuous gait"));
        const float Distance = FVector::Dist2D(PhaseStart, Pawn->GetActorLocation());
        Check(Distance > 45.f && Distance < 95.f, TEXT("Low analog movement avoids a full-speed minimum"));
        Pawn->SetMovementInput(FVector2D::ZeroVector);
        Finish();
    }
}

void ASamuraiValidationDriver::Finish()
{
    bFinished = true;
    int32 FPS = 60;
    FParse::Value(FCommandLine::Get(), TEXT("Samurai3CTestFPS="), FPS);
    const FString Directory = FPaths::ProjectSavedDir()/TEXT("Codex3C");
    IFileManager::Get().MakeDirectory(*Directory, true);
    const FString Json = FString::Printf(TEXT("{\"fps\":%d,\"samples\":%d,\"failures\":%d,\"checks\":[%s]}"), FPS, Samples, Failures, *FString::Join(Results, TEXT(",")));
    FFileHelper::SaveStringToFile(Json, *(Directory/FString::Printf(TEXT("runtime-validation-%d.json"),FPS)));
    UE_LOG(LogTemp, Display, TEXT("Samurai3C VALIDATION COMPLETE: %d failures, %d samples"), Failures, Samples);
    FPlatformMisc::RequestExitWithStatus(false, Failures == 0 ? 0 : 1);
}
