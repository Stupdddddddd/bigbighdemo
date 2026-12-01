#include "SamuraiEnemyValidationDriver.h"
#include "SamuraiEnemyCharacter.h"
#include "SamuraiEnemyAttackComponent.h"
#include "SamuraiEnemyAttackNotifyState.h"
#include "SamuraiEnemyMove.h"
#include "SamuraiEnemyConfig.h"
#include "SamuraiEnemyAnimInstance.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/SamuraiCameraComponent.h"
#include "Samurai/Combat/SamuraiCombatComponent.h"
#include "Samurai/Combat/SamuraiCombatAttributeSet.h"
#include "Samurai/Combat/SamuraiCombatTags.h"
#include "Samurai/Combat/SamuraiCombatConfig.h"
#include "Samurai/Combat/SamuraiActionPhaseNotify.h"
#include "Samurai/Combat/SamuraiAirborneReactionComponent.h"
#include "Samurai/Combat/SamuraiDamageEffect.h"
#include "Samurai/Combat/SamuraiIncomingHitFeedbackComponent.h"
#include "Samurai/Combat/SamuraiAttackHitPauseComponent.h"
#include "Samurai/Combat/SamuraiGameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace SamuraiEnemyValidation
{
    enum EStep { Warmup, Probe, DoubleClaw, HeavyClaw, FastProbe, Block, PrecisionCounter, ShiftedWindow,
        Cancel, WallBlocked, PlayerStrike, AirborneCleanup, DeathCleanup,
        TapSuccess, TapEarlyHeld, TapRelease, TapRepress, TapShiftedWindow, TapWall, LightCombo,
        LightAttackContinuity, TapEdge, PrecisionEdge, GuardRapidCycle, GuardReleasedContact,
        BlockWall, BlockRecoilPreempt, PlayerWhiff, PlayerImmune, PlayerPauseCancel,
        AdditionalMoveDamage, AdditionalMoveBlock, AdditionalMoveTap, AdditionalMovePrecision, AdditionalMoveWall,
        AdditionalMoveBlockWall, AdditionalMoveWhiff, AdditionalMoveImmune, AdditionalMoveKnockdownCleanup,
        RootMotionTravel, RootMotionCancel, RootMotionWall,
        ExecutionPhases, ExecutionBlendBoundary, ExecutionCancel, Complete };
    static const TCHAR* Names[] = {TEXT("warmup"), TEXT("probe"), TEXT("double_claw"), TEXT("heavy_claw"),
        TEXT("fast_probe"), TEXT("block"), TEXT("precision_counter"), TEXT("shifted_window"), TEXT("cancel"),
        TEXT("wall_blocked"), TEXT("player_strike"), TEXT("airborne_cleanup"), TEXT("death_cleanup"),
        TEXT("tap_success"), TEXT("tap_early_held"), TEXT("tap_release"), TEXT("tap_repress"),
        TEXT("tap_shifted_window"), TEXT("tap_wall"), TEXT("light_combo"), TEXT("light_attack_continuity"),
        TEXT("tap_only_edge"), TEXT("precision_rejects_tap_edge"), TEXT("guard_rapid_cycle"),
        TEXT("guard_released_contact"), TEXT("block_wall"), TEXT("block_recoil_preempt"),
        TEXT("player_whiff"), TEXT("player_immune_target"), TEXT("player_pause_cancel"),
        TEXT("additional_move_damage"), TEXT("additional_move_block"), TEXT("additional_move_tap"),
        TEXT("additional_move_precision"), TEXT("additional_move_wall"), TEXT("additional_move_block_wall"),
        TEXT("additional_move_whiff"), TEXT("additional_move_immune"), TEXT("additional_move_knockdown_cleanup"),
        TEXT("root_motion_travel"), TEXT("root_motion_cancel"), TEXT("root_motion_wall"),
        TEXT("execution_phases"), TEXT("execution_blend_boundary"), TEXT("execution_cancel"), TEXT("complete")};
    // Set once from the source-pose audit: palm/claw contact traverses X~155-192,
    // with 18cm palm and 10cm claw spheres. Contact scenarios retain this stance;
    // root-motion-only scenarios place the target far away before the attack.
    constexpr float MeleeDistance = 160.f;
}

ASamuraiEnemyValidationDriver::ASamuraiEnemyValidationDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    Floor = CreateDefaultSubobject<UBoxComponent>(TEXT("EnemyValidationFloor"));
    SetRootComponent(Floor);
    Floor->InitBoxExtent(FVector(2200.f, 2200.f, 50.f));
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetGenerateOverlapEvents(false);
    Wall = CreateDefaultSubobject<UBoxComponent>(TEXT("EnemyValidationWall"));
    Wall->SetupAttachment(Floor);
    Wall->InitBoxExtent(FVector(6.f, 250.f, 350.f));
    Wall->SetCollisionProfileName(TEXT("BlockAll"));
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Wall->SetGenerateOverlapEvents(false);
}

bool ASamuraiEnemyValidationDriver::Connect()
{
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Character = PC ? Cast<ASamuraiCharacter>(PC->GetPawn()) : nullptr;
    if (!Character || !Character->Combat || !Character->Combat->Config || !Character->AbilitySystem
        || !Character->GetMesh()->GetAnimInstance()) return false;
    Player = Character;
    if (Character->AttackHitPause) AddTickPrerequisiteComponent(Character->AttackHitPause);
    if (Character->IncomingHitFeedback) AddTickPrerequisiteComponent(Character->IncomingHitFeedback);
    bPaceHitPause = FParse::Param(FCommandLine::Get(), TEXT("SamuraiEnemyPaceHitPause"));
    GroundOrigin = GetActorLocation() + FVector(0.f, 0.f, 50.f);
    for (const TCHAR* Name : {TEXT("Probe"), TEXT("DoubleClaw"), TEXT("HeavyClaw")})
    {
        const FString Path = FString::Printf(TEXT("/Game/SamuraiEnemy/Boris/DA_Boris_%s.DA_Boris_%s"), Name, Name);
        USamuraiEnemyMove* Move = LoadObject<USamuraiEnemyMove>(nullptr, *Path);
        if (!Move || !Move->Montage) { Check(false, TEXT("Authored Boris move exists: ") + Path); Finish(); return false; }
        Moves.Add(Move);
    }
    ShiftedParryMove = DuplicateObject<USamuraiEnemyMove>(Moves[0], this);
    ShiftedParryMove->Montage = DuplicateObject<UAnimMontage>(Moves[0]->Montage, ShiftedParryMove);
    for (FAnimNotifyEvent& Event : ShiftedParryMove->Montage->Notifies)
    {
        if (Cast<USamuraiEnemyPrecisionParryWindow>(Event.NotifyStateClass.Get()))
        {
            Event.SetTime(.15f);
            Event.SetDuration(.10f);
        }
    }
    FastMove = DuplicateObject<USamuraiEnemyMove>(Moves[0], this);
    FastMove->PlayRate = 1.5f;
    EdgeParryMove = DuplicateObject<USamuraiEnemyMove>(Moves[0], this);
    EdgeParryMove->Montage = DuplicateObject<UAnimMontage>(Moves[0]->Montage, EdgeParryMove);
    // Isolated continuity fixture: one genuine montage lasts across three real
    // sword inputs, so an ordinary-hit interruption cannot hide between moves.
    ContinuityMove = DuplicateObject<USamuraiEnemyMove>(Moves[1], this);
    ContinuityMove->PlayRate = .30f;
    // Deliberately start a visible blend before the authored end. The normal
    // root-motion assets use trigger zero and cannot expose premature release.
    EarlyBlendMove = DuplicateObject<USamuraiEnemyMove>(Moves[0], this);
    EarlyBlendMove->Montage = DuplicateObject<UAnimMontage>(Moves[0]->Montage, EarlyBlendMove);
    EarlyBlendMove->PlayRate = 1.f;
    EarlyBlendMove->Montage->BlendOutTriggerTime = .25f;
    EarlyBlendMove->Montage->BlendOut.SetBlendTime(.25f);
    EarlyBlendMove->PostAttackRecoverySeconds = .35f;
    bConnected = true;
    EnterStep(SamuraiEnemyValidation::Warmup);
    return true;
}

