#include "SamuraiCameraComponent.h"

#include "SamuraiFocusTarget.h"
#include "SamuraiCharacter.h"
#include "Combat/SamuraiCombatComponent.h"
#include "Combat/SamuraiCombatAttributeSet.h"
#include "Combat/SamuraiGameplayAbility.h"
#include "Animation/AnimMontage.h"
#include "Components/StaticMeshComponent.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/MeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

USamuraiCameraComponent::USamuraiCameraComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    bUsePawnControlRotation = false;
    bLockToHmd = false;
    bOverrideAspectRatioAxisConstraint = true;
    AspectRatioAxisConstraint = EAspectRatioAxisConstraint::AspectRatio_MaintainXFOV;
    bConstrainAspectRatio = false;
    FieldOfView = BaseFOV;
    PostProcessSettings.bOverride_MotionBlurAmount = true;
    PostProcessSettings.MotionBlurAmount = 0.f;
    PostProcessBlendWeight = 1.f;
}

float USamuraiCameraComponent::HalfLifeAlpha(float DeltaTime, float HalfLife)
{
    return DeltaTime <= 0.f ? 0.f : (HalfLife <= KINDA_SMALL_NUMBER ? 1.f : 1.f - FMath::Exp2(-DeltaTime / HalfLife));
}

float USamuraiCameraComponent::EllipseRadius(float AlongDot, float AcrossDot, float AlongRadius, float AcrossRadius)
{
    AlongRadius = FMath::Max(AlongRadius, 1.f);
    AcrossRadius = FMath::Max(AcrossRadius, 1.f);
    const float Denominator = FMath::Square(AlongDot / AlongRadius) + FMath::Square(AcrossDot / AcrossRadius);
    return Denominator > SMALL_NUMBER ? FMath::InvSqrt(Denominator) : FMath::Min(AlongRadius, AcrossRadius);
}

float USamuraiCameraComponent::RecoverArmLength(float Current, float SafeLength, float DeltaTime, float HalfLife)
{
    SafeLength = FMath::Max(0.f, SafeLength);
    return Current > SafeLength ? SafeLength : FMath::Lerp(Current, SafeLength, HalfLifeAlpha(DeltaTime, HalfLife));
}

bool USamuraiCameraComponent::ShouldHideCharacter(bool bCurrentlyHidden, float BodyDistance, float HideDistance, float RestoreDistance)
{
    const float Enter = FMath::Max(0.f, HideDistance);
    const float Exit = FMath::Max(Enter, RestoreDistance);
    return bCurrentlyHidden ? BodyDistance < Exit : BodyDistance < Enter;
}

float USamuraiCameraComponent::StepFocusYaw(float CurrentYaw, float TargetYaw, float DeltaTime, float HalfLife, float MaxDegreesPerSecond)
{
    if (!FMath::IsFinite(CurrentYaw)) { CurrentYaw = 0.f; }
    if (!FMath::IsFinite(TargetYaw) || DeltaTime <= 0.f || MaxDegreesPerSecond <= 0.f) { return FRotator::NormalizeAxis(CurrentYaw); }
    float Error = FMath::FindDeltaAngleDegrees(CurrentYaw, TargetYaw);
    // Exactly opposite headings have two equally short paths. Pick one deterministically.
    if (FMath::IsNearlyEqual(FMath::Abs(Error), 180.f, 0.001f)) { Error = 180.f; }
    const float Magnitude = FMath::Abs(Error);
    if (Magnitude <= KINDA_SMALL_NUMBER) { return FRotator::NormalizeAxis(TargetYaw); }
    float RemainingError = 0.f;
    if (HalfLife <= KINDA_SMALL_NUMBER)
    {
        RemainingError = FMath::Max(0.f, Magnitude - MaxDegreesPerSecond * DeltaTime);
    }
    else
    {
        // Exact integration for a fixed target: constant angular speed outside the threshold,
        // then exponential settling. This also handles a frame crossing the two regimes.
        const float Lambda = 0.69314718056f / HalfLife;
        const float RateThreshold = MaxDegreesPerSecond / Lambda;
        if (Magnitude > RateThreshold)
        {
            const float TimeAtMaximumRate = (Magnitude - RateThreshold) / MaxDegreesPerSecond;
            RemainingError = DeltaTime <= TimeAtMaximumRate
                ? Magnitude - MaxDegreesPerSecond * DeltaTime
                : RateThreshold * FMath::Exp(-Lambda * (DeltaTime - TimeAtMaximumRate));
        }
        else
        {
            RemainingError = Magnitude * FMath::Exp(-Lambda * DeltaTime);
        }
    }
    return FRotator::NormalizeAxis(CurrentYaw + FMath::Sign(Error) * (Magnitude - RemainingError));
}

float USamuraiCameraComponent::ComputeFocusPitch(float InDefaultPitch, float HeightDifference, float PlanarDistance, float Influence, float MinimumPitch, float MaximumPitch)
{
    const float Elevation = FMath::RadiansToDegrees(FMath::Atan2(HeightDifference, FMath::Max(100.f, PlanarDistance)));
    return FMath::Clamp(InDefaultPitch + Elevation * FMath::Clamp(Influence, 0.f, 1.f),
        FMath::Min(MinimumPitch, MaximumPitch), FMath::Max(MinimumPitch, MaximumPitch));
}

void USamuraiCameraComponent::RestoreCharacterVisibility()
{
    for (const FMeshVisibilityState& State : HiddenMeshes)
    {
        if (UMeshComponent* Mesh = State.Mesh.Get())
        {
            Mesh->SetOwnerNoSee(State.bOriginalOwnerNoSee);
            Mesh->SetCastHiddenShadow(State.bOriginalCastHiddenShadow);
        }
    }
    HiddenMeshes.Reset();
    bCharacterHiddenForCamera = false;
}

void USamuraiCameraComponent::UpdateNearCameraVisibility(const FVector& FinalLocation)
{
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    if (!bHideCharacterWhenCameraClose || !Character || !Character->GetCapsuleComponent())
    {
        RestoreCharacterVisibility();
        return;
    }
    const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
    const FVector Centre = Capsule->GetComponentLocation();
    const FVector BodyAxis = Capsule->GetUpVector() * Capsule->GetScaledCapsuleHalfHeight();
    const FVector ClosestBodyPoint = FMath::ClosestPointOnSegment(FinalLocation, Centre - BodyAxis, Centre + BodyAxis);
    CameraBodyDistance = FVector::Distance(FinalLocation, ClosestBodyPoint);
    const bool bShouldHide = ShouldHideCharacter(bCharacterHiddenForCamera, CameraBodyDistance, CharacterHideDistance, CharacterRestoreDistance);
    if (bShouldHide && !bCharacterHiddenForCamera)
    {
        // Equipment such as the katana must fade with the body as well.
        TInlineComponentArray<UMeshComponent*> Meshes;
        GetOwner()->GetComponents(Meshes);
        for (UMeshComponent* Mesh : Meshes)
        {
            FMeshVisibilityState& State = HiddenMeshes.AddDefaulted_GetRef();
            State.Mesh = Mesh;
            State.bOriginalOwnerNoSee = Mesh->bOwnerNoSee;
            State.bOriginalCastHiddenShadow = Mesh->bCastHiddenShadow;
            Mesh->SetCastHiddenShadow(true);
            Mesh->SetOwnerNoSee(true);
        }
        bCharacterHiddenForCamera = !HiddenMeshes.IsEmpty();
    }
    else if (!bShouldHide && bCharacterHiddenForCamera)
    {
        RestoreCharacterVisibility();
    }
}

void USamuraiCameraComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    EndCombatPresentation(true);
    RestoreCharacterVisibility();
    Super::EndPlay(EndPlayReason);
}

void USamuraiCameraComponent::Deactivate()
{
    EndCombatPresentation(true);
    RestoreCharacterVisibility();
    Super::Deactivate();
}

void USamuraiCameraComponent::InitializeCamera()
{
    if (!GetOwner()) { return; }
    ViewYaw = GetOwner()->GetActorRotation().Yaw;
    if (const APawn* Pawn = Cast<APawn>(GetOwner()))
    {
        if (Pawn->GetController()) { ViewYaw = Pawn->GetControlRotation().Yaw; }
    }
    ViewPitch = DefaultPitch;
    FollowPivot = GetOwner()->GetActorLocation() + PivotOffset;
    LastOwnerLocation = GetOwner()->GetActorLocation();
    SmoothedFocusPoint = FollowPivot;
    CurrentArmLength = FollowDistance;
    CurrentFOV = BaseFOV;
    FocusDesiredYaw = ViewYaw;
    FocusDesiredPitch = DefaultPitch;
    CachedView.Rotation = FRotator(ViewPitch, ViewYaw, 0.f);
    CachedView.Location = FollowPivot - CachedView.Rotation.Vector() * FollowDistance;
    CachedView.FOV = BaseFOV;
    bInitialized = true;
}

