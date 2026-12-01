#include "SamuraiGameplayAbility.h"
#include "SamuraiEnergyComponent.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiCombatTags.h"
#include "SamuraiIncomingHitFeedbackComponent.h"
#include "SamuraiActionPhaseNotify.h"
#include "SamuraiHitWindowNotifyState.h"
#include "AbilitySystemComponent.h"
#include "Abilities/Tasks/AbilityTask_ApplyRootMotionMoveToForce.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "TimerManager.h"

namespace
{
    bool ReadPhaseTimes(const UAnimMontage* Montage, FName RequiredSlot, float& ActiveStart, float& RecoveryStart, float& End, FString* OutError = nullptr)
    {
        const auto Fail = [OutError](const FString& Reason)
        {
            if (OutError) *OutError = Reason;
            return false;
        };
        if (OutError) OutError->Reset();
        ActiveStart = RecoveryStart = End = -1.f;
        if (!Montage) return Fail(TEXT("Montage could not be loaded."));
        if (Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != RequiredSlot)
            return Fail(FString::Printf(TEXT("Expected exactly one slot named '%s'; found %d track(s), first slot '%s'."),
                *RequiredSlot.ToString(), Montage->SlotAnimTracks.Num(),
                Montage->SlotAnimTracks.IsEmpty() ? TEXT("None") : *Montage->SlotAnimTracks[0].SlotName.ToString()));
        int32 Count = 0;
        for (const FAnimNotifyEvent& Event : Montage->Notifies)
        {
            const USamuraiActionPhaseNotify* Notify = Cast<USamuraiActionPhaseNotify>(Event.Notify);
            if (!Notify) continue;
            ++Count;
            const float Time = Event.GetTime();
            if (!FMath::IsFinite(Time) || Time < 0.f)
                return Fail(FString::Printf(TEXT("Phase marker '%s' has invalid source time %.4f."), *Notify->GetNotifyName(), Time));
            if (!Event.IsBranchingPoint()) return Fail(FString::Printf(TEXT("Phase marker '%s' must be a Branching Point."), *Notify->GetNotifyName()));
            if (Notify->Phase == ESamuraiActionPhase::Active && ActiveStart < 0.f) ActiveStart = Time;
            else if (Notify->Phase == ESamuraiActionPhase::Recovery && RecoveryStart < 0.f) RecoveryStart = Time;
            else if (Notify->Phase == ESamuraiActionPhase::None && End < 0.f) End = Time;
            else return Fail(FString::Printf(TEXT("Duplicate or unsupported phase marker '%s' at source time %.4f; use exactly one Active, Recovery and End marker."), *Notify->GetNotifyName(), Time));
        }
        if (Count != 3 || ActiveStart < 0.f || RecoveryStart < 0.f || End < 0.f)
        {
            TArray<FString> Missing;
            if (ActiveStart < 0.f) Missing.Add(TEXT("Active"));
            if (RecoveryStart < 0.f) Missing.Add(TEXT("Recovery"));
            if (End < 0.f) Missing.Add(TEXT("End"));
            return Fail(FString::Printf(TEXT("Missing Samurai phase marker(s): %s. Found %d marker(s); expected one Active, Recovery and End."), *FString::Join(Missing, TEXT(", ")), Count));
        }
        // Distinct markers are required: overlapping branching points are not dispatched reliably by UE.
        if (!(ActiveStart > UE_KINDA_SMALL_NUMBER && RecoveryStart > ActiveStart + UE_KINDA_SMALL_NUMBER
            && End > RecoveryStart + UE_KINDA_SMALL_NUMBER && End <= Montage->GetPlayLength() + UE_KINDA_SMALL_NUMBER))
            return Fail(FString::Printf(TEXT("Require 0 < Active < Recovery < End <= Length with distinct markers. Active=%.4f, Recovery=%.4f, End=%.4f, Length=%.4f (source seconds)."),
                ActiveStart, RecoveryStart, End, Montage->GetPlayLength()));
        return true;
    }

