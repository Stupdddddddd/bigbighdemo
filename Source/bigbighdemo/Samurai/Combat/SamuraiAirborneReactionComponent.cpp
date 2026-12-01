#include "SamuraiAirborneReactionComponent.h"

#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatTags.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/DamageType.h"
#include "GameFramework/WorldSettings.h"

namespace SamuraiAirborne
{
    constexpr float GroundNormalZ = .55f;
    constexpr float ContactSkin = 1.f;
}

USamuraiAirborneReactionComponent::USamuraiAirborneReactionComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void USamuraiAirborneReactionComponent::BeginPlay()
{
    Super::BeginPlay();
    ResolveCapsule();
    if (UCharacterMovementComponent* Movement = CharacterMovement.Get())
    {
        Movement->AddTickPrerequisiteComponent(this);
    }
}

bool USamuraiAirborneReactionComponent::ResolveCapsule()
{
    if (!GetOwner()) return false;
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        CollisionCapsule = Character->GetCapsuleComponent();
        CharacterMovement = Character->GetCharacterMovement();
    }
    else if (!IsValid(CollisionCapsule))
    {
        CollisionCapsule = GetOwner()->FindComponentByClass<UCapsuleComponent>();
    }
    return IsValid(CollisionCapsule) && !CollisionCapsule->IsSimulatingPhysics()
        && GetOwner()->GetRootComponent() && GetOwner()->GetRootComponent()->Mobility == EComponentMobility::Movable;
}

bool USamuraiAirborneReactionComponent::IsActorDead(const AActor* Actor) const
{
    if (!IsValid(Actor) || Actor->IsActorBeingDestroyed()) return true;
    const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(const_cast<AActor*>(Actor));
    if (!ASC) return false;
    if (ASC->HasMatchingGameplayTag(SamuraiTags::Dead)) return true;
    const FGameplayAttribute Health = USamuraiCombatAttributeSet::GetHealthAttribute();
    return ASC->HasAttributeSetForAttribute(Health) && ASC->GetNumericAttribute(Health) <= 0.f;
}

bool USamuraiAirborneReactionComponent::OwnsReaction(AActor* Attacker, int32 CounterSerial) const
{
    return IsAirborne() && IsValid(Attacker) && CounterSerial >= 0
        && CounterSource.Get() == Attacker && ActiveCounterSerial == CounterSerial;
}

bool USamuraiAirborneReactionComponent::LaunchFromCounter(AActor* Attacker, int32 CounterSerial,
    float Height, float RiseSeconds, float HoldSeconds, float ForwardDistance)
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || !IsValid(Attacker) || Attacker == GetOwner()
        || CounterSerial < 0 || IsActorDead(Attacker) || IsActorDead(GetOwner()) || !ResolveCapsule()
        || !FMath::IsFinite(Height) || !FMath::IsFinite(RiseSeconds) || !FMath::IsFinite(HoldSeconds) || !FMath::IsFinite(ForwardDistance)
        || Height <= 0.f || RiseSeconds <= 0.f || HoldSeconds < 0.f || ForwardDistance < 0.f) return false;
    // A live counter owns its target until landing/cancellation. Another source,
    // or an old delayed launch from the same source, cannot steal that lease.
    if (IsAirborne() && ActiveCounterSerial != INDEX_NONE) return false;
    const TWeakObjectPtr<AActor> SourceKey(Attacker);
    if (const int32* Previous = LatestLaunchSerialBySource.Find(SourceKey))
        if (CounterSerial <= *Previous) return false;
    for (auto It = LatestLaunchSerialBySource.CreateIterator(); It; ++It)
        if (!It.Key().IsValid()) It.RemoveCurrent();
    LatestLaunchSerialBySource.Add(SourceKey, CounterSerial);
    ClearMoveIgnore();
    CounterSource = Attacker;
    IgnoredSource = Attacker;
    ActiveCounterSerial = CounterSerial;
    LaunchOrigin = GetOwner()->GetActorLocation();
    LaunchHeight = FMath::Clamp(Height, 1.f, 2000.f);
    LaunchDirection = Attacker->GetActorForwardVector().GetSafeNormal2D();
    if (LaunchDirection.IsNearlyZero()) LaunchDirection = FVector::ForwardVector;
    LaunchTravel = LaunchDirection * FMath::Clamp(ForwardDistance,0.f,1000.f)
        + FVector(0.f,0.f,LaunchHeight);
    RiseDuration = FMath::Clamp(RiseSeconds, .03f, 5.f);
    HoldDuration = FMath::Clamp(HoldSeconds, 0.f, 5.f);
    PeakHeight = 0.f;
    ReboundPeakHeight = 0.f;
    bSlamGroundImpactArmed = bSlamGroundImpactConsumed = false;
    VerticalVelocity = 0.f;
    PhaseElapsed = 0.f;
    bOwnerDead = false;
    bNativeCharacterFall = false;
    TakeCharacterControl();
    State = ESamuraiAirborneReactionState::Rising;
    ++LaunchCount;
    SetComponentTickEnabled(true);
    return true;
}

