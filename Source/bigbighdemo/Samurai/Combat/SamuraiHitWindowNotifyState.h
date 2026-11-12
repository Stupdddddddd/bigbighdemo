#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "SamuraiHitWindowNotifyState.generated.h"

/** Damage is enabled only inside this authored montage interval, within the action's Active phase. */
UCLASS(meta=(DisplayName="Samurai Hit Window"))
class BIGBIGHDEMO_API USamuraiHitWindowNotifyState : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    USamuraiHitWindowNotifyState();

    /** Windows with the same group share target deduplication for the entire action. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai", meta=(ToolTip="A target can be hit once per group per action. Use another group for a separate hit of a multi-hit skill."))
    FName HitGroup = TEXT("Hit1");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai", meta=(ClampMin="0.001", ToolTip="Multiplies the action's base Damage. All windows in one HitGroup must use the same multiplier."))
    float DamageMultiplier = 1.f;

    virtual FString GetNotifyName_Implementation() const override;
    virtual void BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload) override;
    virtual void BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload) override;
};
