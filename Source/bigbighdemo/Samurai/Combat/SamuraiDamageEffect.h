#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "SamuraiDamageEffect.generated.h"

/** Damage.Amount carries a negative additive Health delta. */
UCLASS()
class BIGBIGHDEMO_API USamuraiDamageEffect : public UGameplayEffect
{
    GENERATED_BODY()
public:
    USamuraiDamageEffect();
};
