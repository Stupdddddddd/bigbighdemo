#include "SamuraiEnemyAttackComponent.h"
#include "SamuraiEnemyMove.h"
#include "SamuraiEnemyCharacter.h"
#include "SamuraiEnemyAttackNotifyState.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/SamuraiCameraComponent.h"
#include "Components/AudioComponent.h"
#include "AudioDevice.h"
#include "Components/CapsuleComponent.h"
#include "Particles/ParticleSystemComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "GameFramework/PlayerController.h"
#include "Samurai/Combat/SamuraiAirborneReactionComponent.h"
#include "Samurai/Combat/SamuraiCombatAttributeSet.h"
#include "Samurai/Combat/SamuraiCombatComponent.h"
#include "Samurai/Combat/SamuraiIncomingHitFeedbackComponent.h"
#include "Samurai/Combat/SamuraiCombatTags.h"
#include "Samurai/Combat/SamuraiDamageEffect.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/Pawn.h"
#include "AIController.h"

USamuraiEnemyAttackComponent::USamuraiEnemyAttackComponent()
{
    // Keep this tick registered: opening a notify must not introduce a disabled
    // tick prerequisite after the engine has already traversed that prerequisite.
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = true;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
    bAutoActivate = true;
}

void USamuraiEnemyAttackComponent::BeginPlay()
{
    Super::BeginPlay();
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        Mesh = Character->GetMesh();
        if (Mesh.IsValid()) AddTickPrerequisiteComponent(Mesh.Get());
    }
}

bool USamuraiEnemyAttackComponent::CanOwnerAttack() const
{
    if (!IsValid(GetOwner()) || !GetOwner()->HasAuthority() || GetOwner()->IsActorBeingDestroyed()) return false;
    const UAbilitySystemComponent* ASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
    if (!ASC || ASC->HasMatchingGameplayTag(SamuraiTags::Dead)
        || ASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f) return false;
    const USamuraiAirborneReactionComponent* Reaction = GetOwner()->FindComponentByClass<USamuraiAirborneReactionComponent>();
    return !Reaction || !Reaction->IsAirborne();
}

FAnimMontageInstance* USamuraiEnemyAttackComponent::ResolveInstance() const
{
    if (!bAttackActive || !CurrentMove || !CurrentMove->Montage || !Anim.IsValid()) return nullptr;
    FAnimMontageInstance* Instance = Anim->GetMontageInstanceForID(MontageInstanceId);
    // A paused montage remains a live instance; precision-defense pauses must
    // never accidentally be interpreted as natural completion.
    // A naturally blending-out instance has left ActiveMontagesMap, but still
    // owns its pose/root motion until OnMontageEnded. Keep that execution lease.
    return Instance && Instance->Montage == CurrentMove->Montage ? Instance : nullptr;
}

float USamuraiEnemyAttackComponent::GetComboDeflectionLeanDegrees() const
{
    if (const ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(GetOwner()))
        if (Enemy->bTapParryParalyzed || Enemy->bTapParryStandingUp) return 0.f;
    if (!IsComboDeflecting() || !CurrentMove || !GetWorld()) return 0.f;
    const float Duration = FMath::Clamp(CurrentMove->ComboDeflectionSeconds, .12f, .5f);
    const float T = FMath::Clamp(1.f - static_cast<float>(ComboResumeAt - GetWorld()->GetTimeSeconds()) / Duration, 0.f, 1.f);
    const float Envelope = T < .3f ? T / .3f : (1.f - T) / .7f;
    return FMath::Clamp(CurrentMove->ComboDeflectionLeanDegrees, 0.f, 25.f)
        * Envelope * Envelope * (3.f - 2.f * Envelope);
}

bool USamuraiEnemyAttackComponent::IsAttacking() const
{
    return ResolveInstance() != nullptr && CanOwnerAttack();
}

ESamuraiEnemyAttackPhase USamuraiEnemyAttackComponent::GetAttackPhase() const
{
    if (!IsAttacking()) return ESamuraiEnemyAttackPhase::None;
    if (IsComboDeflecting()) return ESamuraiEnemyAttackPhase::Link;
    if (bBlendingOut) return ESamuraiEnemyAttackPhase::Recovery;
    const float Position = GetSourceTime();
    float FirstHit = TNumericLimits<float>::Max();
    float LastHit = 0.f;
    for (const FHitWindow& Window : HitWindows)
    {
        if (Position >= Window.Start && Position < Window.End) return ESamuraiEnemyAttackPhase::Active;
        FirstHit = FMath::Min(FirstHit, Window.Start);
        LastHit = FMath::Max(LastHit, Window.End);
    }
    if (Position < FirstHit) return ESamuraiEnemyAttackPhase::Windup;
    return Position < LastHit ? ESamuraiEnemyAttackPhase::Link : ESamuraiEnemyAttackPhase::Recovery;
}

float USamuraiEnemyAttackComponent::GetSourceTime() const
{
    const FAnimMontageInstance* Instance = ResolveInstance();
    return Instance ? Instance->GetPosition() : -1.f;
}

bool USamuraiEnemyAttackComponent::IsTimeParryable(float Position, bool bTap) const
{
    for (const FVector2D& Window : (bTap ? TapParryWindows : PrecisionParryWindows))
        if (Position >= Window.X && Position < Window.Y) return true;
    return false;
}

bool USamuraiEnemyAttackComponent::GetParryWindowBounds(bool bTap, int32 WindowIndex, float& OutStart, float& OutEnd) const
{
    OutStart = OutEnd = 0.f;
    const TArray<FVector2D>& Windows = bTap ? TapParryWindows : PrecisionParryWindows;
    if (!IsAttacking() || !Windows.IsValidIndex(WindowIndex)) return false;
    OutStart = static_cast<float>(Windows[WindowIndex].X);
    OutEnd = static_cast<float>(Windows[WindowIndex].Y);
    return true;
}

bool USamuraiEnemyAttackComponent::IsPrecisionParryWindowOpen() const
{
    return IsAttacking() && !IsComboDeflecting() && !bBlendingOut && !bWasPrecisionParried && IsTimeParryable(GetSourceTime(), false);
}

bool USamuraiEnemyAttackComponent::IsTapParryWindowOpen() const
{
    return IsAttacking() && !IsComboDeflecting() && !bBlendingOut && !bWasPrecisionParried && IsTimeParryable(GetSourceTime(), true);
}