bool ASamuraiEnemyValidationDriver::ResetFixture()
{
    using namespace SamuraiEnemyValidation;
    if (!Player.IsValid()) return false;
    if (Player->AttackHitPause) Player->AttackHitPause->ClearHitPause();
    if (Player->IncomingHitFeedback) Player->IncomingHitFeedback->ClearFeedback();
    Player->SetMovementInput(FVector2D::ZeroVector);
    Player->ConsumeMovementInputVector();
    Player->SetSprintHeld(false);
    Player->Combat->ReleaseAction(ESamuraiActionId::Block);
    Player->Combat->CancelCurrentAction();
    Player->AbilitySystem->CancelAllAbilities();
    Player->CustomTimeDilation = 1.f;
    Player->AbilitySystem->SetLooseGameplayTagCount(SamuraiTags::Dead, 0);
    Player->AbilitySystem->SetLooseGameplayTagCount(SamuraiTags::Invulnerable, 0);
    Player->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetHealthAttribute(), 100.f);
    Player->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetEnergyAttribute(), 0.f);
    Player->GetMesh()->GetAnimInstance()->Montage_StopGroupByName(0.f, TEXT("GuardReactionGroup"));
    Player->StopJumping();
    Player->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));
    Player->SetActorLocationAndRotation(GroundOrigin + FVector(MeleeDistance, 0.f,
        Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), FRotator(0.f, 180.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
    Player->GetCharacterMovement()->StopMovementImmediately();
    Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Player->GetCharacterMovement()->bForceNextFloorCheck = true;
    if (APlayerController* PC = Cast<APlayerController>(Player->GetController())) PC->SetControlRotation(FRotator(0.f, 180.f, 0.f));
    Player->SamuraiCamera->SetFocusTarget(nullptr);
    Player->SamuraiCamera->EndCombatPresentation(true);
    Player->SamuraiCamera->ResetCamera();
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    if (Enemy.IsValid())
    {
        if (Enemy->GetCharacterMovement()->ProcessRootMotionPreConvertToWorld.IsBoundToObject(this))
            Enemy->GetCharacterMovement()->ProcessRootMotionPreConvertToWorld.Unbind();
        if (UAnimInstance* Anim = Enemy->GetMesh()->GetAnimInstance())
        {
            Anim->OnMontageBlendingOut.RemoveDynamic(this, &ASamuraiEnemyValidationDriver::ObserveExecutionBlendOut);
            Anim->OnMontageEnded.RemoveDynamic(this, &ASamuraiEnemyValidationDriver::ObserveExecutionEnded);
        }
        Enemy->Destroy();
    }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Enemy = GetWorld()->SpawnActor<ASamuraiEnemyCharacter>(GroundOrigin + FVector(0.f, 0.f, 110.f), FRotator::ZeroRotator, Params);
    if (!Enemy.IsValid()) return false;
    Enemy->SetAIEnabled(false);
    Enemy->GetCharacterMovement()->StopMovementImmediately();
    BaselinePrecision = Player->Combat->PrecisionDefenseCount;
    BaselineCounter = Player->Combat->CounterSkillCount;
    BaselineTapParry = Player->Combat->TapParryCount;
    BaselineBlockHits = Player->Combat->BlockHitCount;
    BaselinePlayerHits = Player->Combat->DamageApplicationCount;
    if (const USamuraiIncomingHitFeedbackComponent* Feedback = Player->IncomingHitFeedback)
    {
        BaselineDamageFeedback = Feedback->DamageFeedbackCount;
        BaselineBlockFeedback = Feedback->BlockFeedbackCount;
        BaselineTapFeedback = Feedback->TapFeedbackCount;
        BaselineHitStops = Feedback->HitStopCount;
        BaselineEnemyPauseRestores = Feedback->HitStopRestoreCount;
        BaselineStrongReactions = Feedback->StrongHitReactionCount;
        BaselineKnockdowns = Feedback->KnockdownCount;
        BaselineKnockdownLandings = Feedback->KnockdownLandingCount;
        BaselineKnockdownGetUps = Feedback->KnockdownGetUpCount;
        BaselineKnockdownFinished = Feedback->KnockdownFinishedCount;
    }
    BaselinePlayerHitPauses = Player->AttackHitPause ? Player->AttackHitPause->HitPauseCount : 0;
    BaselinePlayerPauseRestores = Player->AttackHitPause ? Player->AttackHitPause->HitPauseRestoreCount : 0;
    BaselineBlockRecoil = Player->Combat->BlockRecoilCount;
    ComboActionsStarted = 0;
    MaximumLightHitEnvelope = 0.f;
    MaximumLightBoneDegrees = 0.f;
    MaximumLightRootDegrees = MaximumLightRootTranslation = MaximumBlockRetreat = 0.f;
    bEnemyPauseObserved = bEnemyPauseRestored = bPlayerPauseObserved = bPlayerPauseRestored = false;
    bPauseRatesValid = true;
    bBlockRecoilObserved = bReleasedVisualAtContact = bTapMontageObserved = false;
    bBlockStayedWalking = bBlockStayedOutsideWall = true;
    PlayerPauseInstanceId = EnemyPauseInstanceId = ProtectedGuardSerial = INDEX_NONE;
    EnemyObservedMontage.Reset();
    ObservedMove.Reset();
    PlayerObservedMontage.Reset();
    PlayerFixtureOrigin = Player->GetActorLocation();
    PlayerContactOrigin = PlayerFixtureOrigin;
    AdditionalFixtureDistance = MeleeDistance;
    MoveStartLocation = FVector::ZeroVector;
    MoveStartRotation = FQuat::Identity;
    MoveStartingDistance = 0.f;
    MovePreviousRootScale = MoveExpectedRootScale = 1.f;
    MoveContactForwardTravel = MoveExpectedContactForward = -1.f;
    bCommittedRootScaleStable = bRootScaleRestoredAtContact = true;
    MaximumKnockdownHeight = MaximumKnockdownTravel = MaximumKnockdownWallApproach = 0.f;
    KnockdownInitialHorizontalSpeed = -1.f;
    bKnockdownAirObserved = bKnockdownLandObserved = bKnockdownGetUpObserved = false;
    bKnockdownAirPoseObserved = bKnockdownLandPoseObserved = bKnockdownGetUpPoseObserved = false;
    bKnockdownInputStayedLocked = true;
    KnockdownInputStatesTested = 0;
    bAdditionalPlayerStayedGrounded = true;
    bAdditionalRootCancelled = bKnockdownCleanupObserved = false;
    PlayerPauseSeenAt = 0.;
    MaximumStrongRetreat = 0.f;
    bStrongReactionObserved = false;
    bStrongStayedWalking = true;
    bStrongStayedOutsideWall = true;
    PreviousContinuitySource = ContinuityLastHitSource = -1.f;
    ContinuityInstanceId = ContinuityAttackSerial = INDEX_NONE;
    ContinuityHitsObserved = 0;
    ContinuityVelocity = FVector::ZeroVector;
    bContinuityUnbroken = bContinuityMotionUnchanged = true;
    bLightPlayedFullBody = false;
    bLightPulseBounded = true;
    bAppliedLightBones = false;
    StartingEnemyHealth = Enemy->GetHealth();
    RecordedContacts = BoundaryBefore = BoundaryInside = BoundaryAfter = 0;
    bBoundaryCorrect = true;
    bPlayerParryActiveAtContact = false;
    bTapWindowOpenAtContact = bTapWindowSeen = bTapReactionObserved = false;
    bTapStayedWalking = bTapStayedOutsideWall = true;
    MaximumTapRetreat = 0.f;
    TapEnemyOrigin = Enemy->GetActorLocation();
    TapRetreatDirection = -FVector::ForwardVector;
    TapWallAvailableDistance = 20.f;
    ExecutionObservedMontage = nullptr;
    ExecutionSerial = INDEX_NONE;
    ExecutionEndBaseline = ExecutionCompletedBaseline = 0;
    ExecutionBlendEvents = ExecutionEndEvents = ExecutionInterruptedEnds = 0;
    ExecutionPhaseSamples = ExecutionBlendSamples = ExecutionRecoverySamples = 0;
    ExecutionEndClampSamples = ExecutionDiagnosticSamples = 0;
    ExecutionPhaseMask = 0;
    ExecutionBlendAt = ExecutionEndedAt = -1.;
    ExecutionPreviousSource = -1.f;
    ExecutionMaximumRecoverySource = -1.f;
    bExecutionPhasesCorrect = bExecutionLeasePreserved = bExecutionRecoveryPreserved = true;
    bExecutionNaturalEnd = false;
    ExecutionHitIntervals.Reset();
    return true;
}

void ASamuraiEnemyValidationDriver::EnterStep(int32 NewStep)
{
    using namespace SamuraiEnemyValidation;
    if (Step != Warmup && NewStep != Warmup && Player.IsValid()) ValidateIncomingFeedback();
    Step = NewStep;
    if (Step == AdditionalMoveDamage && !Moves.IsValidIndex(AdditionalMoveIndex)) Step = RootMotionTravel;
    if (Step == RootMotionTravel && !Moves.IsValidIndex(RootMoveIndex)) Step = RootMotionWall;
    if (Step == ExecutionPhases && !Moves.IsValidIndex(ExecutionMoveIndex)) Step = ExecutionBlendBoundary;
    if (Step == AdditionalMoveDamage) AdditionalContactSourceTime = -1.f;
    StepElapsed = ActionStartedAt = 0.f;
    Substep = 0;
    StepRealStart = GetWorld()->GetRealTimeSeconds();
    UE_LOG(LogTemp, Display, TEXT("Samurai ENEMY VALIDATE stage: %s"), Names[Step]);
    if (Step == Complete) { Finish(); return; }
    if (!ResetFixture()) { Check(false, TEXT("Independent Boris fixture spawns")); Finish(); return; }
    if (Step == DoubleClaw)
    {
        // Retain two real contacts after the newly increased 120 cm recoil.
        // This is a close-range deduplication fixture, not an attack-range edit.
        Player->SetActorLocation(GroundOrigin + FVector(140.f, 0.f,
            Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
        Player->GetCharacterMovement()->bForceNextFloorCheck = true;
        PlayerFixtureOrigin = PlayerContactOrigin = Player->GetActorLocation();
    }
    if (Step >= ExecutionPhases && Step <= ExecutionCancel)
    {
        Player->SetActorLocation(GroundOrigin + FVector(1400.f, 0.f,
            Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
        Player->GetCharacterMovement()->bForceNextFloorCheck = true;
        PlayerFixtureOrigin = PlayerContactOrigin = Player->GetActorLocation();
    }
    if (Step >= AdditionalMoveDamage && Step <= AdditionalMoveKnockdownCleanup)
    {
        ReadMoveContactExpectation(Moves[AdditionalMoveIndex], AdditionalExpectedHits, AdditionalExpectedDamage);
        const USamuraiEnemyMove* Move = Moves[AdditionalMoveIndex];
        // New lunge fixtures begin at their authored preferred distance. The
        // original three contact fixtures remain at the independent 160cm stance.
        if (Move->bKnocksPlayerDown || MeleeDistance < Move->MinRange || MeleeDistance > Move->MaxRange)
            AdditionalFixtureDistance = Move->PreferredRange > 0.f ? Move->PreferredRange : (Move->MinRange + Move->MaxRange) * .5f;
        if (Step == AdditionalMoveWhiff) AdditionalFixtureDistance = 1400.f;
        Player->SetActorLocation(GroundOrigin + FVector(AdditionalFixtureDistance, 0.f,
            Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
        Player->GetCharacterMovement()->bForceNextFloorCheck = true;
        PlayerFixtureOrigin = PlayerContactOrigin = Player->GetActorLocation();
        if (Step == AdditionalMoveImmune)
            Player->AbilitySystem->SetLooseGameplayTagCount(SamuraiTags::Invulnerable, 1);
    }
    if (Step == Block || Step == PrecisionCounter || Step == ShiftedWindow || Step == TapEarlyHeld || Step == TapRepress || Step == PrecisionEdge
        || Step == BlockWall || Step == BlockRecoilPreempt || Step == AdditionalMoveBlock || Step == AdditionalMovePrecision
        || Step == AdditionalMoveBlockWall)
        Check(Player->Combat->RequestAction(ESamuraiActionId::Block), TEXT("Real held guard input accepted"));
    if (Step == LightAttackContinuity)
        Player->AbilitySystem->SetLooseGameplayTagCount(SamuraiTags::Invulnerable, 1);
    if (Step == PlayerImmune)
        Enemy->ASC->SetLooseGameplayTagCount(SamuraiTags::Invulnerable, 1);
    if (Step == PlayerWhiff)
    {
        Player->SetActorRotation(FRotator::ZeroRotator); // Initial stance faces away; never move a target into a sweep.
        if (APlayerController* PC = Cast<APlayerController>(Player->GetController())) PC->SetControlRotation(FRotator::ZeroRotator);
    }
    if (Step == TapEdge || Step == PrecisionEdge)
    {
        // Only the enemy's authored permission interval changes. The stance,
        // fist motion and hit windows remain the already-measured Probe.
        for (FAnimNotifyEvent& Event : EdgeParryMove->Montage->Notifies)
            if (Cast<USamuraiEnemyPrecisionParryWindow>(Event.NotifyStateClass.Get()))
            {
                Event.SetTime(ProbeContactTime + .020f);
                Event.SetDuration(.160f);
            }
    }
    if (Step == WallBlocked)
    {
        Wall->SetWorldLocation(GroundOrigin + FVector(MeleeDistance * .5f, 0.f, 300.f));
        Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    }
    if (Step == TapWall)
    {
        // Same 160cm stance as every contact test. A 4cm initial back gap
        // accommodates Probe's authored 1.93cm anticipation retreat but leaves
        // less than 48cm behind the capsule after its real forward attack travel.
        const float Radius = Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius();
        Wall->SetWorldLocation(GroundOrigin + FVector(-Radius - Wall->GetScaledBoxExtent().X - 4.f, 0.f, 300.f));
        Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    }
    if (Step == BlockWall || Step == AdditionalMoveWall || Step == AdditionalMoveBlockWall)
    {
        const float Radius = Player->GetCapsuleComponent()->GetScaledCapsuleRadius();
        Wall->SetWorldLocation(GroundOrigin + FVector(AdditionalFixtureDistance + Radius + Wall->GetScaledBoxExtent().X + 8.f, 0.f, 300.f));
        Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    }
    if (Step >= RootMotionTravel && Step <= RootMotionWall)
    {
        // Only initial setup teleports: once the real attack starts, animation
        // and CharacterMovement alone own every centimetre of capsule travel.
        Player->SetActorLocation(GroundOrigin + FVector(1400.f, 0.f,
            Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.f), false, nullptr, ETeleportType::TeleportPhysics);
        Player->GetCharacterMovement()->StopMovementImmediately();
        Player->GetCharacterMovement()->bForceNextFloorCheck = true;
        RootActorOrigin = Enemy->GetActorLocation();
        RootActorRotation = Enemy->GetActorQuat();
        RootMeshRotation = Enemy->GetMesh()->GetRelativeRotation().Quaternion();
        RootPreviousExpected = RootLastExpected = RootCancelOrigin = RootCancelSettledOrigin = FVector::ZeroVector;
        RootLastSourceTime = RootMaximumError = RootMaximumStep = RootActualPeak = RootExpectedPeak = 0.f;
        RootMaximumHeight = RootMaximumHeightError = 0.f;
        RootHeadingIntegratedWorld = FVector::ZeroVector;
        RootHeadingSourceTime = RootMaximumRawError = RootMaximumHeadingDegrees = 0.f;
        RootHeadingSamples = 0;
        RootMaximumForward = RootCancelAt = RootCancelDrift = RootWallClearance = 0.f;
        RootMotionInstanceId = INDEX_NONE;
        RootCompletedBaseline = Enemy->Attacks->CompletedAttackCount;
        RootSamples = 0;
        bRootFinite = bRootStayedWalking = bRootStayedOutsideWall = true;
        if (Step == RootMotionWall)
        {
            // Choose the strongest forward trajectory from the actual tracks,
            // independently of the data asset's cached displacement metadata.
            float FurthestForward = 0.f;
            RootMoveIndex = 0;
            for (int32 Index = 0; Index < Moves.Num(); ++Index)
                for (int32 Sample = 0; Sample <= 120; ++Sample)
                {
                    const float Forward = ExtractExpectedRootTravel(Moves[Index], Moves[Index]->Montage->GetPlayLength() * Sample / 120.f).X;
                    if (Forward > FurthestForward) { FurthestForward = Forward; RootMoveIndex = Index; }
                }
            RootWallClearance = FMath::Clamp(FurthestForward * .25f, 1.f, 8.f);
            Check(FurthestForward > RootWallClearance + 3.f,
                TEXT("Root-motion wall fixture independently finds a forward path that would cross the wall"));
            const float Radius = Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius();
            Wall->SetWorldLocation(GroundOrigin + FVector(Radius + Wall->GetScaledBoxExtent().X + RootWallClearance, 0.f, 300.f));
            Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        }
    }
}

bool ASamuraiEnemyValidationDriver::StartMove(USamuraiEnemyMove* Move)
{
    if (Enemy.IsValid() && Player.IsValid())
    {
        MoveStartLocation = Enemy->GetActorLocation();
        MoveStartRotation = Enemy->GetActorQuat();
        MoveStartingDistance = FVector::Dist2D(MoveStartLocation, Player->GetActorLocation());
        MovePreviousRootScale = Enemy->GetAnimRootMotionTranslationScale();
        MoveExpectedRootScale = CalculateExpectedRootScale(Move, MoveStartingDistance, MovePreviousRootScale);
    }
    const bool bStarted = Enemy.IsValid() && Enemy->TryStartMove(Move, Player.Get());
    Check(bStarted, FString::Printf(TEXT("%s starts a real authored montage"), SamuraiEnemyValidation::Names[Step]));
    ActionStartedAt = StepElapsed;
    if (!bStarted) { Finish(); return false; }
    EnemyObservedMontage = Move->Montage;
    ObservedMove = Move;
    if (Move->bScaleRootMotionToTarget)
        Check(FMath::IsNearlyEqual(Enemy->GetAnimRootMotionTranslationScale(), MoveExpectedRootScale, .0001f)
            && FMath::IsNearlyEqual(Enemy->Attacks->CommittedRootMotionScale, MoveExpectedRootScale, .0001f),
            FString::Printf(TEXT("%s locks its bounded absolute root scale from initial distance and independently extracted first-hit travel: %.5f (expected %.5f, prior %.5f)"),
                *Move->GetName(), Enemy->GetAnimRootMotionTranslationScale(), MoveExpectedRootScale, MovePreviousRootScale));
    if (FAnimMontageInstance* Instance = Enemy->GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(Move->Montage))
    {
        EnemyOriginalRate = Instance->GetPlayRate();
        EnemyPauseInstanceId = Instance->GetInstanceID();
    }
    ValidateParryWindowQueries(Move);
    Substep = 1;
    return true;
}

float ASamuraiEnemyValidationDriver::CalculateExpectedRootScale(const USamuraiEnemyMove* Move, float Distance, float PreviousScale) const
{
    if (!Move || !Move->bScaleRootMotionToTarget || !Move->Montage || !Enemy.IsValid()) return PreviousScale;
    float FirstHit = Move->Montage->GetPlayLength();
    for (const FAnimNotifyEvent& Event : Move->Montage->Notifies)
        if (Cast<USamuraiEnemyHitWindow>(Event.NotifyStateClass.Get()))
            FirstHit = FMath::Min(FirstHit, Event.GetTriggerTime());
    // Read the final authored track directly; do not use the production
    // component's committed value or cached root-displacement metadata.
    const FVector Track = Move->Montage->ExtractRootMotionFromTrackRange(0.f, FirstHit, FAnimExtractContext()).GetTranslation();
    const float Forward = Enemy->GetMesh()->GetRelativeRotation().Quaternion().RotateVector(Track).X;
    if (!FMath::IsFinite(Forward) || Forward <= UE_SMALL_NUMBER) return -1.f;
    return FMath::Clamp((Distance - Move->RootMotionTargetStandOff) / Forward, Move->RootMotionScaleMin, Move->RootMotionScaleMax);
}

void ASamuraiEnemyValidationDriver::SampleCommittedRootScale()
{
    if (!Enemy.IsValid() || !ObservedMove.IsValid() || !ObservedMove->bScaleRootMotionToTarget) return;
    const float Expected = Enemy->Attacks->IsAttacking() ? MoveExpectedRootScale : MovePreviousRootScale;
    bCommittedRootScaleStable &= FMath::IsNearlyEqual(Enemy->GetAnimRootMotionTranslationScale(), Expected, .0001f)
        && FMath::IsNearlyEqual(Enemy->Attacks->CommittedRootMotionScale, MoveExpectedRootScale, .0001f);
}

void ASamuraiEnemyValidationDriver::RecordContact()
{
    if (!Enemy.IsValid() || Enemy->Attacks->ContactCount == RecordedContacts) return;
    RecordedContacts = Enemy->Attacks->ContactCount;
    if (RecordedContacts == 1)
    {
        PlayerContactOrigin = Player->GetActorLocation();
        MoveContactForwardTravel = MoveStartRotation.UnrotateVector(Enemy->GetActorLocation() - MoveStartLocation).X;
        if (ObservedMove.IsValid() && ObservedMove->Montage)
        {
            const FVector Travel = ObservedMove->Montage->ExtractRootMotionFromTrackRange(0.f,
                Enemy->Attacks->LastContactSourceTime, FAnimExtractContext()).GetTranslation();
            MoveExpectedContactForward = Enemy->GetMesh()->GetRelativeRotation().Quaternion().RotateVector(Travel).X * MoveExpectedRootScale;
        }
        if (Enemy->Attacks->TapParriedCount > 0 || Enemy->Attacks->ParriedCount > 0)
            bRootScaleRestoredAtContact &= FMath::IsNearlyEqual(Enemy->GetAnimRootMotionTranslationScale(), MovePreviousRootScale, .0001f);
    }
    if (Step == SamuraiEnemyValidation::AdditionalMovePrecision)
        bAdditionalPlayerStayedGrounded &= Player->GetCharacterMovement()->IsMovingOnGround();
    bPlayerParryActiveAtContact |= Player->Combat->GetCurrentAction() == ESamuraiActionId::Parry
        && Player->Combat->GetCurrentPhase() == ESamuraiActionPhase::Active;
    if (ObservedMove.IsValid() && ObservedMove->PlayerLightHitMontage && Enemy->Attacks->ConfirmedHitCount > 0)
    {
        // A damaging contact now immediately replaces the player action with
        // a light flinch; sample the contact-time snapshot rather than the tail.
        const USamuraiIncomingHitFeedbackComponent* Feedback = Player->IncomingHitFeedback;
        bPlayerParryActiveAtContact |= Feedback->LastLightHitInterruptedAction == ESamuraiActionId::Parry
            && Feedback->LastLightHitInterruptedPhase == ESamuraiActionPhase::Active;
        bReleasedVisualAtContact |= Feedback->bLightHitInterruptedProtectedGuard;
    }
    bTapWindowOpenAtContact |= Player->Combat->IsTapParryWindowOpen();
    if (Enemy->Attacks->TapParriedCount > 0 && Player->Combat->TapParryCount > BaselineTapParry)
    {
        // Attack contact runs after physical movement. This first observation is
        // the recoil's real starting location, before its next CMC update; the
        // attack's preceding authored travel is not part of the 48cm recoil.
        TapEnemyOrigin = Enemy->GetActorLocation();
        TapRetreatDirection = (TapEnemyOrigin - Player->GetActorLocation()).GetSafeNormal2D();
        if (Step == SamuraiEnemyValidation::TapWall && TapRetreatDirection.X < -.1f)
            TapWallAvailableDistance = (TapEnemyOrigin.X - Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius()
                - Wall->GetComponentLocation().X - Wall->GetScaledBoxExtent().X) / -TapRetreatDirection.X;
    }
    if (Step == SamuraiEnemyValidation::AdditionalMoveDamage && AdditionalContactSourceTime < 0.f)
        AdditionalContactSourceTime = Enemy->Attacks->LastContactSourceTime;
    if (Step == SamuraiEnemyValidation::GuardReleasedContact)
        bReleasedVisualAtContact |= Player->Combat->IsGuardActionProtected() && Player->Combat->IsGuarding()
            && !Player->Combat->IsGuardDefenseActive();
    const FVector RelativePlayer = Player->GetActorLocation() - GroundOrigin;
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"contact\":%d,\"source_time\":%.6f,\"group\":\"%s\",\"player_health\":%.4f,\"player_position\":[%.3f,%.3f,%.3f],\"precision\":%d,\"tap_parries\":%d}"),
        SamuraiEnemyValidation::Names[Step], RecordedContacts, Enemy->Attacks->LastContactSourceTime,
        *Enemy->Attacks->LastContactGroup.ToString(), Player->CombatAttributes->GetHealth(),
        RelativePlayer.X, RelativePlayer.Y, RelativePlayer.Z, Player->Combat->PrecisionDefenseCount - BaselinePrecision,
        Player->Combat->TapParryCount - BaselineTapParry));
}

void ASamuraiEnemyValidationDriver::Advance()
{
    using namespace SamuraiEnemyValidation;
    USamuraiEnemyAttackComponent* Attack = Enemy->Attacks;
    USamuraiCombatComponent* Combat = Player->Combat;
    const float Health = Player->CombatAttributes->GetHealth();
    RecordContact();
    SampleCommittedRootScale();
    SampleImpactPlayback();
    if (Step == Warmup)
    {
        if (StepElapsed < .7f) return;
        Check(Floor->IsPhysicsStateCreated() && Player->GetCharacterMovement()->IsMovingOnGround()
            && Enemy->GetCharacterMovement()->IsMovingOnGround(), TEXT("Isolated physical floor supports both capsules"));
        Check(Enemy->GetMesh()->GetAnimInstance() && Enemy->Config && Enemy->Config->Moves.Num() >= 3,
            TEXT("Boris uses configured animation instance and preserves at least the three baseline editable moves"));
        if (Enemy->Config)
            for (USamuraiEnemyMove* Move : Enemy->Config->Moves)
                if (Move && !Move->bMovingUpperBodyAttack && !Moves.Contains(Move)) Moves.Add(Move);
        Check(Enemy->Config && Moves.Num() == Enemy->Config->Moves.FilterByPredicate([](const USamuraiEnemyMove* M) { return M && !M->bMovingUpperBodyAttack; }).Num(),
            FString::Printf(TEXT("Every stationary/root move is included; moving UpperBody attacks use the navigation PIE suite: %d"), Moves.Num()));
        Check(Moves.ContainsByPredicate([](const USamuraiEnemyMove* Move)
            { return Move && Move->bScaleRootMotionToTarget && Move->bUsesAuthoredRootMotion
                && Move->bKnocksPlayerDown && Move->BlockRecoilDistance > 0.f; }),
            TEXT("The configured move set includes the range-fitted pounce with real knockdown and per-move ordinary-block recoil"));
        Check(Player->AttackHitPause != nullptr, TEXT("Player owns the independent ordinary-attack hit-pause component"));
        Check(Player->IncomingHitFeedback && Player->IncomingHitFeedback->bAssetsReady,
            TEXT("Incoming feedback loads its actual original sound and effect materials"));
        const USamuraiActionConfig* Parry = Combat->GetActionConfig(ESamuraiActionId::Parry);
        UAnimMontage* ParryMontage = Parry ? Parry->Montage.LoadSynchronous() : nullptr;
        float ActiveAt = -1.f, RecoveryAt = -1.f;
        if (ParryMontage)
            for (const FAnimNotifyEvent& Event : ParryMontage->Notifies)
                if (const USamuraiActionPhaseNotify* Phase = Cast<USamuraiActionPhaseNotify>(Event.Notify))
                {
                    if (Phase->Phase == ESamuraiActionPhase::Active) ActiveAt = Event.GetTriggerTime();
                    if (Phase->Phase == ESamuraiActionPhase::Recovery) RecoveryAt = Event.GetTriggerTime();
                }
        const float ParryRate = Parry && ParryMontage ? Parry->AnimationPlayRate * ParryMontage->RateScale : 0.f;
        const float AuthoredPrecisionSeconds = ParryRate > 0.f ? (RecoveryAt - ActiveAt) / ParryRate : -1.f;
        Check(ActiveAt >= 0.f && RecoveryAt > ActiveAt && AuthoredPrecisionSeconds > 0.f
            && FMath::IsNearlyEqual(Combat->GetPrecisionParryWindowSeconds(), AuthoredPrecisionSeconds, .0001f),
            TEXT("Player left precision duration independently matches authored Active-to-Recovery frames divided by playback rate"));
        Check(FMath::IsNearlyEqual(Combat->GetTapParryWindowSeconds(), AuthoredPrecisionSeconds * 2.f, .0001f),
            TEXT("Player right tap duration is exactly twice the actual left precision duration"));
        for (USamuraiEnemyMove* Move : Moves)
        {
            int32 HitWindows = 0, ParryWindows = 0;
            bool bSocketsValid = true;
            for (const FAnimNotifyEvent& Event : Move->Montage->Notifies)
            {
                if (const USamuraiEnemyHitWindow* Hit = Cast<USamuraiEnemyHitWindow>(Event.NotifyStateClass.Get()))
                { ++HitWindows; bSocketsValid &= Enemy->GetMesh()->DoesSocketExist(Hit->SocketName); }
                if (Cast<USamuraiEnemyPrecisionParryWindow>(Event.NotifyStateClass.Get())) ++ParryWindows;
            }
            Check(HitWindows > 0 && ParryWindows > 0 && bSocketsValid,
                FString::Printf(TEXT("%s owns valid physical hit sockets and precision notify intervals"), *Move->GetName()));
        }
        EnterStep(Probe);
        return;
    }
    if (StepElapsed < .4f) return; // Animation and capsule settle before every independent scenario.
    if (Step >= TapSuccess && Step <= TapWall) { AdvanceTapScenario(); return; }
    if (Step == LightCombo || Step == LightAttackContinuity) { AdvanceLightComboScenario(); return; }
    if (Step == TapEdge || Step == PrecisionEdge) { AdvanceParryEdgeScenario(); return; }
    if (Step == GuardRapidCycle || Step == GuardReleasedContact) { AdvanceGuardProtectionScenario(); return; }
    if (Step == BlockWall || Step == BlockRecoilPreempt) { AdvanceBlockRecoilScenario(); return; }
    if (Step == PlayerWhiff || Step == PlayerImmune || Step == PlayerPauseCancel) { AdvancePlayerPauseScenario(); return; }
    if (Step >= AdditionalMoveDamage && Step <= AdditionalMoveKnockdownCleanup) { AdvanceAdditionalMoveScenario(); return; }
    if (Step >= RootMotionTravel && Step <= RootMotionWall) { AdvanceRootMotionScenario(); return; }
    if (Step >= ExecutionPhases && Step <= ExecutionCancel) { AdvanceExecutionScenario(); return; }
    if (Step == PlayerStrike)
    {
        if (Substep == 0)
        {
            Check(Combat->RequestLightAttack(), TEXT("Actual player Light1 input accepted against Boris"));
            ActionStartedAt = StepElapsed;
            Substep = 1;
        }
        if (StepElapsed - ActionStartedAt > 2.5f)
        {
            Check(Enemy->GetHealth() < StartingEnemyHealth, TEXT("Real katana sweep applies player attack damage to Boris GAS health"));
            Check(!Enemy->IsDead() && !Enemy->Attacks->IsAttacking(), TEXT("Ordinary hit leaves a living, non-attacking enemy"));
            EnterStep(AirborneCleanup);
        }
        return;
    }
    if (Substep == 0)
    {
        USamuraiEnemyMove* Move = Step == DoubleClaw ? Moves[1].Get() : Step == HeavyClaw ? Moves[2].Get()
            : Step == FastProbe ? FastMove.Get() : Step == ShiftedWindow ? ShiftedParryMove.Get() : Moves[0].Get();
        if (!StartMove(Move)) return;
    }
    const float SinceStart = StepElapsed - ActionStartedAt;
    const float Position = Attack->GetSourceTime();
    if (Step >= Probe && Step <= FastProbe)
    {
        const USamuraiEnemyMove* Definition = Step == DoubleClaw ? Moves[1].Get() : Step == HeavyClaw ? Moves[2].Get() : Moves[0].Get();
        const int32 ExpectedHits = Step == DoubleClaw ? 2 : 1;
        if (SinceStart > 4.f && !Attack->IsAttacking())
        {
            Check(Attack->ConfirmedHitCount == ExpectedHits && Attack->ContactCount == ExpectedHits,
                FString::Printf(TEXT("%s physical palm/claw windows hit exactly %d times with shared-group deduplication"), Names[Step], ExpectedHits));
            Check(FMath::IsNearlyEqual(100.f - Health, Definition->Damage * ExpectedHits, .05f),
                FString::Printf(TEXT("%s actual health delta matches move damage: %.3f"), Names[Step], 100.f - Health));
            Check(!Attack->IsAttacking() && !Attack->IsPrecisionParryWindowOpen(), TEXT("Finished montage releases attack and precision window"));
            if (Step == Probe && Attack->LastContactSourceTime > 0.f) ProbeContactTime = Attack->LastContactSourceTime;
            EnterStep(Step + 1);
        }
        return;
    }
    if (Step == Block)
    {
        if (SinceStart > 3.f)
        {
            Check(Attack->ContactCount == 1 && Attack->ConfirmedHitCount == 0 && FMath::IsNearlyEqual(Health, 100.f),
                TEXT("Held guard consumes a real Boris contact without health damage"));
            Check(Combat->PrecisionDefenseCount == BaselinePrecision && Attack->ParriedCount == 0,
                TEXT("Ordinary guard does not grant precision defense or enemy stagger"));
            EnterStep(PrecisionCounter);
        }
        return;
    }
    if (Step == PrecisionCounter || Step == ShiftedWindow)
    {
        if (Step == ShiftedWindow && Position >= 0.f)
        {
            bool bExpected = false;
            for (const FAnimNotifyEvent& Event : ShiftedParryMove->Montage->Notifies)
                if (Cast<USamuraiEnemyPrecisionParryWindow>(Event.NotifyStateClass.Get()))
                    bExpected |= Position >= Event.GetTriggerTime() && Position < Event.GetEndTriggerTime();
            bBoundaryCorrect &= Attack->IsPrecisionParryWindowOpen() == bExpected;
            if (Position < .15f) ++BoundaryBefore;
            else if (Position < .25f) ++BoundaryInside;
            else ++BoundaryAfter;
        }
        const float ProbeRate = Moves[0]->PlayRate * Moves[0]->Montage->RateScale;
        if (Substep == 1 && Position >= FMath::Max(.05f, ProbeContactTime - (.10f + Combat->GetPrecisionParryWindowSeconds() * .5f) * ProbeRate))
        {
            Check(Combat->RequestLightAttack() && Combat->GetCurrentAction() == ESamuraiActionId::Parry,
                TEXT("Held guard plus real light-attack input starts player Parry before physical contact"));
            Substep = 2;
        }
        if (Step == ShiftedWindow && SinceStart > 3.f)
        {
            Check(bBoundaryCorrect && BoundaryBefore > 0 && BoundaryInside > 0 && BoundaryAfter > 0,
                TEXT("Copied montage precision interval opens and closes at its own authored boundaries"));
            Check(bPlayerParryActiveAtContact && Attack->ContactCount == 1,
                TEXT("Shifted-window comparison still has a real contact during player's Parry Active"));
            Check(Combat->PrecisionDefenseCount == BaselinePrecision && Attack->ParriedCount == 0
                && FMath::IsNearlyEqual(100.f - Health, Moves[0]->Damage, .05f),
                TEXT("Moving only the enemy precision notify rejects precision defense and retains actual damage"));
            EnterStep(Cancel);
        }
        if (Step == PrecisionCounter && Substep == 2 && Attack->ParriedCount > 0)
        {
            Check(Combat->PrecisionDefenseCount == BaselinePrecision + 1 && Attack->ParriedCount == 1
                && FMath::IsNearlyEqual(Health, 100.f), TEXT("Both authored windows plus real fist contact grant exactly one precision defense"));
            Check(!Attack->IsAttacking() && !Attack->IsPrecisionParryWindowOpen(),
                TEXT("Successful precision defense immediately invalidates enemy attack and all windows"));
            Substep = 3;
        }
        if (Step == PrecisionCounter && Substep == 3 && Combat->CounterSkillCount > BaselineCounter
            && Combat->GetCurrentAction() != ESamuraiActionId::Counter && !Combat->IsPrecisionDefenseHolding()
            && !Enemy->AirborneReaction->IsAirborne())
        {
            Check(Combat->CounterSkillCount == BaselineCounter + 1, TEXT("Real precision contact automatically grants one existing Counter action"));
            Check(Enemy->AirborneReaction->LaunchCount == 1 && Enemy->AirborneReaction->SlamCount == 1,
                TEXT("Existing Counter physically launches and slams the Boris capsule"));
            Check(FMath::IsNearlyEqual(StartingEnemyHealth - Enemy->GetHealth(), 66.f, .1f),
                FString::Printf(TEXT("Counter actual Boris health delta is 26 launch + 40 slam: %.3f"), StartingEnemyHealth - Enemy->GetHealth()));
            Check(Enemy->AirborneReaction->LandingCount > 0 && Enemy->AirborneReaction->GroundImpactCount == 1
                && Enemy->AirborneReaction->GroundReboundCount == 1 && Enemy->GetCharacterMovement()->IsMovingOnGround(),
                TEXT("Counter reaches one actual ground impact/rebound and restores Walking"));
            Check(Attack->ContactCount == 1 && Attack->ConfirmedHitCount == 0,
                TEXT("Parried enemy never resumes a stale damaging swing after Counter"));
            EnterStep(ShiftedWindow);
        }
        return;
    }
    if (Step == Cancel)
    {
        if (Substep == 1 && Position >= .30f)
        { Attack->CancelAttack(); Substep = 2; }
        if (SinceStart > 2.f)
        {
            Check(Substep == 2 && !Attack->IsAttacking() && !Attack->IsPrecisionParryWindowOpen()
                && Attack->ContactCount == 0 && FMath::IsNearlyEqual(Health, 100.f), TEXT("Cancelled anticipation cannot leave damage or precision windows active"));
            EnterStep(WallBlocked);
        }
        return;
    }
    if (Step == WallBlocked)
    {
        if (SinceStart > 3.f)
        {
            Check(Attack->ContactCount == 0 && FMath::IsNearlyEqual(Health, 100.f),
                TEXT("Solid wall between unchanged melee stances blocks physical fist damage"));
            EnterStep(PlayerStrike);
        }
        return;
    }
    if (Step == AirborneCleanup)
    {
        if (Substep == 1 && Position >= .25f)
        {
            Check(Enemy->AirborneReaction->LaunchFromCounter(Player.Get(), 90001, 180.f, .25f, .15f, 30.f),
                TEXT("Reaction lifecycle fixture accepts a real swept capsule launch API"));
            Substep = 2;
        }
        if (Substep == 2 && SinceStart > .65f)
        {
            Check(!Attack->IsAttacking() && !Attack->IsPrecisionParryWindowOpen() && Attack->ContactCount == 0,
                TEXT("Airborne ownership cancels an in-flight attack before its hit window"));
            Check(Enemy->AirborneReaction->SlamFromCounter(Player.Get(), 90001, .16f), TEXT("Launched Boris accepts matching reaction slam lease"));
            Substep = 3;
        }
        if (Substep == 3 && SinceStart > 2.f)
        {
            Check(!Enemy->AirborneReaction->IsAirborne() && Enemy->AirborneReaction->LandingCount > 0
                && Enemy->GetCharacterMovement()->IsMovingOnGround(), TEXT("Reaction-only slam restores grounded movement after actual swept landing"));
            Check(Attack->ContactCount == 0 && FMath::IsNearlyEqual(Health, 100.f), TEXT("Suspended attack never damages the player during or after airborne recovery"));
            EnterStep(DeathCleanup);
        }
        return;
    }
    if (Step == DeathCleanup)
    {
        if (Substep == 1 && Position >= .25f)
        {
            FGameplayEffectContextHandle Context = Player->AbilitySystem->MakeEffectContext();
            Context.AddInstigator(Player.Get(), Player.Get());
            FGameplayEffectSpecHandle Spec = Player->AbilitySystem->MakeOutgoingSpec(USamuraiDamageEffect::StaticClass(), 1.f, Context);
            if (Spec.IsValid())
            {
                Spec.Data->SetSetByCallerMagnitude(SamuraiTags::DamageAmount, -Enemy->GetMaxHealth() - 1.f);
                Player->AbilitySystem->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), Enemy->ASC);
            }
            Substep = 2;
        }
        if (SinceStart > 2.f)
        {
            Check(Enemy->IsDead() && Enemy->GetHealth() == 0.f && !Enemy->bAIEnabled
                && !Enemy->ActorHasTag(TEXT("SamuraiFocusTarget")), TEXT("Lethal GAS damage enters Dead, stops AI and removes lock-on eligibility"));
            Check(!Attack->IsAttacking() && !Attack->IsPrecisionParryWindowOpen() && Attack->ContactCount == 0
                && FMath::IsNearlyEqual(Health, 100.f), TEXT("Death invalidates the pending enemy strike without post-mortem damage"));
            Check(!Enemy->TryStartMove(Moves[0], Player.Get()), TEXT("Dead enemy cannot start another move"));
            EnterStep(TapSuccess);
        }
    }
}

void ASamuraiEnemyValidationDriver::AdvanceTapScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiCombatComponent* Combat = Player->Combat;
    USamuraiEnemyAttackComponent* Attack = Enemy->Attacks;
    if (Substep == 0)
    {
        TapEnemyOrigin = Enemy->GetActorLocation(); // Settled physical capsule, before the attack.
        if (!StartMove(Step == TapShiftedWindow ? ShiftedParryMove.Get() : Moves[0].Get())) return;
    }
    const float Position = Attack->GetSourceTime();
    const float SinceStart = StepElapsed - ActionStartedAt;
    const USamuraiActionConfig* Guard = Combat->GetActionConfig(ESamuraiActionId::Block);
    const float Windup = Guard ? Guard->WindupDuration : .06f;
    // Input is scheduled from the earlier unguarded physical contact, allowing
    // the actual Block windup to run. No defense callback or collision is forged.
    const float ProbeRate = Moves[0]->PlayRate * Moves[0]->Montage->RateScale;
    const float PressAt = FMath::Max(.1f, ProbeContactTime - (Windup + Combat->GetTapParryWindowSeconds() * .5f) * ProbeRate);
    bTapWindowSeen |= Combat->IsTapParryWindowOpen();

    if (Step == TapRepress && Substep == 1 && Position >= PressAt - .06f * ProbeRate)
    {
        Combat->ReleaseAction(ESamuraiActionId::Block);
        Check(!Combat->IsTapParryWindowOpen(), TEXT("Released held guard has no tap window"));
        Substep = 2;
    }
    if (((Step != TapEarlyHeld && Step != TapRepress && Substep == 1)
        || (Step == TapRepress && Substep == 2)) && Position >= PressAt)
    {
        const bool bRepressingRecovery = Combat->GetCurrentAction() == ESamuraiActionId::Block
            && Combat->GetCurrentPhase() == ESamuraiActionPhase::Recovery;
        const int32 PreviousSerial = Combat->ActionSerial;
        const bool bAccepted = Combat->RequestAction(ESamuraiActionId::Block);
        Check(bAccepted && Combat->GetCurrentAction() == ESamuraiActionId::Block,
            TEXT("Fresh Block action request starts before the real fist contact"));
        if (Step == TapRepress)
            Check(bRepressingRecovery && Combat->ActionSerial != PreviousSerial,
                TEXT("Release then repress starts a fresh Block serial directly from Block Recovery"));
        Substep = Step == TapRepress ? 3 : 2;
    }
    if (Step == TapEarlyHeld && Substep == 1 && Position >= PressAt)
    {
        Combat->RequestAction(ESamuraiActionId::Block); // Repeated press without a release must not refresh.
        Check(!Combat->IsTapParryWindowOpen(), TEXT("Holding and a duplicate Block press cannot refresh an expired tap window"));
        Substep = 2;
    }
    if (Step == TapRelease && Substep == 2 && Combat->IsTapParryWindowOpen())
    {
        bTapWindowSeen = true;
        Combat->ReleaseAction(ESamuraiActionId::Block);
        Check(!Combat->IsTapParryWindowOpen(), TEXT("Releasing a newly active tap window closes it immediately"));
        Substep = 3;
    }
    if (Combat->TapParryCount > BaselineTapParry)
    {
        UAnimMontage* Reaction = Enemy->Config ? (Enemy->Config->TapParryCollapseMontage ? Enemy->Config->TapParryCollapseMontage.Get()
            : (Enemy->Config->TapParryReaction ? Enemy->Config->TapParryReaction.Get() : Enemy->Config->HitReaction.Get())) : nullptr;
        if (Reaction)
            bTapMontageObserved |= Enemy->GetMesh()->GetAnimInstance()->Montage_IsPlaying(Reaction);
        if (!bTapReactionObserved)
        {
            Check(Combat->TapParryCount == BaselineTapParry + 1 && Attack->TapParriedCount == 1
                && Attack->ContactCount == 1 && Attack->ConfirmedHitCount == 0,
                TEXT("A single physical contact consumes one tap parry on both actors without damage"));
            Check(!Attack->IsAttacking() && !Attack->IsPrecisionParryWindowOpen() && !Combat->IsTapParryWindowOpen(),
                TEXT("Tap contact immediately cancels the enemy move and consumes the player's short window"));
            bTapReactionObserved = true;
        }
        const FVector Delta = Enemy->GetActorLocation() - TapEnemyOrigin;
        MaximumTapRetreat = FMath::Max(MaximumTapRetreat, static_cast<float>(FVector::DotProduct(Delta, TapRetreatDirection)));
        bTapStayedWalking &= Enemy->GetCharacterMovement()->IsMovingOnGround()
            && !Enemy->AirborneReaction->IsAirborne() && FMath::Abs(Delta.Z) < 5.f;
        if (Step == TapWall)
        {
            const float WallNearFace = Wall->GetComponentLocation().X + Wall->GetScaledBoxExtent().X;
            bTapStayedOutsideWall &= Enemy->GetActorLocation().X
                - Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius() >= WallNearFace - 1.f;
        }
    }
    if (SinceStart < 2.f) return;
    const float Health = Player->CombatAttributes->GetHealth();
    const bool bShouldTap = Step == TapSuccess || Step == TapRepress || Step == TapWall;
    if (bShouldTap)
    {
        Check(bTapReactionObserved && FMath::IsNearlyEqual(Health, 100.f), TEXT("Timed Block protects health through a real tap-parry outcome"));
        const float RequestedPush = Enemy->Config ? Enemy->Config->TapParryKnockbackDistance : 48.f;
        if (Step == TapWall)
            Check(bTapStayedOutsideWall && MaximumTapRetreat > 2.f && TapWallAvailableDistance < RequestedPush - 2.f
                && FMath::Abs(MaximumTapRetreat - TapWallAvailableDistance) <= 2.f,
                FString::Printf(TEXT("Swept tap push stops at its actual contact-time wall gap: retreat %.3f / gap %.3f cm"), MaximumTapRetreat, TapWallAvailableDistance));
        else
            Check(FMath::Abs(MaximumTapRetreat - RequestedPush) <= 2.f,
                FString::Printf(TEXT("Tap physically pushes the capsule backwards by its configured short distance: %.3f cm"), MaximumTapRetreat));
        Check(bTapStayedWalking && Enemy->GetCharacterMovement()->IsMovingOnGround(), TEXT("Tap push stays grounded and retains Walking without airborne ownership"));
        Check(bTapMontageObserved, TEXT("Real tap contact plays its configured retreat/reaction montage while the capsule is pushed"));
        Check(Attack->ContactCount == 1 && !Attack->IsAttacking(), TEXT("Tap-cancelled move cannot resume a stale attack after the push"));
    }
    else
    {
        Check(Combat->TapParryCount == BaselineTapParry && Attack->TapParriedCount == 0 && Attack->ContactCount == 1,
            TEXT("Expired, released or move-ineligible windows cannot grant a tap parry on real contact"));
        if (Step == TapRelease)
            Check(bTapWindowSeen && Substep == 3 && FMath::IsNearlyEqual(100.f - Health, Moves[0]->Damage, .05f),
                TEXT("Released tap window leaves the actual incoming hit unguarded"));
        else
            Check(Combat->BlockHitCount == BaselineBlockHits + 1 && FMath::IsNearlyEqual(Health, 100.f),
                TEXT("Ineligible tap contact remains exactly one ordinary held block"));
        if (Step == TapShiftedWindow)
            Check(bTapWindowSeen && bTapWindowOpenAtContact,
                TEXT("Moving only the enemy notify rejects tap parry despite a live fresh player tap window"));
        Check(!Enemy->GetCharacterMovement()->GetRootMotionSource(FName(TEXT("SamuraiTapParry"))).IsValid()
            && Attack->TapParriedCount == 0,
            TEXT("Ordinary block or released defense never owns a tap-recoil root-motion source; authored attack travel remains legal"));
    }
    Check(Combat->PrecisionDefenseCount == BaselinePrecision && Combat->CounterSkillCount == BaselineCounter
        && !Combat->IsPrecisionDefenseHolding() && !Combat->IsCounterSkill() && Attack->ParriedCount == 0
        && Enemy->AirborneReaction->LaunchCount == 0
        && FMath::IsNearlyEqual(Enemy->GetHealth(), StartingEnemyHealth, .05f),
        TEXT("Block tap route never grants the legacy precision hold, Counter, airborne launch or enemy damage"));
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"tap_parries\":%d,\"enemy_tap_parries\":%d,\"retreat_cm\":%.4f,\"walking\":%s,\"player_health\":%.3f}"),
        Names[Step], Combat->TapParryCount - BaselineTapParry, Attack->TapParriedCount, MaximumTapRetreat,
        bTapStayedWalking ? TEXT("true") : TEXT("false"), Health));
    EnterStep(Step + 1);
}

