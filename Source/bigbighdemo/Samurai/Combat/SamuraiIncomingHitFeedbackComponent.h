#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiIncomingHitFeedbackComponent.generated.h"

class UAnimInstance;
class UAnimMontage;
class UAudioComponent;
class UMaterialInterface;
class UProceduralMeshComponent;
class USoundBase;
class USamuraiEnemyMove;
struct FAnimMontageInstance;

UENUM(BlueprintType)
enum class ESamuraiIncomingContactKind : uint8 { Damage, Block, Tap };

UENUM(BlueprintType)
enum class ESamuraiIncomingKnockdownState : uint8 { None, Airborne, Grounded, GettingUp };

/** Presentation for confirmed enemy contacts. Never submits damage or changes defense/input clocks. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiIncomingHitFeedbackComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintPure, Category="Samurai|Incoming Feedback") float GetKnockdownAirBrakingScale() const;
    USamuraiIncomingHitFeedbackComponent();
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void Deactivate() override;

    /** Called after one real sweep has resolved GAS health/defense. Precision Counter deliberately bypasses this route. */
    void ConfirmIncomingContact(AActor* Attacker, const FHitResult& Hit, int32 AttackSerial, FName HitGroup,
        ESamuraiIncomingContactKind Kind, float AuthoredDamage, float AppliedDamage, const USamuraiEnemyMove* ContactMove = nullptr);
    UFUNCTION(BlueprintCallable, Category="Samurai|Incoming Feedback") void ClearFeedback();
    UFUNCTION(BlueprintPure, Category="Samurai|Incoming Feedback") bool IsStrongHitReacting() const { return bStrongHitReactionActive || IsIncomingKnockdownActive(); }
    UFUNCTION(BlueprintPure, Category="Samurai|Incoming Feedback") bool IsLightHitRecoilActive() const;
    bool IsReactionInputProtected() const { return IsStrongHitReacting() || IsLightHitRecoilActive(); }
    UFUNCTION(BlueprintPure, Category="Samurai|Incoming Feedback") bool IsIncomingKnockdownActive() const { return KnockdownState != ESamuraiIncomingKnockdownState::None; }
    /** Only ASamuraiCharacter's genuine CMC landing callback may begin the grounded phase. */
    void NotifyLanded(const FHitResult& Hit);
    ESamuraiActionResponse GetReactionResponse(ESamuraiActionId Action) const;
    void CancelReactionForAction(ESamuraiActionId Action);
    float GetKnockdownCancelDelayRemaining() const;
    float GetProtectedInputBufferSeconds() const;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="0", ClampMax="0.4", Units="s")) float KnockdownOtherActionDelay = .18f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") bool bLightHitReactionActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 LightHitReactionCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 HyperArmorContactCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 LightHitCancelCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") ESamuraiActionId LastLightHitInterruptedAction = ESamuraiActionId::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") ESamuraiActionPhase LastLightHitInterruptedPhase = ESamuraiActionPhase::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") bool bLightHitInterruptedProtectedGuard = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 KnockdownCancelCount = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback") bool bEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="0.0", ClampMax="0.12")) float LightHitStopSeconds = .055f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="0.0", ClampMax="0.12")) float HeavyHitStopSeconds = .080f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="0.02", ClampMax="1.0")) float HitStopPlayRateMultiplier = .12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="1.0")) float HeavyDamageThreshold = 20.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="0.0", ClampMax="1.0")) float DamageVolume = .70f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="0.0", ClampMax="1.0")) float BlockVolume = .22f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="0.0", ClampMax="1.0")) float TapVolume = .42f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="0.0", ClampMax="2.0")) float CameraStrength = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback", meta=(ClampMin="1", ClampMax="10")) float GuardSparkScale = 5.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback") TSoftObjectPtr<UMaterialInterface> SparkMaterialAsset;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback") TSoftObjectPtr<UMaterialInterface> PulseMaterialAsset;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback") TSoftObjectPtr<USoundBase> DamageSoundAsset;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Incoming Feedback") TSoftObjectPtr<USoundBase> GuardSoundAsset;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 ConfirmedContactCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 DamageFeedbackCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 BlockFeedbackCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 TapFeedbackCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 HitStopCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 HitStopRestoreCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 SoundRequestCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") bool bHitStopActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") bool bAudioPlaying = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") bool bAssetsReady = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 ActiveVisualCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") float LastHitStopSeconds = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") bool bReceiverHitStopActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 ReceiverHitStopCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 ReceiverHitStopRestoreCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 LightHitRecoilCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") float LastLightHitRecoilDistance = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") FVector LastContactPoint = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") ESamuraiIncomingContactKind LastContactKind = ESamuraiIncomingContactKind::Damage;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") bool bStrongHitReactionActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 StrongHitReactionCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") float LastStrongHitKnockbackDistance = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") ESamuraiIncomingKnockdownState KnockdownState = ESamuraiIncomingKnockdownState::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 KnockdownCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 KnockdownLandingCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 KnockdownGetUpCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") int32 KnockdownFinishedCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Incoming Feedback|Debug") float KnockdownPeakHeight = 0.f;

