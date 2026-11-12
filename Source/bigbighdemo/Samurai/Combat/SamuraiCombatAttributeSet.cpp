#include "SamuraiCombatAttributeSet.h"
#include "GameplayEffectExtension.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatTags.h"

USamuraiCombatAttributeSet::USamuraiCombatAttributeSet()
{
    InitMaxHealth(100.f);
    InitHealth(100.f);
}

void USamuraiCombatAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
    Super::PreAttributeChange(Attribute, NewValue);
    if (Attribute == GetMaxHealthAttribute()) NewValue = FMath::Max(1.f, NewValue);
    else if (Attribute == GetHealthAttribute()) NewValue = FMath::Clamp(NewValue, 0.f, FMath::Max(1.f, GetMaxHealth()));
}

void USamuraiCombatAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
    Super::PreAttributeBaseChange(Attribute, NewValue);
    if (Attribute == GetMaxHealthAttribute()) NewValue = FMath::Max(1.f, NewValue);
    else if (Attribute == GetHealthAttribute()) NewValue = FMath::Clamp(NewValue, 0.f, FMath::Max(1.f, GetMaxHealth()));
}

void USamuraiCombatAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
    Super::PostGameplayEffectExecute(Data);
    if (Data.EvaluatedData.Attribute == GetHealthAttribute() || Data.EvaluatedData.Attribute == GetMaxHealthAttribute())
        SetHealth(FMath::Clamp(GetHealth(), 0.f, GetMaxHealth()));
}

bool USamuraiCombatAttributeSet::PreGameplayEffectExecute(FGameplayEffectModCallbackData& Data)
{
    if (!Super::PreGameplayEffectExecute(Data)) return false;
    // Resolve defenses on the receiver, before a real negative Health modifier is
    // committed. Sources must not zero blocked damage: that would erase the hit event.
    if (Data.EvaluatedData.Attribute != GetHealthAttribute() || Data.EvaluatedData.ModifierOp != EGameplayModOp::Additive
        || Data.EvaluatedData.Magnitude >= 0.f) return true;
    UAbilitySystemComponent* TargetASC = GetOwningAbilitySystemComponent();
    if (!FMath::IsFinite(Data.EvaluatedData.Magnitude) || !TargetASC
        || TargetASC->HasMatchingGameplayTag(SamuraiTags::Dead)
        || TargetASC->HasMatchingGameplayTag(SamuraiTags::Invulnerable)) return false;
    AActor* Avatar = TargetASC->GetAvatarActor();
    if (USamuraiCombatComponent* Combat = Avatar ? Avatar->FindComponentByClass<USamuraiCombatComponent>() : nullptr)
        if (Combat->TryDefendIncomingDamage(-Data.EvaluatedData.Magnitude, Data.EffectSpec.GetContext().GetOriginalInstigator())) return false;
    // Retain tag-only blocking for non-character GAS targets.
    return !TargetASC->HasMatchingGameplayTag(SamuraiTags::Blocking);
}
