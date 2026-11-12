#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SamuraiValidationDriver.generated.h"

/** Opt-in packaged/editor-game smoke test. Only spawned with -Samurai3CValidate. */
UCLASS(NotBlueprintable, Transient)
class ASamuraiValidationDriver : public AActor
{
    GENERATED_BODY()
public:
    ASamuraiValidationDriver();
    virtual void Tick(float DeltaSeconds) override;
private:
    void Check(bool bCondition, const FString& Message);
    void Finish();
    // A synchronous analytic collider keeps the fixture independent of mesh/DDC work.
    UPROPERTY() TObjectPtr<class UBoxComponent> Floor;
    TWeakObjectPtr<class ASamuraiCharacter> Character;
    TWeakObjectPtr<class ASamuraiFocusTarget> FocusTarget;
    FVector PhaseStart = FVector::ZeroVector;
    FVector InitialPelvis = FVector::ZeroVector;
    float Elapsed = 0.f;
    float PeakSpeed = 0.f;
    float MaximumPelvisChange = 0.f;
    float PeakJumpZ = 0.f;
    int32 Phase = -1;
    int32 Failures = 0;
    int32 Samples = 0;
    bool bFinished = false;
    TArray<FString> Results;
};
