#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AbilitySystemInterface.h"
#include "SamuraiEnemyCharacter.generated.h"

class UAbilitySystemComponent;
class USamuraiCombatAttributeSet;
class USamuraiEnemyAttackComponent;
class USamuraiAirborneReactionComponent;
class USamuraiEnemyConfig;
class USamuraiEnemyMove;
class UAnimMontage;
struct FOnAttributeChangeData;

UENUM(BlueprintType)
enum class ESamuraiEnemyState : uint8 { Idle, Alert, Chase, Strafe, Attack, Recover, Stagger, Airborne, ReturnHome, Dead, Pressure };

/** Combat state and health belong to the pawn; sensing and path requests belong to its controller. */
UCLASS(Blueprintable)
class BIGBIGHDEMO_API ASamuraiEnemyCharacter : public ACharacter, public IAbilitySystemInterface
{
    GENERATED_BODY()
public:
    ASamuraiEnemyCharacter();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void Landed(const FHitResult& Hit) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
    UFUNCTION(BlueprintPure, Category="Enemy") float GetHealth() const;
    UFUNCTION(BlueprintPure, Category="Enemy") float GetMaxHealth() const;
    UFUNCTION(BlueprintPure, Category="Enemy|Presentation") FVector GetFocusPoint() const;
    UFUNCTION(BlueprintPure, Category="Enemy|Presentation") FVector GetHealthBarPoint() const;
    UFUNCTION(BlueprintPure, Category="Enemy") bool IsDead() const { return State == ESamuraiEnemyState::Dead; }
    UFUNCTION(BlueprintPure, Category="Enemy") bool IsBusy() const;
    UFUNCTION(BlueprintPure, Category="Enemy") float GetTapParryReactionDuration(const USamuraiEnemyMove* Move = nullptr) const;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") bool bTapParryParalyzed = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") bool bTapParryStandingUp = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") int32 TapParryCollapseCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") int32 TapParryStandUpCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") bool bTapParryKnockbackActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") bool bTapParryLanding = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") int32 TapParryKnockbackCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") FVector LastTapParryOrigin = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") float LastTapParryTravel = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") float LastTapParryHeight = 0.f;
    /** True during the authored recovery tail and optional per-move extra recovery. No new move may start. */
    UFUNCTION(BlueprintPure, Category="Enemy") bool IsInAttackRecovery() const;
    UFUNCTION(BlueprintCallable, Category="Enemy") bool TryStartMove(USamuraiEnemyMove* Move, AActor* Target);
    UFUNCTION(BlueprintCallable, Category="Enemy") void SetAIEnabled(bool bEnabled);
    void SetState(ESamuraiEnemyState NewState);
    void FaceTarget(AActor* Target, float DeltaSeconds);
    void Recover(float Seconds);
    /** Every move uses the same swept backward launch and grounded recovery. */
    void ReceiveTapParry(AActor* Defender, const USamuraiEnemyMove* DeflectedMove = nullptr);
    /** Called only after the earned fourth strike applies positive damage. Not a parry or launch. */
    void ReceiveJustFinisherStun(AActor* Attacker);
    /** Arms the earned fourth-strike launch. Its force begins only after weapon hit pause releases. */
    bool ReceiveJustFinisherLaunch(AActor* Attacker);
    UFUNCTION(BlueprintPure, Category="Enemy|Just Finisher") UAnimMontage* GetJustFinisherReactionMontage() const;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") bool bJustFinisherLaunchPending = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") bool bJustFinisherLaunchActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") bool bJustFinisherLanding = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") int32 JustFinisherLaunchCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") int32 JustFinisherLandingCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") int32 JustFinisherRecoveryCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") FVector LastJustFinisherOrigin = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") float LastJustFinisherTravel = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Just Finisher") float LastJustFinisherHeight = 0.f;
    /** Mesh rate ownership remains with the weapon hit-pause component. */
    void BeginWeaponHitPause();
    void EndWeaponHitPause();
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") bool bWeaponHitPaused = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") bool bJustStunned = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") int32 JustStunCount = 0;
    void EndComboDeflection(const USamuraiEnemyMove* Move);
    /** Game-thread snapshot for the animation proxy. Rotation is in actor space, with no translation. */
    void SampleLightHitReaction(float& OutEnvelope, FQuat& OutActorSpaceRotation) const;
    FVector SampleLightHitBodyOffset() const;
    UFUNCTION(BlueprintImplementableEvent, Category="Enemy") void OnEnemyStateChanged(ESamuraiEnemyState Previous, ESamuraiEnemyState Current);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<UAbilitySystemComponent> ASC;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<USamuraiCombatAttributeSet> Attributes;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<USamuraiEnemyAttackComponent> Attacks;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<USamuraiAirborneReactionComponent> AirborneReaction;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Enemy") TObjectPtr<USamuraiEnemyConfig> Config;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy") bool bAIEnabled = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") ESamuraiEnemyState State = ESamuraiEnemyState::Idle;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") float StateElapsed = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") FVector HomeLocation = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") int32 StateChangeCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") int32 LightHitReactionCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") double AttackRecoveryUntil = -1.;
    /** Locomotion permission is separate from permission to start another attack. */
    UFUNCTION(BlueprintPure, Category="Enemy") bool CanMoveDuringExecution() const;
    UFUNCTION(BlueprintPure, Category="Enemy") bool IsPostAttackRecovery() const;
    /** Same health-change callback snapshots: ordinary hits never own movement, including authored root motion. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") FVector LastLightHitVelocityBefore = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Runtime") FVector LastLightHitVelocityAfter = FVector::ZeroVector;
private:
    void HealthChanged(const FOnAttributeChangeData& Change);
    void Die();
    void Stagger(bool bParried, bool bPlayFullBodyReaction = true);
    void PlayReaction(UAnimMontage* Montage);
    void TriggerLightHitReaction(AActor* Source, float TwistSign);
    void ClearLightHitReaction();
    void ClearJustFinisherStun();
    void StartJustFinisherLaunch();
    void BeginJustFinisherLanding();
    void TickJustFinisherLaunch();
    void ClearJustFinisherLaunch();
    void PlayJustFinisherPose(UAnimMontage* Montage, float Duration);
    void RestoreJustFinisherPendingMovement();
    TWeakObjectPtr<UAnimMontage> JustFinisherPose;
    int32 JustFinisherPoseInstance = INDEX_NONE;
    uint16 JustFinisherRootMotionID = 0;
    FVector JustFinisherDirection = FVector::ZeroVector;
    double JustFinisherRecoverUntil = 0.;
    bool bJustFinisherPendingMovementLocked = false;
    uint8 JustFinisherPendingMovementMode = MOVE_Walking;
    uint8 JustFinisherPendingCustomMode = 0;
    double GetWeaponPresentationTime() const;
    double WeaponHitPauseStartedAt = -1.;
    TWeakObjectPtr<UAnimMontage> JustStunPose;
    int32 JustStunPoseInstance = INDEX_NONE;
    double JustStunUntil = 0.;
    void ClearTapParryKnockback();
    void PlayTapParryPose(UAnimMontage* Montage);
    void TickTapParryPose();
    void BeginTapParryLanding();
    TWeakObjectPtr<UAnimMontage> TapParryPose;
    int32 TapParryPoseInstance = INDEX_NONE;
    double TapParryStandUpAt = -1.;
    double LightHitStartedAt = -1.;
    float LightHitDuration = .24f;
    float LightHitPeakRadians = 0.f;
    FQuat LightHitInitialRotation = FQuat::Identity;
    FQuat LightHitTargetRotation = FQuat::Identity;
    FVector LightHitAway = FVector::ForwardVector;
    uint16 TapParryRootMotionID = 0;
    double TapParryRecoverUntil = 0.;
    FDelegateHandle HealthDelegate;
    TWeakObjectPtr<AActor> AttackTarget;
    float StateDuration = 0.f;
    int32 LastHandledParry = 0;
    int32 OwnedAttackSerial = INDEX_NONE;
    bool bInitializingHealth = false;
};
