#include "SamuraiShowcaseDriver.h"

#include "SamuraiCameraComponent.h"
#include "SamuraiCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedActionKeyMapping.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace SamuraiShowcase
{
    static const TCHAR* Names[] = {TEXT("idle"), TEXT("walk"), TEXT("run"), TEXT("sprint"), TEXT("jump"), TEXT("focus"), TEXT("strafe"), TEXT("recenter"), TEXT("wall"), TEXT("released")};
    static const float Duration[] = {6.1f, 1.0f, 1.0f, 0.75f, 1.3f, 1.0f, 0.9f, 1.0f, 1.3f, 1.35f};
    static const float CaptureAt[] = {5.8f, 0.65f, 0.55f, 0.45f, 0.32f, 0.7f, 0.65f, 0.85f, 1.05f, 1.2f};
}

ASamuraiShowcaseDriver::ASamuraiShowcaseDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
}

void ASamuraiShowcaseDriver::Check(bool bPass, const FString& Message)
{
    if (!bPass) { ++Failures; }
    Checks.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"), bPass ? TEXT("true") : TEXT("false"), *Message));
    UE_LOG(LogTemp, Display, TEXT("Samurai3C SHOWCASE %s: %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Message);
}

bool ASamuraiShowcaseDriver::ConnectInput()
{
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Pawn = PC ? Cast<ASamuraiCharacter>(PC->GetPawn()) : nullptr;
    UEnhancedPlayerInput* PlayerInput = PC ? Cast<UEnhancedPlayerInput>(PC->PlayerInput) : nullptr;
    ULocalPlayer* LocalPlayer = PC ? PC->GetLocalPlayer() : nullptr;
    UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
    if (!Pawn || !PlayerInput || !Subsystem || PlayerInput->GetEnhancedActionMappingsView().IsEmpty()) { return false; }

    const TPair<FName, FKey> Keys[] = {
        {TEXT("Move"), EKeys::W}, {TEXT("MouseLook"), EKeys::Mouse2D}, {TEXT("Sprint"), EKeys::LeftShift},
        {TEXT("Walk"), EKeys::LeftControl}, {TEXT("Jump"), EKeys::SpaceBar}, {TEXT("Focus"), EKeys::MiddleMouseButton},
        {TEXT("Recenter"), EKeys::R}, {TEXT("Debug"), EKeys::F1}
    };
    for (const TPair<FName, FKey>& Key : Keys)
    {
        for (const FEnhancedActionKeyMapping& Mapping : PlayerInput->GetEnhancedActionMappingsView())
        {
            if (Mapping.Key == Key.Value && Mapping.Action) { Actions.Add(Key.Key, Mapping.Action.Get()); break; }
        }
    }
    if (Actions.Num() != UE_ARRAY_COUNT(Keys)) { return false; }
    Character = Pawn;
    Controller = PC;
    InputSubsystem = Subsystem;
    StartLocation = Pawn->GetActorLocation();
    StartRotation = Pawn->GetActorRotation();
    PhaseStartLocation = StartLocation;
    PhaseStartYaw = Pawn->SamuraiCamera->GetViewYaw();
    CaptureDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Codex3C/Captures"));
    IFileManager::Get().MakeDirectory(*CaptureDirectory, true);
    ScreenshotHandle = FScreenshotRequest::OnScreenshotRequestProcessed().AddUObject(this, &ASamuraiShowcaseDriver::OnScreenshotProcessed);
    Check(true, TEXT("EnhancedPlayerInput and all 8 actions discovered from active key mappings"));
    UE_LOG(LogTemp, Display, TEXT("Samurai3C SHOWCASE capture directory: %s"), *CaptureDirectory);
    bConnected = true;
    return true;
}

void ASamuraiShowcaseDriver::Inject(FName Name, const FInputActionValue& Value)
{
    if (!InputSubsystem.IsValid()) { return; }
    const TWeakObjectPtr<const UInputAction>* Found = Actions.Find(Name);
    if (Found && Found->IsValid()) { InputSubsystem->InjectInputForAction(Found->Get(), Value, {}, {}); }
}

void ASamuraiShowcaseDriver::ResetToStart()
{
    ASamuraiCharacter* Pawn = Character.Get();
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Pawn->SetActorLocationAndRotation(StartLocation, StartRotation, false, nullptr, ETeleportType::TeleportPhysics);
    Controller->SetControlRotation(StartRotation);
    Pawn->SamuraiCamera->ResetCamera();
}

void ASamuraiShowcaseDriver::EnterPhase(int32 NewPhase)
{
    Phase = NewPhase;
    PhaseElapsed = 0.f;
    bPhaseStarted = true;
    bPhaseCaptured = false;
    bPhaseValidated = false;
    // Only restore the initial pose/location. Never move targets or mutate the test map.
    if ((Phase >= 2 && Phase <= 5) || Phase == 8) { ResetToStart(); }
    PhaseStartLocation = Character->GetActorLocation();
    PhaseStartYaw = Character->SamuraiCamera->GetViewYaw();
    UE_LOG(LogTemp, Display, TEXT("Samurai3C SHOWCASE stage: %s"), SamuraiShowcase::Names[Phase]);
}

void ASamuraiShowcaseDriver::InjectPhaseInput(float DeltaSeconds)
{
    FVector2D Move = FVector2D::ZeroVector;
    FVector2D Mouse = FVector2D::ZeroVector;
    bool bSprint = false, bWalk = false, bJump = false, bFocus = false, bRecenter = false;
    switch (Phase)
    {
        case 1: Move = FVector2D(0.f, 1.f); bWalk = bPhaseStarted; break;
        case 2: Move = FVector2D(0.f, 1.f); bWalk = bPhaseStarted; break;
        case 3: Move = FVector2D(0.f, 1.f); bSprint = true; break;
        case 4: Move = FVector2D(0.f, 0.3f); bJump = PhaseElapsed < 0.12f; break;
        case 5: bFocus = bPhaseStarted; break;
        case 6:
            Move = FVector2D(1.f, 0.f);
            if (PhaseElapsed < 0.4f) { Mouse.X = 60.f * DeltaSeconds / FMath::Max(0.01f, Character->MouseSensitivity); }
            break;
        case 7: bRecenter = bPhaseStarted; break;
        case 8: Move = FVector2D(0.7071068f, -0.7071068f); break;
        case 9:
            // Walk away from the wall through normal input; do not reset the camera to fake recovery.
            if (PhaseElapsed < 0.7f) { Move = FVector2D(0.f, 1.f); }
            break;
        default: break;
    }
    // Inject through Enhanced Input, including zero/release frames. No direct gameplay setters are used.
    Inject(TEXT("Move"), FInputActionValue(Move));
    Inject(TEXT("MouseLook"), FInputActionValue(Mouse));
    Inject(TEXT("Sprint"), FInputActionValue(bSprint));
    Inject(TEXT("Walk"), FInputActionValue(bWalk));
    Inject(TEXT("Jump"), FInputActionValue(bJump));
    Inject(TEXT("Focus"), FInputActionValue(bFocus));
    Inject(TEXT("Recenter"), FInputActionValue(bRecenter));
    Inject(TEXT("Debug"), FInputActionValue(false));
    bPhaseStarted = false;
}

void ASamuraiShowcaseDriver::ValidatePhase()
{
    const ASamuraiCharacter* Pawn = Character.Get();
    const float Speed = Pawn->GetVelocity().Size2D();
    const UCharacterMovementComponent* Movement = Pawn->GetCharacterMovement();
    switch (Phase)
    {
        case 0:
            Check(Speed < 5.f, TEXT("Idle settles with no injected movement"));
            Check(!Pawn->SamuraiCamera->bAutoRecenterWhileSprinting, TEXT("Automatic sprint recenter is disabled to avoid camera-relative steering feedback"));
            break;
        case 1:
            Check(Pawn->bWalkToggled && Pawn->MoveInput.Y > 0.9f && Speed > 150.f && Speed < 260.f, TEXT("Walk action and move action callbacks produce walk gait"));
            break;
        case 2:
            Check(!Pawn->bWalkToggled && Pawn->MoveInput.Y > 0.9f && Speed > Pawn->RunSpeed * 0.85f, TEXT("Run action callbacks drive capsule at run speed"));
            break;
        case 3:
            Check(Pawn->bSprintHeld && Pawn->MoveInput.Y > 0.9f && Speed > Pawn->SprintSpeed * 0.8f, TEXT("Sprint Started callback enables sprint and acceleration"));
            break;
        case 4:
            Check(Movement->IsFalling() && Pawn->GetActorLocation().Z > StartLocation.Z + 50.f, TEXT("Jump Started callback produces airborne motion"));
            Check(!Pawn->bSprintHeld, TEXT("Sprint Completed callback clears held state"));
            break;
        case 5: Check(Pawn->SamuraiCamera->GetFocusTarget() != nullptr, TEXT("Focus Started callback acquires a visible playground target")); break;
        case 6:
            Check(Pawn->MoveInput.X > 0.9f && Pawn->IsFocusMoving() && FVector::Dist2D(PhaseStartLocation, Pawn->GetActorLocation()) > 120.f,
                TEXT("Focused directional movement is reached through Enhanced Input"));
            Check(FMath::Abs(FMath::FindDeltaAngleDegrees(PhaseStartYaw, Pawn->SamuraiCamera->GetViewYaw())) > 8.f, TEXT("MouseLook callback rotates the live camera"));
            break;
        case 7:
        {
            const FVector Delta = Pawn->SamuraiCamera->GetFocusPoint() - Pawn->GetActorLocation();
            Check(FMath::Abs(FMath::FindDeltaAngleDegrees(Pawn->SamuraiCamera->GetViewYaw(), Delta.Rotation().Yaw)) < 12.f,
                TEXT("Recenter callback aligns focus view without invalid rotation"));
            break;
        }
        case 8:
            Check(Pawn->SamuraiCamera->bCameraObstructed && Pawn->SamuraiCamera->CurrentArmLength < Pawn->SamuraiCamera->FollowDistance - 25.f,
                TEXT("Real playground wall contracts camera after movement input"));
            Check(Pawn->SamuraiCamera->bCharacterHiddenForCamera && Pawn->GetMesh()->bOwnerNoSee && Pawn->GetMesh()->bCastHiddenShadow,
                TEXT("Close wall camera hides the owner mesh while preserving its shadow"));
            Check(Pawn->WeaponMesh && Pawn->WeaponMesh->bOwnerNoSee && Pawn->WeaponMesh->bCastHiddenShadow,
                TEXT("Close wall camera also hides the equipped katana while preserving its shadow"));
            break;
        case 9:
            Check(Pawn->MoveInput.IsNearlyZero() && !Pawn->bSprintHeld && Speed < 5.f, TEXT("Zero injection issues release callbacks and returns to idle"));
            Check(!Pawn->SamuraiCamera->bCharacterHiddenForCamera && !Pawn->GetMesh()->bOwnerNoSee && Pawn->SamuraiCamera->CameraBodyDistance >= Pawn->SamuraiCamera->CharacterRestoreDistance,
                TEXT("Moving away restores the owner mesh beyond the hysteresis threshold"));
            Check(Pawn->WeaponMesh && !Pawn->WeaponMesh->bOwnerNoSee,
                TEXT("Moving away restores the equipped katana with the character"));
            break;
        default: break;
    }
    bPhaseValidated = true;
}

void ASamuraiShowcaseDriver::Capture(const FString& Name)
{
    if (bCapturePending || FScreenshotRequest::IsScreenshotRequested()) { return; }
    const ASamuraiCharacter* Pawn = Character.Get();
    const FVector Position = Pawn->GetActorLocation();
    PendingCapturePath = CaptureDirectory / (Name + TEXT(".png"));
    // These are deterministic test-owned outputs; clear a stale image so a failed capture cannot pass.
    IFileManager::Get().Delete(*PendingCapturePath, false, true, true);
    Snapshots.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"image\":\"%s.png\",\"time\":%.3f,\"position\":[%.3f,%.3f,%.3f],\"speed\":%.3f,\"move\":[%.3f,%.3f],\"sprint\":%s,\"focus\":%s,\"camera_yaw\":%.3f,\"camera_arm\":%.3f}"),
        *Name, *Name, TotalElapsed, Position.X, Position.Y, Position.Z, Pawn->GetVelocity().Size2D(), Pawn->MoveInput.X, Pawn->MoveInput.Y,
        Pawn->bSprintHeld ? TEXT("true") : TEXT("false"), Pawn->SamuraiCamera->GetFocusTarget() ? TEXT("true") : TEXT("false"),
        Pawn->SamuraiCamera->GetViewYaw(), Pawn->SamuraiCamera->CurrentArmLength));
    bCapturePending = true;
    bPhaseCaptured = true;
    CaptureWait = 0.f;
    FScreenshotRequest::RequestScreenshot(PendingCapturePath, true, false, false, FIntRect(), true);
    UE_LOG(LogTemp, Display, TEXT("Samurai3C SHOWCASE screenshot requested: %s"), *PendingCapturePath);
}

