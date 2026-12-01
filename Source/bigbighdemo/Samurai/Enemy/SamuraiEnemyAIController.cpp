#include "SamuraiEnemyAIController.h"
#include "Samurai/SamuraiCharacter.h"
#include "SamuraiEnemyCharacter.h"
#include "SamuraiEnemyConfig.h"
#include "SamuraiEnemyMove.h"
#include "SamuraiEnemyAttackComponent.h"
#include "Samurai/Combat/SamuraiCombatAttributeSet.h"
#include "Samurai/Combat/SamuraiCombatComponent.h"
#include "Samurai/Combat/SamuraiIncomingHitFeedbackComponent.h"
#include "Samurai/Combat/SamuraiCombatTags.h"
#include "Samurai/Combat/SamuraiAirborneReactionComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Sight.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
bool IsSelectableMove(const USamuraiEnemyMove* Move)
{
    return Move && Move->Montage && FMath::IsFinite(Move->Weight) && Move->Weight > 0.f
        && FMath::IsFinite(Move->MinRange) && FMath::IsFinite(Move->MaxRange)
        && Move->MinRange >= 0.f && Move->MaxRange > Move->MinRange;
}
int32 PlayerCuePriority(ESamuraiBossPlayerCue Cue)
{
    switch (Cue)
    {
    case ESamuraiBossPlayerCue::AttackRecovery: return 5;
    case ESamuraiBossPlayerCue::Retreat: return 4;
    case ESamuraiBossPlayerCue::RepeatedTap: return 3;
    case ESamuraiBossPlayerCue::SustainedGuard: return 2;
    case ESamuraiBossPlayerCue::AttackCommitted: return 1;
    default: return 0;
    }
}
FName PlayerCueReason(ESamuraiBossPlayerCue Cue)
{
    switch (Cue)
    {
    case ESamuraiBossPlayerCue::AttackRecovery: return TEXT("ReadPlayerRecovery");
    case ESamuraiBossPlayerCue::Retreat: return TEXT("ReadPlayerRetreat");
    case ESamuraiBossPlayerCue::RepeatedTap: return TEXT("ReadRepeatedTap");
    case ESamuraiBossPlayerCue::SustainedGuard: return TEXT("ReadSustainedGuard");
    case ESamuraiBossPlayerCue::AttackCommitted: return TEXT("ReadPlayerAttack");
    default: return NAME_None;
    }
}
}

