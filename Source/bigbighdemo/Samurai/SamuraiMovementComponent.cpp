#include "SamuraiMovementComponent.h"
#include "SamuraiCharacter.h"
#include "SamuraiCameraComponent.h"
#include "Combat/SamuraiCombatComponent.h"
#include "Combat/SamuraiCombatConfig.h"
#include "Combat/SamuraiIncomingHitFeedbackComponent.h"
#include "Combat/SamuraiAttackFacingComponent.h"
#include "Components/CapsuleComponent.h"

USamuraiMovementComponent::USamuraiMovementComponent()
{
    bTickBeforeOwner = false;
    bOrientRotationToMovement = true;
    bUseControllerDesiredRotation = false;
    // Keep bounded windup steering during authored root motion; PhysicsRotation
    // still rejects input-driven turns outside the action's preparation window.
    bAllowPhysicsRotationDuringAnimRootMotion = true;
    RotationRate = FRotator(0.f, 900.f, 0.f);
    MaxAcceleration = 4200.f;
    GroundFriction = 6.f;
    bUseSeparateBrakingFriction = true;
    BrakingFriction = 5.f;
    BrakingFrictionFactor = 1.f;
    BrakingDecelerationWalking = 2500.f;
    BrakingDecelerationFalling = 120.f;
    MinAnalogWalkSpeed = 0.f;
    MaxWalkSpeed = 420.f;
    AirControl = 0.42f;
    AirControlBoostMultiplier = 1.4f;
    GravityScale = 1.65f;
    JumpZVelocity = 570.f;
    MaxStepHeight = 42.f;
    SetWalkableFloorAngle(46.f);
    PerchRadiusThreshold = 12.f;
    bCanWalkOffLedges = true;
}

float USamuraiMovementComponent::GetMaxSpeed() const
{
    if ((IsMovingOnGround() || IsFalling()) && CharacterOwner)
    {
        if (const ASamuraiCharacter* Samurai = Cast<ASamuraiCharacter>(CharacterOwner))
            return Samurai->GetDesiredMaxSpeed();
    }
    return Super::GetMaxSpeed();
}

void USamuraiMovementComponent::BeginAerialRootMotion(int32 ActionSerial)
{
    if (!HasValidData() || AerialRootSerial != INDEX_NONE) return;
    AerialRootSerial = ActionSerial;
    // Walking flattens root Z; Falling replaces it with gravity. Flying consumes
    // the montage's complete XYZ through CMC's normal swept collision solver.
    StopMovementImmediately();
    SetMovementMode(MOVE_Flying);
}

void USamuraiMovementComponent::EndAerialRootMotion(int32 ActionSerial)
{
    if (AerialRootSerial != ActionSerial) return;
    AerialRootSerial = INDEX_NONE;
    if (!HasValidData() || MovementMode != MOVE_Flying) return;
    StopMovementImmediately();
    FFindFloorResult Floor;
    FindFloor(UpdatedComponent->GetComponentLocation(), Floor, false);
    SetMovementMode(Floor.IsWalkableFloor() && Floor.FloorDist <= MAX_FLOOR_DIST + 1.f ? MOVE_Walking : MOVE_Falling);
}

float USamuraiMovementComponent::GetMaxAcceleration() const
{
    // More decisive reversal, without teleporting or bypassing CharacterMovement collision.
    const bool bReversing = IsMovingOnGround() && Velocity.SizeSquared2D() > FMath::Square(100.f)
        && FVector::DotProduct(Velocity.GetSafeNormal2D(), Acceleration.GetSafeNormal2D()) < -0.35f;
    return Super::GetMaxAcceleration() * (bReversing ? 1.35f : 1.f);
}

void USamuraiMovementComponent::UpdateVelocityBeforeMovement(float DeltaSeconds)
{
    Super::UpdateVelocityBeforeMovement(DeltaSeconds);
    const ASamuraiCharacter* Samurai = Cast<ASamuraiCharacter>(CharacterOwner);
    const bool bAnimationRootMotion = HasAnimRootMotion();
    const bool bGuardTookOverRootMotion = bPreviousMoveHadAnimationRootMotion && !bAnimationRootMotion
        && Samurai && Samurai->Combat && Samurai->Combat->GetCurrentAction() == ESamuraiActionId::Block;
    bPreviousMoveHadAnimationRootMotion = bAnimationRootMotion;
    // A guard interrupt must not inherit the final dash velocity as ordinary
    // inertia. Consume that velocity once when the montage stops contributing;
    // PhysWalking then accelerates from this frame's guard input normally.
    if (bGuardTookOverRootMotion && !CurrentRootMotion.HasOverrideVelocity() && !CurrentRootMotion.HasAdditiveVelocity())
        Velocity.X = Velocity.Y = 0.f;
    // Animation and root motion sources are already prepared here. A paused
    // montage supplies no root delta, so discard ordinary horizontal inertia
    // while the action locks movement, preserving gravity and authored motion.
    const bool bPhysicalKnockdown = Samurai && Samurai->IncomingHitFeedback
        && Samurai->IncomingHitFeedback->IsIncomingKnockdownActive();
    if (Samurai && Samurai->Combat && !Samurai->Combat->CanMove() && !bPhysicalKnockdown
        && !bAnimationRootMotion && !CurrentRootMotion.HasOverrideVelocity() && !CurrentRootMotion.HasAdditiveVelocity())
    {
        Velocity.X = Velocity.Y = 0.f;
        if (AerialRootSerial != INDEX_NONE) Velocity.Z = 0.f;
    }
}

