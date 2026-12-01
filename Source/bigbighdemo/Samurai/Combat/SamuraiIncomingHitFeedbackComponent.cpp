#include "SamuraiIncomingHitFeedbackComponent.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatAudioComponent.h"
#include "SamuraiCombatAttributeSet.h"
#include "Samurai/Enemy/SamuraiEnemyAttackComponent.h"
#include "Samurai/Enemy/SamuraiEnemyMove.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/SamuraiCameraComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "AudioDeviceHandle.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace SamuraiIncomingFeedback
{
    struct FGeometry
    {
        TArray<FVector> Vertices, Normals;
        TArray<int32> Triangles;
        TArray<FVector2D> UV;
        TArray<FLinearColor> Colors;
        void Quad(FVector A, FVector B, FVector C, FVector D, FLinearColor Color, FVector Origin)
        {
            const int32 First = Vertices.Num();
            const FVector Normal = FVector::CrossProduct(B-A,C-A).GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
            Vertices.Append({A-Origin,B-Origin,C-Origin,D-Origin});
            Normals.Append({Normal,Normal,Normal,Normal});
            Triangles.Append({First,First+1,First+2,First,First+2,First+3});
            UV.Append({FVector2D(0,0),FVector2D(0,1),FVector2D(1,1),FVector2D(1,0)});
            Colors.Append({Color,Color,Color,Color});
        }
        void Submit(UProceduralMeshComponent* Mesh, int32 Index) const
        {
            if (Vertices.IsEmpty()) { Mesh->ClearMeshSection(Index); return; }
            Mesh->CreateMeshSection_LinearColor(Index,Vertices,Triangles,Normals,UV,Colors,TArray<FProcMeshTangent>(),false);
        }
    };
    FVector Side(FVector Axis, FVector Reference)
    {
        FVector Result = FVector::CrossProduct(Axis,Reference).GetSafeNormal();
        if (Result.IsNearlyZero()) Result = FVector::CrossProduct(Axis,FVector::RightVector).GetSafeNormal();
        return Result.IsNearlyZero() ? FVector::ForwardVector : Result;
    }
}

USamuraiIncomingHitFeedbackComponent::USamuraiIncomingHitFeedbackComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
    bAutoActivate = true;
    SparkMaterialAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Materials/M_CounterRibbon.M_CounterRibbon"));
    PulseMaterialAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Materials/M_CounterSoftPulse.M_CounterSoftPulse"));
    DamageSoundAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/SW_CounterGroundImpact.SW_CounterGroundImpact"));
    GuardSoundAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/SW_CounterMetalImpact.SW_CounterMetalImpact"));
}

void USamuraiIncomingHitFeedbackComponent::BeginPlay()
{
    Super::BeginPlay();
    SparkMaterial = SparkMaterialAsset.LoadSynchronous();
    PulseMaterial = PulseMaterialAsset.LoadSynchronous();
    DamageSound = DamageSoundAsset.LoadSynchronous();
    GuardSound = GuardSoundAsset.LoadSynchronous();
    bAssetsReady = SparkMaterial && PulseMaterial && DamageSound && GuardSound;
    if (!GetOwner() || GetNetMode() == NM_DedicatedServer) return;
    EffectMesh = NewObject<UProceduralMeshComponent>(GetOwner(),TEXT("IncomingContactVisuals"),RF_Transient);
    EffectMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    EffectMesh->SetGenerateOverlapEvents(false);
    EffectMesh->SetCanEverAffectNavigation(false);
    EffectMesh->SetCastShadow(false);
    EffectMesh->bReceivesDecals = false;
    EffectMesh->SetAbsolute(true,true,true);
    EffectMesh->RegisterComponent();
    EffectMesh->SetMaterial(0,SparkMaterial);
    EffectMesh->SetMaterial(1,PulseMaterial);
    ContactAudio = NewObject<UAudioComponent>(GetOwner(),TEXT("IncomingContactAudio"),RF_Transient);
    ContactAudio->bAutoActivate = false;
    ContactAudio->bAutoDestroy = false;
    ContactAudio->bStopWhenOwnerDestroyed = true;
    ContactAudio->bAllowSpatialization = true;
    ContactAudio->SetAbsolute(true,true,true);
    FSoundAttenuationSettings Attenuation;
    Attenuation.bAttenuate = Attenuation.bSpatialize = true;
    Attenuation.AttenuationShape = EAttenuationShape::Sphere;
    Attenuation.AttenuationShapeExtents = FVector(150.f,0.f,0.f);
    Attenuation.FalloffDistance = 1300.f;
    ContactAudio->AdjustAttenuation(Attenuation);
    ContactAudio->RegisterComponent();
}

bool USamuraiIncomingHitFeedbackComponent::OwnerAlive() const
{
    const ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    return IsValid(Player) && !Player->IsActorBeingDestroyed() && Player->CombatAttributes
        && Player->CombatAttributes->GetHealth() > 0.f;
}

bool USamuraiIncomingHitFeedbackComponent::CounterOwnsPresentation() const
{
    const ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    return Player && ((Player->Combat && (Player->Combat->IsCounterSkill() || Player->Combat->IsPrecisionDefenseHolding()))
        || (Player->SamuraiCamera && Player->SamuraiCamera->IsCombatPresentationActive()));
}

FAnimMontageInstance* USamuraiIncomingHitFeedbackComponent::ResolveSlowedInstance() const
{
    if (!SlowedAnim.IsValid() || !SlowedMontage.IsValid()) return nullptr;
    FAnimMontageInstance* Instance = SlowedAnim->GetActiveInstanceForMontage(SlowedMontage.Get());
    return Instance && Instance->GetInstanceID() == SlowedInstanceId && !Instance->IsStopped() ? Instance : nullptr;
}

void USamuraiIncomingHitFeedbackComponent::RestoreHitStop()
{
    RestoreReceiverHitStop();
    if (FAnimMontageInstance* Instance = ResolveSlowedInstance())
        if (FMath::IsNearlyEqual(Instance->GetPlayRate(),AppliedPlayRate,.001f))
        {
            // Never resume a paused instance or overwrite a new system's rate.
            Instance->SetPlayRate(OriginalPlayRate);
            ++HitStopRestoreCount;
        }
    SlowedAttacker.Reset(); SlowedAnim.Reset(); SlowedMontage.Reset();
    SlowedInstanceId = SlowedAttackSerial = INDEX_NONE;
    HitStopEndsAt = 0.;
    bHitStopActive = false;
}