void USamuraiCameraComponent::ResetCamera()
{
    EndCombatPresentation(true);
    RestoreCharacterVisibility();
    bInitialized = false;
    bRecentering = false;
    LastUpdatedFrame = MAX_uint64;
    SmoothedLead = FVector::ZeroVector;
    FocusBlend = 0.f;
    FocusTrackingWeight = 0.f;
    LastFocusManualInputTime = -100.f;
    bHasFocusBearing = false;
    bFocusDirectionFrozen = false;
    CircularOrbitWeight = 0.f;
    LandingDip = 0.f;
    FocusTarget.Reset();
    OccludedTime = 0.f;
}

float USamuraiCameraComponent::GetViewYaw() const
{
    return bInitialized ? ViewYaw : (GetOwner() ? GetOwner()->GetActorRotation().Yaw : 0.f);
}

void USamuraiCameraComponent::AddLookInput(FVector2D Degrees)
{
    if (Degrees.IsNearlyZero()) { return; }
    if (!bInitialized) { InitializeCamera(); }
    ViewYaw = FRotator::NormalizeAxis(ViewYaw + Degrees.X);
    ViewPitch = FMath::Clamp(ViewPitch + Degrees.Y, MinPitch, MaxPitch);
    LastManualInputTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
    LastFocusManualInputTime = LastManualInputTime;
    LastCombatManualInputRealTime = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.;
    FocusTrackingWeight = 0.f;
    bRecentering = false;
}

void USamuraiCameraComponent::Recenter()
{
    if (!bInitialized) { InitializeCamera(); }
    bRecentering = true;
    LastFocusManualInputTime = -BIG_NUMBER;
    FocusTrackingWeight = 1.f;
    CircularOrbitWeight = 1.f;
    const FVector Centre = FMath::Lerp(FollowPivot, SmoothedFocusPoint, FocusBlend * FocusCentreWeight);
    RecenterRadius = FMath::Clamp(FVector::Dist2D(CachedView.Location, Centre), FollowDistance, MaximumFocusCameraDistance);
}

FVector USamuraiCameraComponent::ResolveTargetPoint(const AActor* Target) const
{
    if (const ASamuraiFocusTarget* Marker = Cast<ASamuraiFocusTarget>(Target)) { return Marker->GetFocusPoint(); }
    if (Target)
    {
        FVector Origin, Extents;
        Target->GetActorBounds(false, Origin, Extents);
        return Origin + FVector(0.f, 0.f, FMath::Min(Extents.Z * 0.2f, 80.f));
    }
    return FollowPivot;
}

float USamuraiCameraComponent::TargetFramingRadius(const AActor* Target) const
{
    if (const ASamuraiFocusTarget* Marker = Cast<ASamuraiFocusTarget>(Target)) { return Marker->FramingRadius; }
    return 90.f;
}

FVector USamuraiCameraComponent::GetFocusPoint() const
{
    return ResolveTargetPoint(FocusTarget.Get());
}

bool USamuraiCameraComponent::IsCandidate(const AActor* Candidate) const
{
    if (!IsValid(Candidate) || Candidate == GetOwner() || Candidate->IsHidden()) { return false; }
    if (const ASamuraiFocusTarget* Marker = Cast<ASamuraiFocusTarget>(Candidate)) { return Marker->bCanFocus; }
    return Candidate->ActorHasTag(FocusTargetTag);
}

bool USamuraiCameraComponent::HasClearLine(const AActor* Candidate) const
{
    if (!GetWorld() || !GetOwner() || !Candidate) { return false; }
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SamuraiFocusVisibility), false, GetOwner());
    Params.AddIgnoredActor(Candidate);
    FHitResult Hit;
    return !GetWorld()->LineTraceSingleByChannel(Hit, GetOwner()->GetActorLocation() + PivotOffset,
        ResolveTargetPoint(Candidate), ECC_Visibility, Params);
}

AActor* USamuraiCameraComponent::FindBestTarget(float CycleDirection) const
{
    if (!GetWorld() || !GetOwner()) { return nullptr; }
    const FRotator ViewRotation(ViewPitch, GetViewYaw(), 0.f);
    const FVector Forward = ViewRotation.Vector();
    const FVector Right = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);
    const FVector Up = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Z);
    const FVector CameraOrigin = bInitialized ? CachedView.Location : GetOwner()->GetActorLocation() + PivotOffset - Forward * FollowDistance;
    const FVector CurrentDelta = ResolveTargetPoint(FocusTarget.Get()) - CameraOrigin;
    const float CurrentDepth = FMath::Max(1.f, FVector::DotProduct(CurrentDelta, Forward));
    const float CurrentX = FVector::DotProduct(CurrentDelta, Right) / CurrentDepth;
    const float CurrentY = FVector::DotProduct(CurrentDelta, Up) / CurrentDepth;
    float BestScore = BIG_NUMBER;
    AActor* Best = nullptr;

    // Candidate discovery only happens on a lock/switch command, never every frame.
    for (TActorIterator<AActor> It(GetWorld()); It; ++It)
    {
        AActor* Candidate = *It;
        if (!IsCandidate(Candidate) || Candidate == FocusTarget.Get()) { continue; }
        const float Distance = FVector::Distance(GetOwner()->GetActorLocation(), Candidate->GetActorLocation());
        if (Distance > AcquireRange) { continue; }
        const FVector Delta = ResolveTargetPoint(Candidate) - CameraOrigin;
        const float Depth = FVector::DotProduct(Delta, Forward);
        if (Depth <= 10.f) { continue; }
        const float ScreenX = FVector::DotProduct(Delta, Right) / Depth;
        const float ScreenY = FVector::DotProduct(Delta, Up) / Depth;
        if (FMath::Abs(ScreenX) > 1.15f || FMath::Abs(ScreenY) > 0.85f || !HasClearLine(Candidate)) { continue; }
        float Score = ScreenX * ScreenX + ScreenY * ScreenY * 0.6f + Distance / AcquireRange * 0.15f;
        if (!FMath::IsNearlyZero(CycleDirection) && FocusTarget.IsValid())
        {
            const float Horizontal = (ScreenX - CurrentX) * FMath::Sign(CycleDirection);
            if (Horizontal <= 0.025f) { continue; }
            Score = Horizontal + FMath::Abs(ScreenY - CurrentY) * 0.45f + Distance / AcquireRange * 0.1f;
        }
        if (Score < BestScore) { BestScore = Score; Best = Candidate; }
    }
    return Best;
}

void USamuraiCameraComponent::SetFocusTarget(AActor* Target)
{
    if (Target && !IsCandidate(Target)) { return; }
    AActor* PreviousTarget = FocusTarget.Get();
    if (Target == PreviousTarget && (Target || !bHasFocusBearing)) { return; }
    if (!bInitialized) { InitializeCamera(); }
    const bool bHadTarget = PreviousTarget != nullptr;
    FocusTarget = Target;
    OccludedTime = 0.f;
    LastFocusManualInputTime = -BIG_NUMBER;
    FocusTrackingWeight = 0.f;
    bRecentering = false;
    bHasFocusBearing = Target != nullptr;
    bFocusDirectionFrozen = false;
    if (Target && !bHadTarget)
    {
        SmoothedFocusPoint = ResolveTargetPoint(Target);
    }
    if (Target)
    {
        // Snapshot the new target's real bearing even inside the near zone. Holding the view yaw
        // here would prevent a newly acquired close target from ever being faced.
        const FVector TrackingDelta = ResolveTargetPoint(Target) - (GetOwner()->GetActorLocation() + PivotOffset);
        bFocusDirectionFrozen = TrackingDelta.Size2D() < FMath::Max(FocusNearDistance, FocusNearResumeDistance);
        FocusDesiredYaw = TrackingDelta.SizeSquared2D() > 1.f ? TrackingDelta.Rotation().Yaw : ViewYaw;
        StableFocusAxis = FRotator(0.f, FocusDesiredYaw, 0.f).Vector();
    }
}

void USamuraiCameraComponent::ToggleFocus()
{
    if (FocusTarget.IsValid()) { SetFocusTarget(nullptr); }
    else { SetFocusTarget(FindBestTarget(0.f)); }
}

void USamuraiCameraComponent::CycleFocus(float Direction)
{
    if (AActor* Next = FindBestTarget(Direction)) { SetFocusTarget(Next); }
}

