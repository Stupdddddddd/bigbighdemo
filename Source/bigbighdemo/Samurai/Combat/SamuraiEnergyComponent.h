#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameplayEffect.h"
#include "SamuraiEnergyComponent.generated.h"
class USamuraiEnergyConfig;
class UAbilitySystemComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UProceduralMeshComponent;
class ASamuraiCharacter;

UCLASS()
class BIGBIGHDEMO_API USamuraiEnergyDeltaEffect : public UGameplayEffect
{
    GENERATED_BODY()
public: USamuraiEnergyDeltaEffect();
};

UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiEnergyComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiEnergyComponent();
    void Initialize();
    virtual void TickComponent(float DeltaTime, ELevelTick Type, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    void ConfirmLightHit(float GainMultiplier = 1.f);
    void ConfirmPrecisionParry();
    void ConfirmTapParry();
    void ConfirmBlockHit();
    bool ConsumeForJustFinisher(int32 ActionSerial);
    UFUNCTION(BlueprintPure, Category="Energy") float GetEnergy() const;
    UFUNCTION(BlueprintPure, Category="Energy") float GetMaximumEnergy() const;
    UFUNCTION(BlueprintPure, Category="Energy") float GetEnergyFraction() const;
    UFUNCTION(BlueprintPure, Category="Energy") bool CanBlock() const;
    UFUNCTION(BlueprintPure, Category="Energy") int32 GetTier() const;
    UFUNCTION(BlueprintPure, Category="Energy|Visual") int32 GetVisualTier() const;
    UFUNCTION(BlueprintPure, Category="Energy") float GetAttackSpeedMultiplier() const;
    UFUNCTION(BlueprintPure, Category="Energy") float GetOutgoingDamageMultiplier() const;
    UFUNCTION(BlueprintPure, Category="Energy") float GetIncomingDamageMultiplier() const;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Energy") bool bEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Energy") TObjectPtr<USamuraiEnergyConfig> Config;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy") int32 LightAwards = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy") int32 PrecisionAwards = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy") int32 TapAwards = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy") int32 BlockCosts = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy") int32 FinisherSpendCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy") float TotalFinisherEnergySpent = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy") float TotalGuardDrain = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy|Visual") int32 TrailTriangles = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Energy|Visual") float BladeEmission = 0.f;
private:
    bool Alive() const;
    int32 LastFinisherSpendSerial = INDEX_NONE;
    void ChangeEnergy(float Delta);
    void UpdateVisuals(float RealDelta);
    void ClearVisuals();
    struct FBladeSample { FVector Base, Tip; double Time; int32 Tier, Serial; };
    TArray<FBladeSample> Samples;
    double LastRealTime = 0.;
    int32 LastVisualTier = INDEX_NONE;
    bool bWasScanning = false;
    UPROPERTY(Transient) TObjectPtr<ASamuraiCharacter> Player;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInterface>> OriginalMaterials;
    UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> GlowingMaterials;
    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> TrailMesh;
};