void ASamuraiShowcaseDriver::OnScreenshotProcessed()
{
    if (!bCapturePending) { return; }
    const bool bFileExists = IFileManager::Get().FileSize(*PendingCapturePath) > 1024;
    Check(bFileExists, FString::Printf(TEXT("Rendered screenshot saved: %s"), *FPaths::GetCleanFilename(PendingCapturePath)));
    if (bFileExists) { ++CapturesCompleted; }
    bCapturePending = false;
}

void ASamuraiShowcaseDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bFinished) { return; }
    TotalElapsed += DeltaSeconds;
    if (!bConnected && !ConnectInput())
    {
        if (TotalElapsed > 10.f) { Check(false, TEXT("Input subsystem and mapping initialization timed out")); Finish(); }
        return;
    }
    if (!Character.IsValid() || !Controller.IsValid()) { Check(false, TEXT("Showcase pawn and controller remain valid")); Finish(); return; }
    PhaseElapsed += DeltaSeconds;
    InjectPhaseInput(DeltaSeconds);
    if (bCapturePending)
    {
        CaptureWait += DeltaSeconds;
        if (CaptureWait > 3.f)
        {
            Check(false, TEXT("Screenshot processing timed out"));
            bCapturePending = false;
        }
    }
    if (PhaseElapsed >= SamuraiShowcase::CaptureAt[Phase])
    {
        if (!bPhaseValidated) { ValidatePhase(); }
        if (!bPhaseCaptured && Phase != 7 && Phase != 9) { Capture(SamuraiShowcase::Names[Phase]); }
    }
    if (PhaseElapsed >= SamuraiShowcase::Duration[Phase] && !bCapturePending)
    {
        if (Phase == 9) { Finish(); }
        else { EnterPhase(Phase + 1); }
    }
    if (!bFinished && TotalElapsed > 20.f) { Check(false, TEXT("Showcase exceeded 20 seconds")); Finish(); }
}