void USamuraiMovementComponent::ApplyVelocityBraking(float DeltaTime, float Friction, float BrakingDeceleration)
{
    const ASamuraiCharacter* Samurai = Cast<ASamuraiCharacter>(CharacterOwner);
    const float Scale = IsFalling() && Samurai && Samurai->IncomingHitFeedback
        ? Samurai->IncomingHitFeedback->GetKnockdownAirBrakingScale() : 1.f;
    // Scope the calculation instead of overwriting movement settings: landing,
    // cancellation, death and another action automatically use ordinary braking.
    Super::ApplyVelocityBraking(DeltaTime, Friction * Scale, BrakingDeceleration * Scale);
}

void USamuraiMovementComponent::PhysicsRotation(float DeltaTime)
{
    const ASamuraiCharacter* Samurai = Cast<ASamuraiCharacter>(CharacterOwner);
    if (!Samurai || !UpdatedComponent || !HasValidData())
    {
        Super::PhysicsRotation(DeltaTime);
        return;
    }
    if (Samurai->IncomingHitFeedback && Samurai->IncomingHitFeedback->IsIncomingKnockdownActive()) return;
    if (const USamuraiCombatComponent* Combat = Samurai->Combat)
    {
        if (Combat->GetCurrentAction() == ESamuraiActionId::Dodge || Combat->GetCurrentAction() == ESamuraiActionId::Parry) return;
        if (Combat->IsGuarding())
        {
            const AActor* Target = Samurai->SamuraiCamera->GetFocusTarget();
            const FVector ToTarget = IsValid(Target) ? Target->GetActorLocation() - Samurai->GetActorLocation() : FVector::ZeroVector;
            const float DesiredYaw = !ToTarget.IsNearlyZero() ? ToTarget.Rotation().Yaw : Samurai->SamuraiCamera->GetViewYaw();
            FRotator Rotation = UpdatedComponent->GetComponentRotation();
            Rotation.Yaw = FMath::FixedTurn(Rotation.Yaw, DesiredYaw, Samurai->FocusTurnRate * DeltaTime);
            Rotation.Pitch = Rotation.Roll = 0.f;
            MoveUpdatedComponent(FVector::ZeroVector, Rotation.Quaternion(), true);
            return;
        }
        const USamuraiActionConfig* Action = Combat->GetActionConfig(Combat->GetCurrentAction());
        if (Action && (Action->Layer == ESamuraiActionLayer::Basic || Action->Layer == ESamuraiActionLayer::Skill))
        {
            if (Samurai->AttackFacing && Samurai->AttackFacing->HasAttackTarget())
            {
                float DesiredYaw = 0.f, TurnRate = 0.f;
                if (Samurai->AttackFacing->GetDesiredYaw(DesiredYaw, TurnRate))
                {
                    FRotator Rotation = UpdatedComponent->GetComponentRotation();
                    Rotation.Yaw = FMath::FixedTurn(Rotation.Yaw, DesiredYaw, TurnRate * DeltaTime);
                    Rotation.Pitch = Rotation.Roll = 0.f;
                    MoveUpdatedComponent(FVector::ZeroVector, Rotation.Quaternion(), true);
                }
                return;
            }
            // Steering has a bounded preparation window. Once the strike starts,
            // lock its facing so target movement cannot bend the blade's arc.
            if (Combat->GetCurrentPhase() == ESamuraiActionPhase::Windup
                && Combat->GetPhaseProgress() < FMath::Clamp(Action->WindupSteerFraction, 0.f, 1.f))
            {
                FVector Desired = Combat->GetMovementIntentDirection();
                if (Combat->IsCounterSkill() && IsValid(Combat->GetCounterTarget()))
                    Desired = Combat->GetCounterTarget()->GetActorLocation() - Samurai->GetActorLocation();
                if (!Desired.IsNearlyZero())
                {
                    const float Limit = Combat->IsCounterSkill() ? 180.f : FMath::Clamp(Action->MaxWindupTurnDegrees, 0.f, 180.f);
                    const float TargetYaw = Combat->GetActionStartYaw() + FMath::Clamp(
                        FMath::FindDeltaAngleDegrees(Combat->GetActionStartYaw(), Desired.Rotation().Yaw), -Limit, Limit);
                    FRotator NewRotation = UpdatedComponent->GetComponentRotation();
                    NewRotation.Yaw = FMath::FixedTurn(NewRotation.Yaw, TargetYaw, (Combat->IsCounterSkill() ? 720.f : FMath::Max(0.f, Action->WindupTurnRate)) * DeltaTime);
                    NewRotation.Pitch = NewRotation.Roll = 0.f;
                    MoveUpdatedComponent(FVector::ZeroVector, NewRotation.Quaternion(), true);
                }
            }
            return;
        }
    }
    RotationRate.Yaw = Samurai->FreeTurnRate;
    if (Samurai->IsFocusMoving())
    {
        const AActor* Target = Samurai->SamuraiCamera->GetFocusTarget();
        const FVector ToTarget = Target->GetActorLocation() - Samurai->GetActorLocation();
        if (ToTarget.SizeSquared2D() > FMath::Square(70.f))
        {
            FRotator NewRotation = UpdatedComponent->GetComponentRotation();
            NewRotation.Yaw = FMath::FixedTurn(NewRotation.Yaw, ToTarget.Rotation().Yaw, Samurai->FocusTurnRate * DeltaTime);
            NewRotation.Pitch = NewRotation.Roll = 0.f;
            MoveUpdatedComponent(FVector::ZeroVector, NewRotation.Quaternion(), true);
        }
        return;
    }
    Super::PhysicsRotation(DeltaTime);
}