    bool ValidateHitWindows(const UAnimMontage* Montage, float ActiveStart, float RecoveryStart, FString& Error)
    {
        struct FWindowRange { float Start; float End; FName Group; };
        TArray<FWindowRange> Ranges;
        TMap<FName, float> GroupMultipliers;
        TSet<const USamuraiHitWindowNotifyState*> WindowObjects;
        constexpr float BoundaryGap = 0.0001f;
        for (const FAnimNotifyEvent& Event : Montage->Notifies)
        {
            const USamuraiHitWindowNotifyState* Window = Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass);
            if (!Window) continue;
            const float Start = Event.GetTime();
            const float End = Start + Event.GetDuration();
            if (!Event.IsBranchingPoint() || Window->HitGroup.IsNone()
                || !FMath::IsFinite(Window->DamageMultiplier) || Window->DamageMultiplier <= 0.f)
            {
                Error = FString::Printf(TEXT("Hit window '%s' requires a native Branching Point, a non-empty HitGroup and a finite positive DamageMultiplier; got %.4f."),
                    *Window->HitGroup.ToString(), Window->DamageMultiplier);
                return false;
            }
            if (!FMath::IsFinite(Start) || !FMath::IsFinite(End) || End - Start <= BoundaryGap
                || Start - ActiveStart <= BoundaryGap || RecoveryStart - End <= BoundaryGap)
            {
                Error = FString::Printf(TEXT("Hit window '%s' [%.4f, %.4f] must have positive duration and lie strictly inside Active [%.4f, %.4f]. Leave more than 0.0001 source seconds between its boundaries and phase markers."),
                    *Window->HitGroup.ToString(), Start, End, ActiveStart, RecoveryStart);
                return false;
            }
            if (WindowObjects.Contains(Window))
            {
                Error = FString::Printf(TEXT("Hit window '%s' reuses a notify object. Create a separate Samurai Hit Window notify state for each interval."), *Window->HitGroup.ToString());
                return false;
            }
            WindowObjects.Add(Window);
            if (const float* Previous = GroupMultipliers.Find(Window->HitGroup))
            {
                if (!FMath::IsNearlyEqual(*Previous, Window->DamageMultiplier, UE_KINDA_SMALL_NUMBER))
                {
                    Error = FString::Printf(TEXT("HitGroup '%s' uses inconsistent DamageMultiplier values %.4f and %.4f. Windows in one group share one damage budget."),
                        *Window->HitGroup.ToString(), *Previous, Window->DamageMultiplier);
                    return false;
                }
            }
            else GroupMultipliers.Add(Window->HitGroup, Window->DamageMultiplier);
            Ranges.Add({ Start, End, Window->HitGroup });
        }
        if (Ranges.IsEmpty())
        {
            Error = TEXT("Use Montage Hit Windows is enabled, but the montage contains no Samurai Hit Window notify states.");
            return false;
        }
        Ranges.Sort([](const FWindowRange& A, const FWindowRange& B) { return A.Start < B.Start; });
        for (int32 Index = 1; Index < Ranges.Num(); ++Index)
        {
            if (Ranges[Index].Start - Ranges[Index - 1].End <= BoundaryGap)
            {
                Error = FString::Printf(TEXT("Hit windows '%s' [%.4f, %.4f] and '%s' [%.4f, %.4f] overlap or share a branching-point boundary. Leave a gap greater than 0.0001 source seconds."),
                    *Ranges[Index - 1].Group.ToString(), Ranges[Index - 1].Start, Ranges[Index - 1].End,
                    *Ranges[Index].Group.ToString(), Ranges[Index].Start, Ranges[Index].End);
                return false;
            }
        }
        return true;
    }

    UAnimMontage* SelectDirectionalMontage(const USamuraiActionConfig* Action, const ACharacter* Character, FVector Direction)
    {
        if (!Action || !Character || Action->Montage.IsNull()) return nullptr;
        const TSoftObjectPtr<UAnimMontage>* Selected = &Action->Montage;
        if (Action->Id == ESamuraiActionId::Dodge && !Direction.IsNearlyZero())
        {
            const FVector Local = Character->GetActorQuat().UnrotateVector(Direction.GetSafeNormal2D());
            if (FMath::Abs(Local.X) >= FMath::Abs(Local.Y))
            {
                if (Local.X < 0.f && !Action->DodgeBackwardMontage.IsNull()) Selected = &Action->DodgeBackwardMontage;
            }
            else if (Local.Y < 0.f && !Action->DodgeLeftMontage.IsNull()) Selected = &Action->DodgeLeftMontage;
            else if (Local.Y >= 0.f && !Action->DodgeRightMontage.IsNull()) Selected = &Action->DodgeRightMontage;
        }
        return Selected->LoadSynchronous();
    }

    FGameplayTag PhaseTag(ESamuraiActionPhase Phase)
    {
        switch (Phase)
        {
        case ESamuraiActionPhase::Windup: return SamuraiTags::PhaseWindup;
        case ESamuraiActionPhase::Active: return SamuraiTags::PhaseActive;
        case ESamuraiActionPhase::Recovery: return SamuraiTags::PhaseRecovery;
        default: return FGameplayTag();
        }
    }
    FGameplayTag LayerTag(ESamuraiActionLayer Layer)
    {
        switch (Layer)
        {
        case ESamuraiActionLayer::Basic: return SamuraiTags::LayerBasic;
        case ESamuraiActionLayer::Skill: return SamuraiTags::LayerSkill;
        case ESamuraiActionLayer::Defense: return SamuraiTags::LayerDefense;
        default: return SamuraiTags::LayerLocomotion;
        }
    }
    FGameplayTag ActionTag(ESamuraiActionId Id)
    {
        switch (Id)
        {
        case ESamuraiActionId::Move: return SamuraiTags::ActionMove;
        case ESamuraiActionId::Jump: return SamuraiTags::ActionJump;
        case ESamuraiActionId::Light1: return SamuraiTags::ActionLight1;
        case ESamuraiActionId::Light2: return SamuraiTags::ActionLight2;
        case ESamuraiActionId::Light3: return SamuraiTags::ActionLight3;
        case ESamuraiActionId::Light4: return SamuraiTags::ActionLight4;
        case ESamuraiActionId::Skill: return SamuraiTags::ActionSkill;
        case ESamuraiActionId::Block: return SamuraiTags::ActionBlock;
        case ESamuraiActionId::Dodge: return SamuraiTags::ActionDodge;
        case ESamuraiActionId::Parry: return SamuraiTags::ActionParry;
        case ESamuraiActionId::Counter: return SamuraiTags::ActionCounter;
        default: return FGameplayTag();
        }
    }
}

