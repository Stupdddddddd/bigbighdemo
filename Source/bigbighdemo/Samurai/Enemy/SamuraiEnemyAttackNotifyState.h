#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimNotifies/AnimNotify.h"
#include "SamuraiEnemyAttackNotifyState.generated.h"

/** Timeline marker; the attack component confirms a walkable floor after contact resolution. */
UCLASS(meta=(DisplayName="Enemy Ground Impact"))
class BIGBIGHDEMO_API USamuraiEnemyGroundImpact : public UAnimNotify
{
    GENERATED_BODY()
public:
    virtual FString GetNotifyName_Implementation() const override { return TEXT("Enemy Ground Impact (floor confirmed)"); }
};

/** Authored contact interval, consumed from the active montage timeline by the attack component.
 * No per-enemy state is kept on this shared asset object. */
UCLASS(meta=(DisplayName="Enemy Hit Window"))
class BIGBIGHDEMO_API USamuraiEnemyHitWindow : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    USamuraiEnemyHitWindow();
    /** All windows with this group hit each target at most once during the move. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Hit") FName HitGroup = TEXT("Hit1");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Hit") FName SocketName = TEXT("hand_r");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Hit", meta=(Units="cm")) FVector SocketOffset = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Hit", meta=(ClampMin="1", ClampMax="50", Units="cm")) float Radius = 16.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Hit", meta=(ClampMin="0.01")) float DamageMultiplier = 1.f;
    virtual FString GetNotifyName_Implementation() const override;
};

/** Move-local RMB-held + LMB precision interval. RMB-only tap uses the same centre and exactly 1.5x duration.
 * Leave a quarter of this interval's duration free on either side inside the montage; an expanded interval
 * outside the montage is rejected instead of clipped. Missing this notify disables both parries.
 * The corresponding player window and a physical contact must also agree. */
UCLASS(meta=(DisplayName="Enemy Precision Parry Window (Tap x1.5)"))
class BIGBIGHDEMO_API USamuraiEnemyPrecisionParryWindow : public UAnimNotifyState
{
    GENERATED_BODY()
public:
    USamuraiEnemyPrecisionParryWindow();
    virtual FString GetNotifyName_Implementation() const override;
};