bool USamuraiEnemyAttackComponent::HasCurrentContact(const AActor* Defender) const
{
    return IsAttacking() && !IsComboDeflecting() && !bBlendingOut && !bWasPrecisionParried && ContactSerial == AttackSerial
        && IsValid(Defender) && ContactTarget.Get() == Defender;
}

bool USamuraiEnemyAttackComponent::CanPrecisionParryContact(const AActor* Defender) const
{
    return HasCurrentContact(Defender) && IsTimeParryable(ContactSourceTime, false);
}

bool USamuraiEnemyAttackComponent::CanTapParryContact(const AActor* Defender) const
{
    return Cast<ASamuraiEnemyCharacter>(GetOwner()) != nullptr && HasCurrentContact(Defender)
        && IsTimeParryable(ContactSourceTime, true);
}

bool USamuraiEnemyAttackComponent::IsHitWindowOpen() const
{
    if (!IsAttacking() || bBlendingOut || IsComboDeflecting()) return false;
    const float Position = GetSourceTime();
    for (const FHitWindow& Window : HitWindows)
        if (Position >= Window.Start && Position < Window.End) return true;
    return false;
}

bool USamuraiEnemyAttackComponent::HasPassedLastHitWindow() const
{
    if (!IsAttacking() || HitWindows.IsEmpty()) return false;
    const float Position = GetSourceTime();
    for (const FHitWindow& Window : HitWindows)
        if (Position < Window.End) return false;
    return true;
}

bool USamuraiEnemyAttackComponent::ReadFistPose(const FHitWindow& Window, FVector& Position) const
{
    if (!Mesh.IsValid() || !Mesh->IsRegistered() || Window.Socket.IsNone() || !Mesh->DoesSocketExist(Window.Socket)) return false;
    Position = Mesh->GetSocketTransform(Window.Socket, RTS_World).TransformPosition(Window.Offset);
    return !Position.ContainsNaN();
}

