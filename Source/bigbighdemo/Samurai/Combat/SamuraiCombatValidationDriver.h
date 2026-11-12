#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiCombatValidationDriver.generated.h"

class ASamuraiCharacter;
class ASamuraiTrainingTarget;
class UBoxComponent;
class UStaticMeshComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
struct FOnAttributeChangeData;

/** Isolated, transient integration fixture spawned only by -SamuraiCombatValidate. */
UCLASS(NotBlueprintable, Transient)
class BIGBIGHDEMO_API ASamuraiCombatValidationDriver : public AActor
{
    GENERATED_BODY()
public:
    ASamuraiCombatValidationDriver();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    bool Connect();
    void EnterStep(int32 NewStep);
    void AdvanceScenario();
    void Observe();
    void ResetPlayer();
    void Check(bool bPass, const FString& Message);
    void Capture(const TCHAR* Name);
    void OnScreenshotProcessed();
    void OnTargetHealthChanged(const FOnAttributeChangeData& Data);
    void OnPlayerWeaponHit(const FHitResult& Hit, int32 SwingId);
    UFUNCTION() void OnActionChanged(ESamuraiActionId Action, ESamuraiActionPhase Phase);
    void Finish();

    UPROPERTY() TObjectPtr<UBoxComponent> Floor;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> VisualFloor;
    TWeakObjectPtr<ASamuraiCharacter> Character;
    TWeakObjectPtr<ASamuraiCharacter> Attacker;
    TWeakObjectPtr<ASamuraiTrainingTarget> Target;
    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InputSubsystem;
    TWeakObjectPtr<const UInputAction> LightInputAction;
    FVector ArenaOrigin = FVector(0.f, -35000.f, 0.f);
    FVector StepStartLocation = FVector::ZeroVector;
    FVector ReferenceBladeLocation = FVector::ZeroVector;
    TArray<FString> Checks;
    TArray<FString> Events;
    TArray<int32> ComboSequence;
    TSet<FName> ActivatedAbilityClasses;
    TSet<int32> ObservedLayers;
    TMap<int32, int32> TargetContactsBySwing;
    FDelegateHandle ScreenshotHandle;
    FDelegateHandle TargetHealthHandle;
    FDelegateHandle WeaponHitHandle;
    FString CaptureDirectory;
    FString PendingCapturePath;
    float TotalElapsed = 0.f;
    float StepElapsed = 0.f;
    float CaptureWait = 0.f;
    float HealthBefore = 0.f;
    float TargetHealthBefore = 0.f;
    float MaximumBladeTravel = 0.f;
    float DodgeTravel = 0.f;
    float PhysicalDamageDelta = 0.f;
    float PhysicalMaximumDeltaSeconds = 0.f;
    int32 PhysicalContacts = 0;
    int32 Step = 0;
    int32 Substep = 0;
    int32 CancelScenario = 0;
    int32 PreviousAction = INDEX_NONE;
    int32 PreviousPhase = INDEX_NONE;
    int32 PhaseMask = 0;
    int32 LastBufferedAction = INDEX_NONE;
    int32 DamageEvents = 0;
    int32 DamageEventsBefore = 0;
    int32 Samples = 0;
    int32 Failures = 0;
    int32 CapturesCompleted = 0;
    bool bConnected = false;
    bool bFinished = false;
    bool bCaptureEnabled = false;
    bool bCapturePending = false;
    bool bAttackCaptured = false;
    bool bSkillCaptured = false;
    bool bBlockCaptured = false;
    bool bDodgeCaptured = false;
    bool bAllScanGatesValid = true;
    bool bHadBladePose = false;
    bool bObservedMontage = false;
    bool bObservedJump = false;
    bool bCleanupStayedIdle = true;
};
