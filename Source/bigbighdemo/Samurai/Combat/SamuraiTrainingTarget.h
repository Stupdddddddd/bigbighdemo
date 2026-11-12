#pragma once

#include "CoreMinimal.h"
#include "Samurai/SamuraiFocusTarget.h"
#include "AbilitySystemInterface.h"
#include "GameplayTagContainer.h"
#include "SamuraiTrainingTarget.generated.h"

class UAbilitySystemComponent;
class USamuraiCombatAttributeSet;
class UCapsuleComponent;
class USamuraiAirborneReactionComponent;
struct FOnAttributeChangeData;

UENUM(BlueprintType)
enum class ESamuraiPracticeAttackPhase : uint8
{
    Disabled,
    Waiting,
    Windup,
    Active,
    Cooldown,
    Suspended
};

/** Damageable training marker. The original camera-only focus target remains unchanged. */
UCLASS(Blueprintable)
class BIGBIGHDEMO_API ASamuraiTrainingTarget : public ASamuraiFocusTarget, public IAbilitySystemInterface
{
    GENERATED_BODY()
public:
    ASamuraiTrainingTarget();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

    UFUNCTION(BlueprintPure, Category="Samurai|Training")
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
    UFUNCTION(BlueprintPure, Category="Samurai|Training") float GetHealth() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Training") float GetMaxHealth() const;
    /** Explicit reset only: damage and death never schedule automatic regeneration. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Training") void ResetTarget();
    /** Explicit opt-in practice attack. This never regenerates target or player health. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Training") void SetGuardPracticeEnabled(bool bEnabled);
    UFUNCTION(BlueprintPure, Category="Samurai|Training") bool IsGuardPracticeEnabled() const { return bGuardPracticeEnabled; }

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<UAbilitySystemComponent> ASC;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<USamuraiCombatAttributeSet> CombatAttributes;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<USamuraiAirborneReactionComponent> AirborneReaction;
    /** Feet-origin actor, 65cm wide and 160cm tall, matching the existing marker silhouette. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<UCapsuleComponent> HitCapsule;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Training", meta=(ClampMin="1")) float StartingHealth = 300.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Training") bool bIsDead = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Training")
    ESamuraiPracticeAttackPhase PracticeAttackPhase = ESamuraiPracticeAttackPhase::Disabled;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Guard Practice", meta=(ClampMin="100", ClampMax="600"))
    float PracticeAttackRange = 350.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Guard Practice", meta=(ClampMin="0.2", ClampMax="3"))
    float PracticeWindupSeconds = .65f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Guard Practice", meta=(ClampMin="0.03", ClampMax="0.5"))
    float PracticeActiveSeconds = .12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Guard Practice", meta=(ClampMin="1", ClampMax="10"))
    float PracticeAttackInterval = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Guard Practice", meta=(ClampMin="1", ClampMax="100"))
    float PracticeDamage = 10.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Training")
    int32 PracticeAttackSerial = 0;

private:
    void OnHealthChanged(const FOnAttributeChangeData& Change);
    void HandleDeath();
    void SweepPracticeAttack();
    void DrawPracticeTelegraph() const;
    FDelegateHandle HealthChangedHandle;
    FGameplayTag DeadTag;
    bool bResetting = false;
    bool bInitialMarkerVisibility = true;
    bool bGuardPracticeEnabled = false;
    float PracticePhaseElapsed = 0.f;
    FVector PracticeAttackDirection = FVector::ForwardVector;
    TSet<TWeakObjectPtr<AActor>> PracticeHitActors;
};