bool USamuraiEnemyAttackComponent::StartAttack(USamuraiEnemyMove* Move, AActor* Target)
{
    if (IsAttacking()) return false;
    const auto Reject = [this, Move](const TCHAR* Reason)
    {
        UE_LOG(LogTemp, Warning, TEXT("Enemy attack rejected: owner=%s move=%s reason=%s component_active=%d owner_ready=%d"),
            *GetNameSafe(GetOwner()), *GetNameSafe(Move), Reason, IsActive(), CanOwnerAttack());
        return false;
    };
    if (!IsActive() || !CanOwnerAttack() || !Move || !Move->Montage || !IsValid(Target)
        || Target == GetOwner() || !FMath::IsFinite(Move->Damage) || Move->Damage <= 0.f
        || !FMath::IsFinite(Move->PlayRate) || Move->PlayRate <= 0.f) return Reject(TEXT("owner, move or target preflight"));
    const APawn* TargetPawn = Cast<APawn>(Target);
    const UAbilitySystemComponent* VictimASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Target);
    if (!TargetPawn || !TargetPawn->IsPlayerControlled() || !VictimASC
        || VictimASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f) return Reject(TEXT("target is not a living player"));
    if (!Mesh.IsValid())
    {
        if (ACharacter* Character = Cast<ACharacter>(GetOwner())) Mesh = Character->GetMesh();
    }
    UAnimInstance* NextAnim = Mesh.IsValid() ? Mesh->GetAnimInstance() : nullptr;
    if (!NextAnim) return Reject(TEXT("missing animation instance"));
    if (Move->bMovingUpperBodyAttack && (Move->Montage->HasRootMotion()
        || Move->Montage->SlotAnimTracks.Num() != 1 || Move->Montage->SlotAnimTracks[0].SlotName != TEXT("UpperBody")))
        return Reject(TEXT("moving attacks require a rootless UpperBody montage"));

    TArray<FHitWindow> AuthoredHits;
    if (Move->bContinueAfterTapParry)
    {
        const UAnimMontage* Reaction = Move->ComboDeflectionMontage;
        if (!Move->bMovingUpperBodyAttack || Move->TapContinuationTimes.IsEmpty() || !Reaction
            || Reaction->HasRootMotion() || Reaction->GetSkeleton() != Move->Montage->GetSkeleton()
            || Reaction->SlotAnimTracks.Num() != 1 || Reaction->SlotAnimTracks[0].SlotName != TEXT("ComboDeflection")
            || !FMath::IsFinite(Move->ComboDeflectionSeconds) || !FMath::IsFinite(Move->ComboDeflectionDistance)
            || !FMath::IsFinite(Move->ComboDeflectionLeanDegrees))
            return Reject(TEXT("invalid combo deflection configuration"));
        float Previous = 0.f;
        for (float Time : Move->TapContinuationTimes)
        {
            if (!FMath::IsFinite(Time) || Time <= Previous || Time >= Move->Montage->GetPlayLength())
                return Reject(TEXT("combo continuation positions must increase inside the montage"));
            Previous = Time;
        }
    }
    TArray<FVector2D> AuthoredParry;
    TArray<FVector2D> AuthoredTapParry;
    float AuthoredGroundTime = -1.f;
    for (const FAnimNotifyEvent& Event : Move->Montage->Notifies)
    {
        const float Start = Event.GetTriggerTime();
        const float End = Event.GetEndTriggerTime();
        if (Cast<USamuraiEnemyGroundImpact>(Event.Notify.Get()))
        {
            if (AuthoredGroundTime >= 0.f || !FMath::IsFinite(Start) || Start < 0.f || Start >= Move->Montage->GetPlayLength())
                return Reject(TEXT("invalid or duplicate ground impact marker"));
            AuthoredGroundTime = Start;
        }
        if (const USamuraiEnemyHitWindow* Notify = Cast<USamuraiEnemyHitWindow>(Event.NotifyStateClass.Get()))
        {
            if (!FMath::IsFinite(Start) || !FMath::IsFinite(End) || Start < 0.f || End <= Start
                || End > Move->Montage->GetPlayLength() + KINDA_SMALL_NUMBER
                || Notify->HitGroup.IsNone() || !FMath::IsFinite(Notify->Radius) || Notify->Radius < 1.f || Notify->Radius > 50.f
                || !FMath::IsFinite(Notify->DamageMultiplier) || Notify->DamageMultiplier <= 0.f) return Reject(TEXT("invalid authored hit interval or geometry"));
            FHitWindow Window;
            Window.Start = Start;
            Window.End = End;
            Window.Radius = Notify->Radius + (FMath::IsFinite(Move->HitRadiusPadding)
                ? FMath::Clamp(Move->HitRadiusPadding, 0.f, 40.f) : 0.f);
            Window.DamageMultiplier = Notify->DamageMultiplier;
            Window.Group = Notify->HitGroup;
            Window.Socket = Notify->SocketName;
            Window.Offset = Notify->SocketOffset;
            if (!ReadFistPose(Window, Window.PreviousPosition)) return Reject(TEXT("missing/invalid authored fist socket"));
            Window.bHasPreviousPose = true;
            AuthoredHits.Add(Window);
        }
        else if (Cast<USamuraiEnemyPrecisionParryWindow>(Event.NotifyStateClass.Get()))
        {
            if (!FMath::IsFinite(Start) || !FMath::IsFinite(End) || Start < 0.f || End <= Start
                || End > Move->Montage->GetPlayLength() + KINDA_SMALL_NUMBER) return Reject(TEXT("invalid authored precision interval"));
            const double Centre = (static_cast<double>(Start) + End) * .5;
            const double TapHalfWidth = (static_cast<double>(End) - Start) * .5 * USamuraiCombatComponent::TapParryWindowScale;
            const double TapStart = Centre - TapHalfWidth;
            const double TapEnd = Centre + TapHalfWidth;
            // Clamping only the wider window would silently change the promised
            // 2:1 ratio. Require authors to move/shrink the base notify instead.
            if (TapStart < 0. || TapEnd > Move->Montage->GetPlayLength())
                return Reject(*FString::Printf(TEXT("precision window [%.4f, %.4f] expands to tap [%.4f, %.4f] outside montage [0, %.4f]; move or shrink the precision notify to retain the centred 2:1 ratio"),
                    Start, End, TapStart, TapEnd, Move->Montage->GetPlayLength()));
            AuthoredParry.Emplace(Start, End);
            AuthoredTapParry.Emplace(TapStart, TapEnd);
        }
    }
    if (AuthoredHits.IsEmpty())
    {
        UE_LOG(LogTemp, Warning, TEXT("Enemy move %s has no valid Enemy Hit Window; attack rejected."), *GetNameSafe(Move));
        return false;
    }
    if (Move->bContinueAfterTapParry)
        for (const FHitWindow& Hit : AuthoredHits)
        {
            // Every hit must have an exit, and a jump must land in a windup or
            // recovery gap, never partway through another damaging swing.
            if (!Move->TapContinuationTimes.ContainsByPredicate([&](float Time) { return Time >= Hit.End; })
                || Move->TapContinuationTimes.ContainsByPredicate([&](float Time) { return Time >= Hit.Start && Time < Hit.End; }))
                return Reject(TEXT("combo continuation must exit each hit into a non-damaging pose"));
        }
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (Move->bTrackAerialTarget && (!Character || !Move->bUsesVerticalRootMotion
        || !FMath::IsFinite(Move->AerialTrackingStart) || !FMath::IsFinite(Move->AerialTargetLockTime)
        || !FMath::IsFinite(Move->AerialTrackingEnd) || !FMath::IsFinite(Move->AerialTrackingMaxSpeed)
        || !FMath::IsFinite(Move->AerialTrackingStandOff) || !FMath::IsFinite(Move->AerialTrackingMaxDistance)
        || Move->AerialTrackingStart < 0.f || Move->AerialTrackingStart >= Move->AerialTargetLockTime
        || Move->AerialTargetLockTime >= Move->AerialTrackingEnd || Move->AerialTrackingEnd >= Move->RootMotionLandTime
        || (Character->GetCharacterMovement()->ProcessRootMotionPostConvertToWorld.IsBound()
            && !Character->GetCharacterMovement()->ProcessRootMotionPostConvertToWorld.IsBoundToObject(this))))
        return Reject(TEXT("aerial tracking requires a bounded vertical root-motion window and an available movement hook"));
    if (Move->bUsesVerticalRootMotion && (!Character || !Character->GetCharacterMovement()->IsMovingOnGround()
        || !Move->Montage->HasRootMotion() || !FMath::IsFinite(Move->RootMotionLandTime)
        || Move->RootMotionLandTime <= 0.f || Move->RootMotionLandTime > Move->Montage->GetPlayLength()))
        return Reject(TEXT("vertical root motion requires a grounded start and a valid landing time"));
    float TravelScale = 1.f;
    if (Move->bScaleRootMotionToTarget)
    {
        if (!Character || !Move->Montage->HasRootMotion()
            || !FMath::IsFinite(Move->RootMotionTargetStandOff)
            || !FMath::IsFinite(Move->RootMotionScaleMin) || !FMath::IsFinite(Move->RootMotionScaleMax)
            || Move->RootMotionTargetStandOff < 80.f || Move->RootMotionTargetStandOff > 250.f
            || Move->RootMotionScaleMin < .5f || Move->RootMotionScaleMax > 1.5f
            || Move->RootMotionScaleMax < Move->RootMotionScaleMin)
            return Reject(TEXT("invalid bounded root-motion fit settings"));
        float FirstHit = Move->Montage->GetPlayLength();
        for (const FHitWindow& Window : AuthoredHits) FirstHit = FMath::Min(FirstHit, Window.Start);
        const FVector MeshTravel = Move->Montage->ExtractRootMotionFromTrackRange(0.f, FirstHit, FAnimExtractContext()).GetTranslation();
        const float ForwardTravel = Mesh->GetRelativeTransform().TransformVectorNoScale(MeshTravel).X;
        if (!FMath::IsFinite(ForwardTravel) || ForwardTravel < 50.f)
            return Reject(TEXT("gap closer requires measured forward root travel before first hit"));
        const float StartingDistance = FVector::Dist2D(Character->GetActorLocation(), Target->GetActorLocation());
        TravelScale = FMath::Clamp((StartingDistance - Move->RootMotionTargetStandOff) / ForwardTravel,
            Move->RootMotionScaleMin, Move->RootMotionScaleMax);
    }
    CancelAttack();
    Anim = NextAnim;
    if (NextAnim->Montage_Play(Move->Montage, Move->PlayRate, EMontagePlayReturnType::MontageLength, 0.f, true) <= 0.f) return Reject(TEXT("Montage_Play failed"));
    FAnimMontageInstance* Instance = NextAnim->GetActiveInstanceForMontage(Move->Montage);
    if (!Instance || Instance->IsStopped()) return Reject(TEXT("no live montage instance after play"));
    PreviousRootMotionScale = Character ? Character->GetAnimRootMotionTranslationScale() : 1.f;
    if (Character && Move->bUsesVerticalRootMotion)
    {
        Character->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
        bOwnsVerticalMovement = true;
    }
    CommittedRootMotionScale = PreviousRootMotionScale;
    if (Move->bScaleRootMotionToTarget)
    {
        // Set once before the first pose tick. CMC still sweeps the whole path;
        // dodging later can make the committed leap miss, and walls stop it.
        CommittedRootMotionScale = TravelScale;
        Character->SetAnimRootMotionTranslationScale(CommittedRootMotionScale);
        bOwnsRootMotionScale = true;
    }
    ++AttackSerial;
    bAttackActive = true;
    bBlendingOut = false;
    bWasPrecisionParried = false;
    CurrentMove = Move;
    GroundImpactTime = AuthoredGroundTime;
    bHasGroundFist = false;
    AttackTarget = Target;
    MontageInstanceId = Instance->GetInstanceID();
    PreviousSourceTime = Instance->GetPosition();
    HitWindows = MoveTemp(AuthoredHits);
    PrecisionParryWindows = MoveTemp(AuthoredParry);
    TapParryWindows = MoveTemp(AuthoredTapParry);
    AerialTrackingDistance = 0.f;
    AerialTrackingVelocity = FVector::ZeroVector;
    bAerialTargetCommitted = false;
    AerialTrackedTarget = Target->GetActorLocation() - (Target->GetActorLocation() - GetOwner()->GetActorLocation()).GetSafeNormal2D()
        * FMath::Clamp(Move->AerialTrackingStandOff, 0.f, 200.f);
    if (Move->bTrackAerialTarget)
    {
        Character->GetCharacterMovement()->ProcessRootMotionPostConvertToWorld.BindUObject(this, &USamuraiEnemyAttackComponent::ApplyAerialTracking);
        if (!Character->GetCapsuleComponent()->GetMoveIgnoreActors().Contains(Target))
        {
            // A pawn capsule is not a landing surface for the airborne boss.
            // World sweeps and independent fist/ground damage queries still run.
            Character->GetCapsuleComponent()->IgnoreActorWhenMoving(Target, true);
            IgnoredAerialTravelTarget = Target;
        }
    }

    // Captured serials reject a delayed callback from an earlier play of the
    // same montage asset. Invalidate before Stop to tolerate synchronous events.
    const int32 ThisAttack = AttackSerial;
    FOnMontageBlendingOutStarted BlendOut;
    BlendOut.BindWeakLambda(this, [this, ThisAttack](UAnimMontage*, bool bInterrupted)
    {
        if (bAttackActive && AttackSerial == ThisAttack)
        {
            if (bInterrupted) CancelAttack(ESamuraiEnemyAttackEndReason::Interrupted);
            else bBlendingOut = true;
        }
    });
    NextAnim->Montage_SetBlendingOutDelegate(BlendOut, Move->Montage);
    FOnMontageEnded Ended;
    Ended.BindWeakLambda(this, [this, ThisAttack](UAnimMontage*, bool bInterrupted)
    {
        if (bAttackActive && AttackSerial == ThisAttack)
        {
            FinishAttack(bInterrupted ? ESamuraiEnemyAttackEndReason::Interrupted : ESamuraiEnemyAttackEndReason::Completed);
        }
    });
    NextAnim->Montage_SetEndDelegate(Ended, Move->Montage);
    return true;
}