USamuraiGameplayAbility::USamuraiGameplayAbility()
{
    InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
    NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
    bRetriggerInstancedAbility = false;
}

bool USamuraiGameplayAbility::CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* RelevantTags) const
{
    if (!Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, RelevantTags)) return false;
    UAbilitySystemComponent* ASC = ActorInfo->AbilitySystemComponent.Get();
    ACharacter* Character = Cast<ACharacter>(ActorInfo->AvatarActor.Get());
    const FGameplayAbilitySpec* Spec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
    const USamuraiActionConfig* Action = Spec ? Cast<USamuraiActionConfig>(Spec->SourceObject.Get()) : nullptr;
    if (!Character || !Action || !Action->bEnabled || ASC->HasMatchingGameplayTag(SamuraiTags::Dead)) return false;
    const USamuraiCombatComponent* OwnerCombat = Character->FindComponentByClass<USamuraiCombatComponent>();
    if (!OwnerCombat || (OwnerCombat->GetActiveAbility() && !OwnerCombat->bPreflighting)) return false;
    // This spec is granted, but only a confirmed precision defense may activate it.
    if (Action->Id == ESamuraiActionId::Counter && !OwnerCombat->bStartingCounter) return false;
    if (Action->Id == ESamuraiActionId::Light4 && !OwnerCombat->bStartingJustFollowup) return false;
    const USamuraiIncomingHitFeedbackComponent* IncomingHit = Character->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>();
    const bool bQueueGroundedJump = OwnerCombat->bPreflighting && IncomingHit && IncomingHit->IsIncomingKnockdownActive();
    if (Action->Id == ESamuraiActionId::Jump && !Character->CanJump() && !bQueueGroundedJump) return false;
    const auto RejectConfig = [Action](const FString& AssetPath, const FString& Reason)
    {
        UE_LOG(LogTemp, Warning, TEXT("Samurai action %s rejected: %s | %s"), *SamuraiCombat::ActionName(Action->Id).ToString(), *AssetPath, *Reason);
        return false;
    };
    if (!FMath::IsFinite(Action->BlendIn) || !FMath::IsFinite(Action->BlendOut) || Action->BlendIn < 0.f || Action->BlendOut < 0.f
        || !FMath::IsFinite(Action->DodgeDistance) || Action->DodgeDistance < 0.f)
        return RejectConfig(Action->GetPathName(), TEXT("BlendIn, BlendOut and DodgeDistance must be finite, non-negative values."));
    if (!FMath::IsFinite(Action->Damage) || Action->Damage < 0.f)
        return RejectConfig(Action->GetPathName(), TEXT("Damage must be finite and non-negative."));
    const bool bHasMontageTimeline = Action->RequiresAnimation() && Action->Id != ESamuraiActionId::Block && !Action->Montage.IsNull();
    if ((Action->bUseMontageHitWindows || Action->bRequireAnimationRootMotion) && !bHasMontageTimeline)
        return RejectConfig(Action->GetPathName(), TEXT("Montage hit windows and required animation root motion need a saved timeline Montage; legacy animation/logic actions cannot provide them."));
    if (Action->bUseMontageHitWindows && !Action->bScanWeapon)
        return RejectConfig(Action->GetPathName(), TEXT("Use Montage Hit Windows requires Scan Weapon to be enabled."));
    if (Action->RequiresAnimation())
    {
        if (!Character->GetMesh() || !Character->GetMesh()->GetAnimInstance())
            return RejectConfig(Action->GetPathName(), TEXT("Character requires a skeletal mesh and an active AnimInstance."));
        if (!FMath::IsFinite(Action->AnimationPlayRate) || Action->AnimationPlayRate <= 0.f)
            return RejectConfig(Action->GetPathName(), FString::Printf(TEXT("AnimationPlayRate must be finite and positive; got %.4f."), Action->AnimationPlayRate));
        const USkeletalMesh* Mesh = Character->GetMesh()->GetSkeletalMeshAsset();
        if (!Mesh) return RejectConfig(Action->GetPathName(), TEXT("Character has no skeletal mesh asset."));
        if (Action->Id != ESamuraiActionId::Block && !Action->Montage.IsNull())
        {
            const auto Validate = [Mesh, OwnerCombat, Character, Action, &RejectConfig](const TSoftObjectPtr<UAnimMontage>& Reference)
            {
                UAnimMontage* Montage = Reference.LoadSynchronous();
                float Active, Recovery, End;
                const FString Path = Reference.ToSoftObjectPath().ToString();
                if (!Montage) return RejectConfig(Path, TEXT("Montage could not be loaded; check the asset reference."));
                if (Montage->GetSkeleton() != Mesh->GetSkeleton())
                    return RejectConfig(Path, FString::Printf(TEXT("Skeleton mismatch. Montage='%s', character='%s'. Retarget the montage before assigning it."),
                        *GetPathNameSafe(Montage->GetSkeleton()), *GetPathNameSafe(Mesh->GetSkeleton())));
                if (!OwnerCombat->Config) return RejectConfig(Path, TEXT("Combat Config is missing."));
                if (!FMath::IsFinite(Montage->RateScale) || Montage->RateScale <= 0.f)
                    return RejectConfig(Path, FString::Printf(TEXT("Montage RateScale must be finite and positive; got %.4f."), Montage->RateScale));
                FString Error;
                if (!ReadPhaseTimes(Montage, OwnerCombat->Config->MontageSlot, Active, Recovery, End, &Error)) return RejectConfig(Path, Error);
                if (Action->bUseMontageHitWindows && !ValidateHitWindows(Montage, Active, Recovery, Error)) return RejectConfig(Path, Error);
                if (Action->bRequireAnimationRootMotion)
                {
                    if (!Montage->HasRootMotion())
                        return RejectConfig(Path, TEXT("Animation root motion is required, but this montage has no source animation with root motion enabled. Assign a root-motion clip and enable its root-motion extraction."));
                    const ERootMotionMode::Type Mode = Character->GetMesh()->GetAnimInstance()->RootMotionMode;
                    if (Mode != ERootMotionMode::RootMotionFromMontagesOnly && Mode != ERootMotionMode::RootMotionFromEverything)
                        return RejectConfig(Path, TEXT("Animation root motion is required, but the character AnimInstance is not consuming it. Use RootMotionFromMontagesOnly (not IgnoreRootMotion or NoRootMotionExtraction)."));
                }
                return true;
            };
            if (!Validate(Action->Montage)) return false;
            if (Action->Id == ESamuraiActionId::Dodge)
            {
                for (const TSoftObjectPtr<UAnimMontage>* Variant : {&Action->DodgeBackwardMontage, &Action->DodgeLeftMontage, &Action->DodgeRightMontage})
                    if (!Variant->IsNull() && !Validate(*Variant)) return false;
            }
        }
        else
        {
            UAnimSequence* Animation = Action->Animation.LoadSynchronous();
            if (!Animation) return RejectConfig(Action->Animation.ToSoftObjectPath().ToString(), TEXT("Legacy animation could not be loaded; assign Animation or a timeline Montage."));
            if (!Animation->GetSkeleton() || Animation->GetSkeleton() != Mesh->GetSkeleton())
                return RejectConfig(Animation->GetPathName(), FString::Printf(TEXT("Skeleton mismatch. Animation='%s', character='%s'."),
                    *GetPathNameSafe(Animation->GetSkeleton()), *GetPathNameSafe(Mesh->GetSkeleton())));
        }
    }
    if (Action->RequiresAnimation() && Action->Id != ESamuraiActionId::Block && !Action->Montage.IsNull()) return true;
    if (!(FMath::IsFinite(Action->WindupDuration) && FMath::IsFinite(Action->ActiveDuration)
        && FMath::IsFinite(Action->RecoveryDuration) && Action->WindupDuration >= 0.f
        && Action->ActiveDuration > 0.f && Action->RecoveryDuration >= 0.f))
        return RejectConfig(Action->GetPathName(), FString::Printf(TEXT("Invalid Logic Fallback seconds: Windup=%.4f, Active=%.4f, Recovery=%.4f. Require finite Windup/Recovery >= 0 and Active > 0."),
            Action->WindupDuration, Action->ActiveDuration, Action->RecoveryDuration));
    return true;
}

void USamuraiGameplayAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
    FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
    bCleaningUp = false;
    bReleased = false;
    bUseMontageTimeline = false;
    bDamageWindowOpen = false;
    CurrentHitWindow = nullptr;
    MontageInstanceId = INDEX_NONE;
    ActivationSerial = INDEX_NONE;
    ActiveSourceStart = RecoverySourceStart = ActionSourceEnd = 0.f;
    Phase = ESamuraiActionPhase::None;
    OwnedLooseTags.Reset();
    const FGameplayAbilitySpec* Spec = GetCurrentAbilitySpec();
    Definition = Spec ? Cast<USamuraiActionConfig>(Spec->SourceObject.Get()) : nullptr;
    ACharacter* Character = Cast<ACharacter>(ActorInfo->AvatarActor.Get());
    Combat = Character ? Character->FindComponentByClass<USamuraiCombatComponent>() : nullptr;
    if (!Definition || !Combat || !CommitAbility(Handle, ActorInfo, ActivationInfo))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
        return;
    }
    Combat->AbilityStarted(this, Definition->Id);
    ActivationSerial = Combat->ActionSerial;
    // Snapshot at activation; a tier gain must not retime a running notify
    // window or overwrite a montage instance's temporary hit pause.
    USamuraiEnergyComponent* Energy = Character->FindComponentByClass<USamuraiEnergyComponent>();
    EnergyDamageMultiplier = Energy ? Energy->GetOutgoingDamageMultiplier() : 1.f;
    EnergySpeedMultiplier = Energy && Definition->bScanWeapon ? Energy->GetAttackSpeedMultiplier() : 1.f;
    if (Definition->RequiresAnimation())
    {
        bUseMontageTimeline = Definition->Id != ESamuraiActionId::Block && !Definition->Montage.IsNull();
        EffectiveInitialRate = Definition->AnimationPlayRate * EnergySpeedMultiplier;
        if (bUseMontageTimeline)
        {
            ActionMontage = SelectDirectionalMontage(Definition, Character, Combat->GetRequestedDirection());
            if (!ReadPhaseTimes(ActionMontage, Combat->Config->MontageSlot, ActiveSourceStart, RecoverySourceStart, ActionSourceEnd))
            {
                EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
                return;
            }
            if (Definition->Id == ESamuraiActionId::Dodge && Definition->Montage.Get())
                EffectiveInitialRate *= ActionMontage->GetPlayLength() * Definition->Montage->RateScale
                    / FMath::Max(UE_KINDA_SMALL_NUMBER, Definition->Montage->GetPlayLength() * ActionMontage->RateScale);
        }
        else
        {
            ActionMontage = UAnimMontage::CreateSlotAnimationAsDynamicMontage(Definition->Animation.Get(), Combat->Config->MontageSlot,
                Definition->BlendIn, Definition->BlendOut, 1.f, Definition->Id == ESamuraiActionId::Block ? 10000 : 1);
        }
        if (ActionMontage && Combat->bStartingHitRecoveryDodge)
        {
            // Keep directional clips and gameplay notifies; blend this recovery
            // without mutating shared dodge assets or changing normal dodges.
            ActionMontage = DuplicateObject<UAnimMontage>(ActionMontage, this);
            ActionMontage->SetFlags(RF_Transient);
            ActionMontage->BlendIn.SetBlendTime(.14f);
            ActionMontage->BlendIn.SetBlendOption(EAlphaBlendOption::Cubic);
        }
        if (!ActionMontage || ActorInfo->AbilitySystemComponent->PlayMontage(this, ActivationInfo, ActionMontage, EffectiveInitialRate) <= 0.f)
        {
            EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
            return;
        }
        if (!IsActive() || bCleaningUp || !Combat || Combat->ActionSerial != ActivationSerial) return;
        UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
        if (FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(ActionMontage))
        {
            MontageInstanceId = Instance->GetInstanceID();
            // The explicit terminal marker owns completion; do not auto-blend before its source frame.
            if (bUseMontageTimeline) Instance->bEnableAutoBlendOut = false;
            Instance->OnMontageBlendingOutStarted.BindUObject(this, &USamuraiGameplayAbility::OnMontageBlendingOut, ActivationSerial);
            Instance->OnMontageEnded.BindUObject(this, &USamuraiGameplayAbility::OnMontageEnded, ActivationSerial);
        }
        else
        {
            EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
            return;
        }
    }
    // Activation and montage ownership succeeded. Preserve the offensive
    // snapshots above, then commit the one-use finisher's entire energy cost.
    if (Definition->Id == ESamuraiActionId::Light4 && (!Energy || !Energy->ConsumeForJustFinisher(ActivationSerial)))
    {
        EndAbility(Handle, ActorInfo, ActivationInfo, false, true);
        return;
    }
    AddOwnedTag(ActionTag(Definition->Id));
    AddOwnedTag(LayerTag(Definition->Layer));
    if (Definition->Id == ESamuraiActionId::Dodge) AddOwnedTag(SamuraiTags::Invulnerable);
    if (Definition->Id == ESamuraiActionId::Jump) Character->Jump();
    EnterPhase(ESamuraiActionPhase::Windup);
}

