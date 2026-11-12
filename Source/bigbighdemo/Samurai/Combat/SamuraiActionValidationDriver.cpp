#include "SamuraiActionValidationDriver.h"

#include "SamuraiActionPhaseNotify.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiCombatTags.h"
#include "SamuraiGameplayAbility.h"
#include "SamuraiHitWindowNotifyState.h"
#include "../SamuraiCharacter.h"
#include "../SamuraiCameraComponent.h"
#include "../SamuraiWeaponTraceComponent.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/ConstructorHelpers.h"

namespace SamuraiActionValidation
{
    enum EStep { Warmup, MoveCancel, BufferWins, ExpiredBuffer, NaturalRecovery, NaturalRecoveryLight2, NaturalRecoveryLight3, RepeatedPress, RateChange, PauseTimeline, ExternalStop, InvalidMarkers, Steering, DirectionalDodge, Complete };
    static const TCHAR* Names[] = { TEXT("warmup"), TEXT("move_cancel"), TEXT("buffer_wins"), TEXT("expired_buffer"), TEXT("natural_recovery"), TEXT("natural_recovery_light2"), TEXT("natural_recovery_light3"), TEXT("repeated_press"), TEXT("rate_change"), TEXT("pause_timeline"), TEXT("external_stop"), TEXT("invalid_markers"), TEXT("steering"), TEXT("directional_dodge"), TEXT("complete") };
    using EAction = ESamuraiActionId;
    using EPhase = ESamuraiActionPhase;
    static constexpr int32 AllPhases = (1 << 1) | (1 << 2) | (1 << 3);
    static FVector DodgeDirection(int32 Index)
    {
        static const FVector Directions[] = { FVector::ForwardVector, -FVector::ForwardVector, -FVector::RightVector, FVector::RightVector };
        return Directions[FMath::Clamp(Index, 0, 3)];
    }
    static FString Escape(const FString& Value) { return Value.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\"")); }
    static bool IsIdle(const ASamuraiCharacter* Pawn) { return Pawn->Combat->GetCurrentAction() == EAction::None; }
    static bool ExpectsScan(const USamuraiCombatComponent* Combat)
    {
        const USamuraiActionConfig* Config = Combat->GetActionConfig(Combat->GetCurrentAction());
        if (!Config || !Config->bScanWeapon || Combat->GetCurrentPhase() != EPhase::Active) return false;
        if (!Config->bUseMontageHitWindows) return true;
        const USamuraiGameplayAbility* Ability = Combat->GetActiveAbility();
        if (!Ability || !Ability->GetActionMontage()) return false;
        const float Position = Ability->GetMontagePosition();
        for (const FAnimNotifyEvent& Event : Ability->GetActionMontage()->Notifies)
            if (Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass) && Position >= Event.GetTriggerTime() && Position < Event.GetEndTriggerTime()) return true;
        return false;
    }
    static bool IsClean(const ASamuraiCharacter* Pawn)
    {
        const UAbilitySystemComponent* ASC = Pawn->AbilitySystem;
        return IsIdle(Pawn) && Pawn->Combat->GetCurrentPhase() == EPhase::None && !Pawn->WeaponTrace->IsSwingActive()
            && Pawn->Combat->GetBufferedAction() == EAction::None
            && !ASC->HasMatchingGameplayTag(SamuraiTags::PhaseWindup)
            && !ASC->HasMatchingGameplayTag(SamuraiTags::PhaseActive)
            && !ASC->HasMatchingGameplayTag(SamuraiTags::PhaseRecovery)
            && !ASC->HasMatchingGameplayTag(SamuraiTags::Blocking)
            && !ASC->HasMatchingGameplayTag(SamuraiTags::Invulnerable);
    }
}

ASamuraiActionValidationDriver::ASamuraiActionValidationDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    Floor = CreateDefaultSubobject<UBoxComponent>(TEXT("ActionValidationFloor"));
    SetRootComponent(Floor);
    Floor->InitBoxExtent(FVector(3000.f, 3000.f, 50.f));
    Floor->SetMobility(EComponentMobility::Movable);
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetGenerateOverlapEvents(false);
    Floor->SetCanEverAffectNavigation(false);
    VisualFloor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ActionValidationFloorVisual"));
    VisualFloor->SetupAttachment(Floor);
    VisualFloor->SetRelativeScale3D(FVector(60.f,60.f,1.f));
    VisualFloor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    VisualFloor->SetCanEverAffectNavigation(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (Cube.Succeeded()) VisualFloor->SetStaticMesh(Cube.Object);
}

