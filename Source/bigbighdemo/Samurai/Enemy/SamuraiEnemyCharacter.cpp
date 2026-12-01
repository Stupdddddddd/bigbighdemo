#include "SamuraiEnemyCharacter.h"
#include "Samurai/SamuraiGameMode.h"

#include "SamuraiEnemyAIController.h"
#include "SamuraiEnemyConfig.h"
#include "SamuraiEnemyMove.h"
#include "SamuraiEnemyAttackComponent.h"
#include "SamuraiEnemyAnimInstance.h"
#include "Samurai/Combat/SamuraiCombatAttributeSet.h"
#include "Samurai/Combat/SamuraiCombatComponent.h"
#include "Samurai/Combat/SamuraiCombatTags.h"
#include "Samurai/Combat/SamuraiAirborneReactionComponent.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffectExtension.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "UObject/ConstructorHelpers.h"

FVector ASamuraiEnemyCharacter::GetFocusPoint() const
{
    const USkeletalMeshComponent* BodyMesh = GetMesh();
    return BodyMesh && BodyMesh->DoesSocketExist(TEXT("spine_03"))
        ? BodyMesh->GetSocketLocation(TEXT("spine_03")) : GetActorLocation() + FVector(0, 0, 40);
}

FVector ASamuraiEnemyCharacter::GetHealthBarPoint() const
{
    const USkeletalMeshComponent* BodyMesh = GetMesh();
    return (BodyMesh && BodyMesh->DoesSocketExist(TEXT("head"))
        ? BodyMesh->GetSocketLocation(TEXT("head")) : GetActorLocation() + FVector(0, 0, 100)) + FVector(0, 0, 45);
}
ASamuraiEnemyCharacter::ASamuraiEnemyCharacter()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    bUseControllerRotationYaw = false;
    AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
    AIControllerClass = ASamuraiEnemyAIController::StaticClass();
    GetCapsuleComponent()->InitCapsuleSize(52.f, 108.f);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    GetCapsuleComponent()->SetCanEverAffectNavigation(false);
    GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -108.f));
    GetMesh()->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    GetMesh()->bEnableUpdateRateOptimizations = false;
    static ConstructorHelpers::FObjectFinder<USkeletalMesh> MeshAsset(TEXT("/Game/ParagonBoris/Characters/Heroes/Boris/Meshes/Boris.Boris"));
    if (MeshAsset.Succeeded()) GetMesh()->SetSkeletalMeshAsset(MeshAsset.Object);
    GetMesh()->SetAnimInstanceClass(USamuraiEnemyAnimInstance::StaticClass());
    GetCharacterMovement()->bOrientRotationToMovement = false;
    GetCharacterMovement()->MaxWalkSpeed = 500.f;
    GetCharacterMovement()->MaxAcceleration = 1400.f;
    GetCharacterMovement()->BrakingDecelerationWalking = 1600.f;
    GetCharacterMovement()->GetNavAgentPropertiesRef().AgentRadius = 52.f;
    GetCharacterMovement()->GetNavAgentPropertiesRef().AgentHeight = 216.f;
    ASC = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
    Attributes = CreateDefaultSubobject<USamuraiCombatAttributeSet>(TEXT("CombatAttributes"));
    Attacks = CreateDefaultSubobject<USamuraiEnemyAttackComponent>(TEXT("EnemyAttacks"));
    AirborneReaction = CreateDefaultSubobject<USamuraiAirborneReactionComponent>(TEXT("AirborneReaction"));
    Tags.Add(TEXT("SamuraiFocusTarget"));
}

void ASamuraiEnemyCharacter::BeginPlay()
{
    Super::BeginPlay();
    if (!Config) Config = LoadObject<USamuraiEnemyConfig>(nullptr, TEXT("/Game/SamuraiEnemy/Boris/DA_BorisEnemy.DA_BorisEnemy"));
    HomeLocation = GetActorLocation();
    ASC->AddAttributeSetSubobject(Attributes.Get());
    ASC->InitAbilityActorInfo(this, this);
    bInitializingHealth = true;
    ASC->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetMaxHealthAttribute(), Config ? Config->MaxHealth : 300.f);
    ASC->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetHealthAttribute(), GetMaxHealth());
    bInitializingHealth = false;
    HealthDelegate = ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute()).AddUObject(this, &ASamuraiEnemyCharacter::HealthChanged);
    AddTickPrerequisiteComponent(GetMesh());
    AddTickPrerequisiteComponent(Attacks);
    if (ASamuraiEnemyAIController* AI = Cast<ASamuraiEnemyAIController>(GetController())) AI->ConfigureEnemy();
}

