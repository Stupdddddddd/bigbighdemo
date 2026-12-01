#include "SamuraiCombatComponent.h"
#include "Samurai/SamuraiGameMode.h"
#include "SamuraiWeaponImpactComponent.h"
#include "SamuraiEnergyComponent.h"
#include "SamuraiPrecisionFeedbackComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiGameplayAbility.h"
#include "SamuraiActionPhaseNotify.h"
#include "SamuraiHitWindowNotifyState.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatTags.h"
#include "SamuraiDamageEffect.h"
#include "SamuraiAirborneReactionComponent.h"
#include "SamuraiCombatFeedbackComponent.h"
#include "SamuraiCombatAudioComponent.h"
#include "SamuraiJustComponent.h"
#include "SamuraiAttackFacingComponent.h"
#include "GameplayEffectExtension.h"
#include "SamuraiIncomingHitFeedbackComponent.h"
#include "SamuraiAttackHitPauseComponent.h"
#include "Samurai/Enemy/SamuraiEnemyAttackComponent.h"
#include "Samurai/Enemy/SamuraiEnemyCharacter.h"
#include "Samurai/Enemy/SamuraiEnemyMove.h"
#include "Samurai/SamuraiMovementComponent.h"
#include "Samurai/SamuraiWeaponTraceComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/SamuraiCameraComponent.h"
#include "Animation/AnimInstance.h"
#include "TimerManager.h"

USamuraiCombatComponent::USamuraiCombatComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void USamuraiCombatComponent::Initialize(UAbilitySystemComponent* InASC, USamuraiWeaponTraceComponent* InTrace)
{
    if (ASC || !InASC) return;
    ASC = InASC;
    Trace = InTrace;
    if (!Config)
    {
        Config = NewObject<USamuraiCombatConfig>(this);
        Config->BuildDefaultActions();
    }
    for (USamuraiActionConfig* Action : Config->Actions)
    {
        if (!Action || Action->Id == ESamuraiActionId::None || AbilityHandles.Contains(Action->Id)) continue;
        // Resolve assets before any action transition; a missing clip never cancels the current action.
        if (!Action->Animation.IsNull())
            if (UAnimSequence* Sequence = Action->Animation.LoadSynchronous()) ResidentSequences.AddUnique(Sequence);
        for (const TSoftObjectPtr<UAnimMontage>* Montage : {&Action->Montage, &Action->DodgeBackwardMontage, &Action->DodgeLeftMontage, &Action->DodgeRightMontage})
            if (!Montage->IsNull())
                if (UAnimMontage* Loaded = Montage->LoadSynchronous()) ResidentMontages.AddUnique(Loaded);
        FGameplayAbilitySpec Spec(USamuraiGameplayAbility::StaticClass(), 1, INDEX_NONE, Action);
        AbilityHandles.Add(Action->Id, ASC->GiveAbility(Spec));
    }
    if (Trace) Trace->OnWeaponHit.AddUObject(this, &USamuraiCombatComponent::OnWeaponHit);
    for (const TSoftObjectPtr<UAnimMontage>& Reaction : Config->GuardHitMontages)
        if (UAnimMontage* Loaded = Reaction.LoadSynchronous()) ResidentMontages.AddUnique(Loaded);
    HealthChangedHandle = ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute())
        .AddUObject(this, &USamuraiCombatComponent::OnHealthChanged);
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
        Character->MovementModeChangedDelegate.AddUniqueDynamic(this, &USamuraiCombatComponent::OnOwnerMovementModeChanged);
}

void USamuraiCombatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    bShuttingDown = true;
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
        Character->MovementModeChangedDelegate.RemoveDynamic(this, &USamuraiCombatComponent::OnOwnerMovementModeChanged);
    ClearSlamHitStop();
    ClearCounterActionClock();
    bBlockInputHeld = false;
    ClearGuardActionProtection();
    ClearBlockRecoil();
    ClearTapParryWindow();
    ClearPrecisionHold(true);
    StopGuardHit();
    EndDamageWindow();
    HitActorsByGroup.Reset();
    ClearBuffer();
    if (GetWorld()) GetWorld()->GetTimerManager().ClearAllTimersForObject(this);
    if (Trace)
    {
        Trace->EndSwing();
        Trace->OnWeaponHit.RemoveAll(this);
    }
    if (ASC)
    {
        ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute()).Remove(HealthChangedHandle);
        for (const TPair<ESamuraiActionId, FGameplayAbilitySpecHandle>& Entry : AbilityHandles)
        {
            ASC->CancelAbilityHandle(Entry.Value);
            ASC->ClearAbility(Entry.Value);
        }
    }
    AbilityHandles.Empty();
    ResidentMontages.Reset();
    ResidentSequences.Reset();
    HeldActions.Empty();
    Super::EndPlay(Reason);
}

USamuraiActionConfig* USamuraiCombatComponent::GetActionConfig(ESamuraiActionId Id) const
{
    return Config ? Config->FindAction(Id) : nullptr;
}

ESamuraiActionLayer USamuraiCombatComponent::GetCurrentLayer() const
{
    const USamuraiActionConfig* Definition = GetActionConfig(CurrentAction);
    return Definition ? Definition->Layer : ESamuraiActionLayer::Locomotion;
}

bool USamuraiCombatComponent::CanMove() const
{
    if (const ASamuraiGameMode* Mode=GetWorld() ? GetWorld()->GetAuthGameMode<ASamuraiGameMode>() : nullptr)
        if (Mode->bBattleResolved) return false;
    if (bShuttingDown || IsHitReactionInputProtected() || IsBlockRecoilActive() || (ASC && ASC->HasMatchingGameplayTag(SamuraiTags::Dead))) return false;
    if (CurrentAction == ESamuraiActionId::Block) return true;
    const USamuraiActionConfig* Definition = GetActionConfig(CurrentAction);
    return !Definition || Definition->bAllowMovement;
}

bool USamuraiCombatComponent::IsHitReactionInputProtected() const
{
    const USamuraiIncomingHitFeedbackComponent* Feedback = GetOwner()
        ? GetOwner()->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>() : nullptr;
    return Feedback && Feedback->IsReactionInputProtected();
}

bool USamuraiCombatComponent::IsWeaponScanning() const
{
    return Trace && Trace->IsSwingActive();
}

float USamuraiCombatComponent::GetPhaseElapsed() const
{
    return ActiveAbility ? ActiveAbility->GetPhaseElapsed() : 0.f;
}

float USamuraiCombatComponent::GetPhaseProgress() const
{
    return ActiveAbility ? ActiveAbility->GetPhaseProgress() : 0.f;
}

void USamuraiCombatComponent::SubmitMovementIntent(FVector WorldDirection, float Magnitude)
{
    MovementIntentDirection = WorldDirection.ContainsNaN() ? FVector::ZeroVector : WorldDirection.GetSafeNormal2D();
    MovementIntentMagnitude = FMath::IsFinite(Magnitude) && !MovementIntentDirection.IsNearlyZero()
        ? FMath::Clamp(Magnitude, 0.f, 1.f) : 0.f;
    if (MovementIntentMagnitude <= UE_KINDA_SMALL_NUMBER) MovementIntentDirection = FVector::ZeroVector;
    ResolvePendingIntents();
}

ESamuraiActionId USamuraiCombatComponent::GetBufferedAction() const
{
    return GetWorld() && GetWorld()->GetTimeSeconds() <= BufferExpiresAt ? BufferedAction : ESamuraiActionId::None;
}

bool USamuraiCombatComponent::Preflight(ESamuraiActionId Id, FVector Direction)
{
    if (!ASC || !ASC->AbilityActorInfo.IsValid() || bShuttingDown
        || ASC->HasMatchingGameplayTag(SamuraiTags::Dead)) return false;
    if (Id == ESamuraiActionId::Move && IsBlockRecoilActive()) return false;
    if (const USamuraiIncomingHitFeedbackComponent* Feedback = GetOwner()->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>())
        if (Feedback->IsReactionInputProtected() && Feedback->GetReactionResponse(Id) == ESamuraiActionResponse::Deny) return false;
    const FGameplayAbilitySpecHandle* Handle = AbilityHandles.Find(Id);
    USamuraiActionConfig* Definition = GetActionConfig(Id);
    if (!Handle || !Definition || !Definition->bEnabled) return false;
    if (Definition->RequiresAnimation() && Definition->Montage.IsNull() && !Definition->Animation.LoadSynchronous()) return false;
    const FGameplayAbilitySpec* Spec = ASC->FindAbilitySpecFromHandle(*Handle);
    FVector PreviewDirection = Direction.GetSafeNormal2D();
    if (PreviewDirection.IsNearlyZero()) PreviewDirection = GetOwner()->GetActorForwardVector().GetSafeNormal2D();
    TGuardValue<FVector> DirectionGuard(RequestedDirection, PreviewDirection);
    TGuardValue<bool> PreflightGuard(bPreflighting, true);
    return Spec && Spec->Ability && Spec->Ability->CanActivateAbility(*Handle, ASC->AbilityActorInfo.Get());
}

