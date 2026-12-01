#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiAttackFacingComponent.generated.h"

class ASamuraiCharacter;

/** Selects one living opponent per attack; movement applies only its preparation yaw. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiAttackFacingComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiAttackFacingComponent();
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    void NotifyAttackStarted(ESamuraiActionId Id, int32 Serial);
    void ResetAttackFacing();
    bool HasAttackTarget() const { return bOwnsFacing; }
    bool GetDesiredYaw(float& OutYaw, float& OutTurnRate) const;
    UFUNCTION(BlueprintPure, Category="Samurai|Attack Facing") AActor* GetAttackTarget() const { return AttackTarget.Get(); }

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Facing", meta=(ClampMin="0", Units="cm")) float AssistRange = 700.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Facing", meta=(ClampMin="1", ClampMax="90", Units="deg")) float AssistHalfAngle = 60.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Facing", meta=(ClampMin="0", Units="cm")) float LockedRange = 1600.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Facing", meta=(ClampMin="0", Units="cm")) float MaximumHeightDifference = 250.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Facing", meta=(ClampMin="0", ClampMax="0.3", Units="s")) float PreparationTrackingSeconds = .18f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Attack Facing", meta=(ClampMin="0", Units="deg/s")) float PreparationTurnRate = 540.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Facing") int32 OwnedSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Facing") int32 TargetSelectionCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Facing") FName SelectionReason = NAME_None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Attack Facing") float StartYaw = 0.f;
private:
    bool IsEligible(const ASamuraiCharacter* Character, const AActor* Target, float Range, float Height) const;
    TWeakObjectPtr<AActor> AttackTarget;
    bool bOwnsFacing = false;
    bool bCounterFacing = false;
    float SelectedRange = 0.f;
    float SelectedHeight = 0.f;
};
