#include "SamuraiTrainingTarget.h"

#include "SamuraiCombatAttributeSet.h"
#include "SamuraiAirborneReactionComponent.h"
#include "SamuraiCombatTags.h"
#include "SamuraiDamageEffect.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameplayEffectTypes.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"

ASamuraiTrainingTarget::ASamuraiTrainingTarget()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
    ASC = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
    CombatAttributes = CreateDefaultSubobject<USamuraiCombatAttributeSet>(TEXT("CombatAttributes"));
    AirborneReaction = CreateDefaultSubobject<USamuraiAirborneReactionComponent>(TEXT("AirborneReaction"));

    HitCapsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("HitCapsule"));
    HitCapsule->SetupAttachment(SceneRoot);
    HitCapsule->SetRelativeLocation(FVector(0.f, 0.f, 80.f));
    HitCapsule->InitCapsuleSize(32.5f, 80.f);
    HitCapsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    HitCapsule->SetCollisionObjectType(ECC_WorldDynamic);
    HitCapsule->SetCollisionResponseToAllChannels(ECR_Ignore);
    HitCapsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    HitCapsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    HitCapsule->SetGenerateOverlapEvents(false);
    HitCapsule->SetCanEverAffectNavigation(false);
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ASamuraiTrainingTarget::BeginPlay()
{
    Super::BeginPlay();
    ASC->AddAttributeSetSubobject(CombatAttributes.Get());
    ASC->InitAbilityActorInfo(this, this);
    DeadTag = FGameplayTag::RequestGameplayTag(FName(TEXT("State.Dead")), false);
    bInitialMarkerVisibility = Marker->IsVisible();
    HealthChangedHandle = ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute())
        .AddUObject(this, &ASamuraiTrainingTarget::OnHealthChanged);
    ResetTarget();
}

UAbilitySystemComponent* ASamuraiTrainingTarget::GetAbilitySystemComponent() const
{
    return ASC;
}

float ASamuraiTrainingTarget::GetHealth() const
{
    return CombatAttributes ? CombatAttributes->GetHealth() : 0.f;
}

float ASamuraiTrainingTarget::GetMaxHealth() const
{
    return CombatAttributes ? CombatAttributes->GetMaxHealth() : 0.f;
}

void ASamuraiTrainingTarget::ResetTarget()
{
    if (!ASC || !CombatAttributes) { return; }
    SetGuardPracticeEnabled(false);
    bResetting = true;
    ASC->CancelAllAbilities();
    if (DeadTag.IsValid()) { ASC->SetLooseGameplayTagCount(DeadTag, 0); }
    const float RestoredHealth = FMath::Max(StartingHealth, 1.f);
    ASC->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetMaxHealthAttribute(), RestoredHealth);
    ASC->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetHealthAttribute(), RestoredHealth);
    bIsDead = false;
    bCanFocus = true;
    HitCapsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Marker->SetVisibility(bInitialMarkerVisibility);
    if (AirborneReaction) AirborneReaction->ResetToGround();
    bResetting = false;
}

void ASamuraiTrainingTarget::SetGuardPracticeEnabled(bool bEnabled)
{
    bGuardPracticeEnabled = bEnabled && !bIsDead && HasAuthority();
    PracticeAttackPhase = !bGuardPracticeEnabled ? ESamuraiPracticeAttackPhase::Disabled
        : AirborneReaction && AirborneReaction->IsAirborne() ? ESamuraiPracticeAttackPhase::Suspended : ESamuraiPracticeAttackPhase::Waiting;
    PracticePhaseElapsed = 0.f;
    PracticeHitActors.Reset();
    SetActorTickEnabled(bGuardPracticeEnabled);
}

void ASamuraiTrainingTarget::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!bGuardPracticeEnabled || bIsDead || !HasAuthority()) { return; }
    if (AirborneReaction && AirborneReaction->IsAirborne())
    {
        // Keep the user's enable switch, but discard any partly telegraphed
        // strike. Landing starts a fresh warning instead of an immediate hit.
        PracticeAttackPhase = ESamuraiPracticeAttackPhase::Suspended;
        PracticePhaseElapsed = 0.f;
        PracticeHitActors.Reset();
        return;
    }
    if (PracticeAttackPhase == ESamuraiPracticeAttackPhase::Suspended)
    {
        PracticeAttackPhase = ESamuraiPracticeAttackPhase::Waiting;
        PracticePhaseElapsed = 0.f;
    }
    PracticePhaseElapsed += FMath::Max(0.f, DeltaSeconds);
    const float Windup = FMath::Max(.2f, PracticeWindupSeconds);
    const float Active = FMath::Max(.03f, PracticeActiveSeconds);
    if (PracticeAttackPhase == ESamuraiPracticeAttackPhase::Waiting)
    {
        APawn* Player = UGameplayStatics::GetPlayerPawn(this, 0);
        UAbilitySystemComponent* PlayerASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Player);
        if (Player && PlayerASC && PlayerASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) > 0.f
            && FVector::Dist2D(Player->GetActorLocation(), GetActorLocation()) <= PracticeAttackRange)
        {
            // Telegraph and strike share one committed direction; walking aside
            // during the warning can evade it without a gameplay invincibility tag.
            PracticeAttackDirection = (Player->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
            if (PracticeAttackDirection.IsNearlyZero()) { PracticeAttackDirection = GetActorForwardVector(); }
            PracticeHitActors.Reset();
            ++PracticeAttackSerial;
            PracticeAttackPhase = ESamuraiPracticeAttackPhase::Windup;
            PracticePhaseElapsed = 0.f;
        }
    }
    if (PracticeAttackPhase == ESamuraiPracticeAttackPhase::Windup && PracticePhaseElapsed >= Windup)
    {
        PracticePhaseElapsed -= Windup;
        PracticeAttackPhase = ESamuraiPracticeAttackPhase::Active;
    }
    if (PracticeAttackPhase == ESamuraiPracticeAttackPhase::Active)
    {
        // Sweep before advancing even when a hitch spans the complete active
        // interval, so the demonstration does not silently lose its only attack.
        SweepPracticeAttack();
        if (PracticeAttackPhase == ESamuraiPracticeAttackPhase::Active && PracticePhaseElapsed >= Active)
        {
            PracticePhaseElapsed -= Active;
            PracticeAttackPhase = ESamuraiPracticeAttackPhase::Cooldown;
        }
    }
    const float Cooldown = FMath::Max(.1f, PracticeAttackInterval - Windup - Active);
    if (PracticeAttackPhase == ESamuraiPracticeAttackPhase::Cooldown && PracticePhaseElapsed >= Cooldown)
    {
        PracticePhaseElapsed = 0.f;
        PracticeAttackPhase = ESamuraiPracticeAttackPhase::Waiting;
    }
    if (bGuardPracticeEnabled) { DrawPracticeTelegraph(); }
}

