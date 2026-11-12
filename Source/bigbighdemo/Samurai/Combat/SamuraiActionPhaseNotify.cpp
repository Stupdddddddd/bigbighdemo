#include "SamuraiActionPhaseNotify.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiGameplayAbility.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"

USamuraiActionPhaseNotify::USamuraiActionPhaseNotify()
{
    bIsNativeBranchingPoint = true;
#if WITH_EDITORONLY_DATA
    bShouldFireInEditor = false;
    NotifyColor = FColor(80, 215, 180);
#endif
}

FString USamuraiActionPhaseNotify::GetNotifyName_Implementation() const
{
    if (Phase == ESamuraiActionPhase::Active) return TEXT("Samurai: Active Start");
    if (Phase == ESamuraiActionPhase::Recovery) return TEXT("Samurai: Recovery Start");
    if (Phase == ESamuraiActionPhase::None) return TEXT("Samurai: Action End");
    return TEXT("Samurai: Invalid Phase");
}

void USamuraiActionPhaseNotify::BranchingPointNotify(FBranchingPointNotifyPayload& Payload)
{
    if (!Payload.SkelMeshComponent || !Payload.SkelMeshComponent->GetOwner()) return;
    USamuraiCombatComponent* Combat = Payload.SkelMeshComponent->GetOwner()->FindComponentByClass<USamuraiCombatComponent>();
    if (Combat && Combat->GetActiveAbility())
        Combat->GetActiveAbility()->HandlePhaseNotify(Payload.SequenceAsset, Payload.MontageInstanceID, Phase);
}