void USamuraiCameraComponent::UpdateFocusValidity(float DeltaTime)
{
    AActor* Target = FocusTarget.Get();
    if (!Target)
    {
        if (bHasFocusBearing) { SetFocusTarget(nullptr); }
        return;
    }
    if (!IsCandidate(Target) || FVector::DistSquared(GetOwner()->GetActorLocation(), Target->GetActorLocation()) > FMath::Square(ReleaseRange))
    {
        SetFocusTarget(nullptr);
        return;
    }
    OccludedTime = HasClearLine(Target) ? 0.f : OccludedTime + DeltaTime;
    if (OccludedTime > OcclusionGrace) { SetFocusTarget(nullptr); }
}

void USamuraiCameraComponent::NotifyLanded(float ImpactSpeed)
{
    LandingDip = FMath::Max(LandingDip, FMath::GetMappedRangeValueClamped(FVector2D(350.f, 1000.f), FVector2D(0.f, MaximumLandingDip), FMath::Abs(ImpactSpeed)));
}

bool USamuraiCameraComponent::IsCombatPresentationActive() const
{
    return CombatCameraMode != ESamuraiCombatCameraMode::None || PrecisionDefenseWeight > .001f || CounterDashWeight > .001f
        || AerialCounterWeight > .001f || CombatImpulseStrength > .001f || SlamPushStartedRealTime >= 0.;
}

void USamuraiCameraComponent::BeginPrecisionDefense(AActor* Threat, float HoldSeconds)
{
    if (!bEnableCombatPresentation || !GetWorld() || !GetOwner()) { return; }
    CombatCameraMode = ESamuraiCombatCameraMode::PrecisionDefense;
    CombatThreat = IsValid(Threat) && Threat != GetOwner() ? Threat : nullptr;
    bCombatHadThreat = CombatThreat.IsValid();
    CombatStartedRealTime = GetWorld()->GetRealTimeSeconds();
    LastCombatUpdateRealTime = CombatStartedRealTime;
    CombatPresentationElapsed = 0.f;
    PrecisionHoldSeconds = FMath::Clamp(HoldSeconds, .06f, .6f);
    StartCombatImpulse(PrecisionImpactTranslation, PrecisionImpactRotation, .15f, false);
}

void USamuraiCameraComponent::BeginCounterDash(AActor* Threat)
{
    if (!bEnableCombatPresentation || !GetWorld() || !GetOwner()) { return; }
    CombatCameraMode = ESamuraiCombatCameraMode::CounterDash;
    CombatThreat = IsValid(Threat) && Threat != GetOwner() ? Threat : nullptr;
    bCombatHadThreat = CombatThreat.IsValid();
    CombatStartedRealTime = GetWorld()->GetRealTimeSeconds();
    LastCombatUpdateRealTime = CombatStartedRealTime;
    CombatPresentationElapsed = 0.f;
}

void USamuraiCameraComponent::BeginAerialCounter(AActor* Threat)
{
    if (!bEnableCombatPresentation || !GetWorld() || !GetOwner()) { return; }
    CombatCameraMode = ESamuraiCombatCameraMode::AerialCounter;
    AerialCameraStage = ESamuraiAerialCameraStage::Preparation;
    CombatThreat = IsValid(Threat) && Threat != GetOwner() ? Threat : nullptr;
    bCombatHadThreat = CombatThreat.IsValid();
    CombatStartedRealTime = GetWorld()->GetRealTimeSeconds();
    LastCombatUpdateRealTime = CombatStartedRealTime;
    CombatPresentationElapsed = 0.f;
    const ACharacter* Character = Cast<ACharacter>(GetOwner());
    const float HalfHeight = Character && Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
    AerialGroundZ = GetOwner()->GetActorLocation().Z - HalfHeight;
    const FVector EntryAxis = CombatThreat.IsValid()
        ? CombatThreat->GetActorLocation() - GetOwner()->GetActorLocation() : GetOwner()->GetActorForwardVector();
    AerialEntryAxisYaw = EntryAxis.SizeSquared2D() > 1.f ? EntryAxis.Rotation().Yaw : GetOwner()->GetActorRotation().Yaw;
    // Right-rear eye means a negative view-yaw offset. Keep this combat axis
    // throughout the shot instead of flipping it when the victim passes overhead.
    AerialOrbitSide = -1.f;
    AerialOrbitYawOffset = 0.f;
    AerialTimelineTime = 0.f;
    bAerialShotInitialized = false;
    AerialAimWeight = 0.f;
    AerialLaunchWeight = AerialDescentWeight = AerialPitchOffset = AerialYawOffset = 0.f;
    bAerialHasRisen = bAerialLaunchImpactPlayed = bAerialSlamImpactPlayed = false;
}

void USamuraiCameraComponent::NotifyCounterLaunch(AActor* Threat)
{
    if (CombatCameraMode != ESamuraiCombatCameraMode::AerialCounter || bAerialLaunchImpactPlayed) { return; }
    if (IsValid(Threat) && Threat != GetOwner()) { CombatThreat = Threat; bCombatHadThreat = true; }
    if (AerialCameraStage == ESamuraiAerialCameraStage::Preparation) { AerialCameraStage = ESamuraiAerialCameraStage::Airborne; }
    bAerialLaunchImpactPlayed = true;
    StartCombatImpulse(PrecisionImpactTranslation * .65f, PrecisionImpactRotation * .65f, .12f, false);
}

void USamuraiCameraComponent::NotifyCounterSlam(AActor* Threat)
{
    // Contact is independent of camera stage: a whiff can already be descending.
    // Only the first confirmed impact adds feedback; repeated hits cannot stack it.
    if (!bEnableCombatPresentation || !GetWorld() || !GetOwner()
        || CombatCameraMode != ESamuraiCombatCameraMode::AerialCounter || bAerialSlamImpactPlayed) { return; }
    if (IsValid(Threat) && Threat != GetOwner()) { CombatThreat = Threat; bCombatHadThreat = true; }
    AerialCameraStage = ESamuraiAerialCameraStage::Slam;
    bAerialSlamImpactPlayed = true;
    ++SlamFeedbackCount;
    StartCombatImpulse(SlamImpactTranslation, SlamImpactRotation, .16f, true);
    StartSlamPushIn();
}

void USamuraiCameraComponent::StartSlamPushIn()
{
    SlamPushStartedRealTime = GetWorld()->GetRealTimeSeconds();
    SlamPushReleaseRealTime = -1.;
    SlamPushReleaseFrom = 0.f;
    SlamPushInWeight = SlamPushInEffectiveDistance = 0.f;
    SlamPushManualWeight = SlamPushStartedRealTime - LastCombatManualInputRealTime < .65 ? 0.f : 1.f;
    // Snapshot a single impact's envelope so live tuning cannot move its phase boundaries.
    SlamPushDistanceSnapshot = FMath::Clamp(SlamPushInDistance, 0.f, 120.f);
    SlamPushAttackSnapshot = FMath::Clamp(SlamPushInAttackSeconds, .03f, .2f);
    SlamPushHoldSnapshot = FMath::Clamp(SlamPushInHoldSeconds, 0.f, .2f);
    SlamPushRecoverySnapshot = FMath::Clamp(SlamPushInRecoverySeconds, .1f, .6f);
}

void USamuraiCameraComponent::UpdateSlamPushIn(double Now, float RealDeltaTime)
{
    SlamPushInEffectiveDistance = 0.f;
    if (SlamPushStartedRealTime < 0.) { SlamPushInWeight = 0.f; return; }
    if (!bEnableCombatPresentation) { ReleaseSlamPushIn(true); return; }
    const auto Ease = [](float Value)
    {
        const float T = FMath::Clamp(Value, 0.f, 1.f);
        return T*T*T*(T*(T*6.f-15.f)+10.f);
    };
    const float Age = FMath::Max(0.f, static_cast<float>(Now-SlamPushStartedRealTime));
    if (SlamPushReleaseRealTime >= 0.)
    {
        const float ReleaseAge = FMath::Max(0.f, static_cast<float>(Now-SlamPushReleaseRealTime));
        SlamPushInWeight = SlamPushReleaseFrom*(1.f-Ease(ReleaseAge/SlamPushRecoverySnapshot));
        if (ReleaseAge >= SlamPushRecoverySnapshot) { ReleaseSlamPushIn(true); return; }
    }
    else if (Age < SlamPushAttackSnapshot)
        SlamPushInWeight = Ease(Age/SlamPushAttackSnapshot);
    else if (Age < SlamPushAttackSnapshot+SlamPushHoldSnapshot)
        SlamPushInWeight = 1.f;
    else
    {
        const float RecoveryAge = Age-SlamPushAttackSnapshot-SlamPushHoldSnapshot;
        SlamPushInWeight = 1.f-Ease(RecoveryAge/SlamPushRecoverySnapshot);
        if (RecoveryAge >= SlamPushRecoverySnapshot) { ReleaseSlamPushIn(true); return; }
    }
    // This gate is independent of the aerial shot's lifetime. Cancelling the
    // action releases the dolly smoothly, while active manual look keeps control.
    const float ManualGoal = Now-LastCombatManualInputRealTime < .65 ? 0.f : 1.f;
    SlamPushManualWeight = FMath::Lerp(SlamPushManualWeight, ManualGoal, HalfLifeAlpha(RealDeltaTime, .04f));
}