bool USamuraiAirborneReactionComponent::SlamFromCounter(AActor* Attacker, int32 CounterSerial, float DownSeconds)
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || !OwnsReaction(Attacker, CounterSerial)
        || State == ESamuraiAirborneReactionState::Slamming || State == ESamuraiAirborneReactionState::Rebounding
        || IsActorDead(Attacker) || IsActorDead(GetOwner())
        || !FMath::IsFinite(DownSeconds) || DownSeconds <= 0.f || !ResolveCapsule()) return false;
    TakeCharacterControl();
    bNativeCharacterFall = false;
    SlamOrigin = GetOwner()->GetActorLocation();
    FHitResult Ground;
    bSlamHasGround = FindGround(SlamLanding, Ground);
    SlamDuration = FMath::Clamp(DownSeconds, .03f, 3.f);
    PhaseElapsed = 0.f;
    VerticalVelocity = 0.f;
    State = ESamuraiAirborneReactionState::Slamming;
    ++SlamCount;
    SetComponentTickEnabled(true);
    return true;
}

bool USamuraiAirborneReactionComponent::ArmSlamGroundImpact(AActor* Attacker, int32 CounterSerial)
{
    // Generic reaction commands and direct physical tests are deliberately not
    // enough: only Combat's already-accepted damage path can reach this method.
    if (!GetOwner() || !GetOwner()->HasAuthority() || !OwnsReaction(Attacker, CounterSerial)
        || State != ESamuraiAirborneReactionState::Slamming || bSlamGroundImpactConsumed
        || IsActorDead(Attacker) || IsActorDead(GetOwner())) return false;
    bSlamGroundImpactArmed = true;
    return true;
}

