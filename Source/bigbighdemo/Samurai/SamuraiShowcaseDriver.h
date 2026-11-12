#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SamuraiShowcaseDriver.generated.h"

class ASamuraiCharacter;
class APlayerController;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
struct FInputActionValue;

/** Opt-in rendered integration check. Spawned only by -Samurai3CShowcase in non-shipping builds. */
UCLASS(NotBlueprintable, Transient)
class BIGBIGHDEMO_API ASamuraiShowcaseDriver : public AActor
{
    GENERATED_BODY()
public:
    ASamuraiShowcaseDriver();
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
    bool ConnectInput();
    void EnterPhase(int32 NewPhase);
    void InjectPhaseInput(float DeltaSeconds);
    void Inject(FName Name, const FInputActionValue& Value);
    void ResetToStart();
    void Capture(const FString& Name);
    void OnScreenshotProcessed();
    void Check(bool bPass, const FString& Message);
    void ValidatePhase();
    void Finish();

    TWeakObjectPtr<ASamuraiCharacter> Character;
    TWeakObjectPtr<APlayerController> Controller;
    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> InputSubsystem;
    TMap<FName, TWeakObjectPtr<const UInputAction>> Actions;
    FDelegateHandle ScreenshotHandle;
    FVector StartLocation = FVector::ZeroVector;
    FRotator StartRotation = FRotator::ZeroRotator;
    FVector PhaseStartLocation = FVector::ZeroVector;
    FString CaptureDirectory;
    FString PendingCapturePath;
    TArray<FString> Checks;
    TArray<FString> Snapshots;
    float TotalElapsed = 0.f;
    float PhaseElapsed = 0.f;
    float CaptureWait = 0.f;
    float PhaseStartYaw = 0.f;
    int32 Phase = 0;
    int32 Failures = 0;
    int32 CapturesCompleted = 0;
    bool bConnected = false;
    bool bPhaseStarted = true;
    bool bPhaseCaptured = false;
    bool bPhaseValidated = false;
    bool bCapturePending = false;
    bool bFinished = false;
};