void USamuraiIncomingHitFeedbackComponent::RestoreReceiverHitStop()
{
    if (SlowedReceiverAnim.IsValid() && SlowedReceiverMontage.IsValid())
        if (FAnimMontageInstance* Instance = SlowedReceiverAnim->GetActiveInstanceForMontage(SlowedReceiverMontage.Get()))
            if (Instance->GetInstanceID() == SlowedReceiverInstanceId && !Instance->IsStopped()
                && FMath::IsNearlyEqual(Instance->GetPlayRate(), ReceiverAppliedPlayRate, .001f))
            {
                Instance->SetPlayRate(ReceiverOriginalPlayRate);
                ++ReceiverHitStopRestoreCount;
            }
    SlowedReceiverAnim.Reset(); SlowedReceiverMontage.Reset();
    SlowedReceiverInstanceId = INDEX_NONE;
    bReceiverHitStopActive = false;
}

void USamuraiIncomingHitFeedbackComponent::StartHitStop(AActor* Attacker, int32 Serial, bool bHeavy)
{
    RestoreHitStop();
    const USamuraiEnemyAttackComponent* Attack = Attacker->FindComponentByClass<USamuraiEnemyAttackComponent>();
    const ACharacter* Character = Cast<ACharacter>(Attacker);
    UAnimInstance* Anim = Character && Character->GetMesh() ? Character->GetMesh()->GetAnimInstance() : nullptr;
    const USamuraiEnemyMove* Move = Attack ? Attack->GetCurrentMove() : nullptr;
    UAnimMontage* Montage = Move ? Move->Montage.Get() : nullptr;
    FAnimMontageInstance* Instance = Anim && Montage ? Anim->GetActiveInstanceForMontage(Montage) : nullptr;
    const float RequestedDuration = Move && Move->ImpactHitPauseSeconds > 0.f
        ? Move->ImpactHitPauseSeconds : (bHeavy ? HeavyHitStopSeconds : LightHitStopSeconds);
    const float Duration = FMath::IsFinite(RequestedDuration) ? FMath::Clamp(RequestedDuration,0.f,.12f) : 0.f;
    if (!Attack || !Attack->IsAttacking() || Attack->AttackSerial != Serial || !Instance
        || Instance->IsStopped() || !Instance->IsPlaying() || Duration <= 0.f || CounterOwnsPresentation()) return;
    OriginalPlayRate = Instance->GetPlayRate();
    if (!FMath::IsFinite(OriginalPlayRate) || OriginalPlayRate <= 0.f) return;
    const float Multiplier = Move && Move->ImpactHitPauseSeconds > 0.f ? Move->ImpactHitPauseMultiplier : HitStopPlayRateMultiplier;
    if (!FMath::IsFinite(Multiplier) || Multiplier >= 1.f) return;
    AppliedPlayRate = OriginalPlayRate * FMath::Clamp(Multiplier,.02f,1.f);
    SlowedAttacker = Attacker; SlowedAnim = Anim; SlowedMontage = Montage;
    SlowedInstanceId = Instance->GetInstanceID(); SlowedAttackSerial = Serial;
    HitStopEndsAt = GetWorld()->GetRealTimeSeconds() + Duration;
    LastHitStopSeconds = Duration;
    Instance->SetPlayRate(AppliedPlayRate);
    bHitStopActive = true;
    ++HitStopCount;
    // Slow only the exact receiver reaction instance. Camera, input buffering,
    // gravity and the rest of the world retain their normal clocks.
    const ACharacter* Receiver = Cast<ACharacter>(GetOwner());
    UAnimInstance* ReceiverAnim = Receiver && Receiver->GetMesh() ? Receiver->GetMesh()->GetAnimInstance() : nullptr;
    UAnimMontage* Reaction = LightHitMontage.IsValid() ? LightHitMontage.Get()
        : (StrongHitMontage.IsValid() ? StrongHitMontage.Get() : KnockdownMontage.Get());
    FAnimMontageInstance* ReceiverInstance = ReceiverAnim && Reaction ? ReceiverAnim->GetActiveInstanceForMontage(Reaction) : nullptr;
    if (ReceiverInstance && ReceiverInstance->IsPlaying() && !ReceiverInstance->IsStopped())
    {
        ReceiverOriginalPlayRate = ReceiverInstance->GetPlayRate();
        ReceiverAppliedPlayRate = ReceiverOriginalPlayRate * FMath::Clamp(Multiplier, .02f, 1.f);
        SlowedReceiverAnim = ReceiverAnim; SlowedReceiverMontage = Reaction;
        SlowedReceiverInstanceId = ReceiverInstance->GetInstanceID();
        ReceiverInstance->SetPlayRate(ReceiverAppliedPlayRate);
        bReceiverHitStopActive = true;
        ++ReceiverHitStopCount;
    }
}

bool USamuraiIncomingHitFeedbackComponent::PlayKnockdownMontage(UAnimMontage* Montage, float PlayRate)
{
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    UAnimInstance* Anim = Player && Player->GetMesh() ? Player->GetMesh()->GetAnimInstance() : nullptr;
    if (!Anim || !Montage) return false;
    // Air and Land intentionally hold their final pose. Montage_Play(false)
    // does not stop even another montage in the same slot group, so retire our
    // previous phase explicitly before transferring the presentation lease.
    if (KnockdownMontage.IsValid())
        if (const FAnimMontageInstance* Previous = Anim->GetActiveInstanceForMontage(KnockdownMontage.Get()))
            if (Previous->GetInstanceID() == KnockdownInstanceId) Anim->Montage_Stop(.08f,KnockdownMontage.Get());
    if (Anim->Montage_Play(Montage,PlayRate,EMontagePlayReturnType::MontageLength,0.f,false) <= 0.f) return false;
    const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage);
    KnockdownMontage = Montage;
    KnockdownInstanceId = Instance ? Instance->GetInstanceID() : INDEX_NONE;
    return Instance != nullptr;
}

float USamuraiIncomingHitFeedbackComponent::GetKnockdownAirBrakingScale() const
{
    return KnockdownState == ESamuraiIncomingKnockdownState::Airborne && KnockdownMove.IsValid()
        && FMath::IsFinite(KnockdownMove->KnockdownAirBrakingScale)
        ? FMath::Clamp(KnockdownMove->KnockdownAirBrakingScale, 0.f, 1.f) : 1.f;
}