void USamuraiAirborneReactionComponent::HandleGroundContact(const FHitResult& Hit)
{
    AActor* Attacker = CounterSource.Get();
    const int32 ImpactSerial = ActiveCounterSerial;
    if (!Hit.IsValidBlockingHit() || Hit.ImpactNormal.Z < SamuraiAirborne::GroundNormalZ
        || !bSlamGroundImpactArmed || bSlamGroundImpactConsumed || bOwnerDead
        || !OwnsReaction(Attacker, ImpactSerial) || IsActorDead(Attacker) || IsActorDead(GetOwner()))
    {
        FinishLanding();
        return;
    }

    // Consume before the event: a reentrant cancel/death/new reaction must never
    // emit this lease's impact twice. LandingCount still counts final recovery,
    // not this intermediate contact and then the rebound's second landing.
    bSlamGroundImpactArmed = false;
    bSlamGroundImpactConsumed = true;
    if (!bControllingCharacter && CharacterMovement.IsValid()) TakeCharacterControl();
    if (!OwnsReaction(Attacker, ImpactSerial))
    {
        // Character movement-mode callbacks can synchronously cancel/reset the
        // lease. Do not overwrite a replacement reaction or restart its bounce.
        if (ActiveCounterSerial == INDEX_NONE && !bOwnerDead && bControllingCharacter)
            ReleaseCharacterControl(State == ESamuraiAirborneReactionState::Idle);
        return;
    }
    if (IsActorDead(GetOwner())) { HandleOwnerDeath(); return; }
    if (IsActorDead(Attacker)) { BeginFall(true); return; }
    bNativeCharacterFall = false;
    ReboundOrigin = GetOwner()->GetActorLocation();
    ReboundHeight = FMath::Clamp(FMath::IsFinite(GroundReboundHeight) ? GroundReboundHeight : 36.f, 1.f, 80.f);
    ReboundDuration = FMath::Clamp(FMath::IsFinite(GroundReboundSeconds) ? GroundReboundSeconds : .30f, .15f, .6f);
    ReboundTravel = LaunchDirection * FMath::Clamp(FMath::IsFinite(GroundReboundDistance) ? GroundReboundDistance : 55.f, 0.f, 120.f);
    ReboundPeakHeight = 0.f;
    VerticalVelocity = 4.f * ReboundHeight / ReboundDuration;
    PhaseElapsed = 0.f;
    State = ESamuraiAirborneReactionState::Rebounding;
    ++GroundImpactCount;
    ++GroundReboundCount;
    SetComponentTickEnabled(true);
    OnSlamGroundImpact.Broadcast(Attacker, GetOwner(), ImpactSerial, Hit.ImpactPoint, Hit.ImpactNormal);
    // No writes after broadcasting: listeners may cancel, kill or replace this
    // reaction synchronously. Every subsequent substep checks the current state.
}

bool USamuraiAirborneReactionComponent::CancelCounterReaction(AActor* Attacker, int32 CounterSerial)
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || !OwnsReaction(Attacker, CounterSerial)) return false;
    BeginFall(true);
    return true;
}

void USamuraiAirborneReactionComponent::InvalidateLease()
{
    bSlamGroundImpactArmed = false;
    CounterSource.Reset();
    ActiveCounterSerial = INDEX_NONE;
}

void USamuraiAirborneReactionComponent::TakeCharacterControl()
{
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    UCharacterMovementComponent* Movement = CharacterMovement.Get();
    if (!Character || !Movement) return;
    if (!bSavedCharacterState)
    {
        SavedMovementMode = static_cast<uint8>(Movement->MovementMode.GetValue());
        SavedCustomMovementMode = Movement->CustomMovementMode;
        bSavedCharacterState = true;
    }
    if (!bSavedAnimState && Character->GetMesh() && Character->GetMesh()->GetAnimInstance())
    {
        UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
        ControlledAnim = Anim;
        SavedRootMotionMode = static_cast<uint8>(Anim->RootMotionMode.GetValue());
        Anim->ConsumeExtractedRootMotion(1.f);
        Anim->SetRootMotionMode(ERootMotionMode::IgnoreRootMotion);
        bSavedAnimState = true;
    }
    if (IsValid(CollisionCapsule) && IgnoredSource.IsValid() && !bAddedMoveIgnore
        && !CollisionCapsule->GetMoveIgnoreActors().Contains(IgnoredSource.Get()))
    {
        CollisionCapsule->IgnoreActorWhenMoving(IgnoredSource.Get(), true);
        bAddedMoveIgnore = true;
    }
    Movement->StopMovementImmediately();
    Movement->ConsumeInputVector();
    Movement->DisableMovement();
    bControllingCharacter = true;
}