void ASamuraiTrainingTarget::SweepPracticeAttack()
{
    if (!GetWorld() || !ASC || PracticeDamage <= 0.f || !FMath::IsFinite(PracticeDamage)) { return; }
    const FVector Origin = GetActorLocation() + FVector(0.f, 0.f, 105.f);
    const FVector End = Origin + PracticeAttackDirection * FMath::Max(100.f, PracticeAttackRange);
    FHitResult Hit;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiGuardPractice), false, this);
    // Visibility is blocked by the player's capsule and by world geometry. A
    // single sweep returns the nearest blocker, so walls cannot be bypassed.
    if (!GetWorld()->SweepSingleByChannel(Hit, Origin, End, FQuat::Identity, ECC_Visibility,
        FCollisionShape::MakeSphere(22.f), Query)) { return; }
    APawn* Player = Cast<APawn>(Hit.GetActor());
    if (!Player || !Player->IsPlayerControlled() || PracticeHitActors.Contains(Player)) { return; }
    UAbilitySystemComponent* VictimASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Player);
    if (!VictimASC || VictimASC->GetNumericAttribute(USamuraiCombatAttributeSet::GetHealthAttribute()) <= 0.f) { return; }
    PracticeHitActors.Add(Player); // Before the effect: parry callbacks may re-enter combat.
    FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
    Context.AddSourceObject(this);
    Context.AddInstigator(this, this);
    Context.AddHitResult(Hit, true);
    FGameplayEffectSpecHandle Spec = ASC->MakeOutgoingSpec(USamuraiDamageEffect::StaticClass(), 1.f, Context);
    if (Spec.IsValid())
    {
        // Defensive outcomes belong to the receiving AttributeSet. Sending the
        // real attack amount is necessary for guard/parry impact callbacks.
        Spec.Data->SetSetByCallerMagnitude(SamuraiTags::DamageAmount, -PracticeDamage);
        ASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(), VictimASC);
    }
}

void ASamuraiTrainingTarget::DrawPracticeTelegraph() const
{
#if ENABLE_DRAW_DEBUG
    if (!GetWorld()) { return; }
    const FVector Origin = GetActorLocation() + FVector(0.f, 0.f, 105.f);
    const bool bWindup = PracticeAttackPhase == ESamuraiPracticeAttackPhase::Windup;
    const bool bActive = PracticeAttackPhase == ESamuraiPracticeAttackPhase::Active;
    const FColor Color = bActive ? FColor(255, 65, 30) : bWindup ? FColor(255, 170, 20) : FColor(75, 190, 200);
    DrawDebugSphere(GetWorld(), GetActorLocation() + FVector(0.f, 0.f, 195.f), 13.f, 12, Color, false, 0.f, 0, 3.f);
    if (bWindup || bActive)
    {
        const float Progress = FMath::Clamp(PracticePhaseElapsed / FMath::Max(.2f, PracticeWindupSeconds), 0.f, 1.f);
        DrawDebugDirectionalArrow(GetWorld(), Origin, Origin + PracticeAttackDirection * PracticeAttackRange,
            34.f, Color, false, 0.f, 0, bActive ? 10.f : 3.f + Progress * 5.f);
        DrawDebugCircle(GetWorld(), GetActorLocation() + FVector(0.f, 0.f, 4.f), 42.f + Progress * 20.f,
            32, Color, false, 0.f, 0, 3.f, FVector::ForwardVector, FVector::RightVector, false);
    }
#endif
}

void ASamuraiTrainingTarget::OnHealthChanged(const FOnAttributeChangeData& Change)
{
    if (!bResetting && !bIsDead && Change.NewValue <= 0.f) { HandleDeath(); }
}

void ASamuraiTrainingTarget::HandleDeath()
{
    // Set state before cancelling abilities: their end callbacks can also change attributes.
    bIsDead = true;
    if (AirborneReaction) AirborneReaction->HandleOwnerDeath();
    SetGuardPracticeEnabled(false);
    bCanFocus = false;
    HitCapsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Marker->SetVisibility(false);
    if (DeadTag.IsValid()) { ASC->SetLooseGameplayTagCount(DeadTag, 1); }
    ASC->CancelAllAbilities();
    // Keep the body and ASC alive, so gameplay/debugging can inspect the final health.
}

void ASamuraiTrainingTarget::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    SetGuardPracticeEnabled(false);
    if (ASC)
    {
        ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute()).Remove(HealthChangedHandle);
        ASC->CancelAllAbilities();
    }
    Super::EndPlay(EndPlayReason);
}
