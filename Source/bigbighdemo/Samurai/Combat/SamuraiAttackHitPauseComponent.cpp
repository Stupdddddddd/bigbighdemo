#include "SamuraiAttackHitPauseComponent.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiGameplayAbility.h"
#include "SamuraiJustComponent.h"
#include "SamuraiEnergyComponent.h"
#include "SamuraiEnergyConfig.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/Enemy/SamuraiEnemyCharacter.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"

USamuraiAttackHitPauseComponent::USamuraiAttackHitPauseComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
    bAutoActivate = true;
}

FAnimMontageInstance* USamuraiAttackHitPauseComponent::ResolveInstance() const
{
    if (!SlowedAnim.IsValid() || !SlowedMontage.IsValid()) return nullptr;
    FAnimMontageInstance* Instance = SlowedAnim->GetActiveInstanceForMontage(SlowedMontage.Get());
    return Instance && Instance->GetInstanceID() == MontageInstanceId && !Instance->IsStopped() ? Instance : nullptr;
}

void USamuraiAttackHitPauseComponent::ClearHitPause()
{
    if (FAnimMontageInstance* Instance = ResolveInstance())
    {
        if (bFullHitStopActive && !Instance->IsPlaying()
            && FMath::IsNearlyEqual(Instance->GetPlayRate(), LastOriginalPlayRate, .001f))
        {
            SlowedAnim->Montage_Resume(SlowedMontage.Get());
            ++HitPauseRestoreCount;
        }
        else if (!bFullHitStopActive && FMath::IsNearlyEqual(Instance->GetPlayRate(),LastAppliedPlayRate,.001f))
        {
            Instance->SetPlayRate(LastOriginalPlayRate);
            ++HitPauseRestoreCount;
        }
    }
    RestoreVictims(true);
    SlowedAnim.Reset();
    SlowedMontage.Reset();
    SlowedSerial = MontageInstanceId = INDEX_NONE;
    bHitPauseActive = false;
    bFullHitStopActive = false;
    EndsAt = 0.;
    SetComponentTickEnabled(false);
}

double USamuraiAttackHitPauseComponent::PauseClock() const
{
    return GetWorld() ? (bFullHitStopActive ? GetWorld()->GetTimeSeconds() : GetWorld()->GetRealTimeSeconds()) : 0.;
}

void USamuraiAttackHitPauseComponent::FreezeVictim(AActor* Victim)
{
    ACharacter* Character = Cast<ACharacter>(Victim);
    USkeletalMeshComponent* Mesh = Character ? Character->GetMesh() : nullptr;
    const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Victim);
    if (!bFullHitStopActive || !IsValid(Mesh) || Victim == GetOwner() || !ASC
        || ASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f
        || Mesh->GlobalAnimRateScale <= 0.f || !FMath::IsFinite(Mesh->GlobalAnimRateScale)) return;
    for (const FVictimFreeze& Entry : FrozenVictims) if (Entry.Mesh == Mesh) return;
    FrozenVictims.Add({Victim, Mesh, Mesh->GlobalAnimRateScale});
    if (ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(Victim)) Enemy->BeginWeaponHitPause();
    Mesh->GlobalAnimRateScale = 0.f;
    ++VictimFreezeCount;
}

void USamuraiAttackHitPauseComponent::RestoreVictims(bool bAll)
{
    for (int32 Index = FrozenVictims.Num() - 1; Index >= 0; --Index)
    {
        FVictimFreeze& Entry = FrozenVictims[Index];
        AActor* Actor = Entry.Actor.Get();
        USkeletalMeshComponent* Mesh = Entry.Mesh.Get();
        const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor);
        const bool bDead = !ASC || ASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f;
        if (!bAll && IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Mesh && !bDead
            && FMath::IsNearlyZero(Mesh->GlobalAnimRateScale)) continue;
        if (Mesh && FMath::IsNearlyZero(Mesh->GlobalAnimRateScale))
        {
            Mesh->GlobalAnimRateScale = Entry.OriginalRate;
            ++VictimRestoreCount;
        }
        if (ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(Actor)) Enemy->EndWeaponHitPause();
        FrozenVictims.RemoveAtSwap(Index);
    }
}

