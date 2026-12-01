#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SamuraiEnemyAnimInstance.generated.h"

class UAnimSequence;

/** Small native locomotion graph, independent of the vendor player Blueprint.
 * Four directional jogs blend under the FullBody attack/reaction montage slot.
 * Assign directly as the enemy mesh's AnimClass; no generated AnimBP is required.
 */
UCLASS(Transient, Blueprintable)
class BIGBIGHDEMO_API USamuraiEnemyAnimInstance : public UAnimInstance
{
    GENERATED_BODY()
public:
    USamuraiEnemyAnimInstance();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation")
    TObjectPtr<UAnimSequence> Idle;

    /** Clockwise actor-local directions: forward, right, backward, left. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation")
    TArray<TObjectPtr<UAnimSequence>> JogDirections;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="20"))
    float JogReferenceSpeed = 400.f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="0.01", ClampMax="0.5"))
    float LocomotionBlendSeconds = .12f;

    /** Time to remove about 95% of an input change. Does not alter movement. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="0.01", ClampMax="0.5"))
    float LocomotionSpeedFilterSeconds = .10f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="0.01", ClampMax="0.5"))
    float LocomotionDirectionFilterSeconds = .16f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="0.01", ClampMax="0.5"))
    float LocomotionRateFilterSeconds = .12f;

    /** Real cm/s thresholds: enter jogging above Start, settle to idle below Stop. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="1", ClampMax="100"))
    float LocomotionStartSpeed = 25.f;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="0", ClampMax="100"))
    float LocomotionStopSpeed = 10.f;

    /** Below this real speed, keep the last meaningful travel direction. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="1", ClampMax="100"))
    float LocomotionDirectionHoldSpeed = 20.f;

    /** Idle-to-jog pose blend reaches full weight at this filtered real speed. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Animation", meta=(ClampMin="20", ClampMax="200"))
    float LocomotionFullJogSpeed = 80.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    float GroundSpeed = 0.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    float MovementDirection = 0.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    float FilteredGroundSpeed = 0.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    float FilteredMovementDirection = 0.f;

    /** False when montage/root-motion/reaction/falling owns physical movement.
     * GroundSpeed remains the raw measured speed even while this is false. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    bool bLocomotionAllowed = false;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    bool bLocomotionMoving = false;

    /** Actual evaluated directional-run node values, for stride matching and validation. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    float CurrentJogPlayRate = 1.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    float CurrentJogWeight = 0.f;

    /** Final normalized pose weights, ordered Idle / Forward / Right / Backward / Left. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    TArray<float> EvaluatedLocomotionWeights;

    /** One continuous clock shared by all four directional clips, held at rest. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation")
    float NormalizedGaitPhase = 0.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation|Light Hit")
    float LightHitReactionEnvelope = 0.f;

    /** Actual component-space deltas emitted by the evaluated bone-control nodes, not their input values. */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation|Light Hit")
    FRotator LastLightHitSpineRotation = FRotator::ZeroRotator;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation|Light Hit")
    FRotator LastLightHitChestRotation = FRotator::ZeroRotator;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation|Light Hit")
    FRotator LastLightHitRootRotation = FRotator::ZeroRotator;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation|Light Hit")
    FVector LastLightHitRootTranslation = FVector::ZeroVector;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation|Light Hit")
    bool bLightHitBonesValid = false;

    /** Number of bone controls that emitted a non-zero rotation in the last pose evaluation (0-3). */
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Enemy|Animation|Light Hit")
    int32 AppliedLightHitBoneCount = 0;

protected:
    virtual void NativeInitializeAnimation() override;
    virtual void NativePostEvaluateAnimation() override;
    virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
    virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
};
