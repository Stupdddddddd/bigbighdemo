#include "SamuraiCameraTrackingDriver.h"

#include "SamuraiCameraComponent.h"
#include "SamuraiCharacter.h"
#include "SamuraiFocusTarget.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/ConstructorHelpers.h"
#include "UnrealClient.h"

namespace SamuraiCameraTracking
{
    enum EPhase { Warmup, Acquire, Orbit, Elevate, Manual, Resume, Switch, NearAcquire, Crossing, Release };
    static const TCHAR* Names[] = {TEXT("warmup"), TEXT("acquire"), TEXT("orbit"), TEXT("elevate"), TEXT("manual"), TEXT("resume"), TEXT("switch"), TEXT("near_acquire"), TEXT("crossing"), TEXT("release")};
    static const float Durations[] = {1.5f, 1.8f, 2.f, 1.3f, 0.6f, 1.5f, 1.8f, 1.5f, 0.9f, 0.8f};
    static float AngleError(float A, float B) { return FMath::Abs(FMath::FindDeltaAngleDegrees(A, B)); }
}

ASamuraiCameraTrackingDriver::ASamuraiCameraTrackingDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    Floor = CreateDefaultSubobject<UBoxComponent>(TEXT("CameraTrackingFloor"));
    SetRootComponent(Floor);
    Floor->InitBoxExtent(FVector(5000.f, 5000.f, 50.f));
    Floor->SetMobility(EComponentMobility::Movable);
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Floor->SetGenerateOverlapEvents(false);
    Floor->SetCanEverAffectNavigation(false);

    // The box supplies synchronous physics; this optional mesh only makes captures readable.
    VisualFloor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CameraTrackingFloorVisual"));
    VisualFloor->SetupAttachment(Floor);
    VisualFloor->SetRelativeScale3D(FVector(100.f, 100.f, 1.f));
    VisualFloor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    VisualFloor->SetCanEverAffectNavigation(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (Cube.Succeeded()) { VisualFloor->SetStaticMesh(Cube.Object); }
}

