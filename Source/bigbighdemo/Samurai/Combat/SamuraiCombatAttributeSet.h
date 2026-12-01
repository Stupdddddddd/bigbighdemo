#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "SamuraiCombatAttributeSet.generated.h"

#define SAMURAI_ATTRIBUTE_ACCESSORS(ClassName, PropertyName) \
    GAMEPLAYATTRIBUTE_PROPERTY_GETTER(ClassName, PropertyName) \
    GAMEPLAYATTRIBUTE_VALUE_GETTER(PropertyName) \
    GAMEPLAYATTRIBUTE_VALUE_SETTER(PropertyName) \
    GAMEPLAYATTRIBUTE_VALUE_INITTER(PropertyName)

UCLASS()
class BIGBIGHDEMO_API USamuraiCombatAttributeSet : public UAttributeSet
{
    GENERATED_BODY()
public:
    USamuraiCombatAttributeSet();
    UPROPERTY(BlueprintReadOnly, Category="Combat") FGameplayAttributeData Health;
    SAMURAI_ATTRIBUTE_ACCESSORS(USamuraiCombatAttributeSet, Health)
    UPROPERTY(BlueprintReadOnly, Category="Combat") FGameplayAttributeData MaxHealth;
    SAMURAI_ATTRIBUTE_ACCESSORS(USamuraiCombatAttributeSet, MaxHealth)
    UPROPERTY(BlueprintReadOnly, Category="Combat|Energy") FGameplayAttributeData Energy;
    SAMURAI_ATTRIBUTE_ACCESSORS(USamuraiCombatAttributeSet, Energy)
    UPROPERTY(BlueprintReadOnly, Category="Combat|Energy") FGameplayAttributeData MaxEnergy;
    SAMURAI_ATTRIBUTE_ACCESSORS(USamuraiCombatAttributeSet, MaxEnergy)
    virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
    virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
    virtual bool PreGameplayEffectExecute(FGameplayEffectModCallbackData& Data) override;
    virtual void PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data) override;
};