private:
    struct FSeenAttack { int32 Serial = INDEX_NONE; TSet<FName> Groups; };
    struct FContactPulse
    {
        FVector Point;
        FVector Normal;
        double Started = 0.;
        float Strength = 1.f;
        int32 Seed = 0;
        ESamuraiIncomingContactKind Kind = ESamuraiIncomingContactKind::Damage;
    };
    bool OwnerAlive() const;
    bool CounterOwnsPresentation() const;
    void StartHitStop(AActor* Attacker, int32 Serial, bool bHeavy);
    void RestoreHitStop();
    void RestoreReceiverHitStop();
    FAnimMontageInstance* ResolveSlowedInstance() const;
    void StartStrongHitReaction(AActor* Attacker, const USamuraiEnemyMove* Move);
    void StartLightHitReaction(AActor* Attacker, const USamuraiEnemyMove* Move);
    void TickLightHitRecoil();
    void ClearLightHitReaction();
    TWeakObjectPtr<UAnimMontage> LightHitMontage;
    int32 LightHitInstanceId = INDEX_NONE;
    double LightHitEndsAt = -1.;
    uint16 LightHitRootMotionId = 0;
    bool bLightRecoilPending = false;
    FVector LightRecoilDirection = FVector::ZeroVector;
    float LightRecoilSeconds = .32f;
    double KnockdownLandedAt = -1.;
    void ClearStrongHitReaction();
    void StartKnockdown(AActor* Attacker, const USamuraiEnemyMove* Move, FVector ImpactOrigin);
    bool PlayKnockdownMontage(UAnimMontage* Montage, float PlayRate);
    void TickKnockdown();
    void ClearKnockdown(bool bFinished = false, float BlendOutSeconds = .08f);
    void RebuildVisuals(double Now);
    TMap<TWeakObjectPtr<AActor>, FSeenAttack> SeenAttacks;
    TArray<FContactPulse> Pulses;
    TWeakObjectPtr<AActor> SlowedAttacker;
    TWeakObjectPtr<UAnimInstance> SlowedAnim;
    TWeakObjectPtr<UAnimMontage> SlowedMontage;
    int32 SlowedInstanceId = INDEX_NONE;
    int32 SlowedAttackSerial = INDEX_NONE;
    float OriginalPlayRate = 1.f;
    float AppliedPlayRate = 1.f;
    double HitStopEndsAt = 0.;
    TWeakObjectPtr<UAnimInstance> SlowedReceiverAnim;
    TWeakObjectPtr<UAnimMontage> SlowedReceiverMontage;
    int32 SlowedReceiverInstanceId = INDEX_NONE;
    float ReceiverOriginalPlayRate = 1.f;
    float ReceiverAppliedPlayRate = 1.f;
    TWeakObjectPtr<UAnimMontage> StrongHitMontage;
    int32 StrongHitInstanceId = INDEX_NONE;
    uint16 StrongHitRootMotionId = 0;
    double StrongHitEndsAt = 0.;
    TWeakObjectPtr<const USamuraiEnemyMove> KnockdownMove;
    TWeakObjectPtr<UAnimMontage> KnockdownMontage;
    int32 KnockdownInstanceId = INDEX_NONE;
    double KnockdownPhaseEndsAt = 0.;
    double KnockdownStartedAt = 0.;
    float KnockdownStartZ = 0.f;
    bool bKnockdownObservedFalling = false;
    FVector RenderOrigin = FVector::ZeroVector;
    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> EffectMesh;
    UPROPERTY(Transient) TObjectPtr<UAudioComponent> ContactAudio;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> SparkMaterial;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> PulseMaterial;
    UPROPERTY(Transient) TObjectPtr<USoundBase> DamageSound;
    UPROPERTY(Transient) TObjectPtr<USoundBase> GuardSound;
};