bool ASamuraiCameraTrackingDriver::Connect()
{
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Pawn = PC ? Cast<ASamuraiCharacter>(PC->GetPawn()) : nullptr;
    if (!Pawn || !Pawn->SamuraiCamera) { return false; }
    Character = Pawn;
    ArenaOrigin = GetActorLocation() + FVector(0.f, 0.f, 50.f);
    Pawn->SetBase(static_cast<UPrimitiveComponent*>(nullptr));
    Pawn->SetActorLocationAndRotation(ArenaOrigin + FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
    Pawn->GetCharacterMovement()->StopMovementImmediately();
    Pawn->GetCharacterMovement()->bForceNextFloorCheck = true;
    Pawn->SetMovementInput(FVector2D::ZeroVector);
    Pawn->SamuraiCamera->SetFocusTarget(nullptr);

    FActorSpawnParameters SpawnParameters;
    SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    PrimaryTarget = GetWorld()->SpawnActor<ASamuraiFocusTarget>(TargetLocation(80.f, 700.f), FRotator::ZeroRotator, SpawnParameters);
    SecondaryTarget = GetWorld()->SpawnActor<ASamuraiFocusTarget>(TargetLocation(-55.f, 700.f), FRotator::ZeroRotator, SpawnParameters);
    if (!PrimaryTarget.IsValid() || !SecondaryTarget.IsValid())
    {
        Check(false, TEXT("Both transient focus targets spawn"));
        Finish();
        return false;
    }
    // These moving test markers must not push the stationary pawn during the crossing test.
    PrimaryTarget->SetActorEnableCollision(false);
    SecondaryTarget->SetActorEnableCollision(false);
    bCaptureEnabled = FParse::Param(FCommandLine::Get(), TEXT("SamuraiCameraTrackCapture"));
    CaptureDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Codex3C/CameraTrackingCaptures"));
    if (bCaptureEnabled)
    {
        IFileManager::Get().MakeDirectory(*CaptureDirectory, true);
        ScreenshotHandle = FScreenshotRequest::OnScreenshotRequestProcessed().AddUObject(this, &ASamuraiCameraTrackingDriver::OnScreenshotProcessed);
    }
    bConnected = true;
    PhaseElapsed = 0.f;
    return true;
}

FVector ASamuraiCameraTrackingDriver::TargetLocation(float Yaw, float Radius, float Height) const
{
    return ArenaOrigin + FRotator(0.f, Yaw, 0.f).Vector() * Radius + FVector(0.f, 0.f, Height);
}

float ASamuraiCameraTrackingDriver::TargetYaw() const
{
    const ASamuraiFocusTarget* Target = Phase >= SamuraiCameraTracking::Switch ? SecondaryTarget.Get() : PrimaryTarget.Get();
    return Target && Character.IsValid() ? (Target->GetFocusPoint() - Character->GetActorLocation()).Rotation().Yaw : 0.f;
}

void ASamuraiCameraTrackingDriver::EnterPhase(int32 NewPhase, const FMinimalViewInfo& View)
{
    using namespace SamuraiCameraTracking;
    Phase = NewPhase;
    PhaseElapsed = 0.f;
    bPhaseValidated = false;
    bPhaseCaptured = false;
    USamuraiCameraComponent* Camera = Character->SamuraiCamera;
    switch (Phase)
    {
        case Acquire:
            InitialYaw = View.Rotation.Yaw;
            InitialCameraLocation = View.Location;
            AcquireError = AngleError(InitialYaw, TargetYaw());
            Camera->SetFocusTarget(PrimaryTarget.Get());
            break;
        case Orbit: OrbitStartYaw = View.Rotation.Yaw; break;
        case Elevate:
            GroundPitch = View.Rotation.Pitch;
            PrimaryTarget->SetActorLocation(TargetLocation(145.f, 700.f, 452.f));
            break;
        case Manual:
            ExpectedManualYaw = FRotator::NormalizeAxis(View.Rotation.Yaw + 35.f);
            ExpectedManualPitch = FMath::Clamp(View.Rotation.Pitch - 8.f, Camera->MinPitch, Camera->MaxPitch);
            Camera->AddLookInput(FVector2D(35.f, -8.f));
            break;
        case Resume: ManualResumeError = AngleError(View.Rotation.Yaw, TargetYaw()); break;
        case Switch:
            Camera->SetFocusTarget(SecondaryTarget.Get());
            break;
        case NearAcquire:
            NearAcquireStartYaw = View.Rotation.Yaw;
            PreviousYaw = View.Rotation.Yaw;
            SecondaryTarget->SetActorLocation(TargetLocation(5.f, 100.f));
            Camera->SetFocusTarget(nullptr);
            Camera->SetFocusTarget(SecondaryTarget.Get());
            break;
        case Crossing:
            PreviousYaw = View.Rotation.Yaw;
            SecondaryTarget->SetActorLocation(TargetLocation(-55.f, 200.f));
            break;
        case Release:
            SecondaryTarget->Destroy();
            // Move the other live marker as well: released focus must not silently reacquire it.
            PrimaryTarget->SetActorLocation(TargetLocation(15.f, 900.f));
            break;
        default: break;
    }
    UE_LOG(LogTemp, Display, TEXT("Samurai3C CAMERA TRACK stage: %s"), Names[Phase]);
}

void ASamuraiCameraTrackingDriver::UpdateStimulus()
{
    using namespace SamuraiCameraTracking;
    if (Phase == Orbit)
    {
        // A 65 degree lateral arc at constant radius, then half a second to settle.
        const float Yaw = FMath::Lerp(80.f, 145.f, FMath::Clamp(PhaseElapsed / 1.5f, 0.f, 1.f));
        PrimaryTarget->SetActorLocation(TargetLocation(Yaw, 700.f));
    }
    else if (Phase == Crossing)
    {
        const float Radius = FMath::Lerp(200.f, -200.f, FMath::Clamp(PhaseElapsed / 0.9f, 0.f, 1.f));
        SecondaryTarget->SetActorLocation(TargetLocation(-55.f, Radius));
    }
}

void ASamuraiCameraTrackingDriver::Observe(const FMinimalViewInfo& View, float DeltaSeconds)
{
    using namespace SamuraiCameraTracking;
    ++Samples;
    USamuraiCameraComponent* Camera = Character->SamuraiCamera;
    bAllViewsFinite &= !View.Location.ContainsNaN() && !View.Rotation.ContainsNaN() && FMath::IsFinite(View.FOV);
    bAllPitchBounded &= View.Rotation.Pitch >= Camera->MinPitch - 0.1f && View.Rotation.Pitch <= Camera->MaxPitch + 0.1f;
    // The player camera manager may have already evaluated this frame before our stimulus.
    // Skip that single cached frame; all remaining grace-period samples must preserve the input.
    if (Phase == Manual && PhaseElapsed >= 0.1f && PhaseElapsed <= 0.6f)
    {
        ManualYawDrift = FMath::Max(ManualYawDrift, AngleError(View.Rotation.Yaw, ExpectedManualYaw));
        ManualPitchDrift = FMath::Max(ManualPitchDrift, FMath::Abs(View.Rotation.Pitch - ExpectedManualPitch));
    }
    if (Phase == NearAcquire)
    {
        MaximumNearAcquireYawStep = FMath::Max(MaximumNearAcquireYawStep, AngleError(PreviousYaw, View.Rotation.Yaw));
    }
    if (Phase == Crossing)
    {
        const float Step = AngleError(PreviousYaw, View.Rotation.Yaw);
        MaximumCrossingYawStep = FMath::Max(MaximumCrossingYawStep, Step);
        MaximumCrossingYawRate = FMath::Max(MaximumCrossingYawRate, Step / FMath::Max(DeltaSeconds, UE_SMALL_NUMBER));
    }
    if (Phase == Release && PhaseElapsed >= 0.1f)
    {
        if (!bReleaseObserved)
        {
            ReleaseYaw = View.Rotation.Yaw;
            ReleasePitch = View.Rotation.Pitch;
            bReleaseObserved = true;
        }
        ReleaseYawDrift = FMath::Max(ReleaseYawDrift, AngleError(ReleaseYaw, View.Rotation.Yaw));
        ReleasePitchDrift = FMath::Max(ReleasePitchDrift, FMath::Abs(ReleasePitch - View.Rotation.Pitch));
    }
    PreviousYaw = View.Rotation.Yaw;
    SampleElapsed += DeltaSeconds;
    if (SampleElapsed >= 0.1f)
    {
        SampleElapsed = 0.f;
        Trajectory.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"time\":%.4f,\"target_yaw\":%.4f,\"view_yaw\":%.4f,\"view_pitch\":%.4f,\"camera_position\":[%.4f,%.4f,%.4f]}"),
            Names[Phase], TotalElapsed, TargetYaw(), View.Rotation.Yaw, View.Rotation.Pitch, View.Location.X, View.Location.Y, View.Location.Z));
    }
}