void USamuraiAirborneReactionComponent::ReleaseCharacterControl(bool bGrounded)
{
    if (bSavedAnimState)
    {
        if (UAnimInstance* Anim = ControlledAnim.Get())
        {
            // Do not overwrite an animation mode deliberately changed by a new owner.
            if (Anim->RootMotionMode == ERootMotionMode::IgnoreRootMotion)
            {
                Anim->ConsumeExtractedRootMotion(1.f);
                Anim->SetRootMotionMode(static_cast<ERootMotionMode::Type>(SavedRootMotionMode));
            }
        }
        ControlledAnim.Reset();
        bSavedAnimState = false;
    }
    if (UCharacterMovementComponent* Movement = CharacterMovement.Get())
    {
        if (bControllingCharacter || (bGrounded && bSavedCharacterState))
        {
            Movement->StopMovementImmediately();
            if (!bGrounded)
            {
                Movement->SetMovementMode(MOVE_Falling);
                Movement->Velocity.Z = FMath::Min(VerticalVelocity, 0.f);
            }
            else if (bOwnerDead)
            {
                Movement->SetMovementMode(MOVE_None);
            }
            else
            {
                const EMovementMode OldMode = static_cast<EMovementMode>(SavedMovementMode);
                Movement->SetMovementMode(OldMode == MOVE_Falling ? MOVE_Walking : OldMode, SavedCustomMovementMode);
            }
        }
    }
    bControllingCharacter = false;
    if (bGrounded) bSavedCharacterState = false;
}

void USamuraiAirborneReactionComponent::ClearMoveIgnore()
{
    if (bAddedMoveIgnore && IsValid(CollisionCapsule) && IgnoredSource.IsValid())
        CollisionCapsule->IgnoreActorWhenMoving(IgnoredSource.Get(), false);
    bAddedMoveIgnore = false;
    IgnoredSource.Reset();
}

void USamuraiAirborneReactionComponent::BeginFall(bool bClearLease)
{
    if (bClearLease) InvalidateLease();
    if (!IsAirborne() || State == ESamuraiAirborneReactionState::Falling) return;
    State = ESamuraiAirborneReactionState::Falling;
    PhaseElapsed = 0.f;
    VerticalVelocity = FMath::Min(VerticalVelocity, 0.f);
    if (CharacterMovement.IsValid() && !bOwnerDead)
    {
        ReleaseCharacterControl(false);
        bNativeCharacterFall = true;
    }
    SetComponentTickEnabled(true);
}

void USamuraiAirborneReactionComponent::HandleOwnerDeath()
{
    if (!GetOwner() || !GetOwner()->HasAuthority() || !IsAirborne()) return;
    bOwnerDead = true;
    InvalidateLease();
    if (bNativeCharacterFall)
    {
        if (UCharacterMovementComponent* Movement = CharacterMovement.Get()) VerticalVelocity = FMath::Min(0.f, Movement->Velocity.Z);
        TakeCharacterControl();
        bNativeCharacterFall = false;
    }
    State = ESamuraiAirborneReactionState::Falling;
    PhaseElapsed = 0.f;
    VerticalVelocity = FMath::Min(0.f, VerticalVelocity);
    SetComponentTickEnabled(true);
}

bool USamuraiAirborneReactionComponent::MoveSwept(const FVector& Delta, FHitResult& Hit)
{
    Hit = FHitResult();
    if (!GetWorld() || !GetOwner() || !IsValid(CollisionCapsule) || Delta.IsNearlyZero()) return false;
    if (bControllingCharacter)
    {
        if (UCharacterMovementComponent* Movement = CharacterMovement.Get())
        {
            return Movement->SafeMoveUpdatedComponent(Delta, CollisionCapsule->GetComponentQuat(), true, Hit);
        }
    }
    float Radius, HalfHeight;
    CollisionCapsule->GetScaledCapsuleSize(Radius, HalfHeight);
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiAirborneMove), false, GetOwner());
    if (IgnoredSource.IsValid()) Query.AddIgnoredActor(IgnoredSource.Get());
    FVector Start = CollisionCapsule->GetComponentLocation();
    const FQuat Rotation = CollisionCapsule->GetComponentQuat();
    bool bBlocked = GetWorld()->SweepSingleByChannel(Hit, Start, Start + Delta, Rotation, ECC_Pawn, Shape, Query);
    if (bBlocked && Hit.bStartPenetrating)
    {
        const FVector Correction = Hit.Normal * (FMath::Max(Hit.PenetrationDepth, 0.f) + SamuraiAirborne::ContactSkin);
        if (!GetWorld()->OverlapBlockingTestByChannel(Start + Correction, Rotation, ECC_Pawn, Shape, Query))
        {
            // This correction has an explicit non-overlap test, unlike blindly
            // relocating a SceneRoot while its collision capsule remains blocked.
            GetOwner()->AddActorWorldOffset(Correction, false, nullptr, ETeleportType::None);
            Start = CollisionCapsule->GetComponentLocation();
            bBlocked = GetWorld()->SweepSingleByChannel(Hit, Start, Start + Delta, Rotation, ECC_Pawn, Shape, Query);
        }
    }
    const float SafeTime = bBlocked ? FMath::Max(0.f, Hit.Time - SamuraiAirborne::ContactSkin / FMath::Max(1.f, static_cast<float>(Delta.Size()))) : 1.f;
    const FVector SafeDelta = Delta * SafeTime;
    // SceneRoot cannot sweep its child capsule. The world capsule sweep above is
    // authoritative; now apply only its collision-safe displacement to the actor.
    GetOwner()->AddActorWorldOffset(SafeDelta, false, nullptr, ETeleportType::None);
    return !SafeDelta.IsNearlyZero();
}

