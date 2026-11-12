#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "SamuraiWeaponTraceComponent.generated.h"

class USceneComponent;
struct FCollisionQueryParams;

DECLARE_MULTICAST_DELEGATE_TwoParams(FSamuraiWeaponHitSignature, const FHitResult&, int32);

/** Reports blade contacts during an explicitly opened action window. Damage belongs to the ability. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiWeaponTraceComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiWeaponTraceComponent();
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Deactivate() override;

    /** NAME_None uses the source component frame; named sockets/bones must actually exist. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Weapon")
    void ConfigureBlade(USceneComponent* Source, FName BaseSocket, FVector BaseOffset, FName TipSocket, FVector TipOffset);
    /** Open one authored hit window inside Active. A repeated call with the same live ID is idempotent. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Weapon") void BeginSwing(int32 SwingId);
    /** Required on window end, Active exit, cancellation, action replacement and owner death. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Weapon") void EndSwing();
    /** Unequip also removes the source and its tick prerequisites. */
    UFUNCTION(BlueprintCallable, Category="Samurai|Weapon") void ClearWeapon();
    UFUNCTION(BlueprintPure, Category="Samurai|Weapon") bool IsSwingActive() const { return bSwingActive; }

    FSamuraiWeaponHitSignature OnWeaponHit;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Weapon|Trace", meta=(ClampMin="0.5", Units="cm")) float TraceRadius = 4.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Weapon|Trace") TEnumAsByte<ECollisionChannel> TraceChannel = ECC_Visibility;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Weapon|Trace") bool StopAtBlockingWorld = true;
    /** A teleport is not a sword swing. Exceeding this closes the window instead of damaging a corridor. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Weapon|Trace", meta=(ClampMin="100", Units="cm")) float MaximumTrackedDisplacement = 1000.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Weapon|Debug") bool bDrawDebug = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Weapon|Debug", meta=(ClampMin="0", ClampMax="5")) float DebugLifetime = 0.15f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Weapon|Debug") int32 CurrentSwingId = INDEX_NONE;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Weapon|Debug") int32 UniqueHitCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|Weapon|Debug") int32 LastSweepCount = 0;

private:
    struct FBladePose
    {
        FVector Base = FVector::ZeroVector;
        FVector Tip = FVector::ZeroVector;
        FQuat BaseRotation = FQuat::Identity;
        FVector LocalBlade = FVector::ZeroVector;
    };

    bool ReadBladePose(FBladePose& OutPose) const;
    void SweepSegment(const FVector& From, const FVector& To, float Radius, uint64 ExpectedSerial);
    bool HasClearDamagePath(const FHitResult& Hit) const;
    void FillIgnoredActors(FCollisionQueryParams& Query) const;
    void RemovePosePrerequisites();
    static FVector SampleBlade(const FBladePose& Previous, const FBladePose& Current, float TimeAlpha, float BladeAlpha);

    TWeakObjectPtr<USceneComponent> TraceSource;
    TArray<TWeakObjectPtr<UActorComponent>> PosePrerequisites;
    TSet<TWeakObjectPtr<AActor>> HitActors;
    FName BladeBaseSocket = NAME_None;
    FName BladeTipSocket = NAME_None;
    FVector BladeBaseOffset = FVector::ZeroVector;
    FVector BladeTipOffset = FVector::ZeroVector;
    FBladePose PreviousPose;
    uint64 StateSerial = 0;
    bool bSwingActive = false;
    bool bHasPreviousPose = false;
};