void ASamuraiCameraTrackingDriver::ValidatePhase(const FMinimalViewInfo& View)
{
    using namespace SamuraiCameraTracking;
    const float YawError = AngleError(View.Rotation.Yaw, TargetYaw());
    USamuraiCameraComponent* Camera = Character->SamuraiCamera;
    switch (Phase)
    {
        case Warmup:
        {
            FHitResult Hit;
            const FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiCameraTrackingFloor), false, Character.Get());
            const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, ArenaOrigin + FVector(0.f, 0.f, 300.f), ArenaOrigin - FVector(0.f, 0.f, 100.f), ECC_Visibility, Query);
            Check(Floor->IsPhysicsStateCreated() && bHit && Hit.GetComponent() == Floor && FMath::Abs(Hit.ImpactPoint.Z - ArenaOrigin.Z) < 0.5f, TEXT("Isolated fixture has a registered collision floor"));
            Check(Character->GetCharacterMovement()->IsMovingOnGround(), TEXT("Stationary character settles on fixture floor"));
            break;
        }
        case Acquire:
            Check(Camera->GetFocusTarget() == PrimaryTarget.Get(), TEXT("Side target remains acquired without look input"));
            Check(AcquireError > 50.f && YawError < 3.f && YawError < AcquireError * 0.2f, TEXT("Side acquisition actively converges view yaw to target bearing within 3 degrees"));
            Check(AngleError(InitialYaw, View.Rotation.Yaw) > 50.f && FVector::Dist2D(InitialCameraLocation, View.Location) > 200.f, TEXT("Acquisition actively orbits camera position around the player"));
            break;
        case Orbit:
            Check(AngleError(OrbitStartYaw, View.Rotation.Yaw) > 45.f && YawError < 8.f, TEXT("Lateral target motion changes view direction and settles within 8 degrees"));
            break;
        case Elevate:
            Check(View.Rotation.Pitch > GroundPitch + 8.f, TEXT("Elevated target actively raises camera pitch"));
            Check(View.Rotation.Pitch >= -35.1f && View.Rotation.Pitch <= 28.1f, TEXT("Automatic focus pitch remains inside comfort limits"));
            break;
        case Manual:
            Check(ManualYawDrift < 1.f && ManualPitchDrift < 1.f, TEXT("Manual look is preserved throughout the initial 600ms grace period"));
            Check(YawError > 25.f, TEXT("Manual orbit can intentionally look away from automatic target bearing"));
            break;
        case Resume:
            Check(ManualResumeError > 25.f && YawError < 10.f && YawError < ManualResumeError * 0.25f, TEXT("Automatic target tracking resumes smoothly after manual grace expires"));
            break;
        case Switch:
            Check(Camera->GetFocusTarget() == SecondaryTarget.Get() && YawError < 12.f, TEXT("Switching focus actively turns toward the new target"));
            break;
        case NearAcquire:
            Check(Camera->GetFocusTarget() == SecondaryTarget.Get() && YawError < 5.f && AngleError(NearAcquireStartYaw, View.Rotation.Yaw) > 45.f, TEXT("Fresh acquisition at 100cm turns toward the close target within 5 degrees"));
            Check(MaximumNearAcquireYawStep < 15.f, TEXT("Fresh close acquisition preserves smooth camera rotation without an instant flip"));
            break;
        case Crossing:
            Check(MaximumCrossingYawStep < 15.f && MaximumCrossingYawRate < 200.f, TEXT("Near-player crossing never produces an instantaneous 180 degree camera flip"));
            Check(Camera->GetFocusTarget() == SecondaryTarget.Get(), TEXT("Close crossing preserves the selected focus target"));
            break;
        case Release:
            Check(Camera->GetFocusTarget() == nullptr, TEXT("Destroying the selected target releases focus"));
            Check(bReleaseObserved && ReleaseYawDrift < 0.5f && ReleasePitchDrift < 0.5f, TEXT("Released free camera stops automatic direction tracking"));
            break;
        default: break;
    }
    RecordSnapshot(Names[Phase], View);
    bPhaseValidated = true;
}

