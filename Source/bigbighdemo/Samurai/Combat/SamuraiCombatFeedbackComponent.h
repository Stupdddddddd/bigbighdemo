#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiCombatFeedbackComponent.generated.h"

class UAudioComponent;
class UMaterialInterface;
class UProceduralMeshComponent;
class USoundBase;
struct FHitResult;

/** Cosmetic only: cached blade poses stay invisible until confirmed positive Slam damage. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiCombatFeedbackComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiCombatFeedbackComponent();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

    void BeginCounter(int32 Serial);
    void ConfirmSlamImpact(const FHitResult& Hit, int32 Serial, float AppliedDamage);
    void EndCounter(int32 Serial, bool bImmediate);
    UFUNCTION() void HandleSlamGroundImpact(AActor* Attacker, AActor* Victim, int32 Serial, FVector Point, FVector Normal);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Feedback") TSoftObjectPtr<UMaterialInterface> TrailMaterialAsset;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Feedback") TSoftObjectPtr<UMaterialInterface> SoftMaterialAsset;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Feedback") TSoftObjectPtr<USoundBase> ImpactSoundAsset;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Feedback") TSoftObjectPtr<USoundBase> GroundSoundAsset;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Feedback", meta=(ClampMin="0.08", ClampMax="0.3", Units="s")) float TrailLifetime = .22f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Feedback", meta=(ClampMin="0", ClampMax="1")) float ImpactVolume = .8f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Feedback", meta=(ClampMin="0", ClampMax="1")) float GroundVolume = .6f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") int32 TrailCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") int32 ImpactCount = 0;
    /** Accepted audio cues, including -nosound. Actual playback is exposed separately. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") int32 ImpactSoundCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") int32 GroundImpactCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") int32 GroundSoundCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") int32 ActiveVisualCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") int32 ActiveAudioCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") bool bTrailVisible = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") bool bFeedbackAssetsReady = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") bool bAudioDeviceAvailable = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") FVector LastImpactPoint = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") FVector LastImpactVisualPoint = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") TObjectPtr<UAudioComponent> ImpactAudio;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Feedback") TObjectPtr<UAudioComponent> GroundAudio;

private:
    struct FBladeSample { FVector Base; FVector Tip; float SourceTime = 0.f; };
    struct FContactVisual
    {
        FVector Point;
        FVector Normal;
        double Started = 0.;
        int32 Seed = 0;
        bool bGround = false;
        float FootprintRadius = 0.f;
    };
    struct FCommittedGroundBatch
    {
        TSet<TWeakObjectPtr<AActor>> ConfirmedVictims;
        TSet<TWeakObjectPtr<AActor>> PendingVictims;
        double ExpiresAt = 0.;
        int32 LandedCount = 0;
        bool bSoundIssued = false;
    };
    bool SampleBlade(FBladeSample& Sample) const;
    void CacheBlade();
    void RebuildVisuals(double Now);
    void ClearVisualsAndAudio();
    void PruneGroundBatches(double Now, bool bClearAll = false);
    void UnbindGroundIfUnused(AActor* Victim);
    void UpdateAudioState();
    void PlaySpatialCue(UAudioComponent* Audio, USoundBase* Sound, FVector Point, float Volume);
    bool OwnerAlive() const;

    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> EffectMesh;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> TrailMaterial;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> SoftMaterial;
    UPROPERTY(Transient) TObjectPtr<USoundBase> ImpactSound;
    UPROPERTY(Transient) TObjectPtr<USoundBase> GroundSound;
    TArray<FBladeSample> BladeHistory;
    TArray<FBladeSample> VisibleTrail;
    TArray<FContactVisual> Contacts;
    // A confirmed physical slam survives ordinary recovery/cancellation. Keep
    // its landing receipt independent of whichever Counter is currently playing.
    TMap<int32,FCommittedGroundBatch> GroundBatches;
    FVector RenderOrigin = FVector::ZeroVector;
    int32 CounterSerial = INDEX_NONE;
    int32 LatestCounterSerial = INDEX_NONE;
    bool bAccepting = false;
    bool bMainImpactConfirmed = false;
    bool bTrailCounted = false;
    double TrailStarted = -1.;
    double EndFadeStarted = -1.;
    double CounterStarted = -1.;
};
