#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiActionValidationDriver.generated.h"

class ASamuraiCharacter;
class UBoxComponent;
class UStaticMeshComponent;
class UAnimMontage;

/** Transient action-foundation integration fixture, enabled only by -SamuraiActionValidate. */
UCLASS(NotBlueprintable, Transient)
class BIGBIGHDEMO_API ASamuraiActionValidationDriver : public AActor
{
    GENERATED_BODY()
public:
    ASamuraiActionValidationDriver();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    bool Connect();
    void ResetPlayer();
    void EnterStep(int32 NewStep);
    void AdvanceScenario();
    void Observe();
    void Check(bool bPass, const FString& Message);
    void ValidateAuthoredMontages();
    UFUNCTION() void OnActionChanged(ESamuraiActionId Action, ESamuraiActionPhase Phase);
    void Finish();

    UPROPERTY() TObjectPtr<UBoxComponent> Floor;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> VisualFloor;
    UPROPERTY() TObjectPtr<UAnimMontage> PausedMontage;
    UPROPERTY() TObjectPtr<UAnimMontage> InvalidMontage;
    TWeakObjectPtr<ASamuraiCharacter> Character;
    FVector ArenaOrigin = FVector(0.f, -45000.f, 0.f);
    FVector StepStartLocation = FVector::ZeroVector;
    TArray<FString> Checks;
    TArray<FString> Events;
    TArray<FString> DodgeSamples;
    TArray<ESamuraiActionId> ActionSequence;
    TSet<FString> DodgeAssetPaths;
    float TotalElapsed = 0.f;
    float StepElapsed = 0.f;
    float SubstepStartedAt = 0.f;
    float RecoveryStartedAt = -1.f;
    float ActiveStartedAt = -1.f;
    float ActionStartedAt = 0.f;
    float PausedPosition = 0.f;
    float PausedProgress = 0.f;
    float OriginalBufferSeconds = 0.32f;
    float FrozenYaw = 0.f;
    float MaximumActiveYawError = 0.f;
    float MaximumWindupYaw = 0.f;
    float ExpectedSlowWindup = 0.f;
    int32 Step = 0;
    int32 Substep = 0;
    int32 PhaseMask = 0;
    int32 DodgeIndex = 0;
    int32 Samples = 0;
    int32 Failures = 0;
    ESamuraiActionId PreviousAction = ESamuraiActionId::None;
    bool bConnected = false;
    bool bFinished = false;
    bool bTrackEvents = false;
    bool bScanGatesValid = true;
    bool bNoEarlyMove = true;
    bool bPauseStayedStable = true;
    bool bPausedScanState = false;
    bool bSawExpiredBuffer = false;
    bool bSawLateRefreshedBuffer = false;
    bool bRateBoundaryAligned = true;
};
