#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SamuraiEnemyMove.generated.h"

class UAnimMontage;
class UParticleSystem;
class USoundBase;

UENUM(BlueprintType)
enum class ESamuraiEnemyMoveRole : uint8 { Pressure, Finisher, GapCloser };

/** One editable move. Timing lives in the montage's Enemy Hit / Precision Parry notify tracks. */
UCLASS(BlueprintType)
class BIGBIGHDEMO_API USamuraiEnemyMove : public UDataAsset
{
    GENERATED_BODY()
public:
    /** Ground slam opts in; other damaging moves cannot interrupt a high-energy player. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Impact|Armor") bool bBreaksHighEnergyArmor = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move") FText DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move", meta=(MultiLine=true)) FText DesignNotes;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move") TObjectPtr<UAnimMontage> Montage;
    /** Extra radius around the authored fist path. Does not extend hit/parry timing or bypass walls. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Hit Detection", meta=(ClampMin="0", ClampMax="40", Units="cm")) float HitRadiusPadding = 0.f;
    /** Rootless UpperBody montage; navigation retains the legs throughout the attack. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Moving Attack") bool bMovingUpperBodyAttack = false;
    /** Opt-in: tap consumes one swing, briefly recoils, then keeps this same attack instance. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Tap Continuation") bool bContinueAfterTapParry = false;
    /** Safe next-windup positions in montage seconds; include the final recovery entry. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Tap Continuation") TArray<float> TapContinuationTimes;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Tap Continuation") TObjectPtr<UAnimMontage> ComboDeflectionMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Tap Continuation", meta=(ClampMin="0.12", ClampMax="0.5", Units="s")) float ComboDeflectionSeconds = .22f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Tap Continuation", meta=(ClampMin="0", ClampMax="60", Units="cm")) float ComboDeflectionDistance = 20.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Tap Continuation", meta=(ClampMin="0", ClampMax="25", Units="deg")) float ComboDeflectionLeanDegrees = 14.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Moving Attack", meta=(ClampMin="50", ClampMax="600", Units="cm/s")) float MovingAttackSpeed = 350.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Moving Attack", meta=(ClampMin="90", ClampMax="200", Units="cm")) float MovingAttackStandOff = 125.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move", meta=(ClampMin="0.01")) float Damage = 12.f;
    /** Short input grace after the first real overlap; damage/feedback are committed once after this delay. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Contact", meta=(ClampMin="0", ClampMax="0.08", Units="s")) float ContactResolveDelay = .035f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move", meta=(ClampMin="0.1", ClampMax="3")) float PlayRate = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection", meta=(ClampMin="0", Units="cm")) float MinRange = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection", meta=(ClampMin="1", Units="cm")) float MaxRange = 230.f;
    /** Preferred starting centre distance inside this move's measured hit corridor; zero uses the archetype fallback. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection", meta=(ClampMin="0", Units="cm")) float PreferredRange = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Root Motion") bool bUsesAuthoredRootMotion = false;
    /** Own swept flying movement while the montage's authored Z trajectory runs. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Root Motion") bool bUsesVerticalRootMotion = false;
    /** Collision-swept horizontal correction; authored vertical motion remains untouched. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Aerial Tracking") bool bTrackAerialTarget = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Aerial Tracking") float AerialTrackingStart = .15f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Aerial Tracking") float AerialTargetLockTime = .95f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Aerial Tracking") float AerialTrackingEnd = 1.15f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Aerial Tracking", meta=(Units="cm/s")) float AerialTrackingMaxSpeed = 500.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Aerial Tracking", meta=(Units="cm")) float AerialTrackingStandOff = 160.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Aerial Tracking", meta=(Units="cm")) float AerialTrackingMaxDistance = 450.f;
    /** Montage time at which descent ends; release to floor/falling physics, also on every cancellation. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Root Motion", meta=(ClampMin="0", Units="s")) float RootMotionLandTime = 0.f;
    /** Measurements of the final montage, in actor-forward centimetres. These are not added to weapon reach a second time. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Move|Root Motion", meta=(Units="cm")) float RootMotionMinForward = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Move|Root Motion", meta=(Units="cm")) float RootMotionMaxForward = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Move|Root Motion", meta=(Units="cm")) float RootMotionEndForward = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Move|Root Motion", meta=(Units="cm")) float RootMotionForwardAtFirstHit = 0.f;
    /** Fit a committed gap closer to its starting distance. The target is never chased after commitment. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Root Motion") bool bScaleRootMotionToTarget = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Root Motion", meta=(ClampMin="80", ClampMax="250", Units="cm")) float RootMotionTargetStandOff = 130.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Root Motion", meta=(ClampMin="0.5", ClampMax="1.5")) float RootMotionScaleMin = .8f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Root Motion", meta=(ClampMin="0.5", ClampMax="1.5")) float RootMotionScaleMax = 1.25f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection", meta=(ClampMin="0")) float Weight = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection", meta=(ClampMin="0", Units="s")) float Cooldown = 2.f;
    /** Strong moves retain the full cooldown after completion or interruption, including a long deflected combo. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection") bool bCooldownAfterFinish = false;
    /** Tactical use, independent of hit/parry timing. Gap closers may start during approach. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection|Boss") ESamuraiEnemyMoveRole Role = ESamuraiEnemyMoveRole::Pressure;
    /** Preferred successors after natural completion, filtered by their actual range/cooldown before selection. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection|Boss") TArray<TObjectPtr<USamuraiEnemyMove>> FollowUpMoves;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection|Boss", meta=(ClampMin="1", ClampMax="5")) float FollowUpWeightMultiplier = 2.f;
    /** Extra vulnerable time AFTER the complete montage tail/blend. Zero still preserves authored recovery. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move|Recovery", meta=(ClampMin="0", ClampMax="2", Units="s")) float PostAttackRecoverySeconds = 0.f;
    /** Allows a short orbit after this move only if the player has opened space. Never overrides close pressure. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection|Boss") bool bPreferOrbitAfterFinish = false;
    /** Signature priority applies only among currently legal attacks; never reserves an out-of-range move. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection") bool bSignatureMove = false;
    /** Zero uses the archetype budget. Only genuinely range-eligible opportunities count. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Selection", meta=(ClampMin="0", ClampMax="20")) int32 MaxReadyMoveSkips = 0;
    /** Zero uses the defender's ordinary recoil. Confirmed blocks only; never Tap or precision. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Block", meta=(ClampMin="0", ClampMax="400", Units="cm")) float BlockRecoilDistance = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Block", meta=(ClampMin="0.05", ClampMax="0.8", Units="s")) float BlockRecoilSeconds = .35f;
    /** Actor facing may track the target only before this montage position. This is not a damage window. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Move", meta=(ClampMin="0", Units="s")) float TrackingEndTime = .25f;
    /** Zero uses the receiver's normal/heavy impact duration. Only actual health damage earns this pause. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact", meta=(ClampMin="0", ClampMax="0.12", Units="s")) float ImpactHitPauseSeconds = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact", meta=(ClampMin="0.02", ClampMax="1")) float ImpactHitPauseMultiplier = .12f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact", meta=(ClampMin="0", ClampMax="2")) float ImpactCameraStrength = 1.f;
    /** Presentation only: Enemy Ground Impact notify + physical floor confirmation. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing") TObjectPtr<UParticleSystem> GroundImpactEffect;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing") TObjectPtr<USoundBase> GroundImpactSound;
    /** Marker arms a physical fist-floor test; the capsule is not the impact anchor. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing") FName GroundImpactSocket = TEXT("hand_r");
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing", meta=(ClampMin="1", ClampMax="30", Units="cm")) float GroundImpactFistRadius = 12.f;
    /** Nonzero replaces skeletal hit sweeps with one defendable ground shock at the fist contact. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing", meta=(ClampMin="0", ClampMax="600", Units="cm")) float GroundImpactDamageRadius = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing", meta=(ClampMin="0.05", ClampMax="2")) float GroundImpactScale = .4f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing", meta=(ClampMin="0", ClampMax="1")) float GroundImpactVolume = .7f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing", meta=(ClampMin="0", ClampMax="2")) float GroundImpactCameraStrength = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Landing", meta=(ClampMin="100", ClampMax="2000", Units="cm")) float GroundImpactCameraRadius = 850.f;
    /** Optional move-specific deflection, captured before the attack is cancelled. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Deflection") TObjectPtr<UAnimMontage> TapParryReactionMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Deflection", meta=(ClampMin="0", ClampMax="1", Units="s")) float TapParryRecoverySeconds = 0.f;
    /** Optional player-skeleton FullBody montage. A real unguarded hit earns the short reaction; parries/blocks do not. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact") TObjectPtr<UAnimMontage> ImpactReactionMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact", meta=(ClampMin="0.1", ClampMax="0.8", Units="s")) float ImpactReactionSeconds = .45f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact", meta=(ClampMin="0", ClampMax="400", Units="cm")) float ImpactKnockbackDistance = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact", meta=(ClampMin="0.05", ClampMax="0.5", Units="s")) float ImpactKnockbackSeconds = .2f;
    /** Real health damage launches the player; actual ground contact starts down/get-up animation. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown") bool bKnocksPlayerDown = false;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Light Hit") TObjectPtr<UAnimMontage> PlayerLightHitMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Light Hit", meta=(ClampMin="0", ClampMax="200", Units="cm")) float PlayerLightHitRecoilDistance = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Light Hit", meta=(ClampMin="0.1", ClampMax="0.6", Units="s")) float PlayerLightHitRecoilSeconds = .32f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown") TObjectPtr<UAnimMontage> KnockdownAirMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown") TObjectPtr<UAnimMontage> KnockdownLandMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown") TObjectPtr<UAnimMontage> KnockdownGetUpMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown", meta=(ClampMin="0", ClampMax="1000", Units="cm/s")) float KnockdownHorizontalSpeed = 350.f;
    /** Optional level-ground flight distance. Uses current gravity and authored launch height; walls still truncate travel. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown", meta=(ClampMin="0", ClampMax="600", Units="cm")) float KnockdownHorizontalDistance = 0.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown", meta=(ClampMin="100", ClampMax="1200", Units="cm/s")) float KnockdownVerticalSpeed = 620.f;
    /** Fraction of ordinary airborne braking during this incoming launch only. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown", meta=(ClampMin="0", ClampMax="1")) float KnockdownAirBrakingScale = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown", meta=(ClampMin="0", ClampMax="1", Units="s")) float KnockdownGroundHoldSeconds = .25f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Impact|Knockdown", meta=(ClampMin="0.5", ClampMax="2")) float KnockdownGetUpPlayRate = 1.25f;
};