float USamuraiIncomingHitFeedbackComponent::GetKnockdownCancelDelayRemaining() const
{
    const double ProtectionStart = KnockdownLandedAt;
    return IsIncomingKnockdownActive() && ProtectionStart >= 0. && GetWorld()
        ? FMath::Max(0.f, FMath::Clamp(KnockdownOtherActionDelay, 0.f, .4f)
            - static_cast<float>(GetWorld()->GetTimeSeconds() - ProtectionStart)) : 0.f;
}

float USamuraiIncomingHitFeedbackComponent::GetProtectedInputBufferSeconds() const
{
    if (IsLightHitRecoilActive())
    {
        if (bLightRecoilPending) return LightRecoilSeconds + .3f;
        if (const ACharacter* Player = Cast<ACharacter>(GetOwner()))
            if (const TSharedPtr<FRootMotionSource> Source = Player->GetCharacterMovement()->GetRootMotionSourceByID(LightHitRootMotionId))
                return FMath::Max(0.f, Source->GetDuration() - Source->GetTime()) + .15f;
    }
    // A fall can outlast any fixed input buffer. Renew this short lease while
    // airborne; landing replaces it with the actual grounded protection time.
    if (KnockdownState == ESamuraiIncomingKnockdownState::Airborne) return .5f;
    if (bStrongHitReactionActive && GetWorld())
        return FMath::Max(0.f, static_cast<float>(StrongHitEndsAt - GetWorld()->GetRealTimeSeconds())) + .15f;
    return IsIncomingKnockdownActive() ? GetKnockdownCancelDelayRemaining() + .15f : 0.f;
}

ESamuraiActionResponse USamuraiIncomingHitFeedbackComponent::GetReactionResponse(ESamuraiActionId Action) const
{
    if (Action == ESamuraiActionId::None || Action == ESamuraiActionId::Counter) return ESamuraiActionResponse::Deny;
    if (IsLightHitRecoilActive() || bStrongHitReactionActive || KnockdownState == ESamuraiIncomingKnockdownState::Airborne)
        return Action == ESamuraiActionId::Move ? ESamuraiActionResponse::Deny : ESamuraiActionResponse::Buffer;
    if (IsIncomingKnockdownActive())
    {
        if (Action == ESamuraiActionId::Dodge || GetKnockdownCancelDelayRemaining() <= 0.f) return ESamuraiActionResponse::Interrupt;
        return Action == ESamuraiActionId::Move ? ESamuraiActionResponse::Deny : ESamuraiActionResponse::Buffer;
    }
    return ESamuraiActionResponse::Interrupt;
}

void USamuraiIncomingHitFeedbackComponent::CancelReactionForAction(ESamuraiActionId Action)
{
    if (GetReactionResponse(Action) != ESamuraiActionResponse::Interrupt) return;
    if (bLightHitReactionActive) { ++LightHitCancelCount; ClearLightHitReaction(); }
    if (IsIncomingKnockdownActive())
    {
        ++KnockdownCancelCount;
        ClearKnockdown(false, Action == ESamuraiActionId::Dodge ? .14f : .10f);
    }
}

bool USamuraiIncomingHitFeedbackComponent::IsLightHitRecoilActive() const
{
    if (bLightRecoilPending) return true;
    const ACharacter* Player = Cast<ACharacter>(GetOwner());
    if (!Player || !LightHitRootMotionId) return false;
    const TSharedPtr<FRootMotionSource> Source = Player->GetCharacterMovement()->GetRootMotionSourceByID(LightHitRootMotionId);
    return Source.IsValid() && !Source->Status.HasFlag(ERootMotionSourceStatusFlags::Finished)
        && !Source->Status.HasFlag(ERootMotionSourceStatusFlags::MarkedForRemoval);
}

void USamuraiIncomingHitFeedbackComponent::TickLightHitRecoil()
{
    ACharacter* Player = Cast<ACharacter>(GetOwner());
    if (!Player) return;
    UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
    if (!Movement->IsMovingOnGround())
    {
        // Walking off an edge returns to normal falling physics, never a forced teleport.
        bLightRecoilPending = false;
        if (LightHitRootMotionId) Movement->RemoveRootMotionSourceByID(LightHitRootMotionId);
        LightHitRootMotionId = 0;
        return;
    }
    if (!bLightRecoilPending || bHitStopActive) return;
    bLightRecoilPending = false;
    TSharedPtr<FRootMotionSource_ConstantForce> Recoil = MakeShared<FRootMotionSource_ConstantForce>();
    Recoil->InstanceName = TEXT("SamuraiLightHitRecoil");
    Recoil->Priority = 650;
    Recoil->AccumulateMode = ERootMotionAccumulateMode::Override;
    Recoil->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
    Recoil->Settings.UnSetFlag(ERootMotionSourceSettingsFlags::DisablePartialEndTick);
    Recoil->Duration = LightRecoilSeconds;
    Recoil->Force = LightRecoilDirection * LastLightHitRecoilDistance / LightRecoilSeconds;
    Recoil->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
    Recoil->FinishVelocityParams.ClampVelocity = 0.f;
    LightHitRootMotionId = Movement->ApplyRootMotionSource(Recoil);
    ++LightHitRecoilCount;
}

