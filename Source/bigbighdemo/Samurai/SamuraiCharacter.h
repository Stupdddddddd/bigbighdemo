#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "AbilitySystemInterface.h"
#include "SamuraiCharacter.generated.h"

class USamuraiCameraComponent;
class UInputAction;
class UInputMappingContext;
class UAbilitySystemComponent;
class USamuraiCombatComponent;
class USamuraiCombatAttributeSet;
class USamuraiWeaponTraceComponent;
class UStaticMeshComponent;
struct FInputActionValue;

/** Independent third-person template character. Movement owns the capsule; animation follows it. */
UCLASS(Blueprintable)
class BIGBIGHDEMO_API ASamuraiCharacter : public ACharacter, public IAbilitySystemInterface
{
    GENERATED_BODY()
public:
    ASamuraiCharacter(const FObjectInitializer& ObjectInitializer);
    virtual void Tick(float DeltaSeconds) override;
    virtual void PawnClientRestart() override;
    virtual void UnPossessed() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Landed(const FHitResult& Hit) override;
    virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Samurai|Combat") TObjectPtr<UAbilitySystemComponent> AbilitySystem;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Samurai|Combat") TObjectPtr<USamuraiCombatComponent> Combat;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Samurai|Combat") TObjectPtr<USamuraiCombatAttributeSet> CombatAttributes;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Samurai|Combat") TObjectPtr<USamuraiWeaponTraceComponent> WeaponTrace;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Samurai|Combat") TObjectPtr<UStaticMeshComponent> WeaponMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Samurai|Camera")
    TObjectPtr<USamuraiCameraComponent> SamuraiCamera;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Movement", meta=(ClampMin="50"))
    float WalkSpeed = 220.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Movement", meta=(ClampMin="50"))
    float RunSpeed = 505.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Movement", meta=(ClampMin="50"))
    float SprintSpeed = 667.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Movement", meta=(ClampMin="50"))
    float StrafeSpeed = 375.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Movement", meta=(ClampMin="90"))
    float FreeTurnRate = 900.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Movement", meta=(ClampMin="90"))
    float FocusTurnRate = 720.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Input", meta=(ClampMin="0.01"))
    float MouseSensitivity = 0.12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Input", meta=(ClampMin="10"))
    float GamepadLookRate = 165.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Input")
    bool bInvertLookY = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Animation", meta=(ClampMin="0.03", ClampMax="0.3"))
    float LocomotionBlendTime = 0.12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Animation")
    bool bEnableFootPlacement = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Animation", meta=(ClampMin="0", ClampMax="25", Units="cm"))
    float FootSoleHeight = 13.5f;

    UPROPERTY(BlueprintReadOnly, Category="Samurai|Movement")
    FVector2D MoveInput = FVector2D::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category="Samurai|Movement")
    bool bSprintHeld = false;
    UPROPERTY(BlueprintReadOnly, Category="Samurai|Movement")
    bool bWalkToggled = false;
    UPROPERTY(BlueprintReadOnly, Category="Samurai|Debug")
    bool bShowMovementDebug = false;

    UFUNCTION(BlueprintPure, Category="Samurai|Movement")
    bool IsFocusMoving() const;
    UFUNCTION(BlueprintPure, Category="Samurai|Movement")
    float GetDesiredMaxSpeed() const;
    UFUNCTION(BlueprintCallable, Category="Samurai|Input")
    void SetMovementInput(FVector2D Value);
    UFUNCTION(BlueprintCallable, Category="Samurai|Input")
    void SetSprintHeld(bool bHeld);

protected:
    virtual void BeginPlay() override;
    virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
private:
    void CreateInputMapping();
    void AddInputMapping();
    void RemoveInputMapping();
    void Move(const FInputActionValue& Value);
    void StopMove(const FInputActionValue& Value);
    void MouseLook(const FInputActionValue& Value);
    void StickLook(const FInputActionValue& Value);
    void SprintPressed();
    void SprintReleased();
    void ToggleWalk();
    void ToggleFocus();
    void FocusPrevious();
    void FocusNext();
    void RecenterCamera();
    void ToggleDebug();
    void JumpPressed();
    void JumpReleased();
    void LightAttackPressed();
    void SkillPressed();
    void BlockPressed();
    void BlockReleased();
    void DodgePressed();
    void ToggleGuardPractice();

    UPROPERTY(Transient) TObjectPtr<UInputMappingContext> RuntimeMapping;
    UPROPERTY(Transient) TArray<TObjectPtr<UInputAction>> RuntimeActions;
    TWeakObjectPtr<class UEnhancedInputLocalPlayerSubsystem> MappingSubsystem;
};
