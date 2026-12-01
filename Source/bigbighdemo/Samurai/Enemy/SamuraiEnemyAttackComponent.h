#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiEnemyAttackComponent.generated.h"

class UAudioComponent;
class UParticleSystemComponent;

class USamuraiEnemyMove;
class USkeletalMeshComponent;
class UAnimInstance;
class UAnimMontage;
class UCharacterMovementComponent;
struct FAnimMontageInstance;
struct FHitResult;

UENUM(BlueprintType)
enum class ESamuraiEnemyAttackPhase : uint8 { None, Windup, Active, Link, Recovery };

UENUM(BlueprintType)
enum class ESamuraiEnemyAttackEndReason : uint8 { None, Completed, Interrupted, TapParried, PrecisionParried, OwnerUnavailable };

/** Executes one montage-owned move, samples real fist poses and submits damage through the existing GAS receiver. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiEnemyAttackComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiEnemyAttackComponent();
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Deactivate() override;

    UFUNCTION(BlueprintCallable, Category="Samurai|Enemy") bool StartAttack(USamuraiEnemyMove* Move, AActor* Target);
    UFUNCTION(BlueprintCallable, Category="Samurai|Enemy") void CancelAttack(ESamuraiEnemyAttackEndReason Reason = ESamuraiEnemyAttackEndReason::Interrupted);
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") bool IsAttacking() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") bool IsComboDeflecting() const { return ComboResumeAt >= 0.; }
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") float GetComboDeflectionLeanDegrees() const;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 ComboContinuationCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") float AerialTrackingDistance = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") FVector AerialTrackedTarget = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") bool bAerialTargetCommitted = false;
    /** Execution phases use the actual montage source clock and authored hit intervals, including inter-hit gaps. */
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") ESamuraiEnemyAttackPhase GetAttackPhase() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") USamuraiEnemyMove* GetCurrentMove() const { return CurrentMove; }
    /** Position in the authored montage; single-sequence moves use the sequence's source seconds. */
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") float GetSourceTime() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") bool IsPrecisionParryWindowOpen() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") bool IsTapParryWindowOpen() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") int32 GetParryWindowCount() const { return PrecisionParryWindows.Num(); }
    /** Bounds in montage source seconds for the current attack. Each tap interval has the same centre and 1.5x width. */
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") bool GetParryWindowBounds(bool bTap, int32 WindowIndex, float& OutStart, float& OutEnd) const;
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") bool IsHitWindowOpen() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") bool HasPassedLastHitWindow() const;
    /** Receiver-side guard: unrelated effects from this actor cannot borrow an attack's parry window. */
    bool CanPrecisionParryContact(const AActor* Defender) const;
    bool CanTapParryContact(const AActor* Defender) const;
    /** Called only after the receiving player has confirmed a precision defense. */
    void OnPrecisionParried(AActor* Defender);
    /** Simple guard-entry deflection; does not grant the precision Counter stagger. */
    void OnTapParried(AActor* Defender);
    UFUNCTION(BlueprintPure, Category="Samurai|Enemy") bool WasPrecisionParried() const { return bWasPrecisionParried; }

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 AttackSerial = 0;
    /** Actual character translation scale locked at the latest attack start, retained for diagnostics after completion. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") float CommittedRootMotionScale = 1.f;
    /** Natural montage completion only; a cancelled/parried swing never advances the AI's attack burst. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 CompletedAttackCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 AttackEndCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 LastEndedAttackSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") TObjectPtr<USamuraiEnemyMove> LastEndedMove;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") ESamuraiEnemyAttackEndReason LastEndReason = ESamuraiEnemyAttackEndReason::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") double LastAttackEndedAt = -1.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 ConfirmedHitCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 ContactCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") double LastContactDetectedAt = -1.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") double LastContactResolvedAt = -1.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 ParriedCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 TapParriedCount = 0;
    /** Last receiver-confirmed ordinary block, retained across attacks. Match
     * both serial and defender before attributing a completed move to a block. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") int32 LastBlockedAttackSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") TWeakObjectPtr<AActor> LastBlockedDefender;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") float LastContactSourceTime = -1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Debug") FName LastContactGroup;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Landing") int32 GroundImpactCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Landing") int32 GroundEffectSpawnCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Landing") int32 GroundSoundPlayCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Landing") int32 LastGroundImpactSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Landing") float LastGroundImpactSourceTime = -1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Landing") FVector LastGroundImpactPoint = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Landing") FVector LastGroundFistPoint = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Enemy|Landing") TObjectPtr<UAudioComponent> GroundAudio;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Enemy|Debug") bool bDrawDebug = false;
    /** Reject teleports instead of sweeping a damaging corridor. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Enemy|Trace", meta=(ClampMin="50", Units="cm")) float MaximumTrackedDisplacement = 350.f;

private:
    struct FHitWindow
    {
        float Start = 0.f;
        float End = 0.f;
        float Radius = 16.f;
        float DamageMultiplier = 1.f;
        FName Group;
        FName Socket;
        FVector Offset = FVector::ZeroVector;
        FVector PreviousPosition = FVector::ZeroVector;
        bool bHasPreviousPose = false;
    };
    FAnimMontageInstance* ResolveInstance() const;
    bool CanOwnerAttack() const;
    bool ReadFistPose(const FHitWindow& Window, FVector& Position) const;
    bool HasClearDamagePath(const FHitResult& Hit) const;
    bool SweepWindow(const FHitWindow& Window, const FVector& From, const FVector& To, FHitResult& Hit) const;
    void ApplyContact(const FHitWindow& Window, const FHitResult& Hit, float HitSourceTime, int32 ExpectedSerial);
    void ResolveContact(const FHitWindow& Window, const FHitResult& Hit, float HitSourceTime, int32 ExpectedSerial);
    struct FDeferredContact
    {
        FHitWindow Window;
        FHitResult Hit;
        float SourceTime = 0.f;
        int32 Serial = INDEX_NONE;
        double ResolveAt = 0.;
    };
    TArray<FDeferredContact> DeferredContacts;
    void ClearRuntime();
    void ReleaseVerticalRootMotion();
    FTransform ApplyAerialTracking(const FTransform& RootMotion, UCharacterMovementComponent* Movement, float DeltaSeconds);
    FVector AerialTrackingVelocity = FVector::ZeroVector;
    TWeakObjectPtr<AActor> IgnoredAerialTravelTarget;
    void TryGroundImpact();
    void FinishAttack(ESamuraiEnemyAttackEndReason Reason);
    bool HasCurrentContact(const AActor* Defender) const;
    bool IsTimeParryable(float Position, bool bTap) const;

    UPROPERTY(Transient) TObjectPtr<USamuraiEnemyMove> CurrentMove;
    TWeakObjectPtr<USkeletalMeshComponent> Mesh;
    TWeakObjectPtr<UAnimInstance> Anim;
    TWeakObjectPtr<AActor> AttackTarget;
    TWeakObjectPtr<AActor> ContactTarget;
    TArray<FHitWindow> HitWindows;
    TArray<FVector2D> PrecisionParryWindows;
    TArray<FVector2D> TapParryWindows;
    TMap<FName, TSet<TWeakObjectPtr<AActor>>> HitActorsByGroup;
    int32 MontageInstanceId = INDEX_NONE;
    int32 ContactSerial = INDEX_NONE;
    float PreviousSourceTime = 0.f;
    double ComboResumeAt = -1.;
    float ComboResumeSourceTime = -1.f;
    float ContactSourceTime = -1.f;
    bool bAttackActive = false;
    bool bBlendingOut = false;
    bool bWasPrecisionParried = false;
    bool bOwnsRootMotionScale = false;
    bool bOwnsVerticalMovement = false;
    float PreviousRootMotionScale = 1.f;
    float GroundImpactTime = -1.f;
    FVector PreviousGroundFist = FVector::ZeroVector;
    bool bHasGroundFist = false;
    struct FGroundEffect { TWeakObjectPtr<UParticleSystemComponent> Component; double EndsAt = 0.; };
    TArray<FGroundEffect> GroundEffects;
};