ESamuraiActionResponse USamuraiCombatComponent::GetResponseForAction(ESamuraiActionId Id) const
{
    const USamuraiActionConfig* Incoming = GetActionConfig(Id);
    if (!Config || !Incoming || Id == ESamuraiActionId::None) return ESamuraiActionResponse::Deny;
    if (Id == ESamuraiActionId::Counter) return ESamuraiActionResponse::Deny;
    if (IsBlockRecoilActive()) return Id == ESamuraiActionId::Move ? ESamuraiActionResponse::Deny : ESamuraiActionResponse::Buffer;
    if (const USamuraiIncomingHitFeedbackComponent* Feedback = GetOwner()->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>())
        if (Feedback->IsReactionInputProtected()) return Feedback->GetReactionResponse(Id);
    // Input lock is deliberately local to arbitration. Death/external GAS
    // cancellation must still release every movement/camera/reaction resource.
    if (CurrentAction == ESamuraiActionId::Counter && CurrentPhase != ESamuraiActionPhase::Recovery)
        return ESamuraiActionResponse::Deny;
    if (bStartingTapFollowup && Id == ESamuraiActionId::Skill && IsTapFollowupAvailable()
        && (CurrentAction == ESamuraiActionId::Block || CurrentAction == ESamuraiActionId::None || CurrentAction == ESamuraiActionId::Move))
        return ESamuraiActionResponse::Interrupt;
    if (CurrentAction == ESamuraiActionId::Skill && CurrentPhase == ESamuraiActionPhase::Recovery)
    {
        const bool bOpen=GetPhaseElapsed()>=FMath::Clamp(Config->SkillRecoveryCancelSeconds,0.f,.2f);
        if (Id==ESamuraiActionId::Dodge || Id==ESamuraiActionId::Block) return ESamuraiActionResponse::Interrupt;
        if (SamuraiCombat::IsLight(Id) || Id==ESamuraiActionId::Skill)
            return bOpen ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Buffer;
        if (Id==ESamuraiActionId::Move)
        {
            const USamuraiActionConfig* Skill=GetActionConfig(ESamuraiActionId::Skill);
            return bOpen && Skill && Skill->bAllowRecoveryMoveCancel && GetBufferedAction()==ESamuraiActionId::None
                ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Deny;
        }
    }
    if ((CurrentAction == ESamuraiActionId::Parry || CurrentAction == ESamuraiActionId::Block)
        && CurrentPhase == ESamuraiActionPhase::Recovery && ActiveAbility)
    {
        const bool bOpen = CurrentAction == ESamuraiActionId::Block
            || ActiveAbility->GetPhaseElapsed() >= FMath::Clamp(Config->DefenseRecoveryCancelSeconds, 0.f, .2f);
        if (Id == ESamuraiActionId::Dodge) return ESamuraiActionResponse::Interrupt;
        if (Id == ESamuraiActionId::Move)
            return bOpen && !bBlockInputHeld && GetBufferedAction() == ESamuraiActionId::None
                ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Deny;
        if (Id == ESamuraiActionId::Parry && bBlockInputHeld)
            return bOpen ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Buffer;
        if (Id == ESamuraiActionId::Block || SamuraiCombat::IsLight(Id) || Id == ESamuraiActionId::Skill)
            return bOpen ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Buffer;
    }
    const USamuraiActionConfig* Current = GetActionConfig(CurrentAction);
    if (Id == ESamuraiActionId::Move && CurrentPhase == ESamuraiActionPhase::Recovery
        && Current && Current->bAllowRecoveryMoveCancel && GetBufferedAction() == ESamuraiActionId::None
        && (CurrentAction == ESamuraiActionId::Block || CurrentAction == ESamuraiActionId::Counter))
        return ESamuraiActionResponse::Interrupt;
    // Walking is an input within guard, never a competing foreground ability.
    if (CurrentAction == ESamuraiActionId::Block && Id == ESamuraiActionId::Move) return ESamuraiActionResponse::Deny;
    if (Id == ESamuraiActionId::Parry)
        return bBlockInputHeld && (IsGuarding()
            || (CurrentAction == ESamuraiActionId::None && GetBufferedAction() == ESamuraiActionId::Parry))
            ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Deny;
    if (CurrentAction == ESamuraiActionId::Parry)
        return Id == ESamuraiActionId::Dodge ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Deny;
    if (Id == ESamuraiActionId::Move && GetBufferedAction() != ESamuraiActionId::None) return ESamuraiActionResponse::Deny;
    if (CurrentAction == ESamuraiActionId::None) return ESamuraiActionResponse::Interrupt;
    if (CurrentAction == ESamuraiActionId::Move && (Id == ESamuraiActionId::Move || Id == ESamuraiActionId::Jump))
        return ESamuraiActionResponse::Interrupt;
    if (CurrentAction == ESamuraiActionId::Jump && Incoming->Layer == ESamuraiActionLayer::Locomotion)
        return ESamuraiActionResponse::Deny;
    if (CurrentAction == ESamuraiActionId::Block && Id == ESamuraiActionId::Dodge)
        return ESamuraiActionResponse::Interrupt;
    if (CurrentAction == ESamuraiActionId::Dodge && Id == ESamuraiActionId::Block)
        return ESamuraiActionResponse::Deny;

    const ESamuraiActionResponse MatrixResponse = Config->Evaluate(GetCurrentLayer(), CurrentPhase, Incoming->Layer);
    if (Id == ESamuraiActionId::Move)
    {
        // A continuous direction is never a queued combat press. It can only
        // cancel an explicitly opened basic-attack recovery, after the buffer.
        if (!Current || Current->Layer != ESamuraiActionLayer::Basic
            || CurrentPhase != ESamuraiActionPhase::Recovery || !Current->bAllowRecoveryMoveCancel
            || GetBufferedAction() != ESamuraiActionId::None || MatrixResponse != ESamuraiActionResponse::Interrupt)
            return ESamuraiActionResponse::Deny;
    }
    // The locomotion matrix column also contains Jump. Opening recovery to Move
    // deliberately does not grant jump-cancels to every basic attack.
    if (Id == ESamuraiActionId::Jump && GetCurrentLayer() == ESamuraiActionLayer::Basic)
        return ESamuraiActionResponse::Deny;
    return MatrixResponse;
}

bool USamuraiCombatComponent::RequestAction(ESamuraiActionId Id, FVector Direction)
{
    if (const ASamuraiGameMode* Mode=GetWorld() ? GetWorld()->GetAuthGameMode<ASamuraiGameMode>() : nullptr)
        if (Mode->bBattleResolved) return false;
    if (Id == ESamuraiActionId::None || bTransitioning || bShuttingDown || !Config) return false;
    const bool bFreshBlockPress = Id == ESamuraiActionId::Block && !bBlockInputHeld;
    if (Id == ESamuraiActionId::Block) bBlockInputHeld = true;
    if (bFreshBlockPress && IsGuardActionProtected() && ActiveAbility && !IsHitReactionInputProtected() && !IsBlockRecoilActive())
    {
        // A bounce within the protected stance reuses its existing action. The
        // release already consumed tap permission; neither clock is restarted.
        bGuardReleasePending = false;
        HeldActions.Add(ESamuraiActionId::Block);
        ActiveAbility->SetGuardDefenseEnabled(true);
        ++ProtectedGuardReuseCount;
        return true;
    }
    // A real release+press may restart the released guard, including the brief
    // Windup in which ReleaseHeldAction has not reached Recovery yet. Repeated
    // Started events while still held are idempotent and never acquire this path.
    const bool bRestartReleasedBlock = bFreshBlockPress && CurrentAction == ESamuraiActionId::Block
        && !IsBlockRecoilActive()
        && (CurrentPhase == ESamuraiActionPhase::Recovery || CurrentPhase == ESamuraiActionPhase::Windup || bGuardReleasePending);
    // Move and Block are held inputs, not repeat-fire inputs. Recovery may be deliberately restarted.
    if (CurrentAction == Id && (Id == ESamuraiActionId::Move || Id == ESamuraiActionId::Block)
        && CurrentPhase != ESamuraiActionPhase::Recovery && !bRestartReleasedBlock && !(bFreshBlockPress && IsBlockRecoilActive()))
    {
        HeldActions.Add(Id);
        return true;
    }
    const USamuraiActionConfig* Incoming = GetActionConfig(Id);
    if (!Incoming) return false;
    const ESamuraiActionResponse Response = bRestartReleasedBlock ? ESamuraiActionResponse::Interrupt : GetResponseForAction(Id);
    if (Response == ESamuraiActionResponse::Deny || !Preflight(Id, Direction)) return false;
    if (Response == ESamuraiActionResponse::Buffer)
    {
        const USamuraiActionConfig* Existing = GetActionConfig(GetBufferedAction());
        if (Existing && static_cast<uint8>(Existing->Layer) > static_cast<uint8>(Incoming->Layer)) return false;
        // RequestAction is a discrete press. A second actual press refreshes the
        // same single slot; held movement is submitted through its own API.
        BufferedAction = Id;
        bBufferedFreshBlock = bFreshBlockPress;
        BufferedDirection = Direction;
        float Duration = Config->InputBufferSeconds;
        Duration = FMath::Max(Duration, GetProtectedInputBufferSeconds());
        BufferExpiresAt = GetWorld()->GetTimeSeconds() + Duration;
        GetWorld()->GetTimerManager().SetTimer(BufferTimer, this, &USamuraiCombatComponent::ClearBuffer, FMath::Max(0.01f, Duration), false);
        return true;
    }
    TGuardValue<bool> FreshBlockGuard(bActivatingFreshBlockPress, bFreshBlockPress);
    return ActivatePrepared(Id, Direction);
}

bool USamuraiCombatComponent::ActivatePrepared(ESamuraiActionId Id, FVector Direction)
{
    // Preflight is performed before cancellation; this project has no cost/cooldown side effects.
    // TryActivateAbility still validates again. If it fails, leave a clean, movable idle state.
    if (IsBlockRecoilActive() || !Preflight(Id, Direction) || (ActiveAbility && !ActiveAbility->CanBeCanceled())) return false;
    USamuraiIncomingHitFeedbackComponent* RecoveryFeedback = GetOwner()->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>();
    TGuardValue<bool> RecoveryTransition(bStartingHitRecoveryDodge,
        Id == ESamuraiActionId::Dodge && RecoveryFeedback && RecoveryFeedback->IsIncomingKnockdownActive());
    if (USamuraiIncomingHitFeedbackComponent* Feedback = RecoveryFeedback)
    {
        if (Feedback->IsReactionInputProtected() && Feedback->GetReactionResponse(Id) != ESamuraiActionResponse::Interrupt) return false;
        Feedback->CancelReactionForAction(Id);
    }
    TGuardValue<bool> TransitionGuard(bTransitioning, true);
    ClearBuffer();
    RequestedDirection = Direction.GetSafeNormal2D();
    if (RequestedDirection.IsNearlyZero()) RequestedDirection = GetOwner()->GetActorForwardVector().GetSafeNormal2D();
    if (ActiveAbility)
    {
        ASC->CancelAbilityHandle(ActiveAbility->GetCurrentAbilitySpecHandle());
        // A scope-locked ability may defer its end; never overlap two foreground abilities.
        if (ActiveAbility) return false;
    }
    if (Id == ESamuraiActionId::Move || Id == ESamuraiActionId::Jump || Id == ESamuraiActionId::Block) HeldActions.Add(Id);
    const FGameplayAbilitySpecHandle* Handle = AbilityHandles.Find(Id);
    const bool bActivated = Handle && ASC->TryActivateAbility(*Handle, false);
    if (!bActivated || CurrentAction != Id)
    {
        if (USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>()) Just->ResetChain();
        HeldActions.Remove(Id);
        if (Trace) Trace->EndSwing();
        return false;
    }
    return true;
}

bool USamuraiCombatComponent::RequestLightAttack()
{
    // The earned follow-up takes precedence over RMB-held + LMB precision.
    // It is consumed only by successful Skill activation, never by a denied press.
    if (IsTapFollowupAvailable())
    {
        TGuardValue<bool> FollowupGuard(bStartingTapFollowup,true);
        return RequestAction(ESamuraiActionId::Skill);
    }
    if (bBlockInputHeld && (IsGuarding() || IsHitReactionInputProtected()
        || (CurrentAction == ESamuraiActionId::Parry && CurrentPhase == ESamuraiActionPhase::Recovery)))
        return RequestAction(ESamuraiActionId::Parry);
    if (USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>())
        if (Just->HandleLightPress())
        {
            ClearBuffer();
            return true;
        }
    ESamuraiActionId Base = CurrentAction;
    if (!SamuraiCombat::IsLight(Base))
    {
        Base = GetWorld() && Config && GetWorld()->GetTimeSeconds() - LastLightEndedAt <= Config->ComboResetSeconds
            ? LastLightAction : ESamuraiActionId::None;
    }
    return RequestAction(SamuraiCombat::NextLight(Base));
}

bool USamuraiCombatComponent::IsTapFollowupAvailable() const
{
    if (bShuttingDown || !GetWorld() || !ASC || ASC->HasMatchingGameplayTag(SamuraiTags::Dead)
        || !TapFollowupTarget.IsValid() || GetWorld()->GetTimeSeconds()>=TapFollowupUntil) return false;
    const UAbilitySystemComponent* TargetASC=UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(TapFollowupTarget.Get());
    return TargetASC && TargetASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute())>0.f;
}

