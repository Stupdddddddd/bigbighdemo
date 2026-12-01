#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Perception/AIPerceptionTypes.h"
#include "SamuraiBossTypes.h"
#include "SamuraiEnemyAIController.generated.h"

class UAIPerceptionComponent;
class UAISenseConfig_Sight;
class ASamuraiEnemyCharacter;
class USamuraiEnemyMove;

UENUM(BlueprintType)
enum class ESamuraiEnemyDistanceBand : uint8 { None, Far, Approach, Melee };

/** Native hierarchical boss FSM. Navigation belongs here; attack/reaction execution belongs to the pawn. */
UCLASS(Blueprintable)
class BIGBIGHDEMO_API ASamuraiEnemyAIController : public AAIController
{
    GENERATED_BODY()
public:
    ASamuraiEnemyAIController();
    virtual void OnPossess(APawn* Pawn) override;
    virtual void OnUnPossess() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void UpdateControlRotation(float DeltaTime, bool bUpdatePawn = true) override;
    void ConfigureEnemy();
    void NotifyDamaged(AActor* Source, bool bMayInterrupt = true);
    void StopEnemyLogic();
    UFUNCTION(BlueprintPure, Category="Enemy|AI") AActor* GetCombatTarget() const { return Target.Get(); }
    UFUNCTION(BlueprintPure, Category="Enemy|AI") bool IsCombatTargetVisible() const { return bVisible; }
    UFUNCTION(BlueprintPure, Category="Enemy|AI") bool IsStrafing() const { return bStrafeActive; }
    UFUNCTION(BlueprintPure, Category="Enemy|AI") USamuraiEnemyMove* GetPlannedMove() const;
    UFUNCTION(BlueprintPure, Category="Enemy|AI") int32 GetReadyMoveSkips(USamuraiEnemyMove* Move) const;
    UFUNCTION(BlueprintPure, Category="Enemy|AI") float GetMoveCooldownRemaining(USamuraiEnemyMove* Move) const;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<UAIPerceptionComponent> Senses;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") ESamuraiBossEncounterState EncounterState = ESamuraiBossEncounterState::Dormant;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") ESamuraiBossCombatState CombatState = ESamuraiBossCombatState::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") int32 TransitionSerial = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") FName LastTransitionReason;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") float StateElapsed = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") double StateDeadline = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") float EncounterStateElapsed = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") double EncounterDeadline = 0.;
    /** Pending observed behavior, with an explicit delay before it may affect a tactical decision. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") ESamuraiBossPlayerCue PendingPlayerCue = ESamuraiBossPlayerCue::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") int32 PlayerCueActionSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") double PlayerCueObservedAt = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") double PlayerCueReadyAt = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") double PlayerCueExpiresAt = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") int32 PlayerObservationCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") int32 PlayerResponseCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") ESamuraiBossPlayerCue LastPlayerResponse = ESamuraiBossPlayerCue::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") int32 LastPlayerResponseActionSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") double LastPlayerResponseObservedAt = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") double LastPlayerResponseReadyAt = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") double LastPlayerResponseAt = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") FName LastPlayerResponseReason;
    /** False when bounded move fairness overruled the soft behavioral preference. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") bool bLastPlayerResponseMatchedRole = false;
    /** Only true after observing the entire attack from Windup with no real damage application. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Player Response") bool bLastPlayerResponseWasWhiff = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") bool bHasDeferredEncounterExit = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") ESamuraiBossEncounterState DeferredEncounterState = ESamuraiBossEncounterState::Dormant;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") FVector LastSeenLocation = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Boss FSM") double LastSeenTime = -100.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") int32 NavigationFailures = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") int32 NavRequestCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") int32 NavGoalUpdateCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") int32 NavReuseCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") int32 NavStopCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") int32 NavArrivalCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") int32 NavEarlyArrivalCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") FName LastNavReason;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") FName LastNavStopReason;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") FVector NavGoal = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") FVector NavActualDestination = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") FVector NavPathEnd = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") int32 NavPathPointCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") float NavAcceptanceRadius = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") float LastArrivalDistance = -1.f;
    /** True only while a live visible actor owns the current navigation request. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") bool bNavTracksActor = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Navigation") bool bInEngagementBand = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Guard Press") bool bGuardPressActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Guard Press") int32 GuardPressCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Guard Press") int32 GuardPressSourceAttackSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Guard Press") double GuardPressStartedAt = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Guard Press") double GuardPressUntil = 0.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Guard Press") float GuardPressTargetDistance = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Guard Press") FName LastGuardPressExitReason;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") int32 MoveSelectionCount = 0;
    /** Snapshot before root motion can advance the capsule; pair it with LastSelectedAttackSerial. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI", meta=(Units="cm")) float LastMoveStartDistance = -1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") int32 LastSelectedAttackSerial = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI", meta=(Units="s")) double LastMoveStartTime = -1.;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") int32 PlannedMoveRevision = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") FName PlannedMoveReason;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") FName LastMoveSelectionReason;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") int32 LastMoveReadySkips = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") int32 EncounterMoveSelectionCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") int32 SignatureMoveSelectionCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") ESamuraiEnemyDistanceBand DistanceBand = ESamuraiEnemyDistanceBand::None;
    /** Distance to a visible target or its remembered position; never queries an unseen target for aiming. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI", meta=(Units="cm")) float DistanceToTarget = -1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI") int32 BandChangeCount = 0;
    /** Legacy diagnostics only. Completed attacks no longer cause a counted orbit. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Legacy") int32 CompletedBurstAttacks = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Legacy") int32 BurstAttackGoal = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") int32 StrafeCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") int32 LastStrafeBurstSize = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") int32 StrafeCompletedCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") int32 StrafeInterruptedCount = 0;
    /** Fixed sign, except for at most one boundary escape per bout; +1 is counter-clockwise. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") int32 StrafeDirection = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") FVector StrafeDestination = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe", meta=(Units="s")) float StrafeTimeRemaining = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") int32 StrafeSegmentCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") int32 StrafeDirectionChanges = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") int32 StrafeCrowdingCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") bool bStrafeCrowded = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe") FName LastStrafeExitReason;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe", meta=(Units="cm")) float StrafeTravelDistance = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe", meta=(Units="cm")) float LastStrafeTravelDistance = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI|Strafe", meta=(Units="s")) float LastStrafeDuration = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|AI", meta=(Units="cm")) float DesiredAttackRange = 0.f;
protected:
    virtual void OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result) override;
private:
    UFUNCTION() void PerceptionUpdated(AActor* Actor, FAIStimulus Stimulus);
    void Think();
    void TransitionEncounter(ESamuraiBossEncounterState Next, FName Reason);
    void TransitionCombat(ESamuraiBossCombatState Next, FName Reason, float Duration = 0.f, bool bInterrupted = true);
    void EnterCombat(ESamuraiBossCombatState State);
    void ExitCombat(ESamuraiBossCombatState State, bool bInterrupted);
    void SyncLegacyLocomotionState();
    void TickEngaged();
    void TickAssess();
    void TickApproach();
    void TickReposition();
    void TickOrbit();
    bool IsPlayerAdvancing() const;
    double OrbitAdvanceSince = -1.;
    void TickInvestigating();
    void TickReturning();
    void ObserveAttackBoundary();
    struct FPlayerBehaviorCue
    {
        ESamuraiBossPlayerCue Type = ESamuraiBossPlayerCue::None;
        int32 ActionSerial = INDEX_NONE;
        int32 EpisodeSerial = INDEX_NONE;
        double ObservedAt = 0.;
        double ReadyAt = 0.;
        double ExpiresAt = 0.;
        bool bObservedWhiff = false;
    };
    void ObservePlayerBehavior();
    void ResetPlayerObservations();
    bool QueuePlayerCue(ESamuraiBossPlayerCue Type, int32 ActionSerial, bool bObservedWhiff = false);
    const FPlayerBehaviorCue* GetReadyPlayerCue() const;
    void PublishPlayerCue();
    void ConsumePlayerCue(FName Reason, bool bMatchedRole);
    float GetPlayerCueWeight(const USamuraiEnemyMove* Move) const;
    bool TryPlayerResponseMovement();
    bool TryStartGuardPress();
    bool TickGuardPress();
    bool HasReadyGuardFinisher() const;
    bool IsPlayerMaintainingGuard() const;
    void ClearGuardPress(FName Reason, bool bKeepFinisherPreference = false);
    void StopOwnedNavigation(FName Reason = TEXT("TacticalNavigationReleased"));
    bool IsExecutionBusy() const;
    bool HasAttackContext() const;
    bool IsMoveEligible(const USamuraiEnemyMove* Move, float Distance, bool bGapClosersOnly = false) const;
    bool HasLegalRange(float Distance) const;
    bool HasReadyRange(float Distance) const;
    bool FindNearestReadyRange(float Distance, float& OutRange) const;
    bool TryCommitMove(bool bGapClosersOnly = false);
    bool IsLivingPlayer(AActor* Actor) const;
    bool HasKnownTargetSight() const;
    void Acquire(AActor* Actor, bool bMayInterrupt = true);
    USamuraiEnemyMove* SelectMove(float Distance, bool bGapClosersOnly = false);
    void SetPlannedMove(USamuraiEnemyMove* Move, FName Reason);
    void UpdateDistanceBand(float Distance);
    FVector GetSpacingDestination(float Range) const;
    bool RequestPath(const FVector& Destination, float Acceptance, FName Reason = TEXT("LocationGoal"), bool bForceUpdate = false);
    bool RequestActorPath(float Acceptance, FName Reason);
    bool SubmitNavigationRequest(const FAIMoveRequest& Request, FName Reason);
    void UpdateNavigationDiagnostics();
    bool StartStrafe(FName Reason);
    void EndStrafe(bool bInterrupted, FName Reason = NAME_None);
    bool FindStrafeDestination(float Duration, FVector& OutDestination) const;
    bool PrepareStrafeDestination(float Duration, FVector& OutDestination);
    bool HasUsableOrbitResponse() const;
    UPROPERTY() TObjectPtr<UAISenseConfig_Sight> Sight;
    TWeakObjectPtr<ASamuraiEnemyCharacter> Enemy;
    TWeakObjectPtr<AActor> Target;
    TWeakObjectPtr<AActor> NavTrackedActor;
    TWeakObjectPtr<USamuraiEnemyMove> LastMove;
    /** A synchronous legal attack commitment only. Never persists across navigation. */
    TWeakObjectPtr<USamuraiEnemyMove> PlannedMove;
    TWeakObjectPtr<USamuraiEnemyMove> FollowUpSource;
    FName SelectionReason;
    TMap<TWeakObjectPtr<USamuraiEnemyMove>, double> MoveReadyAt;
    TMap<TWeakObjectPtr<USamuraiEnemyMove>, int32> EligibleMoveSkips;
    TArray<FPlayerBehaviorCue> PlayerCues;
    TMap<ESamuraiBossPlayerCue, double> PlayerCueAllowedAt;
    FTimerHandle ThinkTimer;
    double NextPathTime = 0.;
    double NextOrbitTime = 0.;
    double CombatEnteredAt = 0.;
    double EncounterEnteredAt = 0.;
    double FollowUpExpiresAt = 0.;
    double StrafeUntil = 0.;
    double GuardObservedSince = -1.;
    double ContinuousGuardSince = -1.;
    double RetreatObservedSince = -1.;
    double LastConfirmedTapAt = -100.;
    int32 ObservedPlayerSerial = INDEX_NONE;
    int32 ObservedPlayerDamageCount = 0;
    int32 ConfirmedTapStreak = 0;
    int32 GuardEpisodeSerial = 0;
    int32 RetreatEpisodeSerial = 0;
    FVector LastStrafeSampleLocation = FVector::ZeroVector;
    FVector StrafeTargetAtSegment = FVector::ZeroVector;
    FVector RepositionRadial = FVector::ZeroVector;
    FVector RepositionTargetAnchor = FVector::ZeroVector;
    float RepositionGoalRange = 0.f;
    float ActorNavigationTacticalRange = 0.f;
    FVector EarlyArrivalTargetLocation = FVector::ZeroVector;
    bool bGuardCueQueued = false;
    bool bRetreatCueQueued = false;
    bool bGuardCueConsumed = false;
    bool bRetreatCueConsumed = false;
    bool bAttackCueQueued = false;
    bool bRecoveryCueQueued = false;
    bool bObservedPlayerWindup = false;
    int32 LastCompletedAttackCount = 0;
    int32 LastObservedAttackEndCount = 0;
    int32 LastConsumedGuardAttackSerial = INDEX_NONE;
    FAIRequestID OwnedMoveRequest;
    bool bStrafeActive = false;
    bool bVisible = false;
    bool bPendingAlert = false;
    bool bPreferOrbitPending = false;
    bool bTapReengagePending = false;
    bool bPathFailed = false;
    bool bOrbitPathAccepted = false;
    bool bGuardFinisherPreference = false;
    bool bActorEarlyArrivalPending = false;
};
