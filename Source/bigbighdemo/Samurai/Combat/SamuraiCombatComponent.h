#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayAbilitySpecHandle.h"
#include "Engine/EngineTypes.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiCombatComponent.generated.h"

class UAbilitySystemComponent;
class USamuraiWeaponTraceComponent;
class USamuraiCombatConfig;
class USamuraiActionConfig;
class USamuraiGameplayAbility;
class UAnimMontage;
class UAnimSequence;
class ACharacter;
class USamuraiEnemyMove;
struct FOnAttributeChangeData;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FSamuraiActionChanged, ESamuraiActionId, Action, ESamuraiActionPhase, Phase);

/** Single foreground action arbiter. Explicit presses take priority over continuous movement intent. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiCombatComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiCombatComponent();
    void Initialize(UAbilitySystemComponent* InASC, USamuraiWeaponTraceComponent* InTrace);
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    UFUNCTION(BlueprintCallable, Category="Samurai|Combat") bool RequestAction(ESamuraiActionId Id, FVector Direction = FVector::ZeroVector);
    UFUNCTION(BlueprintCallable, Category="Samurai|Combat") bool RequestLightAttack();
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsTapFollowupAvailable() const;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Defense") int32 TapFollowupCount = 0;
    UFUNCTION(BlueprintCallable, Category="Samurai|Combat") void ReleaseAction(ESamuraiActionId Id);
    UFUNCTION(BlueprintCallable, Category="Samurai|Combat") void NotifyLanded();
    UFUNCTION(BlueprintCallable, Category="Samurai|Combat") void CancelCurrentAction();
    UFUNCTION(BlueprintCallable, Category="Samurai|Combat") void SubmitMovementIntent(FVector WorldDirection, float Magnitude);
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") bool CanMove() const;
    /** Guard stance/presentation, including the short released-input visual protection. */
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsGuarding() const;
    /** Actual damage-blocking eligibility; always false immediately after RMB release. */
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsGuardDefenseActive() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsHighEnergyHyperArmorActive() const;
    /** The earned fourth strike keeps armor for its entire action, even after spending all energy. */
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsJustFinisherHyperArmorActive() const;
    bool ResistsHitInterruption(const USamuraiEnemyMove* Move) const;
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsGuardActionProtected() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsBlockRecoilActive() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsTapParryWindowOpen() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsPrecisionInputWindowOpen() const;
    /** Duration of Parry's authored Active phase at its montage playback rate; zero means invalid/unavailable. */
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") float GetPrecisionParryWindowSeconds() const;
    /** RMB entry deflection lasts twice the RMB-held + LMB precision window (10 vs 5 frames at 60 Hz). */
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") float GetTapParryWindowSeconds() const;
    static constexpr float TapParryWindowScale = 2.f;
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsPrecisionDefenseHolding() const { return bPrecisionHolding; }
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") bool IsCounterSkill() const { return bCounterSkill && CurrentAction == ESamuraiActionId::Counter; }
    UFUNCTION(BlueprintPure, Category="Samurai|Counter Impact") bool IsSlamHitStopActive() const { return bSlamHitStopActive; }
    UFUNCTION(BlueprintPure, Category="Samurai|Counter Hero Beat") bool IsCounterHeroBeatActive() const { return bCounterHeroBeatActive; }
    UFUNCTION(BlueprintPure, Category="Samurai|Counter Descent") bool IsCounterDescentBoostActive() const { return bCounterDescentBoostActive; }
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") UAnimMontage* GetGuardHitMontage() const { return GuardHitMontage; }
    UFUNCTION(BlueprintPure, Category="Samurai|Defense") AActor* GetCounterTarget() const { return PrecisionThreat.Get(); }
    bool TryDefendIncomingDamage(float Damage, AActor* Instigator, const FHitResult* Hit = nullptr);
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") ESamuraiActionId GetCurrentAction() const { return CurrentAction; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") ESamuraiActionPhase GetCurrentPhase() const { return CurrentPhase; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") ESamuraiActionLayer GetCurrentLayer() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") ESamuraiActionId GetBufferedAction() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") USamuraiActionConfig* GetActionConfig(ESamuraiActionId Id) const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") USamuraiGameplayAbility* GetActiveAbility() const { return ActiveAbility; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") UAbilitySystemComponent* GetAbilitySystemComponent() const { return ASC; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") bool IsWeaponScanning() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetPhaseElapsed() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetPhaseProgress() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") FVector GetMovementIntentDirection() const { return MovementIntentDirection; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetMovementIntentMagnitude() const { return MovementIntentMagnitude; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetActionStartYaw() const { return ActionStartYaw; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") FName GetActiveHitGroup() const { return ActiveHitGroup; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetDamageWindowMultiplier() const { return DamageWindowMultiplier; }
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Samurai|Combat") TObjectPtr<USamuraiCombatConfig> Config;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat") ESamuraiActionId CurrentAction = ESamuraiActionId::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat") ESamuraiActionPhase CurrentPhase = ESamuraiActionPhase::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat") int32 ActionSerial = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat") int32 DamageApplicationCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat") float TotalDamageApplied = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Defense") int32 BlockHitCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Defense") int32 BlockRecoilCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Defense") int32 ProtectedGuardReuseCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Defense") int32 TapParryCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Defense") int32 PrecisionDefenseCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Defense") int32 CounterSkillCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Counter Impact") int32 SlamHitStopCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Counter Hero Beat") bool bCounterHeroBeatActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Counter Hero Beat") float CounterHeroBeatScale = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Counter Hero Beat") int32 CounterHeroBeatCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Counter Descent") bool bCounterDescentBoostActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Counter Descent") float CounterDescentBoostScale = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Counter Descent") int32 CounterDescentBoostCount = 0;
    UPROPERTY(BlueprintAssignable, Category="Samurai|Combat") FSamuraiActionChanged OnActionChanged;

    // Called only by the granted ability; End is also reached by external ASC cancellation.
    void AbilityStarted(USamuraiGameplayAbility* Ability, ESamuraiActionId Id);
    void AbilityPhaseChanged(USamuraiGameplayAbility* Ability, ESamuraiActionPhase Phase);
    void AbilityEnded(USamuraiGameplayAbility* Ability, bool bCancelled);
    void BeginDamageWindow(FName HitGroup, float DamageMultiplier);
    void EndDamageWindow();
    FVector GetRequestedDirection() const { return RequestedDirection; }
    USamuraiWeaponTraceComponent* GetWeaponTrace() const { return Trace; }
    bool IsActionHeld(ESamuraiActionId Id) const { return Id == ESamuraiActionId::Block ? bBlockInputHeld : HeldActions.Contains(Id); }