void USamuraiIncomingHitFeedbackComponent::StartLightHitReaction(AActor* Attacker, const USamuraiEnemyMove* Move)
{
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    UAnimMontage* Montage = Move ? Move->PlayerLightHitMontage.Get() : nullptr;
    UAnimInstance* Anim = Player ? Player->GetMesh()->GetAnimInstance() : nullptr;
    if (!Montage || !Anim || !Player->Combat || !OwnerAlive() || IsStrongHitReacting() || CounterOwnsPresentation()
        || Montage->HasRootMotion() || Montage->GetSkeleton() != Player->GetMesh()->GetSkeletalMeshAsset()->GetSkeleton()
        || Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != TEXT("FullBody")) return;
    ClearLightHitReaction();
    LastLightHitInterruptedAction = Player->Combat->GetCurrentAction();
    LastLightHitInterruptedPhase = Player->Combat->GetCurrentPhase();
    bLightHitInterruptedProtectedGuard = Player->Combat->IsGuardActionProtected() && !Player->Combat->IsGuardDefenseActive();
    LastLightHitRecoilDistance = FMath::IsFinite(Move->PlayerLightHitRecoilDistance)
        ? FMath::Clamp(Move->PlayerLightHitRecoilDistance, 0.f, 200.f) : 100.f;
    LightRecoilSeconds = FMath::IsFinite(Move->PlayerLightHitRecoilSeconds)
        ? FMath::Clamp(Move->PlayerLightHitRecoilSeconds, .1f, .6f) : .32f;
    LightRecoilDirection = IsValid(Attacker) ? (Player->GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D()
        : -Player->GetActorForwardVector();
    if (LightRecoilDirection.IsNearlyZero()) LightRecoilDirection = -Player->GetActorForwardVector();
    bLightHitReactionActive = true;
    bLightRecoilPending = Player->GetCharacterMovement()->IsMovingOnGround() && LastLightHitRecoilDistance > 0.f;
    Player->Combat->CancelCurrentAction(); // Protection is already published to cancellation delegates.
    Player->StopJumping();
    if (bLightRecoilPending)
    {
        Player->GetCharacterMovement()->StopMovementImmediately();
        Player->GetCharacterMovement()->ConsumeInputVector();
    }
    if (Anim->Montage_Play(Montage, 1.f, EMontagePlayReturnType::MontageLength, 0.f, false) <= 0.f)
    { ClearLightHitReaction(); return; }
    const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage);
    LightHitMontage = Montage;
    LightHitInstanceId = Instance ? Instance->GetInstanceID() : INDEX_NONE;
    // Watchdog only. Normal completion follows the montage, including its hit pause.
    LightHitEndsAt = GetWorld()->GetRealTimeSeconds() + Montage->GetPlayLength() + .5;
    bLightHitReactionActive = true;
    ++LightHitReactionCount;
}

void USamuraiIncomingHitFeedbackComponent::ClearLightHitReaction()
{
    if (SlowedReceiverMontage == LightHitMontage) RestoreReceiverHitStop();
    if (ACharacter* Player = Cast<ACharacter>(GetOwner()))
        if (LightHitRootMotionId) Player->GetCharacterMovement()->RemoveRootMotionSourceByID(LightHitRootMotionId);
    LightHitRootMotionId = 0;
    bLightRecoilPending = false;
    if (const ACharacter* Player = Cast<ACharacter>(GetOwner()))
        if (UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance())
            if (LightHitMontage.IsValid())
                if (const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(LightHitMontage.Get()))
                    if (Instance->GetInstanceID() == LightHitInstanceId) Anim->Montage_Stop(.04f, LightHitMontage.Get());
    LightHitMontage.Reset();
    LightHitInstanceId = INDEX_NONE;
    LightHitEndsAt = -1.;
    bLightHitReactionActive = false;
}

void USamuraiIncomingHitFeedbackComponent::StartKnockdown(AActor* Attacker, const USamuraiEnemyMove* Move, FVector ImpactOrigin)
{
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    if (!Move || !Move->bKnocksPlayerDown || !Player || !Player->HasAuthority() || !Player->Combat
        || !OwnerAlive() || !IsValid(Attacker) || IsIncomingKnockdownActive() || CounterOwnsPresentation()) return;
    UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
    const USkeletalMesh* Mesh = Player->GetMesh()->GetSkeletalMeshAsset();
    if ((!Movement->IsMovingOnGround() && !Movement->IsFalling()) || !Mesh || !Player->GetMesh()->GetAnimInstance()) return;
    for (const UAnimMontage* Montage : { Move->KnockdownAirMontage.Get(), Move->KnockdownLandMontage.Get(), Move->KnockdownGetUpMontage.Get() })
        if (!Montage || Montage->GetSkeleton() != Mesh->GetSkeleton() || Montage->HasRootMotion()
            || Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != TEXT("FullBody")
            || !FMath::IsFinite(Montage->GetPlayLength()) || Montage->GetPlayLength() <= .02f) return;
    if (!FMath::IsFinite(Move->KnockdownHorizontalSpeed) || !FMath::IsFinite(Move->KnockdownVerticalSpeed)
        || !FMath::IsFinite(Move->KnockdownGroundHoldSeconds) || !FMath::IsFinite(Move->KnockdownGetUpPlayRate)) return;
    ClearStrongHitReaction();
    ClearLightHitReaction();
    KnockdownLandedAt = -1.;
    KnockdownState = ESamuraiIncomingKnockdownState::Airborne; // Own input before cancellation delegates.
    KnockdownMove = Move;
    Player->Combat->CancelCurrentAction();
    Player->StopJumping();
    if (!PlayKnockdownMontage(Move->KnockdownAirMontage,1.f)) { ClearKnockdown(); return; }
    FVector Away = (Player->GetActorLocation() - ImpactOrigin).GetSafeNormal2D();
    if (Away.IsNearlyZero()) Away = -Player->GetActorForwardVector();
    Movement->StopMovementImmediately();
    Movement->ConsumeInputVector();
    KnockdownStartZ = Player->GetActorLocation().Z;
    KnockdownPeakHeight = 0.f;
    KnockdownStartedAt = GetWorld()->GetTimeSeconds();
    KnockdownPhaseEndsAt = 0.;
    bKnockdownObservedFalling = false;
    // CMC consumes the launch next tick, then owns gravity, ceiling/wall sweeps and landing.
    const float FlightSeconds = 2.f * FMath::Clamp(Move->KnockdownVerticalSpeed,100.f,1200.f)
        / FMath::Max(1.f, FMath::Abs(Movement->GetGravityZ()));
    const float HorizontalSpeed = FMath::IsFinite(Move->KnockdownHorizontalDistance) && Move->KnockdownHorizontalDistance > 0.f
        ? FMath::Clamp(Move->KnockdownHorizontalDistance, 0.f, 600.f) / FMath::Max(.1f, FlightSeconds)
        : FMath::Clamp(Move->KnockdownHorizontalSpeed,0.f,1000.f);
    Player->LaunchCharacter(Away * HorizontalSpeed
        + FVector::UpVector * FMath::Clamp(Move->KnockdownVerticalSpeed,100.f,1200.f),true,true);
    ++KnockdownCount;
    SetComponentTickEnabled(true);
}