void ASamuraiShowcaseDriver::Finish()
{
    if (bFinished) { return; }
    bFinished = true;
    Check(CapturesCompleted == 8, TEXT("All 8 rendered captures completed"));
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("Codex3C");
    IFileManager::Get().MakeDirectory(*Directory, true);
    const FString Json = FString::Printf(TEXT("{\"input_path\":\"active_key_mapping_to_EnhancedInput_InjectInputForAction_to_character_callbacks\",\"seconds\":%.3f,\"captures\":%d,\"failures\":%d,\"checks\":[%s],\"snapshots\":[%s]}"),
        TotalElapsed, CapturesCompleted, Failures, *FString::Join(Checks, TEXT(",")), *FString::Join(Snapshots, TEXT(",")));
    FFileHelper::SaveStringToFile(Json, *(Directory / TEXT("showcase-validation.json")));
    UE_LOG(LogTemp, Display, TEXT("Samurai3C SHOWCASE COMPLETE: %d failures, %d screenshots, %.2f seconds"), Failures, CapturesCompleted, TotalElapsed);
    FPlatformMisc::RequestExitWithStatus(false, Failures == 0 ? 0 : 1);
}

void ASamuraiShowcaseDriver::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    FScreenshotRequest::OnScreenshotRequestProcessed().Remove(ScreenshotHandle);
    Super::EndPlay(EndPlayReason);
}
