#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SamuraiFocusTarget.generated.h"

class UStaticMeshComponent;
class USceneComponent;

/** A harmless, editable target for exercising the two-subject camera. No attack or AI dependencies. */
UCLASS(Blueprintable)
class BIGBIGHDEMO_API ASamuraiFocusTarget : public AActor
{
    GENERATED_BODY()

public:
    ASamuraiFocusTarget();
    UFUNCTION(BlueprintPure, Category="Samurai|Focus") FVector GetFocusPoint() const;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<USceneComponent> SceneRoot;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<UStaticMeshComponent> Body;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components") TObjectPtr<UStaticMeshComponent> Marker;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Focus") FVector FocusOffset = FVector(0.f, 0.f, 130.f);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Focus", meta=(ClampMin="10")) float FramingRadius = 90.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Samurai|Focus") bool bCanFocus = true;
};
