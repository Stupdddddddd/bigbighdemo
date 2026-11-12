#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SamuraiSkillValidationDriver.generated.h"

class ASamuraiCharacter;
class ASamuraiTrainingTarget;
class UBoxComponent;
class UAnimMontage;
struct FOnAttributeChangeData;

/** Isolated real-animation/root-motion and authored hit-window tests; -SamuraiSkillValidate only. */
UCLASS(NotBlueprintable, Transient)
class BIGBIGHDEMO_API ASamuraiSkillValidationDriver : public AActor
{
    GENERATED_BODY()
public:
    ASamuraiSkillValidationDriver();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    bool Connect();
    void ResetFixture();
    void EnterStep(int32 NewStep);
    void AdvanceScenario();
    void Observe();
    bool CreateMultiWindowMontage();
    void FollowBladeForBudgetFixture();
    void OnTargetHealthChanged(const FOnAttributeChangeData& Change);
    void OnWeaponHit(const FHitResult& Hit, int32 SwingId);
    void Check(bool bPass, const FString& Message);
    void Finish();

    UPROPERTY() TObjectPtr<UBoxComponent> Floor;
    UPROPERTY() TObjectPtr<UBoxComponent> Wall;
    UPROPERTY() TObjectPtr<UAnimMontage> SavedMontage;
    UPROPERTY() TObjectPtr<UAnimMontage> MultiWindowMontage;
    UPROPERTY() TObjectPtr<UAnimMontage> PausedMontage;
    TWeakObjectPtr<ASamuraiCharacter> Character;
    TWeakObjectPtr<ASamuraiTrainingTarget> Target;
    FDelegateHandle HealthHandle;
    FDelegateHandle HitHandle;
    FVector ArenaOrigin = FVector(0.f,-55000.f,0.f);
    FVector StartLocation = FVector::ZeroVector;
    FVector CheckpointLocation = FVector::ZeroVector;
    FVector ExpectedTravel = FVector::ZeroVector;
    FVector FreeTravel = FVector::ZeroVector;
    FVector TravelDirection = FVector::ForwardVector;
    TArray<FString> Checks;
    TArray<FString> DamageSamples;
    TSet<int32> ContactSwings;
    TSet<int32> ContactWindows;
    float TotalElapsed = 0.f;
    float StepElapsed = 0.f;
    float SubstepTime = 0.f;
    float PausedPosition = 0.f;
    float MaximumPauseDrift = 0.f;
    float MaximumCancelDrift = 0.f;
    float MaximumWallAlong = 0.f;
    float WallDistance = 0.f;
    float HealthBefore = 0.f;
    float SingleDamage = 0.f;
    float MultiDamage = 0.f;
    float SingleMultiplier = 1.f;
    int32 Step = 0;
    int32 Substep = 0;
    int32 Samples = 0;
    int32 Failures = 0;
    int32 DamageEvents = 0;
    int32 Contacts = 0;
    int32 SingleContacts = 0;
    int32 MultiContacts = 0;
    int32 ActiveGapSamples = 0;
    bool bConnected = false;
    bool bFinished = false;
    bool bWindowGatesValid = true;
    bool bPauseStable = true;
    bool bCancelledClean = true;
    bool bNoSyntheticRootMotion = true;
    bool bContactSerialsValid = true;
};