void ASamuraiEnemyValidationDriver::ValidateIncomingFeedback()
{
    using namespace SamuraiEnemyValidation;
    const USamuraiIncomingHitFeedbackComponent* Feedback = Player->IncomingHitFeedback;
    if (!Feedback) { Check(false, TEXT("Player owns incoming contact feedback component")); return; }
    if (ObservedMove.IsValid() && ObservedMove->bScaleRootMotionToTarget)
    {
        Check(bCommittedRootScaleStable && bRootScaleRestoredAtContact
            && FMath::IsNearlyEqual(Enemy->GetAnimRootMotionTranslationScale(), MovePreviousRootScale, .0001f),
            TEXT("The committed root scale remains fixed throughout execution and restores its exact prior value after natural end or defense cancellation"));
        Events.Add(FString::Printf(TEXT("{\"stage\":\"root_scale_lifecycle\",\"scenario\":\"%s\",\"move\":\"%s\",\"initial_distance\":%.4f,\"prior_scale\":%.6f,\"expected_scale\":%.6f,\"committed_scale\":%.6f,\"restored_scale\":%.6f,\"stable\":%s,\"restored_at_defense_contact\":%s,\"contact_forward_cm\":%.4f,\"expected_contact_forward_cm\":%.4f}"),
            Names[Step], *ObservedMove->GetName(), MoveStartingDistance, MovePreviousRootScale, MoveExpectedRootScale,
            Enemy->Attacks->CommittedRootMotionScale, Enemy->GetAnimRootMotionTranslationScale(),
            bCommittedRootScaleStable ? TEXT("true") : TEXT("false"), bRootScaleRestoredAtContact ? TEXT("true") : TEXT("false"),
            MoveContactForwardTravel, MoveExpectedContactForward));
    }
    const int32 Damage = Step == AdditionalMoveDamage || Step == AdditionalMoveWall || Step == AdditionalMoveKnockdownCleanup ? AdditionalExpectedHits : Step == DoubleClaw ? 2 : (Step == Probe || Step == HeavyClaw || Step == FastProbe
        || Step == ShiftedWindow || Step == TapRelease || Step == PrecisionEdge || Step == GuardReleasedContact ? 1 : 0);
    const int32 Blocked = Step == AdditionalMoveBlock || Step == AdditionalMoveBlockWall ? AdditionalExpectedHits : Step == Block || Step == TapEarlyHeld || Step == TapShiftedWindow
        || Step == BlockWall || Step == BlockRecoilPreempt ? 1 : 0;
    const int32 Tapped = Step == TapSuccess || Step == TapRepress || Step == TapWall || Step == TapEdge || Step == AdditionalMoveTap ? 1 : 0;
    if (Tapped > 0 || Step == PrecisionCounter || Step == AdditionalMovePrecision)
    {
        const ESamuraiEnemyAttackEndReason Expected = Tapped > 0
            ? ESamuraiEnemyAttackEndReason::TapParried : ESamuraiEnemyAttackEndReason::PrecisionParried;
        Check(Enemy->Attacks->LastEndReason == Expected && Enemy->Attacks->AttackEndCount == 1
            && Enemy->Attacks->CompletedAttackCount == 0
            && Enemy->Attacks->LastEndedAttackSerial == Enemy->Attacks->AttackSerial,
            TEXT("Real swept-contact defense preserves its distinct Tap/Precision end reason exactly once through reaction cleanup"));
    }
    Check(Feedback->DamageFeedbackCount - BaselineDamageFeedback == Damage
        && Feedback->BlockFeedbackCount - BaselineBlockFeedback == Blocked
        && Feedback->TapFeedbackCount - BaselineTapFeedback == Tapped,
        FString::Printf(TEXT("%s creates exactly the confirmed damage/block/tap feedback, without false contact effects"), Names[Step]));
    Check(Feedback->HitStopCount - BaselineHitStops == Damage,
        FString::Printf(TEXT("%s earns attacker hit stop only for actual health damage"), Names[Step]));
    Check(FMath::IsNearlyEqual(Player->CustomTimeDilation, 1.f)
        && FMath::IsNearlyEqual(Enemy->CustomTimeDilation, 1.f), TEXT("Incoming feedback never changes either actor's gameplay time scale"));
    if (Damage > 0)
    {
        const float DefaultDuration = ObservedMove.IsValid() && ObservedMove->Damage >= Feedback->HeavyDamageThreshold
            ? Feedback->HeavyHitStopSeconds : Feedback->LightHitStopSeconds;
        Check(FMath::IsNearlyEqual(Feedback->LastHitStopSeconds,
                ObservedMove.IsValid() && ObservedMove->ImpactHitPauseSeconds > 0.f
                    ? ObservedMove->ImpactHitPauseSeconds : DefaultDuration, .001f),
            TEXT("Confirmed incoming heavy/light hits select their configured short real-time hit stop"));
        Check(bEnemyPauseObserved && bEnemyPauseRestored && bPauseRatesValid
            && !Feedback->bHitStopActive && Feedback->HitStopRestoreCount - BaselineEnemyPauseRestores == Damage,
            TEXT("Real damaging enemy contacts actually reduce the same montage instance rate and restore its original rate"));
    }
    const int32 ExpectedStrongReactions = Damage > 0 && ObservedMove.IsValid()
        && !ObservedMove->bKnocksPlayerDown && ObservedMove->ImpactReactionMontage ? Damage : 0;
    Check(Feedback->StrongHitReactionCount - BaselineStrongReactions == ExpectedStrongReactions
        && !Feedback->IsStrongHitReacting(),
        TEXT("Only an actual damaging move configured for a strong reaction earns that reaction, and it clears afterward"));
    if (ExpectedStrongReactions > 0)
        Check(bStrongReactionObserved && bStrongStayedWalking
            && (ObservedMove->ImpactKnockbackDistance <= 0.f || MaximumStrongRetreat > 2.f),
            TEXT("Configured strong damage plays the real player reaction montage and visibly displaces the grounded capsule"));
    const int32 ExpectedKnockdowns = Damage > 0 && ObservedMove.IsValid() && ObservedMove->bKnocksPlayerDown ? Damage : 0;
    Check(Feedback->KnockdownCount - BaselineKnockdowns == ExpectedKnockdowns && !Feedback->IsIncomingKnockdownActive(),
        TEXT("Only genuine damaging knockdown moves earn the independent player airborne reaction, and ownership clears"));
    if (ExpectedKnockdowns > 0 && Step != AdditionalMoveKnockdownCleanup)
    {
        Check(Feedback->KnockdownLandingCount == BaselineKnockdownLandings + 1
            && Feedback->KnockdownGetUpCount == BaselineKnockdownGetUps + 1
            && Feedback->KnockdownFinishedCount == BaselineKnockdownFinished + 1,
            TEXT("One physical incoming launch produces one real landing, one get-up and one natural completion"));
        const float Gravity = FMath::Abs(Player->GetCharacterMovement()->GetGravityZ());
        const float BallisticHeight = Gravity > 1.f ? FMath::Square(ObservedMove->KnockdownVerticalSpeed) / (2.f * Gravity) : 0.f;
        Check(bKnockdownAirObserved && bKnockdownLandObserved && bKnockdownGetUpObserved
            && bKnockdownAirPoseObserved && bKnockdownLandPoseObserved && bKnockdownGetUpPoseObserved
            && bKnockdownInputStayedLocked
            && FMath::IsFinite(MaximumKnockdownHeight) && MaximumKnockdownHeight > 50.f
            && MaximumKnockdownHeight <= BallisticHeight + 20.f
            && Player->GetCharacterMovement()->IsMovingOnGround(),
            FString::Printf(TEXT("Incoming knockdown physically rises and lands through all three real montage poses, then restores Walking: peak %.3f cm"), MaximumKnockdownHeight));
    }
    else if (ExpectedKnockdowns == 0)
        Check(Feedback->KnockdownLandingCount == BaselineKnockdownLandings
            && Feedback->KnockdownGetUpCount == BaselineKnockdownGetUps
            && Feedback->KnockdownFinishedCount == BaselineKnockdownFinished,
            TEXT("Block, both parries, misses and invulnerable contacts cannot create incoming knockdown lifecycle events"));
    const int32 PlayerHits = Step == PlayerStrike || Step == PlayerPauseCancel ? 1
        : Step == LightCombo || Step == LightAttackContinuity ? 3 : 0;
    const USamuraiAttackHitPauseComponent* Pause = Player->AttackHitPause;
    Check(Pause && Pause->HitPauseCount - BaselinePlayerHitPauses == PlayerHits,
        FString::Printf(TEXT("%s starts ordinary player hit pause exactly once per damaging light hit, never from defense/Counter/whiff/immunity"), Names[Step]));
    if (PlayerHits > 0 && Step != PlayerPauseCancel)
        Check(Pause && bPlayerPauseObserved && bPlayerPauseRestored && bPauseRatesValid
            && !Pause->bHitPauseActive && Pause->HitPauseRestoreCount - BaselinePlayerPauseRestores == PlayerHits,
            TEXT("Real player light contacts slow the active montage instance and restore each original playback rate"));
    if (Step == Block)
    {
        const float Requested = Moves[0]->BlockRecoilDistance > 0.f ? Moves[0]->BlockRecoilDistance : Player->Combat->Config->BlockRecoilDistance;
        Check(bBlockRecoilObserved && Player->Combat->BlockRecoilCount == BaselineBlockRecoil + 1
            && FMath::Abs(MaximumBlockRetreat - Requested) <= 2.f && bBlockStayedWalking
            && !Player->Combat->IsBlockRecoilActive(),
            FString::Printf(TEXT("Ordinary real block visibly retreats the actual Walking capsule and clears recoil: %.3f cm"), MaximumBlockRetreat));
    }
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"enemy_hit_pauses\":%d,\"enemy_pause_restores\":%d,\"enemy_actual_slow_rate_seen\":%s,\"enemy_actual_rate_restored\":%s,\"player_hit_pauses\":%d,\"player_pause_restores\":%d,\"player_actual_slow_rate_seen\":%s,\"player_actual_rate_restored\":%s,\"pause_rates_valid\":%s}"),
        Names[Step], Feedback->HitStopCount - BaselineHitStops, Feedback->HitStopRestoreCount - BaselineEnemyPauseRestores,
        bEnemyPauseObserved ? TEXT("true") : TEXT("false"), bEnemyPauseRestored ? TEXT("true") : TEXT("false"),
        Pause ? Pause->HitPauseCount - BaselinePlayerHitPauses : 0, Pause ? Pause->HitPauseRestoreCount - BaselinePlayerPauseRestores : 0,
        bPlayerPauseObserved ? TEXT("true") : TEXT("false"), bPlayerPauseRestored ? TEXT("true") : TEXT("false"),
        bPauseRatesValid ? TEXT("true") : TEXT("false")));
}