ASamuraiEnemyAIController::ASamuraiEnemyAIController()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = 0.f;
    Senses = CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("Perception"));
    SetPerceptionComponent(*Senses);
    Sight = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("Sight"));
    Sight->SightRadius = 1400.f;
    Sight->LoseSightRadius = 1800.f;
    Sight->PeripheralVisionAngleDegrees = 80.f;
    Sight->DetectionByAffiliation.bDetectEnemies = true;
    Sight->DetectionByAffiliation.bDetectFriendlies = true;
    Sight->DetectionByAffiliation.bDetectNeutrals = true;
    Sight->SetMaxAge(3.f);
    Senses->ConfigureSense(*Sight);
    Senses->SetDominantSense(Sight->GetSenseImplementation());
    bSetControlRotationFromPawnOrientation = true;
}
void ASamuraiEnemyAIController::UpdateControlRotation(float DeltaTime, bool bUpdatePawn)
{
    ASamuraiEnemyCharacter* ControlledPawn = Enemy.Get();
    if (!ControlledPawn)
    {
        Super::UpdateControlRotation(DeltaTime, bUpdatePawn);
        return;
    }
    // AAIController::Tick invokes this every frame. Think only chooses behavior;
    // it must not apply a 0.1-second lump of rotation to a rendered character.
    // Busy states belong to the pawn, including the attack's tracking cutoff.
    const USamuraiEnemyConfig* Config = ControlledPawn->Config;
    const bool bCanTurn = bUpdatePawn && HasAuthority() && Config && ControlledPawn->bAIEnabled
        && (!ControlledPawn->IsBusy() || ControlledPawn->IsPostAttackRecovery()) && FMath::IsFinite(DeltaTime) && DeltaTime > 0.f
        && ControlledPawn->GetCharacterMovement()->IsMovingOnGround()
        && (!ControlledPawn->AirborneReaction || !ControlledPawn->AirborneReaction->IsAirborne());
    FVector Goal = FVector::ZeroVector;
    bool bHasGoal = false;
    if (bCanTurn && ControlledPawn->State == ESamuraiEnemyState::ReturnHome)
    {
        Goal = GetMoveStatus() == EPathFollowingStatus::Moving
            ? GetImmediateMoveDestination() : ControlledPawn->HomeLocation;
        bHasGoal = true;
    }
    else if (bCanTurn && (ControlledPawn->State == ESamuraiEnemyState::Alert
        || ControlledPawn->State == ESamuraiEnemyState::Chase || ControlledPawn->State == ESamuraiEnemyState::Strafe
        || ControlledPawn->State == ESamuraiEnemyState::Pressure || ControlledPawn->IsPostAttackRecovery()))
    {
        if (AActor* Victim = Target.Get())
        {
            // A live target gives continuous aiming between low-rate decisions,
            // but never leaks its new position after a wall blocks sight.
            if (HasKnownTargetSight())
            {
                bVisible = true;
                LastSeenLocation = Victim->GetActorLocation();
                LastSeenTime = GetWorld()->GetTimeSeconds();
            }
            else
            {
                bVisible = false;
                if (bNavTracksActor) StopOwnedNavigation(TEXT("ActorGoalSightLost"));
            }
            Goal = LastSeenLocation;
            bHasGoal = true;
        }
    }
    if (bHasGoal && FMath::IsFinite(Config->TurnSpeed))
    {
        const FVector Direction = (Goal - ControlledPawn->GetActorLocation()).GetSafeNormal2D();
        if (!Direction.IsNearlyZero())
        {
            const float Yaw = FMath::FixedTurn(ControlledPawn->GetActorRotation().Yaw, Direction.Rotation().Yaw,
                FMath::Max(0.f, Config->TurnSpeed) * DeltaTime);
            ControlledPawn->SetActorRotation(FRotator(0.f, Yaw, 0.f));
        }
    }
    // Perception uses ControlRotation. Keep the eyes on the actual body heading,
    // rather than letting the base implementation snap to move/gameplay focus.
    // During attacks the pawn updates yaw later in its own tick; never turn it twice.
    SetControlRotation(ControlledPawn->GetActorRotation());
}
void ASamuraiEnemyAIController::OnPossess(APawn* ControlledPawn)
{
    Super::OnPossess(ControlledPawn);
    Enemy = Cast<ASamuraiEnemyCharacter>(ControlledPawn);
    Senses->OnTargetPerceptionUpdated.AddUniqueDynamic(this, &ASamuraiEnemyAIController::PerceptionUpdated);
    ConfigureEnemy();
    CombatEnteredAt = EncounterEnteredAt = GetWorld()->GetTimeSeconds();
    LastObservedAttackEndCount = Enemy.IsValid() && Enemy->Attacks ? Enemy->Attacks->AttackEndCount : 0;
    LastCompletedAttackCount = Enemy.IsValid() && Enemy->Attacks ? Enemy->Attacks->CompletedAttackCount : 0;
    LastConsumedGuardAttackSerial = INDEX_NONE;
    BurstAttackGoal = 0;
    GetWorldTimerManager().SetTimer(ThinkTimer, this, &ASamuraiEnemyAIController::Think, .05f, true, .1f);
}
void ASamuraiEnemyAIController::ConfigureEnemy()
{
    const ASamuraiEnemyCharacter* ControlledPawn = Enemy.Get();
    if (!ControlledPawn || !ControlledPawn->Config) return;
    Sight->SightRadius = ControlledPawn->Config->SightRadius;
    Sight->LoseSightRadius = FMath::Max(Sight->SightRadius, ControlledPawn->Config->LoseSightRadius);
    Sight->PeripheralVisionAngleDegrees = ControlledPawn->Config->VisionHalfAngle;
    Sight->SetMaxAge(FMath::Max(.1f, ControlledPawn->Config->SightMemorySeconds));
    Senses->ConfigureSense(*Sight);
    Senses->RequestStimuliListenerUpdate();
}
bool ASamuraiEnemyAIController::IsLivingPlayer(AActor* Actor) const
{
    const APawn* ControlledPawn = Cast<APawn>(Actor);
    const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor);
    return IsValid(ControlledPawn) && ControlledPawn->IsPlayerControlled() && ASC
        && !ASC->HasMatchingGameplayTag(SamuraiTags::Dead)
        && ASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) > 0.f;
}
bool ASamuraiEnemyAIController::HasKnownTargetSight() const
{
    // Initial acquisition still belongs to perception's sight cone. Once the
    // opponent is known, circling behind the body is not a wall or disengage.
    return Enemy.IsValid() && Enemy->Config && Target.IsValid()
        && (EncounterState == ESamuraiBossEncounterState::Engaged || EncounterState == ESamuraiBossEncounterState::Investigating)
        && FVector::DistSquared(Enemy->GetActorLocation(), Target->GetActorLocation()) <= FMath::Square(Enemy->Config->LoseSightRadius)
        && LineOfSightTo(Target.Get());
}
void ASamuraiEnemyAIController::Acquire(AActor* Actor, bool bMayInterrupt)
{
    ASamuraiEnemyCharacter* BossPawn = Enemy.Get();
    if (!BossPawn || BossPawn->IsDead() || !BossPawn->bAIEnabled || !IsLivingPlayer(Actor)
        || EncounterState == ESamuraiBossEncounterState::Returning) return;
    if (BossPawn->Config && FVector::Dist2D(Actor->GetActorLocation(), BossPawn->HomeLocation) > BossPawn->Config->LeashRadius) return;
    if (Target.Get() != Actor)
    {
        bActorEarlyArrivalPending = false;
        ClearGuardPress(TEXT("GuardOpponentChanged"));
        ResetPlayerObservations();
        Target = Actor;
        bPendingAlert = bMayInterrupt;
        EncounterMoveSelectionCount = 0;
        FollowUpSource.Reset();
        bPreferOrbitPending = false;
    }
    // Perception/damage supplies a known observation. No movement/action is
    // interrupted here, including an ordinary light hit received during a swing.
    LastSeenLocation = Actor->GetActorLocation();
    LastSeenTime = GetWorld()->GetTimeSeconds();
}
void ASamuraiEnemyAIController::PerceptionUpdated(AActor* Actor, FAIStimulus Stimulus)
{
    if (!IsLivingPlayer(Actor)) return;
    if (Stimulus.WasSuccessfullySensed()) { Acquire(Actor); bVisible = Target.Get() == Actor; }
    else if (Target.Get() == Actor)
    {
        bVisible = HasKnownTargetSight();
        if (bVisible) { LastSeenLocation = Actor->GetActorLocation(); LastSeenTime = GetWorld()->GetTimeSeconds(); }
        else if (bNavTracksActor) StopOwnedNavigation(TEXT("ActorGoalPerceptionLost"));
    }
}
void ASamuraiEnemyAIController::NotifyDamaged(AActor* Source, bool bMayInterrupt)
{
    Acquire(Source, bMayInterrupt);
    if (Target.Get() == Source) bVisible = LineOfSightTo(Source);
}
bool ASamuraiEnemyAIController::IsExecutionBusy() const
{
    const ASamuraiEnemyCharacter* BossPawn = Enemy.Get();
    return BossPawn && (BossPawn->IsBusy() || (BossPawn->Attacks && BossPawn->Attacks->IsAttacking())
        || !BossPawn->GetCharacterMovement()->IsMovingOnGround()
        || (BossPawn->AirborneReaction && BossPawn->AirborneReaction->IsAirborne()));
}
void ASamuraiEnemyAIController::StopOwnedNavigation(FName Reason)
{
    // Invalidate first: StopMovement may synchronously report an aborted path.
    OwnedMoveRequest = FAIRequestID::InvalidRequest;
    NavTrackedActor.Reset();
    bNavTracksActor = false;
    if (GetMoveStatus() != EPathFollowingStatus::Idle)
    {
        ++NavStopCount;
        LastNavStopReason = Reason;
        StopMovement();
    }
}
bool ASamuraiEnemyAIController::SubmitNavigationRequest(const FAIMoveRequest& Request, FName Reason)
{
    const double Now = GetWorld()->GetTimeSeconds();
    const AActor* GoalActor = Request.GetGoalActor();
    const FVector NewGoal = GoalActor ? LastSeenLocation : Request.GetGoalLocation();
    if (NavRequestCount > 0 && (NavTrackedActor.Get() != GoalActor || !NavGoal.Equals(NewGoal, 1.f))) ++NavGoalUpdateCount;
    NavGoal = NewGoal;
    NavAcceptanceRadius = Request.GetAcceptanceRadius();
    LastNavReason = Reason;
    ++NavRequestCount;
    NextPathTime = Now + FMath::Clamp(Enemy->Config->PathRefreshSeconds, .05f, 2.f);
    // MoveTo/RequestMove keeps velocity during replacement. Do not call the
    // MoveToLocation/MoveToActor wrappers, or StopMovement at tactical handoffs.
    OwnedMoveRequest = FAIRequestID::InvalidRequest;
    NavTrackedActor.Reset();
    bNavTracksActor = false;
    FNavPathSharedPtr RequestedPath;
    const FPathFollowingRequestResult Result = MoveTo(Request, &RequestedPath);
    if (RequestedPath.IsValid())
    {
        NavPathPointCount = RequestedPath->GetPathPoints().Num();
        if (NavPathPointCount > 0) NavPathEnd = RequestedPath->GetEndLocation();
    }
    if (Result.Code == EPathFollowingRequestResult::Failed)
    {
        ++NavigationFailures;
        bPathFailed = true;
        NextPathTime = Now + .6;
        StopOwnedNavigation(TEXT("NavigationRequestFailed"));
        return false;
    }
    if (Result.Code == EPathFollowingRequestResult::RequestSuccessful)
    {
        OwnedMoveRequest = Result.MoveId;
        NavTrackedActor = Request.GetGoalActor();
        bNavTracksActor = NavTrackedActor.IsValid();
        UpdateNavigationDiagnostics();
    }
    else
    {
        ++NavArrivalCount;
        LastNavStopReason = TEXT("AlreadyAtNavigationGoal");
    }
    bPathFailed = false;
    return true;
}
void ASamuraiEnemyAIController::UpdateNavigationDiagnostics()
{
    if (!OwnedMoveRequest.IsValid() || GetMoveStatus() == EPathFollowingStatus::Idle) return;
    NavActualDestination = GetImmediateMoveDestination();
    if (const UPathFollowingComponent* Following = GetPathFollowingComponent())
    {
        const FNavPathSharedPtr ActivePath = Following->GetPath();
        if (ActivePath.IsValid())
        {
            NavPathPointCount = ActivePath->GetPathPoints().Num();
            if (NavPathPointCount > 0) NavPathEnd = ActivePath->GetEndLocation();
        }
    }
}
bool ASamuraiEnemyAIController::RequestPath(const FVector& Destination, float Acceptance, FName Reason, bool bForceUpdate)
{
    if (!Enemy.IsValid() || !Enemy->Config || Destination.ContainsNaN()) return false;
    const double Now = GetWorld()->GetTimeSeconds();
    const bool bMoving = OwnedMoveRequest.IsValid() && GetMoveStatus() != EPathFollowingStatus::Idle;
    if (bPathFailed && Now < NextPathTime) return false;
    if (!bNavTracksActor && bMoving && !bForceUpdate)
    {
        if (FVector::Dist2D(NavGoal, Destination) < FMath::Max(10.f, Enemy->Config->PositionGoalUpdateDistance)
            || Now < NextPathTime) { ++NavReuseCount; return true; }
    }
    // A fixed goal that has been reached does not need a new immediate-finish
    // request every Think. Its caller chooses the next tactical step instead.
    if (!bMoving && FVector::DistSquared2D(Enemy->GetActorLocation(), Destination) <= FMath::Square(Acceptance)
        && FMath::Abs(Enemy->GetNavAgentLocation().Z - Destination.Z) <= Enemy->Config->MaxAttackHeightDifference) return true;
    FAIMoveRequest Request(Destination);
    Request.SetUsePathfinding(true).SetAllowPartialPath(false).SetProjectGoalLocation(true)
        .SetCanStrafe(true).SetAcceptanceRadius(Acceptance)
        .SetReachTestIncludesAgentRadius(false).SetReachTestIncludesGoalRadius(false);
    return SubmitNavigationRequest(Request, Reason);
}
bool ASamuraiEnemyAIController::RequestActorPath(float Acceptance, FName Reason)
{
    if (!bVisible || !Target.IsValid() || !LineOfSightTo(Target.Get()))
    {
        if (bNavTracksActor) StopOwnedNavigation(TEXT("ActorGoalNoLongerVisible"));
        return false;
    }
    if (bActorEarlyArrivalPending)
    {
        if (FVector::Dist2D(EarlyArrivalTargetLocation, LastSeenLocation) >= Enemy->Config->PositionGoalUpdateDistance)
            bActorEarlyArrivalPending = false;
        else return false; // A safe tactical path must replace the falsely completed request.
    }
    ActorNavigationTacticalRange = Acceptance;
    // Combat spacing is not the engine path acceptance radius. With a large
    // acceptance UE can count an intermediate corner near the end as success.
    const float PathAcceptance = FMath::Clamp(Enemy->Config->EngagementAcceptanceRadius, 1.f, 20.f);
    // UE updates the final path segment toward this actor every frame. Keep
    // that request alive; replacing a radial location goal caused stop/start.
    if (OwnedMoveRequest.IsValid() && GetMoveStatus() != EPathFollowingStatus::Idle
        && NavTrackedActor == Target && FMath::IsNearlyEqual(NavAcceptanceRadius, PathAcceptance, 1.f))
    {
        NavGoal = LastSeenLocation;
        ++NavReuseCount;
        return true;
    }
    if (bPathFailed && GetWorld()->GetTimeSeconds() < NextPathTime) return false;
    FAIMoveRequest Request(Target.Get());
    Request.SetUsePathfinding(true).SetAllowPartialPath(false).SetCanStrafe(true)
        .SetAcceptanceRadius(PathAcceptance).SetReachTestIncludesAgentRadius(false).SetReachTestIncludesGoalRadius(false);
    return SubmitNavigationRequest(Request, Reason);
}
void ASamuraiEnemyAIController::TransitionEncounter(ESamuraiBossEncounterState Next, FName Reason)
{
    if (EncounterState == Next) return;
    // Exit before enter. Tactical paths/commitments cannot survive a different
    // encounter intent, but this function never cancels pawn-owned execution.
    if (!IsExecutionBusy()) TransitionCombat(ESamuraiBossCombatState::None, Reason);
    StopOwnedNavigation(Reason);
    bActorEarlyArrivalPending = false;
    ClearGuardPress(Reason);
    SetPlannedMove(nullptr, Reason);
    FollowUpSource.Reset();
    bPreferOrbitPending = false;
    bTapReengagePending = false;
    FollowUpExpiresAt = 0.;
    ResetPlayerObservations();
    EncounterState = Next;
    EncounterEnteredAt = GetWorld()->GetTimeSeconds();
    EncounterStateElapsed = 0.f;
    EncounterDeadline = 0.;
    LastTransitionReason = Reason;
    ++TransitionSerial;
    bHasDeferredEncounterExit = false;
    if (Next == ESamuraiBossEncounterState::Investigating)
    {
        EncounterDeadline = LastSeenTime + (Enemy->Config ? Enemy->Config->SightMemorySeconds : 2.5f);
        NextPathTime = EncounterEnteredAt;
    }
    else if (Next != ESamuraiBossEncounterState::Engaged)
    {
        Target.Reset();
        bVisible = false;
        bPendingAlert = false;
        DistanceBand = ESamuraiEnemyDistanceBand::None;
        DistanceToTarget = -1.f;
        EncounterMoveSelectionCount = 0;
        ClearFocus(EAIFocusPriority::Gameplay);
        NextPathTime = EncounterEnteredAt;
    }
    SyncLegacyLocomotionState();
}
void ASamuraiEnemyAIController::ExitCombat(ESamuraiBossCombatState Previous, bool bInterrupted)
{
    // Movement states transfer a live path to their successor. The successor
    // replaces its goal or explicitly stops for attack/reaction ownership.
    if (Previous == ESamuraiBossCombatState::Orbit)
    {
        if (Enemy.IsValid()) StrafeTravelDistance += FVector::Dist2D(LastStrafeSampleLocation, Enemy->GetActorLocation());
        LastStrafeTravelDistance = StrafeTravelDistance;
        LastStrafeDuration = FMath::Max(0.f, static_cast<float>(GetWorld()->GetTimeSeconds() - CombatEnteredAt));
        bStrafeActive = false;
        bStrafeCrowded = false;
        StrafeTimeRemaining = 0.f;
        StrafeUntil = 0.;
        if (bInterrupted) ++StrafeInterruptedCount;
        else ++StrafeCompletedCount;
        NextOrbitTime = GetWorld()->GetTimeSeconds() + (Enemy->Config ? Enemy->Config->OrbitRetrySeconds : .4f);
    }
}
void ASamuraiEnemyAIController::EnterCombat(ESamuraiBossCombatState Next)
{
    ASamuraiEnemyCharacter* BossPawn = Enemy.Get();
    if (!BossPawn || !BossPawn->Config) return;
    const USamuraiEnemyConfig* Config = BossPawn->Config;
    if (Next == ESamuraiBossCombatState::Orbit)
    {
        OrbitAdvanceSince = -1.;
        ClearGuardPress(TEXT("OrbitTactic"));
        bStrafeActive = true;
        StrafeUntil = StateDeadline;
        StrafeTimeRemaining = FMath::Max(0.f, static_cast<float>(StateDeadline - GetWorld()->GetTimeSeconds()));
        ++StrafeCount;
        StrafeSegmentCount = 1;
        StrafeTravelDistance = 0.f;
        LastStrafeSampleLocation = BossPawn->GetActorLocation();
        StrafeTargetAtSegment = LastSeenLocation;
        bStrafeCrowded = DistanceToTarget <= Config->ClosePressureDistance;
        if (bStrafeCrowded) ++StrafeCrowdingCount;
        FollowUpSource.Reset();
        bTapReengagePending = false;
        bPreferOrbitPending = false;
        BossPawn->GetCharacterMovement()->MaxWalkSpeed = Config->StrafeSpeed;
        bOrbitPathAccepted = RequestPath(StrafeDestination, Config->EngagementAcceptanceRadius, TEXT("OrbitFirstArc"), true);
        if (bOrbitPathAccepted)
        {
            const float Speed = FMath::Max(10.f, Config->StrafeSpeed);
            const float LookAhead = FMath::Max(45.f, Speed * .25f);
            NextPathTime = FMath::Min(NextPathTime, GetWorld()->GetTimeSeconds()
                + FMath::Max(.05f, (FVector::Dist2D(BossPawn->GetActorLocation(), StrafeDestination) - LookAhead) / Speed));
        }
    }
    else if (Next == ESamuraiBossCombatState::Approach || Next == ESamuraiBossCombatState::Reposition)
    {
        BossPawn->GetCharacterMovement()->MaxWalkSpeed = Next == ESamuraiBossCombatState::Approach
            && DistanceToTarget > Config->ApproachDistance ? Config->ChaseSpeed : Config->ApproachSpeed;
    }
    else if (Next != ESamuraiBossCombatState::Assess) StopOwnedNavigation(LastTransitionReason);
    SyncLegacyLocomotionState();
}
void ASamuraiEnemyAIController::TransitionCombat(ESamuraiBossCombatState Next, FName Reason, float Duration, bool bInterrupted)
{
    if (CombatState == Next) return;
    if (CombatState == ESamuraiBossCombatState::Orbit) LastStrafeExitReason = Reason;
    ExitCombat(CombatState, bInterrupted);
    CombatState = Next;
    CombatEnteredAt = GetWorld()->GetTimeSeconds();
    StateElapsed = 0.f;
    StateDeadline = Duration > 0.f ? CombatEnteredAt + Duration : 0.;
    LastTransitionReason = Reason;
    ++TransitionSerial;
    EnterCombat(Next);
}
void ASamuraiEnemyAIController::SyncLegacyLocomotionState()
{
    ASamuraiEnemyCharacter* BossPawn = Enemy.Get();
    if (!BossPawn || IsExecutionBusy() || BossPawn->IsDead()) return;
    // The legacy pawn enum is only an animation/HUD compatibility projection.
    // Attack/Recover/Stagger/Airborne/Dead are never written by this controller.
    if (EncounterState == ESamuraiBossEncounterState::Returning) BossPawn->SetState(ESamuraiEnemyState::ReturnHome);
    else if (EncounterState == ESamuraiBossEncounterState::Investigating) BossPawn->SetState(ESamuraiEnemyState::Chase);
    else if (EncounterState != ESamuraiBossEncounterState::Engaged) BossPawn->SetState(ESamuraiEnemyState::Idle);
    else switch (CombatState)
    {
    case ESamuraiBossCombatState::Alert: BossPawn->SetState(ESamuraiEnemyState::Alert); break;
    case ESamuraiBossCombatState::Assess: BossPawn->SetState(ESamuraiEnemyState::Pressure); break;
    case ESamuraiBossCombatState::Approach:
    case ESamuraiBossCombatState::Reposition: BossPawn->SetState(ESamuraiEnemyState::Chase); break;
    case ESamuraiBossCombatState::Orbit: BossPawn->SetState(ESamuraiEnemyState::Strafe); break;
    case ESamuraiBossCombatState::None: BossPawn->SetState(ESamuraiEnemyState::Idle); break;
    default: break;
    }
}
void ASamuraiEnemyAIController::UpdateDistanceBand(float Distance)
{
    const USamuraiEnemyConfig* Config = Enemy->Config;
    const float Enter = FMath::Max(50.f, Config->MeleeEnterDistance);
    const float Exit = FMath::Max(Enter + 5.f, Config->MeleeExitDistance);
    const ESamuraiEnemyDistanceBand Previous = DistanceBand;
    DistanceToTarget = Distance;
    const float CloseEntry = Config->EngagementDistance + Config->EngagementAcceptanceRadius;
    const float CloseExit = CloseEntry + FMath::Max(10.f, Config->EngagementHysteresis);
    if (!bVisible) bInEngagementBand = false;
    else if (Distance <= CloseEntry) bInEngagementBand = true;
    else if (Distance >= CloseExit) bInEngagementBand = false;
    if (bVisible && Distance <= (Previous == ESamuraiEnemyDistanceBand::Melee ? Exit : Enter)) DistanceBand = ESamuraiEnemyDistanceBand::Melee;
    else DistanceBand = Distance > FMath::Max(Exit + 10.f, Config->ApproachDistance)
        ? ESamuraiEnemyDistanceBand::Far : ESamuraiEnemyDistanceBand::Approach;
    if (Previous != DistanceBand) ++BandChangeCount;
}
FVector ASamuraiEnemyAIController::GetSpacingDestination(float Range) const
{
    const ASamuraiEnemyCharacter* BossPawn = Enemy.Get();
    FVector Radial = (BossPawn->GetActorLocation() - LastSeenLocation).GetSafeNormal2D();
    if (Radial.IsNearlyZero()) Radial = -BossPawn->GetActorForwardVector();
    return LastSeenLocation + Radial * Range;
}
bool ASamuraiEnemyAIController::HasAttackContext() const
{
    const ASamuraiEnemyCharacter* BossPawn = Enemy.Get();
    if (!BossPawn || !BossPawn->Config || !Target.IsValid() || !bVisible || EncounterState != ESamuraiBossEncounterState::Engaged
        || IsExecutionBusy() || !IsLivingPlayer(Target.Get())) return false;
    if (FMath::Abs(LastSeenLocation.Z - BossPawn->GetActorLocation().Z) > BossPawn->Config->MaxAttackHeightDifference) return false;
    return FVector::DotProduct(BossPawn->GetActorForwardVector(), (LastSeenLocation - BossPawn->GetActorLocation()).GetSafeNormal2D()) > .92f;
}
bool ASamuraiEnemyAIController::IsMoveEligible(const USamuraiEnemyMove* Move, float Distance, bool bGapClosersOnly) const
{
    return IsSelectableMove(Move) && Distance >= Move->MinRange && Distance <= Move->MaxRange
        && (!bGapClosersOnly || Move->Role == ESamuraiEnemyMoveRole::GapCloser)
        && MoveReadyAt.FindRef(const_cast<USamuraiEnemyMove*>(Move)) <= GetWorld()->GetTimeSeconds();
}
bool ASamuraiEnemyAIController::HasLegalRange(float Distance) const
{
    for (const USamuraiEnemyMove* Move : Enemy->Config->Moves)
        if (IsSelectableMove(Move) && Distance >= Move->MinRange && Distance <= Move->MaxRange) return true;
    return false;
}
bool ASamuraiEnemyAIController::HasReadyRange(float Distance) const
{
    for (const USamuraiEnemyMove* Move : Enemy->Config->Moves)
        if (IsMoveEligible(Move, Distance)) return true;
    return false;
}
bool ASamuraiEnemyAIController::FindNearestReadyRange(float Distance, float& OutRange) const
{
    float BestGap = TNumericLimits<float>::Max();
    bool bFound = false;
    for (USamuraiEnemyMove* Move : Enemy->Config->Moves)
    {
        if (!IsSelectableMove(Move) || MoveReadyAt.FindRef(Move) > GetWorld()->GetTimeSeconds()
            || (Move->Role == ESamuraiEnemyMoveRole::GapCloser && Distance < Move->MinRange)) continue;
        const float Margin = FMath::Min(Enemy->Config->EngagementAcceptanceRadius + 2.f, (Move->MaxRange - Move->MinRange) * .25f);
        const float Candidate = FMath::Clamp(Distance, Move->MinRange + Margin, Move->MaxRange - Margin);
        const float Gap = FMath::Abs(Candidate - Distance);
        if (Gap < BestGap) { BestGap = Gap; OutRange = Candidate; bFound = true; }
    }
    return bFound;
}
void ASamuraiEnemyAIController::ResetPlayerObservations()
{
    PlayerCues.Reset();
    PlayerCueAllowedAt.Reset();
    GuardObservedSince = RetreatObservedSince = -1.;
    ContinuousGuardSince = -1.;
    ObservedPlayerSerial = INDEX_NONE;
    bGuardCueQueued = bRetreatCueQueued = bAttackCueQueued = bRecoveryCueQueued = bObservedPlayerWindup = false;
    bGuardCueConsumed = bRetreatCueConsumed = false;
    ConfirmedTapStreak = 0;
    LastConfirmedTapAt = -100.;
    PendingPlayerCue = ESamuraiBossPlayerCue::None;
    PlayerCueActionSerial = INDEX_NONE;
    PlayerCueObservedAt = PlayerCueReadyAt = PlayerCueExpiresAt = 0.;
}
bool ASamuraiEnemyAIController::QueuePlayerCue(ESamuraiBossPlayerCue Type, int32 ActionSerial, bool bObservedWhiff)
{
    if (!bVisible || !Target.IsValid() || !Enemy.IsValid() || !Enemy->Config) return false;
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now < PlayerCueAllowedAt.FindRef(Type)) return false;
    const USamuraiEnemyConfig* Config = Enemy->Config;
    const float Minimum = FMath::Clamp(Config->PlayerResponseDelayMin, .1f, .5f);
    FPlayerBehaviorCue Cue;
    Cue.Type = Type;
    Cue.ActionSerial = ActionSerial;
    Cue.EpisodeSerial = Type == ESamuraiBossPlayerCue::SustainedGuard ? GuardEpisodeSerial
        : Type == ESamuraiBossPlayerCue::Retreat ? RetreatEpisodeSerial : INDEX_NONE;
    Cue.ObservedAt = Now;
    Cue.ReadyAt = Now + FMath::FRandRange(Minimum, FMath::Clamp(Config->PlayerResponseDelayMax, Minimum, .5f));
    Cue.ExpiresAt = Cue.ReadyAt + FMath::Clamp(Config->PlayerCueLifetimeSeconds, .2f, 2.f);
    Cue.bObservedWhiff = bObservedWhiff;
    PlayerCues.RemoveAll([Now, Type](const FPlayerBehaviorCue& Old) { return Old.ExpiresAt <= Now || Old.Type == Type; });
    PlayerCues.Add(Cue);
    PlayerCueAllowedAt.Add(Type, Now + FMath::Clamp(Config->PlayerCueCooldownSeconds, .2f, 4.f));
    ++PlayerObservationCount;
    return true;
}
const ASamuraiEnemyAIController::FPlayerBehaviorCue* ASamuraiEnemyAIController::GetReadyPlayerCue() const
{
    if (!bVisible || !GetWorld()) return nullptr;
    const double Now = GetWorld()->GetTimeSeconds();
    const FPlayerBehaviorCue* Best = nullptr;
    for (const FPlayerBehaviorCue& Cue : PlayerCues)
    {
        if (Cue.ReadyAt > Now || Cue.ExpiresAt <= Now) continue;
        if (!Best || PlayerCuePriority(Cue.Type) > PlayerCuePriority(Best->Type)
            || (Cue.Type == Best->Type && Cue.ObservedAt > Best->ObservedAt)) Best = &Cue;
    }
    return Best;
}
void ASamuraiEnemyAIController::PublishPlayerCue()
{
    const FPlayerBehaviorCue* Cue = GetReadyPlayerCue();
    if (!Cue)
        for (const FPlayerBehaviorCue& Pending : PlayerCues)
            if (!Cue || Pending.ReadyAt < Cue->ReadyAt) Cue = &Pending;
    PendingPlayerCue = Cue ? Cue->Type : ESamuraiBossPlayerCue::None;
    PlayerCueActionSerial = Cue ? Cue->ActionSerial : INDEX_NONE;
    PlayerCueObservedAt = Cue ? Cue->ObservedAt : 0.;
    PlayerCueReadyAt = Cue ? Cue->ReadyAt : 0.;
    PlayerCueExpiresAt = Cue ? Cue->ExpiresAt : 0.;
}
void ASamuraiEnemyAIController::ConsumePlayerCue(FName Reason, bool bMatchedRole)
{
    const FPlayerBehaviorCue* Ready = GetReadyPlayerCue();
    if (!Ready) return;
    const FPlayerBehaviorCue Cue = *Ready;
    LastPlayerResponse = Cue.Type;
    LastPlayerResponseActionSerial = Cue.ActionSerial;
    LastPlayerResponseObservedAt = Cue.ObservedAt;
    LastPlayerResponseReadyAt = Cue.ReadyAt;
    LastPlayerResponseAt = GetWorld()->GetTimeSeconds();
    LastPlayerResponseReason = Reason;
    bLastPlayerResponseMatchedRole = bMatchedRole;
    bLastPlayerResponseWasWhiff = Cue.bObservedWhiff;
    if (Cue.Type == ESamuraiBossPlayerCue::SustainedGuard && Cue.EpisodeSerial == GuardEpisodeSerial && GuardObservedSince >= 0.) bGuardCueConsumed = true;
    if (Cue.Type == ESamuraiBossPlayerCue::Retreat && Cue.EpisodeSerial == RetreatEpisodeSerial && RetreatObservedSince >= 0.) bRetreatCueConsumed = true;
    ++PlayerResponseCount;
    // Recovery supersedes that same swing's earlier windup observation. One
    // consumed event can never keep extending a response on subsequent thinks.
    PlayerCues.RemoveAll([&Cue](const FPlayerBehaviorCue& Old)
    {
        return Old.Type == Cue.Type || (Cue.Type == ESamuraiBossPlayerCue::AttackRecovery
            && Old.Type == ESamuraiBossPlayerCue::AttackCommitted && Old.ActionSerial == Cue.ActionSerial);
    });
    PublishPlayerCue();
}
void ASamuraiEnemyAIController::ObservePlayerBehavior()
{
    if (!bVisible || !Target.IsValid() || !IsLivingPlayer(Target.Get()))
    {
        // No hidden-state sampling, including guard duration accumulated behind a wall.
        ResetPlayerObservations();
        return;
    }
    const USamuraiCombatComponent* Combat = Target->FindComponentByClass<USamuraiCombatComponent>();
    if (!Combat) { ResetPlayerObservations(); return; }
    const double Now = GetWorld()->GetTimeSeconds();
    const USamuraiEnemyConfig* Config = Enemy->Config;
    for (const FPlayerBehaviorCue& Cue : PlayerCues)
    {
        if (Cue.ExpiresAt > Now) continue;
        // An unconsumed fact can be observed afresh after a long committed
        // animation. Never extend the old event's deadline or re-issue a fact
        // already acted on during this uninterrupted guard/retreat episode.
        if (Cue.Type == ESamuraiBossPlayerCue::SustainedGuard && Cue.EpisodeSerial == GuardEpisodeSerial && GuardObservedSince >= 0. && !bGuardCueConsumed)
        { GuardObservedSince = Now; bGuardCueQueued = false; }
        if (Cue.Type == ESamuraiBossPlayerCue::Retreat && Cue.EpisodeSerial == RetreatEpisodeSerial && RetreatObservedSince >= 0. && !bRetreatCueConsumed)
        { RetreatObservedSince = Now; bRetreatCueQueued = false; }
    }
    PlayerCues.RemoveAll([Now](const FPlayerBehaviorCue& Cue) { return Cue.ExpiresAt <= Now; });
    if (ObservedPlayerSerial != Combat->ActionSerial)
    {
        ObservedPlayerSerial = Combat->ActionSerial;
        ObservedPlayerDamageCount = Combat->DamageApplicationCount;
        bAttackCueQueued = bRecoveryCueQueued = bObservedPlayerWindup = false;
    }
    const ESamuraiActionId Action = Combat->GetCurrentAction();
    const ESamuraiActionPhase Phase = Combat->GetCurrentPhase();
    const bool bAttack = SamuraiCombat::IsLight(Action) || Action == ESamuraiActionId::Skill || Action == ESamuraiActionId::Counter;
    if (bAttack && Phase == ESamuraiActionPhase::Windup) bObservedPlayerWindup = true;
    if (bAttack && (Phase == ESamuraiActionPhase::Windup || Phase == ESamuraiActionPhase::Active) && !bAttackCueQueued)
    {
        QueuePlayerCue(ESamuraiBossPlayerCue::AttackCommitted, ObservedPlayerSerial);
        bAttackCueQueued = true;
    }
    if (bAttack && Phase == ESamuraiActionPhase::Recovery && !bRecoveryCueQueued)
    {
        QueuePlayerCue(ESamuraiBossPlayerCue::AttackRecovery, ObservedPlayerSerial,
            bObservedPlayerWindup && Combat->DamageApplicationCount == ObservedPlayerDamageCount);
        bRecoveryCueQueued = true;
    }
    if (Combat->IsGuardDefenseActive())
    {
        if (ContinuousGuardSince < 0.) ContinuousGuardSince = Now;
        if (GuardObservedSince < 0.) { GuardObservedSince = Now; ++GuardEpisodeSerial; }
        if (!bGuardCueQueued && !bGuardCueConsumed && Now - GuardObservedSince >= FMath::Max(.2f, Config->GuardObserveSeconds))
        {
            bGuardCueQueued = QueuePlayerCue(ESamuraiBossPlayerCue::SustainedGuard, ObservedPlayerSerial);
        }
    }
    else { GuardObservedSince = ContinuousGuardSince = -1.; bGuardCueQueued = bGuardCueConsumed = false; }
    const ACharacter* Player = Cast<ACharacter>(Target.Get());
    const USamuraiIncomingHitFeedbackComponent* IncomingFeedback = Target->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>();
    const FVector Away = (LastSeenLocation - Enemy->GetActorLocation()).GetSafeNormal2D();
    const bool bRetreating = Player && Player->GetCharacterMovement()->IsMovingOnGround()
        && !bAttack && !Combat->IsBlockRecoilActive() && !Combat->IsPrecisionDefenseHolding()
        && (!IncomingFeedback || !IncomingFeedback->IsStrongHitReacting())
        && FVector::DotProduct(Player->GetVelocity(), Away) >= FMath::Max(20.f, Config->RetreatObserveSpeed);
    if (bRetreating)
    {
        if (RetreatObservedSince < 0.) { RetreatObservedSince = Now; ++RetreatEpisodeSerial; }
        if (!bRetreatCueQueued && !bRetreatCueConsumed && Now - RetreatObservedSince >= FMath::Max(.1f, Config->RetreatObserveSeconds))
        {
            bRetreatCueQueued = QueuePlayerCue(ESamuraiBossPlayerCue::Retreat, ObservedPlayerSerial);
        }
    }
    else { RetreatObservedSince = -1.; bRetreatCueQueued = bRetreatCueConsumed = false; }
    PublishPlayerCue();
}
float ASamuraiEnemyAIController::GetPlayerCueWeight(const USamuraiEnemyMove* Move) const
{
    const FPlayerBehaviorCue* Cue = GetReadyPlayerCue();
    if (!Cue || !Move) return 1.f;
    const USamuraiEnemyConfig* Config = Enemy->Config;
    switch (Cue->Type)
    {
    case ESamuraiBossPlayerCue::SustainedGuard:
        return Move->Role == ESamuraiEnemyMoveRole::Finisher ? FMath::Clamp(Config->GuardFinisherWeight, 1.f, 5.f) : 1.f;
    case ESamuraiBossPlayerCue::RepeatedTap:
        return Move->Role == ESamuraiEnemyMoveRole::Finisher ? FMath::Clamp(Config->RepeatedTapFinisherWeight, 1.f, 5.f) : 1.f;
    case ESamuraiBossPlayerCue::AttackRecovery:
        return Move->Role == ESamuraiEnemyMoveRole::Pressure ? FMath::Clamp(Config->RecoveryPressureWeight, 1.f, 5.f) : 1.f;
    case ESamuraiBossPlayerCue::AttackCommitted:
        return Move->Role == ESamuraiEnemyMoveRole::Pressure ? FMath::Clamp(Config->RecoveryPressureWeight, 1.f, 5.f) : 1.f;
    case ESamuraiBossPlayerCue::Retreat:
        return Move->Role == ESamuraiEnemyMoveRole::GapCloser ? FMath::Clamp(Config->RetreatGapCloserWeight, 1.f, 5.f) : 1.f;
    default: return 1.f;
    }
}
bool ASamuraiEnemyAIController::TryPlayerResponseMovement()
{
    const FPlayerBehaviorCue* Cue = GetReadyPlayerCue();
    if (!Cue || IsExecutionBusy()) return false;
    const USamuraiEnemyConfig* Config = Enemy->Config;
    const float NearDistance = Config->EngagementDistance + Config->EngagementAcceptanceRadius;
    if (Cue->Type == ESamuraiBossPlayerCue::AttackCommitted && DistanceToTarget > NearDistance)
    {
        if (StartStrafe(TEXT("ReadPlayerAttack")))
        {
            ConsumePlayerCue(TEXT("ReadPlayerAttack"), true);
            return true;
        }
    }
    else if (Cue->Type == ESamuraiBossPlayerCue::Retreat && DistanceToTarget > NearDistance && !bInEngagementBand)
    {
        if (TryCommitMove(true)) return true;
        TransitionCombat(ESamuraiBossCombatState::Approach, TEXT("ReadPlayerRetreat"));
        TickApproach();
        return true;
    }
    return false;
}
bool ASamuraiEnemyAIController::IsPlayerMaintainingGuard() const
{
    const USamuraiCombatComponent* Combat = Target.IsValid() ? Target->FindComponentByClass<USamuraiCombatComponent>() : nullptr;
    return Combat && Combat->IsGuardDefenseActive();
}
bool ASamuraiEnemyAIController::HasReadyGuardFinisher() const
{
    for (const USamuraiEnemyMove* Move : Enemy->Config->Moves)
        if (Move && Move->Role == ESamuraiEnemyMoveRole::Finisher && IsMoveEligible(Move, Enemy->Config->EngagementDistance)) return true;
    return false;
}
void ASamuraiEnemyAIController::ClearGuardPress(FName Reason, bool bKeepFinisherPreference)
{
    if (bGuardPressActive || bGuardFinisherPreference) LastGuardPressExitReason = Reason;
    bGuardPressActive = false;
    if (!bKeepFinisherPreference) bGuardFinisherPreference = false;
}
bool ASamuraiEnemyAIController::TryStartGuardPress()
{
    const USamuraiEnemyAttackComponent* Attack = Enemy->Attacks;
    const USamuraiEnemyConfig* Config = Enemy->Config;
    if (!Attack || Attack->LastEndedAttackSerial == LastConsumedGuardAttackSerial
        || Attack->LastEndReason != ESamuraiEnemyAttackEndReason::Completed || !Attack->LastEndedMove
        || Attack->LastEndedMove->Role != ESamuraiEnemyMoveRole::Pressure
        || Attack->LastBlockedAttackSerial != Attack->LastEndedAttackSerial || Attack->LastBlockedDefender.Get() != Target.Get()) return false;
    // One real blocked execution is one tactical opportunity, including when
    // guard was released before its recovery ended. It cannot re-arm later.
    LastConsumedGuardAttackSerial = Attack->LastEndedAttackSerial;
    const double Now = GetWorld()->GetTimeSeconds();
    const float CloseLimit = Config->EngagementDistance + Config->EngagementAcceptanceRadius + Config->EngagementHysteresis;
    const bool bRetreating = RetreatObservedSince >= 0. && Now - RetreatObservedSince >= Config->RetreatObserveSeconds;
    if (Now - Attack->LastAttackEndedAt > Config->FollowUpContextSeconds
        || !bVisible || !IsPlayerMaintainingGuard() || ContinuousGuardSince < 0.
        || Now - ContinuousGuardSince < Config->GuardObserveSeconds || bRetreating
        || DistanceToTarget > CloseLimit
        || FMath::Abs(LastSeenLocation.Z - Enemy->GetActorLocation().Z) > Config->MaxAttackHeightDifference) return false;
    GuardPressSourceAttackSerial = Attack->LastEndedAttackSerial;
    if (!HasReadyGuardFinisher())
    {
        LastGuardPressExitReason = TEXT("GuardFollowUpsCooling");
        return StartStrafe(TEXT("GuardFollowUpsCooling"));
    }
    GuardPressStartedAt = Now;
    GuardPressUntil = Now + FMath::Clamp(Config->GuardPressSeconds, .1f, .8f);
    GuardPressTargetDistance = Config->EngagementDistance;
    bGuardFinisherPreference = true;
    for (const USamuraiEnemyMove* Move : Config->Moves)
        if (Move && Move->Role == ESamuraiEnemyMoveRole::Finisher && IsMoveEligible(Move, DistanceToTarget)) return false;
    if (DistanceToTarget <= GuardPressTargetDistance + Config->EngagementAcceptanceRadius) return false;
    bGuardPressActive = true;
    LastGuardPressExitReason = NAME_None;
    ++GuardPressCount;
    TransitionCombat(ESamuraiBossCombatState::Approach, TEXT("GuardPressAfterBlockedPressure"));
    return TickGuardPress();
}
bool ASamuraiEnemyAIController::TickGuardPress()
{
    if (!bGuardPressActive) return false;
    const double Now = GetWorld()->GetTimeSeconds();
    const USamuraiEnemyConfig* Config = Enemy->Config;
    const bool bRetreating = RetreatObservedSince >= 0. && Now - RetreatObservedSince >= Config->RetreatObserveSeconds;
    FName ExitReason;
    if (!bVisible || !Target.IsValid()) ExitReason = TEXT("GuardPressSightLost");
    else if (!IsPlayerMaintainingGuard()) ExitReason = TEXT("GuardReleased");
    else if (bRetreating) ExitReason = TEXT("GuardOpponentRetreated");
    else if (Now >= GuardPressUntil) ExitReason = TEXT("GuardPressExpired");
    else if (!HasReadyGuardFinisher()) ExitReason = TEXT("GuardFollowUpsCooling");
    else if (FMath::Abs(LastSeenLocation.Z - Enemy->GetActorLocation().Z) > Config->MaxAttackHeightDifference) ExitReason = TEXT("GuardPressHeightChanged");
    if (!ExitReason.IsNone())
    {
        ClearGuardPress(ExitReason);
        if (ExitReason == TEXT("GuardFollowUpsCooling") && StartStrafe(ExitReason)) return true;
        return false;
    }
    if (DistanceToTarget <= GuardPressTargetDistance + Config->EngagementAcceptanceRadius)
    {
        ClearGuardPress(TEXT("GuardPressRangeReached"), true);
        // The role preference only affects a normal legal weighted selection;
        // neither this movement nor its source block reserves an individual move.
        return TryCommitMove();
    }
    DesiredAttackRange = GuardPressTargetDistance;
    Enemy->GetCharacterMovement()->MaxWalkSpeed = Config->ApproachSpeed;
    RequestActorPath(GuardPressTargetDistance, TEXT("AdvanceAfterConfirmedBlock"));
    return true;
}
USamuraiEnemyMove* ASamuraiEnemyAIController::SelectMove(float Distance, bool bGapClosersOnly)
{
    SelectionReason = TEXT("LegalWeighted");
    TArray<USamuraiEnemyMove*> Eligible;
    USamuraiEnemyMove* DueSignature = nullptr;
    USamuraiEnemyMove* DueMove = nullptr;
    const USamuraiEnemyConfig* Config = Enemy->Config;
    for (USamuraiEnemyMove* Move : Config->Moves)
    {
        if (!IsMoveEligible(Move, Distance, bGapClosersOnly)) continue;
        Eligible.Add(Move);
    }
    if (bTapReengagePending && !bGapClosersOnly
        && Eligible.ContainsByPredicate([](const USamuraiEnemyMove* Move) { return Move->Role == ESamuraiEnemyMoveRole::Pressure; }))
    {
        // Keep finishers eligible. Repeated deflects must not trap the boss in
        // the same two pressure attacks forever; preference is only a weight.
        SelectionReason = TEXT("TapReengage");
    }
    for (USamuraiEnemyMove* Move : Eligible)
    {
        const int32 Budget = Move->MaxReadyMoveSkips > 0 ? Move->MaxReadyMoveSkips : Config->MaxEligibleMoveSkips;
        if (Move->bSignatureMove && Budget > 0 && EligibleMoveSkips.FindRef(Move) >= Budget
            && (!DueSignature || EligibleMoveSkips.FindRef(Move) > EligibleMoveSkips.FindRef(DueSignature))) DueSignature = Move;
        if (Budget > 0 && EligibleMoveSkips.FindRef(Move) >= Budget
            && (!DueMove || EligibleMoveSkips.FindRef(Move) > EligibleMoveSkips.FindRef(DueMove))) DueMove = Move;
    }
    // Priority is restricted to a currently legal opportunity. It never reserves
    // an attack, navigates to a special range, or forces the second opening move.
    if (DueSignature) { SelectionReason = TEXT("EligibleSignature"); return DueSignature; }
    if (DueMove) { SelectionReason = TEXT("EligibleVariety"); return DueMove; }
    const auto Weight = [this, Config](USamuraiEnemyMove* Move)
    {
        float Result = Move->Weight * (1.f + FMath::Min(10, EligibleMoveSkips.FindRef(Move)) * FMath::Max(0.f, Config->EligibleSkipWeightBonus));
        if (LastMove.Get() == Move) Result *= FMath::Clamp(Config->MoveRepeatWeightMultiplier, .05f, 1.f);
        if (bTapReengagePending && Move->Role == ESamuraiEnemyMoveRole::Pressure) Result *= 2.f;
        const float CueWeight = GetPlayerCueWeight(Move);
        Result *= CueWeight;
        if (bGuardFinisherPreference && IsPlayerMaintainingGuard() && Move->Role == ESamuraiEnemyMoveRole::Finisher && CueWeight <= 1.f)
            Result *= FMath::Clamp(Config->GuardFinisherWeight, 1.f, 5.f);
        if (FollowUpSource.IsValid() && FollowUpSource->FollowUpMoves.Contains(Move))
            Result *= FMath::Clamp(FollowUpSource->FollowUpWeightMultiplier, 1.f, 5.f);
        return Result;
    };
    float Total = 0.f;
    for (USamuraiEnemyMove* Move : Eligible) Total += Weight(Move);
    float Roll = FMath::FRandRange(0.f, Total);
    for (USamuraiEnemyMove* Move : Eligible)
    {
        Roll -= Weight(Move);
        if (Roll <= 0.f)
        {
            if (!bTapReengagePending && FollowUpSource.IsValid() && FollowUpSource->FollowUpMoves.Contains(Move)) SelectionReason = TEXT("LegalFollowUp");
            if (const FPlayerBehaviorCue* Cue = GetReadyPlayerCue()) SelectionReason = PlayerCueReason(Cue->Type);
            return Move;
        }
    }
    return Eligible.IsEmpty() ? nullptr : Eligible.Last();
}
bool ASamuraiEnemyAIController::TryCommitMove(bool bGapClosersOnly)
{
    if (!HasAttackContext()) return false;
    USamuraiEnemyMove* Move = SelectMove(DistanceToTarget, bGapClosersOnly);
    if (!Move) return false;
    const double Now = GetWorld()->GetTimeSeconds();
    SetPlannedMove(Move, SelectionReason);
    TransitionCombat(ESamuraiBossCombatState::Attack, SelectionReason);
    if (!Enemy->TryStartMove(Move, Target.Get()))
    {
        ClearGuardPress(TEXT("GuardCommitRejected"));
        SetPlannedMove(nullptr, TEXT("CommitRejected"));
        TransitionCombat(ESamuraiBossCombatState::Assess, TEXT("CommitRejected"));
        return false;
    }
    LastMoveReadySkips = EligibleMoveSkips.FindRef(Move);
    LastMoveSelectionReason = SelectionReason;
    ++MoveSelectionCount;
    ++EncounterMoveSelectionCount;
    if (Move->bSignatureMove) ++SignatureMoveSelectionCount;
    for (USamuraiEnemyMove* Candidate : Enemy->Config->Moves)
    {
        if (Candidate == Move) EligibleMoveSkips.Add(Candidate, 0);
        else if (IsMoveEligible(Candidate, DistanceToTarget))
            EligibleMoveSkips.FindOrAdd(Candidate) = FMath::Min(100000, EligibleMoveSkips.FindRef(Candidate) + 1);
    }
    LastMove = Move;
    LastMoveStartDistance = DistanceToTarget;
    LastMoveStartTime = Now;
    LastSelectedAttackSerial = Enemy->Attacks->AttackSerial;
    ClearGuardPress(Move->Role == ESamuraiEnemyMoveRole::Finisher ? TEXT("GuardFinisherCommitted") : TEXT("GuardLegalFollowUpCommitted"));
    ConsumePlayerCue(SelectionReason, GetPlayerCueWeight(Move) > 1.f);
    MoveReadyAt.Add(Move, Now + FMath::Max(0.f, Move->Cooldown));
    SetPlannedMove(nullptr, TEXT("Committed"));
    FollowUpSource.Reset();
    bPreferOrbitPending = false;
    bTapReengagePending = false;
    FollowUpExpiresAt = 0.;
    ClearFocus(EAIFocusPriority::Gameplay);
    return true;
}
void ASamuraiEnemyAIController::SetPlannedMove(USamuraiEnemyMove* Move, FName Reason)
{
    if (PlannedMove.Get() == Move) return;
    PlannedMove = Move;
    PlannedMoveReason = Reason;
    ++PlannedMoveRevision;
}
USamuraiEnemyMove* ASamuraiEnemyAIController::GetPlannedMove() const { return PlannedMove.Get(); }
int32 ASamuraiEnemyAIController::GetReadyMoveSkips(USamuraiEnemyMove* Move) const { return EligibleMoveSkips.FindRef(Move); }
float ASamuraiEnemyAIController::GetMoveCooldownRemaining(USamuraiEnemyMove* Move) const
{
    return GetWorld() && Move ? FMath::Max(0.f, static_cast<float>(MoveReadyAt.FindRef(Move) - GetWorld()->GetTimeSeconds())) : 0.f;
}
void ASamuraiEnemyAIController::ObserveAttackBoundary()
{
    const USamuraiEnemyAttackComponent* Attack = Enemy->Attacks;
    if (!Attack || Attack->AttackEndCount == LastObservedAttackEndCount) return;
    LastObservedAttackEndCount = Attack->AttackEndCount;
    if (Attack->LastEndedMove && Attack->LastEndedMove->bCooldownAfterFinish)
        MoveReadyAt.Add(Attack->LastEndedMove.Get(), Attack->LastAttackEndedAt + FMath::Max(0.f, Attack->LastEndedMove->Cooldown));
    LastCompletedAttackCount = Attack->CompletedAttackCount;
    // Legacy burst fields remain diagnostics only; they never schedule behavior.
    CompletedBurstAttacks = LastCompletedAttackCount;
    BurstAttackGoal = 0;
    FollowUpSource.Reset();
    bPreferOrbitPending = false;
    bTapReengagePending = false;
    FollowUpExpiresAt = 0.;
    switch (Attack->LastEndReason)
    {
    case ESamuraiEnemyAttackEndReason::Completed:
        ConfirmedTapStreak = 0;
        if (Attack->LastEndedMove)
        {
            FollowUpSource = Attack->LastEndedMove.Get();
            bPreferOrbitPending = Attack->LastEndedMove->Role == ESamuraiEnemyMoveRole::Finisher
                || Attack->LastEndedMove->bPreferOrbitAfterFinish;
            FollowUpExpiresAt = GetWorld()->GetTimeSeconds() + Enemy->Config->FollowUpContextSeconds;
        }
        break;
    case ESamuraiEnemyAttackEndReason::TapParried:
        // The existing short physical reaction must finish first. This only
        // prefers a currently legal Pressure move at the next safe decision.
        bTapReengagePending = true;
        FollowUpExpiresAt = GetWorld()->GetTimeSeconds() + Enemy->Config->FollowUpContextSeconds;
        if (bVisible)
        {
            const double Now = GetWorld()->GetTimeSeconds();
            ConfirmedTapStreak = Now - LastConfirmedTapAt <= 4. ? ConfirmedTapStreak + 1 : 1;
            LastConfirmedTapAt = Now;
            if (ConfirmedTapStreak >= 2)
            {
                const USamuraiCombatComponent* Combat = Target.IsValid() ? Target->FindComponentByClass<USamuraiCombatComponent>() : nullptr;
                QueuePlayerCue(ESamuraiBossPlayerCue::RepeatedTap, Combat ? Combat->ActionSerial : INDEX_NONE);
                ConfirmedTapStreak = 0;
                PublishPlayerCue();
            }
        }
        break;
    case ESamuraiEnemyAttackEndReason::PrecisionParried:
    case ESamuraiEnemyAttackEndReason::Interrupted:
    case ESamuraiEnemyAttackEndReason::OwnerUnavailable:
    case ESamuraiEnemyAttackEndReason::None:
        ConfirmedTapStreak = 0;
        break;
    }
}
bool ASamuraiEnemyAIController::FindStrafeDestination(float Duration, FVector& OutDestination) const
{
    const ASamuraiEnemyCharacter* BossPawn = Enemy.Get();
    const USamuraiEnemyConfig* Config = BossPawn->Config;
    UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
    if (!Nav) return false;
    const FVector Start = BossPawn->GetActorLocation();
    const FVector Radial = (Start - LastSeenLocation).GetSafeNormal2D();
    if (Radial.IsNearlyZero()) return false;
    // A long bout is several short arcs, never a long chord through the player.
    // Crowding grows the radius without changing the chosen orbit direction.
    const float DesiredRadius = FMath::Max(Config->ClosePressureDistance + 30.f, Config->OrbitDistance);
    const float StartRadius = FVector::Dist2D(Start, LastSeenLocation);
    const float RadialStep = FMath::Clamp(Config->OrbitRadialStep, 10.f, 120.f);
    const float Radius = FMath::Clamp(DesiredRadius, FMath::Max(50.f, StartRadius - RadialStep), StartRadius + RadialStep);
    const float Travel = FMath::Max(10.f, Config->StrafeSpeed) * FMath::Min(FMath::Max(Duration, .3f), .9f);
    const float Arc = FMath::Clamp(FMath::RadiansToDegrees(Travel * .8f / Radius), 8.f,
        FMath::Clamp(Config->OrbitSegmentAngle, 15.f, 45.f));
    for (const float Fraction : {1.f, .75f, .5f})
    {
        FVector Candidate = LastSeenLocation + Radial.RotateAngleAxis(StrafeDirection * Arc * Fraction, FVector::UpVector) * Radius;
        Candidate.Z = Start.Z;
        FNavLocation Projected;
        if (!Nav->ProjectPointToNavigation(Candidate, Projected, FVector(60.f,60.f,160.f))
            || FVector::Dist2D(Candidate, Projected.Location) > 70.f
            || FVector::Dist2D(Start, Projected.Location) < 30.f) continue;
        const float EndRadius = FVector::Dist2D(Projected.Location, LastSeenLocation);
        // Do not reject all escape paths merely because their first point is
        // already inside the nominal safety ring. A crowded path must open room.
        if (StartRadius <= Config->ClosePressureDistance && EndRadius < StartRadius + 15.f) continue;
        UNavigationPath* Path = UNavigationSystemV1::FindPathToLocationSynchronously(GetWorld(), Start, Projected.Location, const_cast<ASamuraiEnemyCharacter*>(BossPawn));
        if (!Path || !Path->IsValid() || Path->IsPartial() || Path->PathPoints.Num() < 2 || Path->GetPathLength() > Travel + 60.f) continue;
        bool bCutsAcrossPlayer = false;
        const float SafeRadius = FMath::Min(StartRadius * .94f,
            FMath::Max(Config->ClosePressureDistance + 10.f, FMath::Min(StartRadius, Radius) * .88f));
        for (int32 Index = 1; Index < Path->PathPoints.Num(); ++Index)
        {
            FVector A = Path->PathPoints[Index - 1] - LastSeenLocation;
            FVector B = Path->PathPoints[Index] - LastSeenLocation;
            A.Z = B.Z = 0.f;
            const FVector Segment = B - A;
            const double Alpha = Segment.IsNearlyZero() ? 0. : FMath::Clamp(FVector::DotProduct(-A, Segment) / Segment.SizeSquared(), 0., 1.);
            if ((A + Alpha * Segment).SizeSquared2D() < FMath::Square(SafeRadius)) { bCutsAcrossPlayer = true; break; }
        }
        if (bCutsAcrossPlayer) continue;
        OutDestination = Projected.Location;
        return true;
    }
    return false;
}
bool ASamuraiEnemyAIController::PrepareStrafeDestination(float Duration, FVector& OutDestination)
{
    if (FindStrafeDestination(Duration, OutDestination)) return true;
    if (StrafeDirectionChanges > 0) return false;
    // A boundary may invalidate one side. Permit one deliberate reversal for
    // this whole bout; a moving player never causes per-tick side alternation.
    StrafeDirection = -StrafeDirection;
    ++StrafeDirectionChanges;
    return FindStrafeDestination(Duration, OutDestination);
}
bool ASamuraiEnemyAIController::StartStrafe(FName Reason)
{
    const USamuraiEnemyConfig* Config = Enemy->Config;
    const double Now = GetWorld()->GetTimeSeconds();
    if (!Config->bEnableStrafe || IsExecutionBusy() || !bVisible || Now < NextOrbitTime
        || FMath::Abs(LastSeenLocation.Z - Enemy->GetActorLocation().Z) > Config->MaxAttackHeightDifference
        || DistanceToTarget > Config->OrbitDistance * 1.75f) return false;
    const float Minimum = FMath::Max(FMath::Clamp(Config->OrbitMinimumSeconds, .1f, 6.f), FMath::Clamp(Config->StrafeSecondsMin, .1f, 8.f));
    const float Duration = FMath::FRandRange(Minimum, FMath::Clamp(Config->StrafeSecondsMax, Minimum, 8.f));
    StrafeDirection = FMath::RandBool() ? 1 : -1;
    StrafeDirectionChanges = 0;
    if (!PrepareStrafeDestination(Duration, StrafeDestination)) { NextOrbitTime = Now + Config->OrbitRetrySeconds; return false; }
    TransitionCombat(ESamuraiBossCombatState::Orbit, Reason, Duration);
    if (!bOrbitPathAccepted) { EndStrafe(true, TEXT("OrbitInitialPathFailed")); return false; }
    return true;
}
void ASamuraiEnemyAIController::EndStrafe(bool bInterrupted, FName Reason)
{
    if (CombatState != ESamuraiBossCombatState::Orbit) return;
    LastStrafeExitReason = !Reason.IsNone() ? Reason : bInterrupted ? TEXT("OrbitInterrupted") : TEXT("OrbitComplete");
    TransitionCombat(EncounterState == ESamuraiBossEncounterState::Engaged ? ESamuraiBossCombatState::Assess : ESamuraiBossCombatState::None,
        LastStrafeExitReason, 0.f, bInterrupted);
}
void ASamuraiEnemyAIController::TickAssess()
{
    const USamuraiEnemyConfig* Config = Enemy->Config;
    if (FMath::Abs(LastSeenLocation.Z - Enemy->GetActorLocation().Z) > Config->MaxAttackHeightDifference)
    {
        TransitionCombat(ESamuraiBossCombatState::Approach, TEXT("ResolveHeight"));
        TickApproach();
        return;
    }
    // The complete finisher (including pawn-owned recovery) earns a sustained
    // spacing tactic. A ready Probe must not suppress this on every boundary.
    if (bPreferOrbitPending && !(DistanceToTarget <= Config->OrbitCloseResponseDistance && IsPlayerAdvancing()))
    {
        if (StartStrafe(TEXT("FinisherOrbit"))) return;
    }
    if (TryStartGuardPress()) return;
    if (TryPlayerResponseMovement()) return;
    if (TryCommitMove()) return;
    const bool bReadyHere = HasReadyRange(DistanceToTarget);
    float ReadyRange = Config->EngagementDistance;
    const bool bReadyNearby = FindNearestReadyRange(DistanceToTarget, ReadyRange);
    // A geometric range belonging to a cooling finisher is not a usable attack
    // opportunity. Step a little into the nearest READY close move's range;
    // never back away merely to manufacture a gap-closer opportunity.
    if (!bReadyHere && bReadyNearby && ReadyRange > DistanceToTarget + Config->EngagementAcceptanceRadius)
    {
        DesiredAttackRange = ReadyRange;
        RepositionGoalRange = ReadyRange + 35.f;
        RepositionRadial = (Enemy->GetActorLocation() - LastSeenLocation).GetSafeNormal2D();
        if (RepositionRadial.IsNearlyZero()) RepositionRadial = -Enemy->GetActorForwardVector();
        RepositionTargetAnchor = LastSeenLocation;
        TransitionCombat(ESamuraiBossCombatState::Reposition, TEXT("NearestReadyRange"), Config->RepositionTimeoutSeconds);
        TickReposition();
        return;
    }
    if (bReadyHere)
    {
        // Keep an existing short movement while the body turns. Once this
        // bounded interval expires, face the player while circling instead.
        if (GetWorld()->GetTimeSeconds() - CombatEnteredAt < FMath::Clamp(Config->FacingAssessSeconds, .05f, .5f)) return;
        if (StartStrafe(TEXT("FaceWhileCircling"))) return;
    }
    else if ((bInEngagementBand || HasLegalRange(DistanceToTarget)) && DistanceToTarget <= Config->OrbitDistance
        && StartStrafe(TEXT("MovesCoolingOrNoCloseRange"))) return;
    if (!bInEngagementBand)
    {
        TransitionCombat(ESamuraiBossCombatState::Approach, TEXT("CloseToEngagementRange"));
        TickApproach();
    }
    else if (!bReadyHere && bReadyNearby)
    {
        // The close band prevents chase oscillation, but cannot suppress a
        // necessary small spacing correction when every ready range is outside it.
        DesiredAttackRange = ReadyRange;
        RepositionGoalRange = FMath::Max(Config->ClosePressureDistance, ReadyRange + (ReadyRange > DistanceToTarget ? 35.f : -35.f));
        RepositionRadial = (Enemy->GetActorLocation() - LastSeenLocation).GetSafeNormal2D();
        RepositionTargetAnchor = LastSeenLocation;
        TransitionCombat(ESamuraiBossCombatState::Reposition, TEXT("MaintainReadySpacing"), Config->RepositionTimeoutSeconds);
        TickReposition();
    }
}
void ASamuraiEnemyAIController::TickApproach()
{
    const USamuraiEnemyConfig* Config = Enemy->Config;
    if (TickGuardPress()) return;
    if (const FPlayerBehaviorCue* Cue = GetReadyPlayerCue())
        if (Cue->Type == ESamuraiBossPlayerCue::AttackCommitted && TryPlayerResponseMovement()) return;
    // Every move keeps its own legal range. Pursuit cannot suppress a legal
    // Pressure/Finisher while waiting for an arbitrary global distance gate.
    if (TryCommitMove()) return;
    if (FMath::Abs(LastSeenLocation.Z - Enemy->GetActorLocation().Z) > Config->MaxAttackHeightDifference)
    {
        // Two actors may share XY while standing on different reachable floors.
        // Resolve the real navigation height before applying a radial standoff.
        Enemy->GetCharacterMovement()->MaxWalkSpeed = Config->ApproachSpeed;
        RequestActorPath(Config->EngagementAcceptanceRadius, TEXT("ResolveVisibleTargetHeight"));
        return;
    }
    if (bInEngagementBand)
    {
        TransitionCombat(ESamuraiBossCombatState::Assess, TEXT("EngagementRangeReached"));
        TickAssess();
        return;
    }
    Enemy->GetCharacterMovement()->MaxWalkSpeed = DistanceToTarget > Config->ApproachDistance ? Config->ChaseSpeed : Config->ApproachSpeed;
    DesiredAttackRange = Config->EngagementDistance;
    if (!RequestActorPath(DesiredAttackRange, TEXT("PursueVisibleActor")) && bActorEarlyArrivalPending)
    {
        const double Now = GetWorld()->GetTimeSeconds();
        if (Now >= NextPathTime)
        {
            // Reuse the existing full, nonpartial, collision-driven orbit path
            // to change angle. Never spam the same falsely successful actor goal.
            if (StartStrafe(TEXT("RecoverEarlyNavigationArrival"))) bActorEarlyArrivalPending = false;
            else NextPathTime = Now + FMath::Max(.4f, Config->OrbitRetrySeconds);
        }
        return;
    }
    if (const FPlayerBehaviorCue* Cue = GetReadyPlayerCue())
    {
        if (GetMoveStatus() == EPathFollowingStatus::Moving
            && (Cue->Type == ESamuraiBossPlayerCue::Retreat || Cue->Type == ESamuraiBossPlayerCue::AttackRecovery))
            ConsumePlayerCue(Cue->Type == ESamuraiBossPlayerCue::Retreat ? TEXT("FollowObservedRetreat") : TEXT("CloseOnPlayerRecovery"), true);
    }
}
void ASamuraiEnemyAIController::TickReposition()
{
    const USamuraiEnemyConfig* Config = Enemy->Config;
    if (FMath::Abs(LastSeenLocation.Z - Enemy->GetActorLocation().Z) > Config->MaxAttackHeightDifference)
    { TransitionCombat(ESamuraiBossCombatState::Approach, TEXT("ResolveHeight")); TickApproach(); return; }
    if (TryCommitMove()) return;
    if (GetWorld()->GetTimeSeconds() >= StateDeadline)
    {
        TransitionCombat(ESamuraiBossCombatState::Assess, bPathFailed ? TEXT("RepositionPathFailed") : TEXT("RepositionBoundary"));
        return;
    }
    const double Now = GetWorld()->GetTimeSeconds();
    // A failed request has a bounded retry, not a permanent veto that bounces
    // Assess/Reposition forever without ever submitting another path.
    if (bPathFailed && Now < NextPathTime) return;
    // The intended radial side/range belongs to this short movement. A target
    // moving a few centimetres must not produce a new backward/forward goal.
    if (Now >= NextPathTime && FVector::Dist2D(RepositionTargetAnchor, LastSeenLocation) >= Config->PositionGoalUpdateDistance)
    {
        RepositionTargetAnchor = LastSeenLocation;
        RepositionRadial = (Enemy->GetActorLocation() - LastSeenLocation).GetSafeNormal2D();
    }
    // Put the path endpoint beyond the desired spacing so the .05s decision
    // timer sees a legal range before path arrival can zero movement. This is
    // navigation look-ahead, never permission to attack outside authored range.
    const FVector Destination = RepositionTargetAnchor + RepositionRadial * RepositionGoalRange;
    const bool bAtGoal = FVector::Dist2D(Enemy->GetActorLocation(), Destination) <= Config->EngagementAcceptanceRadius;
    if ((bAtGoal || (HasReadyRange(DistanceToTarget) && !HasAttackContext()))
        && Now - CombatEnteredAt >= Config->RepositionMinimumSeconds)
    {
        TransitionCombat(ESamuraiBossCombatState::Assess, TEXT("StableSpacingReached"));
        TickAssess();
        return;
    }
    Enemy->GetCharacterMovement()->MaxWalkSpeed = Config->StrafeSpeed;
    RequestPath(Destination, FMath::Min(4.f, Config->EngagementAcceptanceRadius), TEXT("StableCloseSpacing"));
}
bool ASamuraiEnemyAIController::IsPlayerAdvancing() const
{
    const ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(Target.Get());
    if (!Player || !Player->Combat || !Player->GetCharacterMovement()->IsMovingOnGround()
        || !Player->Combat->CanMove() || Player->Combat->IsBlockRecoilActive() || Player->MoveInput.IsNearlyZero()) return false;
    const USamuraiIncomingHitFeedbackComponent* Feedback = Player->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>();
    if (Feedback && Feedback->IsStrongHitReacting()) return false;
    const FVector TowardBoss = (Enemy->GetActorLocation() - Player->GetActorLocation()).GetSafeNormal2D();
    return FVector::DotProduct(Player->GetVelocity(), TowardBoss) >= Enemy->Config->RetreatObserveSpeed;
}
bool ASamuraiEnemyAIController::HasUsableOrbitResponse() const
{
    const FPlayerBehaviorCue* Cue = GetReadyPlayerCue();
    const AActor* Player = Target.Get();
    const USamuraiCombatComponent* Combat = Player ? Player->FindComponentByClass<USamuraiCombatComponent>() : nullptr;
    if (!Cue || !Combat || !HasAttackContext()) return false;
    if (Cue->Type == ESamuraiBossPlayerCue::AttackRecovery)
        return Combat->ActionSerial == Cue->ActionSerial && Combat->GetCurrentPhase() == ESamuraiActionPhase::Recovery && HasReadyRange(DistanceToTarget);
    if (Cue->Type != ESamuraiBossPlayerCue::Retreat) return false;
    const ACharacter* PlayerCharacter = Cast<ACharacter>(Player);
    const USamuraiIncomingHitFeedbackComponent* Feedback = Player->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>();
    if (!PlayerCharacter || !PlayerCharacter->GetCharacterMovement()->IsMovingOnGround() || Combat->IsBlockRecoilActive()
        || (Feedback && Feedback->IsStrongHitReacting())) return false;
    const FVector Radial = (Player->GetActorLocation() - Enemy->GetActorLocation()).GetSafeNormal2D();
    if (FVector::DotProduct(Player->GetVelocity(), Radial) < Enemy->Config->RetreatObserveSpeed) return false;
    for (const USamuraiEnemyMove* Move : Enemy->Config->Moves)
        if (IsMoveEligible(Move, DistanceToTarget, true)) return true;
    return false;
}
void ASamuraiEnemyAIController::TickOrbit()
{
    const USamuraiEnemyConfig* Config = Enemy->Config;
    const double Now = GetWorld()->GetTimeSeconds();
    StrafeTravelDistance += FVector::Dist2D(LastStrafeSampleLocation, Enemy->GetActorLocation());
    LastStrafeSampleLocation = Enemy->GetActorLocation();
    StrafeTimeRemaining = FMath::Max(0.f, static_cast<float>(StateDeadline - Now));
    if (!Config->bEnableStrafe || !bVisible
        || FMath::Abs(LastSeenLocation.Z - Enemy->GetActorLocation().Z) > Config->MaxAttackHeightDifference)
    {
        EndStrafe(true, TEXT("OrbitContextLost"));
        TickAssess();
        return;
    }
    if (StrafeTimeRemaining <= 0.f)
    {
        EndStrafe(false);
        TickAssess();
        return;
    }
    if (!Enemy->IsPostAttackRecovery())
    {
    // A long neutral orbit is a maximum opportunity to observe, not a locked
    // animation. Real voluntary movement can reclaim the exchange promptly.
    if (IsPlayerAdvancing())
    {
        if (OrbitAdvanceSince < 0.) OrbitAdvanceSince = Now;
    }
    else OrbitAdvanceSince = -1.;
    const bool bCloseChallenge = OrbitAdvanceSince >= 0.
        && Now - OrbitAdvanceSince >= Config->OrbitResponseSeconds
        && DistanceToTarget <= Config->OrbitCloseResponseDistance;
    const bool bLiveRetreat = RetreatObservedSince >= 0.
        && Now - RetreatObservedSince >= Config->RetreatObserveSeconds
        && DistanceToTarget > Config->MeleeExitDistance;
    if (bCloseChallenge || bLiveRetreat)
    {
        EndStrafe(true, bCloseChallenge ? TEXT("OrbitPlayerClosed") : TEXT("OrbitPlayerRetreated"));
        bPreferOrbitPending = false;
        NextOrbitTime = Now + 1.;
        if (!TryCommitMove(bLiveRetreat))
        {
            TransitionCombat(ESamuraiBossCombatState::Approach,
                bCloseChallenge ? TEXT("MeetCloseChallenge") : TEXT("PursueOrbitRetreat"));
            TickApproach();
        }
        return;
    }
    // A delayed recovery observation must still describe a usable opening.
    if (StateElapsed >= Config->OrbitResponseSeconds && HasUsableOrbitResponse())
    {
        EndStrafe(true, TEXT("OrbitUsablePlayerOpening"));
        TickAssess();
        return;
    }
    }
    const bool bCrowdedNow = DistanceToTarget <= Config->ClosePressureDistance;
    if (bCrowdedNow && !bStrafeCrowded) ++StrafeCrowdingCount;
    bStrafeCrowded = bCrowdedNow;
    if (bPathFailed)
    {
        if (StrafeDirectionChanges > 0) { EndStrafe(true, TEXT("OrbitBoundaryBlocked")); TickAssess(); return; }
        StrafeDirection = -StrafeDirection;
        ++StrafeDirectionChanges;
        bPathFailed = false;
        NextPathTime = Now;
    }
    const FVector Outward = (Enemy->GetActorLocation() - LastSeenLocation).GetSafeNormal2D();
    const bool bCrowdedGoalStale = bCrowdedNow
        && (FVector::DotProduct(StrafeDestination - Enemy->GetActorLocation(), Outward) < 10.f
            || FVector::Dist2D(StrafeTargetAtSegment, LastSeenLocation) >= Config->PositionGoalUpdateDistance);
    // Continue a fixed-side bout across short complete paths. Reissue only near
    // the current segment's end, never every think and never with a new deadline.
    if (StrafeTimeRemaining > .08f && Now >= NextPathTime
        && (bCrowdedGoalStale || GetMoveStatus() == EPathFollowingStatus::Idle
            || FVector::Dist2D(Enemy->GetActorLocation(), StrafeDestination) <= FMath::Max(45.f, Config->StrafeSpeed * .25f)))
    {
        FVector NextDestination;
        if (!PrepareStrafeDestination(StrafeTimeRemaining, NextDestination)
            || !RequestPath(NextDestination, Config->EngagementAcceptanceRadius, bCrowdedNow ? TEXT("OrbitCrowdingEscape") : TEXT("OrbitNextArc"), true))
        { EndStrafe(true, TEXT("OrbitNoValidContinuation")); TickAssess(); return; }
        StrafeDestination = NextDestination;
        StrafeTargetAtSegment = LastSeenLocation;
        // A projected half-arc can be shorter than the usual refresh interval.
        // Schedule its handoff before arrival, without rebuilding long segments.
        const float Speed = FMath::Max(10.f, Config->StrafeSpeed);
        const float LookAhead = FMath::Max(45.f, Speed * .25f);
        NextPathTime = FMath::Min(NextPathTime, Now
            + FMath::Max(.05f, (FVector::Dist2D(Enemy->GetActorLocation(), StrafeDestination) - LookAhead) / Speed));
        ++StrafeSegmentCount;
    }
}
void ASamuraiEnemyAIController::TickEngaged()
{
    SetFocalPoint(LastSeenLocation, EAIFocusPriority::Gameplay);
    if (CombatState == ESamuraiBossCombatState::None || CombatState == ESamuraiBossCombatState::Attack || CombatState == ESamuraiBossCombatState::Reaction)
    {
        const bool bAlert = bPendingAlert;
        bPendingAlert = false;
        TransitionCombat(bAlert ? ESamuraiBossCombatState::Alert : ESamuraiBossCombatState::Assess,
            bAlert ? TEXT("TargetAcquired") : TEXT("ExecutionReleased"), bAlert ? Enemy->Config->AlertSeconds : 0.f);
    }
    switch (CombatState)
    {
    case ESamuraiBossCombatState::Alert:
        if (GetWorld()->GetTimeSeconds() >= StateDeadline) { TransitionCombat(ESamuraiBossCombatState::Assess, TEXT("AlertComplete")); TickAssess(); }
        break;
    case ESamuraiBossCombatState::Assess: TickAssess(); break;
    case ESamuraiBossCombatState::Approach: TickApproach(); break;
    case ESamuraiBossCombatState::Reposition: TickReposition(); break;
    case ESamuraiBossCombatState::Orbit: TickOrbit(); break;
    default: break;
    }
}
void ASamuraiEnemyAIController::TickInvestigating()
{
    if (GetWorld()->GetTimeSeconds() >= EncounterDeadline)
    { TransitionEncounter(ESamuraiBossEncounterState::Returning, TEXT("SightMemoryExpired")); TickReturning(); return; }
    SyncLegacyLocomotionState();
    SetFocalPoint(LastSeenLocation, EAIFocusPriority::Gameplay);
    if (FVector::Dist2D(Enemy->GetActorLocation(), LastSeenLocation) <= 55.f) { StopOwnedNavigation(TEXT("LastSeenPositionReached")); return; }
    Enemy->GetCharacterMovement()->MaxWalkSpeed = Enemy->Config->ApproachSpeed;
    RequestPath(LastSeenLocation, 35.f, TEXT("InvestigateLastSeenPosition"));
}
void ASamuraiEnemyAIController::TickReturning()
{
    SyncLegacyLocomotionState();
    if (FVector::Dist2D(Enemy->GetActorLocation(), Enemy->HomeLocation) <= 65.f)
    { TransitionEncounter(ESamuraiBossEncounterState::Dormant, TEXT("HomeReached")); return; }
    Enemy->GetCharacterMovement()->MaxWalkSpeed = Enemy->Config->ChaseSpeed;
    RequestPath(Enemy->HomeLocation, 45.f, TEXT("ReturnHome"));
}
void ASamuraiEnemyAIController::Think()
{
    ASamuraiEnemyCharacter* BossPawn = Enemy.Get();
    if (!BossPawn || !HasAuthority()) return;
    if (BossPawn->IsDead()) { StopEnemyLogic(); return; }
    if (!BossPawn->bAIEnabled || !BossPawn->Config)
    {
        // Blueprint may write bAIEnabled directly instead of calling the pawn's
        // helper. Explicit disable releases contact/root ownership as well.
        if (EncounterState != ESamuraiBossEncounterState::Disabled && BossPawn->Attacks)
            BossPawn->Attacks->CancelAttack(ESamuraiEnemyAttackEndReason::OwnerUnavailable);
        TransitionEncounter(ESamuraiBossEncounterState::Disabled, TEXT("Disabled"));
        TransitionCombat(ESamuraiBossCombatState::None, TEXT("Disabled"));
        return;
    }
    if (EncounterState == ESamuraiBossEncounterState::Disabled) TransitionEncounter(ESamuraiBossEncounterState::Dormant, TEXT("Enabled"));
    const double Now = GetWorld()->GetTimeSeconds();
    UpdateNavigationDiagnostics();
    StateElapsed = FMath::Max(0.f, static_cast<float>(Now - CombatEnteredAt));
    EncounterStateElapsed = FMath::Max(0.f, static_cast<float>(Now - EncounterEnteredAt));
    if (bGuardFinisherPreference && !bGuardPressActive
        && (Now >= GuardPressUntil || !IsPlayerMaintainingGuard())) ClearGuardPress(TEXT("GuardPreferenceExpired"));
    if (FollowUpExpiresAt > 0. && Now >= FollowUpExpiresAt)
    {
        FollowUpSource.Reset();
        bTapReengagePending = bPreferOrbitPending = false;
        FollowUpExpiresAt = 0.;
    }
    if (!Target.IsValid() && EncounterState != ESamuraiBossEncounterState::Returning)
    {
        TArray<AActor*> Perceived;
        Senses->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Perceived);
        for (AActor* Candidate : Perceived)
            if (IsLivingPlayer(Candidate) && FVector::Dist2D(Candidate->GetActorLocation(), BossPawn->HomeLocation) < BossPawn->Config->LeashRadius - 100.f)
            { Acquire(Candidate); if (Target.IsValid()) break; }
    }
    if (Target.IsValid())
    {
        TArray<AActor*> Perceived;
        Senses->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Perceived);
        const bool bKnownEncounter = EncounterState == ESamuraiBossEncounterState::Engaged || EncounterState == ESamuraiBossEncounterState::Investigating;
        bVisible = bKnownEncounter ? HasKnownTargetSight() : Perceived.Contains(Target.Get()) && LineOfSightTo(Target.Get());
        if (bVisible) { LastSeenLocation = Target->GetActorLocation(); LastSeenTime = Now; }
        else if (bNavTracksActor) StopOwnedNavigation(TEXT("ActorGoalSightLost"));
        UpdateDistanceBand(FVector::Dist2D(BossPawn->GetActorLocation(), LastSeenLocation));
    }
    // Collect visible behavior while execution is busy, but only the later
    // tactical branch may consume a matured cue. This cannot cancel a montage.
    ObservePlayerBehavior();
    ObserveAttackBoundary();
    ESamuraiBossEncounterState Desired = EncounterState;
    FName Reason = TEXT("EncounterUnchanged");
    if (EncounterState != ESamuraiBossEncounterState::Returning)
    {
        if (!IsLivingPlayer(Target.Get()))
        {
            if (EncounterState != ESamuraiBossEncounterState::Dormant) { Desired = ESamuraiBossEncounterState::Returning; Reason = TEXT("TargetUnavailable"); }
        }
        else if (FVector::Dist2D(BossPawn->GetActorLocation(), BossPawn->HomeLocation) > BossPawn->Config->LeashRadius
            || FVector::Dist2D(LastSeenLocation, BossPawn->HomeLocation) > BossPawn->Config->LeashRadius)
        { Desired = ESamuraiBossEncounterState::Returning; Reason = TEXT("LeashExceeded"); }
        else if (bVisible) { Desired = ESamuraiBossEncounterState::Engaged; Reason = TEXT("TargetVisible"); }
        else if (Now - LastSeenTime >= BossPawn->Config->SightMemorySeconds)
        { Desired = ESamuraiBossEncounterState::Returning; Reason = TEXT("SightMemoryExpired"); }
        else { Desired = ESamuraiBossEncounterState::Investigating; Reason = TEXT("SightLost"); }
    }
    if (IsExecutionBusy())
    {
        // A pending disengage is intent, not permission to overwrite attack or
        // reaction ownership. Keep target/memory until the lease really ends.
        if (Desired != EncounterState)
        {
            if (!bHasDeferredEncounterExit || DeferredEncounterState != ESamuraiBossEncounterState::Returning)
                DeferredEncounterState = Desired;
            bHasDeferredEncounterExit = true;
        }
        const USamuraiEnemyMove* Executing = BossPawn->Attacks ? BossPawn->Attacks->GetCurrentMove() : nullptr;
        if (BossPawn->CanMoveDuringExecution() && bVisible && Desired == ESamuraiBossEncounterState::Engaged)
        {
            if (Executing && Executing->bMovingUpperBodyAttack)
            {
                TransitionCombat(ESamuraiBossCombatState::Attack, TEXT("MovingCombo"));
                BossPawn->GetCharacterMovement()->MaxWalkSpeed = FMath::Min(Executing->MovingAttackSpeed,
                    FMath::Max(80.f, (DistanceToTarget - Executing->MovingAttackStandOff) * 5.f));
                // Ease the approach and keep an 18cm hysteresis band at fist range.
                if (DistanceToTarget <= Executing->MovingAttackStandOff)
                    StopOwnedNavigation(TEXT("MovingComboInReach"));
                else if (GetMoveStatus() != EPathFollowingStatus::Idle || DistanceToTarget > Executing->MovingAttackStandOff + 18.f)
                    RequestActorPath(Executing->MovingAttackStandOff, TEXT("MovingComboPursuit"));
            }
            else if (BossPawn->IsPostAttackRecovery())
            {
                if (CombatState != ESamuraiBossCombatState::Orbit)
                {
                    StrafeDirection = FMath::RandBool() ? 1 : -1;
                    StrafeDirectionChanges = 0;
                    const float Remaining = static_cast<float>(BossPawn->AttackRecoveryUntil - Now);
                    if (PrepareStrafeDestination(Remaining, StrafeDestination))
                        TransitionCombat(ESamuraiBossCombatState::Orbit, TEXT("PostAttackRecoveryOrbit"), Remaining);
                }
                if (CombatState == ESamuraiBossCombatState::Orbit) TickOrbit();
            }
            return;
        }
        const bool bOwnsAttack = BossPawn->Attacks && BossPawn->Attacks->IsAttacking();
        const bool bReaction = !bOwnsAttack && (BossPawn->State == ESamuraiEnemyState::Stagger || BossPawn->State == ESamuraiEnemyState::Airborne
            || !BossPawn->GetCharacterMovement()->IsMovingOnGround()
            || (BossPawn->AirborneReaction && BossPawn->AirborneReaction->IsAirborne())
            || (CombatState == ESamuraiBossCombatState::Reaction && BossPawn->State == ESamuraiEnemyState::Recover));
        TransitionCombat(bReaction ? ESamuraiBossCombatState::Reaction : ESamuraiBossCombatState::Attack,
            bReaction ? TEXT("ReactionOwnsExecution") : TEXT("AttackOwnsExecution"));
        if (bReaction) { FollowUpSource.Reset(); bPreferOrbitPending = false; ClearGuardPress(TEXT("ReactionOwnsExecution")); }
        return;
    }
    if (bHasDeferredEncounterExit && DeferredEncounterState == ESamuraiBossEncounterState::Returning)
    { Desired = DeferredEncounterState; Reason = TEXT("DeferredDisengageAfterExecution"); }
    bHasDeferredEncounterExit = false;
    TransitionEncounter(Desired, Reason);
    switch (EncounterState)
    {
    case ESamuraiBossEncounterState::Engaged: TickEngaged(); break;
    case ESamuraiBossEncounterState::Investigating: TickInvestigating(); break;
    case ESamuraiBossEncounterState::Returning: TickReturning(); break;
    case ESamuraiBossEncounterState::Dormant: TransitionCombat(ESamuraiBossCombatState::None, TEXT("Dormant")); SyncLegacyLocomotionState(); break;
    default: break;
    }
}
void ASamuraiEnemyAIController::OnMoveCompleted(FAIRequestID RequestID, const FPathFollowingResult& Result)
{
    Super::OnMoveCompleted(RequestID, Result);
    if (RequestID != OwnedMoveRequest) return;
    const bool bActorRequest = bNavTracksActor && NavTrackedActor == Target;
    OwnedMoveRequest = FAIRequestID::InvalidRequest;
    NavTrackedActor.Reset();
    bNavTracksActor = false;
    if (Result.Code == EPathFollowingResult::Success)
    {
        ++NavArrivalCount;
        LastNavStopReason = TEXT("NavigationGoalReached");
        if (bActorRequest && Enemy.IsValid() && bVisible)
        {
            LastArrivalDistance = FVector::Dist2D(Enemy->GetActorLocation(), LastSeenLocation);
            if (LastArrivalDistance > ActorNavigationTacticalRange + Enemy->Config->EngagementAcceptanceRadius)
            {
                ++NavEarlyArrivalCount;
                bActorEarlyArrivalPending = true;
                EarlyArrivalTargetLocation = LastSeenLocation;
                NextPathTime = GetWorld()->GetTimeSeconds() + .1;
                LastNavStopReason = TEXT("ActorGoalCompletedOutsideCombatRange");
            }
        }
    }
    else if (Result.Code == EPathFollowingResult::Aborted) LastNavStopReason = TEXT("NavigationExternallyAborted");
    if (Result.Code == EPathFollowingResult::Blocked || Result.Code == EPathFollowingResult::Invalid || Result.Code == EPathFollowingResult::OffPath)
    {
        ++NavigationFailures;
        bPathFailed = true;
        LastNavStopReason = Result.Code == EPathFollowingResult::Blocked ? TEXT("NavigationBlocked")
            : Result.Code == EPathFollowingResult::OffPath ? TEXT("NavigationOffPath") : TEXT("NavigationInvalid");
        NextPathTime = GetWorld()->GetTimeSeconds() + .6;
    }
}
void ASamuraiEnemyAIController::StopEnemyLogic()
{
    if (!GetWorld()) return;
    if (Enemy.IsValid() && Enemy->Attacks) Enemy->Attacks->CancelAttack(ESamuraiEnemyAttackEndReason::OwnerUnavailable);
    TransitionCombat(ESamuraiBossCombatState::None, TEXT("LogicStopped"));
    TransitionEncounter(Enemy.IsValid() && Enemy->IsDead() ? ESamuraiBossEncounterState::Dead : ESamuraiBossEncounterState::Disabled,
        TEXT("LogicStopped"));
    StopOwnedNavigation(TEXT("LogicStopped"));
    ClearFocus(EAIFocusPriority::Gameplay);
    Target.Reset();
    SetPlannedMove(nullptr, TEXT("LogicStopped"));
    FollowUpSource.Reset();
    bPreferOrbitPending = bTapReengagePending = bHasDeferredEncounterExit = false;
    FollowUpExpiresAt = 0.;
    ResetPlayerObservations();
    GetWorldTimerManager().ClearTimer(ThinkTimer);
}
void ASamuraiEnemyAIController::OnUnPossess()
{
    StopEnemyLogic();
    Senses->OnTargetPerceptionUpdated.RemoveDynamic(this, &ASamuraiEnemyAIController::PerceptionUpdated);
    Enemy.Reset();
    MoveReadyAt.Reset();
    EligibleMoveSkips.Reset();
    LastMove.Reset();
    Super::OnUnPossess();
}
void ASamuraiEnemyAIController::EndPlay(const EEndPlayReason::Type Reason)
{
    StopEnemyLogic();
    Super::EndPlay(Reason);
}
