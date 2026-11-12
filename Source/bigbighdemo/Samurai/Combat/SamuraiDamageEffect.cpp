#include "SamuraiDamageEffect.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatTags.h"

USamuraiDamageEffect::USamuraiDamageEffect()
{
    DurationPolicy = EGameplayEffectDurationType::Instant;
    FGameplayModifierInfo& Modifier = Modifiers.AddDefaulted_GetRef();
    Modifier.Attribute = USamuraiCombatAttributeSet::GetHealthAttribute();
    Modifier.ModifierOp = EGameplayModOp::Additive;
    FSetByCallerFloat Magnitude;
    Magnitude.DataTag = SamuraiTags::DamageAmount;
    Modifier.ModifierMagnitude = FGameplayEffectModifierMagnitude(Magnitude);
}