FTransform USamuraiEnemyAttackComponent::ApplyAerialTracking(const FTransform& RootMotion, UCharacterMovementComponent* Movement, float DeltaSeconds)
{
    FTransform Result = RootMotion;
    const float Position = GetSourceTime();
    if (!IsAttacking() || !CurrentMove || !CurrentMove->bTrackAerialTarget || DeltaSeconds <= 0.f
        || Position < CurrentMove->AerialTrackingStart) return Result;
    bAerialTargetCommitted |= Position >= CurrentMove->AerialTargetLockTime;
    if (Position >= CurrentMove->AerialTrackingEnd) { AerialTrackingVelocity = FVector::ZeroVector; return Result; }
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    const AAIController* AI = Character ? Cast<AAIController>(Character->GetController()) : nullptr;
    if (!bAerialTargetCommitted && AttackTarget.IsValid() && (!AI || AI->LineOfSightTo(AttackTarget.Get())))
    {
        const FVector Toward = (AttackTarget->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
        const FVector Desired = AttackTarget->GetActorLocation() - Toward * FMath::Clamp(CurrentMove->AerialTrackingStandOff, 0.f, 200.f);
        AerialTrackedTarget = FMath::VInterpTo(AerialTrackedTarget, Desired, DeltaSeconds, 7.f);
    }
    FVector Error = AerialTrackedTarget - GetOwner()->GetActorLocation();
    Error.Z = 0.f;
    const float Fade = 1.f - FMath::SmoothStep(CurrentMove->AerialTargetLockTime, CurrentMove->AerialTrackingEnd, Position);
    const FVector DesiredVelocity = (Error * 7.f).GetClampedToMaxSize(FMath::Clamp(CurrentMove->AerialTrackingMaxSpeed, 0.f, 700.f) * Fade);
    AerialTrackingVelocity += (DesiredVelocity - AerialTrackingVelocity).GetClampedToMaxSize(1800.f * DeltaSeconds);
    FVector Correction = AerialTrackingVelocity * DeltaSeconds;
    Correction = Correction.GetClampedToMaxSize(FMath::Max(0.f, FMath::Clamp(CurrentMove->AerialTrackingMaxDistance, 0.f, 700.f) - AerialTrackingDistance));
    AerialTrackingDistance += Correction.Size2D();
    // Modify only the extracted horizontal delta before CMC applies its normal
    // sweep. The full authored rise/fall, rotation and true fist contact remain.
    Result.AddToTranslation(Correction);
    return Result;
}

void USamuraiEnemyAttackComponent::ReleaseVerticalRootMotion()
{
    if (!bOwnsVerticalMovement) return;
    bOwnsVerticalMovement = false;
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
        // Never force Walking in mid-air, and never overwrite a newer reaction's
        // Falling/None mode. CMC resolves the floor on its next swept update.
        if (Movement->MovementMode == MOVE_Flying) Movement->SetMovementMode(MOVE_Falling);
    }
}