void ASamuraiCameraTrackingDriver::RecordSnapshot(const TCHAR* Stage, const FMinimalViewInfo& View)
{
    Snapshots.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"time\":%.4f,\"target_yaw\":%.4f,\"view_yaw\":%.4f,\"yaw_error\":%.4f,\"view_pitch\":%.4f,\"camera_position\":[%.4f,%.4f,%.4f],\"manual_yaw_drift\":%.4f,\"manual_pitch_drift\":%.4f,\"crossing_max_step\":%.4f,\"crossing_max_rate\":%.4f,\"near_acquire_max_step\":%.4f}"),
        Stage, TotalElapsed, TargetYaw(), View.Rotation.Yaw, SamuraiCameraTracking::AngleError(View.Rotation.Yaw, TargetYaw()), View.Rotation.Pitch,
        View.Location.X, View.Location.Y, View.Location.Z, ManualYawDrift, ManualPitchDrift, MaximumCrossingYawStep, MaximumCrossingYawRate, MaximumNearAcquireYawStep));
}

void ASamuraiCameraTrackingDriver::Capture(const TCHAR* Stage)
{
    if (bCapturePending || FScreenshotRequest::IsScreenshotRequested()) { return; }
    PendingCapturePath = CaptureDirectory / (FString(Stage) + TEXT(".png"));
    IFileManager::Get().Delete(*PendingCapturePath, false, true, true);
    bCapturePending = true;
    bPhaseCaptured = true;
    CaptureWait = 0.f;
    FScreenshotRequest::RequestScreenshot(PendingCapturePath, true, false, false, FIntRect(), true);
}

void ASamuraiCameraTrackingDriver::OnScreenshotProcessed()
{
    if (!bCapturePending) { return; }
    const bool bExists = IFileManager::Get().FileSize(*PendingCapturePath) > 1024;
    Check(bExists, FString::Printf(TEXT("Rendered capture saved: %s"), *FPaths::GetCleanFilename(PendingCapturePath)));
    if (bExists) { ++CapturesCompleted; }
    bCapturePending = false;
}

