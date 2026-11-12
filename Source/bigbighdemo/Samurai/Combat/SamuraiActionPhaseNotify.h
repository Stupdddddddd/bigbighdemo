#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiActionPhaseNotify.generated.h"

/** Place Active, Recovery and End (None) on an action montage's timeline. */
UCLASS(meta=(DisplayName="Samurai Action Phase"))
class BIGBIGHDEMO_API USamuraiActionPhaseNotify : public UAnimNotify
{
    GENERATED_BODY()
public:
    USamuraiActionPhaseNotify();
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai") ESamuraiActionPhase Phase = ESamuraiActionPhase::Active;
    virtual FString GetNotifyName_Implementation() const override;
    virtual void BranchingPointNotify(FBranchingPointNotifyPayload& Payload) override;
};