UAbilitySystemComponent* ASamuraiEnemyCharacter::GetAbilitySystemComponent() const { return ASC; }
float ASamuraiEnemyCharacter::GetHealth() const { return Attributes ? Attributes->GetHealth() : 0.f; }
float ASamuraiEnemyCharacter::GetMaxHealth() const { return Attributes ? Attributes->GetMaxHealth() : 1.f; }
bool ASamuraiEnemyCharacter::IsBusy() const
{
    return IsDead() || bWeaponHitPaused || State == ESamuraiEnemyState::Attack || State == ESamuraiEnemyState::Stagger
        || State == ESamuraiEnemyState::Airborne || State == ESamuraiEnemyState::Recover;
}
bool ASamuraiEnemyCharacter::IsInAttackRecovery() const
{
    return (State == ESamuraiEnemyState::Attack && Attacks
        && Attacks->GetAttackPhase() == ESamuraiEnemyAttackPhase::Recovery)
        || (State == ESamuraiEnemyState::Recover && GetWorld()
            && GetWorld()->GetTimeSeconds() < AttackRecoveryUntil);
}
bool ASamuraiEnemyCharacter::IsPostAttackRecovery() const
{
    return !bWeaponHitPaused && State == ESamuraiEnemyState::Recover && GetWorld() && AttackRecoveryUntil > GetWorld()->GetTimeSeconds();
}
bool ASamuraiEnemyCharacter::CanMoveDuringExecution() const
{
    const USamuraiEnemyMove* Move = Attacks ? Attacks->GetCurrentMove() : nullptr;
    return !IsDead() && !bWeaponHitPaused && (IsPostAttackRecovery() || (State == ESamuraiEnemyState::Attack
        && Move && Move->bMovingUpperBodyAttack && Attacks->IsAttacking() && !Attacks->IsComboDeflecting()));
}
void ASamuraiEnemyCharacter::SetState(ESamuraiEnemyState NewState)
{
    if (State == NewState || IsDead()) return;
    if (bJustStunned && NewState != ESamuraiEnemyState::Stagger) ClearJustFinisherStun();
    if (bJustFinisherLaunchActive && NewState != ESamuraiEnemyState::Stagger) ClearJustFinisherLaunch();
    const ESamuraiEnemyState Previous = State;
    State = NewState;
    StateElapsed = 0.f;
    ++StateChangeCount;
    OnEnemyStateChanged(Previous, State);
}
void ASamuraiEnemyCharacter::FaceTarget(AActor* Target, float DeltaSeconds)
{
    if (bWeaponHitPaused || !IsValid(Target)) return;
    const FVector Delta = Target->GetActorLocation() - GetActorLocation();
    if (Delta.IsNearlyZero()) return;
    SetActorRotation(FRotator(0.f, FMath::FixedTurn(GetActorRotation().Yaw, Delta.Rotation().Yaw,
        (Config ? Config->TurnSpeed : 300.f) * DeltaSeconds), 0.f));
}
bool ASamuraiEnemyCharacter::TryStartMove(USamuraiEnemyMove* Move, AActor* Target)
{
    if (!HasAuthority() || IsBusy() || !IsValid(Target) || !Move || AirborneReaction->IsAirborne()) return false;
    if (FMath::Abs(Target->GetActorLocation().Z - GetActorLocation().Z) > (Config ? Config->MaxAttackHeightDifference : 100.f)) return false;
    if (AAIController* AI = Cast<AAIController>(GetController())) AI->StopMovement();
    GetCharacterMovement()->StopMovementImmediately();
    if (!Attacks->StartAttack(Move, Target)) return false;
    OwnedAttackSerial = Attacks->AttackSerial;
    AttackRecoveryUntil = -1.;
    AttackTarget = Target;
    SetState(ESamuraiEnemyState::Attack);
    return true;
}
void ASamuraiEnemyCharacter::Recover(float Seconds)
{
    SetState(ESamuraiEnemyState::Recover);
    StateDuration = FMath::Max(.05f, Seconds);
}
void ASamuraiEnemyCharacter::PlayReaction(UAnimMontage* Montage)
{
    if (Montage && GetMesh()->GetAnimInstance()) GetMesh()->GetAnimInstance()->Montage_Play(Montage);
}
void ASamuraiEnemyCharacter::Stagger(bool bParried, bool bPlayFullBodyReaction)
{
    if (IsDead() || AirborneReaction->IsAirborne()) return;
    ClearJustFinisherLaunch();
    ClearJustFinisherStun();
    if (bPlayFullBodyReaction) ClearLightHitReaction();
    ClearTapParryKnockback();
    AttackRecoveryUntil = -1.;
    Attacks->CancelAttack();
    if (AAIController* AI = Cast<AAIController>(GetController())) AI->StopMovement();
    GetCharacterMovement()->StopMovementImmediately(); // Preserve Walking for the airborne component's snapshot.
    SetState(ESamuraiEnemyState::Stagger);
    StateElapsed = 0.f;
    StateDuration = Config ? (bParried ? Config->ParryStaggerSeconds : Config->HitStaggerSeconds) : .5f;
    if (bPlayFullBodyReaction)
        PlayReaction(Config ? (bParried ? Config->ParryReaction : Config->HitReaction) : nullptr);
}
void ASamuraiEnemyCharacter::ClearJustFinisherStun()
{
    bJustStunned = false;
    JustStunUntil = 0.;
    if (UAnimInstance* Anim = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr)
        if (UAnimMontage* Montage = JustStunPose.Get())
            if (FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage))
                if (Instance->GetInstanceID() == JustStunPoseInstance && !Instance->IsStopped())
                    Anim->Montage_Stop(.12f, Montage);
    JustStunPose.Reset();
    JustStunPoseInstance = INDEX_NONE;
}
double ASamuraiEnemyCharacter::GetWeaponPresentationTime() const
{
    return bWeaponHitPaused ? WeaponHitPauseStartedAt : (GetWorld() ? GetWorld()->GetTimeSeconds() : 0.);
}
void ASamuraiEnemyCharacter::BeginWeaponHitPause()
{
    if (bWeaponHitPaused || IsDead() || !GetWorld()) return;
    WeaponHitPauseStartedAt = GetWorld()->GetTimeSeconds();
    bWeaponHitPaused = true;
}
void ASamuraiEnemyCharacter::EndWeaponHitPause()
{
    if (!bWeaponHitPaused) return;
    const double HeldSeconds = GetWorld() ? FMath::Max(0., GetWorld()->GetTimeSeconds() - WeaponHitPauseStartedAt) : 0.;
    // These clocks own the pose being held. Advancing their origin preserves
    // exactly the remaining reaction/recovery time after the mesh resumes.
    if (LightHitStartedAt >= 0.) LightHitStartedAt += HeldSeconds;
    if (bJustStunned) JustStunUntil += HeldSeconds;
    if (JustFinisherRecoverUntil > WeaponHitPauseStartedAt) JustFinisherRecoverUntil += HeldSeconds;
    if (AttackRecoveryUntil > WeaponHitPauseStartedAt) AttackRecoveryUntil += HeldSeconds;
    if (TapParryRecoverUntil > WeaponHitPauseStartedAt) TapParryRecoverUntil += HeldSeconds;
    if (TapParryStandUpAt > WeaponHitPauseStartedAt) TapParryStandUpAt += HeldSeconds;
    bWeaponHitPaused = false;
    WeaponHitPauseStartedAt = -1.;
    if (bJustFinisherLaunchPending && !IsDead() && GetHealth() > 0.f) StartJustFinisherLaunch();
}
void ASamuraiEnemyCharacter::ReceiveJustFinisherStun(AActor* Attacker)
{
    if (!HasAuthority() || !GetWorld() || IsDead() || !IsValid(Attacker) || Attacker == this
        || AirborneReaction->IsAirborne()) return;
    ClearJustFinisherLaunch();
    ClearJustFinisherStun();
    ClearLightHitReaction();
    ClearTapParryKnockback();
    AttackRecoveryUntil = -1.;
    // The attack component owns its queued contacts and montage root motion.
    // Cancel through that owner before the dedicated reaction takes control.
    Attacks->CancelAttack(ESamuraiEnemyAttackEndReason::Interrupted);
    AttackTarget.Reset();
    if (AAIController* AI = Cast<AAIController>(GetController())) AI->StopMovement();
    GetCharacterMovement()->StopMovementImmediately();
    SetState(ESamuraiEnemyState::Stagger);
    StateElapsed = 0.f;
    StateDuration = Config && FMath::IsFinite(Config->JustStunSeconds)
        ? FMath::Clamp(Config->JustStunSeconds, .2f, 3.f) : 1.1f;
    JustStunUntil = GetWeaponPresentationTime() + StateDuration;
    bJustStunned = true;
    ++JustStunCount;
    UAnimMontage* Montage = Config ? Config->JustStunMontage.Get() : nullptr;
    UAnimInstance* Anim = GetMesh()->GetAnimInstance();
    if (Montage && Anim)
    {
        const float Rate = FMath::Max(.01f, Montage->GetPlayLength() / StateDuration);
        if (Anim->Montage_Play(Montage, Rate, EMontagePlayReturnType::MontageLength, 0.f, true) > 0.f)
        {
            JustStunPose = Montage;
            const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage);
            JustStunPoseInstance = Instance ? Instance->GetInstanceID() : INDEX_NONE;
        }
    }
}
bool ASamuraiEnemyCharacter::ReceiveJustFinisherLaunch(AActor* Attacker)
{
    // The precision counter owns its airborne victim and synchronized camera.
    // A separate physical launch must not steal that lease or its movement mode.
    if (!HasAuthority() || !GetWorld() || IsDead() || GetHealth() <= 0.f || !IsValid(Attacker)
        || Attacker == this || AirborneReaction->IsAirborne()) return false;
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (!Movement || (!Movement->IsMovingOnGround() && !Movement->IsFalling() && Movement->MovementMode != MOVE_Flying)) return false;
    ClearJustFinisherLaunch();
    ClearJustFinisherStun();
    ClearLightHitReaction();
    ClearTapParryKnockback();
    AttackRecoveryUntil = -1.;
    Attacks->CancelAttack(ESamuraiEnemyAttackEndReason::Interrupted);
    AttackTarget.Reset();
    if (AAIController* AI = Cast<AAIController>(GetController())) AI->StopMovement();
    Movement->StopMovementImmediately();
    SetState(ESamuraiEnemyState::Stagger);
    StateElapsed = StateDuration = 0.f;
    bJustFinisherLaunchPending = bJustFinisherLaunchActive = true;
    JustFinisherDirection = (GetActorLocation() - Attacker->GetActorLocation()).GetSafeNormal2D();
    if (JustFinisherDirection.IsNearlyZero()) JustFinisherDirection = -GetActorForwardVector();
    LastJustFinisherOrigin = GetActorLocation();
    LastJustFinisherTravel = LastJustFinisherHeight = 0.f;
    // OnWeaponHit applies its full contact pause immediately after this call.
    // Keep force creation deferred so neither root travel nor gravity consumes
    // the launch arc before the held impact pose is released.
    JustFinisherPendingMovementMode = static_cast<uint8>(Movement->MovementMode.GetValue());
    JustFinisherPendingCustomMode = Movement->CustomMovementMode;
    bJustFinisherPendingMovementLocked = true;
    Movement->DisableMovement();
    return true;
}
UAnimMontage* ASamuraiEnemyCharacter::GetJustFinisherReactionMontage() const
{
    return JustFinisherPose.Get();
}
void ASamuraiEnemyCharacter::RestoreJustFinisherPendingMovement()
{
    if (!bJustFinisherPendingMovementLocked) return;
    bJustFinisherPendingMovementLocked = false;
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (Movement && Movement->MovementMode == MOVE_None && !AirborneReaction->IsAirborne())
    {
        const EMovementMode Previous = static_cast<EMovementMode>(JustFinisherPendingMovementMode);
        Movement->SetMovementMode(Previous == MOVE_Flying ? MOVE_Falling : Previous, JustFinisherPendingCustomMode);
    }
}
void ASamuraiEnemyCharacter::PlayJustFinisherPose(UAnimMontage* Montage, float Duration)
{
    UAnimInstance* Anim = GetMesh()->GetAnimInstance();
    if (!Anim || !Montage) return;
    if (JustFinisherPose.IsValid())
        if (const FAnimMontageInstance* Previous = Anim->GetActiveInstanceForMontage(JustFinisherPose.Get()))
            if (Previous->GetInstanceID() == JustFinisherPoseInstance) Anim->Montage_Stop(.12f, JustFinisherPose.Get());
    const float Rate = Montage->GetPlayLength() / FMath::Max(.1f, Duration);
    if (Anim->Montage_Play(Montage, FMath::Max(.01f, Rate), EMontagePlayReturnType::MontageLength, 0.f, true) <= 0.f) return;
    JustFinisherPose = Montage;
    if (FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage))
    {
        JustFinisherPoseInstance = Instance->GetInstanceID();
        if (Montage->HasRootMotion()) Instance->PushDisableRootMotion();
    }
}
void ASamuraiEnemyCharacter::StartJustFinisherLaunch()
{
    if (!bJustFinisherLaunchPending || bWeaponHitPaused) return;
    RestoreJustFinisherPendingMovement();
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (IsDead() || GetHealth() <= 0.f || AirborneReaction->IsAirborne() || !Movement
        || (!Movement->IsMovingOnGround() && !Movement->IsFalling()))
    {
        ClearJustFinisherLaunch();
        return;
    }
    const float Duration = Config && FMath::IsFinite(Config->JustFinisherLaunchSeconds)
        ? FMath::Clamp(Config->JustFinisherLaunchSeconds, .2f, 2.f) : .82f;
    const float Distance = Config && FMath::IsFinite(Config->JustFinisherLaunchDistance)
        ? FMath::Clamp(Config->JustFinisherLaunchDistance, 0.f, 1200.f) : 600.f;
    const float Height = Config && FMath::IsFinite(Config->JustFinisherLaunchHeight)
        ? FMath::Clamp(Config->JustFinisherLaunchHeight, 0.f, 350.f) : 120.f;
    bJustFinisherLaunchPending = false;
    LastJustFinisherOrigin = GetActorLocation();
    StateElapsed = 0.f;
    StateDuration = Duration;
    Movement->StopMovementImmediately();
    SetActorRotation((-JustFinisherDirection).Rotation());
    PlayJustFinisherPose(Config ? (Config->JustFinisherLaunchMontage ? Config->JustFinisherLaunchMontage.Get() : Config->TapParryReaction.Get()) : nullptr, Duration);
    TSharedPtr<FRootMotionSource_JumpForce> Launch = MakeShared<FRootMotionSource_JumpForce>();
    Launch->InstanceName = TEXT("SamuraiJustFinisherLaunch");
    Launch->Priority = 650;
    Launch->AccumulateMode = ERootMotionAccumulateMode::Override;
    Launch->Settings.UnSetFlag(ERootMotionSourceSettingsFlags::DisablePartialEndTick);
    Launch->Duration = Duration;
    Launch->Distance = Distance;
    Launch->Height = Height;
    Launch->Rotation = JustFinisherDirection.Rotation();
    Launch->bDisableTimeout = false;
    Launch->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
    Launch->FinishVelocityParams.ClampVelocity = 0.f;
    Movement->SetMovementMode(MOVE_Falling);
    JustFinisherRootMotionID = Movement->ApplyRootMotionSource(Launch);
    ++JustFinisherLaunchCount;
}
void ASamuraiEnemyCharacter::BeginJustFinisherLanding()
{
    if (!bJustFinisherLaunchActive || bJustFinisherLaunchPending || bJustFinisherLanding) return;
    bJustFinisherLanding = true;
    ++JustFinisherLandingCount;
    LastJustFinisherTravel = FMath::Max(LastJustFinisherTravel, static_cast<float>(FVector::Dist2D(GetActorLocation(), LastJustFinisherOrigin)));
    if (JustFinisherRootMotionID) GetCharacterMovement()->RemoveRootMotionSourceByID(JustFinisherRootMotionID);
    JustFinisherRootMotionID = 0;
    GetCharacterMovement()->Velocity.X = GetCharacterMovement()->Velocity.Y = 0.f;
    const float Recovery = Config && FMath::IsFinite(Config->JustFinisherRecoverySeconds)
        ? FMath::Clamp(Config->JustFinisherRecoverySeconds, .1f, 2.f) : .60f;
    StateElapsed = 0.f;
    StateDuration = Recovery;
    JustFinisherRecoverUntil = GetWeaponPresentationTime() + Recovery;
    PlayJustFinisherPose(Config ? (Config->JustFinisherLandingMontage ? Config->JustFinisherLandingMontage.Get() : Config->TapParryLandingMontage.Get()) : nullptr, Recovery);
}
void ASamuraiEnemyCharacter::TickJustFinisherLaunch()
{
    if (!bJustFinisherLaunchActive) return;
    if (bJustFinisherLaunchPending) { StartJustFinisherLaunch(); return; }
    LastJustFinisherTravel = FMath::Max(LastJustFinisherTravel, static_cast<float>(FVector::Dist2D(GetActorLocation(), LastJustFinisherOrigin)));
    LastJustFinisherHeight = FMath::Max(LastJustFinisherHeight, static_cast<float>(GetActorLocation().Z - LastJustFinisherOrigin.Z));
    if (!bJustFinisherLanding)
    {
        if (GetCharacterMovement()->IsMovingOnGround()) BeginJustFinisherLanding();
        else if (JustFinisherPose.IsValid() && GetMesh()->GetAnimInstance())
            if (FAnimMontageInstance* Instance = GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(JustFinisherPose.Get()))
                if (Instance->GetInstanceID() == JustFinisherPoseInstance && Instance->GetPosition() >= JustFinisherPose->GetPlayLength() - .025f)
                    Instance->Pause();
    }
    if (bJustFinisherLanding && GetWorld()->GetTimeSeconds() >= JustFinisherRecoverUntil)
    {
        ++JustFinisherRecoveryCount;
        ClearJustFinisherLaunch();
    }
}
void ASamuraiEnemyCharacter::ClearJustFinisherLaunch()
{
    RestoreJustFinisherPendingMovement();
    if (JustFinisherRootMotionID) GetCharacterMovement()->RemoveRootMotionSourceByID(JustFinisherRootMotionID);
    JustFinisherRootMotionID = 0;
    if (JustFinisherPose.IsValid() && GetMesh()->GetAnimInstance())
        if (const FAnimMontageInstance* Instance = GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(JustFinisherPose.Get()))
            if (Instance->GetInstanceID() == JustFinisherPoseInstance) GetMesh()->GetAnimInstance()->Montage_Stop(.12f, JustFinisherPose.Get());
    JustFinisherPose.Reset();
    JustFinisherPoseInstance = INDEX_NONE;
    bJustFinisherLaunchPending = bJustFinisherLaunchActive = bJustFinisherLanding = false;
    JustFinisherRecoverUntil = 0.;
    JustFinisherDirection = FVector::ZeroVector;
}
void ASamuraiEnemyCharacter::ClearLightHitReaction()
{
    LightHitStartedAt = -1.;
    LightHitPeakRadians = 0.f;
    LightHitInitialRotation = FQuat::Identity;
    LightHitTargetRotation = FQuat::Identity;
}
void ASamuraiEnemyCharacter::SampleLightHitReaction(float& OutEnvelope, FQuat& OutActorSpaceRotation) const
{
    OutEnvelope = 0.f;
    OutActorSpaceRotation = FQuat::Identity;
    if (!GetWorld() || IsDead() || (AirborneReaction && AirborneReaction->IsAirborne())
        || LightHitStartedAt < 0. || LightHitPeakRadians <= SMALL_NUMBER) return;
    const float T = static_cast<float>((GetWeaponPresentationTime() - LightHitStartedAt) / LightHitDuration);
    if (T < 0.f || T >= 1.f) return;
    const auto Smooth = [](float Value) { return Value * Value * (3.f - 2.f * Value); };
    const FQuat Settle = FQuat::Slerp(FQuat::Identity, LightHitTargetRotation.Inverse(), .12f);
    if (T < .15f)
        OutActorSpaceRotation = FQuat::Slerp(LightHitInitialRotation, LightHitTargetRotation, Smooth(T / .15f));
    else if (T < .55f)
        OutActorSpaceRotation = FQuat::Slerp(LightHitTargetRotation, Settle, Smooth((T - .15f) / .4f));
    else
        OutActorSpaceRotation = FQuat::Slerp(Settle, FQuat::Identity, Smooth((T - .55f) / .45f));
    OutActorSpaceRotation.Normalize();
    OutEnvelope = FMath::Clamp(static_cast<float>(FQuat::Identity.AngularDistance(OutActorSpaceRotation)) / LightHitPeakRadians, 0.f, 1.f);
}
void ASamuraiEnemyCharacter::TriggerLightHitReaction(AActor* Source, float TwistSign)
{
    if (!GetWorld() || IsDead() || AirborneReaction->IsAirborne() || bTapParryKnockbackActive) return;
    float PreviousEnvelope = 0.f;
    FQuat PreviousRotation;
    SampleLightHitReaction(PreviousEnvelope, PreviousRotation);
    const float Degrees = Config && FMath::IsFinite(Config->LightHitReactionDegrees)
        ? FMath::Clamp(Config->LightHitReactionDegrees, 0.f, 12.f) : 8.f;
    if (Degrees <= SMALL_NUMBER) { ClearLightHitReaction(); return; }
    LightHitDuration = Config && FMath::IsFinite(Config->LightHitReactionSeconds)
        ? FMath::Clamp(Config->LightHitReactionSeconds, .08f, .4f) : .24f;
    LightHitPeakRadians = FMath::DegreesToRadians(Degrees);
    // Keep one rotation budget. A hit arriving during the pulse starts from its
    // current pose instead of adding another impulse or snapping back to zero.
    const float PreviousAngle = static_cast<float>(FQuat::Identity.AngularDistance(PreviousRotation));
    LightHitInitialRotation = PreviousAngle > LightHitPeakRadians
        ? FQuat::Slerp(FQuat::Identity, PreviousRotation, LightHitPeakRadians / PreviousAngle) : PreviousRotation;
    FVector Away = Source ? (GetActorLocation() - Source->GetActorLocation()).GetSafeNormal2D() : GetActorForwardVector();
    if (Away.IsNearlyZero()) Away = GetActorForwardVector();
    LightHitAway = GetActorQuat().UnrotateVector(Away);
    FVector Axis = GetActorQuat().UnrotateVector(FVector::CrossProduct(FVector::UpVector, Away));
    Axis = (Axis + FVector::UpVector * (.15f * TwistSign)).GetSafeNormal();
    LightHitTargetRotation = FQuat(Axis, LightHitPeakRadians);
    LightHitStartedAt = GetWeaponPresentationTime();
    ++LightHitReactionCount;
}
FVector ASamuraiEnemyCharacter::SampleLightHitBodyOffset() const
{
    if (!GetWorld() || !Config || !Config->bFullBodyLightHitReaction || IsDead() || AirborneReaction->IsAirborne()
        || LightHitStartedAt < 0. || LightHitPeakRadians <= SMALL_NUMBER) return FVector::ZeroVector;
    const float T = static_cast<float>((GetWeaponPresentationTime() - LightHitStartedAt) / LightHitDuration);
    if (T <= 0.f || T >= 1.f) return FVector::ZeroVector;
    const float Distance = FMath::IsFinite(Config->LightHitBodyTranslation) ? FMath::Clamp(Config->LightHitBodyTranslation,0.f,5.f) : 2.5f;
    // One damped whole-pose recoil. Zero at both boundaries; no capsule motion,
    // no extra displacement accumulated by successive sword contacts.
    return LightHitAway * Distance * FMath::Sin(T * 4.f * PI) * FMath::Square(1.f - T);
}
void ASamuraiEnemyCharacter::ClearTapParryKnockback()
{
    if (TapParryPose.IsValid() && GetMesh()->GetAnimInstance())
        if (const FAnimMontageInstance* Instance = GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(TapParryPose.Get()))
            if (Instance->GetInstanceID() == TapParryPoseInstance)
                GetMesh()->GetAnimInstance()->Montage_Stop(.08f, TapParryPose.Get());
    TapParryPose.Reset(); TapParryPoseInstance = INDEX_NONE;
    bTapParryParalyzed = bTapParryStandingUp = false;
    bTapParryKnockbackActive = bTapParryLanding = false;
    TapParryStandUpAt = -1.;
    if (TapParryRootMotionID)
        GetCharacterMovement()->RemoveRootMotionSourceByID(TapParryRootMotionID);
    TapParryRootMotionID = 0;
    TapParryRecoverUntil = 0.;
}
float ASamuraiEnemyCharacter::GetTapParryReactionDuration(const USamuraiEnemyMove* Move) const
{
    return Config ? FMath::Clamp(Config->TapParryKnockbackDuration,.2f,1.2f)
        + FMath::Clamp(Config->TapParryRecoverySeconds,.15f,1.5f) : 1.06f;
}
void ASamuraiEnemyCharacter::PlayTapParryPose(UAnimMontage* Montage)
{
    UAnimInstance* Anim = GetMesh()->GetAnimInstance();
    if (!Anim || !Montage) return;
    if (TapParryPose.IsValid()) Anim->Montage_Stop(.12f, TapParryPose.Get());
    if (Anim->Montage_Play(Montage, 1.f, EMontagePlayReturnType::MontageLength, 0.f, false) <= 0.f) return;
    TapParryPose = Montage;
    const FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(Montage);
    TapParryPoseInstance = Instance ? Instance->GetInstanceID() : INDEX_NONE;
}
void ASamuraiEnemyCharacter::TickTapParryPose()
{
    if (!bTapParryKnockbackActive) return;
    LastTapParryTravel = FMath::Max(LastTapParryTravel,static_cast<float>(FVector::Dist2D(GetActorLocation(),LastTapParryOrigin)));
    LastTapParryHeight = FMath::Max(LastTapParryHeight,static_cast<float>(GetActorLocation().Z-LastTapParryOrigin.Z));
    const double Now = GetWorld()->GetTimeSeconds();
    if (!bTapParryLanding)
    {
        // A wall/step can stop the launch early. Only the real floor contact
        // starts landing; time passing in mid-air never grants locomotion.
        if (GetCharacterMovement()->IsMovingOnGround()) BeginTapParryLanding();
        else if (TapParryPose.IsValid() && GetMesh()->GetAnimInstance())
        {
            FAnimMontageInstance* Instance=GetMesh()->GetAnimInstance()->GetActiveInstanceForMontage(TapParryPose.Get());
            if (Instance && Instance->GetInstanceID()==TapParryPoseInstance
                && Instance->GetPosition()>=TapParryPose->GetPlayLength()-.025f) Instance->Pause();
        }
    }
    if (bTapParryLanding && Now>=TapParryRecoverUntil) ClearTapParryKnockback();
}
void ASamuraiEnemyCharacter::Landed(const FHitResult& Hit)
{
    Super::Landed(Hit);
    if (bJustFinisherLaunchActive && !IsDead() && !AirborneReaction->IsAirborne()) BeginJustFinisherLanding();
    if (bTapParryKnockbackActive && !IsDead() && !AirborneReaction->IsAirborne()) BeginTapParryLanding();
}
void ASamuraiEnemyCharacter::BeginTapParryLanding()
{
    if (!bTapParryKnockbackActive || bTapParryLanding) return;
    bTapParryLanding = true;
    if (TapParryRootMotionID) GetCharacterMovement()->RemoveRootMotionSourceByID(TapParryRootMotionID);
    TapParryRootMotionID = 0;
    GetCharacterMovement()->Velocity.X = GetCharacterMovement()->Velocity.Y = 0.f;
    const float Recovery=Config ? FMath::Clamp(Config->TapParryRecoverySeconds,.15f,1.5f) : .5f;
    TapParryRecoverUntil = GetWorld()->GetTimeSeconds()+Recovery;
    StateElapsed = 0.f; StateDuration = Recovery;
    PlayTapParryPose(Config ? Config->TapParryLandingMontage.Get() : nullptr);
}
void ASamuraiEnemyCharacter::ReceiveTapParry(AActor* Defender, const USamuraiEnemyMove* DeflectedMove)
{
    if (!HasAuthority() || IsDead() || !IsValid(Defender) || AirborneReaction->IsAirborne()) return;
    ClearJustFinisherLaunch();
    ClearJustFinisherStun();
    AttackRecoveryUntil = -1.;
    ClearLightHitReaction();
    ClearTapParryKnockback();
    Attacks->CancelAttack();
    if (AAIController* AI = Cast<AAIController>(GetController())) AI->StopMovement();
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    Movement->StopMovementImmediately();
    SetState(ESamuraiEnemyState::Stagger); StateElapsed = 0.f;
    const float Duration = Config && FMath::IsFinite(Config->TapParryKnockbackDuration)
        ? FMath::Clamp(Config->TapParryKnockbackDuration,.2f,1.2f) : .56f;
    StateDuration = GetTapParryReactionDuration();
    // The hit arrives before this actor's PostPhysics tick. An absolute deadline
    // avoids charging that already elapsed frame against the new recoil.
    TapParryRecoverUntil = GetWorld()->GetTimeSeconds()+StateDuration;
    bTapParryKnockbackActive = true;
    ++TapParryKnockbackCount;
    LastTapParryOrigin = GetActorLocation(); LastTapParryTravel = LastTapParryHeight = 0.f;
    PlayTapParryPose(Config ? Config->TapParryReaction.Get() : nullptr);
    const float Distance = Config && FMath::IsFinite(Config->TapParryKnockbackDistance)
        ? FMath::Clamp(Config->TapParryKnockbackDistance,0.f,600.f) : 260.f;
    FVector Away = (GetActorLocation()-Defender->GetActorLocation()).GetSafeNormal2D();
    if (Away.IsNearlyZero()) Away=-GetActorForwardVector();
    // The backward pose faces the defender while displacement goes away.
    SetActorRotation((-Away).Rotation());
    if ((Movement->IsMovingOnGround() || Movement->IsFalling()) && Distance > 0.f && !Away.IsNearlyZero())
    {
        // CMC sweeps both the horizontal launch and its shallow arc. The pose is
        // rootless, so no untracked mesh displacement can offset focus/HUD.
        TSharedPtr<FRootMotionSource_JumpForce> Recoil = MakeShared<FRootMotionSource_JumpForce>();
        Recoil->InstanceName = TEXT("SamuraiTapParry");
        Recoil->Priority = 600;
        Recoil->AccumulateMode = ERootMotionAccumulateMode::Override;
        // This is a distance-bounded recoil, not a sustained velocity. Include
        // the fractional final tick so low frame rates do not add a full step.
        Recoil->Settings.UnSetFlag(ERootMotionSourceSettingsFlags::DisablePartialEndTick);
        Recoil->Duration = Duration;
        Recoil->Distance = Distance;
        Recoil->Height = Config && FMath::IsFinite(Config->TapParryKnockbackHeight)
            ? FMath::Clamp(Config->TapParryKnockbackHeight,0.f,150.f) : 48.f;
        Recoil->Rotation = Away.Rotation();
        Recoil->bDisableTimeout = false;
        Recoil->FinishVelocityParams.Mode = ERootMotionFinishVelocityMode::ClampVelocity;
        Recoil->FinishVelocityParams.ClampVelocity = 0.f;
        Movement->SetMovementMode(MOVE_Falling);
        TapParryRootMotionID = Movement->ApplyRootMotionSource(Recoil);
    }
    else BeginTapParryLanding();
}
void ASamuraiEnemyCharacter::EndComboDeflection(const USamuraiEnemyMove* Move)
{
    ClearTapParryKnockback();
    if (Move && Move->ComboDeflectionMontage && GetMesh()->GetAnimInstance())
        GetMesh()->GetAnimInstance()->Montage_Stop(.06f, Move->ComboDeflectionMontage);
}
void ASamuraiEnemyCharacter::HealthChanged(const FOnAttributeChangeData& Change)
{
    if (bInitializingHealth || IsDead()) return;
    if (Change.NewValue <= 0.f) { Die(); return; }
    if (Change.NewValue >= Change.OldValue) return;
    AActor* Source = Change.GEModData ? Change.GEModData->EffectSpec.GetContext().GetOriginalInstigator() : nullptr;
    const USamuraiCombatComponent* SourceCombat = Source ? Source->FindComponentByClass<USamuraiCombatComponent>() : nullptr;
    const bool bLightHit = SourceCombat && SamuraiCombat::IsLight(SourceCombat->GetCurrentAction())
        && Change.GEModData->EffectSpec.GetContext().GetSourceObject() == SourceCombat;
    if (bLightHit) LastLightHitVelocityBefore = GetCharacterMovement()->Velocity;
    if (ASamuraiEnemyAIController* AI = Cast<ASamuraiEnemyAIController>(GetController())) AI->NotifyDamaged(Source, !bLightHit);
    // Subsequent damage cannot shorten the earned stun or replace its pose.
    // Death above and explicit parry/airborne transitions still take priority.
    if (bJustStunned || bJustFinisherLaunchActive) return;
    if (bLightHit)
    {
        // A normal combo may bend the upper body, but owns none of the boss's
        // action, movement, root-motion or stagger state. Even anticipation and
        // recovery continue on the same montage instance and timeline.
        TriggerLightHitReaction(Source, SourceCombat->GetCurrentAction() == ESamuraiActionId::Light2 ? -1.f : 1.f);
        LastLightHitVelocityAfter = GetCharacterMovement()->Velocity;
        return;
    }
    // A follow-up can damage the retreating target without replacing its
    // swept launch with generic hit stun. Death/precision still take ownership.
    if (bTapParryKnockbackActive) return;
    ClearLightHitReaction();
    // Other damaging actions retain their existing stagger policy.
    const USamuraiEnemyMove* Move = Attacks->GetCurrentMove();
    if (!Attacks->IsAttacking() || Attacks->HasPassedLastHitWindow()
        || (Move && Attacks->GetSourceTime() < Move->TrackingEndTime)) Stagger(false);
}
void ASamuraiEnemyCharacter::Die()
{
    ClearJustFinisherLaunch();
    EndWeaponHitPause();
    AttackRecoveryUntil = -1.;
    ClearJustFinisherStun();
    ClearLightHitReaction();
    ClearTapParryKnockback();
    SetState(ESamuraiEnemyState::Dead);
    ASC->SetLooseGameplayTagCount(SamuraiTags::Dead, 1);
    Tags.Remove(TEXT("SamuraiFocusTarget"));
    bAIEnabled = false;
    Attacks->CancelAttack(ESamuraiEnemyAttackEndReason::OwnerUnavailable);
    if (ASamuraiEnemyAIController* AI = Cast<ASamuraiEnemyAIController>(GetController())) AI->StopEnemyLogic();
    ASC->CancelAllAbilities();
    AirborneReaction->HandleOwnerDeath();
    if (!AirborneReaction->IsAirborne()) GetCharacterMovement()->StopMovementImmediately();
    // Keep world collision so a corpse can finish a real swept fall; cease blocking living pawns.
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
    PlayReaction(Config ? Config->DeathMontage : nullptr);
    if (ASamuraiGameMode* Mode=GetWorld()->GetAuthGameMode<ASamuraiGameMode>()) Mode->NotifyCombatDeath(this);
}
void ASamuraiEnemyCharacter::SetAIEnabled(bool bEnabled)
{
    bAIEnabled = bEnabled && !IsDead();
    if (!bAIEnabled)
    {
        ClearJustFinisherLaunch();
        AttackRecoveryUntil = -1.;
        ClearJustFinisherStun();
        ClearLightHitReaction();
        ClearTapParryKnockback();
        Attacks->CancelAttack();
        if (AAIController* AI = Cast<AAIController>(GetController())) AI->StopMovement();
        if (!IsDead() && !AirborneReaction->IsAirborne()) SetState(ESamuraiEnemyState::Idle);
    }
}
void ASamuraiEnemyCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!HasAuthority() || IsDead() || bWeaponHitPaused) return;
    TickJustFinisherLaunch();
    TickTapParryPose();
    StateElapsed += DeltaSeconds;
    if (AirborneReaction->IsAirborne())
    {
        ClearJustFinisherLaunch();
        AttackRecoveryUntil = -1.;
        ClearJustFinisherStun();
        ClearLightHitReaction();
        ClearTapParryKnockback();
        if (State != ESamuraiEnemyState::Airborne)
        {
            Attacks->CancelAttack();
            if (AAIController* AI = Cast<AAIController>(GetController())) AI->StopMovement();
            SetState(ESamuraiEnemyState::Airborne);
            PlayReaction(Config ? Config->ParryReaction : nullptr);
        }
        return;
    }
    if (State == ESamuraiEnemyState::Airborne) { Recover(Config ? Config->LandingRecoverySeconds : .8f); return; }
    if (Attacks->ParriedCount > LastHandledParry)
    {
        LastHandledParry = Attacks->ParriedCount;
        Stagger(true);
        return;
    }
    if (State == ESamuraiEnemyState::Attack)
    {
        if (!Attacks->IsAttacking())
        {
            // A natural montage END (not blend-out start) owns this boundary.
            // Aborted moves never receive the normal move's recovery/follow-up.
            const bool bCompleted = Attacks->LastEndedAttackSerial == OwnedAttackSerial
                && Attacks->LastEndReason == ESamuraiEnemyAttackEndReason::Completed;
            const USamuraiEnemyMove* CompletedMove = bCompleted ? Attacks->LastEndedMove.Get() : nullptr;
            const float Extra = CompletedMove && FMath::IsFinite(CompletedMove->PostAttackRecoverySeconds)
                ? FMath::Clamp(CompletedMove->PostAttackRecoverySeconds, 0.f, 2.f) : 0.f;
            const float LegacyExtra = bCompleted && Config && FMath::IsFinite(Config->BetweenAttacks)
                ? FMath::Max(0.f, Config->BetweenAttacks) : 0.f;
            if (Extra + LegacyExtra > KINDA_SMALL_NUMBER)
            {
                Recover(Extra + LegacyExtra);
                AttackRecoveryUntil = GetWorld()->GetTimeSeconds() + StateDuration;
            }
            else SetState(ESamuraiEnemyState::Idle); // Controller chooses the next tactic.
        }
        else if (const USamuraiEnemyMove* Move = Attacks->GetCurrentMove())
            if (!Attacks->IsComboDeflecting() && Attacks->GetSourceTime() < Move->TrackingEndTime)
                if (AAIController* AI = Cast<AAIController>(GetController()))
                    if (AttackTarget.IsValid() && AI->LineOfSightTo(AttackTarget.Get())) FaceTarget(AttackTarget.Get(), DeltaSeconds);
    }
    else if ((State == ESamuraiEnemyState::Recover || State == ESamuraiEnemyState::Stagger) && StateElapsed >= StateDuration
        && !bTapParryKnockbackActive && !bJustFinisherLaunchActive
        && (!bJustStunned || GetWorld()->GetTimeSeconds() >= JustStunUntil)
        && GetWorld()->GetTimeSeconds() >= TapParryRecoverUntil && GetWorld()->GetTimeSeconds() >= AttackRecoveryUntil)
    {
        ClearTapParryKnockback();
        if (Config && GetMesh()->GetAnimInstance())
        {
            if (Config->HitReaction) GetMesh()->GetAnimInstance()->Montage_Stop(.12f, Config->HitReaction);
            if (Config->TapParryReaction) GetMesh()->GetAnimInstance()->Montage_Stop(.08f, Config->TapParryReaction);
            if (Config->ParryReaction) GetMesh()->GetAnimInstance()->Montage_Stop(.12f, Config->ParryReaction);
        }
        AttackRecoveryUntil = -1.;
        SetState(ESamuraiEnemyState::Idle); // Release physical control; AI re-evaluates the current situation.
    }
}
void ASamuraiEnemyCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
    ClearJustFinisherLaunch();
    EndWeaponHitPause();
    ClearJustFinisherStun();
    ClearLightHitReaction();
    ClearTapParryKnockback();
    if (ASC) ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute()).Remove(HealthDelegate);
    if (Attacks) Attacks->CancelAttack();
    Super::EndPlay(Reason);
}