void USamuraiGameplayAbility::AddOwnedTag(FGameplayTag Tag)
{
    if (!Tag.IsValid() || OwnedLooseTags.HasTagExact(Tag)) return;
    if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo())
    {
        ASC->AddLooseGameplayTag(Tag);
        OwnedLooseTags.AddTag(Tag);
    }
}

void USamuraiGameplayAbility::RemoveOwnedTag(FGameplayTag Tag)
{
    if (!Tag.IsValid() || !OwnedLooseTags.HasTagExact(Tag)) return;
    if (UAbilitySystemComponent* ASC = GetAbilitySystemComponentFromActorInfo()) ASC->RemoveLooseGameplayTag(Tag);
    OwnedLooseTags.RemoveTag(Tag);
}

void USamuraiGameplayAbility::EnterPhase(ESamuraiActionPhase NewPhase)
{
    if (!IsActive() || bCleaningUp || !Definition || !Combat) return;
    GetWorld()->GetTimerManager().ClearTimer(PhaseTimer);
    if (Phase == ESamuraiActionPhase::Active) RemoveActiveResources();
    RemoveOwnedTag(PhaseTag(Phase));
    Phase = NewPhase;
    PhaseStartedAt = GetWorld()->GetTimeSeconds();
    AddOwnedTag(PhaseTag(Phase));
    float Duration = 0.f;
    if (Phase == ESamuraiActionPhase::Windup) Duration = Definition->WindupDuration;
    else if (Phase == ESamuraiActionPhase::Active)
    {
        if (bReleased && (Definition->Id == ESamuraiActionId::Block || Definition->Id == ESamuraiActionId::Move))
        {
            EnterPhase(ESamuraiActionPhase::Recovery);
            return;
        }
        if (Definition->bScanWeapon && !Definition->bUseMontageHitWindows)
        {
            bDamageWindowOpen = true;
            Combat->BeginDamageWindow(NAME_None, 1.f);
        }
        if (Definition->Id == ESamuraiActionId::Block) AddOwnedTag(SamuraiTags::Blocking);
        if (Definition->Id == ESamuraiActionId::Dodge)
        {
            AddOwnedTag(SamuraiTags::Invulnerable);
            const float ActiveSeconds = bUseMontageTimeline
                ? (RecoverySourceStart - ActiveSourceStart) / FMath::Max(0.01f, GetEffectivePlayRate()) : Definition->ActiveDuration;
            const FVector Destination = GetAvatarActorFromActorInfo()->GetActorLocation()
                + Combat->GetRequestedDirection() * FMath::Max(0.f, Definition->DodgeDistance);
            DodgeTask = UAbilityTask_ApplyRootMotionMoveToForce::ApplyRootMotionMoveToForce(this, TEXT("SamuraiDodge"),
                Destination, FMath::Max(0.01f, ActiveSeconds), false, MOVE_Walking, true, nullptr,
                ERootMotionFinishVelocityMode::SetVelocity, FVector::ZeroVector, 0.f);
            if (DodgeTask) DodgeTask->ReadyForActivation();
        }
        const bool bHeld = Definition->Id == ESamuraiActionId::Move || Definition->Id == ESamuraiActionId::Jump || Definition->Id == ESamuraiActionId::Block;
        if (!bHeld) Duration = Definition->ActiveDuration;
        else Duration = -1.f;
    }
    else if (Phase == ESamuraiActionPhase::Recovery) Duration = Definition->RecoveryDuration;
    if (!bUseMontageTimeline && Duration >= 0.f)
        GetWorld()->GetTimerManager().SetTimer(PhaseTimer, this, &USamuraiGameplayAbility::AdvancePhase, FMath::Max(0.001f, Duration), false);
    // This callback may synchronously cancel/restart the action. No activation-owned writes may follow it.
    Combat->AbilityPhaseChanged(this, Phase);
}

