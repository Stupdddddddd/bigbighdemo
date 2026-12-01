#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiAirborneReactionComponent.generated.h"

class UCapsuleComponent;
class UCharacterMovementComponent;
class UAnimInstance;
class USamuraiCombatComponent;
struct FHitResult;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FiveParams(FSamuraiSlamGroundImpactSignature,
    AActor*, Attacker, AActor*, Victim, int32, CounterSerial, FVector, ImpactPoint, FVector, ImpactNormal);

UENUM(BlueprintType)
enum class ESamuraiAirborneReactionState : uint8
{
    Idle,
    Rising,
    Holding,
    Slamming,
    Falling,
    Rebounding
};

/** Authoritative, swept capsule reaction shared by training targets and Characters.
 *  The source actor + counter serial owns the reaction; stale commands cannot
 *  slam or cancel a newer counter. This component never applies damage.
 */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiAirborneReactionComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiAirborneReactionComponent();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

    UFUNCTION(BlueprintCallable, Category="Samurai|Airborne Reaction")
    bool LaunchFromCounter(AActor* Attacker, int32 CounterSerial, float Height = 300.f, float RiseSeconds = .36f, float HoldSeconds = .04f, float ForwardDistance = 125.f);
    UFUNCTION(BlueprintCallable, Category="Samurai|Airborne Reaction")
    bool SlamFromCounter(AActor* Attacker, int32 CounterSerial, float DownSeconds = .16f);
    UFUNCTION(BlueprintCallable, Category="Samurai|Airborne Reaction")
    bool CancelCounterReaction(AActor* Attacker, int32 CounterSerial);
    /** Withdraw the counter lease but keep a physical fall until the corpse lands. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Airborne Reaction") void HandleOwnerDeath();
    /** Explicit reset: sweep down to legal ground; never snap to an untested location. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Airborne Reaction") bool ResetToGround();
    UFUNCTION(BlueprintPure, Category="Samurai|Airborne Reaction") bool IsAirborne() const { return State != ESamuraiAirborneReactionState::Idle; }
    UFUNCTION(BlueprintPure, Category="Samurai|Airborne Reaction") AActor* GetCounterSource() const { return CounterSource.Get(); }
    /** Read-only movement ownership diagnostic; retained after release for validation. */
    uint8 GetSavedCharacterMovementMode() const { return SavedMovementMode; }

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction")
    ESamuraiAirborneReactionState State = ESamuraiAirborneReactionState::Idle;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction") int32 ActiveCounterSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction") float PeakHeight = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction") int32 LaunchCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction") int32 SlamCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction") int32 LandingCount = 0;
    /** A confirmed damaging Slam actually reached a blocking ground surface. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction|Ground Impact") int32 GroundImpactCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction|Ground Impact") int32 GroundReboundCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction|Ground Impact") float ReboundPeakHeight = 0.f;
    UPROPERTY(BlueprintAssignable, Category="Samurai|Airborne Reaction|Ground Impact") FSamuraiSlamGroundImpactSignature OnSlamGroundImpact;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Airborne Reaction|Ground Impact", meta=(ClampMin="1", ClampMax="80", Units="cm")) float GroundReboundHeight = 36.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Airborne Reaction|Ground Impact", meta=(ClampMin="0", ClampMax="120", Units="cm")) float GroundReboundDistance = 55.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Airborne Reaction|Ground Impact", meta=(ClampMin="0.15", ClampMax="0.6", Units="s")) float GroundReboundSeconds = .30f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Airborne Reaction") TObjectPtr<UCapsuleComponent> CollisionCapsule;
    /** Gravity for non-Characters and dead Characters; live released Characters use their original CMC gravity. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Airborne Reaction", meta=(ClampMin="100", ClampMax="4000", Units="cm/s^2"))
    float FallGravity = 980.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Airborne Reaction", meta=(ClampMin="500", ClampMax="6000", Units="cm/s"))
    float MaximumFallSpeed = 2600.f;

private:
    friend class USamuraiCombatComponent;
    /** Only the accepted, positive Slam-damage path may arm ground feedback. */
    bool ArmSlamGroundImpact(AActor* Attacker, int32 CounterSerial);
    void HandleGroundContact(const FHitResult& Hit);
    bool ResolveCapsule();
    bool OwnsReaction(AActor* Attacker, int32 CounterSerial) const;
    bool IsActorDead(const AActor* Actor) const;
    bool MoveSwept(const FVector& Delta, FHitResult& Hit);
    bool FindGround(FVector& ActorLandingLocation, FHitResult& Hit, float Distance = 20000.f) const;
    void BeginFall(bool bClearLease = true);
    void FinishLanding();
    void TakeCharacterControl();
    void ReleaseCharacterControl(bool bGrounded);
    void ClearMoveIgnore();
    void InvalidateLease();
    void Step(float DeltaTime);

    TWeakObjectPtr<AActor> CounterSource;
    TMap<TWeakObjectPtr<AActor>, int32> LatestLaunchSerialBySource;
    TWeakObjectPtr<AActor> IgnoredSource;
    TWeakObjectPtr<UCharacterMovementComponent> CharacterMovement;
    TWeakObjectPtr<UAnimInstance> ControlledAnim;
    FVector LaunchOrigin = FVector::ZeroVector;
    FVector LaunchTravel = FVector::UpVector * 300.f;
    FVector SlamOrigin = FVector::ZeroVector;
    FVector SlamLanding = FVector::ZeroVector;
    FVector LaunchDirection = FVector::ForwardVector;
    FVector ReboundOrigin = FVector::ZeroVector;
    FVector ReboundTravel = FVector::ZeroVector;
    float ReboundHeight = 36.f;
    float ReboundDuration = .30f;
    float LaunchHeight = 300.f;
    float RiseDuration = .36f;
    float HoldDuration = .04f;
    float SlamDuration = .16f;
    float PhaseElapsed = 0.f;
    float VerticalVelocity = 0.f;
    uint8 SavedMovementMode = 0;
    uint8 SavedCustomMovementMode = 0;
    uint8 SavedRootMotionMode = 0;
    bool bControllingCharacter = false;
    bool bSavedCharacterState = false;
    bool bSavedAnimState = false;
    bool bNativeCharacterFall = false;
    bool bAddedMoveIgnore = false;
    bool bSlamHasGround = false;
    bool bOwnerDead = false;
    bool bSlamGroundImpactArmed = false;
    bool bSlamGroundImpactConsumed = false;
};