bool USamuraiAirborneReactionComponent::FindGround(FVector& ActorLandingLocation, FHitResult& Hit, float Distance) const
{
    if (!GetWorld() || !GetOwner() || !IsValid(CollisionCapsule)) return false;
    float Radius, HalfHeight;
    CollisionCapsule->GetScaledCapsuleSize(Radius, HalfHeight);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiAirborneGround), false, GetOwner());
    if (IgnoredSource.IsValid()) Query.AddIgnoredActor(IgnoredSource.Get());
    const FVector Start = CollisionCapsule->GetComponentLocation();
    if (!GetWorld()->SweepSingleByChannel(Hit, Start, Start - FVector(0.f,0.f,FMath::Max(1.f,Distance)),
        CollisionCapsule->GetComponentQuat(), ECC_Pawn, FCollisionShape::MakeCapsule(Radius,HalfHeight), Query)
        || Hit.bStartPenetrating || Hit.ImpactNormal.Z < SamuraiAirborne::GroundNormalZ) return false;
    ActorLandingLocation = GetOwner()->GetActorLocation() + (Hit.Location - Start) + FVector(0.f,0.f,SamuraiAirborne::ContactSkin);
    return true;
}

void USamuraiAirborneReactionComponent::FinishLanding()
{
    if (!IsAirborne()) return;
    ReleaseCharacterControl(true);
    ClearMoveIgnore();
    InvalidateLease();
    State = ESamuraiAirborneReactionState::Idle;
    VerticalVelocity = PhaseElapsed = 0.f;
    bNativeCharacterFall = false;
    ++LandingCount;
    SetComponentTickEnabled(false);
}

bool USamuraiAirborneReactionComponent::ResetToGround()
{
    if (!IsAirborne()) return true;
    if (!GetOwner() || !GetOwner()->HasAuthority() || !ResolveCapsule()) return false;
    bOwnerDead = false;
    InvalidateLease();
    TakeCharacterControl();
    bNativeCharacterFall = false;
    FVector Landing;
    FHitResult Ground;
    if (FindGround(Landing, Ground))
    {
        FHitResult MoveHit;
        MoveSwept(Landing - GetOwner()->GetActorLocation(), MoveHit);
        if (FindGround(Landing, Ground, 4.f))
        {
            FinishLanding();
            return true;
        }
    }
    // Removed ground or a blocked path must produce a real fall, never an
    // untested teleport through the environment to an old saved height.
    State = ESamuraiAirborneReactionState::Holding;
    BeginFall(true);
    return false;
}