void USamuraiCombatComponent::ReleaseAction(ESamuraiActionId Id)
{
    if (Id == ESamuraiActionId::Block)
    {
        bBlockInputHeld = false;
        ClearTapParryWindow();
        if (CurrentAction == ESamuraiActionId::Block && ActiveAbility) ActiveAbility->SetGuardDefenseEnabled(false);
    }
    HeldActions.Remove(Id);
    if (BufferedAction == Id) ClearBuffer();
    if (CurrentAction == Id && ActiveAbility)
    {
        if (Id == ESamuraiActionId::Block && IsGuardActionProtected())
        {
            bGuardReleasePending = true;
            return;
        }
        bGuardReleasePending = false;
        ActiveAbility->ReleaseHeldAction();
    }
}

void USamuraiCombatComponent::NotifyLanded()
{
    if (CurrentAction == ESamuraiActionId::Jump && ActiveAbility) ActiveAbility->Landed();
}

void USamuraiCombatComponent::CancelCurrentAction()
{
    if (USamuraiAttackFacingComponent* Facing = GetOwner()->FindComponentByClass<USamuraiAttackFacingComponent>()) Facing->ResetAttackFacing();
    if (USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>()) Just->ResetChain();
    TapFollowupUntil=0.;TapFollowupTarget.Reset();
    if (USamuraiAttackHitPauseComponent* HitPause = GetOwner()->FindComponentByClass<USamuraiAttackHitPauseComponent>()) HitPause->ClearHitPause();
    ClearGuardActionProtection();
    ClearBlockRecoil();
    ClearSlamHitStop();
    ClearCounterActionClock();
    bBlockInputHeld = false;
    if (CurrentAction == ESamuraiActionId::Block && ActiveAbility) ActiveAbility->SetGuardDefenseEnabled(false);
    ClearTapParryWindow();
    ClearPrecisionHold(true);
    bCounterSkill = false;
    StopGuardHit();
    ClearBuffer();
    HeldActions.Empty();
    MovementIntentDirection = FVector::ZeroVector;
    MovementIntentMagnitude = 0.f;
    if (ASC && ActiveAbility) ASC->CancelAbilityHandle(ActiveAbility->GetCurrentAbilitySpecHandle());
}

void USamuraiCombatComponent::AbilityStarted(USamuraiGameplayAbility* Ability, ESamuraiActionId Id)
{
    if (Id!=ESamuraiActionId::Block && Id!=ESamuraiActionId::Move)
    {
        if (bStartingTapFollowup && Id==ESamuraiActionId::Skill && IsTapFollowupAvailable()) ++TapFollowupCount;
        TapFollowupUntil=0.;TapFollowupTarget.Reset();
    }
    ClearGuardActionProtection();
    if (Id != ESamuraiActionId::Move && Id != ESamuraiActionId::Block) ClearBlockRecoil();
    ClearCounterActionClock();
    ClearTapParryWindow();
    if (Id != ESamuraiActionId::Block) StopGuardHit();
    EndDamageWindow();
    HitActorsByGroup.Reset();
    ActiveAbility = Ability;
    CurrentAction = Id;
    CurrentPhase = ESamuraiActionPhase::None;
    ActionStartYaw = GetOwner() ? GetOwner()->GetActorRotation().Yaw : 0.f;
    ++ActionSerial;
    if (USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>()) Just->NotifyActionStarted(Id, ActionSerial);
    PrecisionInputUntil = Id == ESamuraiActionId::Parry && GetWorld()
        ? GetWorld()->GetTimeSeconds() + GetPrecisionParryWindowSeconds() : 0.;
    if (Id == ESamuraiActionId::Block && bActivatingFreshBlockPress && bBlockInputHeld)
    {
        // The input owns the defensive clock; animation windup must not delay it.
        PendingTapParrySerial = INDEX_NONE;
        TapParrySerial = ActionSerial;
        TapParryWindowEndsAt = GetWorld()->GetTimeSeconds() + GetTapParryWindowSeconds();
        const float Duration = Config && FMath::IsFinite(Config->GuardMinimumActionSeconds)
            ? FMath::Clamp(Config->GuardMinimumActionSeconds, 0.f, .3f) : .16f;
        GuardProtectedSerial = ActionSerial;
        GuardProtectedUntil = GetWorld()->GetTimeSeconds() + Duration;
    }
    bCounterSkill = Id == ESamuraiActionId::Counter;
    if (USamuraiAttackFacingComponent* Facing = GetOwner()->FindComponentByClass<USamuraiAttackFacingComponent>()) Facing->NotifyAttackStarted(Id, ActionSerial);
    ActionStartYaw = GetOwner() ? GetOwner()->GetActorRotation().Yaw : 0.f;
    if (Id != ESamuraiActionId::Move && !SamuraiCombat::IsLight(Id)) LastLightAction = ESamuraiActionId::None;
}

void USamuraiCombatComponent::AbilityPhaseChanged(USamuraiGameplayAbility* Ability, ESamuraiActionPhase Phase)
{
    if (Ability != ActiveAbility) return;
    const int32 ExpectedSerial = ActionSerial;
    CurrentPhase = Phase;
    if (CurrentAction == ESamuraiActionId::Block)
    {
        // The phase may advance after an early input release. Keep the ability's
        // owned tag in sync without ending the protected presentation.
        Ability->SetGuardDefenseEnabled(bBlockInputHeld);
        if (Phase == ESamuraiActionPhase::Active && PendingTapParrySerial == ActionSerial)
        {
            // Consume the opening permission once. A later Active callback
            // cannot rearm it, including after invalid precision-window data.
            PendingTapParrySerial = INDEX_NONE;
            const float Duration = GetTapParryWindowSeconds();
            if (bBlockInputHeld && GetWorld() && Duration > 0.f)
            {
                TapParrySerial = ActionSerial;
                TapParryWindowEndsAt = GetWorld()->GetTimeSeconds() + Duration;
            }
            else if (Duration <= 0.f)
                UE_LOG(LogTemp, Warning, TEXT("Tap parry unavailable for %s: Parry needs a valid Active/Recovery/End montage timeline and positive playback rate."), *GetNameSafe(GetOwner()));
        }
        else if (Phase == ESamuraiActionPhase::Recovery || Phase == ESamuraiActionPhase::None)
            ClearTapParryWindow();
    }
    if (CurrentAction == ESamuraiActionId::Counter && Phase == ESamuraiActionPhase::Recovery) ClearCounterActionClock();
    if (CurrentAction == ESamuraiActionId::Counter)
        if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
            if (USamuraiMovementComponent* Movement = Cast<USamuraiMovementComponent>(Character->GetCharacterMovement()))
            {
                if (Phase == ESamuraiActionPhase::Active) Movement->BeginAerialRootMotion(ActionSerial);
                else if (Phase == ESamuraiActionPhase::Recovery) Movement->EndAerialRootMotion(ActionSerial);
            }
    if (CurrentAction == ESamuraiActionId::Block && Phase == ESamuraiActionPhase::Recovery) StopGuardHit();
    OnActionChanged.Broadcast(CurrentAction, CurrentPhase);
    if (Ability == ActiveAbility && ExpectedSerial == ActionSerial && CurrentPhase == Phase && Phase == ESamuraiActionPhase::Recovery)
        ResolvePendingIntents();
}

void USamuraiCombatComponent::AbilityEnded(USamuraiGameplayAbility* Ability, bool bCancelled)
{
    if (Ability != ActiveAbility) return;
    if (USamuraiAttackFacingComponent* Facing = GetOwner()->FindComponentByClass<USamuraiAttackFacingComponent>()) Facing->ResetAttackFacing();
    if (USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>()) Just->NotifyActionEnded(bCancelled, bTransitioning);
    if (USamuraiAttackHitPauseComponent* HitPause = GetOwner()->FindComponentByClass<USamuraiAttackHitPauseComponent>()) HitPause->ClearHitPause();
    ClearGuardActionProtection();
    // Guard release/natural completion does not erase a physical recoil. Only
    // explicit combat actions, death or loss of ground may take that ownership.
    ClearTapParryWindow();
    if (CurrentAction == ESamuraiActionId::Block) StopGuardHit();
    if (CurrentAction == ESamuraiActionId::Parry) ClearPrecisionHold(!bStartingCounter);
    if (CurrentAction == ESamuraiActionId::Counter)
    {
        CleanupCounter();
    }
    EndDamageWindow();
    HitActorsByGroup.Reset();
    const int32 ExpectedSerial = ActionSerial;
    if (SamuraiCombat::IsLight(CurrentAction))
    {
        LastLightAction = CurrentAction;
        LastLightEndedAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.;
    }
    HeldActions.Remove(CurrentAction);
    ActiveAbility = nullptr;
    CurrentAction = ESamuraiActionId::None;
    CurrentPhase = ESamuraiActionPhase::None;
    if (bCancelled) ClearBuffer();
    OnActionChanged.Broadcast(CurrentAction, CurrentPhase);
    if (ExpectedSerial == ActionSerial && CurrentAction == ESamuraiActionId::None && !bCancelled)
        ResolvePendingIntents();
}

void USamuraiCombatComponent::ClearBuffer()
{
    BufferedAction = ESamuraiActionId::None;
    bBufferedFreshBlock = false;
    BufferExpiresAt = 0.;
    if (GetWorld())
    {
        GetWorld()->GetTimerManager().ClearTimer(BufferTimer);
    }
}

void USamuraiCombatComponent::ResolvePendingIntents()
{
    if (bResolvingIntents || bTransitioning || bShuttingDown || !ASC || !Config
        || ASC->HasMatchingGameplayTag(SamuraiTags::Dead)) return;
    TGuardValue<bool> ResolveGuard(bResolvingIntents, true);
    if (MovementIntentMagnitude <= UE_KINDA_SMALL_NUMBER && CurrentAction == ESamuraiActionId::Move
        && CurrentPhase != ESamuraiActionPhase::Recovery)
        ReleaseAction(ESamuraiActionId::Move);
    const ESamuraiActionId Buffered = GetBufferedAction();
    if (Buffered != ESamuraiActionId::None)
    {
        if (!Preflight(Buffered, BufferedDirection)) ClearBuffer();
        else
        {
            const bool bFreshQueuedGuard = Buffered == ESamuraiActionId::Block && bBufferedFreshBlock && bBlockInputHeld
                && !IsBlockRecoilActive() && !IsHitReactionInputProtected();
            if (bFreshQueuedGuard || GetResponseForAction(Buffered) == ESamuraiActionResponse::Interrupt)
            {
                const FVector Direction = BufferedDirection;
                TGuardValue<bool> FreshBlockGuard(bActivatingFreshBlockPress, bBufferedFreshBlock && bBlockInputHeld);
                ClearBuffer();
                if (ActivatePrepared(Buffered, Direction)) return;
            }
            else return; // A live explicit press always outranks a held direction.
        }
    }
    else if (BufferedAction != ESamuraiActionId::None) ClearBuffer();

    if (USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>())
    {
        const ESamuraiActionId Earned = Just->GetQueuedAction();
        if (Earned != ESamuraiActionId::None)
        {
            // A successful hit-stop press commits exactly one next strike, but
            // never cancels the current Active animation or its pause early.
            if (GetResponseForAction(Earned) != ESamuraiActionResponse::Interrupt) return;
            TGuardValue<bool> JustGuard(bStartingJustFollowup, true);
            if (ActivatePrepared(Earned, FVector::ZeroVector)) return;
            Just->ResetChain();
        }
    }

    if (bBlockInputHeld && (CurrentAction == ESamuraiActionId::None
        || (CurrentAction == ESamuraiActionId::Parry && CurrentPhase == ESamuraiActionPhase::Recovery
            && ActiveAbility && ActiveAbility->GetPhaseElapsed() >= Config->DefenseRecoveryCancelSeconds)))
    {
        if (ActivatePrepared(ESamuraiActionId::Block, FVector::ZeroVector)) return;
    }

    if (MovementIntentMagnitude > UE_KINDA_SMALL_NUMBER)
    {
        if (CurrentAction != ESamuraiActionId::Move && GetResponseForAction(ESamuraiActionId::Move) == ESamuraiActionResponse::Interrupt)
            ActivatePrepared(ESamuraiActionId::Move, MovementIntentDirection);
        else if (CurrentAction == ESamuraiActionId::Move && CurrentPhase == ESamuraiActionPhase::Recovery)
            ActivatePrepared(ESamuraiActionId::Move, MovementIntentDirection);
    }
}