void USamuraiIncomingHitFeedbackComponent::NotifyLanded(const FHitResult& Hit)
{
    if (KnockdownState != ESamuraiIncomingKnockdownState::Airborne || !KnockdownMove.IsValid()
        || !OwnerAlive() || !Hit.IsValidBlockingHit()) return;
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    // Character::Landed runs before CMC switches Falling to Walking. The callback
    // itself is our ground evidence; never fabricate it from a flight timeout.
    Player->GetCharacterMovement()->StopMovementImmediately();
    KnockdownState = ESamuraiIncomingKnockdownState::Grounded;
    KnockdownLandedAt = GetWorld()->GetTimeSeconds();
    ++KnockdownLandingCount;
    if (!PlayKnockdownMontage(KnockdownMove->KnockdownLandMontage,1.f)) { ClearKnockdown(); return; }
    KnockdownPhaseEndsAt = GetWorld()->GetTimeSeconds() + KnockdownMove->KnockdownLandMontage->GetPlayLength()
        + FMath::Clamp(KnockdownMove->KnockdownGroundHoldSeconds,0.f,1.f);
}

void USamuraiIncomingHitFeedbackComponent::TickKnockdown()
{
    if (!IsIncomingKnockdownActive()) return;
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    if (!Player || !Player->GetController() || !OwnerAlive() || !KnockdownMove.IsValid()) { ClearKnockdown(); return; }
    UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
    UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance();
    FAnimMontageInstance* Instance = Anim && KnockdownMontage.IsValid()
        ? Anim->GetActiveInstanceForMontage(KnockdownMontage.Get()) : nullptr;
    const double Now = GetWorld()->GetTimeSeconds();
    KnockdownPeakHeight = FMath::Max(KnockdownPeakHeight,Player->GetActorLocation().Z - KnockdownStartZ);
    if (KnockdownState == ESamuraiIncomingKnockdownState::Airborne)
    {
        bKnockdownObservedFalling |= Movement->IsFalling();
        // Failed/overridden pending launches release their input lease. Once
        // airborne, only real landing or explicit cleanup may end the fall.
        if (!bKnockdownObservedFalling && Now > KnockdownStartedAt + .25) { ClearKnockdown(); return; }
    }
    else if (Movement->IsFalling())
    {
        // A moving platform or external impulse may remove the floor mid-recovery.
        KnockdownState = ESamuraiIncomingKnockdownState::Airborne;
        bKnockdownObservedFalling = true;
        if (!PlayKnockdownMontage(KnockdownMove->KnockdownAirMontage,1.f)) ClearKnockdown();
        return;
    }
    if (KnockdownState == ESamuraiIncomingKnockdownState::GettingUp && Now >= KnockdownPhaseEndsAt - .02)
    {
        ClearKnockdown(true);
        return;
    }
    if (!Instance || Instance->GetInstanceID() != KnockdownInstanceId)
    {
        // Do not stop an unrelated montage that took ownership after this lease.
        ClearKnockdown();
        return;
    }
    if (KnockdownState != ESamuraiIncomingKnockdownState::GettingUp)
    {
        const float HoldPosition = FMath::Max(0.f,KnockdownMontage->GetPlayLength() - .04f);
        if (Instance->GetPosition() >= HoldPosition)
        {
            Instance->SetPosition(HoldPosition);
            Instance->SetPlayRate(0.f);
        }
    }
    if (KnockdownState == ESamuraiIncomingKnockdownState::Grounded && Now >= KnockdownPhaseEndsAt)
    {
        const float Rate = FMath::Clamp(KnockdownMove->KnockdownGetUpPlayRate,.5f,2.f);
        KnockdownState = ESamuraiIncomingKnockdownState::GettingUp;
        if (!PlayKnockdownMontage(KnockdownMove->KnockdownGetUpMontage,Rate)) { ClearKnockdown(); return; }
        ++KnockdownGetUpCount;
        KnockdownPhaseEndsAt = Now + KnockdownMove->KnockdownGetUpMontage->GetPlayLength() / Rate;
    }
    else if (KnockdownState == ESamuraiIncomingKnockdownState::GettingUp && Now >= KnockdownPhaseEndsAt - .02)
        ClearKnockdown(true);
}

void USamuraiIncomingHitFeedbackComponent::ClearKnockdown(bool bFinished, float BlendOutSeconds)
{
    const bool bWasActive = IsIncomingKnockdownActive();
    if (ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner()))
        if (UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance())
            if (KnockdownMontage.IsValid())
                if (const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(KnockdownMontage.Get()))
                    if (Instance->GetInstanceID() == KnockdownInstanceId) Anim->Montage_Stop(BlendOutSeconds,KnockdownMontage.Get());
    KnockdownState = ESamuraiIncomingKnockdownState::None;
    KnockdownLandedAt = -1.;
    KnockdownMove.Reset();
    KnockdownMontage.Reset();
    KnockdownInstanceId = INDEX_NONE;
    KnockdownPhaseEndsAt = 0.;
    bKnockdownObservedFalling = false;
    // No movement-mode reset or velocity clamp: an external/fatal airborne fall
    // must continue through CMC even when presentation is explicitly cancelled.
    if (bWasActive && bFinished) ++KnockdownFinishedCount;
}

