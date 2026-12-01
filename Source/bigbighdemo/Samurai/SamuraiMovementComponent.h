#pragma once
#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "SamuraiMovementComponent.generated.h"

UCLASS()
class BIGBIGHDEMO_API USamuraiMovementComponent : public UCharacterMovementComponent
{
    GENERATED_BODY()
public:
    USamuraiMovementComponent();
    virtual float GetMaxSpeed() const override;
    virtual float GetMaxAcceleration() const override;
    virtual void ApplyVelocityBraking(float DeltaTime, float Friction, float BrakingDeceleration) override;
    virtual void UpdateVelocityBeforeMovement(float DeltaSeconds) override;
    virtual void PhysicsRotation(float DeltaTime) override;
    void BeginAerialRootMotion(int32 ActionSerial);
    void EndAerialRootMotion(int32 ActionSerial);
    UFUNCTION(BlueprintPure, Category="Samurai|Combat") bool IsAerialRootMotionActive() const { return AerialRootSerial != INDEX_NONE; }
private:
    int32 AerialRootSerial = INDEX_NONE;
    bool bPreviousMoveHadAnimationRootMotion = false;
};