void USamuraiCombatComponent::BeginDamageWindow(FName HitGroup, float DamageMultiplier)
{
    EndDamageWindow();
    const USamuraiActionConfig* Definition = GetActionConfig(CurrentAction);
    if (!ActiveAbility || ActiveAbility->GetPhase() != ESamuraiActionPhase::Active
        || !Definition || !Definition->bScanWeapon || !Trace || bShuttingDown
        || !FMath::IsFinite(DamageMultiplier) || DamageMultiplier <= 0.f) return;
    ActiveHitGroup = HitGroup.IsNone() ? FName(TEXT("LegacySwing")) : HitGroup;
    DamageWindowMultiplier = DamageMultiplier;
    Trace->BeginSwing(ActionSerial);
    bDamageWindowOpen = Trace->IsSwingActive();
    if (bDamageWindowOpen && SamuraiCombat::IsLight(CurrentAction))
        if (USamuraiCombatAudioComponent* Audio = GetOwner()->FindComponentByClass<USamuraiCombatAudioComponent>())
            Audio->BeginLightSwing(ActionSerial, GetOwner()->GetActorLocation());
}

void USamuraiCombatComponent::EndDamageWindow()
{
    bDamageWindowOpen = false;
    ActiveHitGroup = NAME_None;
    DamageWindowMultiplier = 0.f;
    if (Trace) Trace->EndSwing();
}

void USamuraiCombatComponent::OnWeaponHit(const FHitResult& Hit, int32 SwingId)
{
    const USamuraiActionConfig* Definition = GetActionConfig(CurrentAction);
    if (!ASC || !Definition || !Definition->bScanWeapon || !bDamageWindowOpen
        || CurrentPhase != ESamuraiActionPhase::Active || SwingId != ActionSerial) return;
    UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Hit.GetActor(), true);
    if (!TargetASC || TargetASC == ASC || TargetASC->HasMatchingGameplayTag(SamuraiTags::Dead)
        || !TargetASC->HasAttributeSetForAttribute(USamuraiCombatAttributeSet::GetHealthAttribute())) return;
    TSet<TWeakObjectPtr<AActor>>& GroupHits = HitActorsByGroup.FindOrAdd(ActiveHitGroup);
    if (GroupHits.Contains(Hit.GetActor())) return;
    // Record before applying a GE: target callbacks can synchronously cancel/reenter an action.
    GroupHits.Add(Hit.GetActor());
    if (TargetASC->HasMatchingGameplayTag(SamuraiTags::Invulnerable)) return;
    const float Amount = FMath::Max(0.f, Definition->Damage) * DamageWindowMultiplier
        * (ActiveAbility ? ActiveAbility->GetEnergyDamageMultiplier() : 1.f);
    FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
    Context.AddSourceObject(this);
    Context.AddHitResult(Hit);
    FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(USamuraiDamageEffect::StaticClass(), 1.f, Context);
    if (!Spec.IsValid()) return;
    Spec.Data->SetSetByCallerMagnitude(SamuraiTags::DamageAmount, -Amount);
    const float Before = TargetASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute());
    const FName AppliedGroup = ActiveHitGroup;
    ASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), TargetASC);
    const float After = TargetASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute());
    ++DamageApplicationCount;
    TotalDamageApplied += FMath::Max(0.f, Before - After);
    if (After < Before && SwingId == ActionSerial)
        if (USamuraiCombatAudioComponent* Audio = GetOwner()->FindComponentByClass<USamuraiCombatAudioComponent>())
            Audio->ConfirmHit(Hit.bStartPenetrating ? Hit.Location : Hit.ImpactPoint);
    if (After < Before && SwingId == ActionSerial)
        if (USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>())
            Just->NotifyActualHit(Hit.GetActor(), SwingId);
    if (After < Before && SwingId == ActionSerial && SamuraiCombat::IsLight(CurrentAction) && CurrentAction != ESamuraiActionId::Light4)
        if (USamuraiEnergyComponent* Energy = GetOwner()->FindComponentByClass<USamuraiEnergyComponent>())
        {
            const USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>();
            Energy->ConfirmLightHit(Just ? Just->CurrentHitEnergyMultiplier : 1.f);
        }
    if (After < Before && SwingId == ActionSerial)
        if (USamuraiWeaponImpactComponent* Impact = GetOwner()->FindComponentByClass<USamuraiWeaponImpactComponent>())
            Impact->ConfirmHit(Hit, SwingId, AppliedGroup, CurrentAction);
    if (After > 0.f && After < Before && SwingId == ActionSerial && CurrentAction == ESamuraiActionId::Light4)
        if (ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(Hit.GetActor())) Enemy->ReceiveJustFinisherLaunch(GetOwner());
    if (After < Before && SwingId == ActionSerial && SamuraiCombat::IsLight(CurrentAction) && ActiveAbility)
        if (USamuraiAttackHitPauseComponent* HitPause = GetOwner()->FindComponentByClass<USamuraiAttackHitPauseComponent>())
            HitPause->ConfirmLightHit(ActiveAbility->GetActionMontage(), SwingId, AppliedGroup, CurrentAction, Hit.GetActor());
    // Confirm against the actual attribute result, not a trace overlap or montage
    // notify. Death and targets without an airborne component still deserve impact
    // feedback; guarding, immunity, zero damage and stale callbacks do not.
    if (After < Before && SwingId == ActionSerial && IsCounterSkill())
    {
        ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner());
        if (After > 0.f && IsValid(Hit.GetActor()))
          if (USamuraiAirborneReactionComponent* Reaction = Hit.GetActor()->FindComponentByClass<USamuraiAirborneReactionComponent>())
        {
            // Victim rise/hold must share the player's activation speed. The
            // counter's actor-time hero beat remains synchronized separately.
            const float Rate = FMath::Max(.01f, Definition->AnimationPlayRate
                * (ActiveAbility ? ActiveAbility->GetEnergySpeedMultiplier() : 1.f)
                * (ActiveAbility && ActiveAbility->GetActionMontage() ? ActiveAbility->GetActionMontage()->RateScale : 1.f));
            if (AppliedGroup == TEXT("Launch") && Reaction->LaunchFromCounter(GetOwner(), ActionSerial,
                Definition->CounterLaunchHeight, Definition->CounterRiseSeconds / Rate, Definition->CounterHoldSeconds / Rate, Definition->CounterLaunchForward))
            {
                // A Character reaction may synchronously broadcast movement-mode
                // callbacks. Do not let a reentrant cancellation earn a new beat.
                if (SwingId != ActionSerial || !IsCounterSkill())
                {
                    Reaction->CancelCounterReaction(GetOwner(), SwingId);
                    return;
                }
                CounterVictims.AddUnique(Reaction);
                StartCounterActionClock(Hit.GetActor(), Definition);
                if (Character) Character->SamuraiCamera->NotifyCounterLaunch(Hit.GetActor());
            }
            else if (AppliedGroup == TEXT("Slam")
                && Reaction->SlamFromCounter(GetOwner(), ActionSerial, Definition->CounterSlamSeconds / Rate))
                Reaction->ArmSlamGroundImpact(GetOwner(), ActionSerial);
        }
        if (AppliedGroup == TEXT("Slam") && SwingId == ActionSerial && IsCounterSkill())
        {
            StartSlamHitStop(Hit.GetActor(), Definition);
            if (Character) Character->SamuraiCamera->NotifyCounterSlam(Hit.GetActor());
            if (Character && Character->CombatFeedback)
                Character->CombatFeedback->ConfirmSlamImpact(Hit, SwingId, Before - After);
        }
    }
}

void USamuraiCombatComponent::OnHealthChanged(const FOnAttributeChangeData& Data)
{
    const USamuraiEnemyMove* DamageMove = Data.GEModData
        ? Cast<USamuraiEnemyMove>(Data.GEModData->EffectSpec.GetContext().GetSourceObject()) : nullptr;
    if (Data.NewValue<Data.OldValue && (Data.NewValue <= 0.f || !ResistsHitInterruption(DamageMove)))
    {
        TapFollowupUntil=0.;TapFollowupTarget.Reset();
        if (USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>()) Just->ResetChain();
    }
    if (Data.NewValue > 0.f || !ASC || bShuttingDown) return;
    if (USamuraiAttackHitPauseComponent* HitPause = GetOwner()->FindComponentByClass<USamuraiAttackHitPauseComponent>()) HitPause->ClearHitPause();
    ClearGuardActionProtection();
    ClearBlockRecoil();
    if (ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner()))
        if (Character->CombatFeedback) Character->CombatFeedback->EndCounter(ActionSerial, true);
    ClearSlamHitStop();
    ClearCounterActionClock();
    bBlockInputHeld = false;
    ClearTapParryWindow();
    ClearPrecisionHold(true);
    StopGuardHit();
    bCounterSkill = false;
    if (!ASC->HasMatchingGameplayTag(SamuraiTags::Dead)) ASC->AddLooseGameplayTag(SamuraiTags::Dead);
    ClearBuffer();
    HeldActions.Empty();
    MovementIntentDirection = FVector::ZeroVector;
    MovementIntentMagnitude = 0.f;
    ASC->CancelAllAbilities();
    if (Trace) Trace->EndSwing();
    if (ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner()))
    {
        Character->SamuraiCamera->EndCombatPresentation(true);
        Character->HandleCombatDeath();
    }
}

bool USamuraiCombatComponent::IsHighEnergyHyperArmorActive() const
{
    const USamuraiEnergyComponent* Energy = GetOwner()->FindComponentByClass<USamuraiEnergyComponent>();
    return !bShuttingDown && ASC && !ASC->HasMatchingGameplayTag(SamuraiTags::Dead)
        && Energy && Energy->GetTier() == 2;
}

bool USamuraiCombatComponent::IsJustFinisherHyperArmorActive() const
{
    if (bShuttingDown || !ASC || ASC->HasMatchingGameplayTag(SamuraiTags::Dead)
        || ASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f
        || CurrentAction != ESamuraiActionId::Light4 || !ActiveAbility || !ActiveAbility->IsActive()) return false;
    const USamuraiJustComponent* Just = GetOwner()->FindComponentByClass<USamuraiJustComponent>();
    return Just && Just->bEnteredFromJust;
}

bool USamuraiCombatComponent::ResistsHitInterruption(const USamuraiEnemyMove* Move) const
{
    // Finisher armor belongs to the live action, not the depleted energy bar.
    // Unlike ordinary high-energy armor, it also resists the ground slam.
    return IsJustFinisherHyperArmorActive()
        || (IsHighEnergyHyperArmorActive() && (!Move || !Move->bBreaksHighEnergyArmor));
}