void ASamuraiEnemyValidationDriver::SampleImpactPlayback()
{
    USamuraiCombatComponent* Combat = Player->Combat;
    UAnimInstance* PlayerAnim = Player->GetMesh()->GetAnimInstance();
    UAnimInstance* EnemyAnim = Enemy->GetMesh()->GetAnimInstance();
    if (const USamuraiIncomingHitFeedbackComponent* Feedback = Player->IncomingHitFeedback)
    {
        FAnimMontageInstance* Instance = EnemyObservedMontage.IsValid() && EnemyAnim
            ? EnemyAnim->GetActiveInstanceForMontage(EnemyObservedMontage.Get()) : nullptr;
        if (Feedback->bHitStopActive)
        {
            const float Multiplier = ObservedMove.IsValid() && ObservedMove->ImpactHitPauseSeconds > 0.f
                ? ObservedMove->ImpactHitPauseMultiplier : Feedback->HitStopPlayRateMultiplier;
            bEnemyPauseObserved = true;
            bPauseRatesValid &= Instance && Instance->GetInstanceID() == EnemyPauseInstanceId
                && FMath::IsNearlyEqual(Instance->GetPlayRate(), EnemyOriginalRate * Multiplier, .001f);
        }
        else if (bEnemyPauseObserved && Instance && Instance->GetInstanceID() == EnemyPauseInstanceId)
            bEnemyPauseRestored |= FMath::IsNearlyEqual(Instance->GetPlayRate(), EnemyOriginalRate, .001f);
        if (Feedback->IsStrongHitReacting() && ObservedMove.IsValid() && ObservedMove->ImpactReactionMontage)
        {
            bStrongReactionObserved |= PlayerAnim && PlayerAnim->Montage_IsPlaying(ObservedMove->ImpactReactionMontage);
            bStrongStayedWalking &= Player->GetCharacterMovement()->IsMovingOnGround();
            MaximumStrongRetreat = FMath::Max(MaximumStrongRetreat,
                static_cast<float>((Player->GetActorLocation() - PlayerFixtureOrigin).X));
            if (Step == SamuraiEnemyValidation::AdditionalMoveWall)
            {
                bStrongStayedOutsideWall &= Player->GetActorLocation().X + Player->GetCapsuleComponent()->GetScaledCapsuleRadius()
                    <= Wall->GetComponentLocation().X - Wall->GetScaledBoxExtent().X + 1.f;
            }
        }
        if (Feedback->IsIncomingKnockdownActive() && ObservedMove.IsValid())
        {
            bKnockdownInputStayedLocked &= !Combat->CanMove();
            const uint8 StateBit = static_cast<uint8>(1u << static_cast<uint8>(Feedback->KnockdownState));
            if ((KnockdownInputStatesTested & StateBit) == 0 && Feedback->KnockdownState == ESamuraiIncomingKnockdownState::Airborne)
            {
                // Do not submit inputs to this natural launch/landing fixture:
                // aerial actions can now cancel it. Actual recovery requests are
                // covered by the rendered player-impact suite.
                bKnockdownInputStayedLocked &= Feedback->GetReactionResponse(ESamuraiActionId::Dodge) == ESamuraiActionResponse::Buffer;
                KnockdownInputStatesTested |= StateBit;
            }
            const FVector Delta = Player->GetActorLocation() - PlayerContactOrigin;
            MaximumKnockdownHeight = FMath::Max(MaximumKnockdownHeight, static_cast<float>(Delta.Z));
            MaximumKnockdownTravel = FMath::Max(MaximumKnockdownTravel, static_cast<float>(Delta.Size2D()));
            if (KnockdownInitialHorizontalSpeed < 0.f && Player->GetCharacterMovement()->IsFalling())
                KnockdownInitialHorizontalSpeed = Player->GetVelocity().Size2D();
            bKnockdownAirObserved |= Feedback->KnockdownState == ESamuraiIncomingKnockdownState::Airborne
                && Player->GetCharacterMovement()->IsFalling() && Delta.Z > 1.f;
            bKnockdownLandObserved |= Feedback->KnockdownState == ESamuraiIncomingKnockdownState::Grounded;
            bKnockdownGetUpObserved |= Feedback->KnockdownState == ESamuraiIncomingKnockdownState::GettingUp;
            bKnockdownAirPoseObserved |= PlayerAnim && ObservedMove->KnockdownAirMontage
                && PlayerAnim->Montage_IsPlaying(ObservedMove->KnockdownAirMontage);
            bKnockdownLandPoseObserved |= PlayerAnim && ObservedMove->KnockdownLandMontage
                && PlayerAnim->Montage_IsPlaying(ObservedMove->KnockdownLandMontage);
            bKnockdownGetUpPoseObserved |= PlayerAnim && ObservedMove->KnockdownGetUpMontage
                && PlayerAnim->Montage_IsPlaying(ObservedMove->KnockdownGetUpMontage);
            if (Step == SamuraiEnemyValidation::AdditionalMoveWall)
            {
                MaximumKnockdownWallApproach = FMath::Max(MaximumKnockdownWallApproach, static_cast<float>(Delta.X));
                bStrongStayedOutsideWall &= Player->GetActorLocation().X + Player->GetCapsuleComponent()->GetScaledCapsuleRadius()
                    <= Wall->GetComponentLocation().X - Wall->GetScaledBoxExtent().X + 1.f;
            }
        }
    }
    if (const USamuraiAttackHitPauseComponent* Pause = Player->AttackHitPause)
    {
        if (Pause->bHitPauseActive)
        {
            const USamuraiGameplayAbility* Ability = Combat->GetActiveAbility();
            UAnimMontage* Montage = Ability ? Ability->GetActionMontage() : nullptr;
            FAnimMontageInstance* Instance = Montage && PlayerAnim ? PlayerAnim->GetActiveInstanceForMontage(Montage) : nullptr;
            if (!bPlayerPauseObserved) PlayerPauseSeenAt = GetWorld()->GetRealTimeSeconds();
            bPlayerPauseObserved = true;
            PlayerObservedMontage = Montage;
            PlayerPauseInstanceId = Pause->MontageInstanceId;
            PlayerObservedOriginalRate = Pause->LastOriginalPlayRate;
            bPauseRatesValid &= SamuraiCombat::IsLight(Combat->GetCurrentAction()) && Instance
                && Instance->GetInstanceID() == PlayerPauseInstanceId
                && Pause->LastAppliedPlayRate > 0.f && Pause->LastAppliedPlayRate < Pause->LastOriginalPlayRate
                && FMath::IsNearlyEqual(Instance->GetPlayRate(), Pause->LastAppliedPlayRate, .001f);
        }
        else if (bPlayerPauseObserved && PlayerObservedMontage.IsValid() && PlayerAnim)
        {
            const FAnimMontageInstance* Instance = PlayerAnim->GetActiveInstanceForMontage(PlayerObservedMontage.Get());
            bPlayerPauseRestored |= Instance && Instance->GetInstanceID() == PlayerPauseInstanceId
                && FMath::IsNearlyEqual(Instance->GetPlayRate(), PlayerObservedOriginalRate, .001f);
        }
    }
    if (Combat->BlockHitCount > BaselineBlockHits)
    {
        const FVector Delta = Player->GetActorLocation() - PlayerContactOrigin;
        const bool bRadial = Step == SamuraiEnemyValidation::AdditionalMoveBlock && Moves.IsValidIndex(AdditionalMoveIndex)
            && Moves[AdditionalMoveIndex]->GroundImpactDamageRadius > 0.f;
        MaximumBlockRetreat = FMath::Max(MaximumBlockRetreat, static_cast<float>(bRadial ? Delta.Size2D() : Delta.X));
        bBlockRecoilObserved |= Combat->IsBlockRecoilActive();
        bBlockStayedWalking &= Player->GetCharacterMovement()->IsMovingOnGround() && FMath::Abs(Delta.Z) < 5.f;
        if (Step == SamuraiEnemyValidation::BlockWall || Step == SamuraiEnemyValidation::AdditionalMoveBlockWall)
            bBlockStayedOutsideWall &= Player->GetActorLocation().X + Player->GetCapsuleComponent()->GetScaledCapsuleRadius()
                <= Wall->GetComponentLocation().X - Wall->GetScaledBoxExtent().X + 1.f;
    }
    if (Step == SamuraiEnemyValidation::AdditionalMoveBlock || Step == SamuraiEnemyValidation::AdditionalMoveBlockWall
        || Step == SamuraiEnemyValidation::AdditionalMoveTap
        || (Step == SamuraiEnemyValidation::AdditionalMovePrecision && Enemy->Attacks->ParriedCount == 0))
        bAdditionalPlayerStayedGrounded &= Player->GetCharacterMovement()->IsMovingOnGround();
}

