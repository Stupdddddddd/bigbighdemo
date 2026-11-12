#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraComponent.h"
#include "SamuraiCameraComponent.generated.h"

class UMeshComponent;

UENUM(BlueprintType)
enum class ESamuraiCombatCameraMode : uint8
{
    None,
    PrecisionDefense,
    CounterDash,
    AerialCounter
};

UENUM(BlueprintType)
enum class ESamuraiAerialCameraStage : uint8
{
    None,
    Preparation,
    Airborne,
    Slam
};

/** A single camera solver. Input, composition, damping and collision are applied in that order. */
UCLASS(ClassGroup=(Camera), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiCameraComponent : public UCameraComponent
{
    GENERATED_BODY()

public:
    USamuraiCameraComponent();
    virtual void GetCameraView(float DeltaTime, FMinimalViewInfo& DesiredView) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Deactivate() override;

    /** Degrees, not a rate. The caller integrates gamepad rates exactly once; mouse deltas are direct. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera") void AddLookInput(FVector2D Degrees);
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera") void Recenter();
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera") void ToggleFocus();
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera") void CycleFocus(float Direction);
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera") void SetFocusTarget(AActor* Target);
    UFUNCTION(BlueprintPure, Category="Samurai|Camera") AActor* GetFocusTarget() const { return FocusTarget.Get(); }
    UFUNCTION(BlueprintPure, Category="Samurai|Camera") FVector GetFocusPoint() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Camera") float GetViewYaw() const;
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera") void NotifyLanded(float ImpactSpeed);
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera") void SetSprinting(bool bValue) { bSprinting = bValue; }
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera") void ResetCamera();

    /** Presentation only: gameplay owns the actual freeze, counter activation and cancellation. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera|Combat") void BeginPrecisionDefense(AActor* Threat, float HoldSeconds);
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera|Combat") void BeginCounterDash(AActor* Threat);
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera|Combat") void BeginAerialCounter(AActor* Threat);
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera|Combat") void NotifyCounterLaunch(AActor* Threat);
    UFUNCTION(BlueprintCallable, Category="Samurai|Camera|Combat") void EndCombatPresentation(bool bImmediate = false);
    UFUNCTION(BlueprintPure, Category="Samurai|Camera|Combat") bool IsCombatPresentationActive() const;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat") bool bEnableCombatPresentation = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="240", ClampMax="500", Units="cm")) float PrecisionDefenseDistance = 315.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0", ClampMax="100", Units="cm")) float PrecisionDefenseMaximumPushIn = 65.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="70", ClampMax="100")) float PrecisionDefenseFOV = 81.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0", ClampMax="90", Units="cm")) float PrecisionDefenseShoulder = 24.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0", ClampMax="25", Units="deg")) float PrecisionDefenseOrbitOffset = 6.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0", ClampMax="45", Units="deg")) float PrecisionDefenseMaxYawCorrection = 16.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="30", ClampMax="240", Units="deg/s")) float PrecisionDefenseYawRate = 90.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0.01", ClampMax="0.2")) float CombatPresentationInHalfLife = 0.045f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0.03", ClampMax="0.5")) float CombatPresentationOutHalfLife = 0.11f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0", ClampMax="12")) float CounterDashFOVIncrease = 6.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0.001", ClampMax="0.1")) float CounterDashFollowHalfLife = 0.008f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0", ClampMax="40", Units="cm")) float CounterDashMaximumFollowLag = 16.f;
    /** Failsafe only; the action's normal completion/cancellation should explicitly end presentation. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Combat", meta=(ClampMin="0.5", ClampMax="8")) float CounterDashMaximumSeconds = 3.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="300", ClampMax="700", Units="cm")) float AerialCounterDistance = 460.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="400", ClampMax="1400", Units="cm")) float AerialCounterMaximumDistance = 900.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="75", ClampMax="100")) float AerialCounterFOV = 84.f;
    /** A low, wider right-rear three-quarter view: foreground player left, victim right. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter|Lift", meta=(ClampMin="220", ClampMax="600", Units="cm")) float AerialLiftBack = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter|Lift", meta=(ClampMin="60", ClampMax="350", Units="cm")) float AerialLiftRight = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter|Lift", meta=(ClampMin="30", ClampMax="150", Units="cm")) float AerialLiftGroundHeight = 35.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter|Lift", meta=(ClampMin="0", ClampMax="1")) float AerialLiftHeightFollow = .12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter|Lift", meta=(ClampMin="65", ClampMax="95")) float AerialLiftFOV = 88.f;
    /** Aim between the two chests so the nearer player occupies the left foreground. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter|Lift", meta=(ClampMin="0.2", ClampMax="0.7")) float AerialLiftTargetWeight = .50f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter|Lift", meta=(ClampMin="0", Units="s")) float AerialCraneStartSource = .78f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter|Lift", meta=(ClampMin="0.1", Units="s")) float AerialCraneEndSource = 1.28f;
    /** Stable entry-side orbit separates silhouettes without tracking a 180-degree cross-through. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="0", ClampMax="35", Units="deg")) float AerialCounterOrbitAngle = 28.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="0", ClampMax="120", Units="deg")) float AerialCounterMaximumYawCorrection = 75.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="30", ClampMax="180", Units="deg/s")) float AerialCounterYawRate = 150.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="-45", ClampMax="-10", Units="deg")) float AerialCounterSlamPitch = -29.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="0", ClampMax="80", Units="cm")) float AerialCounterPivotLift = 40.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="0.005", ClampMax="0.15")) float AerialCounterFollowHalfLife = 0.025f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Aerial Counter", meta=(ClampMin="0.5", ClampMax="8")) float AerialCounterMaximumSeconds = 4.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Impact", meta=(ClampMin="0", ClampMax="5", Units="cm")) float PrecisionImpactTranslation = 2.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Impact", meta=(ClampMin="0", ClampMax="1", Units="deg")) float PrecisionImpactRotation = .35f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Impact", meta=(ClampMin="0", ClampMax="8", Units="cm")) float SlamImpactTranslation = 3.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Impact", meta=(ClampMin="0", ClampMax="1.5", Units="deg")) float SlamImpactRotation = .45f;
    /** Confirmed slam only. Independent real-time dolly; it does not add another FOV kick. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Impact|Slam", meta=(ClampMin="0", ClampMax="120", Units="cm")) float SlamPushInDistance = 70.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Impact|Slam", meta=(ClampMin="0.03", ClampMax="0.2", Units="s")) float SlamPushInAttackSeconds = .09f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Impact|Slam", meta=(ClampMin="0", ClampMax="0.2", Units="s")) float SlamPushInHoldSeconds = .09f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Impact|Slam", meta=(ClampMin="0.1", ClampMax="0.6", Units="s")) float SlamPushInRecoverySeconds = .36f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") ESamuraiCombatCameraMode CombatCameraMode = ESamuraiCombatCameraMode::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float PrecisionDefenseWeight = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float CounterDashWeight = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float CombatPresentationElapsed = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float CounterCameraLag = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") ESamuraiAerialCameraStage AerialCameraStage = ESamuraiAerialCameraStage::None;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float AerialCounterWeight = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float AerialLaunchWeight = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float AerialDescentWeight = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float AerialOrbitSide = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float AerialOrbitYawOffset = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float AerialLiftWeight = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float AerialShotBlend = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float AerialTimelineTime = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") FVector AerialDesiredLocalOffset = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") FVector CombatCompositionCentre = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Combat") float CombatDesiredDistance = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Impact") float CombatImpulseStrength = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Impact") FVector CombatImpulseOffset = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Impact") FRotator CombatImpulseRotation = FRotator::ZeroRotator;
    /** Lifetime count of accepted confirmed slam feedback, unaffected by normal cleanup. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Impact|Slam") int32 SlamFeedbackCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Impact|Slam") float SlamPushInWeight = 0.f;
    /** Requested dolly after manual-look/framing limits, before the final collision sweep. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Impact|Slam") float SlamPushInEffectiveDistance = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="150", ClampMax="900", Units="cm")) float FollowDistance = 365.f;
    /** Relative to capsule centre, not the animated head. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free") FVector PivotOffset = FVector(0.f, 0.f, 58.f);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(Units="cm")) float ShoulderOffset = 25.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="45", ClampMax="110")) float BaseFOV = 94.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="0", ClampMax="12")) float SprintFOVIncrease = 4.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free") float DefaultPitch = -12.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free") float MinPitch = -60.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free") float MaxPitch = 50.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="0")) float HorizontalHalfLife = 0.045f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="0")) float VerticalHalfLife = 0.09f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="0")) float AirborneVerticalHalfLife = 0.14f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="0", Units="cm")) float MaximumFollowLag = 65.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="0", ClampMax="0.25")) float VelocityLeadSeconds = 0.08f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="0", Units="cm")) float MaximumLeadDistance = 48.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free") bool bAutoRecenterWhileSprinting = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="0")) float ManualInputGrace = 1.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="1")) float AutoRecenterDegreesPerSecond = 35.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Free", meta=(ClampMin="1")) float RecenterDegreesPerSecond = 220.f;

    /** A continuous ellipse and subject fit complement the automatic focus bearing; manual look can override it. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="45", ClampMax="110")) float FocusFOV = 86.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="150", Units="cm")) float FocusBaseDistance = 380.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="300", Units="cm")) float MaximumFocusCameraDistance = 1100.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="0.1", ClampMax="0.5")) float FocusCentreWeight = 0.4f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="100", Units="cm")) float AcquireRange = 1600.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="100", Units="cm")) float ReleaseRange = 2200.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="0")) float OcclusionGrace = 0.6f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="0.01")) float FocusBlendHalfLife = 0.12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="0.4", ClampMax="0.95")) float FramingScreenFraction = 0.75f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus", meta=(ClampMin="0")) float MaximumFocusHeightOffset = 180.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus") FName FocusTargetTag = TEXT("SamuraiFocusTarget");

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking") bool bAutoTrackFocus = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="0")) float FocusManualInputGrace = 0.65f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="0.001")) float FocusResumeHalfLife = 0.12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="0.001")) float FocusYawHalfLife = 0.18f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="1", Units="deg/s")) float FocusYawMaxRate = 160.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="0.001")) float FocusPitchHalfLife = 0.22f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="1", Units="deg/s")) float FocusPitchMaxRate = 70.f;
    /** Limited elevation influence retains a view of the player and ground; it does not pin the target to a screen pixel. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="0", ClampMax="1")) float FocusPitchInfluence = 0.45f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking") float FocusMinPitch = -35.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking") float FocusMaxPitch = 28.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="1", Units="cm")) float FocusNearDistance = 80.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Focus Tracking", meta=(ClampMin="1", Units="cm")) float FocusNearResumeDistance = 120.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Collision", meta=(ClampMin="1", Units="cm")) float ProbeRadius = 16.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Collision", meta=(ClampMin="0")) float CollisionPadding = 3.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Collision", meta=(ClampMin="0.01")) float CollisionRecoveryHalfLife = 0.16f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Collision") TEnumAsByte<ECollisionChannel> ProbeChannel = ECC_Camera;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Collision") bool bHideCharacterWhenCameraClose = true;
    /** Distance from final camera to the capsule's vertical body axis, not the mesh's feet origin. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Collision", meta=(ClampMin="0", Units="cm")) float CharacterHideDistance = 140.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Collision", meta=(ClampMin="0", Units="cm")) float CharacterRestoreDistance = 170.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Feedback", meta=(ClampMin="0", ClampMax="10")) float MaximumLandingDip = 2.5f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Camera|Debug") bool bDrawCameraDebug = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") float CurrentArmLength = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") float FocusBlend = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") bool bCameraObstructed = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") bool bCharacterHiddenForCamera = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") float CameraBodyDistance = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") float FocusTrackingWeight = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") float FocusDesiredYaw = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") float FocusDesiredPitch = -12.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Camera|Debug") bool bFocusDirectionFrozen = false;

    // Pure solver pieces, also exercised by the automation tests.
    static float HalfLifeAlpha(float DeltaTime, float HalfLife);
    static float EllipseRadius(float AlongDot, float AcrossDot, float AlongRadius, float AcrossRadius);
    static float RecoverArmLength(float Current, float SafeLength, float DeltaTime, float HalfLife);
    static bool ShouldHideCharacter(bool bCurrentlyHidden, float BodyDistance, float HideDistance, float RestoreDistance);
    static float StepFocusYaw(float CurrentYaw, float TargetYaw, float DeltaTime, float HalfLife, float MaxDegreesPerSecond);
    static float ComputeFocusPitch(float DefaultPitch, float HeightDifference, float PlanarDistance, float Influence, float MinimumPitch, float MaximumPitch);

private:
    friend class USamuraiCombatComponent;
    /** Combat calls this only after applying a real slam hit; landing and animation cannot trigger it. */
    void NotifyCounterSlam(AActor* Threat);
    void InitializeCamera();
    void UpdateFocusValidity(float DeltaTime);
    AActor* FindBestTarget(float CycleDirection) const;
    bool IsCandidate(const AActor* Candidate) const;
    bool HasClearLine(const AActor* Candidate) const;
    FVector ResolveTargetPoint(const AActor* Target) const;
    float TargetFramingRadius(const AActor* Target) const;
    FVector ResolveCameraCollision(const FVector& Origin, const FVector& DesiredLocation, float DeltaTime);
    void UpdateNearCameraVisibility(const FVector& FinalLocation);
    void RestoreCharacterVisibility();
    float UpdateCombatPresentation();
    float GetViewportAspect() const;
    void ApplyPrecisionDefenseComposition(const FVector& RawPivot, FVector& CameraCentre, float& Distance, FRotator& Rotation, float& Shoulder, float RealDeltaTime);
    void ApplyAerialCounterComposition(const FVector& RawPivot, FVector& CameraCentre, float& Distance, FRotator& Rotation, float& Shoulder, float RealDeltaTime);
    void StartCombatImpulse(float Translation, float Rotation, float Duration, bool bDownward);
    void UpdateCombatImpulse(double Now);
    void StartSlamPushIn();
    void UpdateSlamPushIn(double Now, float RealDeltaTime);
    void ReleaseSlamPushIn(bool bImmediate);

    struct FMeshVisibilityState
    {
        TWeakObjectPtr<UMeshComponent> Mesh;
        bool bOriginalOwnerNoSee = false;
        bool bOriginalCastHiddenShadow = false;
    };
    TArray<FMeshVisibilityState> HiddenMeshes;

    TWeakObjectPtr<AActor> FocusTarget;
    TWeakObjectPtr<AActor> CombatThreat;
    double CombatStartedRealTime = 0.;
    double LastCombatUpdateRealTime = -1.;
    double LastCombatManualInputRealTime = -100.;
    float PrecisionHoldSeconds = 0.f;
    float CombatAimWeight = 0.f;
    float CombatYawOffset = 0.f;
    float AerialPitchOffset = 0.f;
    float AerialYawOffset = 0.f;
    float AerialAimWeight = 0.f;
    float AerialGroundZ = 0.f;
    float AerialEntryAxisYaw = 0.f;
    FVector SmoothedAerialEyeOffset = FVector::ZeroVector;
    FVector SmoothedAerialAimOffset = FVector::ZeroVector;
    bool bAerialShotInitialized = false;
    double ImpulseStartedRealTime = -1.;
    float ImpulseTranslationAmplitude = 0.f;
    float ImpulseRotationAmplitude = 0.f;
    float ImpulseDuration = 0.f;
    bool bImpulseDownward = false;
    double SlamPushStartedRealTime = -1.;
    double SlamPushReleaseRealTime = -1.;
    float SlamPushReleaseFrom = 0.f;
    float SlamPushManualWeight = 1.f;
    float SlamPushDistanceSnapshot = 0.f;
    float SlamPushAttackSnapshot = .09f;
    float SlamPushHoldSnapshot = .09f;
    float SlamPushRecoverySnapshot = .36f;
    bool bAerialHasRisen = false;
    bool bAerialLaunchImpactPlayed = false;
    bool bAerialSlamImpactPlayed = false;
    bool bCombatHadThreat = false;
    FVector FollowPivot = FVector::ZeroVector;
    FVector SmoothedLead = FVector::ZeroVector;
    FVector SmoothedFocusPoint = FVector::ZeroVector;
    FVector StableFocusAxis = FVector::ForwardVector;
    FVector LastOwnerLocation = FVector::ZeroVector;
    FMinimalViewInfo CachedView;
    float ViewYaw = 0.f;
    float ViewPitch = -12.f;
    float CurrentFOV = 84.f;
    float LastManualInputTime = -100.f;
    float LastFocusManualInputTime = -100.f;
    float OccludedTime = 0.f;
    float CircularOrbitWeight = 0.f;
    float RecenterRadius = 380.f;
    float LandingDip = 0.f;
    uint64 LastUpdatedFrame = MAX_uint64;
    bool bInitialized = false;
    bool bSprinting = false;
    bool bRecentering = false;
    bool bHasFocusBearing = false;
};