bool USamuraiCombatComponent::IsGuarding() const
{
    return !bShuttingDown && CurrentAction == ESamuraiActionId::Block
        && (CurrentPhase == ESamuraiActionPhase::Windup || CurrentPhase == ESamuraiActionPhase::Active);
}

bool USamuraiCombatComponent::IsGuardDefenseActive() const
{
    if (const USamuraiEnergyComponent* Energy = GetOwner()->FindComponentByClass<USamuraiEnergyComponent>())
        if (!Energy->CanBlock()) return false;
    return IsGuarding() && bBlockInputHeld && ActiveAbility && ASC && !IsHitReactionInputProtected()
        && CurrentPhase == ESamuraiActionPhase::Active && ASC->HasMatchingGameplayTag(SamuraiTags::Blocking)
        && !ASC->HasMatchingGameplayTag(SamuraiTags::Dead);
}

bool USamuraiCombatComponent::IsGuardActionProtected() const
{
    return !bShuttingDown && GetWorld() && ActiveAbility && CurrentAction == ESamuraiActionId::Block
        && GuardProtectedSerial == ActionSerial && GetWorld()->GetTimeSeconds() < GuardProtectedUntil;
}

void USamuraiCombatComponent::ClearGuardActionProtection()
{
    GuardProtectedSerial = INDEX_NONE;
    GuardProtectedUntil = 0.;
    bGuardReleasePending = false;
}

void USamuraiCombatComponent::UpdateGuardActionProtection()
{
    if (GuardProtectedSerial == INDEX_NONE) return;
    if (!GetWorld() || bShuttingDown || !ActiveAbility || CurrentAction != ESamuraiActionId::Block
        || GuardProtectedSerial != ActionSerial || !ASC || ASC->HasMatchingGameplayTag(SamuraiTags::Dead))
    {
        ClearGuardActionProtection();
        return;
    }
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (GetWorld()->GetTimeSeconds() < GuardProtectedUntil && Character
        && Character->GetCharacterMovement()->IsMovingOnGround()) return;
    const bool bRelease = bGuardReleasePending && !bBlockInputHeld;
    ClearGuardActionProtection();
    if (bRelease && ActiveAbility) ActiveAbility->ReleaseHeldAction();
}

bool USamuraiCombatComponent::IsBlockRecoilActive() const
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (!BlockRecoilRootMotionID || !Character) return false;
    const TSharedPtr<FRootMotionSource> Source = Character->GetCharacterMovement()->GetRootMotionSourceByID(BlockRecoilRootMotionID);
    return Source.IsValid() && !Source->Status.HasFlag(ERootMotionSourceStatusFlags::Finished)
        && !Source->Status.HasFlag(ERootMotionSourceStatusFlags::MarkedForRemoval);
}

float USamuraiCombatComponent::GetProtectedInputBufferSeconds() const
{
    float Duration = 0.f;
    if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
        if (IsBlockRecoilActive())
            if (const TSharedPtr<FRootMotionSource> Source = Character->GetCharacterMovement()->GetRootMotionSourceByID(BlockRecoilRootMotionID))
                Duration = FMath::Max(0.f, Source->GetDuration() - Source->GetTime()) + .15f;
    if (const USamuraiIncomingHitFeedbackComponent* Feedback = GetOwner()->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>())
        Duration = FMath::Max(Duration, Feedback->GetProtectedInputBufferSeconds());
    return Duration;
}

void USamuraiCombatComponent::ExtendProtectedInputBuffer()
{
    if (GetBufferedAction() == ESamuraiActionId::None || !GetWorld()) return;
    const float Duration = GetProtectedInputBufferSeconds();
    if (Duration > 0.f && BufferExpiresAt < GetWorld()->GetTimeSeconds() + Duration)
    {
        BufferExpiresAt = GetWorld()->GetTimeSeconds() + Duration;
        GetWorld()->GetTimerManager().SetTimer(BufferTimer, this, &USamuraiCombatComponent::ClearBuffer, Duration, false);
    }
}

void USamuraiCombatComponent::ClearBlockRecoil()
{
    const uint16 SourceID = BlockRecoilRootMotionID;
    BlockRecoilRootMotionID = 0;
    if (SourceID)
        if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
        {
            UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
            // Removing a grounded recoil must not clamp an external launch/fall
            // velocity when cleanup was triggered by a movement-mode change.
            if (!Movement->IsMovingOnGround())
                if (TSharedPtr<FRootMotionSource> Source = Movement->GetRootMotionSourceByID(SourceID))
                    Source->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::MaintainLastRootMotionVelocity;
            Movement->RemoveRootMotionSourceByID(SourceID);
        }
}

void USamuraiCombatComponent::OnOwnerMovementModeChanged(ACharacter* Character, EMovementMode PreviousMode, uint8 PreviousCustomMode)
{
    if (Character == GetOwner() && !Character->GetCharacterMovement()->IsMovingOnGround()) ClearBlockRecoil();
}

void USamuraiCombatComponent::UpdateBlockRecoil()
{
    if (!BlockRecoilRootMotionID) return;
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (bShuttingDown || !Character || !Character->GetController() || !ASC
        || ASC->HasMatchingGameplayTag(SamuraiTags::Dead) || !Character->GetCharacterMovement()->IsMovingOnGround()
        || !IsBlockRecoilActive()) ClearBlockRecoil();
}

void USamuraiCombatComponent::StartBlockRecoil(AActor* Instigator)
{
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !Character->HasAuthority() || !IsValid(Instigator) || Instigator == Character
        || !IsGuardDefenseActive() || !Character->GetCharacterMovement()->IsMovingOnGround()) return;
    // All contacts during one physical step share its original endpoint/time.
    // Repeated blocks neither add another source nor renew this source's life.
    if (IsBlockRecoilActive()) return;
    ClearBlockRecoil();
    const USamuraiEnemyAttackComponent* EnemyAttack = Instigator->FindComponentByClass<USamuraiEnemyAttackComponent>();
    const USamuraiEnemyMove* Move = EnemyAttack ? EnemyAttack->GetCurrentMove() : nullptr;
    const bool bMoveOverride = Move && FMath::IsFinite(Move->BlockRecoilDistance) && Move->BlockRecoilDistance > 0.f;
    const float Distance = bMoveOverride ? FMath::Clamp(Move->BlockRecoilDistance, 0.f, 400.f)
        : Config && FMath::IsFinite(Config->BlockRecoilDistance)
        ? FMath::Clamp(Config->BlockRecoilDistance, 0.f, 75.f) : 25.f;
    const float Duration = bMoveOverride && FMath::IsFinite(Move->BlockRecoilSeconds)
        ? FMath::Clamp(Move->BlockRecoilSeconds, .05f, .8f)
        : Config && FMath::IsFinite(Config->BlockRecoilDuration)
        ? FMath::Clamp(Config->BlockRecoilDuration, .05f, .3f) : .12f;
    if (Distance <= 0.f) return;
    const FVector Origin = Move && Move->GroundImpactDamageRadius > 0.f && EnemyAttack
        && EnemyAttack->LastGroundImpactSerial == EnemyAttack->AttackSerial
        ? EnemyAttack->LastGroundImpactPoint : Instigator->GetActorLocation();
    FVector Away = (Character->GetActorLocation() - Origin).GetSafeNormal2D();
    if (Away.IsNearlyZero()) Away = -Character->GetActorForwardVector().GetSafeNormal2D();
    if (Away.IsNearlyZero()) return;
    TSharedPtr<FRootMotionSource_ConstantForce> Recoil = MakeShared<FRootMotionSource_ConstantForce>();
    Recoil->InstanceName = TEXT("SamuraiBlockRecoil");
    Recoil->Priority = 400;
    Recoil->AccumulateMode = ERootMotionAccumulateMode::Override;
    Recoil->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
    Recoil->Settings.UnSetFlag(ERootMotionSourceSettingsFlags::DisablePartialEndTick);
    Recoil->Duration = Duration;
    Recoil->Force = Away * Distance / Duration;
    Recoil->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
    Recoil->FinishVelocityParams.ClampVelocity = 0.f;
    BlockRecoilRootMotionID = Character->GetCharacterMovement()->ApplyRootMotionSource(Recoil);
    if (BlockRecoilRootMotionID) ++BlockRecoilCount;
}

void USamuraiCombatComponent::ClearTapParryWindow()
{
    PendingTapParrySerial = INDEX_NONE;
    TapParrySerial = INDEX_NONE;
    TapParryWindowEndsAt = 0.;
}

float USamuraiCombatComponent::GetPrecisionParryWindowSeconds() const
{
    const USamuraiActionConfig* Definition = GetActionConfig(ESamuraiActionId::Parry);
    if (!Definition || !Definition->bEnabled || !Config
        || !FMath::IsFinite(Definition->AnimationPlayRate) || Definition->AnimationPlayRate <= 0.f) return 0.f;
    // Actions are preloaded by Initialize. A missing timeline must not silently
    // fall back to the logic duration: precision defense uses montage positions.
    const UAnimMontage* Montage = Definition->Montage.Get();
    if (!Montage || !FMath::IsFinite(Montage->RateScale) || Montage->RateScale <= 0.f
        || Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != Config->MontageSlot) return 0.f;
    float ActiveStart = -1.f, RecoveryStart = -1.f, End = -1.f;
    int32 MarkerCount = 0;
    for (const FAnimNotifyEvent& Event : Montage->Notifies)
    {
        const USamuraiActionPhaseNotify* Notify = Cast<USamuraiActionPhaseNotify>(Event.Notify);
        if (!Notify) continue;
        ++MarkerCount;
        const float Time = Event.GetTime();
        if (!FMath::IsFinite(Time) || Time < 0.f || !Event.IsBranchingPoint()) return 0.f;
        if (Notify->Phase == ESamuraiActionPhase::Active && ActiveStart < 0.f) ActiveStart = Time;
        else if (Notify->Phase == ESamuraiActionPhase::Recovery && RecoveryStart < 0.f) RecoveryStart = Time;
        else if (Notify->Phase == ESamuraiActionPhase::None && End < 0.f) End = Time;
        else return 0.f;
    }
    if (MarkerCount != 3 || !(ActiveStart > UE_KINDA_SMALL_NUMBER && RecoveryStart > ActiveStart + UE_KINDA_SMALL_NUMBER
        && End > RecoveryStart + UE_KINDA_SMALL_NUMBER && End <= Montage->GetPlayLength() + UE_KINDA_SMALL_NUMBER)) return 0.f;
    float InstanceRate = Definition->AnimationPlayRate;
    if (CurrentAction == ESamuraiActionId::Parry && CurrentPhase == ESamuraiActionPhase::Active
        && ActiveAbility && ActiveAbility->GetActionMontage() == Montage)
    {
        // Preserve the running ability's phase snapshot and any actual instance
        // rate change. This reads the same clock as precision contact validation.
        if (CurrentPhase == ESamuraiActionPhase::Active)
        {
            ActiveStart = ActiveAbility->GetPhaseSourceStart();
            RecoveryStart = ActiveAbility->GetPhaseSourceEnd();
        }
        if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
            if (const UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance())
                InstanceRate = Anim->Montage_GetPlayRate(Montage);
    }
    const float EffectiveRate = InstanceRate * Montage->RateScale;
    if (!FMath::IsFinite(EffectiveRate) || EffectiveRate <= 0.f) return 0.f;
    const float Duration = (RecoveryStart - ActiveStart) / EffectiveRate;
    return FMath::IsFinite(Duration * TapParryWindowScale) && Duration > 0.f ? Duration : 0.f;
}