void USamuraiCameraComponent::ReleaseSlamPushIn(bool bImmediate)
{
    if (bImmediate || !GetWorld())
    {
        SlamPushStartedRealTime = SlamPushReleaseRealTime = -1.;
        SlamPushReleaseFrom = 0.f;
        SlamPushInWeight = SlamPushInEffectiveDistance = 0.f;
        return;
    }
    // Repeated lifecycle calls must not keep restarting the release deadline.
    if (SlamPushStartedRealTime >= 0. && SlamPushReleaseRealTime < 0.)
    {
        const double Now = GetWorld()->GetRealTimeSeconds();
        UpdateSlamPushIn(Now, 0.f);
        if (SlamPushStartedRealTime >= 0.)
        {
            SlamPushReleaseFrom = SlamPushInWeight;
            SlamPushReleaseRealTime = Now;
        }
    }
}

void USamuraiCameraComponent::StartCombatImpulse(float Translation, float Rotation, float Duration, bool bDownward)
{
    ImpulseStartedRealTime = GetWorld()->GetRealTimeSeconds();
    ImpulseTranslationAmplitude = FMath::Clamp(Translation, 0.f, 8.f);
    ImpulseRotationAmplitude = FMath::Clamp(Rotation, 0.f, 1.5f);
    ImpulseDuration = FMath::Max(.05f, Duration);
    bImpulseDownward = bDownward;
    CombatImpulseStrength = 1.f;
}

void USamuraiCameraComponent::UpdateCombatImpulse(double Now)
{
    const float Age = static_cast<float>(Now - ImpulseStartedRealTime);
    CombatImpulseOffset = FVector::ZeroVector;
    CombatImpulseRotation = FRotator::ZeroRotator;
    if (ImpulseStartedRealTime < 0. || Age >= ImpulseDuration || !bEnableCombatPresentation)
    {
        CombatImpulseStrength = 0.f;
        ImpulseStartedRealTime = -1.;
        return;
    }
    const float NormalizedAge = FMath::Clamp(Age / ImpulseDuration, 0.f, 1.f);
    // One restrained directional impulse with a damped residual, no noise stack or roll.
    // The quick attack removes a discontinuity on the exact contact frame.
    const float Attack = FMath::SmoothStep(0.f, .08f, NormalizedAge);
    const float Envelope = FMath::Exp(-5.5f * NormalizedAge) * (1.f - NormalizedAge) * Attack;
    CombatImpulseStrength = Envelope;
    const float Oscillation = FMath::Cos(2.f * PI * 17.f * Age);
    CombatImpulseOffset = FVector(-ImpulseTranslationAmplitude * Envelope,
        .28f * ImpulseTranslationAmplitude * Oscillation * Envelope,
        (bImpulseDownward ? -1.f : .35f) * ImpulseTranslationAmplitude * Envelope);
    CombatImpulseRotation.Pitch = (bImpulseDownward ? -.75f : 1.f) * ImpulseRotationAmplitude * Oscillation * Envelope;
    CombatImpulseRotation.Yaw = .45f * ImpulseRotationAmplitude * FMath::Sin(2.f * PI * 13.f * Age) * Envelope;
}

void USamuraiCameraComponent::EndCombatPresentation(bool bImmediate)
{
    CombatCameraMode = ESamuraiCombatCameraMode::None;
    ReleaseSlamPushIn(bImmediate);
    if (bImmediate)
    {
        CombatThreat.Reset();
        bCombatHadThreat = false;
        PrecisionDefenseWeight = CounterDashWeight = CombatAimWeight = CombatYawOffset = CombatPresentationElapsed = CounterCameraLag = 0.f;
        AerialCounterWeight = AerialLaunchWeight = AerialDescentWeight = AerialPitchOffset = AerialYawOffset = AerialAimWeight = 0.f;
        AerialCameraStage = ESamuraiAerialCameraStage::None;
        AerialOrbitYawOffset = 0.f;
        AerialLiftWeight = AerialShotBlend = AerialTimelineTime = 0.f;
        AerialDesiredLocalOffset = FVector::ZeroVector;
        bAerialShotInitialized = false;
        bAerialHasRisen = bAerialLaunchImpactPlayed = bAerialSlamImpactPlayed = false;
        ImpulseStartedRealTime = -1.;
        CombatImpulseStrength = 0.f;
        CombatImpulseOffset = FVector::ZeroVector;
        CombatImpulseRotation = FRotator::ZeroRotator;
        LastCombatUpdateRealTime = -1.;
    }
}