bool USamuraiGameplayAbility::MatchesMontage(UAnimMontage* Montage, int32 ExpectedSerial) const
{
    return IsActive() && !bCleaningUp && Combat && ActionMontage == Montage && ActivationSerial == ExpectedSerial
        && Combat->ActionSerial == ExpectedSerial && Combat->GetActiveAbility() == this;
}

void USamuraiGameplayAbility::HandlePhaseNotify(UAnimSequenceBase* Source, int32 InstanceId, ESamuraiActionPhase NewPhase)
{
    if (!bUseMontageTimeline || InstanceId != MontageInstanceId || !MatchesMontage(Cast<UAnimMontage>(Source), ActivationSerial)) return;
    if (NewPhase == ESamuraiActionPhase::Active && Phase == ESamuraiActionPhase::Windup) EnterPhase(NewPhase);
    else if (NewPhase == ESamuraiActionPhase::Recovery && Phase == ESamuraiActionPhase::Active) EnterPhase(NewPhase);
    else if (NewPhase == ESamuraiActionPhase::None && Phase == ESamuraiActionPhase::Recovery) Finish();
}

void USamuraiGameplayAbility::HandleHitWindowBegin(UAnimSequenceBase* Source, int32 InstanceId, const USamuraiHitWindowNotifyState* Window)
{
    if (!Window || !bUseMontageTimeline || InstanceId != MontageInstanceId
        || !MatchesMontage(Cast<UAnimMontage>(Source), ActivationSerial) || !Definition
        || !Definition->bUseMontageHitWindows || !Definition->bScanWeapon || Phase != ESamuraiActionPhase::Active
        || bDamageWindowOpen || Window->HitGroup.IsNone()
        || !FMath::IsFinite(Window->DamageMultiplier) || Window->DamageMultiplier <= 0.f) return;
    CurrentHitWindow = Window;
    bDamageWindowOpen = true;
    Combat->BeginDamageWindow(Window->HitGroup, Window->DamageMultiplier);
}

