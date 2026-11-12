#include "SamuraiHitWindowNotifyState.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiGameplayAbility.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

USamuraiHitWindowNotifyState::USamuraiHitWindowNotifyState()
{
    bIsNativeBranchingPoint = true;
    NotifyStateBehaviorFlags |= static_cast<uint8>(EAnimNotifyStateBehaviorFlags::NoMergeOnConcurrentPlay);
#if WITH_EDITORONLY_DATA
    bShouldFireInEditor = false;
    NotifyColor = FColor(255, 100, 65);
#endif
}

FString USamuraiHitWindowNotifyState::GetNotifyName_Implementation() const
{
    return FString::Printf(TEXT("Samurai Hit: %s x%.2f"), *HitGroup.ToString(), DamageMultiplier);
}

void USamuraiHitWindowNotifyState::BranchingPointNotifyBegin(FBranchingPointNotifyPayload& Payload)
{
    if (!Payload.SkelMeshComponent || !Payload.SkelMeshComponent->GetOwner()) return;
    USamuraiCombatComponent* Combat = Payload.SkelMeshComponent->GetOwner()->FindComponentByClass<USamuraiCombatComponent>();
    if (Combat && Combat->GetActiveAbility())
        Combat->GetActiveAbility()->HandleHitWindowBegin(Payload.SequenceAsset, Payload.MontageInstanceID, this);
}

void USamuraiHitWindowNotifyState::BranchingPointNotifyEnd(FBranchingPointNotifyPayload& Payload)
{
    if (!Payload.SkelMeshComponent || !Payload.SkelMeshComponent->GetOwner()) return;
    USamuraiCombatComponent* Combat = Payload.SkelMeshComponent->GetOwner()->FindComponentByClass<USamuraiCombatComponent>();
    if (Combat && Combat->GetActiveAbility())
        Combat->GetActiveAbility()->HandleHitWindowEnd(Payload.SequenceAsset, Payload.MontageInstanceID, this);
}