void USamuraiEnemyAttackComponent::ClearRuntime()
{
    DeferredContacts.Reset();
    if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        if (Character->GetCharacterMovement()->ProcessRootMotionPostConvertToWorld.IsBoundToObject(this))
            Character->GetCharacterMovement()->ProcessRootMotionPostConvertToWorld.Unbind();
        if (IgnoredAerialTravelTarget.IsValid()) Character->GetCapsuleComponent()->IgnoreActorWhenMoving(IgnoredAerialTravelTarget.Get(), false);
    }
    IgnoredAerialTravelTarget.Reset();
    AerialTrackingVelocity = FVector::ZeroVector;
    if (CurrentMove && CurrentMove->bContinueAfterTapParry)
        if (ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(GetOwner())) Enemy->EndComboDeflection(CurrentMove);
    ComboResumeAt = -1.;
    ComboResumeSourceTime = -1.f;
    GroundImpactTime = -1.f;
    bHasGroundFist = false;
    if (bOwnsVerticalMovement)
        if (ACharacter* Character = Cast<ACharacter>(GetOwner())) Character->GetCharacterMovement()->StopMovementImmediately();
    ReleaseVerticalRootMotion();
    if (bOwnsRootMotionScale)
    {
        if (ACharacter* Character = Cast<ACharacter>(GetOwner()))
            Character->SetAnimRootMotionTranslationScale(PreviousRootMotionScale);
        bOwnsRootMotionScale = false;
    }
    bAttackActive = false;
    bBlendingOut = false;
    CurrentMove = nullptr;
    AttackTarget.Reset();
    MontageInstanceId = INDEX_NONE;
    ContactSerial = INDEX_NONE;
    ContactSourceTime = -1.f;
    ContactTarget.Reset();
    HitWindows.Reset();
    PrecisionParryWindows.Reset();
    TapParryWindows.Reset();
    HitActorsByGroup.Reset();
    PreviousSourceTime = 0.f;
}

void USamuraiEnemyAttackComponent::FinishAttack(ESamuraiEnemyAttackEndReason Reason)
{
    if (!bAttackActive) return;
    LastEndedMove = CurrentMove;
    LastEndedAttackSerial = AttackSerial;
    LastEndReason = Reason;
    LastAttackEndedAt = GetWorld() ? GetWorld()->GetTimeSeconds() : -1.;
    ++AttackEndCount;
    if (Reason == ESamuraiEnemyAttackEndReason::Completed) ++CompletedAttackCount;
    ClearRuntime();
}

void USamuraiEnemyAttackComponent::CancelAttack(ESamuraiEnemyAttackEndReason Reason)
{
    UAnimMontage* Montage = CurrentMove ? CurrentMove->Montage.Get() : nullptr;
    UAnimInstance* ActiveAnim = Anim.Get();
    FAnimMontageInstance* Instance = ResolveInstance();
    const bool bOwnsInstance = Instance != nullptr;
    // Keep the visual blend on interruption, but never let its outgoing root
    // travel fight a tap recoil, precision counter or airborne reaction.
    if (Instance && Montage->HasRootMotion()) Instance->PushDisableRootMotion();
    FinishAttack(Reason == ESamuraiEnemyAttackEndReason::Completed || Reason == ESamuraiEnemyAttackEndReason::None
        ? ESamuraiEnemyAttackEndReason::Interrupted : Reason);
    if (ActiveAnim && Montage && bOwnsInstance) ActiveAnim->Montage_Stop(.12f, Montage);
}

void USamuraiEnemyAttackComponent::OnPrecisionParried(AActor* Defender)
{
    if (!CanPrecisionParryContact(Defender)) return;
    ++ParriedCount;
    bWasPrecisionParried = true;
    CancelAttack(ESamuraiEnemyAttackEndReason::PrecisionParried);
}

void USamuraiEnemyAttackComponent::OnTapParried(AActor* Defender)
{
    if (!CanTapParryContact(Defender)) return;
    ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(GetOwner());
    ++TapParriedCount;
    const USamuraiEnemyMove* DeflectedMove = CurrentMove;
    // RMB now interrupts every move, including alternating left/right flurries.
    // No paused montage or pending strike survives the common reaction.
    // Clear contact/montage ownership before the character applies its physical
    // recoil. This never sets bWasPrecisionParried or increments ParriedCount.
    CancelAttack(ESamuraiEnemyAttackEndReason::TapParried);
    Enemy->ReceiveTapParry(Defender, DeflectedMove);
}