void USamuraiGameplayAbility::HandleHitWindowEnd(UAnimSequenceBase* Source, int32 InstanceId, const USamuraiHitWindowNotifyState* Window)
{
    if (!Window || !bUseMontageTimeline || InstanceId != MontageInstanceId
        || !MatchesMontage(Cast<UAnimMontage>(Source), ActivationSerial) || CurrentHitWindow != Window) return;
    CloseDamageWindow();
}

void USamuraiGameplayAbility::CloseDamageWindow()
{
    // Invalidate before calling out: montage stop can synchronously deliver a notify end.
    bDamageWindowOpen = false;
    CurrentHitWindow = nullptr;
    if (Combat) Combat->EndDamageWindow();
}

void USamuraiGameplayAbility::OnMontageBlendingOut(UAnimMontage* Montage, bool bInterrupted, int32 ExpectedSerial)
{
    if (bInterrupted && MatchesMontage(Montage, ExpectedSerial))
        EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, true);
}

void USamuraiGameplayAbility::OnMontageEnded(UAnimMontage* Montage, bool bInterrupted, int32 ExpectedSerial)
{
    if (MatchesMontage(Montage, ExpectedSerial))
        EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, bInterrupted);
}

float USamuraiGameplayAbility::GetEffectivePlayRate() const
{
    const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
    const UAnimInstance* Anim = Info ? Info->GetAnimInstance() : nullptr;
    return Anim && ActionMontage ? FMath::Abs(Anim->Montage_GetPlayRate(ActionMontage) * ActionMontage->RateScale) : EffectiveInitialRate;
}

float USamuraiGameplayAbility::GetMontagePosition() const
{
    const FGameplayAbilityActorInfo* Info = GetCurrentActorInfo();
    const UAnimInstance* Anim = Info ? Info->GetAnimInstance() : nullptr;
    return Anim && ActionMontage ? Anim->Montage_GetPosition(ActionMontage) : 0.f;
}

float USamuraiGameplayAbility::GetPhaseSourceStart() const
{
    if (Phase == ESamuraiActionPhase::Active) return ActiveSourceStart;
    if (Phase == ESamuraiActionPhase::Recovery) return RecoverySourceStart;
    return 0.f;
}

float USamuraiGameplayAbility::GetPhaseSourceEnd() const
{
    if (Phase == ESamuraiActionPhase::Windup) return ActiveSourceStart;
    if (Phase == ESamuraiActionPhase::Active) return RecoverySourceStart;
    return ActionSourceEnd;
}

float USamuraiGameplayAbility::GetPhaseElapsed() const
{
    if (!IsActive() || Phase == ESamuraiActionPhase::None) return 0.f;
    if (bUseMontageTimeline)
        return FMath::Max(0.f, GetMontagePosition() - GetPhaseSourceStart()) / FMath::Max(0.001f, GetEffectivePlayRate());
    return GetWorld() ? FMath::Max(0.f, static_cast<float>(GetWorld()->GetTimeSeconds() - PhaseStartedAt)) : 0.f;
}

