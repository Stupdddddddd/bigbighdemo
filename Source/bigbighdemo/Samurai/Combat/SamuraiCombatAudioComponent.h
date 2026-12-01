#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiCombatAudioComponent.generated.h"

class UAudioComponent;
class USoundBase;

/** Short, authored combat sounds. Callers must confirm the action/contact before requesting a cue. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiCombatAudioComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiCombatAudioComponent();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    void BeginLightSwing(int32 Serial, FVector Point);
    bool ConfirmBlock(FVector Point);
    bool ConfirmTap(FVector Point);
    void ConfirmPrecision(int32 Serial, FVector Point);
    void ConfirmHit(FVector Point);
    void ConfirmJust(bool bFinisher, FVector Point);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Samurai|Combat Audio") TSoftObjectPtr<USoundBase> GuardMetalAsset;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Samurai|Combat Audio") TSoftObjectPtr<USoundBase> LightSwingAsset;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Samurai|Combat Audio") TSoftObjectPtr<USoundBase> SwordCutAsset;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Samurai|Combat Audio") TSoftObjectPtr<USoundBase> JustSuccessAsset;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Samurai|Combat Audio") TSoftObjectPtr<USoundBase> JustFinishAsset;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Combat Audio", meta=(ClampMin="0", ClampMax="1")) float JustVolume = .85f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Combat Audio", meta=(ClampMin="0", ClampMax="1")) float GuardVolume = .85f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Combat Audio", meta=(ClampMin="0", ClampMax="1")) float TapVolume = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Combat Audio", meta=(ClampMin="0", ClampMax="1")) float SwingVolume = .8f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Combat Audio", meta=(ClampMin="0", ClampMax="1")) float CutVolume = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") bool bAssetsReady = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") int32 SwingPlayCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") int32 BlockPlayCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") int32 TapPlayCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") int32 PrecisionPlayCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") int32 HitPlayCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") int32 JustPlayCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") int32 JustFinishPlayCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") FName LastPlayedAsset;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") FName LastPlayedCue;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Combat Audio") float LastPlayedVolume = 0.f;
    UFUNCTION(BlueprintPure, Category="Samurai|Combat Audio") int32 GetPlayingVoiceCount() const;
private:
    bool PlayCue(USoundBase* Sound, FVector Point, float Volume, FName Cue);
    int32 LastSwingSerial = INDEX_NONE;
    int32 LastPrecisionSerial = INDEX_NONE;
    int32 RecycleIndex = 0;
    UPROPERTY(Transient) TObjectPtr<USoundBase> GuardMetal;
    UPROPERTY(Transient) TObjectPtr<USoundBase> LightSwing;
    UPROPERTY(Transient) TObjectPtr<USoundBase> SwordCut;
    UPROPERTY(Transient) TObjectPtr<USoundBase> JustSuccess;
    UPROPERTY(Transient) TObjectPtr<USoundBase> JustFinish;
    UPROPERTY(Transient) TArray<TObjectPtr<UAudioComponent>> Voices;
};
