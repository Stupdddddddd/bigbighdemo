#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SamuraiGuardValidationDriver.generated.h"

class ASamuraiCharacter;
class ASamuraiTrainingTarget;
class UBoxComponent;
class UAnimMontage;

/** Actual GAS damage and native animation/camera validation; -SamuraiGuardValidate only. */
UCLASS(NotBlueprintable, Transient)
class BIGBIGHDEMO_API ASamuraiGuardValidationDriver : public AActor
{
    GENERATED_BODY()
public:
    ASamuraiGuardValidationDriver();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    bool Connect();
    void ResetFixture();
    void EnterStep(int32 Next);
    void AdvanceScenario();
    void ApplyIncoming(float HealthDelta, bool bExternalInstigator = true);
    ASamuraiTrainingTarget* SpawnSyntheticSlamTarget(float Health, float TimeDilation, bool bWithoutReaction);
    void EmitSyntheticSlamHit(ASamuraiTrainingTarget* Victim);
    void CheckProtectedInputs(const TCHAR* StageName);
    void Check(bool bPass, const FString& Message);
    void Capture(const TCHAR* Name);
    void OnScreenshotProcessed();
    void Finish();
    UPROPERTY() TObjectPtr<UBoxComponent> Floor;
    UPROPERTY() TObjectPtr<UBoxComponent> Wall;
    UPROPERTY() TObjectPtr<UBoxComponent> CounterCameraWall;
    TWeakObjectPtr<ASamuraiCharacter> Character;
    TWeakObjectPtr<ASamuraiTrainingTarget> Target;
    TArray<TWeakObjectPtr<ASamuraiTrainingTarget>> SyntheticTargets;
    FVector ArenaOrigin;
    FVector StartLocation;
    FVector FreezeLocation;
    FVector CounterWallNormal = FVector::ZeroVector;
    TArray<FString> Checks;
    TArray<FString> Events;
    FDelegateHandle ScreenshotHandle;
    FString CaptureDirectory;
    FString PendingCapture;
    float StepElapsed = 0.f;
    float TotalElapsed = 0.f;
    float PausedPosition = 0.f;
    float SavedHealth = 0.f;
    float MaximumCounterHeight = 0.f;
    float MaximumEnemyHeight = 0.f;
    float EnemyHealthBefore = 0.f;
    float CounterExpectedDamage = 0.f;
    float CameraInputStartYaw = 0.f;
    float CameraInputStartOrbit = 0.f;
    float CameraLookDegrees = 0.f;
    float MinimumCounterWallClearance = BIG_NUMBER;
    float MinimumSlamPlayerDilation = 1.f;
    float MinimumSlamTargetDilation = 1.f;
    float MaximumSlamPushWeight = 0.f;
    float MaximumSlamPushDistance = 0.f;
    double RecoveryStartedAt = 0.;
    double StepRealStart = 0.;
    double HoldRealStart = 0.;
    double CounterRealStart = 0.;
    double CameraInputStartedAt = 0.;
    int32 Step = 0;
    int32 Substep = 0;
    int32 Direction = 0;
    int32 BaselineBlock = 0;
    int32 BaselinePrecision = 0;
    int32 BaselineCounter = 0;
    int32 ReactionInstance = INDEX_NONE;
    int32 Samples = 0;
    int32 Failures = 0;
    int32 Captures = 0;
    int32 HoldSamples = 0;
    int32 BaselineLaunch = 0;
    int32 BaselineSlam = 0;
    int32 ProtectionMask = 0;
    int32 AerialCameraSamples = 0;
    int32 CameraInputSamples = 0;
    int32 CounterWallSamples = 0;
    int32 CameraCounterSerial = INDEX_NONE;
    int32 BaselineHitStop = 0;
    int32 BaselineSlamFeedback = 0;
    bool bConnected = false;
    bool bFinished = false;
    bool bCapture = false;
    bool bCapturePending = false;
    bool bGuardStable = true;
    bool bFreezeStable = true;
    bool bAerialCameraStable = true;
    bool bCounterWallPlaced = false;
    bool bCounterWallObstructed = false;
    bool bCounterWallSafe = true;
    bool bObservedRealSlamStop = false;
};
