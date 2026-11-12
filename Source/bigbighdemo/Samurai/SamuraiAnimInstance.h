#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "SamuraiAnimInstance.generated.h"

class UAnimSequence;

/** A complete native locomotion graph for the pack's original UE4 samurai skeleton.
 *  Locomotion uses in-place poses; action montage Root Motion drives the capsule
 *  through CharacterMovementComponent.
 *  Assign this class directly to Mesh.AnimClass (an empty AnimBP is not required).
 *  GAS action montages use the FullBody slot with standard montage blends.
 */
UCLASS(Transient, Blueprintable)
class BIGBIGHDEMO_API USamuraiAnimInstance : public UAnimInstance
{
    GENERATED_BODY()
public:
    USamuraiAnimInstance();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> Idle;
    /** Clockwise actor-local directions: F, FR, R, BR, B, BL, L, FL. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TArray<TObjectPtr<UAnimSequence>> WalkDirections;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TArray<TObjectPtr<UAnimSequence>> RunDirections;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Guard")
    TObjectPtr<UAnimSequence> GuardIdle;
    /** Left-guard walking clips, clockwise F, FR, R, BR, B, BL, L, FL. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Guard")
    TArray<TObjectPtr<UAnimSequence>> GuardWalkDirections;
    /** Authored Root-clip travel / duration, corresponding to GuardWalkDirections. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Guard")
    TArray<float> GuardWalkReferenceSpeeds;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> Sprint;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> ForwardWalk;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> ForwardRun;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> WalkStart;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> RunStart;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> WalkStop;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> RunStop;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> JumpStart;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> FallLoop;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Animations")
    TObjectPtr<UAnimSequence> Land;

    /** Reference capture speeds, independent of gameplay's maximum speeds. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Tuning", meta=(ClampMin="20"))
    float WalkReferenceSpeed = 221.67f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Tuning", meta=(ClampMin="100"))
    float RunReferenceSpeed = 505.62f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Tuning", meta=(ClampMin="200"))
    float SprintReferenceSpeed = 666.67f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Tuning", meta=(ClampMin="20"))
    float StrafeWalkReferenceSpeed = 176.47f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Tuning", meta=(ClampMin="100"))
    float StrafeRunReferenceSpeed = 375.f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Tuning", meta=(ClampMin="0.03", ClampMax="0.3"))
    float TransitionBlendTime = 0.12f;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Tuning")
    bool bEnableFootIK = true;
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Samurai|Tuning", meta=(ClampMin="0", ClampMax="25"))
    float FootSoleHeight = 13.5f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Runtime")
    float GroundSpeed = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Runtime")
    float MovementDirection = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Runtime")
    bool bInAir = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Runtime")
    bool bGuarding = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Runtime")
    FName LocomotionState = TEXT("Idle");

protected:
    virtual void NativeInitializeAnimation() override;
    virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
    virtual void DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) override;
};