void USamuraiIncomingHitFeedbackComponent::StartStrongHitReaction(AActor* Attacker, const USamuraiEnemyMove* Move)
{
    ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner());
    if (!Move || !Move->ImpactReactionMontage || !Player || !Player->Combat || !OwnerAlive() || IsIncomingKnockdownActive()
        || CounterOwnsPresentation() || !Player->GetCharacterMovement()->IsMovingOnGround()) return;
    UAnimMontage* Montage = Move->ImpactReactionMontage;
    UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance();
    const USkeletalMesh* Mesh = Player->GetMesh()->GetSkeletalMeshAsset();
    if (!Anim || !Mesh || Montage->GetSkeleton() != Mesh->GetSkeleton() || Montage->HasRootMotion()
        || Montage->SlotAnimTracks.Num() != 1 || Montage->SlotAnimTracks[0].SlotName != TEXT("FullBody")
        || !FMath::IsFinite(Move->ImpactReactionSeconds)) return;
    ClearStrongHitReaction();
    ClearLightHitReaction();
    bStrongHitReactionActive = true; // Own input before Cancel broadcasts callbacks.
    Player->Combat->CancelCurrentAction();
    if (Anim->Montage_Play(Montage,1.f,EMontagePlayReturnType::MontageLength,0.f,false) <= 0.f)
    { bStrongHitReactionActive = false; return; }
    const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage);
    StrongHitMontage = Montage;
    StrongHitInstanceId = Instance ? Instance->GetInstanceID() : INDEX_NONE;
    StrongHitEndsAt = GetWorld()->GetRealTimeSeconds() + FMath::Clamp(Move->ImpactReactionSeconds,.1f,.8f);
    LastStrongHitKnockbackDistance = FMath::IsFinite(Move->ImpactKnockbackDistance)
        ? FMath::Clamp(Move->ImpactKnockbackDistance,0.f,400.f) : 0.f;
    const float Duration = FMath::IsFinite(Move->ImpactKnockbackSeconds)
        ? FMath::Clamp(Move->ImpactKnockbackSeconds,.05f,.5f) : .2f;
    const FVector Away = (Player->GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
    UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
    Movement->StopMovementImmediately();
    if (LastStrongHitKnockbackDistance > 0.f && !Away.IsNearlyZero())
    {
        TSharedPtr<FRootMotionSource_ConstantForce> Recoil = MakeShared<FRootMotionSource_ConstantForce>();
        Recoil->InstanceName = TEXT("SamuraiStrongHitRecoil");
        Recoil->Priority = 650;
        Recoil->AccumulateMode = ERootMotionAccumulateMode::Override;
        Recoil->Settings.SetFlag(ERootMotionSourceSettingsFlags::IgnoreZAccumulate);
        Recoil->Settings.UnSetFlag(ERootMotionSourceSettingsFlags::DisablePartialEndTick);
        Recoil->Duration = Duration;
        Recoil->Force = Away * LastStrongHitKnockbackDistance / Duration;
        Recoil->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
        Recoil->FinishVelocityParams.ClampVelocity = 0.f;
        StrongHitRootMotionId = Movement->ApplyRootMotionSource(Recoil);
    }
    ++StrongHitReactionCount;
}

void USamuraiIncomingHitFeedbackComponent::ClearStrongHitReaction()
{
    if (ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner()))
    {
        if (StrongHitRootMotionId)
        {
            UCharacterMovementComponent* Movement = Player->GetCharacterMovement();
            if (!Movement->IsMovingOnGround())
                if (TSharedPtr<FRootMotionSource> Source = Movement->GetRootMotionSourceByID(StrongHitRootMotionId))
                    Source->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::MaintainLastRootMotionVelocity;
            Movement->RemoveRootMotionSourceByID(StrongHitRootMotionId);
        }
        if (UAnimInstance* Anim = Player->GetMesh()->GetAnimInstance())
            if (StrongHitMontage.IsValid())
                if (const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(StrongHitMontage.Get()))
                    if (Instance->GetInstanceID() == StrongHitInstanceId && !Instance->IsStopped())
                        Anim->Montage_Stop(.08f,StrongHitMontage.Get());
    }
    StrongHitRootMotionId = 0;
    StrongHitMontage.Reset();
    StrongHitInstanceId = INDEX_NONE;
    StrongHitEndsAt = 0.;
    bStrongHitReactionActive = false;
}