float USamuraiCameraComponent::UpdateCombatPresentation()
{
    const double Now = GetWorld()->GetRealTimeSeconds();
    // Real time is deliberately independent of pawn animation pause or local time dilation.
    // Clamp integration after an editor stall, while the expiry still uses actual elapsed time.
    const float RealDt = LastCombatUpdateRealTime >= 0. ? FMath::Clamp(static_cast<float>(Now - LastCombatUpdateRealTime), 0.f, .1f) : 0.f;
    LastCombatUpdateRealTime = Now;
    if (const ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner()))
        if (Character->CombatAttributes && Character->CombatAttributes->GetHealth() <= 0.f)
        {
            EndCombatPresentation(true);
            return 0.f;
        }
    UpdateCombatImpulse(Now);
    UpdateSlamPushIn(Now, RealDt);
    if (!bEnableCombatPresentation)
    {
        EndCombatPresentation(false);
    }
    else if (bCombatHadThreat && (!CombatThreat.IsValid() || CombatThreat->IsHidden()))
    {
        // A lethal slam may hide/destroy its victim in the same damage callback.
        // Release target framing, but let the already-confirmed contact impulse
        // and independent dolly finish. Explicit owner cancellation still calls
        // EndCombatPresentation; owner death takes the immediate path above.
        CombatCameraMode = ESamuraiCombatCameraMode::None;
        CombatThreat.Reset();
        bCombatHadThreat = false;
    }
    if (CombatCameraMode != ESamuraiCombatCameraMode::None)
    {
        CombatPresentationElapsed = static_cast<float>(Now - CombatStartedRealTime);
        const float Lifetime = CombatCameraMode == ESamuraiCombatCameraMode::PrecisionDefense ? PrecisionHoldSeconds
            : CombatCameraMode == ESamuraiCombatCameraMode::AerialCounter ? FMath::Max(.5f, AerialCounterMaximumSeconds)
            : FMath::Max(.5f, CounterDashMaximumSeconds);
        if (CombatPresentationElapsed > Lifetime) { EndCombatPresentation(false); }
    }
    const float PrecisionGoal = CombatCameraMode == ESamuraiCombatCameraMode::PrecisionDefense ? 1.f : 0.f;
    const float CounterGoal = CombatCameraMode == ESamuraiCombatCameraMode::CounterDash ? 1.f : 0.f;
    const float AerialGoal = CombatCameraMode == ESamuraiCombatCameraMode::AerialCounter ? 1.f : 0.f;
    if (AerialGoal > 0.f)
    {
        if (const USamuraiCombatComponent* Combat = GetOwner()->FindComponentByClass<USamuraiCombatComponent>())
            if (Combat->IsCounterSkill())
                if (const USamuraiGameplayAbility* Ability = Combat->GetActiveAbility())
                {
                    AerialTimelineTime = Ability->GetMontagePosition();
                    if (const UAnimMontage* Montage = Ability->GetActionMontage())
                        if (!Montage->SlotAnimTracks.IsEmpty())
                            if (const FAnimSegment* Segment = Montage->SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(AerialTimelineTime))
                                AerialTimelineTime = Segment->ConvertTrackPosToAnimPos(AerialTimelineTime);
                }
        const ACharacter* Character = Cast<ACharacter>(GetOwner());
        const float HalfHeight = Character && Character->GetCapsuleComponent() ? Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f;
        const float FeetRise = GetOwner()->GetActorLocation().Z - HalfHeight - AerialGroundZ;
        bAerialHasRisen |= FeetRise > 10.f;
        // Even a missed uppercut carries the player three metres into the air.
        // Movement drives framing; only confirmed combat hits drive impact feedback.
        if (AerialCameraStage == ESamuraiAerialCameraStage::Preparation && bAerialHasRisen)
            AerialCameraStage = ESamuraiAerialCameraStage::Airborne;
        if (AerialCameraStage == ESamuraiAerialCameraStage::Airborne && bAerialHasRisen
            && (GetOwner()->GetVelocity().Z < -80.f || FeetRise <= 3.f))
            AerialCameraStage = ESamuraiAerialCameraStage::Slam;
    }
    const auto Follow = [&](float Value, float Goal)
    {
        const float HalfLife = Goal > Value ? CombatPresentationInHalfLife : CombatPresentationOutHalfLife;
        const float Result = FMath::Lerp(Value, Goal, HalfLifeAlpha(RealDt, FMath::Max(.001f, HalfLife)));
        return Goal == 0.f && Result < .001f ? 0.f : Result;
    };
    PrecisionDefenseWeight = Follow(PrecisionDefenseWeight, PrecisionGoal);
    CounterDashWeight = Follow(CounterDashWeight, CounterGoal);
    AerialCounterWeight = Follow(AerialCounterWeight, AerialGoal);
    const bool bLaunched = AerialCameraStage == ESamuraiAerialCameraStage::Airborne || AerialCameraStage == ESamuraiAerialCameraStage::Slam;
    AerialLaunchWeight = Follow(AerialLaunchWeight, AerialGoal > 0.f && bLaunched ? 1.f : 0.f);
    const bool bDescending = GetOwner()->GetVelocity().Z < -80.f;
    AerialDescentWeight = Follow(AerialDescentWeight, AerialGoal > 0.f && bLaunched
        && (bDescending || AerialCameraStage == ESamuraiAerialCameraStage::Slam) ? 1.f : 0.f);
    const bool bManualGrace = Now - LastCombatManualInputRealTime < .65;
    CombatAimWeight = Follow(CombatAimWeight, bManualGrace ? 0.f : PrecisionGoal);
    // Keep the automatic aim lease during the presentation's tail. Multiplying
    // two simultaneous fade-outs halves the exit time and visibly whips the view.
    const float AerialAimGoal = !bManualGrace && (AerialGoal > 0.f || AerialCounterWeight > .001f) ? 1.f : 0.f;
    AerialAimWeight = Follow(AerialAimWeight, AerialAimGoal);
    AerialShotBlend = AerialCounterWeight * AerialAimWeight;
    const float CraneAlpha = FMath::Clamp((AerialTimelineTime - AerialCraneStartSource)
        / FMath::Max(.1f, AerialCraneEndSource - AerialCraneStartSource), 0.f, 1.f);
    const float CraneBlend = CraneAlpha * CraneAlpha * CraneAlpha * (CraneAlpha * (CraneAlpha * 6.f - 15.f) + 10.f);
    AerialLiftWeight = (1.f - CraneBlend) * AerialShotBlend;
    if (!IsCombatPresentationActive())
    {
        CombatThreat.Reset();
        bCombatHadThreat = false;
        CombatPresentationElapsed = 0.f;
        CombatYawOffset = 0.f;
        AerialCameraStage = ESamuraiAerialCameraStage::None;
        AerialOrbitYawOffset = 0.f;
        bAerialHasRisen = bAerialLaunchImpactPlayed = bAerialSlamImpactPlayed = false;
        AerialPitchOffset = AerialYawOffset = 0.f;
    }
    return RealDt;
}

float USamuraiCameraComponent::GetViewportAspect() const
{
    if (const APawn* Pawn = Cast<APawn>(GetOwner()))
    {
        if (const APlayerController* PC = Cast<APlayerController>(Pawn->GetController()))
        {
            int32 Width = 0, Height = 0;
            PC->GetViewportSize(Width, Height);
            if (Width > 0 && Height > 0) { return static_cast<float>(Width) / Height; }
        }
    }
    return FMath::Max(.5f, AspectRatio);
}

void USamuraiCameraComponent::ApplyPrecisionDefenseComposition(const FVector& RawPivot, FVector& CameraCentre,
    float& Distance, FRotator& Rotation, float& Shoulder, float RealDeltaTime)
{
    const float Weight = PrecisionDefenseWeight;
    if (Weight <= .001f) { return; }
    const AActor* Threat = CombatThreat.Get();
    const FVector ThreatPoint = Threat ? ResolveTargetPoint(Threat) : RawPivot;
    FVector ThreatDelta = ThreatPoint - RawPivot;
    const bool bUsableThreat = Threat && ThreatDelta.SizeSquared() < FMath::Square(650.f);
    ThreatDelta.Z = FMath::Clamp(ThreatDelta.Z, -120.f, 120.f);
    // Put the contact region below the original head-height pivot. A modest push
    // and a wider lens preserve the shoulders, swords and opponent's reaction.
    const FVector PrecisionCentre = RawPivot + FVector(0.f, 0.f, -24.f)
        + (bUsableThreat ? ThreatDelta.GetClampedToMaxSize(220.f) * .38f : FVector::ZeroVector);
    float DesiredYawOffset = 0.f;
    if (bUsableThreat && ThreatDelta.SizeSquared2D() > FMath::Square(30.f))
    {
        // A small temporary orbit reveals the blade silhouette. Never spin behind the
        // player or replace their persistent look/lock bearing with a cinematic bearing.
        const float DesiredYaw = ThreatDelta.Rotation().Yaw + PrecisionDefenseOrbitOffset;
        const float Correction = FMath::Clamp(FMath::FindDeltaAngleDegrees(Rotation.Yaw, DesiredYaw),
            -PrecisionDefenseMaxYawCorrection, PrecisionDefenseMaxYawCorrection);
        DesiredYawOffset = Correction * CombatAimWeight;
    }
    CombatYawOffset = StepFocusYaw(CombatYawOffset, DesiredYawOffset, RealDeltaTime, .04f, PrecisionDefenseYawRate);
    Rotation.Yaw = FRotator::NormalizeAxis(Rotation.Yaw + CombatYawOffset);
    const FVector Forward = Rotation.Vector();
    const FVector Right = FRotationMatrix(Rotation).GetUnitAxis(EAxis::Y);
    const FVector Up = FRotationMatrix(Rotation).GetUnitAxis(EAxis::Z);
    const float TanH = FMath::Max(.1f, FMath::Tan(FMath::DegreesToRadians(CurrentFOV * .5f)) * .82f);
    const float TanV = FMath::Max(.1f, TanH / GetViewportAspect());
    const float PrecisionShoulder = PrecisionDefenseShoulder;
    const auto FitUpperBody = [&](const FVector& Point)
    {
        const FVector Local = Point - PrecisionCentre - Right * PrecisionShoulder;
        const float Depth = FVector::DotProduct(Local, Forward);
        return FMath::Max((FMath::Abs(FVector::DotProduct(Local, Right)) + 70.f) / TanH - Depth,
            (FMath::Abs(FVector::DotProduct(Local, Up)) + 70.f) / TanV - Depth);
    };
    float PrecisionDistance = FMath::Max(PrecisionDefenseDistance, FitUpperBody(RawPivot - FVector(0.f, 0.f, 25.f)));
    PrecisionDistance = FMath::Max(PrecisionDistance, Distance - PrecisionDefenseMaximumPushIn);
    if (bUsableThreat) { PrecisionDistance = FMath::Max(PrecisionDistance, FitUpperBody(ThreatPoint)); }
    // Keep the controlled close-up outside the body-visibility hysteresis. Obstructions
    // may still force a nearer camera and are handled by the shared final collision solve.
    PrecisionDistance = FMath::Max(PrecisionDistance,
        FVector::DotProduct(PrecisionCentre - RawPivot, Forward) + FMath::Max(180.f, CharacterRestoreDistance + 20.f));
    PrecisionDistance = FMath::Clamp(PrecisionDistance, 180.f, MaximumFocusCameraDistance);
    CameraCentre = FMath::Lerp(CameraCentre, PrecisionCentre, Weight);
    Distance = FMath::Lerp(Distance, PrecisionDistance, Weight);
    Shoulder = FMath::Lerp(Shoulder, PrecisionShoulder, Weight);
}

