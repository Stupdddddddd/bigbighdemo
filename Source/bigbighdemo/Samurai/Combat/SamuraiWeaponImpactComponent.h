#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiWeaponImpactComponent.generated.h"

class USkeletalMeshComponent;
class UProceduralMeshComponent;
class UMaterialInterface;

/** Short sword cuts, earned only by confirmed positive damage and anchored to the victim's hit region. */
UCLASS(ClassGroup=(Samurai), meta=(BlueprintSpawnableComponent))
class BIGBIGHDEMO_API USamuraiWeaponImpactComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USamuraiWeaponImpactComponent();
    virtual void BeginPlay() override;
    virtual void TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    void ConfirmHit(const FHitResult& Hit, int32 Serial, FName Group, ESamuraiActionId Action);
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Sword Impact", meta=(ClampMin="30", ClampMax="250", Units="cm")) float SlashLength = 180.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Sword Impact", meta=(ClampMin="2", ClampMax="20", Units="cm")) float SlashWidth = 8.f;
    /** Clearance beyond the camera-facing surface of the contacted physics body. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Sword Impact", meta=(ClampMin="2", ClampMax="35", Units="cm")) float SurfaceClearance = 14.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Sword Impact", meta=(ClampMin=".08", ClampMax=".4", Units="s")) float SlashLifetime = .24f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Sword Impact") int32 SlashCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Sword Impact") int32 ActiveSlashCount = 0;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Sword Impact") FVector LastSlashPoint = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Sword Impact") FVector LastSlashDirection = FVector::ZeroVector;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Sword Impact") FName LastSlashBone;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Sword Impact") FName LastSurfaceBone;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Sword Impact") float LastSurfaceOffset = 0.f;
private:
    struct FCut
    {
        TWeakObjectPtr<USkeletalMeshComponent> Mesh;
        FName Bone;
        FVector Point;
        FName SurfaceBone;
        FBox SurfaceBounds;
        float Angle;
        double Started;
    };
    TArray<FCut> Cuts;
    TMap<TWeakObjectPtr<AActor>, TSet<FName>> SeenGroups;
    int32 SeenSerial = INDEX_NONE;
    UPROPERTY(Transient) TObjectPtr<UProceduralMeshComponent> Visual;
    UPROPERTY(Transient) TObjectPtr<UMaterialInterface> Material;
};
