#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiJustComponent.generated.h"

/** Earned, one-shot combo intent. Hit pause owns the window; the action arbiter owns execution. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiJustComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiJustComponent();
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    void NotifyActionStarted(ESamuraiActionId Id, int32 Serial);
    void NotifyActionEnded(bool bCancelled, bool bTransitioning);
    bool HandleLightPress();
    void NotifyActualHit(AActor* Target, int32 Serial);
    AActor* GetFinisherTarget() const;
    void ResetChain();
    UFUNCTION(BlueprintPure, Category="Samurai|Just") bool IsJustWindowOpen() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Just") ESamuraiActionId GetQueuedAction() const;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Just") int32 AttackTierSnapshot = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Just") bool bEnteredFromJust = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Just") int32 ConsecutiveHighJust = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Just") int32 JustSuccessCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Just") int32 FinisherUnlockCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Just") int32 FinisherActivationCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Just") float CurrentHitEnergyMultiplier = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Just") int32 LastAcceptedSerial = INDEX_NONE;
private:
    bool HasPendingIntent() const;
    ESamuraiActionId SourceAction = ESamuraiActionId::None;
    ESamuraiActionId QueuedAction = ESamuraiActionId::None;
    int32 SourceSerial = INDEX_NONE;
    double QueueExpiresAt = 0.;
    TWeakObjectPtr<AActor> LastHitTarget;
    TWeakObjectPtr<AActor> FinisherTarget;
    int32 LastHitSerial = INDEX_NONE;
};
