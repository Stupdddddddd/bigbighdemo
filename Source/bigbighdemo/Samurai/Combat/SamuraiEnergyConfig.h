#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SamuraiEnergyConfig.generated.h"
class UMaterialInterface;

UCLASS(BlueprintType)
class BIGBIGHDEMO_API USamuraiEnergyConfig : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Energy", meta=(ClampMin="1")) float Maximum = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Energy", meta=(ClampMin="0")) float InitialEnergy = 100.f / 3.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Gain", meta=(ClampMin="0")) float LightHitGain = 4.f;
    /** Retained for old assets only. Precision now fills the current ASC energy maximum. */
    UPROPERTY(meta=(DeprecatedProperty, DeprecationMessage="Precision parry now fills current MaxEnergy.")) float PrecisionParryGain = 24.f;
    /** Retained for old assets only. Tap now awards one third of current ASC MaxEnergy. */
    UPROPERTY(meta=(DeprecatedProperty, DeprecationMessage="Tap parry now awards current MaxEnergy / 3.")) float TapParryGain = 6.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Just", meta=(ClampMin="1", ClampMax="4")) float JustLightHitGainMultiplier = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Just", meta=(ClampMin="0", ClampMax=".25", Units="s")) float JustHitPauseSeconds = .13f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Just", meta=(ClampMin=".01", ClampMax=".2")) float JustHitPauseRate = .04f;
    /** High tier mirrors SGCombat.json hitstop: first / ordinary follow-up / Just follow-up / all-perfect finish. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Just|High Energy", meta=(ClampMin="0", ClampMax=".5", Units="s")) float HighFirstHitStopSeconds = .20f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Just|High Energy", meta=(ClampMin="0", ClampMax=".5", Units="s")) float HighOrdinaryHitStopSeconds = .15f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Just|High Energy", meta=(ClampMin="0", ClampMax=".5", Units="s")) float HighJustHitStopSeconds = .25f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Just|High Energy", meta=(ClampMin="0", ClampMax=".5", Units="s")) float HighFinisherHitStopSeconds = .38f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cost", meta=(ClampMin="0")) float GuardDrainPerSecond = 4.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cost", meta=(ClampMin="0")) float BlockHitCost = 12.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tiers", meta=(ClampMin="1", ClampMax="2")) float AttackSpeedMultiplier = 1.25f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tiers", meta=(ClampMin="1", ClampMax="2")) float HighDamageMultiplier = 1.25f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tiers", meta=(ClampMin="1", ClampMax="2")) float HighIncomingDamageMultiplier = 1.25f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Visual") TArray<TObjectPtr<UMaterialInterface>> BladeMaterials;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Visual") TObjectPtr<UMaterialInterface> RibbonMaterial;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Visual", meta=(ClampMin="0", ClampMax="20")) float MediumEmission = 3.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Visual", meta=(ClampMin="0", ClampMax="30")) float HighEmission = 8.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Visual", meta=(ClampMin="0.04", ClampMax="0.5")) float MediumTrailSeconds = .12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Visual", meta=(ClampMin="0.04", ClampMax="0.5")) float HighTrailSeconds = .24f;
};