void ASamuraiEnemyValidationDriver::AdvanceLightComboScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiCombatComponent* Combat = Player->Combat;
    USamuraiEnemyAnimInstance* Anim = Cast<USamuraiEnemyAnimInstance>(Enemy->GetMesh()->GetAnimInstance());
    const bool bContinuity = Step == LightAttackContinuity;
    if (bContinuity && Substep == 0)
    {
        if (!StartMove(ContinuityMove)) return;
        FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(ContinuityMove->Montage) : nullptr;
        ContinuityInstanceId = Instance ? Instance->GetInstanceID() : INDEX_NONE;
        ContinuityAttackSerial = Enemy->Attacks->AttackSerial;
        ContinuityVelocity = Enemy->GetVelocity();
        Check(Instance && ContinuityVelocity.IsNearlyZero(1.f) && Enemy->State == ESamuraiEnemyState::Attack,
            TEXT("Continuity fixture starts one real slow DoubleClaw instance from a stationary grounded stance"));
    }
    if (Anim)
    {
        const bool bFullBody = Enemy->Config && Enemy->Config->bFullBodyLightHitReaction;
        bAppliedLightBones |= Anim->AppliedLightHitBoneCount == (bFullBody ? 3 : 2);
        MaximumLightHitEnvelope = FMath::Max(MaximumLightHitEnvelope, Anim->LightHitReactionEnvelope);
        const float SpineDegrees = FMath::RadiansToDegrees(static_cast<float>(FQuat::Identity.AngularDistance(Anim->LastLightHitSpineRotation.Quaternion())));
        const float ChestDegrees = FMath::RadiansToDegrees(static_cast<float>(FQuat::Identity.AngularDistance(Anim->LastLightHitChestRotation.Quaternion())));
        const float RootDegrees = FMath::RadiansToDegrees(static_cast<float>(FQuat::Identity.AngularDistance(Anim->LastLightHitRootRotation.Quaternion())));
        const float RootTranslation = Anim->LastLightHitRootTranslation.Size();
        const float ConfigDegrees = Enemy->Config ? Enemy->Config->LightHitReactionDegrees : 8.f;
        MaximumLightBoneDegrees = FMath::Max(MaximumLightBoneDegrees, RootDegrees + SpineDegrees + ChestDegrees);
        MaximumLightRootDegrees = FMath::Max(MaximumLightRootDegrees, RootDegrees);
        MaximumLightRootTranslation = FMath::Max(MaximumLightRootTranslation, RootTranslation);
        bLightPulseBounded &= SpineDegrees <= ConfigDegrees * (bFullBody ? .28f : .35f) + .25f
            && ChestDegrees <= ConfigDegrees * (bFullBody ? .52f : .65f) + .25f
            && RootDegrees <= (bFullBody ? ConfigDegrees * .20f : 0.f) + .25f
            && RootTranslation <= (bFullBody ? Enemy->Config->LightHitBodyTranslation : 0.f) + .25f
            && RootDegrees + SpineDegrees + ChestDegrees <= ConfigDegrees + .35f;
        bLightPlayedFullBody |= Enemy->Config && Enemy->Config->HitReaction
            && Anim->Montage_IsPlaying(Enemy->Config->HitReaction);
    }
    if (bContinuity)
    {
        const FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(ContinuityMove->Montage) : nullptr;
        const float Source = Enemy->Attacks->GetSourceTime();
        const bool bSameAttack = Enemy->Attacks->IsAttacking() && Enemy->State == ESamuraiEnemyState::Attack
            && Enemy->Attacks->AttackSerial == ContinuityAttackSerial && Instance && !Instance->IsStopped()
            && Instance->GetInstanceID() == ContinuityInstanceId
            && (!ContinuityMove->Montage->HasRootMotion()
                || (Anim->GetRootMotionMontageInstance() == Instance && !Instance->IsRootMotionDisabled()));
        bContinuityUnbroken &= bSameAttack && Source + .0001f >= PreviousContinuitySource;
        bContinuityMotionUnchanged &= Enemy->GetCharacterMovement()->IsMovingOnGround()
            && !Enemy->AirborneReaction->IsAirborne();
        PreviousContinuitySource = Source;
        const int32 HitsNow = Combat->DamageApplicationCount - BaselinePlayerHits;
        if (HitsNow > ContinuityHitsObserved)
        {
            bContinuityMotionUnchanged &= Enemy->LastLightHitVelocityBefore == Enemy->LastLightHitVelocityAfter;
            Check(bSameAttack && bContinuityMotionUnchanged,
                TEXT("Real light contact preserves Attack, montage instance, serial, root-motion owner and exact same-callback Walking velocity"));
            if (ContinuityHitsObserved > 0)
                Check(Source > ContinuityLastHitSource + .01f, TEXT("Enemy montage source time keeps advancing between successive real light contacts"));
            ContinuityHitsObserved = HitsNow;
            ContinuityLastHitSource = Source;
        }
    }
    if (ComboActionsStarted == 0 || (ComboActionsStarted < 3 && SamuraiCombat::IsLight(Combat->GetCurrentAction())
        && Combat->GetCurrentPhase() == ESamuraiActionPhase::Recovery))
    {
        const bool bAccepted = Combat->RequestLightAttack();
        Check(bAccepted, TEXT("Real combo input advances to the next authored light attack"));
        ++ComboActionsStarted;
    }
    if (StepElapsed < 5.f || SamuraiCombat::IsLight(Combat->GetCurrentAction())) return;
    const int32 Hits = Combat->DamageApplicationCount - BaselinePlayerHits;
    Check(ComboActionsStarted == 3 && Hits == 3 && Enemy->GetHealth() < StartingEnemyHealth,
        FString::Printf(TEXT("Three real light inputs produce physical katana contacts: %d"), Hits));
    Check(Enemy->LightHitReactionCount == Hits && MaximumLightHitEnvelope > .1f,
        TEXT("Every damaging combo contact earns one bounded additive body reaction"));
    Check(Anim && Anim->bLightHitBonesValid && bAppliedLightBones && bLightPulseBounded
        && MaximumLightBoneDegrees > 4.f && !bLightPlayedFullBody,
        FString::Printf(TEXT("Real root/spine/chest rotation is visible (>4 degrees total), bounded by config, and never replaces the attack with a flinch montage: %.3f"), MaximumLightBoneDegrees));
    Check(Enemy->Config && Enemy->Config->bFullBodyLightHitReaction && MaximumLightRootDegrees > .5f
        && MaximumLightRootTranslation > .5f,
        TEXT("Full-body light feedback actually emits root rotation and translation, affecting the whole evaluated mesh"));
    Check(Anim && Anim->LightHitReactionEnvelope < .001f && Enemy->GetCharacterMovement()->IsMovingOnGround()
        && !Enemy->AirborneReaction->IsAirborne() && Anim->LastLightHitRootTranslation.IsNearlyZero(.01f)
        && Anim->LastLightHitRootRotation.IsNearlyZero(.01f), TEXT("Full-body pulse fully settles while the capsule stays grounded"));
    if (bContinuity)
    {
        Check(bContinuityUnbroken && bContinuityMotionUnchanged && ContinuityHitsObserved == 3
            && Enemy->Attacks->GetSourceTime() > ContinuityLastHitSource + .10f,
            TEXT("Three ordinary hits never interrupt/replace the ongoing root-motion montage, enter Stagger, or change velocity in their damage callbacks"));
        Check(Enemy->LightHitReactionCount == 3 && Player->CombatAttributes->GetHealth() == 100.f,
            TEXT("Continuity fixture isolates incoming damage with player immunity while keeping all three outgoing sword hits real"));
    }
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"physical_hits\":%d,\"body_reactions\":%d,\"max_envelope\":%.5f,\"max_actual_bone_degrees\":%.5f,\"max_root_degrees\":%.5f,\"max_root_translation_cm\":%.5f,\"full_body_reaction_montage\":%s,\"attack_continuity_fixture\":%s,\"same_instance_unbroken\":%s}"),
        Names[Step], Hits, Enemy->LightHitReactionCount, MaximumLightHitEnvelope, MaximumLightBoneDegrees,
        MaximumLightRootDegrees, MaximumLightRootTranslation,
        bLightPlayedFullBody ? TEXT("true") : TEXT("false"), bContinuity ? TEXT("true") : TEXT("false"),
        bContinuityUnbroken ? TEXT("true") : TEXT("false")));
    EnterStep(Step + 1);
}

void ASamuraiEnemyValidationDriver::ValidateParryWindowQueries(USamuraiEnemyMove* Move)
{
    int32 Index = 0;
    bool bExactBaseAndRatio = Move && Move->Montage;
    if (Move && Move->Montage)
        for (const FAnimNotifyEvent& Event : Move->Montage->Notifies)
            if (Cast<USamuraiEnemyPrecisionParryWindow>(Event.NotifyStateClass.Get()))
            {
                float LeftStart = 0.f, LeftEnd = 0.f, TapStart = 0.f, TapEnd = 0.f;
                bExactBaseAndRatio &= Enemy->Attacks->GetParryWindowBounds(false,Index,LeftStart,LeftEnd)
                    && Enemy->Attacks->GetParryWindowBounds(true,Index,TapStart,TapEnd)
                    && FMath::IsNearlyEqual(LeftStart,Event.GetTriggerTime(),.0001f)
                    && FMath::IsNearlyEqual(LeftEnd,Event.GetEndTriggerTime(),.0001f)
                    && FMath::IsNearlyEqual(TapEnd-TapStart,(LeftEnd-LeftStart)*2.f,.0001f)
                    && FMath::IsNearlyEqual(TapStart+TapEnd,LeftStart+LeftEnd,.0001f);
                ++Index;
            }
    Check(bExactBaseAndRatio && Index > 0 && Enemy->Attacks->GetParryWindowCount() == Index,
        TEXT("Every enemy left window preserves authored bounds; right tap has the same centre and twice its duration"));
}

void ASamuraiEnemyValidationDriver::AdvanceParryEdgeScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiCombatComponent* Combat = Player->Combat;
    USamuraiEnemyAttackComponent* Attack = Enemy->Attacks;
    if (Substep == 0 && !StartMove(EdgeParryMove)) return;
    const float Position = Attack->GetSourceTime();
    const float Rate = EdgeParryMove->PlayRate * EdgeParryMove->Montage->RateScale;
    const USamuraiActionConfig* Guard = Combat->GetActionConfig(ESamuraiActionId::Block);
    const float Lead = Step == TapEdge ? (Guard ? Guard->WindupDuration : .06f) + Combat->GetTapParryWindowSeconds() * .5f : .10f + Combat->GetPrecisionParryWindowSeconds() * .5f;
    if (Substep == 1 && Position >= FMath::Max(.05f, ProbeContactTime - Lead*Rate))
    {
        Check(Step == TapEdge ? Combat->RequestAction(ESamuraiActionId::Block)
            : (Combat->RequestLightAttack() && Combat->GetCurrentAction() == ESamuraiActionId::Parry),
            TEXT("Tap-only edge comparison uses the real player defense input before physical contact"));
        Substep = 2;
    }
    if (StepElapsed - ActionStartedAt < 3.f || Attack->IsAttacking()) return;
    // Query the immutable authored copy after contact; attack cancellation has
    // intentionally invalidated all runtime windows by this point.
    float Start = -1.f, End = -1.f;
    for (const FAnimNotifyEvent& Event : EdgeParryMove->Montage->Notifies)
        if (Cast<USamuraiEnemyPrecisionParryWindow>(Event.NotifyStateClass.Get()))
        { Start = Event.GetTriggerTime(); End = Event.GetEndTriggerTime(); }
    const float Contact = Attack->LastContactSourceTime;
    const float Centre = (Start+End)*.5f;
    const float TapHalf = End-Start;
    Check(Attack->ContactCount == 1 && Contact < Start && Contact >= Centre-TapHalf && Contact < Centre+TapHalf,
        FString::Printf(TEXT("Actual fist contact %.6f lies only inside the expanded right edge; left starts %.6f"), Contact, Start));
    if (Step == TapEdge)
        Check(Combat->TapParryCount == BaselineTapParry+1 && Attack->TapParriedCount == 1
            && Player->CombatAttributes->GetHealth() == 100.f && Attack->ConfirmedHitCount == 0,
            TEXT("Fresh right Block really deflects the contact outside the narrow left enemy window"));
    else
        Check(bPlayerParryActiveAtContact && Combat->TapParryCount == BaselineTapParry && Attack->TapParriedCount == 0
            && FMath::IsNearlyEqual(100.f-Player->CombatAttributes->GetHealth(),Moves[0]->Damage,.05f),
            TEXT("The same physical contact during real left Parry Active is rejected and damages the player"));
    Check(Combat->PrecisionDefenseCount == BaselinePrecision && Combat->CounterSkillCount == BaselineCounter
        && Attack->ParriedCount == 0 && Enemy->AirborneReaction->LaunchCount == 0,
        TEXT("Tap-only enemy interval cannot grant the left precision Counter route"));
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"contact_source_time\":%.6f,\"left_start\":%.6f,\"left_end\":%.6f,\"tap_start\":%.6f,\"tap_end\":%.6f,\"player_taps\":%d,\"player_precision\":%d}"),
        Names[Step],Contact,Start,End,Centre-TapHalf,Centre+TapHalf,Combat->TapParryCount-BaselineTapParry,
        Combat->PrecisionDefenseCount-BaselinePrecision));
    EnterStep(Step+1);
}

void ASamuraiEnemyValidationDriver::AdvanceGuardProtectionScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiCombatComponent* Combat = Player->Combat;
    if (Step == GuardRapidCycle)
    {
        if (Substep == 0)
        {
            Check(Combat->RequestAction(ESamuraiActionId::Block), TEXT("Rapid-cycle fixture starts a genuine Block action"));
            ProtectedGuardSerial = Combat->ActionSerial;
            ActionStartedAt = StepElapsed;
            Substep = 1;
        }
        if (Substep == 1 && Combat->IsGuardDefenseActive())
        {
            Check(Combat->IsGuardActionProtected() && Combat->IsTapParryWindowOpen(),
                TEXT("New guard reaches true defense and tap while its minimum visible action is protected"));
            Combat->ReleaseAction(ESamuraiActionId::Block);
            Check(!Combat->IsGuardDefenseActive() && !Combat->IsTapParryWindowOpen()
                && Combat->IsGuarding() && Combat->IsGuardActionProtected(),
                TEXT("Release immediately removes actual protection while retaining only the short visible guard posture"));
            Check(Combat->RequestAction(ESamuraiActionId::Block) && Combat->ActionSerial == ProtectedGuardSerial
                && Combat->IsGuardDefenseActive() && !Combat->IsTapParryWindowOpen(),
                TEXT("Release/repress inside minimum guard duration reuses the action without resetting its animation or rearming tap"));
            Substep = 2;
        }
        if (Substep == 2 && StepElapsed - ActionStartedAt > Combat->Config->GuardMinimumActionSeconds + .04f)
        {
            Check(!Combat->IsGuardActionProtected() && Combat->IsGuardDefenseActive()
                && Combat->ActionSerial == ProtectedGuardSerial && !Combat->IsTapParryWindowOpen(),
                TEXT("Rapid re-press does not extend the original minimum-action deadline or tap interval"));
            Combat->ReleaseAction(ESamuraiActionId::Block);
            Check(!Combat->IsGuardDefenseActive(), TEXT("Release after the minimum duration also disables defense synchronously"));
            Check(Combat->RequestAction(ESamuraiActionId::Block) && Combat->ActionSerial != ProtectedGuardSerial,
                TEXT("A later fresh press after minimum protection starts a new guard action normally"));
            Substep = 3;
        }
        if (Substep == 3 && Combat->IsTapParryWindowOpen())
        {
            Check(Combat->TapParryCount == BaselineTapParry && Combat->BlockHitCount == BaselineBlockHits
                && Player->CombatAttributes->GetHealth() == 100.f,
                TEXT("Input-only rapid guard cycles fabricate neither a contact nor a defensive success"));
            EnterStep(Step + 1);
        }
        return;
    }
    if (Substep == 0 && !StartMove(Moves[0])) return;
    const USamuraiActionConfig* Guard = Combat->GetActionConfig(ESamuraiActionId::Block);
    const float Windup = Guard ? Guard->WindupDuration : .06f;
    const float Rate = Moves[0]->PlayRate * Moves[0]->Montage->RateScale;
    if (Substep == 1 && Enemy->Attacks->GetSourceTime() >= ProbeContactTime - (Windup + .04f) * Rate)
    {
        Check(Combat->RequestAction(ESamuraiActionId::Block), TEXT("Released-contact fixture starts Block shortly before the real fist arrives"));
        Substep = 2;
    }
    if (Substep == 2 && Combat->IsGuardDefenseActive())
    {
        Combat->ReleaseAction(ESamuraiActionId::Block);
        Check(Combat->IsGuardActionProtected() && !Combat->IsGuardDefenseActive() && !Combat->IsTapParryWindowOpen(),
            TEXT("Release disables both defenses before the approaching real contact despite minimum visual protection"));
        Substep = 3;
    }
    if (StepElapsed - ActionStartedAt < 3.f || Enemy->Attacks->IsAttacking()) return;
    Check(Substep == 3 && bReleasedVisualAtContact && Enemy->Attacks->ContactCount == 1
        && FMath::IsNearlyEqual(100.f - Player->CombatAttributes->GetHealth(), Moves[0]->Damage, .05f)
        && Combat->BlockHitCount == BaselineBlockHits && Combat->TapParryCount == BaselineTapParry,
        TEXT("Actual fist contact damages a released player even while the protected guard animation is still visible"));
    Check(Combat->CounterSkillCount == BaselineCounter && Combat->PrecisionDefenseCount == BaselinePrecision,
        TEXT("Guard visual minimum grants neither invulnerability nor precision Counter"));
    EnterStep(Step + 1);
}

void ASamuraiEnemyValidationDriver::AdvanceBlockRecoilScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiCombatComponent* Combat = Player->Combat;
    if (Substep == 0 && !StartMove(Moves[0])) return;
    if (Step == BlockRecoilPreempt && Substep == 1 && Combat->BlockHitCount > BaselineBlockHits)
    {
        Check(Combat->IsBlockRecoilActive() && Combat->BlockRecoilCount == BaselineBlockRecoil + 1,
            TEXT("The real ordinary block first earns one active recoil"));
        Check(Combat->RequestLightAttack() && Combat->GetBufferedAction() == ESamuraiActionId::Parry
            && Combat->GetCurrentAction() == ESamuraiActionId::Block && Combat->IsBlockRecoilActive(),
            TEXT("Held-guard plus left input queues Parry without interrupting physical recoil"));
        Substep = 2;
    }
    if (Step == BlockRecoilPreempt && Substep == 2 && !Combat->IsBlockRecoilActive()
        && Combat->GetCurrentAction() == ESamuraiActionId::Parry)
    {
        const float Requested = Moves[0]->BlockRecoilDistance > 0.f ? Moves[0]->BlockRecoilDistance : Combat->Config->BlockRecoilDistance;
        Check(FMath::Abs(MaximumBlockRetreat - Requested) < 2.f,
            TEXT("Buffered Parry begins only after the complete ordinary recoil distance"));
        Substep = 3;
    }
    if (StepElapsed - ActionStartedAt < 3.f || Enemy->Attacks->IsAttacking()) return;
    Check(Enemy->Attacks->ContactCount == 1 && Combat->BlockHitCount == BaselineBlockHits + 1
        && Player->CombatAttributes->GetHealth() == 100.f && Combat->TapParryCount == BaselineTapParry,
        TEXT("Recoil scenario is earned by exactly one genuine ordinary block, with no tap or damage"));
    if (Step == BlockWall)
        Check(bBlockRecoilObserved && bBlockStayedOutsideWall && MaximumBlockRetreat > 1.f && MaximumBlockRetreat < 10.f,
            FString::Printf(TEXT("Ordinary block retreat is swept against the real wall 8cm behind the capsule: %.3f cm"), MaximumBlockRetreat));
    else
        Check(Substep == 3 && Combat->PrecisionDefenseCount == BaselinePrecision && Combat->CounterSkillCount == BaselineCounter,
            TEXT("A buffered recovery action alone cannot fabricate precision success or Counter"));
    Check(bBlockStayedWalking && Player->GetCharacterMovement()->IsMovingOnGround() && !Combat->IsBlockRecoilActive(),
        TEXT("Block recoil finishes or is preempted without leaving a movement-mode or force residue"));
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"blocks\":%d,\"retreat_cm\":%.4f,\"walking\":%s,\"wall_safe\":%s}"),
        Names[Step], Combat->BlockHitCount - BaselineBlockHits, MaximumBlockRetreat,
        bBlockStayedWalking ? TEXT("true") : TEXT("false"), bBlockStayedOutsideWall ? TEXT("true") : TEXT("false")));
    EnterStep(Step + 1);
}

