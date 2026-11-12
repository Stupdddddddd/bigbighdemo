#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SamuraiAirborneValidationDriver.generated.h"

class ASamuraiTrainingTarget;
class ACharacter;
class APawn;
class UStaticMeshComponent;
class USamuraiAirborneReactionComponent;

/** Opt-in physical component fixture. GameMode/command line owns spawning it. */
UCLASS()
class BIGBIGHDEMO_API ASamuraiAirborneValidationDriver : public AActor
{
    GENERATED_BODY()
public:
    ASamuraiAirborneValidationDriver();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
private:
    void Enter(int32 NewStep);
    void Check(bool bPassed, const FString& Description);
    void Finish();
    void ResetTarget();
    void RecordCharacterSample(const TCHAR* Label);
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Floor;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Ceiling;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Wall;
    TWeakObjectPtr<ASamuraiTrainingTarget> Target;
    TWeakObjectPtr<APawn> Source;
    TWeakObjectPtr<AActor> ForeignSource;
    TWeakObjectPtr<ACharacter> CharacterTarget;
    TWeakObjectPtr<USamuraiAirborneReactionComponent> CharacterReaction;
    FVector Origin = FVector::ZeroVector;
    float StepElapsed = 0.f;
    float TotalElapsed = 0.f;
    float MaximumTop = 0.f;
    float MaximumX = 0.f;
    int32 StepIndex = 0;
    int32 Substep = 0;
    int32 Serial = 100;
    int32 Failures = 0;
    int32 Samples = 0;
    bool bFinished = false;
    TArray<FString> Checks;
    TArray<FString> CharacterSamples;
};
