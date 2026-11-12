#include "SamuraiCombatComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiGameplayAbility.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatTags.h"
#include "SamuraiDamageEffect.h"
#include "SamuraiAirborneReactionComponent.h"
#include "Samurai/SamuraiMovementComponent.h"
#include "Samurai/SamuraiWeaponTraceComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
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
}

void USamuraiCombatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    bShuttingDown = true;
    ClearSlamHitStop();
    bBlockInputHeld = false;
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
    if (bShuttingDown || (ASC && ASC->HasMatchingGameplayTag(SamuraiTags::Dead))) return false;
    if (CurrentAction == ESamuraiActionId::Block) return true;
    const USamuraiActionConfig* Definition = GetActionConfig(CurrentAction);
    return !Definition || Definition->bAllowMovement;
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
    if (!ASC || !ASC->AbilityActorInfo.IsValid() || bShuttingDown || ASC->HasMatchingGameplayTag(SamuraiTags::Dead)) return false;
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
    // Input lock is deliberately local to arbitration. Death/external GAS
    // cancellation must still release every movement/camera/reaction resource.
    if (CurrentAction == ESamuraiActionId::Counter && CurrentPhase != ESamuraiActionPhase::Recovery)
        return ESamuraiActionResponse::Deny;
    const USamuraiActionConfig* Current = GetActionConfig(CurrentAction);
    if (Id == ESamuraiActionId::Move && CurrentPhase == ESamuraiActionPhase::Recovery
        && Current && Current->bAllowRecoveryMoveCancel && GetBufferedAction() == ESamuraiActionId::None
        && (CurrentAction == ESamuraiActionId::Block || CurrentAction == ESamuraiActionId::Counter))
        return ESamuraiActionResponse::Interrupt;
    // Walking is an input within guard, never a competing foreground ability.
    if (CurrentAction == ESamuraiActionId::Block && Id == ESamuraiActionId::Move) return ESamuraiActionResponse::Deny;
    if (Id == ESamuraiActionId::Parry)
        return IsGuarding() && bBlockInputHeld ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Deny;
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
    if (Id == ESamuraiActionId::None || bTransitioning || bShuttingDown || !Config) return false;
    if (Id == ESamuraiActionId::Block) bBlockInputHeld = true;
    // Move and Block are held inputs, not repeat-fire inputs. Recovery may be deliberately restarted.
    if (CurrentAction == Id && (Id == ESamuraiActionId::Move || Id == ESamuraiActionId::Block)
        && CurrentPhase != ESamuraiActionPhase::Recovery)
    {
        HeldActions.Add(Id);
        return true;
    }
    const USamuraiActionConfig* Incoming = GetActionConfig(Id);
    if (!Incoming) return false;
    const ESamuraiActionResponse Response = GetResponseForAction(Id);
    if (Response == ESamuraiActionResponse::Deny || !Preflight(Id, Direction)) return false;
    if (Response == ESamuraiActionResponse::Buffer)
    {
        const USamuraiActionConfig* Existing = GetActionConfig(GetBufferedAction());
        if (Existing && static_cast<uint8>(Existing->Layer) > static_cast<uint8>(Incoming->Layer)) return false;
        // RequestAction is a discrete press. A second actual press refreshes the
        // same single slot; held movement is submitted through its own API.
        BufferedAction = Id;
        BufferedDirection = Direction;
        BufferExpiresAt = GetWorld()->GetTimeSeconds() + Config->InputBufferSeconds;
        GetWorld()->GetTimerManager().SetTimer(BufferTimer, this, &USamuraiCombatComponent::ClearBuffer, FMath::Max(0.01f, Config->InputBufferSeconds), false);
        return true;
    }
    return ActivatePrepared(Id, Direction);
}

bool USamuraiCombatComponent::ActivatePrepared(ESamuraiActionId Id, FVector Direction)
{
    // Preflight is performed before cancellation; this project has no cost/cooldown side effects.
    // TryActivateAbility still validates again. If it fails, leave a clean, movable idle state.
    if (!Preflight(Id, Direction) || (ActiveAbility && !ActiveAbility->CanBeCanceled())) return false;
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
        HeldActions.Remove(Id);
        if (Trace) Trace->EndSwing();
        return false;
    }
    return true;
}