void ASamuraiEnemyValidationDriver::AdvancePlayerPauseScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiCombatComponent* Combat = Player->Combat;
    USamuraiAttackHitPauseComponent* Pause = Player->AttackHitPause;
    if (Substep == 0)
    {
        Check(Combat->RequestAction(ESamuraiActionId::Light1), TEXT("Player hit-pause comparison starts the real Light1 input"));
        ActionStartedAt = StepElapsed;
        Substep = 1;
    }
    if (Step == PlayerPauseCancel && Substep == 1 && Enemy->GetHealth() < StartingEnemyHealth && Pause && Pause->bHitPauseActive)
    {
        Check(bPlayerPauseObserved && bPauseRatesValid, TEXT("Cancellation comparison first observes genuine contact slowing the actual light montage"));
        Combat->CancelCurrentAction();
        Check(!Pause->bHitPauseActive, TEXT("Cancelling a slowed light action clears its instance-owned hit pause immediately"));
        // Isolate the replacement from additional damage. This never creates or
        // relocates the first physical sword contact that earned the pause.
        Enemy->ASC->SetLooseGameplayTagCount(SamuraiTags::Invulnerable, 1);
        Check(Combat->RequestAction(ESamuraiActionId::Light2), TEXT("A different real action may start immediately after slowed-action cancellation"));
        const USamuraiGameplayAbility* Ability = Combat->GetActiveAbility();
        UAnimMontage* Montage = Ability ? Ability->GetActionMontage() : nullptr;
        const FAnimMontageInstance* Instance = Montage ? Player->GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(Montage) : nullptr;
        Check(Instance && !Pause->bHitPauseActive && Instance->GetInstanceID() != PlayerPauseInstanceId
            && Instance->GetPlayRate() > Pause->LastAppliedPlayRate,
            TEXT("Replacement montage has a new instance and its normal rate, not the prior hit-pause multiplier"));
        Substep = 2;
    }
    if (StepElapsed - ActionStartedAt < 3.f || SamuraiCombat::IsLight(Combat->GetCurrentAction())) return;
    if (Step == PlayerPauseCancel)
    {
        if (GetWorld()->GetRealTimeSeconds() - PlayerPauseSeenAt < .2) return;
        Check(Substep == 2 && Pause && !Pause->bHitPauseActive && Enemy->GetHealth() < StartingEnemyHealth,
            TEXT("Old real-time pause deadline cannot reactivate or slow a replacement action after cancellation"));
    }
    else
        Check(FMath::IsNearlyEqual(Enemy->GetHealth(), StartingEnemyHealth) && Pause
            && Pause->HitPauseCount == BaselinePlayerHitPauses && !Pause->bHitPauseActive
            && Enemy->LightHitReactionCount == 0,
            TEXT("Real light whiff or invulnerable target earns no health damage, body reaction or attacker hit pause"));
    Check(FMath::IsNearlyEqual(Player->CustomTimeDilation, 1.f) && FMath::IsNearlyEqual(Enemy->CustomTimeDilation, 1.f),
        TEXT("Ordinary light hit-pause lifecycle never changes gameplay actor clocks"));
    EnterStep(Step + 1);
}

void ASamuraiEnemyValidationDriver::ReadMoveContactExpectation(const USamuraiEnemyMove* Move, int32& HitGroups, float& Damage) const
{
    HitGroups = 0;
    Damage = 0.f;
    TSet<FName> Groups;
    if (!Move || !Move->Montage) return;
    // Independent authored expectation: palm/claw windows sharing a group form
    // one hit. Never infer a successful move's expected damage from its result.
    for (const FAnimNotifyEvent& Event : Move->Montage->Notifies)
        if (const USamuraiEnemyHitWindow* Window = Cast<USamuraiEnemyHitWindow>(Event.NotifyStateClass.Get()))
            if (!Window->HitGroup.IsNone() && !Groups.Contains(Window->HitGroup))
            {
                Groups.Add(Window->HitGroup);
                Damage += Move->Damage * Window->DamageMultiplier;
                ++HitGroups;
            }
}

void ASamuraiEnemyValidationDriver::AdvanceAdditionalMoveScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiEnemyMove* Move = Moves[AdditionalMoveIndex];
    USamuraiCombatComponent* Combat = Player->Combat;
    USamuraiEnemyAttackComponent* Attack = Enemy->Attacks;
    USamuraiIncomingHitFeedbackComponent* Feedback = Player->IncomingHitFeedback;
    if (Move->bUsesVerticalRootMotion && Step == AdditionalMoveDamage && Attack->GetSourceTime() >= 1.24f && Attack->GetSourceTime() <= 1.43f)
    {
        const FVector Origin = Enemy->GetActorLocation();
        const FVector Head = Enemy->GetMesh()->GetSocketLocation(TEXT("head"));
        const FVector Chest = Enemy->GetMesh()->GetSocketLocation(TEXT("spine_03"));
        const FVector Claw = Enemy->GetMesh()->GetSocketLocation(TEXT("FX_Trail_R_02"));
        const FVector Victim = Player->GetActorLocation();
        Events.Add(FString::Printf(TEXT("{\"stage\":\"ultimate_pose\",\"time\":%.6f,\"enemy\":[%.3f,%.3f,%.3f],\"head\":[%.3f,%.3f,%.3f],\"chest\":[%.3f,%.3f,%.3f],\"claw\":[%.3f,%.3f,%.3f],\"player\":[%.3f,%.3f,%.3f]}"),
            Attack->GetSourceTime(), Origin.X, Origin.Y, Origin.Z, Head.X, Head.Y, Head.Z, Chest.X, Chest.Y, Chest.Z,
            Claw.X, Claw.Y, Claw.Z, Victim.X, Victim.Y, Victim.Z));
    }
    if (Substep == 0)
    {
        TapEnemyOrigin = Enemy->GetActorLocation();
        Check(AdditionalExpectedHits > 0 && AdditionalExpectedDamage > 0.f,
            TEXT("Additional move has independent non-zero authored hit-group and damage expectations"));
        if (!StartMove(Move)) return;
    }
    if ((Step == AdditionalMoveTap && Attack->TapParriedCount > 0)
        || (Step == AdditionalMovePrecision && Attack->ParriedCount > 0))
    {
        const FAnimMontageInstance* Cancelled = Enemy->GetMesh()->GetAnimInstance()->GetMontageInstanceForID(EnemyPauseInstanceId);
        bAdditionalRootCancelled |= Cancelled && Cancelled->IsRootMotionDisabled() && !Attack->IsAttacking();
    }
    if (Step == AdditionalMoveTap || Step == AdditionalMovePrecision)
    {
        const USamuraiActionConfig* Guard = Combat->GetActionConfig(ESamuraiActionId::Block);
        const float Lead = Step == AdditionalMovePrecision ? .10f + Combat->GetPrecisionParryWindowSeconds() * .5f
            : (Guard ? Guard->WindupDuration : .06f) + Combat->GetTapParryWindowSeconds() * .5f;
        const float Rate = Move->PlayRate * Move->Montage->RateScale;
        if (Substep == 1 && Attack->GetSourceTime() >= FMath::Max(.01f, AdditionalContactSourceTime - Lead * Rate))
        {
            const bool bAccepted = Step == AdditionalMovePrecision
                ? Combat->RequestLightAttack() && Combat->GetCurrentAction() == ESamuraiActionId::Parry
                : Combat->RequestAction(ESamuraiActionId::Block);
            Check(AdditionalContactSourceTime > 0.f && bAccepted,
                TEXT("Additional-move defense uses the real fresh Block or held-RMB plus LMB input before physical contact"));
            Substep = 2;
        }
        if (Combat->TapParryCount > BaselineTapParry)
        {
            const FVector Delta = Enemy->GetActorLocation() - TapEnemyOrigin;
            MaximumTapRetreat = FMath::Max(MaximumTapRetreat, static_cast<float>(FVector::DotProduct(Delta, TapRetreatDirection)));
            bTapStayedWalking &= (Enemy->GetCharacterMovement()->IsMovingOnGround()
                || (Move->bUsesVerticalRootMotion && Enemy->GetCharacterMovement()->IsFalling())) && !Enemy->AirborneReaction->IsAirborne();
            UAnimMontage* Reaction = Enemy->Config->TapParryCollapseMontage ? Enemy->Config->TapParryCollapseMontage.Get()
                : (Move->TapParryReactionMontage ? Move->TapParryReactionMontage.Get()
                    : (Enemy->Config->TapParryReaction ? Enemy->Config->TapParryReaction.Get() : Enemy->Config->HitReaction.Get()));
            bTapMontageObserved |= Reaction && Enemy->GetMesh()->GetAnimInstance()->Montage_IsPlaying(Reaction);
        }
        if (Step == AdditionalMovePrecision && Substep == 2 && Attack->ParriedCount > 0)
        {
            Check(Attack->ContactCount == 1 && Attack->ParriedCount == 1 && !Attack->IsAttacking()
                && Combat->PrecisionDefenseCount == BaselinePrecision + 1 && Player->CombatAttributes->GetHealth() == 100.f,
                TEXT("The additional move's own narrow left window really confirms precision and cancels its pending strike"));
            Substep = 3;
        }
    }
    else if (Step == AdditionalMoveKnockdownCleanup && Substep == 1 && bKnockdownAirObserved && Feedback)
    {
        const FVector Velocity = Player->GetVelocity();
        Feedback->ClearFeedback();
        bKnockdownCleanupObserved = !Feedback->IsIncomingKnockdownActive() && !Feedback->IsStrongHitReacting()
            && Player->GetCharacterMovement()->IsFalling() && Player->GetVelocity().Equals(Velocity, .001f);
        Check(bKnockdownCleanupObserved,
            TEXT("Cancelling a genuine airborne incoming reaction releases ownership without snapping to Walking or erasing physical fall velocity"));
        Substep = 2;
    }
    else if ((Step == AdditionalMoveDamage || Step == AdditionalMoveWall) && Substep == 1
        && Feedback && Feedback->IsStrongHitReacting())
    {
        if (Feedback->IsIncomingKnockdownActive())
            Check(!Combat->CanMove() && Feedback->GetReactionResponse(ESamuraiActionId::Dodge) == ESamuraiActionResponse::Buffer
                && Feedback->GetReactionResponse(ESamuraiActionId::Light1) == ESamuraiActionResponse::Buffer,
                TEXT("Airborne launch buffers actions until actual landing; natural-lifecycle fixture submits no input"));
        else
        {
            Check(!Combat->CanMove() && Feedback->GetReactionResponse(ESamuraiActionId::Light1) == ESamuraiActionResponse::Buffer
                && Feedback->GetReactionResponse(ESamuraiActionId::Dodge) == ESamuraiActionResponse::Buffer,
                TEXT("Strong physical recoil holds action ownership while allowing buffered recovery input"));
        }
        Substep = 2;
    }
    const float Rate = FMath::Max(.01f, Move->PlayRate * Move->Montage->RateScale);
    const float Wait = FMath::Max(4.f, Move->Montage->GetPlayLength() / Rate + 2.5f);
    if (StepElapsed - ActionStartedAt < Wait || Attack->IsAttacking()) return;
    if (Move->bKnocksPlayerDown && (Step == AdditionalMoveDamage || Step == AdditionalMoveWall)
        && Feedback && Feedback->IsIncomingKnockdownActive()) return;
    if (Step == AdditionalMovePrecision && Attack->ParriedCount > 0
        && (Combat->CounterSkillCount == BaselineCounter || Combat->GetCurrentAction() == ESamuraiActionId::Counter
            || Combat->IsPrecisionDefenseHolding() || Enemy->AirborneReaction->IsAirborne()
            || !Player->GetCharacterMovement()->IsMovingOnGround())) return;
    const float Damage = 100.f - Player->CombatAttributes->GetHealth();
    if (Move->bScaleRootMotionToTarget && Step != AdditionalMoveWhiff)
    {
        float OtherMoveMaximumRange = 0.f;
        for (const USamuraiEnemyMove* Other : Moves)
            if (!Other->bScaleRootMotionToTarget) OtherMoveMaximumRange = FMath::Max(OtherMoveMaximumRange, Other->MaxRange);
        Check(MoveStartingDistance >= Move->MinRange && MoveStartingDistance <= Move->MaxRange
            && MoveStartingDistance > OtherMoveMaximumRange,
            TEXT("The fitted pounce starts at its authored legal long range beyond the unscaled close moves"));
        Check(MoveExpectedContactForward > 0.f && MoveContactForwardTravel >= MoveExpectedContactForward * .70f,
            FString::Printf(TEXT("The remote pounce physically closes the gap before its actual fist contact: %.3f cm (independent scaled track %.3f cm)"),
                MoveContactForwardTravel, MoveExpectedContactForward));
    }
    if (Step == AdditionalMoveDamage || Step == AdditionalMoveWall || Step == AdditionalMoveKnockdownCleanup)
    {
        Check(Attack->ContactCount == AdditionalExpectedHits && Attack->ConfirmedHitCount == AdditionalExpectedHits
            && FMath::IsNearlyEqual(Damage, AdditionalExpectedDamage, .05f),
            FString::Printf(TEXT("%s genuine fist contacts match authored groups %d and damage %.3f (actual %.3f)"),
                *Move->GetName(), AdditionalExpectedHits, AdditionalExpectedDamage, Damage));
        if (Step == AdditionalMoveWall && Move->bKnocksPlayerDown)
        {
            const float ContactGap = Wall->GetComponentLocation().X - Wall->GetScaledBoxExtent().X
                - Player->GetCapsuleComponent()->GetScaledCapsuleRadius() - PlayerContactOrigin.X;
            // A swept capsule may slide along the wall. Only movement toward
            // its normal consumes the measured gap; tangential travel is legal.
            Check(bKnockdownAirObserved && bStrongStayedOutsideWall && ContactGap > 1.f
                && MaximumKnockdownWallApproach > 1.f && MaximumKnockdownWallApproach <= ContactGap + 1.f,
                FString::Printf(TEXT("Incoming airborne launch is physically stopped along the wall normal and still lands safely: %.3f of %.3f cm gap"), MaximumKnockdownWallApproach, ContactGap));
        }
        else if (Step == AdditionalMoveWall)
            Check(bStrongReactionObserved && bStrongStayedOutsideWall && MaximumStrongRetreat > 1.f && MaximumStrongRetreat < 10.f,
                FString::Printf(TEXT("Strong-hit recoil sweeps the actual player capsule into the 8cm wall gap without penetration: %.3f cm"), MaximumStrongRetreat));
        else if (!Move->bKnocksPlayerDown && Move->ImpactReactionMontage && AdditionalExpectedHits == 1 && Move->ImpactKnockbackDistance > 0.f)
            Check(bStrongReactionObserved && FMath::Abs(MaximumStrongRetreat - Move->ImpactKnockbackDistance) <= 2.f,
                FString::Printf(TEXT("Configured strong hit moves the actual player capsule by its requested short distance: %.3f cm"), MaximumStrongRetreat));
        if (Step == AdditionalMoveDamage && Move->bKnocksPlayerDown)
        {
            const float FlightTime = 2.f * Move->KnockdownVerticalSpeed / FMath::Abs(Player->GetCharacterMovement()->GetGravityZ());
            const float ExpectedSpeed = Move->KnockdownHorizontalDistance > 0.f ? Move->KnockdownHorizontalDistance / FlightTime : Move->KnockdownHorizontalSpeed;
            Check(KnockdownInitialHorizontalSpeed >= ExpectedSpeed * .5f
                && MaximumKnockdownTravel > 20.f && MaximumKnockdownTravel < ExpectedSpeed * 5.f
                && FMath::Abs(Player->GetActorLocation().Z - PlayerContactOrigin.Z) < 4.f,
                FString::Printf(TEXT("The incoming launch has real initial Falling velocity and horizontal travel, then returns to the same floor: %.3f cm/s, %.3f cm"), KnockdownInitialHorizontalSpeed, MaximumKnockdownTravel));
        }
        if (Move->bKnocksPlayerDown)
        {
            if (Step == AdditionalMoveDamage && Move->KnockdownAirBrakingScale < 1.f)
                Check(Move->KnockdownHorizontalDistance > 0.f ? FMath::Abs(MaximumKnockdownTravel-Move->KnockdownHorizontalDistance) < 15.f : MaximumKnockdownTravel > 300.f,
                    TEXT("Heavy radial launch preserves its authored level-ground horizontal distance"));
            Check(Feedback && FMath::IsNearlyEqual(Feedback->GetKnockdownAirBrakingScale(),1.f),
                TEXT("Completed or cancelled knockdown returns to ordinary air braking without changing movement settings"));
            // Inspect before requesting a new action: that action must not
            // accidentally hide a paused Air/Land montage leaked by the lease.
            const UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance();
            Check(Anim && Move->KnockdownAirMontage && Move->KnockdownLandMontage && Move->KnockdownGetUpMontage
                && !Anim->Montage_IsPlaying(Move->KnockdownAirMontage)
                && !Anim->Montage_IsPlaying(Move->KnockdownLandMontage)
                && !Anim->Montage_IsPlaying(Move->KnockdownGetUpMontage),
                TEXT("Natural completion or explicit cleanup leaves none of the three owned knockdown montages active before new input"));
        }
        if (Move->ImpactReactionMontage || Move->bKnocksPlayerDown)
            Check(Feedback && !Feedback->IsStrongHitReacting() && Combat->RequestAction(ESamuraiActionId::Block),
                TEXT("Completed strong reaction releases its input ownership and accepts a normal guard again"));
        if (Step == AdditionalMoveKnockdownCleanup)
            Check(bKnockdownCleanupObserved && Player->GetCharacterMovement()->IsMovingOnGround()
                && Feedback->KnockdownLandingCount == BaselineKnockdownLandings
                && Feedback->KnockdownGetUpCount == BaselineKnockdownGetUps
                && Feedback->KnockdownFinishedCount == BaselineKnockdownFinished,
                TEXT("Cancelled airborne ownership permits a real physical landing without stale knockdown landing/get-up/completion callbacks"));
    }
    else if (Step == AdditionalMoveBlock || Step == AdditionalMoveBlockWall)
    {
        Check(Attack->ContactCount == AdditionalExpectedHits && Attack->ConfirmedHitCount == 0 && Damage == 0.f
            && Combat->BlockHitCount == BaselineBlockHits + AdditionalExpectedHits && Combat->TapParryCount == BaselineTapParry,
            TEXT("Held ordinary Block genuinely absorbs every authored contact of the additional move"));
        const float Requested = Move->BlockRecoilDistance > 0.f ? Move->BlockRecoilDistance : Combat->Config->BlockRecoilDistance;
        Check(bBlockRecoilObserved && Combat->BlockRecoilCount == BaselineBlockRecoil + 1
            && !Combat->IsBlockRecoilActive() && bBlockStayedWalking && bAdditionalPlayerStayedGrounded,
            TEXT("Held guard uses one real swept grounded recoil and cannot launch the player"));
        if (Step == AdditionalMoveBlockWall)
            Check(bBlockStayedOutsideWall && MaximumBlockRetreat > 1.f && MaximumBlockRetreat < 10.f,
                FString::Printf(TEXT("Per-move long block recoil is physically stopped by the 8cm wall gap: %.3f cm"), MaximumBlockRetreat));
        else
            Check(FMath::Abs(MaximumBlockRetreat - Requested) <= 2.f,
                FString::Printf(TEXT("Held block travels its actual per-move/default configured distance: %.3f of %.3f cm"), MaximumBlockRetreat, Requested));
    }
    else if (Step == AdditionalMoveTap)
        Check(Attack->ContactCount == 1 && Attack->ConfirmedHitCount == 0 && Damage == 0.f
            && Attack->TapParriedCount == 1 && Combat->TapParryCount == BaselineTapParry + 1
            && bTapMontageObserved && bTapStayedWalking && Enemy->GetCharacterMovement()->IsMovingOnGround()
            && bAdditionalPlayerStayedGrounded && bAdditionalRootCancelled
            && FMath::Abs(MaximumTapRetreat - Enemy->Config->TapParryKnockbackDistance) <= 2.f,
            TEXT("Fresh tap cancels the move, preserves health, earns swept retreat/reaction and returns grounded; aerial slams may finish falling"));
    else if (Step == AdditionalMoveWhiff || Step == AdditionalMoveImmune)
        Check(Damage == 0.f && Attack->ConfirmedHitCount == 0
            && Attack->ContactCount == (Step == AdditionalMoveWhiff ? 0 : AdditionalExpectedHits)
            && !bKnockdownAirObserved && Player->GetCharacterMovement()->IsMovingOnGround(),
            TEXT("The real additional move's empty swing or physically contacted invulnerable player produces no damaging launch"));
    else
        Check(Substep == 3 && Damage == 0.f && Combat->PrecisionDefenseCount == BaselinePrecision + 1
            && Combat->CounterSkillCount == BaselineCounter + 1 && Attack->ParriedCount == 1 && Attack->TapParriedCount == 0
            && Enemy->AirborneReaction->LaunchCount == 1 && Enemy->AirborneReaction->SlamCount == 1
            && Enemy->AirborneReaction->LandingCount > 0 && Enemy->AirborneReaction->GroundReboundCount == 1
            && Enemy->GetCharacterMovement()->IsMovingOnGround()
            && FMath::IsNearlyEqual(StartingEnemyHealth - Enemy->GetHealth(), 66.f, .1f)
            && Feedback && Feedback->StrongHitReactionCount == BaselineStrongReactions
            && bAdditionalPlayerStayedGrounded && bAdditionalRootCancelled
            && Player->GetCharacterMovement()->IsMovingOnGround(),
            FString::Printf(TEXT("Additional precision preserves Counter 26+40 and its legal aerial animation, then restores Walking without incoming knockdown: enemy damage %.3f, counters %d, launch/slam/land/rebound %d/%d/%d/%d"),
                StartingEnemyHealth - Enemy->GetHealth(), Combat->CounterSkillCount - BaselineCounter,
                Enemy->AirborneReaction->LaunchCount, Enemy->AirborneReaction->SlamCount,
                Enemy->AirborneReaction->LandingCount, Enemy->AirborneReaction->GroundReboundCount));
    if (Step != AdditionalMovePrecision)
        Check(Combat->PrecisionDefenseCount == BaselinePrecision && Combat->CounterSkillCount == BaselineCounter
            && Enemy->AirborneReaction->LaunchCount == 0,
            TEXT("Additional ordinary damage/block/tap outcomes cannot borrow the precision Counter route"));
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"move\":\"%s\",\"expected_groups\":%d,\"actual_contacts\":%d,\"expected_damage\":%.4f,\"actual_damage\":%.4f,\"first_contact_source_time\":%.6f,\"strong_reaction_seen\":%s,\"strong_retreat_cm\":%.4f,\"tap_retreat_cm\":%.4f,\"stance_distance\":%.3f,\"block_retreat_cm\":%.4f,\"knockdown_peak_cm\":%.4f,\"knockdown_travel_cm\":%.4f,\"initial_falling_horizontal_speed\":%.4f,\"knockdowns\":%d,\"landings\":%d,\"get_ups\":%d,\"natural_finishes\":%d,\"defense_root_cancelled\":%s}"),
        Names[Step], *Move->GetName(), AdditionalExpectedHits, Attack->ContactCount, AdditionalExpectedDamage,
        Damage, AdditionalContactSourceTime, bStrongReactionObserved ? TEXT("true") : TEXT("false"), MaximumStrongRetreat, MaximumTapRetreat,
        AdditionalFixtureDistance, MaximumBlockRetreat, MaximumKnockdownHeight, MaximumKnockdownTravel, KnockdownInitialHorizontalSpeed,
        Feedback->KnockdownCount - BaselineKnockdowns, Feedback->KnockdownLandingCount - BaselineKnockdownLandings,
        Feedback->KnockdownGetUpCount - BaselineKnockdownGetUps, Feedback->KnockdownFinishedCount - BaselineKnockdownFinished,
        bAdditionalRootCancelled ? TEXT("true") : TEXT("false")));
    if (Move->GroundImpactEffect)
    {
        const int32 ExpectedGround = Move->GroundImpactDamageRadius > 0.f ? 1 : (Step == AdditionalMoveTap || Step == AdditionalMovePrecision) ? 0 : 1;
        Check(Attack->GroundImpactCount == ExpectedGround,
            FString::Printf(TEXT("Physical fist impact fires exactly once, including the defendable radial contact: %d/%d"), Attack->GroundImpactCount, ExpectedGround));
        if (ExpectedGround)
            Check(Attack->LastGroundImpactSourceTime >= 1.23f && Attack->LastGroundImpactSourceTime <= 1.43f && FMath::Abs(Attack->LastGroundImpactPoint.Z-GroundOrigin.Z) <= 3.f,
                TEXT("Slam presentation uses the authored landing beat and the physical floor"));
    }
    if ((Step == AdditionalMovePrecision && !Move->ImpactReactionMontage && !Move->bKnocksPlayerDown)
        || (Step == AdditionalMoveWall && Move->BlockRecoilDistance <= 0.f)
        || Step == AdditionalMoveKnockdownCleanup
        || (Step == AdditionalMoveImmune && !Move->bKnocksPlayerDown))
    {
        ++AdditionalMoveIndex;
        EnterStep(AdditionalMoveDamage);
    }
    else EnterStep(Step + 1);
}

