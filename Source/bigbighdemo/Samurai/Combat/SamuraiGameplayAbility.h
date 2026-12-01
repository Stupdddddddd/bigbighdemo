#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiGameplayAbility.generated.h"

class USamuraiActionConfig;
class USamuraiCombatComponent;
class USamuraiHitWindowNotifyState;
class UAbilityTask_ApplyRootMotionMoveToForce;
class UAnimMontage;
class UAnimSequenceBase;

UCLASS()
class BIGBIGHDEMO_API USamuraiGameplayAbility : public UGameplayAbility
{
    GENERATED_BODY()
public:
    USamuraiGameplayAbility();
    virtual bool CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags = nullptr, const FGameplayTagContainer* TargetTags = nullptr, FGameplayTagContainer* OptionalRelevantTags = nullptr) const override;
    virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
    virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
    void ReleaseHeldAction();
    /** Toggle only this Block ability's owned defense tag while its presentation remains active. */
    void SetGuardDefenseEnabled(bool bEnabled);
    void Landed();
    ESamuraiActionPhase GetPhase() const { return Phase; }
    USamuraiActionConfig* GetDefinition() const { return Definition; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") UAnimMontage* GetActionMontage() const { return ActionMontage; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetMontagePosition() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetPhaseProgress() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetPhaseElapsed() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetPhaseSourceStart() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetPhaseSourceEnd() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") bool IsDamageWindowOpen() const { return bDamageWindowOpen; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetEnergyDamageMultiplier() const { return EnergyDamageMultiplier; }
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") float GetEnergySpeedMultiplier() const { return EnergySpeedMultiplier; }
    void HandlePhaseNotify(UAnimSequenceBase* Source, int32 InstanceId, ESamuraiActionPhase NewPhase);
    void HandleHitWindowBegin(UAnimSequenceBase* Source, int32 InstanceId, const USamuraiHitWindowNotifyState* Window);
    void HandleHitWindowEnd(UAnimSequenceBase* Source, int32 InstanceId, const USamuraiHitWindowNotifyState* Window);
private:
    void EnterPhase(ESamuraiActionPhase NewPhase);
    void AdvancePhase();
    void Finish();
    void RemoveActiveResources();
    void CloseDamageWindow();
    void AddOwnedTag(FGameplayTag Tag);
    void RemoveOwnedTag(FGameplayTag Tag);
    void OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 ExpectedSerial);
    void OnMontageEnded(UAnimMontage* Montage, bool bInterrupted, int32 ExpectedSerial);
    float GetEffectivePlayRate() const;
    bool MatchesMontage(UAnimMontage* Montage, int32 ExpectedSerial) const;
    UPROPERTY(Transient) TObjectPtr<USamuraiActionConfig> Definition;
    UPROPERTY(Transient) TObjectPtr<USamuraiCombatComponent> Combat;
    UPROPERTY(Transient) TObjectPtr<UAnimMontage> ActionMontage;
    UPROPERTY(Transient) TObjectPtr<UAbilityTask_ApplyRootMotionMoveToForce> DodgeTask;
    FGameplayTagContainer OwnedLooseTags;
    FTimerHandle PhaseTimer;
    ESamuraiActionPhase Phase = ESamuraiActionPhase::None;
    bool bReleased = false;
    bool bCleaningUp = false;
    bool bUseMontageTimeline = false;
    bool bDamageWindowOpen = false;
    // Montage owns notify objects; per-activation state belongs here, never on a shared asset notify.
    const USamuraiHitWindowNotifyState* CurrentHitWindow = nullptr;
    int32 MontageInstanceId = INDEX_NONE;
    int32 ActivationSerial = INDEX_NONE;
    float ActiveSourceStart = 0.f;
    float RecoverySourceStart = 0.f;
    float ActionSourceEnd = 0.f;
    float EffectiveInitialRate = 1.f;
    float EnergyDamageMultiplier = 1.f;
    float EnergySpeedMultiplier = 1.f;
    double PhaseStartedAt = 0.;
};
