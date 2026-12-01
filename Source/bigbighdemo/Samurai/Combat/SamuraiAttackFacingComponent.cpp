#include "SamuraiAttackFacingComponent.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatTags.h"
#include "SamuraiJustComponent.h"
#include "SamuraiTrainingTarget.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/SamuraiCameraComponent.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Engine/World.h"
#include "EngineUtils.h"

USamuraiAttackFacingComponent::USamuraiAttackFacingComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
}

bool USamuraiAttackFacingComponent::IsEligible(const ASamuraiCharacter* Character, const AActor* Target, float Range, float Height) const
{
    if (!Character || !GetWorld() || !IsValid(Target) || Target == Character || Target->IsActorBeingDestroyed() || Target->IsHidden()
        || (!Target->ActorHasTag(TEXT("SamuraiFocusTarget")) && !Target->IsA<ASamuraiTrainingTarget>())) return false;
    const FVector Delta = Target->GetActorLocation() - Character->GetActorLocation();
    if (Delta.SizeSquared2D() > FMath::Square(FMath::Max(0.f, Range)) || FMath::Abs(Delta.Z) > FMath::Max(0.f, Height)) return false;
    const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
    if (!ASC || !ASC->HasAttributeSetForAttribute(USamuraiCombatAttributeSet::GetHealthAttribute())
        || ASC->HasMatchingGameplayTag(SamuraiTags::Dead) || ASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f) return false;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SamuraiAttackFacingVisibility), false, Character);
    Params.AddIgnoredActor(Target);
    return !GetWorld()->LineTraceTestByChannel(Character->GetActorLocation(), Target->GetActorLocation(), ECC_Visibility, Params);
}

void USamuraiAttackFacingComponent::NotifyAttackStarted(ESamuraiActionId Id, int32 Serial)
{
    ResetAttackFacing();
    ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner());
    const USamuraiCombatComponent* Combat = Character ? Character->Combat.Get() : nullptr;
    const USamuraiActionConfig* Action = Combat ? Combat->GetActionConfig(Id) : nullptr;
    if (!Character || Character->bPlayingDeath || !Action || !Action->bScanWeapon
        || (!SamuraiCombat::IsLight(Id) && Id != ESamuraiActionId::Skill && Id != ESamuraiActionId::Counter)) return;
    OwnedSerial = Serial;
    bCounterFacing = Combat->IsCounterSkill();
    SelectedRange = FMath::Max(0.f, AssistRange);
    SelectedHeight = FMath::Max(0.f, MaximumHeightDifference);
    AActor* Selected = nullptr;
    bool bAlignImmediately = false;
    if (bCounterFacing && IsEligible(Character, Combat->GetCounterTarget(), LockedRange, FMath::Max(650.f, SelectedHeight)))
    {
        Selected = Combat->GetCounterTarget();
        SelectedRange = FMath::Max(0.f, LockedRange);
        SelectedHeight = FMath::Max(650.f, SelectedHeight);
        SelectionReason = TEXT("Counter");
        bAlignImmediately = true;
    }
    else if (Character->SamuraiCamera && IsEligible(Character, Character->SamuraiCamera->GetFocusTarget(), LockedRange, SelectedHeight))
    {
        Selected = Character->SamuraiCamera->GetFocusTarget();
        SelectedRange = FMath::Max(0.f, LockedRange);
        SelectionReason = TEXT("Locked");
        bAlignImmediately = true;
    }
    else if (Id == ESamuraiActionId::Light4 && Character->JustCombat
        && IsEligible(Character, Character->JustCombat->GetFinisherTarget(), SelectedRange, SelectedHeight))
    {
        Selected = Character->JustCombat->GetFinisherTarget();
        SelectionReason = TEXT("JustFinisher");
    }
    else
    {
        const FVector Intent = Combat->GetMovementIntentDirection().GetSafeNormal2D();
        const FVector Heading = Intent.IsNearlyZero() ? Character->GetActorForwardVector().GetSafeNormal2D() : Intent;
        const float MinimumDot = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp(AssistHalfAngle, 1.f, 90.f)));
        float Nearest = FMath::Square(SelectedRange);
        for (TActorIterator<AActor> It(GetWorld()); It; ++It)
        {
            const FVector Delta = It->GetActorLocation() - Character->GetActorLocation();
            if (Delta.SizeSquared2D() >= Nearest || FVector::DotProduct(Heading, Delta.GetSafeNormal2D()) < MinimumDot
                || !IsEligible(Character, *It, SelectedRange, SelectedHeight)) continue;
            Selected = *It;
            Nearest = Delta.SizeSquared2D();
        }
        if (Selected)
        {
            SelectionReason = TEXT("FrontAssist");
            // As in PrepareFacing, a direction chooses the starting attack heading;
            // the nearby opponent only refines it during the short preparation.
            if (!Intent.IsNearlyZero()) Character->SetActorRotation(FRotator(0.f, Intent.Rotation().Yaw, 0.f));
        }
    }
    AttackTarget = Selected;
    bOwnsFacing = IsValid(Selected);
    if (bOwnsFacing)
    {
        ++TargetSelectionCount;
        const FVector Delta = Selected->GetActorLocation() - Character->GetActorLocation();
        if (bAlignImmediately && !Delta.IsNearlyZero()) Character->SetActorRotation(FRotator(0.f, Delta.Rotation().Yaw, 0.f));
    }
    StartYaw = Character->GetActorRotation().Yaw;
}

bool USamuraiAttackFacingComponent::GetDesiredYaw(float& OutYaw, float& OutTurnRate) const
{
    const ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner());
    const USamuraiCombatComponent* Combat = Character ? Character->Combat.Get() : nullptr;
    if (!bOwnsFacing || !Combat || Character->bPlayingDeath || Combat->ActionSerial != OwnedSerial
        || Combat->GetCurrentPhase() != ESamuraiActionPhase::Windup
        || !IsEligible(Character, AttackTarget.Get(), SelectedRange, SelectedHeight)) return false;
    const USamuraiActionConfig* Action = Combat->GetActionConfig(Combat->GetCurrentAction());
    if (!Action) return false;
    const bool bFinisher = Combat->GetCurrentAction() == ESamuraiActionId::Light4;
    if (bFinisher && Combat->GetPhaseProgress() >= FMath::Clamp(Action->WindupSteerFraction, 0.f, 1.f)) return false;
    if (!bFinisher && Combat->GetPhaseElapsed() >= FMath::Clamp(PreparationTrackingSeconds, 0.f, .3f)) return false;
    const FVector Delta = AttackTarget->GetActorLocation() - Character->GetActorLocation();
    if (Delta.SizeSquared2D() <= FMath::Square(1.f)) return false;
    OutYaw = Delta.Rotation().Yaw;
    OutTurnRate = bFinisher ? FMath::Max(0.f, Action->WindupTurnRate) : FMath::Max(0.f, PreparationTurnRate);
    if (bCounterFacing) OutTurnRate = FMath::Max(OutTurnRate, 720.f);
    return true;
}

void USamuraiAttackFacingComponent::ResetAttackFacing()
{
    AttackTarget.Reset();
    bOwnsFacing = bCounterFacing = false;
    OwnedSerial = INDEX_NONE;
    SelectionReason = NAME_None;
    StartYaw = 0.f;
    SelectedRange = SelectedHeight = 0.f;
}

void USamuraiAttackFacingComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    ResetAttackFacing();
    Super::EndPlay(Reason);
}