FVector ASamuraiEnemyValidationDriver::ExtractExpectedRootTravel(const USamuraiEnemyMove* Move, float SourceTime) const
{
    if (!Move || !Move->Montage) return FVector::ZeroVector;
    const FTransform Root = Move->Montage->ExtractRootMotionFromTrackRange(0.f,
        FMath::Clamp(SourceTime, 0.f, Move->Montage->GetPlayLength()), FAnimExtractContext());
    // Extracted track coordinates are mesh-local, while the fixture's X is the
    // actor's forward axis. Boris's authored mesh yaw is -90 degrees.
    return RootMeshRotation.RotateVector(Root.GetTranslation());
}

FTransform ASamuraiEnemyValidationDriver::ObserveRootConversion(const FTransform& LocalRootMotion,
    UCharacterMovementComponent* Movement, float DeltaSeconds)
{
    // UE5.8 CMC calls this immediately before Mesh::ConvertLocalRootMotionToWorld
    // (CharacterMovementComponent.cpp:2098,2962). Observe the exact conversion
    // heading, but derive translation independently from the authored track.
    // The delegate input is returned untouched; it is never the expected path.
    if (!Enemy.IsValid() || Movement != Enemy->GetCharacterMovement() || !Moves.IsValidIndex(RootMoveIndex))
        return LocalRootMotion;
    USamuraiEnemyMove* Move = Moves[RootMoveIndex];
    UAnimInstance* Anim = Enemy->GetMesh()->GetAnimInstance();
    const FAnimMontageInstance* Instance = Anim ? Anim->GetMontageInstanceForID(RootMotionInstanceId) : nullptr;
    if (!Instance || Instance->IsRootMotionDisabled()) return LocalRootMotion;
    const float Source = FMath::Max(RootHeadingSourceTime, Instance->GetPosition());
    const FVector TrackDelta = Move->Montage->ExtractRootMotionFromTrackRange(RootHeadingSourceTime, Source,
        FAnimExtractContext()).GetTranslation() * MoveExpectedRootScale;
    RootHeadingIntegratedWorld += Enemy->GetMesh()->GetComponentQuat().RotateVector(TrackDelta);
    RootHeadingSourceTime = Source;
    const float Heading = FMath::Abs(FMath::FindDeltaAngleDegrees(RootActorRotation.Rotator().Yaw, Enemy->GetActorRotation().Yaw));
    RootMaximumHeadingDegrees = FMath::Max(RootMaximumHeadingDegrees, Heading);
    ++RootHeadingSamples;
    if (Move->bScaleRootMotionToTarget && (RootHeadingSamples <= 3 || RootHeadingSamples % 10 == 0))
    {
        const FVector Integrated = RootActorRotation.UnrotateVector(RootHeadingIntegratedWorld);
        const FVector Raw = ExtractExpectedRootTravel(Move, Source) * MoveExpectedRootScale;
        Events.Add(FString::Printf(TEXT("{\"stage\":\"root_heading_sample\",\"scenario\":\"%s\",\"move\":\"%s\",\"source\":%.6f,\"cmc_delta_seconds\":%.6f,\"actor_yaw\":%.6f,\"integrated_xy\":[%.4f,%.4f],\"raw_xy\":[%.4f,%.4f]}"),
            SamuraiEnemyValidation::Names[Step], *Move->GetName(), Source, DeltaSeconds, Enemy->GetActorRotation().Yaw,
            Integrated.X, Integrated.Y, Raw.X, Raw.Y));
    }
    return LocalRootMotion;
}

void ASamuraiEnemyValidationDriver::AdvanceRootMotionScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiEnemyMove* Move = Moves[RootMoveIndex];
    USamuraiEnemyAttackComponent* Attack = Enemy->Attacks;
    UAnimInstance* Anim = Enemy->GetMesh()->GetAnimInstance();
    const float Length = Move->Montage->GetPlayLength();
    const float Rate = FMath::Max(.01f, Move->PlayRate * Move->Montage->RateScale);
    if (Substep == 0)
    {
        RootActorOrigin = Enemy->GetActorLocation();
        RootActorRotation = Enemy->GetActorQuat();
        RootCompletedBaseline = Attack->CompletedAttackCount;
        Check(Move->bUsesAuthoredRootMotion && Move->Montage->HasRootMotion()
            && Anim && Anim->RootMotionMode == ERootMotionMode::RootMotionFromMontagesOnly,
            FString::Printf(TEXT("%s actually enables extracted montage root motion with montage-only ownership"), *Move->GetName()));
        const FVector End = ExtractExpectedRootTravel(Move, Length);
        Check(!End.ContainsNaN() && FMath::Abs(End.Z) <= .05f
            && FMath::IsFinite(Move->RootMotionMinForward) && FMath::IsFinite(Move->RootMotionMaxForward)
            && FMath::IsFinite(Move->RootMotionEndForward) && FMath::IsFinite(Move->RootMotionForwardAtFirstHit)
            && FMath::Abs(End.X - Move->RootMotionEndForward) <= 1.f,
            TEXT("Flattened montage independently extracts finite horizontal motion and matches the cached end-forward measurement"));
        Check(!Enemy->bAIEnabled && !Enemy->GetCharacterMovement()->IsFalling()
            && FVector::Dist2D(Player->GetActorLocation(), Enemy->GetActorLocation()) > 1000.f,
            TEXT("Root-motion isolation uses a grounded AI-disabled actor and a distant real target"));
        // A non-default inherited scale proves that cleanup restores ownership,
        // rather than merely hard-resetting every finished attack to one.
        if (Move->bScaleRootMotionToTarget) Enemy->SetAnimRootMotionTranslationScale(.87f);
        // Independently verify the authored track without its intentional live
        // target correction. Real tracking, commitment and collision cleanup
        // are exercised against a moving player in the rendered impact suite.
        RootFixtureMove = DuplicateObject<USamuraiEnemyMove>(Move, this);
        RootFixtureMove->bTrackAerialTarget = false;
        if (!StartMove(RootFixtureMove)) return;
        if (const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Move->Montage))
            RootMotionInstanceId = Instance->GetInstanceID();
        // Do not replace an existing production modifier, e.g. Motion Warping.
        // This isolated actor currently has none; failure is explicit if that changes.
        Check(!Enemy->GetCharacterMovement()->ProcessRootMotionPreConvertToWorld.IsBound(),
            TEXT("Independent root-heading observer does not overwrite a production root-motion modifier"));
        if (Enemy->GetCharacterMovement()->ProcessRootMotionPreConvertToWorld.IsBound()) { Finish(); return; }
        Enemy->GetCharacterMovement()->ProcessRootMotionPreConvertToWorld.BindUObject(this,
            &ASamuraiEnemyValidationDriver::ObserveRootConversion);
        return;
    }

    const FVector Actual = RootActorRotation.UnrotateVector(Enemy->GetActorLocation() - RootActorOrigin);
    bRootFinite &= !Actual.ContainsNaN() && !Enemy->GetCharacterMovement()->Velocity.ContainsNaN();
    bRootStayedWalking &= (Move->bUsesVerticalRootMotion || Enemy->GetCharacterMovement()->IsMovingOnGround()) && !Enemy->AirborneReaction->IsAirborne();
    RootMaximumHeight = FMath::Max(RootMaximumHeight, static_cast<float>(Actual.Z));
    RootActualPeak = FMath::Max(RootActualPeak, static_cast<float>(Actual.Size2D()));
    RootMaximumForward = FMath::Max(RootMaximumForward, static_cast<float>(Actual.X));
    FAnimMontageInstance* Instance = Anim ? Anim->GetMontageInstanceForID(RootMotionInstanceId) : nullptr;
    if (Instance && (Step != RootMotionCancel || Substep == 1))
    {
        const float Source = Instance->GetPosition();
        const FVector Expected = RootActorRotation.UnrotateVector(RootHeadingIntegratedWorld);
        const FVector RawExpected = ExtractExpectedRootTravel(Move, Source) * MoveExpectedRootScale;
        RootMaximumRawError = FMath::Max(RootMaximumRawError, static_cast<float>(FVector::Dist2D(Actual, RawExpected)));
        bRootFinite &= !Expected.ContainsNaN() && FMath::IsFinite(Source) && Source + .0001f >= RootLastSourceTime;
        RootMaximumStep = FMath::Max(RootMaximumStep, static_cast<float>(FVector::Dist2D(Expected, RootPreviousExpected)));
        // The character movement tick may consume the preceding animation
        // interval. Accept that one-frame alignment, never a stationary actor.
        const float Error = FMath::Min(FVector::Dist2D(Actual, Expected), FVector::Dist2D(Actual, RootPreviousExpected));
        if (Move->bUsesVerticalRootMotion && Step == RootMotionTravel && Enemy->GetCharacterMovement()->IsFlying())
            RootMaximumHeightError = FMath::Max(RootMaximumHeightError,
                static_cast<float>(FMath::Min(FMath::Abs(Actual.Z - Expected.Z), FMath::Abs(Actual.Z - RootPreviousExpected.Z))));
        RootMaximumError = FMath::Max(RootMaximumError, Error);
        RootExpectedPeak = FMath::Max(RootExpectedPeak, static_cast<float>(Expected.Size2D()));
        RootPreviousExpected = RootLastExpected = Expected;
        RootLastSourceTime = Source;
        ++RootSamples;
    }
    if (Step == RootMotionWall)
        bRootStayedOutsideWall &= Enemy->GetActorLocation().X + Enemy->GetCapsuleComponent()->GetScaledCapsuleRadius()
            <= Wall->GetComponentLocation().X - Wall->GetScaledBoxExtent().X + .75f;

    float CancelSource = Length * .35f;
    if (Move->bScaleRootMotionToTarget)
        for (const FAnimNotifyEvent& Event : Move->Montage->Notifies)
            if (Cast<USamuraiEnemyHitWindow>(Event.NotifyStateClass.Get()))
                CancelSource = FMath::Min(CancelSource, Event.GetTriggerTime() * .5f);
    if (Step == RootMotionCancel && Substep == 1 && RootLastSourceTime >= CancelSource)
    {
        Check(Instance && Attack->IsAttacking() && Attack->CompletedAttackCount == RootCompletedBaseline,
            TEXT("Cancellation occurs during the genuine root-motion attack, before natural completion"));
        RootCancelOrigin = Enemy->GetActorLocation();
        RootCancelAt = StepElapsed;
        Attack->CancelAttack();
        Check(Instance && Instance->IsRootMotionDisabled() && !Attack->IsAttacking()
            && !Attack->IsPrecisionParryWindowOpen() && !Attack->IsTapParryWindowOpen(),
            TEXT("Cancel synchronously disables outgoing montage root motion and both contact leases"));
        if (Move->bScaleRootMotionToTarget)
        {
            Check(FMath::IsNearlyEqual(Enemy->GetAnimRootMotionTranslationScale(), MovePreviousRootScale, .0001f),
                TEXT("Mid-flight cancellation restores the inherited non-default root scale synchronously"));
            const int32 EndCount = Attack->AttackEndCount;
            Attack->CancelAttack();
            Check(Attack->AttackEndCount == EndCount
                && FMath::IsNearlyEqual(Enemy->GetAnimRootMotionTranslationScale(), MovePreviousRootScale, .0001f),
                TEXT("Repeated pounce cleanup neither reapplies travel scaling nor produces a second end"));
        }
        Substep = 2;
    }
    else if (Step == RootMotionCancel && Substep == 2 && StepElapsed - RootCancelAt >= .25f)
    {
        // Walking may briefly brake its final velocity. The remainder of the
        // cancelled authored trajectory must not resume after this settle.
        RootCancelSettledOrigin = Enemy->GetActorLocation();
        Substep = 3;
    }
    else if (Step == RootMotionCancel && Substep == 3)
        RootCancelDrift = FMath::Max(RootCancelDrift, static_cast<float>(FVector::Dist2D(Enemy->GetActorLocation(), RootCancelSettledOrigin)));

    if (StepElapsed - ActionStartedAt < Length / Rate + .65f) return;
    const FString Label = FString::Printf(TEXT("%s %s"), *Move->GetName(), Names[Step]);
    Check(bRootFinite && bRootStayedWalking && !Actual.ContainsNaN() && Enemy->GetCharacterMovement()->IsMovingOnGround(),
        Label + TEXT(" keeps the capsule finite and returns grounded; horizontal moves remain Walking throughout"));
    if (Move->bUsesVerticalRootMotion)
    {
        if (Move->GroundImpactEffect)
            Check(Attack->GroundImpactCount == (Step == RootMotionCancel ? 0 : 1),
                TEXT("A missed slam still hits the floor once; midair cancellation suppresses all delayed ground presentation"));
        Check(RootMaximumHeight >= 200.f && FMath::Abs(Actual.Z) <= 5.f
            && (Step != RootMotionTravel || RootMaximumHeightError <= 5.f),
            FString::Printf(TEXT("Ultimate capsule genuinely rises and lands; peak %.2f cm, root Z error %.3f cm, final Z %.3f cm"),
                RootMaximumHeight, RootMaximumHeightError, Actual.Z));
        Check(!Enemy->GetCharacterMovement()->IsFlying(), TEXT("Vertical montage movement ownership is released after completion/cancellation"));
    }
    Check(Attack->ContactCount == 0 && Attack->ConfirmedHitCount == 0 && Player->CombatAttributes->GetHealth() == 100.f,
        Label + TEXT(" produces no false damage or contact against the distant target"));
    if (Step == RootMotionCancel)
    {
        Check(Substep == 3 && RootSamples > 2 && RootCancelDrift <= .5f
            && !Attack->IsAttacking() && Attack->CompletedAttackCount == RootCompletedBaseline,
            Label + TEXT(" stays stopped after braking and never counts the cancelled attack as naturally completed"));
    }
    else
    {
        Check(RootSamples > 5 && RootExpectedPeak > 1.f && RootActualPeak > 1.f,
            Label + TEXT(" advances the real collision capsule through a meaningful authored root trajectory"));
        Check(!Attack->IsAttacking() && Attack->CompletedAttackCount == RootCompletedBaseline + 1,
            Label + TEXT(" counts one natural completion exactly once across blend-out and ended callbacks"));
        if (Step == RootMotionTravel)
        {
            const float EndError = FVector::Dist2D(Actual, RootActorRotation.UnrotateVector(RootHeadingIntegratedWorld));
            Check(RootHeadingSamples > 5 && RootHeadingSourceTime >= Length - Rate * GetWorld()->GetDeltaSeconds() - .001f
                && RootMaximumError <= 5.f && EndError <= 5.f + RootMaximumStep,
                FString::Printf(TEXT("%s actual XY follows independently extracted track motion: max error %.3f cm, end error %.3f cm"),
                    *Move->GetName(), RootMaximumError, EndError));
            Check(RootActualPeak >= RootExpectedPeak * .70f,
                Label + TEXT(" cannot pass by playing the moving mesh over a stationary capsule"));
        }
        else
            Check(bRootStayedOutsideWall && RootMaximumForward <= RootWallClearance + .75f
                && RootMaximumForward > .25f,
                Label + TEXT(" is physically blocked by the wall without capsule penetration"));
    }
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"move\":\"%s\",\"root_samples\":%d,\"source_time\":%.6f,\"actual_xy\":[%.4f,%.4f],\"expected_xy\":[%.4f,%.4f],\"actual_peak_cm\":%.4f,\"expected_peak_cm\":%.4f,\"max_track_error_cm\":%.4f,\"max_track_step_cm\":%.4f,\"completed_delta\":%d,\"walking\":%s,\"cancel_settled_drift_cm\":%.4f,\"wall_clearance_cm\":%.4f,\"wall_max_forward_cm\":%.4f,\"wall_not_penetrated\":%s}"),
        Names[Step], *Move->GetName(), RootSamples, RootLastSourceTime, Actual.X, Actual.Y,
        RootLastExpected.X, RootLastExpected.Y, RootActualPeak, RootExpectedPeak, RootMaximumError, RootMaximumStep,
        Attack->CompletedAttackCount - RootCompletedBaseline, bRootStayedWalking ? TEXT("true") : TEXT("false"),
        RootCancelDrift, RootWallClearance, RootMaximumForward, bRootStayedOutsideWall ? TEXT("true") : TEXT("false")));
    const FVector RawEnd = ExtractExpectedRootTravel(Move, Length) * MoveExpectedRootScale;
    Events.Add(FString::Printf(TEXT("{\"stage\":\"root_heading_summary\",\"scenario\":\"%s\",\"move\":\"%s\",\"conversion_samples\":%d,\"source_time\":%.6f,\"maximum_heading_degrees\":%.6f,\"maximum_raw_track_error_cm\":%.4f,\"raw_end_error_cm\":%.4f,\"raw_end_xy\":[%.4f,%.4f],\"observer_changes_root_motion\":false}"),
        Names[Step], *Move->GetName(), RootHeadingSamples, RootHeadingSourceTime, RootMaximumHeadingDegrees,
        RootMaximumRawError, FVector::Dist2D(Actual, RawEnd), RawEnd.X, RawEnd.Y));
    Enemy->GetCharacterMovement()->ProcessRootMotionPreConvertToWorld.Unbind();
    if (Step == RootMotionTravel) EnterStep(RootMotionCancel);
    else if (Step == RootMotionCancel) { ++RootMoveIndex; EnterStep(RootMotionTravel); }
    else EnterStep(ExecutionPhases);
}