void USamuraiCameraComponent::ApplyAerialCounterComposition(const FVector& RawPivot, FVector& CameraCentre,
    float& Distance, FRotator& Rotation, float& Shoulder, float RealDeltaTime)
{
    const float Weight = AerialShotBlend;
    if (Weight <= .001f) return;
    const FVector OwnerPosition = GetOwner()->GetActorLocation();
    struct FSubject { FVector Feet; FVector Chest; FVector Head; };
    const auto Subject = [](const AActor* Actor)
    {
        FVector Origin, Extent;
        Actor->GetActorBounds(false, Origin, Extent);
        if (const UCapsuleComponent* Capsule = Actor->FindComponentByClass<UCapsuleComponent>())
        {
            Origin = Capsule->GetComponentLocation();
            Extent.Z = Capsule->GetScaledCapsuleHalfHeight();
        }
        const float Height = FMath::Clamp(static_cast<float>(Extent.Z), 45.f, 180.f);
        return FSubject{ Origin-FVector(0,0,Height), Origin+FVector(0,0,Height*.3f), Origin+FVector(0,0,Height) };
    };
    const FSubject Player = Subject(GetOwner());
    const AActor* Threat = CombatThreat.Get();
    const bool bUsableThreat = IsValid(Threat) && FVector::DistSquared(Threat->GetActorLocation(),OwnerPosition)<FMath::Square(1200.f);
    const FSubject Enemy = bUsableThreat ? Subject(Threat) : Player;
    const FVector Midpoint = FMath::Lerp(Player.Chest, Enemy.Chest, bUsableThreat ? .36f : 0.f);
    const FVector EntryForward = FRotator(0.f,AerialEntryAxisYaw,0.f).Vector();
    const FVector EntryRight = FVector::CrossProduct(FVector::UpVector,EntryForward);
    const float Rise = FMath::Max(0.f, static_cast<float>(Player.Feet.Z-AerialGroundZ));
    const float Crane = 1.f-FMath::Clamp(AerialLiftWeight/Weight,0.f,1.f);

    // The lift is a genuine right-rear ground-level shot. Follow only part of
    // root Z, so the player rises over the lens instead of the lens riding above.
    FVector LowEye = Player.Feet - EntryForward*AerialLiftBack + EntryRight*AerialLiftRight;
    LowEye.Z = AerialGroundZ+AerialLiftGroundHeight+Rise*FMath::Clamp(AerialLiftHeightFollow,0.f,1.f);
    // A wider right-side baseline supplies real parallax. Merely scaling both
    // offsets outwards would shrink the actors and collapse their screen gap.
    const FVector LowAim = FMath::Lerp(Player.Chest, Enemy.Chest,
        bUsableThreat ? FMath::Clamp(AerialLiftTargetWeight, .2f, .7f) : 0.f) + FVector(0.f,0.f,15.f);
    const FVector HighAim = Midpoint+FVector(0.f,0.f,AerialCounterPivotLift-.25f*Rise);
    const FRotator HighRotation(AerialCounterSlamPitch,AerialEntryAxisYaw-AerialCounterOrbitAngle,0.f);
    FVector HighEye = HighAim-HighRotation.Vector()*(AerialCounterDistance+.12f*Rise);

    const float TanH = FMath::Max(.1f,FMath::Tan(FMath::DegreesToRadians(CurrentFOV*.5f))*.88f);
    const float TanV = TanH/GetViewportAspect();
    const auto FitShot = [&](const FVector& Aim,FVector& Eye,bool bIncludeGround)
    {
        const FRotator ShotRotation = (Aim-Eye).Rotation();
        const FVector Forward = ShotRotation.Vector();
        const FVector Right = FRotationMatrix(ShotRotation).GetUnitAxis(EAxis::Y);
        const FVector Up = FRotationMatrix(ShotRotation).GetUnitAxis(EAxis::Z);
        float Required = FVector::Distance(Aim,Eye);
        const auto Fit = [&](const FVector& Point,float Padding)
        {
            const FVector Local = Point-Aim;
            const float Depth = FVector::DotProduct(Local,Forward);
            Required = FMath::Max(Required,FMath::Max((FMath::Abs(FVector::DotProduct(Local,Right))+Padding)/TanH-Depth,
                (FMath::Abs(FVector::DotProduct(Local,Up))+Padding)/TanV-Depth));
        };
        Fit(Player.Head,22.f); Fit(Player.Feet,18.f);
        if (bUsableThreat) { Fit(Enemy.Head,22.f); Fit(Enemy.Feet,18.f); }
        if (const ASamuraiCharacter* Samurai = Cast<ASamuraiCharacter>(GetOwner()))
            if (Samurai->WeaponMesh)
            {
                // Include the actual blade silhouette, not a guessed animation-time offset.
                const FBox Box = Samurai->WeaponMesh->Bounds.GetBox();
                for (int32 Corner=0;Corner<8;++Corner)
                    Fit(FVector(Corner&1?Box.Max.X:Box.Min.X,Corner&2?Box.Max.Y:Box.Min.Y,Corner&4?Box.Max.Z:Box.Min.Z),10.f);
            }
        // The low angle intentionally favours the rising strike. Only the crane
        // shot restores a ground anchor for the imminent downward attack.
        if (bIncludeGround) Fit(FVector(Midpoint.X,Midpoint.Y,AerialGroundZ),25.f);
        Required=FMath::Min(Required,FMath::Max(400.f,AerialCounterMaximumDistance));
        Eye=Aim-Forward*Required;
        Eye.Z=FMath::Max(Eye.Z,static_cast<double>(AerialGroundZ+ProbeRadius+CollisionPadding+12.f));
    };
    FitShot(LowAim,LowEye,false);
    FitShot(HighAim,HighEye,true);
    const FVector DesiredEye = FMath::Lerp(LowEye,HighEye,Crane);
    const FVector DesiredAim = FMath::Lerp(LowAim,HighAim,Crane);
    AerialDesiredLocalOffset = FRotator(0.f,GetOwner()->GetActorRotation().Yaw,0.f).UnrotateVector(DesiredEye-OwnerPosition);
    if (!bAerialShotInitialized)
    {
        SmoothedAerialEyeOffset=CachedView.Location-OwnerPosition;
        SmoothedAerialAimOffset=CameraCentre-OwnerPosition;
        bAerialShotInitialized=true;
    }
    // Smooth in the player's translating frame: root motion remains responsive,
    // while the source-timed crane and changing subject separation cannot snap.
    const float Alpha=HalfLifeAlpha(RealDeltaTime,.045f);
    SmoothedAerialEyeOffset=FMath::Lerp(SmoothedAerialEyeOffset,DesiredEye-OwnerPosition,Alpha);
    SmoothedAerialAimOffset=FMath::Lerp(SmoothedAerialAimOffset,DesiredAim-OwnerPosition,Alpha);
    const FVector ShotAim=OwnerPosition+SmoothedAerialAimOffset;
    const FVector ShotEye=OwnerPosition+SmoothedAerialEyeOffset;
    const FRotator ShotRotation=(ShotAim-ShotEye).Rotation();
    const float YawGoal=FMath::Clamp(FMath::FindDeltaAngleDegrees(Rotation.Yaw,ShotRotation.Yaw),
        -AerialCounterMaximumYawCorrection,AerialCounterMaximumYawCorrection);
    AerialYawOffset=StepFocusYaw(AerialYawOffset,YawGoal,RealDeltaTime,.035f,AerialCounterYawRate);
    AerialPitchOffset=StepFocusYaw(AerialPitchOffset,ShotRotation.Pitch-Rotation.Pitch,RealDeltaTime,.035f,140.f);
    AerialOrbitYawOffset=AerialYawOffset*Weight;
    Rotation.Yaw=FRotator::NormalizeAxis(Rotation.Yaw+AerialOrbitYawOffset);
    Rotation.Pitch=FMath::Clamp(Rotation.Pitch+AerialPitchOffset*Weight,MinPitch,MaxPitch);
    Rotation.Roll=0.f;
    CameraCentre=FMath::Lerp(CameraCentre,ShotAim,Weight);
    Distance=FMath::Lerp(Distance,static_cast<float>(FVector::Distance(ShotEye,ShotAim)),Weight);
    Shoulder=FMath::Lerp(Shoulder,0.f,Weight);
}
FVector USamuraiCameraComponent::ResolveCameraCollision(const FVector& Origin, const FVector& DesiredLocation, float DeltaTime)
{
    const FVector Arm = DesiredLocation - Origin;
    const float DesiredLength = Arm.Size();
    if (DesiredLength < KINDA_SMALL_NUMBER) { return Origin; }
    const FVector Direction = Arm / DesiredLength;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SamuraiCamera), false, GetOwner());
    if (FocusTarget.IsValid()) { Params.AddIgnoredActor(FocusTarget.Get()); }
    FHitResult Hit;
    bCameraObstructed = GetWorld()->SweepSingleByChannel(Hit, Origin, DesiredLocation,
        FQuat::Identity, ProbeChannel, FCollisionShape::MakeSphere(FMath::Max(1.f, ProbeRadius)), Params);
    float SafeLength = DesiredLength;
    if (bCameraObstructed)
    {
        SafeLength = Hit.bStartPenetrating ? 0.f : FMath::Max(0.f, Hit.Distance - CollisionPadding);
    }
    // Upward root motion reaches its apex in a few tenths of a second. A clear
    // camera arm must expand fast enough to honour the body/ground framing fit;
    // obstruction contraction remains immediate and uses the same final sweep.
    const float RecoveryHalfLife = FMath::Lerp(CollisionRecoveryHalfLife, .035f, AerialLaunchWeight);
    CurrentArmLength = RecoverArmLength(CurrentArmLength, SafeLength, DeltaTime, RecoveryHalfLife);
    FVector FinalLocation = Origin + Direction * CurrentArmLength;
    if (Hit.bStartPenetrating)
    {
        // Degenerate spawn/ceiling cases: use the physics minimum-translation direction, not a ray through the wall.
        FinalLocation = Origin + Hit.Normal * (Hit.PenetrationDepth + ProbeRadius + CollisionPadding);
    }
    return FinalLocation;
}