void USamuraiEnemyAttackComponent::TryGroundImpact()
{
    ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (!Character || !CurrentMove || GroundImpactTime < 0.f || LastGroundImpactSerial == AttackSerial
        || !IsAttacking() || !Mesh.IsValid() || !Mesh->DoesSocketExist(CurrentMove->GroundImpactSocket)) return;
    UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
    const FVector Point = Mesh->GetSocketLocation(CurrentMove->GroundImpactSocket);
    const FVector Previous = PreviousGroundFist;
    const bool bHadPrevious = bHasGroundFist;
    PreviousGroundFist = Point;
    bHasGroundFist = true;
    // The marker arms contact detection during the downstroke. Never wait for
    // the capsule to land or trigger on a later resting pose after a miss.
    if (GetSourceTime() < GroundImpactTime || GetSourceTime() > GroundImpactTime + .20f
        || !bHadPrevious || Point.Z > Previous.Z + 1.f) return;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(EnemyLandingImpact), false, Character);
    Query.AddIgnoredActor(AttackTarget.Get());
    FHitResult Floor;
    const float FistRadius = FMath::Clamp(CurrentMove->GroundImpactFistRadius, 1.f, 30.f);
    const FVector TraceStart(Point.X, Point.Y, FMath::Max(Point.Z, Previous.Z) + FistRadius);
    if (!GetWorld()->LineTraceSingleByChannel(Floor, TraceStart, Point - FVector(0,0,FistRadius), ECC_Visibility, Query)
        || !Floor.IsValidBlockingHit() || !Movement->IsWalkable(Floor)) return;
    LastGroundImpactSerial = AttackSerial;
    LastGroundImpactSourceTime = GetSourceTime();
    LastGroundImpactPoint = Floor.ImpactPoint;
    LastGroundFistPoint = Point;
    ++GroundImpactCount;
    if (GetNetMode() != NM_DedicatedServer && CurrentMove->GroundImpactEffect)
    {
        const float Scale = FMath::Clamp(CurrentMove->GroundImpactScale, .05f, 2.f);
        if (UParticleSystemComponent* Effect = UGameplayStatics::SpawnEmitterAtLocation(GetWorld(), CurrentMove->GroundImpactEffect,
            FTransform(FQuat::FindBetweenNormals(FVector::UpVector, Floor.ImpactNormal), Floor.ImpactPoint + Floor.ImpactNormal * 2.f, FVector(Scale)), true))
        {
            Effect->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            GroundEffects.Add({Effect, GetWorld()->GetTimeSeconds() + 3.});
            ++GroundEffectSpawnCount;
        }
    }
    if (CurrentMove->GroundImpactSound && GetWorld()->GetAudioDevice().IsValid())
    {
        if (!GroundAudio)
        {
            GroundAudio = NewObject<UAudioComponent>(Character, TEXT("BossLandingAudio"), RF_Transient);
            GroundAudio->bAutoActivate = GroundAudio->bAutoDestroy = false;
            GroundAudio->bStopWhenOwnerDestroyed = true;
            GroundAudio->bAllowSpatialization = true;
            GroundAudio->SetAbsolute(true,true,true);
            FSoundAttenuationSettings Settings;
            Settings.bAttenuate = Settings.bSpatialize = true;
            Settings.AttenuationShapeExtents = FVector(200,0,0);
            Settings.FalloffDistance = 1400.f;
            Settings.bEnableOcclusion = true;
            Settings.OcclusionVolumeAttenuation = .4f;
            GroundAudio->AdjustAttenuation(Settings);
            GroundAudio->RegisterComponent();
        }
        GroundAudio->Stop();
        GroundAudio->SetWorldLocation(Floor.ImpactPoint + Floor.ImpactNormal * 20.f);
        GroundAudio->SetSound(CurrentMove->GroundImpactSound);
        GroundAudio->SetVolumeMultiplier(FMath::Clamp(CurrentMove->GroundImpactVolume,0.f,1.f));
        GroundAudio->Play();
        ++GroundSoundPlayCount;
    }
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Player = PC ? Cast<ASamuraiCharacter>(PC->GetPawn()) : nullptr;
    if (Player && PC->IsLocalController() && PC->GetViewTarget() == Player && Player->SamuraiCamera)
    {
        const float Radius = FMath::Clamp(CurrentMove->GroundImpactCameraRadius,100.f,2000.f);
        const float Falloff = 1.f - FMath::SmoothStep(150.f,Radius,static_cast<float>(FVector::Dist(Player->GetActorLocation(),Floor.ImpactPoint)));
        FHitResult Obstruction;
        Query.AddIgnoredActor(Player);
        if (Falloff > 0.f && !GetWorld()->LineTraceSingleByChannel(Obstruction,Floor.ImpactPoint + FVector(0,0,20),Player->GetActorLocation(),ECC_Visibility,Query))
            Player->SamuraiCamera->NotifyEnemyGroundImpact(CurrentMove->GroundImpactCameraStrength * Falloff);
    }
    // One real, defendable contact owns damage and all receiver reactions.
    // The ground centre travels in the hit context, so launch direction never
    // falls back to the capsule after a source montage is cancelled by defense.
    ACharacter* Victim = Cast<ACharacter>(AttackTarget.Get());
    if (CurrentMove->GroundImpactDamageRadius > 0.f && Victim)
    {
        const FVector Delta = Victim->GetActorLocation() - Floor.ImpactPoint;
        const float FeetZ = Delta.Z - Victim->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        FHitResult Wall;
        if (Delta.Size2D() <= CurrentMove->GroundImpactDamageRadius + Victim->GetCapsuleComponent()->GetScaledCapsuleRadius()
            && FeetZ >= -50.f && FeetZ <= 120.f
            && !GetWorld()->LineTraceSingleByChannel(Wall, Floor.ImpactPoint + FVector(0,0,25), Victim->GetActorLocation(), ECC_Visibility, Query))
        {
            FHitWindow Window;
            Window.Group = TEXT("UltimateSlam");
            FHitResult Hit(Victim, Victim->GetCapsuleComponent(), Victim->GetActorLocation(), -Delta.GetSafeNormal());
            Hit.TraceStart = Floor.ImpactPoint;
            Hit.TraceEnd = Victim->GetActorLocation();
            ApplyContact(Window, Hit, GetSourceTime(), AttackSerial);
        }
    }
}

bool USamuraiEnemyAttackComponent::HasClearDamagePath(const FHitResult& Hit) const
{
    if (!GetWorld() || !GetOwner()) return false;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiEnemyOcclusion), false, GetOwner());
    Query.AddIgnoredActor(Hit.GetActor());
    FHitResult Obstruction;
    // The chest-to-contact test additionally blocks fists that visually passed
    // through a wall while their animation was sampled on the other side.
    const FVector End = Hit.bStartPenetrating ? Hit.Location : Hit.ImpactPoint;
    return !GetWorld()->LineTraceSingleByChannel(Obstruction, GetOwner()->GetActorLocation(), End, ECC_Visibility, Query);
}

bool USamuraiEnemyAttackComponent::SweepWindow(const FHitWindow& Window, const FVector& From, const FVector& To, FHitResult& Hit) const
{
    if (!GetWorld() || !IsAttacking()) return false;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiEnemyFist), false, GetOwner());
    Query.bFindInitialOverlaps = true;
    if (bDrawDebug)
    {
        DrawDebugLine(GetWorld(), From, To, FColor::Orange, false, .12f, 0, 1.f);
        DrawDebugSphere(GetWorld(), To, Window.Radius, 8, FColor::Orange, false, .12f, 0, .75f);
    }
    if (!GetWorld()->SweepSingleByChannel(Hit, From, To, FQuat::Identity, ECC_Visibility,
        FCollisionShape::MakeSphere(Window.Radius), Query)) return false;
    const APawn* Victim = Cast<APawn>(Hit.GetActor());
    return Victim && Victim->IsPlayerControlled() && HasClearDamagePath(Hit);
}