float USamuraiCombatComponent::GetTapParryWindowSeconds() const
{
    return GetPrecisionParryWindowSeconds() * TapParryWindowScale;
}

bool USamuraiCombatComponent::IsTapParryWindowOpen() const
{
    return !bShuttingDown && GetWorld() && ASC && ActiveAbility && bBlockInputHeld
        && CurrentAction == ESamuraiActionId::Block
        && (CurrentPhase == ESamuraiActionPhase::Windup || CurrentPhase == ESamuraiActionPhase::Active)
        && TapParrySerial == ActionSerial && GetWorld()->GetTimeSeconds() < TapParryWindowEndsAt
        && !ASC->HasMatchingGameplayTag(SamuraiTags::Dead);
}

bool USamuraiCombatComponent::IsPrecisionInputWindowOpen() const
{
    return !bShuttingDown && GetWorld() && ASC && ActiveAbility
        && CurrentAction == ESamuraiActionId::Parry && GetWorld()->GetTimeSeconds() < PrecisionInputUntil
        && !ASC->HasMatchingGameplayTag(SamuraiTags::Dead);
}

bool USamuraiCombatComponent::IsTapParryFacing(const AActor* Instigator) const
{
    if (!IsValid(Instigator) || !IsValid(GetOwner()) || Instigator == GetOwner()) return false;
    const FVector ToThreat = (Instigator->GetActorLocation() - GetOwner()->GetActorLocation()).GetSafeNormal2D();
    const FVector Facing = GetOwner()->GetActorForwardVector().GetSafeNormal2D();
    if (ToThreat.IsNearlyZero() || Facing.IsNearlyZero()) return false;
    const float Cone = Config && FMath::IsFinite(Config->TapParryConeDegrees)
        ? FMath::Clamp(Config->TapParryConeDegrees, 0.f, 360.f) : 120.f;
    return FVector::DotProduct(Facing, ToThreat) >= FMath::Cos(FMath::DegreesToRadians(Cone * .5f));
}

void USamuraiCombatComponent::PlayGuardHit()
{
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
    if (!Anim || !Config || Config->GuardHitMontages.IsEmpty()) return;
    const int32 ReactionIndex = FMath::Max(0, BlockHitCount + TapParryCount - 1) % Config->GuardHitMontages.Num();
    UAnimMontage* Next = Config->GuardHitMontages[ReactionIndex].Get();
    if (!Next || Next->GetGroupName() != FName(TEXT("GuardReactionGroup")) || Next->HasRootMotion()) return;
    // Same group replaces the previous flinch. It never becomes a foreground GAS
    // action, takes no input locks, and cannot stop FullBody attack/parry montages.
    if (Anim->Montage_Play(Next, 1.f, EMontagePlayReturnType::MontageLength, 0.f, false) > 0.f) GuardHitMontage = Next;
}

void USamuraiCombatComponent::StopGuardHit()
{
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
        if (UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance())
            Anim->Montage_StopGroupByName(.06f, TEXT("GuardReactionGroup"));
    GuardHitMontage = nullptr;
}

bool USamuraiCombatComponent::TryDefendIncomingDamage(float Damage, AActor* Instigator, const FHitResult* Hit)
{
    if (!FMath::IsFinite(Damage) || Damage <= 0.f || !ASC || bShuttingDown) return false;
    // A confirmed contact is consumed exactly once. Subsequent hits during the
    // cinematic hold cannot restart its duration or queue another counter.
    if (bPrecisionHolding) return true;
    if (IsPrecisionInputWindowOpen()
        && ActiveAbility && IsValid(Instigator) && Instigator != GetOwner()
        && !ASC->HasMatchingGameplayTag(SamuraiTags::Invulnerable))
    {
        // The input window starts immediately; enemy-authored per-strike
        // permission still has to agree with the actual contact being resolved.
        USamuraiEnemyAttackComponent* EnemyAttack = Instigator->FindComponentByClass<USamuraiEnemyAttackComponent>();
        if (!EnemyAttack || EnemyAttack->CanPrecisionParryContact(GetOwner()))
        {
            StartPrecisionDefense(Instigator, Hit);
            // Establish the player's existing hold/counter handoff first. Enemy
            // cancellation then invalidates its contact lease immediately; the
            // old paused instance cannot be resumed into another damaging swing.
            if (bPrecisionHolding && EnemyAttack) EnemyAttack->OnPrecisionParried(GetOwner());
            return bPrecisionHolding;
        }
    }
    if (IsGuardDefenseActive() || IsTapParryWindowOpen())
    {
        USamuraiEnemyAttackComponent* EnemyAttack = IsValid(Instigator)
            ? Instigator->FindComponentByClass<USamuraiEnemyAttackComponent>() : nullptr;
        if (IsTapParryWindowOpen() && IsTapParryFacing(Instigator)
            && EnemyAttack && EnemyAttack->CanTapParryContact(GetOwner()))
        {
            // Consume before enemy callbacks: another contact in this frame may
            // still be blocked, but cannot reuse one press for another tap parry.
            ClearTapParryWindow();
            ClearBlockRecoil();
            ++TapParryCount;
            if (USamuraiEnergyComponent* Energy = GetOwner()->FindComponentByClass<USamuraiEnergyComponent>()) Energy->ConfirmTapParry();
            PlayGuardHit();
            EnemyAttack->OnTapParried(GetOwner());
            TapFollowupTarget=Instigator;
            TapFollowupUntil=GetWorld()->GetTimeSeconds()+(Config ? FMath::Clamp(Config->TapFollowupSeconds,.3f,2.f) : 1.15f);
            if (ASamuraiCharacter* Player=Cast<ASamuraiCharacter>(GetOwner()))
                if (Player->PrecisionFeedback) Player->PrecisionFeedback->ConfirmTap(Instigator,Hit);
            return true;
        }
        if (!IsGuardDefenseActive()) return false;
        ++BlockHitCount;
        PlayGuardHit();
        StartBlockRecoil(Instigator);
        // This contact was defended while energy was available. Establish its
        // recoil before spending the last energy disables subsequent blocks.
        if (USamuraiEnergyComponent* Energy = GetOwner()->FindComponentByClass<USamuraiEnergyComponent>()) Energy->ConfirmBlockHit();
        return true;
    }
    return false;
}

void USamuraiCombatComponent::StartPrecisionDefense(AActor* Instigator, const FHitResult* Hit)
{
    ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner());
    UAnimInstance* Anim = Character ? Character->GetMesh()->GetAnimInstance() : nullptr;
    UAnimMontage* Montage = ActiveAbility ? ActiveAbility->GetActionMontage() : nullptr;
    if (!Anim || !Montage || !Anim->Montage_IsPlaying(Montage) || !GetWorld()) return;
    ++PrecisionDefenseCount;
    if (Character->CombatAudio)
        Character->CombatAudio->ConfirmPrecision(ActionSerial,
            Hit ? FVector(Hit->bStartPenetrating ? Hit->Location : Hit->ImpactPoint) : Character->GetActorLocation());
    if (Character->Energy) Character->Energy->ConfirmPrecisionParry();
    PrecisionSerial = ActionSerial;
    PrecisionThreat = Instigator;
    bPrecisionHolding = true;
    const float Hold = Config ? FMath::Clamp(Config->PrecisionHoldSeconds, .03f, .5f) : .24f;
    PrecisionHoldUntil = GetWorld()->GetRealTimeSeconds() + Hold;
    Anim->Montage_Pause(Montage);
    Character->GetCharacterMovement()->Velocity.X = Character->GetCharacterMovement()->Velocity.Y = 0.f;
    if (ACharacter* Attacker = Cast<ACharacter>(Instigator))
    {
        UAnimInstance* OtherAnim = Attacker->GetMesh()->GetAnimInstance();
        UAnimMontage* OtherMontage = OtherAnim ? OtherAnim->GetCurrentActiveMontage() : nullptr;
        if (OtherMontage && OtherAnim->Montage_IsPlaying(OtherMontage))
            if (FAnimMontageInstance* Instance = OtherAnim->GetActiveInstanceForMontage(OtherMontage))
            {
                PausedThreatAnim = OtherAnim;
                PausedThreatMontage = OtherMontage;
                PausedThreatInstance = Instance->GetInstanceID();
                OtherAnim->Montage_Pause(OtherMontage);
            }
    }
    Character->SamuraiCamera->BeginPrecisionDefense(Instigator, Hold);
    if (Character->PrecisionFeedback) Character->PrecisionFeedback->Confirm(Instigator, Hold, Hit);
}

void USamuraiCombatComponent::ClearPrecisionHold(bool bEndCamera)
{
    const bool bWasHolding = bPrecisionHolding;
    if (ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner()))
        if (Character->PrecisionFeedback) Character->PrecisionFeedback->ReleaseSlowMotion();
    bPrecisionHolding = false;
    PrecisionHoldUntil = 0.;
    PrecisionSerial = INDEX_NONE;
    if (bWasHolding && CurrentAction == ESamuraiActionId::Parry && ActiveAbility)
        if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
            if (UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance())
                if (UAnimMontage* Montage = ActiveAbility->GetActionMontage()) Anim->Montage_Resume(Montage);
    if (UAnimInstance* OtherAnim = PausedThreatAnim.Get())
        if (UAnimMontage* OtherMontage = PausedThreatMontage.Get())
            if (FAnimMontageInstance* Instance = OtherAnim->GetActiveInstanceForMontage(OtherMontage))
                if (Instance->GetInstanceID() == PausedThreatInstance && !Instance->IsStopped()) OtherAnim->Montage_Resume(OtherMontage);
    PausedThreatAnim.Reset();
    PausedThreatMontage.Reset();
    PausedThreatInstance = INDEX_NONE;
    if (bEndCamera)
    {
        PrecisionThreat.Reset();
        if (ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner())) Character->SamuraiCamera->EndCombatPresentation();
    }
}

void USamuraiCombatComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    UpdateGuardActionProtection();
    UpdateBlockRecoil();
    ExtendProtectedInputBuffer();
    // This component also receives the owner's dilated DeltaTime. Expiry must use
    // real time, and must run before the unrelated precision-defense early return.
    if (bSlamHitStopActive && (bShuttingDown || !IsCounterSkill() || ActionSerial != SlamFeedbackSerial
        || !GetWorld() || GetWorld()->GetRealTimeSeconds() >= SlamHitStopUntil
        || (ASC && ASC->HasMatchingGameplayTag(SamuraiTags::Dead)))) ClearSlamHitStop();
    UpdateCounterActionClock();
    if (!bPrecisionHolding) return;
    if (!ASC || bShuttingDown || CurrentAction != ESamuraiActionId::Parry || ActionSerial != PrecisionSerial
        || ASC->HasMatchingGameplayTag(SamuraiTags::Dead)) { ClearPrecisionHold(true); return; }
    if (GetWorld()->GetRealTimeSeconds() < PrecisionHoldUntil) return;
    AActor* Threat = PrecisionThreat.Get();
    const UAbilitySystemComponent* ThreatASC = IsValid(Threat) ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Threat, true) : nullptr;
    if (!IsValid(Threat) || (ThreatASC && ThreatASC->HasMatchingGameplayTag(SamuraiTags::Dead))) { ClearPrecisionHold(true); return; }
    const FVector Direction = (Threat->GetActorLocation() - GetOwner()->GetActorLocation()).GetSafeNormal2D();
    ClearPrecisionHold(false);
    // This transition is granted only by a confirmed defense, not by the public
    // matrix or an arbitrary Skill button press during the parry animation.
    TGuardValue<bool> CounterGuard(bStartingCounter, true);
    if (ActivatePrepared(ESamuraiActionId::Counter, Direction))
    {
        bCounterSkill = true;
        ++CounterSkillCount;
        if (ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner()))
        {
            if (Character->CombatFeedback) Character->CombatFeedback->BeginCounter(ActionSerial);
            Character->SamuraiCamera->BeginAerialCounter(Threat);
        }
    }
    else ClearPrecisionHold(true);
}