void USamuraiIncomingHitFeedbackComponent::ConfirmIncomingContact(AActor* Attacker, const FHitResult& Hit,
    int32 AttackSerial, FName HitGroup, ESamuraiIncomingContactKind Kind, float AuthoredDamage, float AppliedDamage, const USamuraiEnemyMove* ContactMove)
{
    if (!bEnabled || !IsActive() || !GetWorld() || !OwnerAlive() || !IsValid(Attacker) || Attacker == GetOwner()
        || Hit.GetActor() != GetOwner() || AttackSerial < 0 || HitGroup.IsNone()
        || (Kind != ESamuraiIncomingContactKind::Tap && CounterOwnsPresentation())
        || !FMath::IsFinite(AuthoredDamage) || AuthoredDamage <= 0.f
        || (Kind == ESamuraiIncomingContactKind::Damage && (!FMath::IsFinite(AppliedDamage) || AppliedDamage <= 0.f))) return;
    for (auto It = SeenAttacks.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
    FSeenAttack& Seen = SeenAttacks.FindOrAdd(Attacker);
    if (AttackSerial < Seen.Serial || (AttackSerial == Seen.Serial && Seen.Groups.Contains(HitGroup))) return;
    if (AttackSerial != Seen.Serial) { Seen.Serial = AttackSerial; Seen.Groups.Reset(); }
    Seen.Groups.Add(HitGroup);
    const bool bHeavy = AuthoredDamage >= FMath::Max(1.f,HeavyDamageThreshold);
    const USamuraiEnemyAttackComponent* SourceAttack = Attacker->FindComponentByClass<USamuraiEnemyAttackComponent>();
    // Deflection synchronously cancels the attack before presentation. Keep the
    // exact contact's move, rather than silently losing its authored feedback.
    const USamuraiEnemyMove* SourceMove = ContactMove ? ContactMove : (SourceAttack ? SourceAttack->GetCurrentMove() : nullptr);
    const float MoveStrength = SourceMove && FMath::IsFinite(SourceMove->ImpactCameraStrength)
        ? FMath::Clamp(SourceMove->ImpactCameraStrength,0.f,2.f) : 1.f;
    const float Strength = Kind == ESamuraiIncomingContactKind::Damage ? (bHeavy ? 1.25f : 1.f) * MoveStrength
        : (Kind == ESamuraiIncomingContactKind::Tap ? .6f * (SourceMove && SourceMove->TapParryReactionMontage ? FMath::Max(1.f,MoveStrength) : 1.f) : .3f);
    ++ConfirmedContactCount;
    if (Kind == ESamuraiIncomingContactKind::Damage)
    {
        ++DamageFeedbackCount;
        const USamuraiCombatComponent* Combat = GetOwner()->FindComponentByClass<USamuraiCombatComponent>();
        const bool bArmored = Combat && Combat->ResistsHitInterruption(SourceMove);
        if (bArmored) ++HyperArmorContactCount;
        else if (SourceMove && SourceMove->bKnocksPlayerDown)
            StartKnockdown(Attacker,SourceMove,SourceMove->GroundImpactDamageRadius > 0.f ? FVector(Hit.TraceStart) : Attacker->GetActorLocation());
        else if (SourceMove && SourceMove->PlayerLightHitMontage) StartLightHitReaction(Attacker,SourceMove);
        else StartStrongHitReaction(Attacker,SourceMove);
        StartHitStop(Attacker,AttackSerial,bHeavy);
    }
    else if (Kind == ESamuraiIncomingContactKind::Tap) ++TapFeedbackCount;
    else ++BlockFeedbackCount;
    LastContactKind = Kind;

    FVector Point = Hit.bStartPenetrating ? Hit.Location : Hit.ImpactPoint;
    FVector Normal = (Attacker->GetActorLocation()-GetOwner()->GetActorLocation()).GetSafeNormal2D();
    if (Normal.IsNearlyZero()) Normal = FVector::UpVector;
    if (Point.ContainsNaN()) Point = GetOwner()->GetActorLocation();
    if (Hit.bStartPenetrating && FMath::IsFinite(Hit.PenetrationDepth))
        Point += Normal*FMath::Clamp(Hit.PenetrationDepth+2.f,0.f,22.f);
    LastContactPoint = Point;
    if (Pulses.IsEmpty())
    {
        RenderOrigin = GetOwner()->GetActorLocation();
        if (EffectMesh) EffectMesh->SetWorldLocation(RenderOrigin);
    }
    if (Pulses.Num() >= 4) Pulses.RemoveAt(0);
    Pulses.Add({Point,Normal,GetWorld()->GetRealTimeSeconds(),Strength,static_cast<int32>(static_cast<uint32>(AttackSerial)+GetTypeHash(HitGroup)),Kind});
    if (ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner()))
        if (const APlayerController* PC = Cast<APlayerController>(Player->GetController()))
            if (PC->IsLocalController() && PC->GetViewTarget() == Player && Player->SamuraiCamera)
            {
                // The tap close-up already owns its contact impulse. Preserve
                // these sparks/audio without replacing it with a receiver-hit shot.
                if (Kind != ESamuraiIncomingContactKind::Tap)
                    Player->SamuraiCamera->NotifyIncomingHit(Attacker,Strength*FMath::Clamp(CameraStrength,0.f,2.f));
                if (Kind == ESamuraiIncomingContactKind::Block) Player->SamuraiCamera->NotifyGuardImpact(Attacker);
            }
    ++SoundRequestCount;
    bool bUserDefenseAudio = false;
    bool bDefenseAudioPlaying = false;
    if (Kind == ESamuraiIncomingContactKind::Block || Kind == ESamuraiIncomingContactKind::Tap)
        if (USamuraiCombatAudioComponent* Audio = GetOwner()->FindComponentByClass<USamuraiCombatAudioComponent>())
        {
            bUserDefenseAudio = true;
            bDefenseAudioPlaying = Kind == ESamuraiIncomingContactKind::Tap
                ? Audio->ConfirmTap(Point) : Audio->ConfirmBlock(Point);
        }
    if (!bUserDefenseAudio && ContactAudio && GetWorld()->GetAudioDevice().IsValid())
    {
        const bool bDamage = Kind == ESamuraiIncomingContactKind::Damage;
        ContactAudio->Stop();
        ContactAudio->SetWorldLocation(Point);
        ContactAudio->SetSound(bDamage ? DamageSound : GuardSound);
        ContactAudio->SetVolumeMultiplier(FMath::Clamp(bDamage ? DamageVolume*(bHeavy ? 1.15f : 1.f)
            : (Kind == ESamuraiIncomingContactKind::Tap ? TapVolume : BlockVolume),0.f,1.f));
        ContactAudio->SetPitchMultiplier(bDamage ? (bHeavy ? .90f : 1.05f) : (Kind == ESamuraiIncomingContactKind::Tap ? 1.5f : 1.12f));
        ContactAudio->Play();
    }
    bAudioPlaying = bDefenseAudioPlaying || (ContactAudio && ContactAudio->IsPlaying());
    RebuildVisuals(GetWorld()->GetRealTimeSeconds());
    SetComponentTickEnabled(true);
}