void ASamuraiCameraTrackingDriver::Check(bool bPass, const FString& Message)
{
    if (!bPass) { ++Failures; }
    Checks.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"), bPass ? TEXT("true") : TEXT("false"), *Message));
    UE_LOG(LogTemp, Display, TEXT("Samurai3C CAMERA TRACK %s: %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Message);
}

void ASamuraiCameraTrackingDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bFinished) { return; }
    TotalElapsed += DeltaSeconds;
    if (!bConnected && !Connect())
    {
        if (!bFinished && TotalElapsed > 10.f) { Check(false, TEXT("Camera tracking pawn initialization timed out")); Finish(); }
        return;
    }
    if (!Character.IsValid()) { Check(false, TEXT("Camera tracking pawn remains valid")); Finish(); return; }
    PhaseElapsed += DeltaSeconds;
    UpdateStimulus();
    Character->SamuraiCamera->GetCameraView(DeltaSeconds, LastView);
    Observe(LastView, DeltaSeconds);
    if (bCapturePending)
    {
        CaptureWait += DeltaSeconds;
        if (CaptureWait > 3.f) { Check(false, TEXT("Camera tracking capture processing timed out")); bCapturePending = false; }
    }
    float Duration = SamuraiCameraTracking::Durations[Phase];
    if (bCaptureEnabled && Phase == SamuraiCameraTracking::Warmup) { Duration = 5.5f; }
    if (PhaseElapsed >= Duration)
    {
        if (!bPhaseValidated) { ValidatePhase(LastView); }
        const bool bCapturePhase = Phase == SamuraiCameraTracking::Acquire || Phase == SamuraiCameraTracking::Orbit || Phase == SamuraiCameraTracking::Elevate || Phase == SamuraiCameraTracking::Switch;
        if (bCaptureEnabled && bCapturePhase && !bPhaseCaptured) { Capture(SamuraiCameraTracking::Names[Phase]); }
        if (!bCapturePending && (!bCaptureEnabled || !bCapturePhase || bPhaseCaptured))
        {
            if (Phase == SamuraiCameraTracking::Release) { Finish(); }
            else { EnterPhase(Phase + 1, LastView); }
        }
    }
    if (!bFinished && TotalElapsed > (bCaptureEnabled ? 35.f : 25.f)) { Check(false, TEXT("Camera tracking run completed within its time budget")); Finish(); }
}

void ASamuraiCameraTrackingDriver::Finish()
{
    if (bFinished) { return; }
    bFinished = true;
    Check(bAllViewsFinite, TEXT("All sampled camera views remain finite"));
    Check(bAllPitchBounded, TEXT("All sampled pitches remain within configured camera limits"));
    if (bCaptureEnabled) { Check(CapturesCompleted == 4, TEXT("All four optional rendered captures completed")); }
    int32 FPS = 60;
    FParse::Value(FCommandLine::Get(), TEXT("FPS="), FPS);
    FParse::Value(FCommandLine::Get(), TEXT("Samurai3CTestFPS="), FPS);
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("Codex3C");
    IFileManager::Get().MakeDirectory(*Directory, true);
    const FString FixedFPSField = bCaptureEnabled ? FString() : FString::Printf(TEXT("\"fps\":%d,"), FPS);
    const FString Json = FString::Printf(TEXT("{\"mode\":\"%s\",\"configured_fps\":%d,%s\"seconds\":%.4f,\"samples\":%d,\"captures\":%d,\"failures\":%d,\"checks\":[%s],\"snapshots\":[%s],\"trajectory\":[%s]}"),
        bCaptureEnabled ? TEXT("rendered") : TEXT("fixed_step"), FPS, *FixedFPSField, TotalElapsed, Samples, CapturesCompleted, Failures, *FString::Join(Checks, TEXT(",")), *FString::Join(Snapshots, TEXT(",")), *FString::Join(Trajectory, TEXT(",")));
    const FString ReportName = bCaptureEnabled ? TEXT("camera-tracking-rendered.json") : FString::Printf(TEXT("camera-tracking-%d.json"), FPS);
    FFileHelper::SaveStringToFile(Json, *(Directory / ReportName));
    UE_LOG(LogTemp, Display, TEXT("Samurai3C CAMERA TRACK COMPLETE: %d failures, %d samples, %.3f seconds"), Failures, Samples, TotalElapsed);
    FPlatformMisc::RequestExitWithStatus(false, Failures == 0 ? 0 : 1);
}

void ASamuraiCameraTrackingDriver::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    FScreenshotRequest::OnScreenshotRequestProcessed().Remove(ScreenshotHandle);
    Super::EndPlay(EndPlayReason);
}