void USamuraiCombatComponent::CleanupCounter()
{
    ClearSlamHitStop();
    ClearCounterActionClock();
    ASamuraiCharacter* SourceCharacter = Cast<ASamuraiCharacter>(GetOwner());
    USamuraiCombatFeedbackComponent* Feedback = SourceCharacter ? SourceCharacter->CombatFeedback.Get() : nullptr;
    if (Feedback) Feedback->EndCounter(ActionSerial, bShuttingDown);
    const bool bReleaseCommittedSlams = !bShuttingDown && CurrentPhase == ESamuraiActionPhase::Recovery
        && ASC && !ASC->HasMatchingGameplayTag(SamuraiTags::Dead);
    for (const auto& Victim : CounterVictims)
        if (Victim.IsValid())
        {
            // Once an actual Slam has committed, moving out of Recovery must
            // not undo its physical consequence. The reaction owns the swept
            // fall/rebound; feedback owns its bounded, one-shot landing receipt.
            if (bReleaseCommittedSlams && Victim->GetCounterSource() == GetOwner()
                && Victim->ActiveCounterSerial == ActionSerial
                && (Victim->bSlamGroundImpactArmed || Victim->State == ESamuraiAirborneReactionState::Rebounding))
                continue;
            if (Feedback) Victim->OnSlamGroundImpact.RemoveDynamic(Feedback, &USamuraiCombatFeedbackComponent::HandleSlamGroundImpact);
            Victim->CancelCounterReaction(GetOwner(), ActionSerial);
        }
    CounterVictims.Reset();
    if (ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner()))
    {
        if (USamuraiMovementComponent* Movement = Cast<USamuraiMovementComponent>(Character->GetCharacterMovement()))
            Movement->EndAerialRootMotion(ActionSerial);
        Character->SamuraiCamera->EndCombatPresentation();
    }
    bCounterSkill = false;
    PrecisionThreat.Reset();
}

float USamuraiCombatComponent::GetCounterAnimationSourceTime(float* OutSourcePlayRate) const
{
    if (OutSourcePlayRate) *OutSourcePlayRate = 0.f;
    if (!ActiveAbility) return -1.f;
    const UAnimMontage* Montage = ActiveAbility->GetActionMontage();
    const float TrackPosition = ActiveAbility->GetMontagePosition();
    if (!Montage || !FMath::IsFinite(TrackPosition) || Montage->SlotAnimTracks.IsEmpty()) return -1.f;
    if (const FAnimSegment* Segment = Montage->SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(TrackPosition))
    {
        if (OutSourcePlayRate)
        {
            const ACharacter* Character = Cast<ACharacter>(GetOwner());
            const UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
            // Include both montage and sequence/segment rates. World delta and
            // actor baseline dilation are applied separately by the clock guard.
            const float Rate = Anim ? Anim->Montage_GetPlayRate(Montage) * Montage->RateScale * Segment->GetValidPlayRate() : 0.f;
            if (FMath::IsFinite(Rate) && Rate > 0.f) *OutSourcePlayRate = Rate;
        }
        const float SourcePosition = Segment->ConvertTrackPosToAnimPos(TrackPosition);
        return FMath::IsFinite(SourcePosition) ? SourcePosition : -1.f;
    }
    return -1.f;
}

void USamuraiCombatComponent::StartCounterActionClock(AActor* Victim, const USamuraiActionConfig* Definition)
{
    if (!Definition || !GetWorld() || bShuttingDown || !IsCounterSkill()
        || CurrentPhase != ESamuraiActionPhase::Active || !IsValid(GetOwner()) || !IsValid(Victim)
        || bSlamHitStopActive || SlamFeedbackSerial == ActionSerial) return;
    const USamuraiAirborneReactionComponent* Reaction = Victim->FindComponentByClass<USamuraiAirborneReactionComponent>();
    if (!Reaction || !Reaction->IsAirborne() || Reaction->GetCounterSource() != GetOwner()
        || Reaction->ActiveCounterSerial != ActionSerial) return;

    if (CounterActionClockSerial == ActionSerial)
    {
        // A later real launch joins this clock; it cannot restart the close-up or
        // revive a lease that timed out, was cancelled, or yielded to another system.
        if (bCounterActionClockActive)
        {
            AddCounterActionClockActor(Victim);
            UpdateCounterActionClock();
        }
        return;
    }

    const float SourceTime = GetCounterAnimationSourceTime();
    const float Start = FMath::IsFinite(Definition->CounterHeroBeatStartSource)
        ? FMath::Max(0.f, Definition->CounterHeroBeatStartSource) : .40f;
    const float End = FMath::IsFinite(Definition->CounterHeroBeatEndSource)
        ? Definition->CounterHeroBeatEndSource : .76f;
    const float MinimumScale = FMath::IsFinite(Definition->CounterHeroBeatMinimumScale)
        ? FMath::Clamp(Definition->CounterHeroBeatMinimumScale, .2f, 1.f) : .45f;
    const bool bEnableHeroBeat = End > Start + .002f && MinimumScale < 1.f;
    // The windows never overlap. Retain one baseline even during the 1x gap,
    // rather than snapshotting the lift's temporary value for a second lease.
    const float DescentStart = FMath::Max(bEnableHeroBeat ? End : 0.f,
        FMath::IsFinite(Definition->CounterDescentBoostStartSource) ? Definition->CounterDescentBoostStartSource : .78f);
    // Derive the safety boundary from the actual montage, so moving a Slam
    // notify earlier cannot silently accelerate its damage-bearing pose samples.
    float FirstSlamSource = -1.f;
    const UAnimMontage* Montage = ActiveAbility ? ActiveAbility->GetActionMontage() : nullptr;
    if (Montage && !Montage->SlotAnimTracks.IsEmpty())
    {
        for (const FAnimNotifyEvent& Event : Montage->Notifies)
        {
            const USamuraiHitWindowNotifyState* Window = Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass.Get());
            if (!Window || Window->HitGroup != TEXT("Slam") || !FMath::IsFinite(Window->DamageMultiplier) || Window->DamageMultiplier <= 0.f) continue;
            const FAnimSegment* Segment = Montage->SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(Event.GetTriggerTime());
            if (!Segment) continue;
            const float SlamSource = Segment->ConvertTrackPosToAnimPos(Event.GetTriggerTime());
            if (FMath::IsFinite(SlamSource) && SlamSource >= 0.f && (FirstSlamSource < 0.f || SlamSource < FirstSlamSource))
                FirstSlamSource = SlamSource;
        }
    }
    const float RequestedDescentEnd = FMath::IsFinite(Definition->CounterDescentBoostEndSource)
        ? Definition->CounterDescentBoostEndSource : 1.14f;
    const float DescentEnd = FMath::Min(RequestedDescentEnd, FirstSlamSource - .05f);
    const float MaximumScale = FMath::IsFinite(Definition->CounterDescentBoostMaximumScale)
        ? FMath::Clamp(Definition->CounterDescentBoostMaximumScale, 1.f, 2.5f) : 1.9f;
    const bool bEnableDescent = FirstSlamSource >= 0.f && DescentEnd > DescentStart + .002f && MaximumScale > 1.f;
    const float ClockEnd = FMath::Max(bEnableHeroBeat ? End : 0.f, bEnableDescent ? DescentEnd : 0.f);
    if (SourceTime < 0.f || SourceTime >= ClockEnd || (!bEnableHeroBeat && !bEnableDescent)) return;

    ClearCounterActionClock();
    CounterActionClockSerial = ActionSerial;
    bClockHeroBeatEnabled = bEnableHeroBeat;
    bClockDescentBoostEnabled = bEnableDescent;
    bClockHeroBeatCounted = false;
    bClockDescentBoostCounted = false;
    CounterClockEndSource = ClockEnd;
    HeroBeatStartSource = Start;
    HeroBeatEndSource = End;
    HeroBeatRampSource = FMath::Clamp(FMath::IsFinite(Definition->CounterHeroBeatRampSource)
        ? Definition->CounterHeroBeatRampSource : .04f, .001f, FMath::Max(.001f, (End - Start) * .5f));
    HeroBeatMinimumScale = MinimumScale;
    DescentBoostStartSource = DescentStart;
    DescentBoostEndSource = DescentEnd;
    DescentBoostRampSource = FMath::Clamp(FMath::IsFinite(Definition->CounterDescentBoostRampSource)
        ? Definition->CounterDescentBoostRampSource : .04f, .001f, FMath::Max(.001f, (DescentEnd - DescentStart) * .5f));
    DescentBoostMaximumScale = MaximumScale;
    CounterClockLastSource = SourceTime;
    const float MaximumRealSeconds = FMath::IsFinite(Definition->CounterHeroBeatMaximumRealSeconds)
        ? FMath::Clamp(Definition->CounterHeroBeatMaximumRealSeconds, .25f, 10.f) : 2.5f;
    CounterClockFailsafeUntil = GetWorld()->GetRealTimeSeconds() + MaximumRealSeconds;
    bCounterActionClockActive = true;
    if (!AddCounterActionClockActor(GetOwner()) || !AddCounterActionClockActor(Victim))
    {
        ClearCounterActionClock();
        return;
    }
    UpdateCounterActionClock();
}

bool USamuraiCombatComponent::AddCounterActionClockActor(AActor* Actor)
{
    if (!bCounterActionClockActive || !IsValid(Actor) || Actor->IsActorBeingDestroyed()) return false;
    if (CounterActionClockActors.ContainsByPredicate([Actor](const FCounterActionClockActor& Entry) { return Entry.Actor.Get() == Actor; })) return true;
    const float Previous = Actor->CustomTimeDilation;
    if (!FMath::IsFinite(Previous) || Previous < 0.f) return false;
    FCounterActionClockActor& Entry = CounterActionClockActors.AddDefaulted_GetRef();
    Entry.Actor = Actor;
    Entry.PreviousDilation = Previous;
    Entry.AppliedDilation = Previous * CounterActionClockScale;
    Actor->CustomTimeDilation = Entry.AppliedDilation;

    // Source pose/root motion and each leased capsule reaction must consume the
    // same newly sampled envelope on this frame. Only remove prerequisites we add.
    const auto DependOnBeat = [this](UActorComponent* Component)
    {
        if (Component && Component != this && !Component->PrimaryComponentTick.GetPrerequisites().Contains(FTickPrerequisite(this, PrimaryComponentTick)))
        {
            Component->AddTickPrerequisiteComponent(this);
            CounterActionClockTickDependents.Add(Component);
        }
    };
    DependOnBeat(Actor->FindComponentByClass<USamuraiAirborneReactionComponent>());
    if (ACharacter* Character = Cast<ACharacter>(Actor)) DependOnBeat(Character->GetCharacterMovement());
    return true;
}