bool USamuraiCombatComponent::RequestLightAttack()
{
    if (bBlockInputHeld && IsGuarding()) return RequestAction(ESamuraiActionId::Parry);
    ESamuraiActionId Base = CurrentAction;
    if (!SamuraiCombat::IsLight(Base))
    {
        Base = GetWorld() && Config && GetWorld()->GetTimeSeconds() - LastLightEndedAt <= Config->ComboResetSeconds
            ? LastLightAction : ESamuraiActionId::None;
    }
    return RequestAction(SamuraiCombat::NextLight(Base));
}

void USamuraiCombatComponent::ReleaseAction(ESamuraiActionId Id)
{
    if (Id == ESamuraiActionId::Block) bBlockInputHeld = false;
    HeldActions.Remove(Id);
    if (BufferedAction == Id) ClearBuffer();
    if (CurrentAction == Id && ActiveAbility) ActiveAbility->ReleaseHeldAction();
}

void USamuraiCombatComponent::NotifyLanded()
{
    if (CurrentAction == ESamuraiActionId::Jump && ActiveAbility) ActiveAbility->Landed();
}

void USamuraiCombatComponent::CancelCurrentAction()
{
    ClearSlamHitStop();
    bBlockInputHeld = false;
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
    if (Id != ESamuraiActionId::Block) StopGuardHit();
    EndDamageWindow();
    HitActorsByGroup.Reset();
    ActiveAbility = Ability;
    CurrentAction = Id;
    CurrentPhase = ESamuraiActionPhase::None;
    ActionStartYaw = GetOwner() ? GetOwner()->GetActorRotation().Yaw : 0.f;
    ++ActionSerial;
    bCounterSkill = Id == ESamuraiActionId::Counter;
    if (Id != ESamuraiActionId::Move && !SamuraiCombat::IsLight(Id)) LastLightAction = ESamuraiActionId::None;
}

void USamuraiCombatComponent::AbilityPhaseChanged(USamuraiGameplayAbility* Ability, ESamuraiActionPhase Phase)
{
    if (Ability != ActiveAbility) return;
    const int32 ExpectedSerial = ActionSerial;
    CurrentPhase = Phase;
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
            if (GetResponseForAction(Buffered) == ESamuraiActionResponse::Interrupt)
            {
                const FVector Direction = BufferedDirection;
                ClearBuffer();
                if (ActivatePrepared(Buffered, Direction)) return;
            }
            else return; // A live explicit press always outranks a held direction.
        }
    }
    else if (BufferedAction != ESamuraiActionId::None) ClearBuffer();

    if (CurrentAction == ESamuraiActionId::None && bBlockInputHeld)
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
    const float Amount = FMath::Max(0.f, Definition->Damage) * DamageWindowMultiplier;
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
    // Confirm against the actual attribute result, not a trace overlap or montage
    // notify. Death and targets without an airborne component still deserve impact
    // feedback; guarding, immunity, zero damage and stale callbacks do not.
    if (After < Before && SwingId == ActionSerial && IsCounterSkill())
    {
        ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner());
        if (After > 0.f && IsValid(Hit.GetActor()))
          if (USamuraiAirborneReactionComponent* Reaction = Hit.GetActor()->FindComponentByClass<USamuraiAirborneReactionComponent>())
        {
            const float Rate = FMath::Max(.01f, Definition->AnimationPlayRate * (ActiveAbility && ActiveAbility->GetActionMontage() ? ActiveAbility->GetActionMontage()->RateScale : 1.f));
            if (AppliedGroup == TEXT("Launch") && Reaction->LaunchFromCounter(GetOwner(), ActionSerial,
                Definition->CounterLaunchHeight, Definition->CounterRiseSeconds / Rate, Definition->CounterHoldSeconds / Rate, Definition->CounterLaunchForward))
            {
                CounterVictims.AddUnique(Reaction);
                if (Character) Character->SamuraiCamera->NotifyCounterLaunch(Hit.GetActor());
            }
            else if (AppliedGroup == TEXT("Slam"))
                Reaction->SlamFromCounter(GetOwner(), ActionSerial, Definition->CounterSlamSeconds / Rate);
        }
        if (AppliedGroup == TEXT("Slam"))
        {
            StartSlamHitStop(Hit.GetActor(), Definition);
            if (Character) Character->SamuraiCamera->NotifyCounterSlam(Hit.GetActor());
        }
    }
}