void USamuraiAttackHitPauseComponent::ConfirmLightHit(UAnimMontage* Montage, int32 Serial, FName HitGroup, ESamuraiActionId Action, AActor* Victim)
{
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    USamuraiCombatComponent* Combat = Player ? Player->Combat.Get() : nullptr;
    if (!IsActive() || !GetWorld() || !Player || !Player->CombatAttributes || Player->CombatAttributes->GetHealth() <= 0.f
        || !Combat || Combat->ActionSerial != Serial || Combat->GetCurrentAction() != Action || !SamuraiCombat::IsLight(Action)
        || !Combat->GetActiveAbility() || Combat->GetActiveAbility()->GetActionMontage() != Montage || !Montage || HitGroup.IsNone()) return;
    if (Serial < SeenSerial) return;
    if (Serial == SeenSerial && SeenGroups.Contains(HitGroup))
    {
        if (bHitPauseActive && Serial == SlowedSerial && PauseClock() < EndsAt) FreezeVictim(Victim);
        return;
    }
    if (Serial != SeenSerial) { SeenSerial = Serial; SeenGroups.Reset(); }
    SeenGroups.Add(HitGroup); // One impact per swing group, not one slowdown per victim.
    ClearHitPause();
    UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance();
    FAnimMontageInstance* Instance = Anim ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
    const USamuraiEnergyConfig* EnergyConfig = Player->Energy ? Player->Energy->Config.Get() : nullptr;
    const bool bEnhanced = Player->JustCombat && Player->JustCombat->AttackTierSnapshot >= 1 && EnergyConfig;
    const bool bHigh = bEnhanced && Player->JustCombat->AttackTierSnapshot == 2;
    float Duration = bEnhanced ? EnergyConfig->JustHitPauseSeconds
        : (Action == ESamuraiActionId::Light3 ? Light3Seconds : Action == ESamuraiActionId::Light2 ? Light2Seconds : Light1Seconds);
    if (bHigh)
        Duration = Action == ESamuraiActionId::Light4 ? EnergyConfig->HighFinisherHitStopSeconds
            : Action == ESamuraiActionId::Light1 ? EnergyConfig->HighFirstHitStopSeconds
            : Player->JustCombat->bEnteredFromJust ? EnergyConfig->HighJustHitStopSeconds : EnergyConfig->HighOrdinaryHitStopSeconds;
    const float RateMultiplier = bEnhanced ? EnergyConfig->JustHitPauseRate : PlayRateMultiplier;
    if (!Instance || Instance->IsStopped() || !Instance->IsPlaying() || !FMath::IsFinite(Duration) || Duration <= 0.f
        || (!bHigh && (!FMath::IsFinite(RateMultiplier) || RateMultiplier >= 1.f))) return;
    LastOriginalPlayRate = Instance->GetPlayRate();
    if (!FMath::IsFinite(LastOriginalPlayRate) || LastOriginalPlayRate <= 0.f) return;
    LastAppliedPlayRate = bHigh ? 0.f : LastOriginalPlayRate * FMath::Clamp(RateMultiplier,.01f,1.f);
    LastHitPauseSeconds = FMath::Clamp(Duration,0.f,bHigh ? .5f : bEnhanced ? .25f : .12f);
    SlowedAnim = Anim;
    SlowedMontage = Montage;
    SlowedSerial = Serial;
    MontageInstanceId = Instance->GetInstanceID();
    bFullHitStopActive = bHigh;
    EndsAt = PauseClock() + LastHitPauseSeconds;
    // Siegfried's hitstop freezes montage time completely and counts world time;
    // camera, input and the rest of the world remain live. Mid/low retain their slowdown.
    if (bHigh) Instance->Pause();
    else Instance->SetPlayRate(LastAppliedPlayRate);
    bHitPauseActive = true;
    FreezeVictim(Victim);
    ++HitPauseCount;
    SetComponentTickEnabled(true);
}

void USamuraiAttackHitPauseComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime,TickType,TickFunction);
    const ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    const USamuraiCombatComponent* Combat = Player ? Player->Combat.Get() : nullptr;
    FAnimMontageInstance* Instance = ResolveInstance();
    RestoreVictims(false);
    if (!GetWorld() || !Player || !Player->CombatAttributes || Player->CombatAttributes->GetHealth() <= 0.f
        || !Combat || Combat->ActionSerial != SlowedSerial || !SamuraiCombat::IsLight(Combat->GetCurrentAction())
        || !Instance || (bFullHitStopActive ? Instance->IsPlaying()
            || !FMath::IsNearlyEqual(Instance->GetPlayRate(), LastOriginalPlayRate, .001f)
            : !FMath::IsNearlyEqual(Instance->GetPlayRate(),LastAppliedPlayRate,.001f))
        || PauseClock() >= EndsAt) ClearHitPause();
}

bool USamuraiAttackHitPauseComponent::IsInputWindowOpen(int32 Serial) const
{
    const FAnimMontageInstance* Instance = ResolveInstance();
    return bHitPauseActive && Serial == SlowedSerial && GetWorld() && PauseClock() < EndsAt && Instance
        && (bFullHitStopActive ? !Instance->IsPlaying() && FMath::IsNearlyEqual(Instance->GetPlayRate(), LastOriginalPlayRate, .001f)
            : Instance->IsPlaying() && FMath::IsNearlyEqual(Instance->GetPlayRate(), LastAppliedPlayRate, .001f));
}

float USamuraiAttackHitPauseComponent::GetInputWindowSecondsRemaining() const
{
    return IsInputWindowOpen(SlowedSerial) ? static_cast<float>(FMath::Max(0., EndsAt - PauseClock())) : 0.f;
}

void USamuraiAttackHitPauseComponent::Deactivate() { ClearHitPause(); Super::Deactivate(); }
void USamuraiAttackHitPauseComponent::EndPlay(const EEndPlayReason::Type Reason) { ClearHitPause(); Super::EndPlay(Reason); }