private:
    friend class USamuraiGameplayAbility;
    bool bStartingJustFollowup = false;
    bool IsHitReactionInputProtected() const;
    bool Preflight(ESamuraiActionId Id, FVector Direction);
    ESamuraiActionResponse GetResponseForAction(ESamuraiActionId Id) const;
    bool ActivatePrepared(ESamuraiActionId Id, FVector Direction);
    void ResolvePendingIntents();
    void ClearBuffer();
    void OnWeaponHit(const FHitResult& Hit, int32 SwingId);
    void OnHealthChanged(const FOnAttributeChangeData& Data);
    void PlayGuardHit();
    void StopGuardHit();
    void ClearPrecisionHold(bool bEndCamera);
    void StartPrecisionDefense(AActor* Instigator, const FHitResult* Hit);
    void ClearTapParryWindow();
    void ClearGuardActionProtection();
    void UpdateGuardActionProtection();
    void StartBlockRecoil(AActor* Instigator);
    void ClearBlockRecoil();
    void UpdateBlockRecoil();
    float GetProtectedInputBufferSeconds() const;
    void ExtendProtectedInputBuffer();
    UFUNCTION() void OnOwnerMovementModeChanged(ACharacter* Character, EMovementMode PreviousMode, uint8 PreviousCustomMode);
    bool IsTapParryFacing(const AActor* Instigator) const;
    void CleanupCounter();
    float GetCounterAnimationSourceTime(float* OutSourcePlayRate = nullptr) const;
    void StartCounterActionClock(AActor* Victim, const USamuraiActionConfig* Definition);
    bool AddCounterActionClockActor(AActor* Actor);
    void UpdateCounterActionClock();
    void ClearCounterActionClock();
    struct FCounterActionClockActor
    {
        TWeakObjectPtr<AActor> Actor;
        float PreviousDilation = 1.f;
        float AppliedDilation = 1.f;
    };
    TArray<FCounterActionClockActor> CounterActionClockActors;
    TArray<TWeakObjectPtr<UActorComponent>> CounterActionClockTickDependents;
    int32 CounterActionClockSerial = INDEX_NONE;
    // The slow lift and fast descent share one original-dilation lease, including
    // the 1x gap. Public HeroBeat diagnostics still describe only the slow lift.
    bool bCounterActionClockActive = false;
    bool bClockHeroBeatEnabled = false;
    bool bClockDescentBoostEnabled = false;
    bool bClockHeroBeatCounted = false;
    bool bClockDescentBoostCounted = false;
    float CounterActionClockScale = 1.f;
    float CounterClockEndSource = .76f;
    float HeroBeatStartSource = .40f;
    float HeroBeatEndSource = .76f;
    float HeroBeatRampSource = .04f;
    float HeroBeatMinimumScale = .45f;
    float DescentBoostStartSource = .78f;
    float DescentBoostEndSource = 1.14f;
    float DescentBoostRampSource = .04f;
    float DescentBoostMaximumScale = 1.9f;
    float CounterClockLastSource = -1.f;
    double CounterClockFailsafeUntil = 0.;
    void StartSlamHitStop(AActor* Victim, const USamuraiActionConfig* Definition);
    void AddSlamHitStopActor(AActor* Actor);
    void ClearSlamHitStop();
    struct FSlamHitStopActor
    {
        TWeakObjectPtr<AActor> Actor;
        float PreviousDilation = 1.f;
        float AppliedDilation = 1.f;
    };
    TArray<FSlamHitStopActor> SlamHitStopActors;
    TArray<TWeakObjectPtr<UActorComponent>> SlamHitStopTickDependents;
    bool bSlamHitStopActive = false;
    int32 SlamFeedbackSerial = INDEX_NONE;
    float SlamHitStopScale = .03f;
    double SlamHitStopUntil = 0.;
    TArray<TWeakObjectPtr<class USamuraiAirborneReactionComponent>> CounterVictims;
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> GuardHitMontage;
    TWeakObjectPtr<AActor> PrecisionThreat;
    TWeakObjectPtr<class UAnimInstance> PausedThreatAnim;
    TWeakObjectPtr<UAnimMontage> PausedThreatMontage;
    int32 PausedThreatInstance = INDEX_NONE;
    bool bBlockInputHeld = false;
    // Scoped only around a direct fresh Block activation. Buffered/automatic
    // guard restoration cannot acquire a delayed tap-parry opportunity.
    bool bActivatingFreshBlockPress = false;
    int32 GuardProtectedSerial = INDEX_NONE;
    double GuardProtectedUntil = 0.;
    bool bGuardReleasePending = false;
    uint16 BlockRecoilRootMotionID = 0;
    int32 PendingTapParrySerial = INDEX_NONE;
    TWeakObjectPtr<AActor> TapFollowupTarget;
    double TapFollowupUntil = 0.;
    bool bStartingTapFollowup = false;
    int32 TapParrySerial = INDEX_NONE;
    double TapParryWindowEndsAt = 0.;
    bool bPrecisionHolding = false;
    bool bCounterSkill = false;
    bool bStartingCounter = false;
    int32 PrecisionSerial = INDEX_NONE;
    double PrecisionHoldUntil = 0.;
    double PrecisionInputUntil = 0.;
    UPROPERTY(Transient) TObjectPtr<UAbilitySystemComponent> ASC;
    UPROPERTY(Transient) TObjectPtr<USamuraiWeaponTraceComponent> Trace;
    UPROPERTY(Transient) TObjectPtr<USamuraiGameplayAbility> ActiveAbility;
    // Keep startup preloads alive through GC, so the first input never reloads an action clip.
    UPROPERTY(Transient) TArray<TObjectPtr<UAnimMontage>> ResidentMontages;
    UPROPERTY(Transient) TArray<TObjectPtr<UAnimSequence>> ResidentSequences;
    TMap<ESamuraiActionId, FGameplayAbilitySpecHandle> AbilityHandles;
    TSet<ESamuraiActionId> HeldActions;
    // Each authored group may damage an actor once per activation, even if its window reopens.
    TMap<FName, TSet<TWeakObjectPtr<AActor>>> HitActorsByGroup;
    FName ActiveHitGroup = NAME_None;
    float DamageWindowMultiplier = 0.f;
    bool bDamageWindowOpen = false;
    ESamuraiActionId BufferedAction = ESamuraiActionId::None;
    ESamuraiActionId LastLightAction = ESamuraiActionId::None;
    FVector BufferedDirection = FVector::ZeroVector;
    FVector RequestedDirection = FVector::ForwardVector;
    FVector MovementIntentDirection = FVector::ZeroVector;
    float MovementIntentMagnitude = 0.f;
    float ActionStartYaw = 0.f;
    double BufferExpiresAt = 0.;
    double LastLightEndedAt = -100.;
    bool bTransitioning = false;
    bool bResolvingIntents = false;
    mutable bool bPreflighting = false;
    // Activation-scoped blend, without delaying input or altering the dodge clock.
    bool bStartingHitRecoveryDodge = false;
    bool bBufferedFreshBlock = false;
    bool bShuttingDown = false;
    FTimerHandle BufferTimer;
    FDelegateHandle HealthChangedHandle;
};
