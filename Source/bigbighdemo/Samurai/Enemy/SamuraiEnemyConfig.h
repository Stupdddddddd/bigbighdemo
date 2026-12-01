#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SamuraiEnemyConfig.generated.h"

class USamuraiEnemyMove;
class UAnimMontage;

/** One enemy archetype. Individual attacks own their animation and notify timelines. */
UCLASS(BlueprintType)
class BIGBIGHDEMO_API USamuraiEnemyConfig : public UDataAsset
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Enemy") FText DisplayName;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Enemy", meta=(ClampMin="1")) float MaxHealth = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Attacks") TArray<TObjectPtr<USamuraiEnemyMove>> Moves;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions") TObjectPtr<UAnimMontage> HitReaction;
    /** Airborne backward reaction. The character's swept motion source owns translation. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry") TObjectPtr<UAnimMontage> TapParryReaction;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry") TObjectPtr<UAnimMontage> TapParryLandingMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry") TObjectPtr<UAnimMontage> TapParryCollapseMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry") TObjectPtr<UAnimMontage> TapParryStandUpMontage;
    /** Time from confirmed deflection until standing up begins. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry", meta=(ClampMin="0.2", ClampMax="3", Units="s")) float TapParryParalysisSeconds = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions") TObjectPtr<UAnimMontage> ParryReaction;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions") TObjectPtr<UAnimMontage> DeathMontage;
    /** Dedicated rooted-in-place reaction earned only by the fourth Just strike. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Just Finisher") TObjectPtr<UAnimMontage> JustStunMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Just Finisher", meta=(ClampMin="0.2", ClampMax="3", Units="s")) float JustStunSeconds = 1.1f;
    /** Optional pose overrides; otherwise use the existing backward-launch and landing montages. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Just Finisher") TObjectPtr<UAnimMontage> JustFinisherLaunchMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Just Finisher") TObjectPtr<UAnimMontage> JustFinisherLandingMontage;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Just Finisher", meta=(ClampMin="0", ClampMax="1200", Units="cm")) float JustFinisherLaunchDistance = 600.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Just Finisher", meta=(ClampMin="0", ClampMax="350", Units="cm")) float JustFinisherLaunchHeight = 120.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Just Finisher", meta=(ClampMin="0.2", ClampMax="2", Units="s")) float JustFinisherLaunchSeconds = .82f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Just Finisher", meta=(ClampMin="0.1", ClampMax="2", Units="s")) float JustFinisherRecoverySeconds = .60f;
    /** Maximum combined root/spine/chest angle for a normal light hit; zero disables the visual pulse. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Light Hit", meta=(ClampMin="0", ClampMax="12", Units="deg")) float LightHitReactionDegrees = 8.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Light Hit") bool bFullBodyLightHitReaction = true;
    /** Pose-only shudder. This never moves the character's collision capsule or extracts root motion. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Light Hit", meta=(ClampMin="0", ClampMax="5", Units="cm")) float LightHitBodyTranslation = 2.5f;
    /** One bounded pulse, including its small settle-back. Successive hits restart it without stacking. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Light Hit", meta=(ClampMin="0.08", ClampMax="0.4", Units="s")) float LightHitReactionSeconds = .24f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Perception", meta=(ClampMin="100", Units="cm")) float SightRadius = 1400.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Perception", meta=(ClampMin="100", Units="cm")) float LoseSightRadius = 1800.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Perception", meta=(ClampMin="10", ClampMax="180")) float VisionHalfAngle = 80.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Perception", meta=(ClampMin="0", Units="s")) float SightMemorySeconds = 2.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Movement", meta=(ClampMin="100", Units="cm")) float LeashRadius = 2400.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Movement", meta=(ClampMin="10", Units="cm/s")) float ChaseSpeed = 500.f;
    /** Approach one stable combat spacing; move choice never invents a different navigation goal. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="80", Units="cm")) float EngagementDistance = 155.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="1", ClampMax="20", Units="cm")) float EngagementAcceptanceRadius = 8.f;
    /** Leave close spacing only beyond the entry distance plus this margin. Attack eligibility still uses each move's range. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="10", ClampMax="100", Units="cm")) float EngagementHysteresis = 35.f;
    /** Brief facing correction before choosing moving spacing instead of waiting indefinitely. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0.05", ClampMax="0.5", Units="s")) float FacingAssessSeconds = .18f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0.1", ClampMax="6", Units="s")) float OrbitMinimumSeconds = 2.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0.1", ClampMax="2", Units="s")) float OrbitRetrySeconds = .4f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0.2", ClampMax="2", Units="s")) float RepositionTimeoutSeconds = .8f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0.1", ClampMax="0.5", Units="s")) float RepositionMinimumSeconds = .2f;
    /** After a completed Pressure move was truly blocked, briefly advance toward EngagementDistance before selecting again. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0.1", ClampMax="0.8", Units="s")) float GuardPressSeconds = .8f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0.05", ClampMax="1")) float MoveRepeatWeightMultiplier = .35f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0", ClampMax="1")) float EligibleSkipWeightBonus = .15f;
    /** A successor preference expires while chasing; it is not a permanently queued combo. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Boss", meta=(ClampMin="0.2", ClampMax="3", Units="s")) float FollowUpContextSeconds = 1.5f;
    /** Delay applies after observing an executed action, including when the boss is busy. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="0.1", ClampMax="0.5", Units="s")) float PlayerResponseDelayMin = .18f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="0.1", ClampMax="0.5", Units="s")) float PlayerResponseDelayMax = .25f;
    /** A cue expires if execution did not release a safe response opportunity. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="0.2", ClampMax="2", Units="s")) float PlayerCueLifetimeSeconds = 1.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="0.2", ClampMax="4", Units="s")) float PlayerCueCooldownSeconds = 1.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="0.2", ClampMax="2", Units="s")) float GuardObserveSeconds = .6f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="0.1", ClampMax="1", Units="s")) float RetreatObserveSeconds = .2f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="20", Units="cm/s")) float RetreatObserveSpeed = 60.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="1", ClampMax="5")) float GuardFinisherWeight = 3.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="1", ClampMax="5")) float RecoveryPressureWeight = 3.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="1", ClampMax="5")) float RetreatGapCloserWeight = 4.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Player Response", meta=(ClampMin="1", ClampMax="5")) float RepeatedTapFinisherWeight = 2.5f;
    /** Beyond this distance, pursue at ChaseSpeed; inside it, approach at ApproachSpeed. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Distance Bands", meta=(ClampMin="200", Units="cm")) float ApproachDistance = 650.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Distance Bands", meta=(ClampMin="10", Units="cm/s")) float ApproachSpeed = 420.f;
    /** Diagnostic band only. Each move's own MinRange/MaxRange determines whether it can start. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Distance Bands", meta=(ClampMin="50", Units="cm")) float MeleeEnterDistance = 180.f;
    /** Exit must exceed enter; hysteresis prevents chase/melee oscillation at one boundary. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Distance Bands", meta=(ClampMin="60", Units="cm")) float MeleeExitDistance = 200.f;
    /** Fallback desired spacing for moves without PreferredRange; clamped to the move's legal range. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Distance Bands", meta=(ClampMin="80", Units="cm")) float MeleeStandOffDistance = 150.f;
    /** Minimum interval for materially changed location goals. Actor pursuit is maintained by UE path following. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Movement", meta=(ClampMin="0.05", ClampMax="2", Units="s")) float PathRefreshSeconds = .25f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Movement", meta=(ClampMin="10", ClampMax="100", Units="cm")) float PositionGoalUpdateDistance = 40.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe") bool bEnableStrafe = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="10", Units="cm/s")) float StrafeSpeed = 220.f;
    /** Maximum orbit radius. Each short arc adjusts toward it gradually, without cutting through the target. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="100", Units="cm")) float OrbitDistance = 360.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="15", ClampMax="45", Units="deg")) float OrbitSegmentAngle = 25.f;
    /** Bound outward/inward spacing change per arc; close pressure keeps the chosen lateral direction. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="10", ClampMax="120", Units="cm")) float OrbitRadialStep = 60.f;
    /** Passive crowding escape. An actively advancing opponent uses the response thresholds below. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="50", Units="cm")) float ClosePressureDistance = 130.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="150", ClampMax="350", Units="cm")) float OrbitCloseResponseDistance = 210.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="0.05", ClampMax="0.5", Units="s")) float OrbitResponseSeconds = .15f;
    /** Retained for old assets only. The boss FSM never schedules an orbit by attack count. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Legacy Rhythm", meta=(ClampMin="1", ClampMax="8")) int32 BurstAttacksMin = 2;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Legacy Rhythm", meta=(ClampMin="1", ClampMax="8")) int32 BurstAttacksMax = 3;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="0.1", ClampMax="8", Units="s")) float StrafeSecondsMin = 5.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Strafe", meta=(ClampMin="0.1", ClampMax="8", Units="s")) float StrafeSecondsMax = 7.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Movement", meta=(ClampMin="0", Units="cm")) float MaxAttackHeightDifference = 100.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Movement", meta=(ClampMin="0")) float TurnSpeed = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Rhythm", meta=(ClampMin="0", Units="s")) float AlertSeconds = .65f;
    /** Legacy tuning retained for existing assets; the pressure controller does not add an observation wait. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Legacy Rhythm", meta=(ClampMin="0", Units="s")) float ObserveSeconds = 0.f;
    /** Extra pawn recovery after the authored montage tail; zero gives continuous pressure. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Rhythm", meta=(ClampMin="0", Units="s")) float BetweenAttacks = 0.f;
    /** Bound skips among currently legal candidates. Moves may override this budget; zero disables the bound. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Rhythm", meta=(ClampMin="0")) int32 MaxEligibleMoveSkips = 5;
    /** Landing/stand-up duration after the capsule actually reaches the floor. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry", meta=(ClampMin="0.05", Units="s")) float TapParryRecoverySeconds = .50f;
    /** Physical swept displacement away from the defender, in centimetres. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry", meta=(ClampMin="0", Units="cm")) float TapParryKnockbackDistance = 260.f;
    /** Time used to cover TapParryKnockbackDistance, in seconds; speed is distance / duration (cm/s). */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry", meta=(ClampMin="0.01", Units="s")) float TapParryKnockbackDuration = .56f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Reactions|Tap Parry", meta=(ClampMin="0", ClampMax="150", Units="cm")) float TapParryKnockbackHeight = 48.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Rhythm", meta=(ClampMin="0.05", Units="s")) float HitStaggerSeconds = .4f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Rhythm", meta=(ClampMin="0.1", Units="s")) float ParryStaggerSeconds = 1.5f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Rhythm", meta=(ClampMin="0.1", Units="s")) float LandingRecoverySeconds = .8f;
};