void ASamuraiEnemyValidationDriver::ObserveExecutionBlendOut(UAnimMontage* Montage, bool bInterrupted)
{
    if (Montage != ExecutionObservedMontage) return;
    ++ExecutionBlendEvents;
    ExecutionBlendAt = GetWorld()->GetTimeSeconds();
}

void ASamuraiEnemyValidationDriver::ObserveExecutionEnded(UAnimMontage* Montage, bool bInterrupted)
{
    if (Montage != ExecutionObservedMontage) return;
    ++ExecutionEndEvents;
    ExecutionInterruptedEnds += bInterrupted ? 1 : 0;
    bExecutionNaturalEnd = !bInterrupted;
    ExecutionEndedAt = GetWorld()->GetTimeSeconds();
}

void ASamuraiEnemyValidationDriver::AdvanceExecutionScenario()
{
    using namespace SamuraiEnemyValidation;
    USamuraiEnemyMove* Move = Step == ExecutionPhases ? Moves[ExecutionMoveIndex].Get() : EarlyBlendMove.Get();
    USamuraiEnemyAttackComponent* Attack = Enemy->Attacks;
    UAnimInstance* Anim = Enemy->GetMesh()->GetAnimInstance();
    const double Now = GetWorld()->GetTimeSeconds();
    if (Substep == 0)
    {
        ExecutionObservedMontage = Move->Montage;
        ExecutionEndBaseline = Attack->AttackEndCount;
        ExecutionCompletedBaseline = Attack->CompletedAttackCount;
        // These multicast observations do not replace the component's own
        // per-instance delegates and are independent of its end diagnostics.
        Anim->OnMontageBlendingOut.AddDynamic(this, &ASamuraiEnemyValidationDriver::ObserveExecutionBlendOut);
        Anim->OnMontageEnded.AddDynamic(this, &ASamuraiEnemyValidationDriver::ObserveExecutionEnded);
        for (const FAnimNotifyEvent& Event : Move->Montage->Notifies)
            if (Cast<USamuraiEnemyHitWindow>(Event.NotifyStateClass.Get()))
                ExecutionHitIntervals.AddUnique(FVector2D(Event.GetTriggerTime(), Event.GetEndTriggerTime()));
        ExecutionHitIntervals.Sort([](const FVector2D& A, const FVector2D& B) { return A.X < B.X; });
        Check(!ExecutionHitIntervals.IsEmpty(), TEXT("Execution oracle reads the authored hit notify intervals independently"));
        if (!StartMove(Move)) return;
        ExecutionSerial = Attack->AttackSerial;
        return;
    }

    const float Source = Attack->GetSourceTime();
    if (Attack->IsAttacking())
    {
        ++ExecutionPhaseSamples;
        const float PreviousSource = ExecutionPreviousSource;
        const float MontageEnd = Move->Montage->GetPlayLength();
        // UE5.8 AnimMontage.cpp clamps a finished, non-looping final section to
        // End - KINDA_SMALL_NUMBER/2. A preceding float timestep can be closer
        // to End (LowGrab at 60Hz: 1.0499997 -> 1.0499500). Permit only that
        // endpoint clamp, not arbitrary backwards playback or phase tolerance.
        const bool bEndClamp = Source < PreviousSource && PreviousSource - Source <= KINDA_SMALL_NUMBER
            && FMath::Abs(Source - MontageEnd) <= KINDA_SMALL_NUMBER
            && FMath::Abs(PreviousSource - MontageEnd) <= KINDA_SMALL_NUMBER;
        ExecutionEndClampSamples += bEndClamp ? 1 : 0;
        const bool bClockCorrect = (Source >= PreviousSource || bEndClamp) && Attack->AttackSerial == ExecutionSerial;
        bExecutionPhasesCorrect &= bClockCorrect;
        ExecutionPreviousSource = Source;
        ESamuraiEnemyAttackPhase Expected = ESamuraiEnemyAttackPhase::Recovery;
        if (ExecutionBlendEvents == 0 && !ExecutionHitIntervals.IsEmpty())
        {
            // Walk the authored ordered intervals, including the actual gap
            // between DoubleClaw's two blows. No montage clock is set by tests.
            Expected = ESamuraiEnemyAttackPhase::Windup;
            for (const FVector2D& Interval : ExecutionHitIntervals)
            {
                if (Source < Interval.X) break;
                Expected = Source < Interval.Y ? ESamuraiEnemyAttackPhase::Active : ESamuraiEnemyAttackPhase::Link;
                if (Expected == ESamuraiEnemyAttackPhase::Active) break;
            }
            if (Source >= ExecutionHitIntervals.Last().Y) Expected = ESamuraiEnemyAttackPhase::Recovery;
        }
        const ESamuraiEnemyAttackPhase ActualPhase = Attack->GetAttackPhase();
        if (ActualPhase == ESamuraiEnemyAttackPhase::Recovery)
            ExecutionMaximumRecoverySource = FMath::Max(ExecutionMaximumRecoverySource, Source);
        bExecutionPhasesCorrect &= ActualPhase == Expected;
        if ((!bClockCorrect || ActualPhase != Expected || bEndClamp) && ExecutionDiagnosticSamples++ < 8)
            Events.Add(FString::Printf(TEXT("{\"stage\":\"execution_sample_diagnostic\",\"move\":\"%s\",\"source\":%.9f,\"previous_source\":%.9f,\"montage_end\":%.9f,\"expected_phase\":%d,\"actual_phase\":%d,\"blend_events\":%d,\"expected_serial\":%d,\"actual_serial\":%d,\"allowed_end_clamp\":%s}"),
                *Move->GetName(), Source, PreviousSource, MontageEnd, static_cast<int32>(Expected), static_cast<int32>(ActualPhase),
                ExecutionBlendEvents, ExecutionSerial, Attack->AttackSerial, bEndClamp ? TEXT("true") : TEXT("false")));
        ExecutionPhaseMask |= 1 << static_cast<uint8>(Expected);
    }

    if (Step == ExecutionCancel)
    {
        if (Substep == 1 && Source >= .25f)
        {
            Attack->CancelAttack(ESamuraiEnemyAttackEndReason::Interrupted);
            Check(Attack->AttackEndCount == ExecutionEndBaseline + 1
                && Attack->LastEndReason == ESamuraiEnemyAttackEndReason::Interrupted
                && Attack->LastEndedAttackSerial == ExecutionSerial && Attack->LastEndedMove == Move,
                TEXT("Explicit interruption records the owned move/serial and exactly one Interrupted result synchronously"));
            const double EndAt = Attack->LastAttackEndedAt;
            Attack->CancelAttack(ESamuraiEnemyAttackEndReason::OwnerUnavailable);
            Check(Attack->AttackEndCount == ExecutionEndBaseline + 1
                && Attack->LastEndReason == ESamuraiEnemyAttackEndReason::Interrupted && Attack->LastAttackEndedAt == EndAt,
                TEXT("Repeated cleanup cannot replace the first cancellation reason, timestamp or end count"));
            Check(!Attack->IsAttacking() && Attack->GetAttackPhase() == ESamuraiEnemyAttackPhase::None
                && !Attack->IsHitWindowOpen() && !Attack->IsPrecisionParryWindowOpen() && !Attack->IsTapParryWindowOpen(),
                TEXT("Cancellation closes execution and every hit/parry lease immediately"));
            Substep = 2;
        }
        if (StepElapsed - ActionStartedAt < Move->Montage->GetPlayLength() + .6f) return;
        Check(Substep == 2 && ExecutionEndEvents == 1 && ExecutionInterruptedEnds == 1
            && Attack->AttackEndCount == ExecutionEndBaseline + 1 && Attack->CompletedAttackCount == ExecutionCompletedBaseline,
            TEXT("The later interrupted montage-ended callback cannot count cancellation a second time or as natural completion"));
        Check(!Enemy->IsBusy() && !Enemy->IsInAttackRecovery() && Attack->GetCurrentMove() == nullptr,
            TEXT("An interrupted move does not borrow its authored natural-finish extra recovery"));
    }
    else
    {
        if (ExecutionBlendEvents > 0 && ExecutionEndEvents == 0)
        {
            ++ExecutionBlendSamples;
            bExecutionLeasePreserved &= Attack->IsAttacking() && Enemy->IsBusy()
                && Attack->GetAttackPhase() == ESamuraiEnemyAttackPhase::Recovery
                && Attack->AttackEndCount == ExecutionEndBaseline && Attack->CompletedAttackCount == ExecutionCompletedBaseline;
            if (Step == ExecutionBlendBoundary)
            {
                const bool bUnexpectedStart = Enemy->TryStartMove(Moves[1], Player.Get());
                bExecutionLeasePreserved &= !bUnexpectedStart;
                if (bUnexpectedStart)
                { Check(false, TEXT("Early blend-out cannot admit a replacement attack before the actual ended event")); Finish(); return; }
            }
        }
        if (ExecutionEndEvents == 0) return;
        if (Step == ExecutionBlendBoundary && Now < ExecutionEndedAt + Move->PostAttackRecoverySeconds - .0001)
        {
            ++ExecutionRecoverySamples;
            bExecutionRecoveryPreserved &= Enemy->IsBusy() && Enemy->IsInAttackRecovery()
                && Enemy->AttackRecoveryUntil >= ExecutionEndedAt + Move->PostAttackRecoverySeconds - .0001;
            const bool bUnexpectedStart = Enemy->TryStartMove(Moves[1], Player.Get());
            bExecutionRecoveryPreserved &= !bUnexpectedStart;
            if (bUnexpectedStart)
            { Check(false, TEXT("Authored extra recovery cannot admit a replacement attack before its deadline")); Finish(); return; }
            return;
        }
        const float Settle = Step == ExecutionBlendBoundary ? Move->PostAttackRecoverySeconds + .12f : .12f;
        if (Now < ExecutionEndedAt + Settle) return;
        Check(ExecutionEndEvents == 1 && bExecutionNaturalEnd && ExecutionInterruptedEnds == 0
            && Attack->AttackEndCount == ExecutionEndBaseline + 1 && Attack->CompletedAttackCount == ExecutionCompletedBaseline + 1
            && Attack->LastEndReason == ESamuraiEnemyAttackEndReason::Completed
            && Attack->LastEndedAttackSerial == ExecutionSerial && Attack->LastEndedMove == Move
            && FMath::Abs(Attack->LastAttackEndedAt - ExecutionEndedAt) < .0001,
            FString::Printf(TEXT("%s completion matches the independent engine Ended event exactly once, with its move and serial"), *Move->GetName()));
        Check(ExecutionPhaseSamples > 5 && bExecutionPhasesCorrect && bExecutionLeasePreserved,
            FString::Printf(TEXT("%s phases follow the real source clock and preserve execution until genuine Ended"), *Move->GetName()));
        if (Step == ExecutionPhases)
        {
            uint8 Required = (1 << static_cast<uint8>(ESamuraiEnemyAttackPhase::Windup))
                | (1 << static_cast<uint8>(ESamuraiEnemyAttackPhase::Active))
                | (1 << static_cast<uint8>(ESamuraiEnemyAttackPhase::Recovery));
            bool bHasLink = false;
            for (int32 Index = 1; Index < ExecutionHitIntervals.Num(); ++Index)
                bHasLink |= ExecutionHitIntervals[Index].X > ExecutionHitIntervals[Index - 1].Y + .05f;
            if (bHasLink) Required |= 1 << static_cast<uint8>(ESamuraiEnemyAttackPhase::Link);
            Check((ExecutionPhaseMask & Required) == Required,
                FString::Printf(TEXT("%s actually visits every authored execution phase, including Link only where a real inter-hit gap exists"), *Move->GetName()));
            const float SourceFrame = GetWorld()->GetDeltaSeconds() * Move->PlayRate * Move->Montage->RateScale;
            Check(ExecutionMaximumRecoverySource >= Move->Montage->GetPlayLength() - SourceFrame - .001f,
                FString::Printf(TEXT("%s plays its complete authored recovery tail to the genuine montage end: last recovery source %.5f / %.5f"),
                    *Move->GetName(), ExecutionMaximumRecoverySource, Move->Montage->GetPlayLength()));
        }
        else
        {
            Check(ExecutionBlendEvents == 1 && ExecutionBlendSamples >= 3 && ExecutionEndedAt - ExecutionBlendAt > .12,
                FString::Printf(TEXT("Early-blend fixture observes separate BlendOut and Ended events %.4f seconds apart"), ExecutionEndedAt - ExecutionBlendAt));
            Check(ExecutionRecoverySamples >= 3 && bExecutionRecoveryPreserved
                && !Enemy->IsBusy() && !Enemy->IsInAttackRecovery(),
                TEXT("The complete blend is followed by 0.35s extra recovery, which releases only after its own deadline"));
        }
        Check(!Attack->IsAttacking() && Attack->GetAttackPhase() == ESamuraiEnemyAttackPhase::None
            && !Attack->IsHitWindowOpen() && !Attack->IsPrecisionParryWindowOpen() && !Attack->IsTapParryWindowOpen(),
            TEXT("Natural completion closes all execution/contact queries without leaving an active move"));
    }
    Check(Attack->ContactCount == 0 && Attack->ConfirmedHitCount == 0 && Player->CombatAttributes->GetHealth() == 100.f,
        TEXT("Execution fixtures retain a distant real target and cannot manufacture contact or impact feedback"));
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"move\":\"%s\",\"phase_mask\":%d,\"phase_samples\":%d,\"phases_correct\":%s,\"blend_events\":%d,\"ended_events\":%d,\"blend_samples\":%d,\"blend_to_end_seconds\":%.6f,\"extra_recovery_samples\":%d,\"attack_end_delta\":%d,\"completed_delta\":%d,\"end_reason\":%d,\"allowed_end_clamp_samples\":%d}"),
        Names[Step], *Move->GetName(), ExecutionPhaseMask, ExecutionPhaseSamples,
        bExecutionPhasesCorrect ? TEXT("true") : TEXT("false"), ExecutionBlendEvents, ExecutionEndEvents, ExecutionBlendSamples,
        ExecutionEndedAt - ExecutionBlendAt, ExecutionRecoverySamples, Attack->AttackEndCount - ExecutionEndBaseline,
        Attack->CompletedAttackCount - ExecutionCompletedBaseline, static_cast<int32>(Attack->LastEndReason), ExecutionEndClampSamples));
    if (Step == ExecutionBlendBoundary)
    {
        Check(Enemy->TryStartMove(Moves[1], Player.Get()), TEXT("A fresh genuine attack is accepted after full montage plus extra recovery"));
        EnterStep(ExecutionCancel);
    }
    else if (Step == ExecutionPhases) { ++ExecutionMoveIndex; EnterStep(ExecutionPhases); }
    else EnterStep(Complete);
}

void ASamuraiEnemyValidationDriver::Check(bool bPass, const FString& Message)
{
    if (!bPass) ++Failures;
    const FString Safe = Message.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\""));
    Checks.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"), bPass ? TEXT("true") : TEXT("false"), *Safe));
    UE_LOG(LogTemp, Display, TEXT("Samurai ENEMY VALIDATE %s: %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Message);
}

void ASamuraiEnemyValidationDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bFinished) return;
    // Optional validation-only pacing: fixed-step NullRHI can simulate several
    // seconds before a 45ms real-time montage pause has had time to expire.
    // Let real time elapse only while an actually earned pause is active; never
    // alter gameplay clocks, contact timing, montage position or pause duration.
    const double Now = FPlatformTime::Seconds();
    if (bPaceHitPause && Player.IsValid()
        && ((Player->AttackHitPause && Player->AttackHitPause->bHitPauseActive)
            || (Player->IncomingHitFeedback && Player->IncomingHitFeedback->bHitStopActive)))
    {
        const double RealElapsed = PreviousValidationTickReal > 0. ? Now - PreviousValidationTickReal : 0.;
        const float SleepSeconds = static_cast<float>(FMath::Clamp(static_cast<double>(DeltaSeconds) - RealElapsed, 0., 1. / 30.));
        if (SleepSeconds > 0.f)
        {
            FPlatformProcess::SleepNoStats(SleepSeconds);
            HitPausePacingSeconds += SleepSeconds;
            ++HitPausePacedFrames;
        }
    }
    PreviousValidationTickReal = FPlatformTime::Seconds();
    TotalElapsed += DeltaSeconds;
    if (!bConnected)
    {
        if (!Connect() && !bFinished && TotalElapsed > 20.f) { Check(false, TEXT("Enemy fixture connects to actual default player")); Finish(); }
        return;
    }
    ++Samples;
    StepElapsed += DeltaSeconds;
    if (!Player.IsValid() || !Enemy.IsValid() || StepElapsed > 18.f || GetWorld()->GetRealTimeSeconds() - StepRealStart > 20.)
    {
        Check(false, FString::Printf(TEXT("Scenario timeout/lost actor: %s, substep %d"), SamuraiEnemyValidation::Names[Step], Substep));
        Finish();
        return;
    }
    Advance();
}

void ASamuraiEnemyValidationDriver::Finish()
{
    if (bFinished) return;
    bFinished = true;
    int32 FPS = 60;
    FParse::Value(FCommandLine::Get(), TEXT("Samurai3CTestFPS="), FPS);
    const FString Out = FPaths::ProjectSavedDir() / TEXT("CodexEnemy");
    IFileManager::Get().MakeDirectory(*Out, true);
    const FString Json = FString::Printf(TEXT("{\"completed\":%s,\"fps\":%d,\"elapsed\":%.4f,\"samples\":%d,\"failures\":%d,\"stance_distance\":%.1f,\"input_route\":\"gameplay_action_requests\",\"hit_pause_real_pacing\":%s,\"hit_pause_paced_frames\":%d,\"hit_pause_pacing_seconds\":%.5f,\"checks\":[%s],\"events\":[%s]}"),
        Step == SamuraiEnemyValidation::Complete ? TEXT("true") : TEXT("false"), FPS, TotalElapsed, Samples, Failures,
        SamuraiEnemyValidation::MeleeDistance, bPaceHitPause ? TEXT("true") : TEXT("false"), HitPausePacedFrames,
        HitPausePacingSeconds, *FString::Join(Checks, TEXT(",")), *FString::Join(Events, TEXT(",")));
    FFileHelper::SaveStringToFile(Json, *(Out / FString::Printf(TEXT("enemy-validation-%d.json"), FPS)));
    FPlatformMisc::RequestExit(false);
}

void ASamuraiEnemyValidationDriver::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Player.IsValid() && Player->Combat)
    { Player->Combat->ReleaseAction(ESamuraiActionId::Block); Player->Combat->CancelCurrentAction(); }
    if (Enemy.IsValid())
    {
        if (Enemy->GetCharacterMovement()->ProcessRootMotionPreConvertToWorld.IsBoundToObject(this))
            Enemy->GetCharacterMovement()->ProcessRootMotionPreConvertToWorld.Unbind();
        Enemy->Destroy();
    }
    Super::EndPlay(Reason);
}