void USamuraiCameraComponent::GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView)
{
    if (!GetOwner() || !GetWorld()) { Super::GetCameraView(DeltaTime, DesiredView); return; }
    if (bInitialized && LastUpdatedFrame == GFrameCounter) { DesiredView = CachedView; return; }
    if (!bInitialized) { InitializeCamera(); }
    const float Dt = FMath::Max(0.f, DeltaTime);
    const float PresentationDt = UpdateCombatPresentation();
    const float FeedbackDt = IsCombatPresentationActive() ? PresentationDt : Dt;
    const FVector OwnerLocation = GetOwner()->GetActorLocation();
    const FVector RawPivot = OwnerLocation + PivotOffset;
    const bool bTeleported = FVector::DistSquared(OwnerLocation, LastOwnerLocation) > FMath::Square(1500.f);
    LastOwnerLocation = OwnerLocation;
    if (bTeleported)
    {
        EndCombatPresentation(true);
        FollowPivot = RawPivot;
        SmoothedLead = FVector::ZeroVector;
        CurrentArmLength = FollowDistance;
    }

    UpdateFocusValidity(Dt);
    const FVector Velocity = GetOwner()->GetVelocity();
    const float GroundSpeed = Velocity.Size2D();
    bool bInAir = false;
    if (const ACharacter* Character = Cast<ACharacter>(GetOwner()))
    {
        bInAir = Character->GetCharacterMovement()->IsFalling();
    }
    const float EffectiveHorizontalHalfLife = FMath::Lerp(FMath::Lerp(HorizontalHalfLife, CounterDashFollowHalfLife, CounterDashWeight), AerialCounterFollowHalfLife, AerialCounterWeight);
    const float HorizontalAlpha = HalfLifeAlpha(FeedbackDt, EffectiveHorizontalHalfLife);
    FollowPivot.X = FMath::Lerp(FollowPivot.X, RawPivot.X, HorizontalAlpha);
    FollowPivot.Y = FMath::Lerp(FollowPivot.Y, RawPivot.Y, HorizontalAlpha);
    const float EffectiveVerticalHalfLife = FMath::Lerp(bInAir ? AirborneVerticalHalfLife : VerticalHalfLife, AerialCounterFollowHalfLife, AerialCounterWeight);
    FollowPivot.Z = FMath::Lerp(FollowPivot.Z, RawPivot.Z, HalfLifeAlpha(FeedbackDt, EffectiveVerticalHalfLife));
    const float AllowedFollowLag = FMath::Lerp(FMath::Lerp(MaximumFollowLag, CounterDashMaximumFollowLag, CounterDashWeight), 28.f, AerialCounterWeight);
    FollowPivot = RawPivot + (FollowPivot - RawPivot).GetClampedToMaxSize(FMath::Max(0.f, AllowedFollowLag));
    CounterCameraLag = FVector::Dist2D(FollowPivot, RawPivot);

    const bool bFocused = FocusTarget.IsValid();
    FocusBlend = FMath::Lerp(FocusBlend, bFocused ? 1.f : 0.f, HalfLifeAlpha(Dt, FocusBlendHalfLife));
    if (bFocused)
    {
        SmoothedFocusPoint = FMath::Lerp(SmoothedFocusPoint, GetFocusPoint(), HalfLifeAlpha(Dt, 0.065f));
        const FVector TrackingDelta = SmoothedFocusPoint - RawPivot;
        const float PlanarDistance = TrackingDelta.Size2D();
        // Use actual separation for the near-zone gate: an old smoothed point from a previous
        // target must not unfreeze the initial bearing of a newly selected close target.
        const float ActualPlanarDistance = (GetFocusPoint() - RawPivot).Size2D();
        const float NearEnter = FMath::Max(1.f, FocusNearDistance);
        const float NearExit = FMath::Max(NearEnter, FocusNearResumeDistance);
        if (bFocusDirectionFrozen)
        {
            if (ActualPlanarDistance > NearExit) { bFocusDirectionFrozen = false; }
        }
        else if (ActualPlanarDistance < NearEnter)
        {
            bFocusDirectionFrozen = true;
        }
        if (!bFocusDirectionFrozen) { FocusDesiredYaw = TrackingDelta.Rotation().Yaw; }
        // The ellipse basis shares this stable bearing; it cannot independently flip inside the near zone.
        StableFocusAxis = FRotator(0.f, FocusDesiredYaw, 0.f).Vector();
        FocusDesiredPitch = ComputeFocusPitch(DefaultPitch, TrackingDelta.Z, PlanarDistance,
            FocusPitchInfluence, FMath::Max(MinPitch, FocusMinPitch), FMath::Min(MaxPitch, FocusMaxPitch));
        const bool bManualGrace = GetWorld()->GetTimeSeconds() - LastFocusManualInputTime < FocusManualInputGrace;
        const float TrackingGoal = bAutoTrackFocus && (!bManualGrace || bRecentering) ? 1.f : 0.f;
        FocusTrackingWeight = FMath::Lerp(FocusTrackingWeight, TrackingGoal, HalfLifeAlpha(Dt, FocusResumeHalfLife));
    }
    else
    {
        FocusTrackingWeight = 0.f;
    }
    const FVector DesiredLead = FVector(Velocity.X, Velocity.Y, 0.f).GetClampedToMaxSize(MaximumLeadDistance / FMath::Max(VelocityLeadSeconds, 0.001f)) * VelocityLeadSeconds * (1.f - FocusBlend) * (1.f - CounterDashWeight) * (1.f - AerialCounterWeight);
    SmoothedLead = FMath::Lerp(SmoothedLead, DesiredLead, HalfLifeAlpha(Dt, 0.1f));
    FVector CameraCentre = FollowPivot + SmoothedLead;
    FVector FocusDelta = SmoothedFocusPoint - FollowPivot;
    FocusDelta.Z = FMath::Clamp(FocusDelta.Z, -MaximumFocusHeightOffset, MaximumFocusHeightOffset);
    CameraCentre += FocusDelta * FocusCentreWeight * FocusBlend * (1.f - .85f * CounterDashWeight) * (1.f - .65f * AerialCounterWeight);

    // Recentring follows a circular orbit, then returns to the continuous elliptical orbit.
    // There is no left/right branch at 90 degrees, unlike a piecewise line/ellipse intersection.
    if (bRecentering)
    {
        const float GoalYaw = bFocused ? FocusDesiredYaw : GetOwner()->GetActorRotation().Yaw;
        const float GoalPitch = bFocused ? FocusDesiredPitch : DefaultPitch;
        const float Error = FMath::FindDeltaAngleDegrees(ViewYaw, GoalYaw);
        ViewYaw = StepFocusYaw(ViewYaw, GoalYaw, Dt, 0.08f, RecenterDegreesPerSecond);
        ViewPitch = StepFocusYaw(ViewPitch, GoalPitch, Dt, 0.1f, FMath::Max(FocusPitchMaxRate, 90.f));
        if (FMath::Abs(Error) < 1.f && FMath::Abs(ViewPitch - GoalPitch) < 1.f) { bRecentering = false; }
    }
    else if (bFocused && bAutoTrackFocus && FocusTrackingWeight > KINDA_SMALL_NUMBER)
    {
        // A crossing dash must not whip the locked camera around the opponent mid-strike.
        ViewYaw = StepFocusYaw(ViewYaw, FocusDesiredYaw, Dt, FocusYawHalfLife, FocusYawMaxRate * FocusTrackingWeight * (1.f - .8f * CounterDashWeight) * (1.f - .8f * AerialCounterWeight));
        ViewPitch = StepFocusYaw(ViewPitch, FocusDesiredPitch, Dt, FocusPitchHalfLife, FocusPitchMaxRate * FocusTrackingWeight * (1.f - .7f * AerialCounterWeight));
    }
    else if (!bFocused && bAutoRecenterWhileSprinting && bSprinting && GroundSpeed > 300.f
        && GetWorld()->GetTimeSeconds() - LastManualInputTime > ManualInputGrace)
    {
        const float Error = FMath::FindDeltaAngleDegrees(ViewYaw, Velocity.Rotation().Yaw);
        // A large deliberate look-back is not overridden; the player can explicitly recenter.
        if (FMath::Abs(Error) < 100.f)
        {
            ViewYaw = FRotator::NormalizeAxis(ViewYaw + FMath::Clamp(Error * HalfLifeAlpha(Dt, 0.4f), -AutoRecenterDegreesPerSecond * Dt, AutoRecenterDegreesPerSecond * Dt));
        }
    }
    CircularOrbitWeight = FMath::Lerp(CircularOrbitWeight, bRecentering ? 1.f : 0.f, HalfLifeAlpha(Dt, 0.18f));
    ViewPitch = FMath::Clamp(ViewPitch, MinPitch, MaxPitch);

    const float SpeedFactor = bSprinting ? FMath::Clamp((GroundSpeed - 350.f) / 350.f, 0.f, 1.f) : 0.f;
    // Free exploration gains peripheral visibility without widening locked
    // combat framing along with it. Focus previously settled at 84 + 2 degrees.
    const float NormalFOV = FMath::Lerp(BaseFOV + SprintFOVIncrease * SpeedFactor, FocusFOV, FocusBlend);
    const float DashSpeedWeight = FMath::Clamp((GroundSpeed - 150.f) / 900.f, 0.f, 1.f);
    const float AerialLens = FMath::Lerp(AerialCounterFOV, AerialLiftFOV,
        AerialShotBlend > .001f ? AerialLiftWeight / AerialShotBlend : 0.f);
    const float TargetFOV = FMath::Lerp(FMath::Lerp(NormalFOV, PrecisionDefenseFOV, PrecisionDefenseWeight)
        + CounterDashWeight * DashSpeedWeight * CounterDashFOVIncrease, AerialLens, AerialShotBlend);
    CurrentFOV = FMath::Lerp(CurrentFOV, FMath::Clamp(TargetFOV, 45.f, 110.f), HalfLifeAlpha(FeedbackDt, IsCombatPresentationActive() ? .055f : .18f));
    FRotator ViewRotation(ViewPitch, ViewYaw, 0.f);
    const FVector Forward = ViewRotation.Vector();
    const FVector Right = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y);
    const FVector Up = FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Z);
    const FVector FlatForward = FRotator(0.f, ViewYaw, 0.f).Vector();
    float FocusDistance = FocusBaseDistance;

    if (FocusBlend > 0.001f)
    {
        const float Separation = FocusDelta.Size2D();
        const FVector Across = FVector::CrossProduct(FVector::UpVector, StableFocusAxis);
        const float AlongRadius = FocusBaseDistance + Separation * FocusCentreWeight;
        const float HalfTan = FMath::Tan(FMath::DegreesToRadians(CurrentFOV * 0.5f)) * FramingScreenFraction;
        const float AcrossRadius = FMath::Max(FocusBaseDistance, Separation * 0.5f / FMath::Max(HalfTan, 0.1f));
        float Radius = EllipseRadius(FVector::DotProduct(FlatForward, StableFocusAxis), FVector::DotProduct(FlatForward, Across), AlongRadius, AcrossRadius);
        Radius = FMath::Lerp(Radius, RecenterRadius, CircularOrbitWeight);
        FocusDistance = Radius / FMath::Max(FMath::Cos(FMath::DegreesToRadians(ViewPitch)), 0.4f);

        // Fit both subject volumes, including height difference and portrait/narrow viewports.
        const float ViewAspect = GetViewportAspect();
        const float TanH = FMath::Max(0.1f, HalfTan);
        const float TanV = FMath::Max(0.1f, TanH / FMath::Max(ViewAspect, 0.5f));
        const auto FitPoint = [&](const FVector& Position, float RadiusOfSubject)
        {
            const FVector Local = Position - CameraCentre;
            const float Depth = FVector::DotProduct(Local, Forward);
            const float HorizontalFit = (FMath::Abs(FVector::DotProduct(Local, Right)) + RadiusOfSubject) / TanH - Depth;
            const float VerticalFit = (FMath::Abs(FVector::DotProduct(Local, Up)) + RadiusOfSubject) / TanV - Depth;
            return FMath::Max(HorizontalFit, VerticalFit);
        };
        FocusDistance = FMath::Max(FocusDistance, FitPoint(RawPivot - FVector(0.f, 0.f, 40.f), 100.f));
        FocusDistance = FMath::Max(FocusDistance, FitPoint(SmoothedFocusPoint, TargetFramingRadius(FocusTarget.Get())));
        FocusDistance = FMath::Clamp(FocusDistance, FollowDistance, MaximumFocusCameraDistance);
    }

    float Distance = FMath::Lerp(FollowDistance + SpeedFactor * 18.f, FocusDistance, FocusBlend * (1.f - CounterDashWeight));
    float EffectiveShoulder = ShoulderOffset * (1.f - FocusBlend);
    ApplyPrecisionDefenseComposition(RawPivot, CameraCentre, Distance, ViewRotation, EffectiveShoulder, FeedbackDt);
    ApplyAerialCounterComposition(RawPivot, CameraCentre, Distance, ViewRotation, EffectiveShoulder, FeedbackDt);
    LandingDip = FMath::Lerp(LandingDip, 0.f, HalfLifeAlpha(Dt, 0.09f));
    CameraCentre.Z -= LandingDip;
    // Briefly tighten the full-body shot into a deliberate impact close-up,
    // capped at one fifth of the arm and the existing body clearance. This is
    // an optical-axis dolly, with no second FOV pulse; all translation is swept below.
    const float PushBudget = FMath::Min(FMath::Max(0.f, Distance)*.20f,
        FMath::Max(0.f, Distance-FMath::Max(180.f, CharacterRestoreDistance+20.f)));
    SlamPushInEffectiveDistance = FMath::Min(SlamPushDistanceSnapshot*SlamPushInWeight*SlamPushManualWeight, PushBudget);
    Distance -= SlamPushInEffectiveDistance;
    CombatCompositionCentre = CameraCentre;
    CombatDesiredDistance = Distance;
    FVector IdealLocation = CameraCentre - ViewRotation.Vector() * Distance
        + FRotationMatrix(ViewRotation).GetUnitAxis(EAxis::Y) * EffectiveShoulder;
    IdealLocation += ViewRotation.RotateVector(CombatImpulseOffset);

    // All lag/lead/shoulder/landing offsets precede this sweep. No later translation can clip a wall.
    const FVector FinalLocation = ResolveCameraCollision(RawPivot, IdealLocation, FeedbackDt);
    UpdateNearCameraVisibility(FinalLocation);
    const FRotator RenderRotation = ViewRotation + CombatImpulseRotation;
    SetWorldLocationAndRotation(FinalLocation, RenderRotation);
    FieldOfView = CurrentFOV;
    Super::GetCameraView(Dt, DesiredView);
    DesiredView.Location = FinalLocation;
    DesiredView.Rotation = RenderRotation;
    DesiredView.PerspectiveNearClipPlane = 5.f;

    if (const APawn* Pawn = Cast<APawn>(GetOwner()))
    {
        // Tiny impact oscillation is visual only; it must not steer movement or dodges.
        if (APlayerController* PC = Cast<APlayerController>(Pawn->GetController())) { PC->SetControlRotation(ViewRotation); }
    }
    if (bDrawCameraDebug)
    {
        DrawDebugLine(GetWorld(), RawPivot, IdealLocation, FColor::Silver, false, 0.f, 0, 0.7f);
        DrawDebugSphere(GetWorld(), FinalLocation, ProbeRadius, 12, bCameraObstructed ? FColor::Red : FColor::Green, false, 0.f);
        if (bFocused) { DrawDebugSphere(GetWorld(), GetFocusPoint(), 14.f, 12, FColor::Cyan, false, 0.f); }
    }
    LastUpdatedFrame = GFrameCounter;
    CachedView = DesiredView;
}