void USamuraiEnemyAttackComponent::ApplyContact(const FHitWindow& Window, const FHitResult& Hit,
    float HitSourceTime, int32 ExpectedSerial)
{
    if (!IsAttacking() || AttackSerial != ExpectedSerial || !CurrentMove || !Hit.GetActor()) return;
    const auto* AlreadyHit = HitActorsByGroup.Find(Window.Group);
    if (AlreadyHit && AlreadyHit->Contains(Hit.GetActor())) return;
    for (const FDeferredContact& Pending : DeferredContacts)
        if (Pending.Serial == ExpectedSerial && Pending.Window.Group == Window.Group && Pending.Hit.GetActor() == Hit.GetActor()) return;
    const float Delay = FMath::Clamp(CurrentMove->ContactResolveDelay,0.f,.08f);
    LastContactDetectedAt = GetWorld()->GetTimeSeconds();
    const UAbilitySystemComponent* VictimASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Hit.GetActor());
    const USamuraiCombatComponent* VictimCombat = Hit.GetActor()->FindComponentByClass<USamuraiCombatComponent>();
    const bool bDefenseReady = VictimCombat
        && (VictimCombat->IsPrecisionInputWindowOpen() || VictimCombat->IsTapParryWindowOpen());
    // Consume an overlap that happened during invulnerability while that
    // protection still exists. It must never become delayed damage on roll exit.
    // An already open input window is evaluated at physical contact, so this
    // late-input grace never shortens the authored five/ten-frame windows.
    if (Delay <= 0.f || bDefenseReady || (VictimASC && VictimASC->HasMatchingGameplayTag(SamuraiTags::Invulnerable)))
    { ResolveContact(Window,Hit,HitSourceTime,ExpectedSerial); return; }
    DeferredContacts.Add({Window,Hit,HitSourceTime,ExpectedSerial,LastContactDetectedAt+Delay});
}

void USamuraiEnemyAttackComponent::ResolveContact(const FHitWindow& Window, const FHitResult& Hit,
    float HitSourceTime, int32 ExpectedSerial)
{
    if (!IsAttacking() || AttackSerial != ExpectedSerial) return;
    APawn* Victim = Cast<APawn>(Hit.GetActor());
    if (!Victim || !Victim->IsPlayerControlled() || !HasClearDamagePath(Hit)) return;
    TSet<TWeakObjectPtr<AActor>>& HitActors = HitActorsByGroup.FindOrAdd(Window.Group);
    if (HitActors.Contains(Victim)) return;
    UAbilitySystemComponent* SourceASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(GetOwner());
    UAbilitySystemComponent* VictimASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Victim);
    if (!SourceASC || !VictimASC || !CurrentMove) return;
    const float HealthBefore = VictimASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute());
    if (HealthBefore <= 0.f) return;
    const float Damage = CurrentMove->Damage * Window.DamageMultiplier;
    if (!FMath::IsFinite(Damage) || Damage <= 0.f) return;

    FGameplayEffectContextHandle Context = SourceASC->MakeEffectContext();
    Context.AddSourceObject(CurrentMove);
    Context.AddInstigator(GetOwner(), GetOwner());
    Context.AddHitResult(Hit, true);
    FGameplayEffectSpecHandle Spec = SourceASC->MakeOutgoingSpec(USamuraiDamageEffect::StaticClass(), 1.f, Context);
    if (!Spec.IsValid()) return;
    Spec.Data->SetSetByCallerMagnitude(SamuraiTags::DamageAmount, -Damage);
    // Consume before applying: defense synchronously cancels this attack and
    // mutates these containers. No reference to their storage is used afterward.
    HitActors.Add(Victim);
    ++ContactCount;
    LastContactResolvedAt = GetWorld()->GetTimeSeconds();
    ContactSerial = ExpectedSerial;
    ContactTarget = Victim;
    ContactSourceTime = HitSourceTime;
    LastContactSourceTime = ContactSourceTime;
    LastContactGroup = Window.Group;
    // Defense may synchronously cancel this move. Capture values before GAS,
    // then classify the one real contact from confirmed receiver outcomes.
    const FName ContactGroup = Window.Group;
    const USamuraiEnemyMove* ContactMove = CurrentMove;
    USamuraiCombatComponent* Combat = Victim->FindComponentByClass<USamuraiCombatComponent>();
    const int32 BeforeTap = Combat ? Combat->TapParryCount : 0;
    const int32 BeforeBlock = Combat ? Combat->BlockHitCount : 0;
    const int32 BeforePrecision = Combat ? Combat->PrecisionDefenseCount : 0;
    SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), VictimASC);
    // Gameplay attribution belongs to the confirmed receiver result, even if
    // audiovisual feedback is absent or disabled. An ordinary block does not
    // cancel execution; the AI may inspect this only after natural completion.
    if (Combat && Combat->BlockHitCount == BeforeBlock + 1)
    {
        LastBlockedAttackSerial = ExpectedSerial;
        LastBlockedDefender = Victim;
    }
    const float AppliedDamage = HealthBefore - VictimASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute());
    if (AppliedDamage > KINDA_SMALL_NUMBER)
        ++ConfirmedHitCount;
    const bool bExistingPrecisionOwnsContact = Combat
        && (Combat->PrecisionDefenseCount != BeforePrecision || Combat->IsPrecisionDefenseHolding());
    if (USamuraiIncomingHitFeedbackComponent* Feedback = !bExistingPrecisionOwnsContact
        ? Victim->FindComponentByClass<USamuraiIncomingHitFeedbackComponent>() : nullptr)
    {
        // The existing precision hold/Counter already owns its feedback clock.
        if (Combat && Combat->TapParryCount == BeforeTap + 1)
            Feedback->ConfirmIncomingContact(GetOwner(),Hit,ExpectedSerial,ContactGroup,ESamuraiIncomingContactKind::Tap,Damage,0.f,ContactMove);
        else if (Combat && Combat->BlockHitCount == BeforeBlock + 1)
            Feedback->ConfirmIncomingContact(GetOwner(),Hit,ExpectedSerial,ContactGroup,ESamuraiIncomingContactKind::Block,Damage,0.f,ContactMove);
        else if (AppliedDamage > KINDA_SMALL_NUMBER)
            Feedback->ConfirmIncomingContact(GetOwner(),Hit,ExpectedSerial,ContactGroup,ESamuraiIncomingContactKind::Damage,Damage,AppliedDamage,ContactMove);
    }
    if (ContactSerial == ExpectedSerial)
    {
        ContactSerial = INDEX_NONE;
        ContactSourceTime = -1.f;
        ContactTarget.Reset();
    }
}

void USamuraiEnemyAttackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    for (int32 I = GroundEffects.Num()-1; I >= 0; --I)
        if (!GroundEffects[I].Component.IsValid() || GetWorld()->GetTimeSeconds() >= GroundEffects[I].EndsAt)
        {
            if (GroundEffects[I].Component.IsValid()) GroundEffects[I].Component->DestroyComponent();
            GroundEffects.RemoveAtSwap(I);
        }
    if (!bAttackActive) return;
    if (!IsAttacking()) { CancelAttack(ESamuraiEnemyAttackEndReason::OwnerUnavailable); return; }
    // Keep the confirmed overlap provisional for two frames of visual/input
    // latency. Cancellation destroys the lease; health is never rolled back.
    while (!DeferredContacts.IsEmpty() && GetWorld()->GetTimeSeconds() >= DeferredContacts[0].ResolveAt)
    {
        const FDeferredContact Pending = DeferredContacts[0];
        DeferredContacts.RemoveAt(0);
        ResolveContact(Pending.Window,Pending.Hit,Pending.SourceTime,Pending.Serial);
        if (!bAttackActive || AttackSerial != Pending.Serial || IsComboDeflecting()) return;
    }
    if (IsComboDeflecting())
    {
        if (GetWorld()->GetTimeSeconds() >= ComboResumeAt)
        {
            // Only advance the consumed swing. Do not sweep across the jump,
            // nor sample a new clock against the previous rendered fist pose.
            FAnimMontageInstance* Instance = ResolveInstance();
            Instance->SetPosition(ComboResumeSourceTime);
            Instance->SetPlaying(true);
            PreviousSourceTime = ComboResumeSourceTime;
            for (FHitWindow& Window : HitWindows) Window.bHasPreviousPose = false;
            ComboResumeAt = -1.;
            ComboResumeSourceTime = -1.f;
            if (ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(GetOwner())) Enemy->EndComboDeflection(CurrentMove);
            ++ComboContinuationCount;
        }
        return;
    }
    if (bOwnsVerticalMovement && CurrentMove && GetSourceTime() >= CurrentMove->RootMotionLandTime)
        ReleaseVerticalRootMotion();
    // Losing the victim does not erase an already telegraphed swing/recovery.
    // The montage still completes, but cannot generate new victim contacts.
    if (bBlendingOut || !AttackTarget.IsValid()) { TryGroundImpact(); return; }
    const UAbilitySystemComponent* TargetASC = UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(AttackTarget.Get());
    if (!TargetASC || TargetASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f)
    { TryGroundImpact(); return; }
    const float Position = GetSourceTime();
    if (CurrentMove && CurrentMove->GroundImpactDamageRadius > 0.f)
    {
        PreviousSourceTime = Position;
        TryGroundImpact();
        return;
    }
    if (!FMath::IsFinite(Position) || Position + KINDA_SMALL_NUMBER < PreviousSourceTime)
    {
        // Jumps/replays need a new attack lease, not a sweep across unrelated poses.
        CancelAttack();
        return;
    }
    const float Span = Position - PreviousSourceTime;
    const int32 ExpectedSerial = AttackSerial;
    struct FPendingContact
    {
        FHitWindow Window;
        FHitResult Hit;
        float Time = 0.f;
    };
    TArray<FPendingContact, TInlineAllocator<8>> Contacts;
    for (int32 Index = 0; Index < HitWindows.Num(); ++Index)
    {
        // Copy: applying damage can clear HitWindows through parry/death callbacks.
        const FHitWindow Window = HitWindows[Index];
        FVector CurrentPosition;
        if (!ReadFistPose(Window, CurrentPosition)) { CancelAttack(); return; }
        HitWindows[Index].PreviousPosition = CurrentPosition;
        HitWindows[Index].bHasPreviousPose = true;
        if (!Window.bHasPreviousPose || Span <= SMALL_NUMBER) continue;
        const float Begin = FMath::Max(PreviousSourceTime, Window.Start);
        const float End = FMath::Min(Position, Window.End);
        if (End <= Begin || PreviousSourceTime >= Window.End) continue;
        // A fast aerial flip may move a hand several metres during one hitch,
        // including outside any damage window. Reject only the unsafe sweep;
        // it must not cancel the montage or release its vertical root motion.
        // The pose cache above still advances, preventing a later bridge across
        // this discontinuity (including a real teleport).
        if (FVector::DistSquared(Window.PreviousPosition, CurrentPosition)
            > FMath::Square(FMath::Max(50.f, MaximumTrackedDisplacement))) continue;
        // Clip the actual previous/current pose sweep to the authored source
        // interval. A complete short interval crossed in one frame still runs;
        // Padding changes only spatial tolerance, never these temporal bounds.
        const FVector From = FMath::Lerp(Window.PreviousPosition, CurrentPosition,
            FMath::Clamp((Begin - PreviousSourceTime) / Span, 0.f, 1.f));
        const FVector To = FMath::Lerp(Window.PreviousPosition, CurrentPosition,
            FMath::Clamp((End - PreviousSourceTime) / Span, 0.f, 1.f));
        FHitResult Hit;
        if (SweepWindow(Window, From, To, Hit))
        {
            FPendingContact& Contact = Contacts.AddDefaulted_GetRef();
            Contact.Window = Window;
            Contact.Hit = Hit;
            Contact.Time = FMath::Lerp(Begin, End, FMath::Clamp(Hit.Time, 0.f, 1.f));
        }
    }
    PreviousSourceTime = Position;
    // A palm and claw-tip may share a hit group. Their earliest real contact
    // decides defense, independent of the order of notify tracks in the asset.
    Contacts.StableSort([](const FPendingContact& A, const FPendingContact& B) { return A.Time < B.Time; });
    for (const FPendingContact& Contact : Contacts)
    {
        ApplyContact(Contact.Window, Contact.Hit, Contact.Time, ExpectedSerial);
        if (!bAttackActive || AttackSerial != ExpectedSerial || IsComboDeflecting()) return;
    }
    // Resolve defenses first: a parry earlier in this same coarse frame cancels
    // the slam instead of producing a stale ground blast afterward.
    TryGroundImpact();
}

void USamuraiEnemyAttackComponent::Deactivate()
{
    CancelAttack();
    for (const FGroundEffect& Effect : GroundEffects)
        if (Effect.Component.IsValid()) Effect.Component->DestroyComponent();
    GroundEffects.Reset();
    if (GroundAudio) GroundAudio->Stop();
    Super::Deactivate();
}

void USamuraiEnemyAttackComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    for (const FGroundEffect& Effect : GroundEffects)
        if (Effect.Component.IsValid()) Effect.Component->DestroyComponent();
    GroundEffects.Reset();
    if (GroundAudio) { GroundAudio->Stop(); GroundAudio->DestroyComponent(); GroundAudio = nullptr; }
    CancelAttack();
    if (Mesh.IsValid()) RemoveTickPrerequisiteComponent(Mesh.Get());
    Anim.Reset();
    Mesh.Reset();
    Super::EndPlay(EndPlayReason);
}
