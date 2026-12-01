#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiAttackHitPauseComponent.generated.h"

class UAnimInstance;
class UAnimMontage;
class USkeletalMeshComponent;
struct FAnimMontageInstance;

/** Confirmed-hit feedback: low/mid slowdown, high-tier attacker and victim animation freeze. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiAttackHitPauseComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiAttackHitPauseComponent();
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Deactivate() override;
    void ConfirmLightHit(UAnimMontage* Montage, int32 Serial, FName HitGroup, ESamuraiActionId Action, AActor* Victim);
    UFUNCTION(BlueprintCallable, Category="Samurai|Attack Hit Pause") void ClearHitPause();
    /** Authoritative real-time window; an expired/stopped montage cannot earn a Just. */
    UFUNCTION(BlueprintPure, Category="Samurai|Attack Hit Pause") bool IsInputWindowOpen(int32 Serial) const;
    UFUNCTION(BlueprintPure, Category="Samurai|Attack Hit Pause") float GetInputWindowSecondsRemaining() const;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Hit Pause", meta=(ClampMin="0", ClampMax="0.12", Units="s")) float Light1Seconds = .045f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Hit Pause", meta=(ClampMin="0", ClampMax="0.12", Units="s")) float Light2Seconds = .055f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Hit Pause", meta=(ClampMin="0", ClampMax="0.12", Units="s")) float Light3Seconds = .070f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Hit Pause", meta=(ClampMin="0.02", ClampMax="1")) float PlayRateMultiplier = .15f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") bool bHitPauseActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") bool bFullHitStopActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") int32 VictimFreezeCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") int32 VictimRestoreCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") int32 HitPauseCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") int32 HitPauseRestoreCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") float LastOriginalPlayRate = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") float LastAppliedPlayRate = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") float LastHitPauseSeconds = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Hit Pause") int32 MontageInstanceId = INDEX_NONE;
private:
    FAnimMontageInstance* ResolveInstance() const;
    double PauseClock() const;
    void FreezeVictim(AActor* Victim);
    void RestoreVictims(bool bAll);
    struct FVictimFreeze
    {
        TWeakObjectPtr<AActor> Actor;
        TWeakObjectPtr<USkeletalMeshComponent> Mesh;
        float OriginalRate = 1.f;
    };
    TArray<FVictimFreeze> FrozenVictims;
    TWeakObjectPtr<UAnimInstance> SlowedAnim;
    TWeakObjectPtr<UAnimMontage> SlowedMontage;
    int32 SlowedSerial = INDEX_NONE;
    int32 SeenSerial = INDEX_NONE;
    TSet<FName> SeenGroups;
    double EndsAt = 0.;
};
