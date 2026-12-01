#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiPrecisionFeedbackComponent.generated.h"
class UProceduralMeshComponent;
struct FHitResult;

/** Confirmed deflections own a bounded real-time contact beat, independent of world slow motion. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiPrecisionFeedbackComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiPrecisionFeedbackComponent();
    void Confirm(AActor* Threat,float HoldSeconds,const FHitResult* Hit = nullptr);
    void ConfirmTap(AActor* Threat,const FHitResult* Hit = nullptr);
    void ReleaseSlowMotion();
    virtual void TickComponent(float DeltaTime,ELevelTick Type,FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Precision", meta=(ClampMin="0.1", ClampMax="1")) float TimeScale = .25f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Precision") bool bSlowMotionActive = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Precision") FVector ContactPoint;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Precision") int32 ContactCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Precision") int32 RestoreCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Precision") int32 VisualTriangles = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tap Deflection", meta=(ClampMin=".02", ClampMax=".12", Units="s")) float TapHitStopSeconds = .065f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tap Deflection", meta=(ClampMin=".01", ClampMax=".2")) float TapTimeScale = .035f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tap Deflection", meta=(ClampMin=".12", ClampMax=".3", Units="s")) float TapTimeReleaseSeconds = .20f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Tap Deflection", meta=(ClampMin=".2", ClampMax=".6", Units="s")) float TapCloseupSeconds = .34f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Tap Deflection") int32 TapContactCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Tap Deflection") int32 HitStopCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Tap Deflection") bool bTapPresentation = false;
private:
    void BeginContact(AActor* Threat,float HoldSeconds,const FHitResult* Hit,bool bTap);
    double Started = -1.;
    float Hold = .24f, OriginalScale = 1.f, AppliedScale = 1.f;
    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Visual;
};