void USamuraiAirborneReactionComponent::Step(float DeltaTime)
{
    if (!GetOwner()) return;
    if (bNativeCharacterFall)
    {
        if (UCharacterMovementComponent* Movement = CharacterMovement.Get())
        {
            if (Movement->IsMovingOnGround()) HandleGroundContact(Movement->CurrentFloor.HitResult);
        }
        return;
    }
    const ESamuraiAirborneReactionState StepState = State;
    const int32 StepSerial = ActiveCounterSerial;
    const TWeakObjectPtr<AActor> StepSource = CounterSource;
    const auto IsSameReaction = [&]()
    {
        return State == StepState && ActiveCounterSerial == StepSerial && CounterSource == StepSource;
    };
    PhaseElapsed += DeltaTime;
    const FVector Before = GetOwner()->GetActorLocation();
    FVector Delta = FVector::ZeroVector;
    if (State == ESamuraiAirborneReactionState::Rising)
    {
        const float Alpha = FMath::Clamp(PhaseElapsed / RiseDuration, 0.f, 1.f);
        const float TravelAlpha = 1.f - FMath::Square(1.f - Alpha);
        Delta = LaunchOrigin + LaunchTravel * TravelAlpha - Before;
    }
    else if (State == ESamuraiAirborneReactionState::Holding)
    {
        if (PhaseElapsed >= HoldDuration) BeginFall(false);
        return;
    }
    else if (State == ESamuraiAirborneReactionState::Slamming)
    {
        if (bSlamHasGround)
        {
            const float Alpha = FMath::Clamp(PhaseElapsed / SlamDuration, 0.f, 1.f);
            Delta.Z = FMath::Lerp(SlamOrigin.Z, SlamLanding.Z, FMath::Square(Alpha)) - Before.Z;
        }
        else
        {
            VerticalVelocity = -FMath::Max(900.f, LaunchHeight / SlamDuration);
            Delta.Z = VerticalVelocity * DeltaTime;
        }
    }
    else if (State == ESamuraiAirborneReactionState::Falling)
    {
        const float OldVelocity = VerticalVelocity;
        VerticalVelocity = FMath::Max(VerticalVelocity - FMath::Max(100.f,FallGravity) * DeltaTime, -FMath::Max(500.f,MaximumFallSpeed));
        Delta.Z = (OldVelocity + VerticalVelocity) * .5f * DeltaTime;
    }
    else if (State == ESamuraiAirborneReactionState::Rebounding)
    {
        const float Alpha = FMath::Clamp(PhaseElapsed / ReboundDuration, 0.f, 1.f);
        const float PlanarAlpha = 1.f - FMath::Square(1.f - Alpha);
        const FVector Desired = ReboundOrigin + ReboundTravel * PlanarAlpha
            + FVector(0.f, 0.f, 4.f * ReboundHeight * Alpha * (1.f - Alpha));
        Delta = Desired - Before;
    }
    FHitResult Hit;
    MoveSwept(Delta, Hit);
    if (!IsSameReaction()) return;
    const FVector ActualDelta = GetOwner()->GetActorLocation() - Before;
    if (State != ESamuraiAirborneReactionState::Falling && DeltaTime > SMALL_NUMBER)
        VerticalVelocity = ActualDelta.Z / DeltaTime;
    PeakHeight = FMath::Max(PeakHeight, static_cast<float>(GetOwner()->GetActorLocation().Z - LaunchOrigin.Z));
    if (State == ESamuraiAirborneReactionState::Rebounding)
        ReboundPeakHeight = FMath::Max(ReboundPeakHeight, static_cast<float>(GetOwner()->GetActorLocation().Z - ReboundOrigin.Z));
    if (Hit.IsValidBlockingHit())
    {
        if (Delta.Z < 0.f && Hit.ImpactNormal.Z >= SamuraiAirborne::GroundNormalZ)
        {
            HandleGroundContact(Hit);
            return;
        }
        if (State == ESamuraiAirborneReactionState::Rising && Hit.ImpactNormal.Z < -.1f)
        {
            State = ESamuraiAirborneReactionState::Holding;
            PhaseElapsed = 0.f;
            VerticalVelocity = 0.f;
            return;
        }
        if (State == ESamuraiAirborneReactionState::Rebounding && Delta.Z > 0.f && Hit.ImpactNormal.Z < -.1f)
        {
            // The short arc cannot push through a low ceiling. Its downward
            // recovery remains a normal physical fall with no second impact.
            BeginFall(false);
            return;
        }
        // Slide only the unconsumed, non-floor displacement; each slide is swept.
        const FVector Slide = FVector::VectorPlaneProject(Delta - ActualDelta, Hit.ImpactNormal);
        if (!Slide.IsNearlyZero())
        {
            FHitResult SlideHit;
            MoveSwept(Slide, SlideHit);
            if (!IsSameReaction()) return;
            if (State == ESamuraiAirborneReactionState::Rebounding)
                ReboundPeakHeight = FMath::Max(ReboundPeakHeight, static_cast<float>(GetOwner()->GetActorLocation().Z - ReboundOrigin.Z));
            if (Slide.Z < 0.f && SlideHit.IsValidBlockingHit() && SlideHit.ImpactNormal.Z >= SamuraiAirborne::GroundNormalZ)
            {
                HandleGroundContact(SlideHit);
                return;
            }
            if (State == ESamuraiAirborneReactionState::Rebounding && Slide.Z > 0.f
                && SlideHit.IsValidBlockingHit() && SlideHit.ImpactNormal.Z < -.1f)
            {
                BeginFall(false);
                return;
            }
        }
    }
    if (State == ESamuraiAirborneReactionState::Rising && PhaseElapsed >= RiseDuration)
    {
        State = ESamuraiAirborneReactionState::Holding;
        PhaseElapsed = 0.f;
        VerticalVelocity = 0.f;
    }
    else if ((State == ESamuraiAirborneReactionState::Slamming && PhaseElapsed >= SlamDuration)
        || (State == ESamuraiAirborneReactionState::Rebounding && PhaseElapsed >= ReboundDuration))
    {
        FVector Landing;
        FHitResult Ground;
        if (FindGround(Landing, Ground, 4.f))
        {
            if (bSlamGroundImpactArmed)
            {
                // FindGround is only a prediction. Advance a collision-swept
                // capsule into the contact skin before confirming the impact.
                FHitResult Contact;
                MoveSwept(Landing - GetOwner()->GetActorLocation() - FVector(0.f, 0.f, 2.f * SamuraiAirborne::ContactSkin), Contact);
                if (!IsSameReaction()) return;
                if (Contact.IsValidBlockingHit() && Contact.ImpactNormal.Z >= SamuraiAirborne::GroundNormalZ)
                    HandleGroundContact(Contact);
                else BeginFall(false);
            }
            else FinishLanding();
        }
        else BeginFall(false);
    }
}

void USamuraiAirborneReactionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    if (!IsAirborne() || !GetOwner() || !GetOwner()->HasAuthority()) return;
    if (!ResolveCapsule())
    {
        ReleaseCharacterControl(false);
        ClearMoveIgnore();
        InvalidateLease();
        State = ESamuraiAirborneReactionState::Idle;
        SetComponentTickEnabled(false);
        return;
    }
    if (!bOwnerDead && IsActorDead(GetOwner())) HandleOwnerDeath();
    if (ActiveCounterSerial != INDEX_NONE && IsActorDead(CounterSource.Get())) BeginFall(true);
    // Bounded physics steps preserve the upward ease and gravity at normal frame
    // rates. Each step sweeps the complete capsule displacement through geometry.
    float Remaining = FMath::Max(0.f, DeltaTime);
    for (int32 Index = 0; Remaining > SMALL_NUMBER && IsAirborne() && Index < 32; ++Index)
    {
        const float StepTime = Index == 31 ? Remaining : FMath::Min(Remaining, 1.f/120.f);
        Step(StepTime);
        Remaining -= StepTime;
    }
    if (IsAirborne() && GetWorld() && GetWorld()->GetWorldSettings()
        && GetOwner()->GetActorLocation().Z < GetWorld()->GetWorldSettings()->KillZ)
    {
        GetOwner()->FellOutOfWorld(*GetDefault<UDamageType>());
    }
}

void USamuraiAirborneReactionComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (UCharacterMovementComponent* Movement = CharacterMovement.Get()) Movement->RemoveTickPrerequisiteComponent(this);
    ReleaseCharacterControl(false);
    ClearMoveIgnore();
    InvalidateLease();
    State = ESamuraiAirborneReactionState::Idle;
    SetComponentTickEnabled(false);
    Super::EndPlay(EndPlayReason);
}