bool ASamuraiActionValidationDriver::Connect()
{
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Pawn = PC ? Cast<ASamuraiCharacter>(PC->GetPawn()) : nullptr;
    if (!Pawn || !Pawn->Combat || !Pawn->Combat->Config || !Pawn->AbilitySystem || !Pawn->WeaponTrace) return false;
    Character = Pawn;
    ArenaOrigin = GetActorLocation() + FVector(0.f,0.f,50.f);
    OriginalBufferSeconds = Pawn->Combat->Config->InputBufferSeconds;
    Pawn->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    Pawn->Combat->OnActionChanged.AddDynamic(this, &ASamuraiActionValidationDriver::OnActionChanged);
    bConnected = true;
    ResetPlayer();
    return true;
}

void ASamuraiActionValidationDriver::ResetPlayer()
{
    bTrackEvents = false;
    if (PausedMontage && Character->GetMesh()->GetAnimInstance()) Character->GetMesh()->GetAnimInstance()->Montage_Resume(PausedMontage);
    PausedMontage = nullptr;
    Character->SetMovementInput(FVector2D::ZeroVector);
    // This fixture switches scenarios in PostUpdateWork, after Character::Tick
    // may already have queued the previous scenario's input for the next CMC tick.
    // Teleporting and StopMovementImmediately do not consume that pending input.
    const FVector DiscardedInput = Character->ConsumeMovementInputVector();
    if (!DiscardedInput.IsNearlyZero())
        UE_LOG(LogTemp,Display,TEXT("Samurai ACTION VALIDATE fixture reset consumed previous scenario input: %s"),*DiscardedInput.ToCompactString());
    Character->SetSprintHeld(false);
    Character->Combat->Config->InputBufferSeconds = OriginalBufferSeconds;
    Character->Combat->CancelCurrentAction();
    Character->AbilitySystem->CancelAllAbilities();
    Character->StopJumping();
    Character->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));
    Character->SetActorLocationAndRotation(ArenaOrigin + FVector(0.f,0.f,96.f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
    Character->GetCharacterMovement()->StopMovementImmediately();
    Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Character->GetCharacterMovement()->bForceNextFloorCheck = true;
    if (APlayerController* PC = Cast<APlayerController>(Character->GetController())) PC->SetControlRotation(FRotator(-12.f,0.f,0.f));
    Character->SamuraiCamera->SetFocusTarget(nullptr);
    Character->SamuraiCamera->ResetCamera();
    StepStartLocation = Character->GetActorLocation();
}

void ASamuraiActionValidationDriver::EnterStep(int32 NewStep)
{
    using namespace SamuraiActionValidation;
    ResetPlayer();
    Step = NewStep;
    StepElapsed = 0.f;
    Substep = 0;
    PhaseMask = 0;
    RecoveryStartedAt = ActiveStartedAt = -1.f;
    ActionStartedAt = GetWorld()->GetTimeSeconds();
    PreviousAction = EAction::None;
    ActionSequence.Reset();
    bNoEarlyMove = true;
    bPauseStayedStable = true;
    bSawExpiredBuffer = false;
    bSawLateRefreshedBuffer = false;
    bRateBoundaryAligned = true;
    FrozenYaw = MaximumActiveYawError = MaximumWindupYaw = 0.f;
    bTrackEvents = true;
    USamuraiCombatComponent* Combat = Character->Combat;
    if (Step >= MoveCancel && Step <= RepeatedPress)
    {
        const EAction Basic = Step == NaturalRecoveryLight2 ? EAction::Light2 : Step == NaturalRecoveryLight3 ? EAction::Light3 : EAction::Light1;
        Check(Combat->RequestAction(Basic), FString::Printf(TEXT("Basic scenario starts a real %s GAS ability"), *SamuraiCombat::ActionName(Basic).ToString()));
        if (Step == MoveCancel || Step == BufferWins || Step == ExpiredBuffer) Character->SetMovementInput(FVector2D(0.f,1.f));
        if (Step == ExpiredBuffer)
        {
            Combat->Config->InputBufferSeconds = .05f;
            Check(Combat->RequestLightAttack() && Combat->GetBufferedAction() == EAction::Light2, TEXT("An early press occupies the single combo buffer"));
        }
        if (Step == RepeatedPress)
            Check(Combat->RequestLightAttack() && Combat->GetBufferedAction() == EAction::Light2, TEXT("First press queues Light2 before the refresh test"));
    }
    else if (Step >= RateChange && Step <= Steering)
    {
        Check(Combat->RequestAction(Step == Steering ? EAction::Light1 : EAction::Skill), Step == Steering ? TEXT("Steering scenario starts an authored root-motion basic montage") : TEXT("Timeline scenario starts a real authored skill montage"));
        if (Step == RateChange && Combat->GetActiveAbility())
        {
            UAnimMontage* Montage = Combat->GetActiveAbility()->GetActionMontage();
            ExpectedSlowWindup = 0.f;
            for (const FAnimNotifyEvent& Event : Montage->Notifies)
                if (const USamuraiActionPhaseNotify* Notify = Cast<USamuraiActionPhaseNotify>(Event.Notify))
                    if (Notify->Phase == EPhase::Active) ExpectedSlowWindup = Event.GetTime() / (.65f * Montage->RateScale);
            Character->GetMesh()->GetAnimInstance()->Montage_SetPlayRate(Montage, .65f);
        }
        if (Step == Steering) Character->SetMovementInput(FVector2D(1.f,0.f));
    }
    else if (Step == DirectionalDodge)
    {
        Check(Combat->RequestAction(EAction::Dodge, DodgeDirection(DodgeIndex)), TEXT("Directional dodge activates through GAS"));
        if (USamuraiGameplayAbility* Ability = Combat->GetActiveAbility())
        {
            UAnimMontage* Montage = Ability->GetActionMontage();
            USamuraiActionConfig* Config = Combat->GetActionConfig(EAction::Dodge);
            UAnimMontage* Expected = Config ? (DodgeIndex == 0 ? Config->Montage.Get() : DodgeIndex == 1 ? Config->DodgeBackwardMontage.Get() : DodgeIndex == 2 ? Config->DodgeLeftMontage.Get() : Config->DodgeRightMontage.Get()) : nullptr;
            Check(Montage && Montage == Expected, FString::Printf(TEXT("Dodge direction %d selects its authored directional montage"), DodgeIndex));
            if (Montage) DodgeAssetPaths.Add(Montage->GetPathName());
        }
    }
    UE_LOG(LogTemp, Display, TEXT("Samurai ACTION VALIDATE stage: %s"), Names[Step]);
}

void ASamuraiActionValidationDriver::ValidateAuthoredMontages()
{
    using namespace SamuraiActionValidation;
    TArray<UAnimMontage*> Montages;
    for (const EAction Id : {EAction::Light1,EAction::Light2,EAction::Light3,EAction::Skill,EAction::Dodge,EAction::Parry,EAction::Counter})
    {
        const USamuraiActionConfig* Config = Character->Combat->GetActionConfig(Id);
        Check(Config && Config->Montage.IsValid(), FString::Printf(TEXT("%s uses a loaded saved montage asset"), *SamuraiCombat::ActionName(Id).ToString()));
        if (SamuraiCombat::IsLight(Id) || Id == EAction::Parry || Id == EAction::Counter)
            Check(Config && Config->bRequireAnimationRootMotion && Config->Montage.IsValid() && Config->Montage->HasRootMotion(),
                FString::Printf(TEXT("%s requires enabled animation Root Motion from its actual montage clip"), *SamuraiCombat::ActionName(Id).ToString()));
        if (Config) Montages.AddUnique(Config->Montage.Get());
    }
    if (const USamuraiActionConfig* Config = Character->Combat->GetActionConfig(EAction::Dodge))
    {
        Montages.AddUnique(Config->DodgeBackwardMontage.Get());
        Montages.AddUnique(Config->DodgeLeftMontage.Get());
        Montages.AddUnique(Config->DodgeRightMontage.Get());
    }
    bool bAllValid = Montages.Num() == 10;
    for (const UAnimMontage* Montage : Montages)
    {
        if (!Montage) { bAllValid = false; continue; }
        float ActiveTime = -1.f, RecoveryTime = -1.f, EndTime = -1.f;
        int32 ActiveCount = 0, RecoveryCount = 0, EndCount = 0;
        for (const FAnimNotifyEvent& Event : Montage->Notifies)
        {
            if (const USamuraiActionPhaseNotify* Notify = Cast<USamuraiActionPhaseNotify>(Event.Notify))
            {
                if (Notify->Phase == EPhase::Active) { ++ActiveCount; ActiveTime = Event.GetTime(); }
                if (Notify->Phase == EPhase::Recovery) { ++RecoveryCount; RecoveryTime = Event.GetTime(); }
                if (Notify->Phase == EPhase::None) { ++EndCount; EndTime = Event.GetTime(); }
            }
        }
        bAllValid &= ActiveCount == 1 && RecoveryCount == 1 && EndCount == 1 && ActiveTime >= 0.f && ActiveTime < RecoveryTime && RecoveryTime < EndTime && EndTime <= Montage->GetPlayLength() + .001f;
    }
    Check(bAllValid, TEXT("Three attacks, skill, parry, aerial counter and four dodge assets have one ordered Active, Recovery and End marker"));
}

void ASamuraiActionValidationDriver::Observe()
{
    using namespace SamuraiActionValidation;
    ++Samples;
    const USamuraiCombatComponent* Combat = Character->Combat;
    const EAction Action = Combat->GetCurrentAction();
    const EPhase Phase = Combat->GetCurrentPhase();
    bScanGatesValid &= Combat->IsWeaponScanning() == ExpectsScan(Combat);
    if ((Step == MoveCancel || Step == BufferWins || Step == ExpiredBuffer) && SamuraiCombat::IsLight(Action) && Phase != EPhase::Recovery)
    {
        const float AccelerationSquared = Character->GetCharacterMovement()->GetCurrentAcceleration().SizeSquared2D();
        const bool bBlockedInput = !Combat->CanMove() && AccelerationSquared < 1.f
            && Combat->GetMovementIntentMagnitude() > .5f && !Combat->GetMovementIntentDirection().IsNearlyZero();
        if (bNoEarlyMove && !bBlockedInput)
            UE_LOG(LogTemp,Warning,TEXT("Samurai ACTION VALIDATE first movement gate failure: step=%s action=%s phase=%d time=%.5f canMove=%d accelSquared=%.3f intentMagnitude=%.3f intent=%s pending=%s"),
                Names[Step],*SamuraiCombat::ActionName(Action).ToString(),static_cast<int32>(Phase),StepElapsed,Combat->CanMove(),AccelerationSquared,
                Combat->GetMovementIntentMagnitude(),*Combat->GetMovementIntentDirection().ToCompactString(),*Character->GetPendingMovementInputVector().ToCompactString());
        bNoEarlyMove &= bBlockedInput;
    }
    if (Step == Steering && Action == EAction::Light1)
    {
        const float Yaw = Character->GetActorRotation().Yaw;
        if (Phase == EPhase::Windup) MaximumWindupYaw = FMath::Max(MaximumWindupYaw, FMath::Abs(FMath::FindDeltaAngleDegrees(0.f,Yaw)));
        if (Phase == EPhase::Active || Phase == EPhase::Recovery) MaximumActiveYawError = FMath::Max(MaximumActiveYawError, FMath::Abs(FMath::FindDeltaAngleDegrees(FrozenYaw,Yaw)));
    }
}

void ASamuraiActionValidationDriver::AdvanceScenario()
{
    using namespace SamuraiActionValidation;
    USamuraiCombatComponent* Combat = Character->Combat;
    USamuraiGameplayAbility* Ability = Combat->GetActiveAbility();
    UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
    const EAction Action = Combat->GetCurrentAction();
    const EPhase Phase = Combat->GetCurrentPhase();
    const float Progress = Ability ? Ability->GetPhaseProgress() : 0.f;
    switch (Step)
    {
    case Warmup:
        if (StepElapsed > .8f)
        {
            Check(Floor->IsPhysicsStateCreated() && Character->GetCharacterMovement()->IsMovingOnGround(), TEXT("Isolated synchronous floor supports the action fixture"));
            ValidateAuthoredMontages();
            EnterStep(MoveCancel);
        }
        break;
    case MoveCancel:
    case BufferWins:
    case ExpiredBuffer:
        if (Step == BufferWins && Substep == 0 && Action == EAction::Light1 && Phase == EPhase::Active && Progress >= .65f)
        {
            Check(Combat->RequestLightAttack() && Combat->GetBufferedAction() == EAction::Light2, TEXT("Late-active combo input is buffered while movement is already held"));
            Substep = 1;
        }
        if (Step == ExpiredBuffer && Action == EAction::Light1 && Phase == EPhase::Active && Progress >= .5f)
            bSawExpiredBuffer |= Combat->GetBufferedAction() == EAction::None;
        if (Action == EAction::Move)
        {
            if (Substep < 2)
            {
                Check(bNoEarlyMove, TEXT("Basic Windup and Active reject ordinary movement acceleration while preserving held movement intent for recovery"));
                Check(RecoveryStartedAt >= 0.f && GetWorld()->GetTimeSeconds() - RecoveryStartedAt <= GetWorld()->GetDeltaSeconds() * 2.5f + .01f,
                    TEXT("Unbuffered basic Recovery yields to held movement within two simulation frames"));
                Check(!Combat->IsWeaponScanning(), TEXT("Movement cancellation closes the outgoing weapon scan"));
                const TArray<EAction> Expected = Step == BufferWins ? TArray<EAction>{EAction::Light1,EAction::Light2,EAction::Move} : TArray<EAction>{EAction::Light1,EAction::Move};
                Check(ActionSequence == Expected, Step == BufferWins ? TEXT("Buffered Light2 wins over movement; Move only starts after Light2 Recovery") : TEXT("Without a valid buffered attack, basic Recovery transitions directly to Move"));
                if (Step == ExpiredBuffer) Check(bSawExpiredBuffer, TEXT("An expired attack buffer does not prevent recovery movement cancellation"));
                Substep = 2;
                SubstepStartedAt = GetWorld()->GetTimeSeconds();
                // Measure locomotion after cancellation, excluding the attack's authored root travel.
                StepStartLocation = Character->GetActorLocation();
            }
            if (GetWorld()->GetTimeSeconds() - SubstepStartedAt > .2f)
            {
                Check(FVector::Dist2D(StepStartLocation, Character->GetActorLocation()) > 15.f, TEXT("Movement cancellation produces actual responsive capsule displacement"));
                Check(!Character->IsPlayingRootMotion()
                    && !Character->GetCharacterMovement()->CurrentRootMotion.HasActiveRootMotionSources() && !Anim->IsAnyMontagePlaying(),
                    TEXT("Recovery movement cancellation leaves no outgoing montage or root motion after its interruption blend"));
                EnterStep(Step + 1);
            }
        }
        break;
    case NaturalRecovery:
    case NaturalRecoveryLight2:
    case NaturalRecoveryLight3:
    {
        const EAction Basic = Step == NaturalRecoveryLight2 ? EAction::Light2 : Step == NaturalRecoveryLight3 ? EAction::Light3 : EAction::Light1;
        if (Phase == EPhase::Recovery && Combat->GetPhaseElapsed() > .1f && Substep == 0)
        {
            Check(Action == Basic && !Combat->IsWeaponScanning(), TEXT("With no movement or combo input, the attack remains in its authored Recovery"));
            Substep = 1;
        }
        if (IsIdle(Character.Get()) && StepElapsed > .2f)
        {
            Check(Substep == 1 && PhaseMask == AllPhases && ActionSequence == TArray<EAction>{Basic}, TEXT("No-input attack completes all three phases and returns naturally to idle"));
            const UAnimMontage* Montage = Combat->GetActionConfig(Basic)->Montage.Get();
            float EndTime = 0.f;
            if (Montage) for (const FAnimNotifyEvent& Event : Montage->Notifies)
                if (const USamuraiActionPhaseNotify* Marker = Cast<USamuraiActionPhaseNotify>(Event.Notify))
                    if (Marker->Phase == EPhase::None) EndTime = Event.GetTime();
            const FTransform LocalRoot = Montage ? Montage->ExtractRootMotionFromTrackRange(0.f,EndTime,FAnimExtractContext(0.,true)) : FTransform::Identity;
            const FVector Expected = Character->GetMesh()->ConvertLocalRootMotionToWorld(LocalRoot).GetTranslation();
            const FVector Actual = Character->GetActorLocation() - StepStartLocation;
            const float Error = FVector::Dist2D(Expected,Actual);
            Check(EndTime > 0.f && Character->MoveInput.IsNearlyZero() && Expected.Size2D() > 50.f && Actual.Size2D() > 50.f
                && Error <= FMath::Max(15.f,static_cast<float>(Expected.Size2D())*.07f),
                FString::Printf(TEXT("%s moves the real capsule without input, matching extracted root motion within 7 percent or 15cm (expected %.2f, actual %.2f, error %.2f cm)"),
                    *SamuraiCombat::ActionName(Basic).ToString(),Expected.Size2D(),Actual.Size2D(),Error));
            EnterStep(Step + 1);
        }
        break;
    }
    case RepeatedPress:
        if (Action == EAction::Light1 && Phase == EPhase::Active && Progress >= .2f && Substep == 0)
        {
            Check(Combat->GetBufferedAction() == EAction::Light2 && Combat->RequestLightAttack(), TEXT("A second real press refreshes the existing queued Light2 request"));
            Substep = 1;
        }
        if (Action == EAction::Light1 && Phase == EPhase::Active && Progress >= .75f)
            bSawLateRefreshedBuffer |= Combat->GetBufferedAction() == EAction::Light2;
        if (IsIdle(Character.Get()) && StepElapsed > .2f)
        {
            Check(bSawLateRefreshedBuffer && ActionSequence == TArray<EAction>{EAction::Light1,EAction::Light2}, TEXT("Refreshed buffer survives to recovery and is still consumed exactly once"));
            EnterStep(RateChange);
        }
        break;
    case RateChange:
        if (Action == EAction::Skill && Phase == EPhase::Active && Progress >= .25f && Substep == 0)
        {
            Check(ExpectedSlowWindup > 0.f && FMath::Abs(ActiveStartedAt - ActionStartedAt - ExpectedSlowWindup) < GetWorld()->GetDeltaSeconds() * 2.f + .02f,
                TEXT("Slowed montage Windup reaches the authored Active marker at its rate-adjusted time"));
            Anim->Montage_SetPlayRate(Ability->GetActionMontage(), 1.8f);
            Substep = 1;
        }
        if (IsIdle(Character.Get()) && StepElapsed > .2f)
        {
            Check(Substep == 1 && bRateBoundaryAligned && PhaseMask == AllPhases, TEXT("Mid-action play-rate changes preserve phases at their authored montage marker positions"));
            EnterStep(PauseTimeline);
        }
        break;
    case PauseTimeline:
        if (Substep == 0 && Action == EAction::Skill && Phase == EPhase::Windup && Progress >= .2f)
        {
            PausedMontage = Ability->GetActionMontage();
            PausedPosition = Ability->GetMontagePosition();
            PausedProgress = Progress;
            Anim->Montage_Pause(PausedMontage);
            SubstepStartedAt = GetWorld()->GetTimeSeconds();
            Substep = 1;
        }
        else if (Substep == 1)
        {
            bPauseStayedStable &= Action == EAction::Skill && Phase == EPhase::Windup && Ability && FMath::IsNearlyEqual(Ability->GetMontagePosition(),PausedPosition,.001f) && FMath::IsNearlyEqual(Progress,PausedProgress,.001f) && !Combat->IsWeaponScanning();
            if (GetWorld()->GetTimeSeconds() - SubstepStartedAt > .7f)
            {
                Check(bPauseStayedStable, TEXT("Pausing the montage freezes Windup position/progress and never starts a timer-driven hit window"));
                Anim->Montage_Resume(PausedMontage);
                PausedMontage = nullptr;
                Substep = 2;
            }
        }
        else if (Substep == 2 && Action == EAction::Skill && Phase == EPhase::Active && Progress >= .2f)
        {
            PausedMontage = Ability->GetActionMontage();
            PausedPosition = Ability->GetMontagePosition();
            PausedProgress = Progress;
            bPausedScanState = Combat->IsWeaponScanning();
            Anim->Montage_Pause(PausedMontage);
            SubstepStartedAt = GetWorld()->GetTimeSeconds();
            bPauseStayedStable = true;
            Substep = 3;
        }
        else if (Substep == 3)
        {
            bPauseStayedStable &= Action == EAction::Skill && Phase == EPhase::Active && Ability && FMath::IsNearlyEqual(Ability->GetMontagePosition(),PausedPosition,.001f) && FMath::IsNearlyEqual(Progress,PausedProgress,.001f) && Combat->IsWeaponScanning() == bPausedScanState;
            if (GetWorld()->GetTimeSeconds() - SubstepStartedAt > .65f)
            {
                Check(bPauseStayedStable, TEXT("A paused Active segment remains aligned to the frozen animation instead of expiring independently"));
                Anim->Montage_Resume(PausedMontage);
                PausedMontage = nullptr;
                Substep = 4;
            }
        }
        else if (Substep == 4 && IsIdle(Character.Get()))
        {
            Check(PhaseMask == AllPhases && IsClean(Character.Get()), TEXT("Resuming the montage completes Recovery and clears all action resources"));
            EnterStep(ExternalStop);
        }
        break;
    case ExternalStop:
        if (Substep == 0 && Action == EAction::Skill && Phase == EPhase::Active && Progress >= .2f)
        {
            Anim->Montage_Stop(.08f, Ability->GetActionMontage());
            Check(IsClean(Character.Get()), TEXT("External montage interruption immediately cancels the ability and shuts its hit window"));
            Check(Combat->RequestAction(EAction::Light1), TEXT("A fresh basic attack can start immediately after external interruption"));
            Substep = 1;
        }
        else if (Substep == 1 && IsIdle(Character.Get()) && StepElapsed > 1.f)
        {
            Check(ActionSequence == TArray<EAction>{EAction::Skill,EAction::Light1} && IsClean(Character.Get()), TEXT("Outgoing montage end callbacks do not cancel or resurrect the next ability"));
            SubstepStartedAt = GetWorld()->GetTimeSeconds();
            Substep = 2;
        }
        else if (Substep == 2 && GetWorld()->GetTimeSeconds() - SubstepStartedAt > 1.f)
        {
            Check(IsClean(Character.Get()), TEXT("No stale phase callback revives the interrupted action after both montages have ended"));
            EnterStep(InvalidMarkers);
        }
        break;
    case InvalidMarkers:
        if (Substep == 0 && Action == EAction::Skill && Phase == EPhase::Active && Combat->IsWeaponScanning())
        {
            USamuraiActionConfig* Dodge = Combat->GetActionConfig(EAction::Dodge);
            if (!Dodge || !Dodge->Montage.IsValid()) { Check(false,TEXT("Invalid-marker scenario has a valid source dodge montage to duplicate")); Finish(); return; }
            const TSoftObjectPtr<UAnimMontage> SavedMontage = Dodge->Montage;
            InvalidMontage = DuplicateObject<UAnimMontage>(SavedMontage.Get(), this);
            InvalidMontage->Notifies.RemoveAll([](const FAnimNotifyEvent& Event)
            {
                const USamuraiActionPhaseNotify* Notify = Cast<USamuraiActionPhaseNotify>(Event.Notify);
                return Notify && Notify->Phase == EPhase::Recovery;
            });
            Dodge->Montage = InvalidMontage;
            USamuraiGameplayAbility* Previous = Ability;
            const int32 Serial = Combat->ActionSerial;
            const bool bAccepted = Combat->RequestAction(EAction::Dodge,FVector::ForwardVector);
            Dodge->Montage = SavedMontage;
            Check(!bAccepted && Combat->GetActiveAbility() == Previous && Previous->IsActive() && Combat->ActionSerial == Serial && Combat->IsWeaponScanning(), TEXT("Invalid authored phase markers fail preflight without cancelling the current skill"));
            Substep = 1;
        }
        if (Substep == 1 && IsIdle(Character.Get())) EnterStep(Steering);
        break;
    case Steering:
        if (Action == EAction::Light1 && Phase == EPhase::Windup && Progress >= .7f && Substep == 0)
        {
            FrozenYaw = Character->GetActorRotation().Yaw;
            Character->SetMovementInput(FVector2D(-1.f,0.f));
            Substep = 1;
        }
        if (Action == EAction::Light1 && Phase == EPhase::Active && Substep < 2)
        {
            Check(MaximumWindupYaw > 10.f && MaximumWindupYaw <= 60.5f, TEXT("Windup permits bounded steering toward movement intent without turning beyond 60 degrees"));
            Check(FMath::Abs(FMath::FindDeltaAngleDegrees(FrozenYaw,Character->GetActorRotation().Yaw)) < .5f, TEXT("The late Windup steering lock prevents a last-moment reversal before the strike"));
            FrozenYaw = Character->GetActorRotation().Yaw;
            MaximumActiveYawError = 0.f;
            Substep = 2;
        }
        // Release movement before Recovery so this case measures rotation, not the separately tested move cancel.
        if (Phase == EPhase::Active && Progress >= .8f) Character->SetMovementInput(FVector2D::ZeroVector);
        if (IsIdle(Character.Get()) && StepElapsed > .2f)
        {
            Check(Substep == 2 && MaximumActiveYawError < .5f, TEXT("Changing input cannot rotate the attack during Active or Recovery"));
            DodgeIndex = 0;
            EnterStep(DirectionalDodge);
        }
        break;
    case DirectionalDodge:
        if (IsIdle(Character.Get()) && StepElapsed > .1f)
        {
            const FVector Travel = Character->GetActorLocation() - StepStartLocation;
            const FVector Direction = DodgeDirection(DodgeIndex);
            const float Along = FVector::DotProduct(Travel,Direction);
            const float Across = FVector::DotProduct(Travel,FVector::CrossProduct(FVector::UpVector,Direction));
            const float ExpectedDistance = Combat->GetActionConfig(EAction::Dodge)->DodgeDistance;
            Check(FMath::Abs(Along - ExpectedDistance) <= 20.f && FMath::Abs(Across) < 10.f, FString::Printf(TEXT("Dodge direction %d ends within 20cm of configured distance with less than 10cm lateral drift"),DodgeIndex));
            DodgeSamples.Add(FString::Printf(TEXT("{\"direction\":%d,\"along_cm\":%.4f,\"across_cm\":%.4f,\"seconds\":%.4f}"),DodgeIndex,Along,Across,StepElapsed));
            ++DodgeIndex;
            if (DodgeIndex < 4) EnterStep(DirectionalDodge);
            else
            {
                Check(DodgeAssetPaths.Num() == 4, TEXT("Forward, backward, left and right dodges use four different authored animations"));
                EnterStep(Complete);
            }
        }
        break;
    case Complete: Finish(); break;
    default: break;
    }
}

void ASamuraiActionValidationDriver::OnActionChanged(ESamuraiActionId Action, ESamuraiActionPhase Phase)
{
    using namespace SamuraiActionValidation;
    if (!bTrackEvents || !Character.IsValid()) return;
    if (Phase != EPhase::None) PhaseMask |= 1 << static_cast<int32>(Phase);
    if (Action != EAction::None && Action != PreviousAction) ActionSequence.Add(Action);
    PreviousAction = Action;
    const float Now = GetWorld()->GetTimeSeconds();
    if (Phase == EPhase::Recovery) RecoveryStartedAt = Now;
    if (Phase == EPhase::Active) ActiveStartedAt = Now;
    USamuraiGameplayAbility* Ability = Character->Combat->GetActiveAbility();
    const float Position = Ability ? Ability->GetMontagePosition() : -1.f;
    if (Step == RateChange && Action == EAction::Skill && (Phase == EPhase::Active || Phase == EPhase::Recovery))
        bRateBoundaryAligned &= Ability && FMath::Abs(Position - Ability->GetPhaseSourceStart()) < .015f;
    Events.Add(FString::Printf(TEXT("{\"step\":\"%s\",\"world_time\":%.5f,\"action\":\"%s\",\"phase\":%d,\"montage_position\":%.5f,\"scan\":%s}"),Names[Step],Now,*SamuraiCombat::ActionName(Action).ToString(),static_cast<int32>(Phase),Position,Character->Combat->IsWeaponScanning()?TEXT("true"):TEXT("false")));
}

void ASamuraiActionValidationDriver::Check(bool bPass, const FString& Message)
{
    if (!bPass) ++Failures;
    Checks.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"),bPass?TEXT("true"):TEXT("false"),*SamuraiActionValidation::Escape(Message)));
    UE_LOG(LogTemp, Display, TEXT("Samurai ACTION VALIDATE %s: %s"),bPass?TEXT("PASS"):TEXT("FAIL"),*Message);
}

void ASamuraiActionValidationDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bFinished) return;
    TotalElapsed += DeltaSeconds;
    if (!bConnected && !Connect())
    {
        if (TotalElapsed > 10.f) { Check(false,TEXT("Action fixture initialization completed before timeout")); Finish(); }
        return;
    }
    if (!Character.IsValid()) { Check(false,TEXT("Action fixture character remains valid")); Finish(); return; }
    StepElapsed += DeltaSeconds;
    Observe();
    AdvanceScenario();
    if (!bFinished && StepElapsed > 9.f) { Check(false,FString::Printf(TEXT("Scenario %s completed before its nine-second timeout"),SamuraiActionValidation::Names[Step])); Finish(); }
    if (!bFinished && TotalElapsed > 80.f) { Check(false,TEXT("Action foundation suite completed before its total timeout")); Finish(); }
}