void USamuraiCombatComponent::OnHealthChanged(const FOnAttributeChangeData& Data)
{
    if (Data.NewValue > 0.f || !ASC || bShuttingDown) return;
    ClearSlamHitStop();
    bBlockInputHeld = false;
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
    if (ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner())) Character->SamuraiCamera->EndCombatPresentation(true);
}

bool USamuraiCombatComponent::IsGuarding() const
{
    return !bShuttingDown && CurrentAction == ESamuraiActionId::Block
        && (CurrentPhase == ESamuraiActionPhase::Windup || CurrentPhase == ESamuraiActionPhase::Active);
}

void USamuraiCombatComponent::PlayGuardHit()
{
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
    if (!Anim || !Config || Config->GuardHitMontages.IsEmpty()) return;
    UAnimMontage* Next = Config->GuardHitMontages[(BlockHitCount - 1) % Config->GuardHitMontages.Num()].Get();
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

bool USamuraiCombatComponent::TryDefendIncomingDamage(float Damage, AActor* Instigator)
{
    if (!FMath::IsFinite(Damage) || Damage <= 0.f || !ASC || bShuttingDown) return false;
    // A confirmed contact is consumed exactly once. Subsequent hits during the
    // cinematic hold cannot restart its duration or queue another counter.
    if (bPrecisionHolding) return true;
    if (CurrentAction == ESamuraiActionId::Parry && CurrentPhase == ESamuraiActionPhase::Active
        && ActiveAbility && IsValid(Instigator) && Instigator != GetOwner()
        && !ASC->HasMatchingGameplayTag(SamuraiTags::Invulnerable))
    {
        // Both phase and actual montage time must agree (also rejects a stopped
        // montage that has not yet delivered its final cancellation callback).
        const float Time = ActiveAbility->GetMontagePosition();
        if (Time >= ActiveAbility->GetPhaseSourceStart() && Time < ActiveAbility->GetPhaseSourceEnd())
        {
            StartPrecisionDefense(Instigator);
            return bPrecisionHolding;
        }
    }
    if (IsGuarding() && CurrentPhase == ESamuraiActionPhase::Active && ASC->HasMatchingGameplayTag(SamuraiTags::Blocking))
    {
        ++BlockHitCount;
        PlayGuardHit();
        return true;
    }
    return false;
}

void USamuraiCombatComponent::StartPrecisionDefense(AActor* Instigator)
{
    ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner());
    UAnimInstance* Anim = Character ? Character->GetMesh()->GetAnimInstance() : nullptr;
    UAnimMontage* Montage = ActiveAbility ? ActiveAbility->GetActionMontage() : nullptr;
    if (!Anim || !Montage || !Anim->Montage_IsPlaying(Montage) || !GetWorld()) return;
    ++PrecisionDefenseCount;
    PrecisionSerial = ActionSerial;
    PrecisionThreat = Instigator;
    bPrecisionHolding = true;
    const float Hold = Config ? FMath::Clamp(Config->PrecisionHoldSeconds, .05f, .5f) : .22f;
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
}

void USamuraiCombatComponent::ClearPrecisionHold(bool bEndCamera)
{
    const bool bWasHolding = bPrecisionHolding;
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
    // This component also receives the owner's dilated DeltaTime. Expiry must use
    // real time, and must run before the unrelated precision-defense early return.
    if (bSlamHitStopActive && (bShuttingDown || !IsCounterSkill() || ActionSerial != SlamFeedbackSerial
        || !GetWorld() || GetWorld()->GetRealTimeSeconds() >= SlamHitStopUntil
        || (ASC && ASC->HasMatchingGameplayTag(SamuraiTags::Dead)))) ClearSlamHitStop();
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
        if (ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner())) Character->SamuraiCamera->BeginAerialCounter(Threat);
    }
    else ClearPrecisionHold(true);
}

void USamuraiCombatComponent::CleanupCounter()
{
    ClearSlamHitStop();
    for (const auto& Victim : CounterVictims)
        if (Victim.IsValid()) Victim->CancelCounterReaction(GetOwner(), ActionSerial);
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

void USamuraiCombatComponent::StartSlamHitStop(AActor* Victim, const USamuraiActionConfig* Definition)
{
    // A lethal GE is allowed to destroy its victim synchronously. The source
    // still receives this confirmed contact beat; invalid targets are not leased.
    if (!Definition || !GetWorld() || bShuttingDown || !IsCounterSkill()) return;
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
