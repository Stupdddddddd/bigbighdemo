#include "SamuraiCombatAttributeSet.h"
#include "GameplayEffectExtension.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatTags.h"
#include "SamuraiEnergyComponent.h"

USamuraiCombatAttributeSet::USamuraiCombatAttributeSet()
{
    InitMaxHealth(100.f);
    InitHealth(100.f);
    InitMaxEnergy(100.f);
    InitEnergy(0.f);
}

void USamuraiCombatAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
    Super::PreAttributeChange(Attribute, NewValue);
    if (Attribute == GetMaxEnergyAttribute()) NewValue = FMath::Max(1.f, NewValue);
    else if (Attribute == GetEnergyAttribute()) NewValue = FMath::Clamp(NewValue, 0.f, FMath::Max(1.f, GetMaxEnergy()));
    if (Attribute == GetMaxHealthAttribute()) NewValue = FMath::Max(1.f, NewValue);
    else if (Attribute == GetHealthAttribute()) NewValue = FMath::Clamp(NewValue, 0.f, FMath::Max(1.f, GetMaxHealth()));
}

void USamuraiCombatAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
    Super::PreAttributeBaseChange(Attribute, NewValue);
    if (Attribute == GetMaxEnergyAttribute()) NewValue = FMath::Max(1.f, NewValue);
    else if (Attribute == GetEnergyAttribute()) NewValue = FMath::Clamp(NewValue, 0.f, FMath::Max(1.f, GetMaxEnergy()));
    if (Attribute == GetMaxHealthAttribute()) NewValue = FMath::Max(1.f, NewValue);
    else if (Attribute == GetHealthAttribute()) NewValue = FMath::Clamp(NewValue, 0.f, FMath::Max(1.f, GetMaxHealth()));
}

void USamuraiCombatAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
    Super::PostGameplayEffectExecute(Data);
    if (Data.EvaluatedData.Attribute == GetEnergyAttribute() || Data.EvaluatedData.Attribute == GetMaxEnergyAttribute())
        SetEnergy(FMath::Clamp(GetEnergy(),0.f,GetMaxEnergy()));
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
    {
        if (Combat->TryDefendIncomingDamage(-Data.EvaluatedData.Magnitude, Data.EffectSpec.GetContext().GetOriginalInstigator(),Data.EffectSpec.GetContext().GetHitResult())) return false;
    }
    // Only targets without the combat arbiter use the legacy tag-only defense.
    // Guard can retain its pose/tag at zero energy while no longer stopping damage.
    else if (TargetASC->HasMatchingGameplayTag(SamuraiTags::Blocking)) return false;
    if (const USamuraiEnergyComponent* EnergySystem = Avatar ? Avatar->FindComponentByClass<USamuraiEnergyComponent>() : nullptr)
        Data.EvaluatedData.Magnitude *= EnergySystem->GetIncomingDamageMultiplier();
    return true;
}
