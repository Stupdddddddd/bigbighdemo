#include "SamuraiJustComponent.h"
#include "SamuraiAttackHitPauseComponent.h"
#include "SamuraiCombatAudioComponent.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiEnergyComponent.h"
#include "SamuraiEnergyConfig.h"
#include "Samurai/SamuraiCharacter.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/World.h"

namespace
{
    bool IsJustStrike(ESamuraiActionId Id)
    {
        return Id == ESamuraiActionId::Light1 || Id == ESamuraiActionId::Light2 || Id == ESamuraiActionId::Light3;
    }
}

USamuraiJustComponent::USamuraiJustComponent() { PrimaryComponentTick.bCanEverTick = false; }

bool USamuraiJustComponent::HasPendingIntent() const
{
    const ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    return GetWorld() && IsValid(Player) && Player->CombatAttributes && Player->CombatAttributes->GetHealth() > 0.f
        && QueuedAction != ESamuraiActionId::None && SourceSerial == LastAcceptedSerial
        && GetWorld()->GetRealTimeSeconds() < QueueExpiresAt;
}

ESamuraiActionId USamuraiJustComponent::GetQueuedAction() const
{
    const ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    return HasPendingIntent() && Player->Combat && Player->Combat->ActionSerial == SourceSerial
        ? QueuedAction : ESamuraiActionId::None;
}

bool USamuraiJustComponent::IsJustWindowOpen() const
{
    const ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    return Player && Player->Combat && Player->AttackHitPause && IsJustStrike(SourceAction)
        && AttackTierSnapshot >= 1 && SourceSerial == Player->Combat->ActionSerial
        && SourceAction == Player->Combat->GetCurrentAction() && LastAcceptedSerial != SourceSerial
        && Player->AttackHitPause->IsInputWindowOpen(SourceSerial);
}

bool USamuraiJustComponent::HandleLightPress()
{
    // Repeated presses cannot replace an already-earned fourth strike or replay
    // its confirmation. Holding LMB never calls this Started-event entry point.
    if (GetQueuedAction() != ESamuraiActionId::None) return true;
    if (!IsJustWindowOpen()) return false;
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    const int32 Stage = SourceAction == ESamuraiActionId::Light1 ? 1 : SourceAction == ESamuraiActionId::Light2 ? 2 : 3;
    ConsecutiveHighJust = AttackTierSnapshot == 2 && (Stage == 1 || ConsecutiveHighJust == Stage - 1) ? Stage : 0;
    const bool bFinisher = Stage == 3 && ConsecutiveHighJust == 3;
    QueuedAction = bFinisher ? ESamuraiActionId::Light4 : SamuraiCombat::NextLight(SourceAction);
    LastAcceptedSerial = SourceSerial;
    // Do not reuse the short generic input buffer: confirmation during a hit
    // stop must survive the rest of Active and execute only at legal Recovery.
    QueueExpiresAt = GetWorld()->GetRealTimeSeconds() + 4.;
    ++JustSuccessCount;
    if (bFinisher) ++FinisherUnlockCount;
    if (Player->CombatAudio) Player->CombatAudio->ConfirmJust(bFinisher, Player->GetActorLocation());
    return true;
}

void USamuraiJustComponent::NotifyActionStarted(ESamuraiActionId Id, int32 Serial)
{
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    const bool bEarned = HasPendingIntent() && QueuedAction == Id;
    bEnteredFromJust = bEarned;
    FinisherTarget = bEarned && Id == ESamuraiActionId::Light4 ? LastHitTarget : nullptr;
    if (!bEarned) LastHitTarget.Reset();
    CurrentHitEnergyMultiplier = bEarned && IsJustStrike(Id) && Player && Player->Energy && Player->Energy->Config
        ? FMath::Clamp(Player->Energy->Config->JustLightHitGainMultiplier, 1.f, 4.f) : 1.f;
    if (!bEarned || Id == ESamuraiActionId::Light1 || !IsJustStrike(Id)) ConsecutiveHighJust = 0;
    if (bEarned && Id == ESamuraiActionId::Light4) ++FinisherActivationCount;
    QueuedAction = ESamuraiActionId::None;
    QueueExpiresAt = 0.;
    SourceAction = Id;
    SourceSerial = Serial;
    AttackTierSnapshot = SamuraiCombat::IsLight(Id) && Player && Player->Energy ? Player->Energy->GetTier() : 0;
}

void USamuraiJustComponent::NotifyActualHit(AActor* Target, int32 Serial)
{
    // The earned finisher may follow the victim of the confirming blade, never
    // an unrelated nearest enemy. Multiple overlaps cannot switch it mid-strike.
    if (Serial != SourceSerial || LastHitSerial == Serial || !IsJustStrike(SourceAction) || !IsValid(Target)) return;
    LastHitTarget = Target;
    LastHitSerial = Serial;
}

AActor* USamuraiJustComponent::GetFinisherTarget() const
{
    AActor* Target = FinisherTarget.Get();
    if (SourceAction != ESamuraiActionId::Light4 || !IsValid(Target) || !GetOwner()
        || FVector::DistSquared2D(GetOwner()->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(650.f)) return nullptr;
    const UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
    return TargetASC && TargetASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) > 0.f ? Target : nullptr;
}

void USamuraiJustComponent::NotifyActionEnded(bool bCancelled, bool bTransitioning)
{
    // ActivatePrepared ends the preceding ability before starting its successor.
    // Preserve only the earned handoff during that atomic transition.
    if ((bCancelled && !bTransitioning) || !HasPendingIntent()) ResetChain();
}

void USamuraiJustComponent::ResetChain()
{
    SourceAction = QueuedAction = ESamuraiActionId::None;
    SourceSerial = INDEX_NONE;
    QueueExpiresAt = 0.;
    ConsecutiveHighJust = 0;
    AttackTierSnapshot = 0;
    bEnteredFromJust = false;
    CurrentHitEnergyMultiplier = 1.f;
    LastHitTarget.Reset();
    FinisherTarget.Reset();
    LastHitSerial = INDEX_NONE;
}

void USamuraiJustComponent::EndPlay(const EEndPlayReason::Type Reason) { ResetChain(); Super::EndPlay(Reason); }