void USamuraiIncomingHitFeedbackComponent::RebuildVisuals(double Now)
{
    ActiveVisualCount = 0;
    SamuraiIncomingFeedback::FGeometry Sparks, Soft;
    FVector ViewLocation = GetOwner()->GetActorLocation()+FVector(-300.f,0.f,120.f);
    if (const APawn* Pawn = Cast<APawn>(GetOwner()))
        if (const APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
            if (PC->IsLocalController() && PC->PlayerCameraManager) ViewLocation = PC->PlayerCameraManager->GetCameraLocation();
    for (int32 Index=Pulses.Num()-1; Index>=0; --Index)
    {
        const FContactPulse& Pulse = Pulses[Index];
        const bool bTap = Pulse.Kind == ESamuraiIncomingContactKind::Tap;
        const bool bDamage = Pulse.Kind == ESamuraiIncomingContactKind::Damage;
        const float GuardScale = FMath::Clamp(GuardSparkScale, 1.f, 10.f);
        const float TapScale = FMath::Clamp(Pulse.Strength / .6f, 1.f, 2.f);
        const float Life = bDamage ? .22f : (bTap ? FMath::Min(.2f,.12f * TapScale) : .24f);
        const float Age = FMath::Max(0.f,static_cast<float>(Now-Pulse.Started));
        if (Age >= Life) { Pulses.RemoveAtSwap(Index); continue; }
        ++ActiveVisualCount;
        const float Fade = FMath::Square(1.f-Age/Life);
        const FLinearColor Tint = bTap ? FLinearColor(.55f,1.1f,1.5f,1.f)
            : (bDamage ? FLinearColor(1.4f,.58f,.18f,1.f) : FLinearColor(1.1f,.82f,.4f,1.f));
        const FVector View = (ViewLocation-Pulse.Point).GetSafeNormal();
        const FVector Right = SamuraiIncomingFeedback::Side(View,FVector::UpVector);
        const FVector Up = FVector::CrossProduct(View,Right).GetSafeNormal();
        if (Age < (bDamage ? .09f : .065f))
        {
            const float Size = (bDamage ? 24.f*Pulse.Strength : (bTap ? 12.f * TapScale : 8.f * GuardScale))*(1.f+Age*5.f);
            Soft.Quad(Pulse.Point-Right*Size-Up*Size,Pulse.Point+Right*Size-Up*Size,
                Pulse.Point+Right*Size+Up*Size,Pulse.Point-Right*Size+Up*Size,
                FLinearColor(Tint.R,Tint.G,Tint.B,.55f*Fade),RenderOrigin);
        }
        FRandomStream Random(Pulse.Seed);
        const FVector Side = SamuraiIncomingFeedback::Side(Pulse.Normal,FVector::UpVector);
        const FVector Across = FVector::CrossProduct(Pulse.Normal,Side).GetSafeNormal();
        const int32 Count = bTap ? FMath::RoundToInt(10.f * TapScale) : (bDamage ? 12 : 32);
        for (int32 I=0; I<Count; ++I)
        {
            const float Angle = Random.FRandRange(0.f,2.f*PI);
            const FVector Direction = (Side*FMath::Cos(Angle)+Across*FMath::Sin(Angle)+Pulse.Normal*.35f).GetSafeNormal();
            const float Expansion = !bDamage && !bTap ? GuardScale : 1.f;
            const FVector Point = Pulse.Point+Direction*(Random.FRandRange(bDamage ? 180.f : 100.f,bDamage ? 340.f : 190.f)*Age*Expansion);
            const FVector Width = SamuraiIncomingFeedback::Side(Direction,View)*(bDamage ? 1.1f : (bTap ? .7f : 1.2f));
            const FVector Length = Direction*(bDamage ? 9.f : (bTap ? 7.f : 5.f*GuardScale))*(1.f-Age/Life);
            Sparks.Quad(Point-Length-Width,Point-Length+Width,Point+Length+Width,Point+Length-Width,
                FLinearColor(Tint.R,Tint.G,Tint.B,.8f*Fade),RenderOrigin);
        }
    }
    if (EffectMesh)
    {
        if (SparkMaterial) Sparks.Submit(EffectMesh,0); else EffectMesh->ClearMeshSection(0);
        if (PulseMaterial) Soft.Submit(EffectMesh,1); else EffectMesh->ClearMeshSection(1);
    }
}

void USamuraiIncomingHitFeedbackComponent::TickComponent(float DeltaTime,ELevelTick TickType,FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime,TickType,TickFunction);
    TickKnockdown();
    const ASamuraiCharacter* FeedbackOwner = Cast<ASamuraiCharacter>(GetOwner());
    // Tap's own close-up is also a combat presentation. It must not erase the
    // sparks and stop its newly started sound on the very next frame. A genuine
    // precision hold/Counter still takes ownership and clears receiver feedback.
    const bool bCounterTakesOver = CounterOwnsPresentation()
        && (LastContactKind != ESamuraiIncomingContactKind::Tap
            || (FeedbackOwner && FeedbackOwner->Combat
                && (FeedbackOwner->Combat->IsCounterSkill() || FeedbackOwner->Combat->IsPrecisionDefenseHolding())));
    if (!GetWorld() || !OwnerAlive() || !bEnabled || bCounterTakesOver) { ClearFeedback(); return; }
    const double Now = GetWorld()->GetRealTimeSeconds();
    if (bLightHitReactionActive)
    {
        const ACharacter* Player = Cast<ACharacter>(GetOwner());
        const UAnimInstance* Anim = Player ? Player->GetMesh()->GetAnimInstance() : nullptr;
        const FAnimMontageInstance* Instance = Anim && LightHitMontage.IsValid() ? Anim->GetActiveInstanceForMontage(LightHitMontage.Get()) : nullptr;
        if (!IsLightHitRecoilActive() && (Now >= LightHitEndsAt || !Instance
            || Instance->GetInstanceID() != LightHitInstanceId || Instance->IsStopped())) ClearLightHitReaction();
    }
    if (bStrongHitReactionActive)
    {
        const ACharacter* Player = Cast<ACharacter>(GetOwner());
        const UAnimInstance* Anim = Player ? Player->GetMesh()->GetAnimInstance() : nullptr;
        const FAnimMontageInstance* Instance = Anim && StrongHitMontage.IsValid()
            ? Anim->GetActiveInstanceForMontage(StrongHitMontage.Get()) : nullptr;
        if (Now >= StrongHitEndsAt || !Player || !Player->GetCharacterMovement()->IsMovingOnGround()
            || !Instance || Instance->GetInstanceID() != StrongHitInstanceId || Instance->IsStopped()) ClearStrongHitReaction();
    }
    if (bHitStopActive)
    {
        const USamuraiEnemyAttackComponent* Attack = SlowedAttacker.IsValid()
            ? SlowedAttacker->FindComponentByClass<USamuraiEnemyAttackComponent>() : nullptr;
        if (Now >= HitStopEndsAt || !Attack || !Attack->IsAttacking() || Attack->AttackSerial != SlowedAttackSerial
            || !ResolveSlowedInstance()) RestoreHitStop();
    }
    TickLightHitRecoil();
    RebuildVisuals(Now);
    bAudioPlaying = ContactAudio && ContactAudio->IsPlaying();
    if (const USamuraiCombatAudioComponent* Audio = GetOwner()->FindComponentByClass<USamuraiCombatAudioComponent>())
        bAudioPlaying |= Audio->GetPlayingVoiceCount() > 0;
    if (!bHitStopActive && !bLightHitReactionActive && !IsStrongHitReacting() && ActiveVisualCount == 0 && !bAudioPlaying) SetComponentTickEnabled(false);
}

void USamuraiIncomingHitFeedbackComponent::ClearFeedback()
{
    ClearLightHitReaction();
    RestoreHitStop();
    ClearStrongHitReaction();
    ClearKnockdown();
    if (const ASamuraiCharacter* Player = Cast<ASamuraiCharacter>(GetOwner()))
        if (Player->SamuraiCamera) Player->SamuraiCamera->ClearIncomingHitFeedback();
    Pulses.Reset();
    if (EffectMesh) EffectMesh->ClearAllMeshSections();
    if (ContactAudio) ContactAudio->Stop();
    ActiveVisualCount = 0; bAudioPlaying = false;
    SetComponentTickEnabled(false);
}

void USamuraiIncomingHitFeedbackComponent::Deactivate()
{
    ClearFeedback();
    Super::Deactivate();
}

void USamuraiIncomingHitFeedbackComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    ClearFeedback();
    SeenAttacks.Reset();
    if (EffectMesh) EffectMesh->DestroyComponent();
    if (ContactAudio) ContactAudio->DestroyComponent();
    Super::EndPlay(Reason);
}