void USamuraiCombatComponent::UpdateCounterActionClock()
{
    if (!bCounterActionClockActive) return;
    if (bShuttingDown || !IsCounterSkill() || CurrentPhase != ESamuraiActionPhase::Active
        || ActionSerial != CounterActionClockSerial || !IsValid(GetOwner()) || GetOwner()->IsActorBeingDestroyed()
        || !GetWorld() || GetWorld()->GetRealTimeSeconds() >= CounterClockFailsafeUntil || bSlamHitStopActive
        || !ASC || ASC->HasMatchingGameplayTag(SamuraiTags::Dead))
    {
        ClearCounterActionClock();
        return;
    }
    float SourcePlayRate = 0.f;
    const float SourceTime = GetCounterAnimationSourceTime(&SourcePlayRate);
    if (SourceTime < 0.f || SourceTime + .0001f < CounterClockLastSource || SourceTime >= CounterClockEndSource)
    {
        ClearCounterActionClock();
        return;
    }

    // A new external dilation owns that actor now. Yield the whole synchronized
    // beat, preserving the new value and restoring only our other owned values.
    for (const FCounterActionClockActor& Entry : CounterActionClockActors)
        if (const AActor* Actor = Entry.Actor.Get())
            if (!FMath::IsNearlyEqual(Actor->CustomTimeDilation, Entry.AppliedDilation, 1.e-6f))
            {
                ClearCounterActionClock();
                return;
            }

    bool bHasSource = false;
    bool bHasVictim = false;
    float SourceBaselineDilation = 1.f;
    for (int32 Index = CounterActionClockActors.Num() - 1; Index >= 0; --Index)
    {
        const FCounterActionClockActor& Entry = CounterActionClockActors[Index];
        AActor* Actor = Entry.Actor.Get();
        if (Actor == GetOwner())
        {
            bHasSource = true;
            SourceBaselineDilation = Entry.PreviousDilation;
            continue;
        }
        const USamuraiAirborneReactionComponent* Reaction = IsValid(Actor)
            ? Actor->FindComponentByClass<USamuraiAirborneReactionComponent>() : nullptr;
        const UAbilitySystemComponent* VictimASC = IsValid(Actor)
            ? UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor, true) : nullptr;
        const bool bDead = VictimASC && (VictimASC->HasMatchingGameplayTag(SamuraiTags::Dead)
            || (VictimASC->HasAttributeSetForAttribute(USamuraiCombatAttributeSet::GetHealthAttribute())
                && VictimASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f));
        if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || bDead || !Reaction || !Reaction->IsAirborne()
            || Reaction->GetCounterSource() != GetOwner() || Reaction->ActiveCounterSerial != CounterActionClockSerial)
        {
            if (Actor && FMath::IsNearlyEqual(Actor->CustomTimeDilation, Entry.AppliedDilation, 1.e-6f))
                Actor->CustomTimeDilation = Entry.PreviousDilation;
            CounterActionClockActors.RemoveAtSwap(Index);
        }
        else bHasVictim = true;
    }
    if (!bHasSource || !bHasVictim)
    {
        ClearCounterActionClock();
        return;
    }

    const auto Ease = [](float Alpha)
    {
        const float T = FMath::Clamp(Alpha, 0.f, 1.f);
        return T * T * (3.f - 2.f * T);
    };
    bCounterHeroBeatActive = bClockHeroBeatEnabled && SourceTime < HeroBeatEndSource;
    CounterHeroBeatScale = 1.f;
    if (bCounterHeroBeatActive)
    {
        const float EaseIn = Ease((SourceTime - HeroBeatStartSource) / HeroBeatRampSource);
        const float EaseOut = Ease((HeroBeatEndSource - SourceTime) / HeroBeatRampSource);
        CounterHeroBeatScale = FMath::Lerp(1.f, HeroBeatMinimumScale, EaseIn * EaseOut);
    }
    if (CounterHeroBeatScale < 1.f - KINDA_SMALL_NUMBER && !bClockHeroBeatCounted)
    {
        bClockHeroBeatCounted = true;
        ++CounterHeroBeatCount;
    }
    CounterDescentBoostScale = 1.f;
    if (bClockDescentBoostEnabled && SourceTime >= DescentBoostStartSource && SourceTime < DescentBoostEndSource)
    {
        const float EaseIn = Ease((SourceTime - DescentBoostStartSource) / DescentBoostRampSource);
        const float EaseOut = Ease((DescentBoostEndSource - SourceTime) / DescentBoostRampSource);
        CounterDescentBoostScale = FMath::Lerp(1.f, DescentBoostMaximumScale, EaseIn * EaseOut);
        // CMC and reactions will tick after us using this frame's WORLD delta,
        // which already includes global time dilation. Do not let a 30 Hz frame
        // cross the end of acceleration and open the Slam window still boosted.
        const float BaseSourceAdvance = GetWorld()->GetDeltaSeconds() * SourceBaselineDilation * SourcePlayRate;
        if (!FMath::IsFinite(BaseSourceAdvance) || BaseSourceAdvance <= 0.f)
            CounterDescentBoostScale = 1.f;
        else
            CounterDescentBoostScale = FMath::Min(CounterDescentBoostScale,
                FMath::Max(1.f, (DescentBoostEndSource - SourceTime) / BaseSourceAdvance));
        // If even baseline motion crosses the boundary, run that frame at 1x.
        // This protects our added speed; it does not claim to repair pose sampling
        // through arbitrary editor stalls or externally accelerated baselines.
    }
    bCounterDescentBoostActive = CounterDescentBoostScale > 1.f + KINDA_SMALL_NUMBER;
    if (bCounterDescentBoostActive && !bClockDescentBoostCounted)
    {
        bClockDescentBoostCounted = true;
        ++CounterDescentBoostCount;
    }
    CounterActionClockScale = CounterHeroBeatScale * CounterDescentBoostScale;
    CounterClockLastSource = SourceTime;
    for (FCounterActionClockActor& Entry : CounterActionClockActors)
        if (AActor* Actor = Entry.Actor.Get())
        {
            Entry.AppliedDilation = Entry.PreviousDilation * CounterActionClockScale;
            Actor->CustomTimeDilation = Entry.AppliedDilation;
        }
}

void USamuraiCombatComponent::ClearCounterActionClock()
{
    bCounterActionClockActive = false;
    bCounterHeroBeatActive = false;
    CounterHeroBeatScale = 1.f;
    bCounterDescentBoostActive = false;
    CounterDescentBoostScale = 1.f;
    CounterActionClockScale = 1.f;
    CounterClockLastSource = -1.f;
    CounterClockFailsafeUntil = 0.;
    // Retain CounterActionClockSerial: this activation cannot earn a second beat.
    for (const FCounterActionClockActor& Entry : CounterActionClockActors)
        if (AActor* Actor = Entry.Actor.Get())
            if (FMath::IsNearlyEqual(Actor->CustomTimeDilation, Entry.AppliedDilation, 1.e-6f))
                Actor->CustomTimeDilation = Entry.PreviousDilation;
    CounterActionClockActors.Reset();
    for (const auto& Component : CounterActionClockTickDependents)
        if (Component.IsValid()) Component->RemoveTickPrerequisiteComponent(this);
    CounterActionClockTickDependents.Reset();
}

void USamuraiCombatComponent::StartSlamHitStop(AActor* Victim, const USamuraiActionConfig* Definition)
{
    // A lethal GE is allowed to destroy its victim synchronously. The source
    // still receives this confirmed contact beat; invalid targets are not leased.
    if (!Definition || !GetWorld() || bShuttingDown || !IsCounterSkill()) return;
    // Separate time leases must never snapshot one another's temporary scale.
    // This also protects against a designer moving the source windows to overlap.
    ClearCounterActionClock();
    if (SlamFeedbackSerial == ActionSerial)
    {
        // A cleave may hit several enemies, but never multiply/extend the pulse.
        if (bSlamHitStopActive && GetWorld()->GetRealTimeSeconds() < SlamHitStopUntil) AddSlamHitStopActor(Victim);
        return;
    }
    ClearSlamHitStop();
    SlamFeedbackSerial = ActionSerial;
    const float Duration = FMath::IsFinite(Definition->CounterSlamHitStopSeconds)
        ? FMath::Clamp(Definition->CounterSlamHitStopSeconds, 0.f, .15f) : .075f;
    SlamHitStopScale = FMath::IsFinite(Definition->CounterSlamTimeScale)
        ? FMath::Clamp(Definition->CounterSlamTimeScale, .01f, 1.f) : .03f;
    if (Duration <= 0.f || SlamHitStopScale >= 1.f) return;
    bSlamHitStopActive = true;
    SlamHitStopUntil = GetWorld()->GetRealTimeSeconds() + Duration;
    ++SlamHitStopCount;
    AddSlamHitStopActor(GetOwner());
    AddSlamHitStopActor(Victim);
    // Keep every still-owned airborne victim on the same local clock as the root
    // motion. Unrelated world actors and the camera remain responsive.
    for (const auto& Reaction : CounterVictims)
        if (Reaction.IsValid() && Reaction->IsAirborne() && Reaction->GetCounterSource() == GetOwner()
            && Reaction->ActiveCounterSerial == ActionSerial) AddSlamHitStopActor(Reaction->GetOwner());
}

void USamuraiCombatComponent::AddSlamHitStopActor(AActor* Actor)
{
    if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || !bSlamHitStopActive
        || SlamHitStopActors.ContainsByPredicate([Actor](const FSlamHitStopActor& Entry) { return Entry.Actor.Get() == Actor; })) return;
    const float Previous = Actor->CustomTimeDilation;
    if (!FMath::IsFinite(Previous) || Previous < 0.f) return;
    FSlamHitStopActor& Entry = SlamHitStopActors.AddDefaulted_GetRef();
    Entry.Actor = Actor;
    Entry.PreviousDilation = Previous;
    Entry.AppliedDilation = Previous * SlamHitStopScale;
    Actor->CustomTimeDilation = Entry.AppliedDilation;

    const auto DependOnExpiry = [this](UActorComponent* Component)
    {
        if (Component && Component != this && !Component->PrimaryComponentTick.GetPrerequisites().Contains(FTickPrerequisite(this, PrimaryComponentTick)))
        {
            Component->AddTickPrerequisiteComponent(this);
            SlamHitStopTickDependents.Add(Component);
        }
    };
    DependOnExpiry(Actor->FindComponentByClass<USamuraiAirborneReactionComponent>());
    if (ACharacter* Character = Cast<ACharacter>(Actor)) DependOnExpiry(Character->GetCharacterMovement());
}

void USamuraiCombatComponent::ClearSlamHitStop()
{
    bSlamHitStopActive = false;
    SlamHitStopUntil = 0.;
    for (const FSlamHitStopActor& Entry : SlamHitStopActors)
        if (AActor* Actor = Entry.Actor.Get())
            // Do not overwrite a newer external slow-motion setting.
            if (FMath::IsNearlyEqual(Actor->CustomTimeDilation, Entry.AppliedDilation, 1.e-6f)) Actor->CustomTimeDilation = Entry.PreviousDilation;
    SlamHitStopActors.Reset();
    for (const auto& Component : SlamHitStopTickDependents)
        if (Component.IsValid()) Component->RemoveTickPrerequisiteComponent(this);
    SlamHitStopTickDependents.Reset();
}
