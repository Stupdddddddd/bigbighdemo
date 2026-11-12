#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Camera/CameraTypes.h"
#include "SamuraiCameraTrackingDriver.generated.h"

class ASamuraiCharacter;
class ASamuraiFocusTarget;
class UBoxComponent;
class UStaticMeshComponent;

/** Transient integration fixture, spawned only by -SamuraiCameraTrackValidate. */
UCLASS(NotBlueprintable, Transient)
class BIGBIGHDEMO_API ASamuraiCameraTrackingDriver : public AActor
{
    GENERATED_BODY()
public:
    ASamuraiCameraTrackingDriver();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    bool Connect();
    void EnterPhase(int32 NewPhase, const FMinimalViewInfo& View);
    void UpdateStimulus();
    void Observe(const FMinimalViewInfo& View, float DeltaSeconds);
    void ValidatePhase(const FMinimalViewInfo& View);
    void RecordSnapshot(const TCHAR* Stage, const FMinimalViewInfo& View);
    void Capture(const TCHAR* Stage);
    void OnScreenshotProcessed();
    void Check(bool bPass, const FString& Message);
    void Finish();
    FVector TargetLocation(float Yaw, float Radius, float Height = 2.f) const;
    float TargetYaw() const;

    UPROPERTY() TObjectPtr<UBoxComponent> Floor;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> VisualFloor;
    TWeakObjectPtr<ASamuraiCharacter> Character;
    TWeakObjectPtr<ASamuraiFocusTarget> PrimaryTarget;
    TWeakObjectPtr<ASamuraiFocusTarget> SecondaryTarget;
    FVector ArenaOrigin = FVector(0.f, -25000.f, 0.f);
    FVector InitialCameraLocation = FVector::ZeroVector;
    FMinimalViewInfo LastView;
    FDelegateHandle ScreenshotHandle;
    TArray<FString> Checks;
    TArray<FString> Snapshots;
    TArray<FString> Trajectory;
    FString CaptureDirectory;
    FString PendingCapturePath;
    float TotalElapsed = 0.f;
    float PhaseElapsed = 0.f;
    float SampleElapsed = 0.f;
    float CaptureWait = 0.f;
    float InitialYaw = 0.f;
    float AcquireError = 0.f;
    float OrbitStartYaw = 0.f;
    float GroundPitch = 0.f;
    float ExpectedManualYaw = 0.f;
    float ExpectedManualPitch = 0.f;
    float ManualYawDrift = 0.f;
    float ManualPitchDrift = 0.f;
    float ManualResumeError = 0.f;
    float NearAcquireStartYaw = 0.f;
    float MaximumNearAcquireYawStep = 0.f;
    float ReleaseYaw = 0.f;
    float ReleasePitch = 0.f;
    float ReleaseYawDrift = 0.f;
    float ReleasePitchDrift = 0.f;
    float MaximumCrossingYawStep = 0.f;
    float MaximumCrossingYawRate = 0.f;
    float PreviousYaw = 0.f;
    int32 Phase = 0;
    int32 Failures = 0;
    int32 Samples = 0;
    int32 CapturesCompleted = 0;
    bool bConnected = false;
    bool bCaptureEnabled = false;
    bool bCapturePending = false;
    bool bPhaseValidated = false;
    bool bPhaseCaptured = false;
    bool bAllViewsFinite = true;
    bool bAllPitchBounded = true;
    bool bReleaseObserved = false;
    bool bFinished = false;
};