void ASamuraiActionValidationDriver::Finish()
{
    if (bFinished) return;
    bFinished = true;
    Check(bScanGatesValid,TEXT("Weapon scan matches authored notify-state intervals within Active throughout every scenario"));
    if (Character.IsValid()) ResetPlayer();
    int32 FPS = 60;
    FParse::Value(FCommandLine::Get(),TEXT("Samurai3CTestFPS="),FPS);
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("CodexCombat");
    IFileManager::Get().MakeDirectory(*Directory,true);
    const FString Json = FString::Printf(TEXT("{\"configured_fps\":%d,\"seconds\":%.5f,\"samples\":%d,\"failures\":%d,\"checks\":[%s],\"events\":[%s],\"directional_dodges\":[%s]}"),FPS,TotalElapsed,Samples,Failures,*FString::Join(Checks,TEXT(",")),*FString::Join(Events,TEXT(",")),*FString::Join(DodgeSamples,TEXT(",")));
    const bool bSaved = FFileHelper::SaveStringToFile(Json,*(Directory / FString::Printf(TEXT("action-validation-%d.json"),FPS)));
    UE_LOG(LogTemp,Display,TEXT("Samurai ACTION VALIDATE COMPLETE: %d checks, %d failures, saved=%d"),Checks.Num(),Failures,bSaved);
    FPlatformMisc::RequestExitWithStatus(false,Failures == 0 && bSaved ? 0 : 1);
}

void ASamuraiActionValidationDriver::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (Character.IsValid())
    {
        Character->Combat->OnActionChanged.RemoveDynamic(this,&ASamuraiActionValidationDriver::OnActionChanged);
        Character->Combat->Config->InputBufferSeconds = OriginalBufferSeconds;
        if (PausedMontage && Character->GetMesh()->GetAnimInstance()) Character->GetMesh()->GetAnimInstance()->Montage_Resume(PausedMontage);
    }
    Super::EndPlay(EndPlayReason);
}