float USamuraiGameplayAbility::GetPhaseProgress() const
{
    if (!IsActive() || !Definition || Phase == ESamuraiActionPhase::None) return 0.f;
    if (bUseMontageTimeline)
        return FMath::Clamp((GetMontagePosition() - GetPhaseSourceStart()) / FMath::Max(UE_KINDA_SMALL_NUMBER, GetPhaseSourceEnd() - GetPhaseSourceStart()), 0.f, 1.f);
    if (Phase == ESamuraiActionPhase::Active && (Definition->Id == ESamuraiActionId::Move || Definition->Id == ESamuraiActionId::Jump || Definition->Id == ESamuraiActionId::Block)) return 0.f;
    const float Duration = Phase == ESamuraiActionPhase::Windup ? Definition->WindupDuration
        : Phase == ESamuraiActionPhase::Active ? Definition->ActiveDuration : Definition->RecoveryDuration;
    return FMath::Clamp(GetPhaseElapsed() / FMath::Max(0.001f, Duration), 0.f, 1.f);
}

void USamuraiGameplayAbility::AdvancePhase()
{
    if (!IsActive() || bCleaningUp) return;
    if (Phase == ESamuraiActionPhase::Windup) EnterPhase(ESamuraiActionPhase::Active);
    else if (Phase == ESamuraiActionPhase::Active) EnterPhase(ESamuraiActionPhase::Recovery);
    else Finish();
}

void USamuraiGameplayAbility::ReleaseHeldAction()
{
    if (!IsActive() || !Definition) return;
    bReleased = true;
    if (Definition->Id == ESamuraiActionId::Jump)
    {
        if (ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo())) Character->StopJumping();
    }
    else if ((Definition->Id == ESamuraiActionId::Move || Definition->Id == ESamuraiActionId::Block) && Phase == ESamuraiActionPhase::Active)
        EnterPhase(ESamuraiActionPhase::Recovery);
}

void USamuraiGameplayAbility::SetGuardDefenseEnabled(bool bEnabled)
{
    if (!IsActive() || bCleaningUp || !Definition || Definition->Id != ESamuraiActionId::Block) return;
    if (bEnabled && Phase == ESamuraiActionPhase::Active && !bReleased) AddOwnedTag(SamuraiTags::Blocking);
    else RemoveOwnedTag(SamuraiTags::Blocking);
}

void USamuraiGameplayAbility::Landed()
{
    if (IsActive() && Definition && Definition->Id == ESamuraiActionId::Jump && Phase != ESamuraiActionPhase::Recovery)
        EnterPhase(ESamuraiActionPhase::Recovery);
}

void USamuraiGameplayAbility::RemoveActiveResources()
{
    CloseDamageWindow();
    RemoveOwnedTag(SamuraiTags::Blocking);
    // Dodge owns invulnerability until its full animation ends or is cancelled.
    if (bCleaningUp || !Definition || Definition->Id != ESamuraiActionId::Dodge)
        RemoveOwnedTag(SamuraiTags::Invulnerable);
    if (DodgeTask)
    {
        DodgeTask->EndTask();
        DodgeTask = nullptr;
    }
}

void USamuraiGameplayAbility::Finish()
{
    EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, false);
}

void USamuraiGameplayAbility::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
    FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
    if (!IsEndAbilityValid(Handle, ActorInfo) || bCleaningUp) return;
    if (ScopeLockCount > 0)
    {
        Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
        return;
    }
    bCleaningUp = true;
    if (GetWorld()) GetWorld()->GetTimerManager().ClearTimer(PhaseTimer);
    RemoveActiveResources();
    UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
    UAnimInstance* Anim = ActorInfo ? ActorInfo->GetAnimInstance() : nullptr;
    if (Anim && MontageInstanceId != INDEX_NONE)
    {
        if (FAnimMontageInstance* Instance = Anim->GetMontageInstanceForID(MontageInstanceId))
        {
            Instance->OnMontageBlendingOutStarted.Unbind();
            Instance->OnMontageEnded.Unbind();
        }
    }
    if (ASC)
    {
        for (const FGameplayTag& Tag : OwnedLooseTags) ASC->RemoveLooseGameplayTag(Tag);
        if (ActionMontage && ASC->GetAnimatingAbility() == this) ASC->CurrentMontageStop(Definition ? Definition->BlendOut : 0.12f);
    }
    OwnedLooseTags.Reset();
    ActionMontage = nullptr;
    MontageInstanceId = INDEX_NONE;
    ActivationSerial = INDEX_NONE;
    bUseMontageTimeline = false;
    if (Definition && Definition->Id == ESamuraiActionId::Jump)
        if (ACharacter* Character = Cast<ACharacter>(GetAvatarActorFromActorInfo())) Character->StopJumping();
    Phase = ESamuraiActionPhase::None;
    USamuraiCombatComponent* EndingCombat = Combat;
    Combat = nullptr;
    Definition = nullptr;
    // Super ends tasks, clears GAS active state, and allows this spec to be activated again.
    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
    if (EndingCombat) EndingCombat->AbilityEnded(this, bWasCancelled);
}
