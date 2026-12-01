#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SamuraiEnemyAssetLibrary.generated.h"

class UAnimMontage;
class UAnimSequence;
class USamuraiEnemyMove;
class APlayerController;
class AActor;
class UWorld;
class ANavMeshBoundsVolume;
class UParticleSystem;

/** Narrow editor authoring/verification helpers for owned enemy assets. */
UCLASS()
class BIGBIGHDEMO_API USamuraiEnemyAssetLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()
public:
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool ConfigureComboDeflection(UAnimMontage* Montage, UAnimSequence* Clip);
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool ConfigurePlayerLightHit(UAnimMontage* Montage, UAnimSequence* Clip);
    /** Explicit combo migration: ten alternating rootless strikes with 80ms pose transitions. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool BuildMovingCombo(UAnimMontage* Montage, UAnimSequence* OwnedSequence, UAnimSequence* Left, UAnimSequence* Right);
    /** Explicit slam migration only; bounds emission of a project-owned duplicate. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool ConfigureSlamImpactParticle(UParticleSystem* ParticleSystem);
    /** Explicit Ultimate migration; root Z only, in a fresh owned duplicate. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool ApplySlamRootHeightCurve(UAnimSequence* Baseline, UAnimSequence* OwnedSequence,
        const TArray<float>& Times, const TArray<float>& Heights);
    /** Recompute read-only selection diagnostics from the owned, final root-motion montage. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool MeasureMoveRootMotion(USamuraiEnemyMove* Move);
    /** Editor only, explicit -SamuraiApplyEnemyAssets and /Game/SamuraiEnemy/ assets only.
     * Sets read-only segment positions through the engine's native API.
     */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool ConfigureMontage(UAnimMontage* Montage, const TArray<UAnimSequence*>& Clips,
        const TArray<float>& Starts, const TArray<float>& Ends, const TArray<float>& Rates);

    /** Explicit two-flag editor migration. Flattens the full montage timeline,
     * transfers authored pelvis XY to root, and compensates every direct root
     * child so component-space poses are preserved. Never modifies source clips.
     * OwnedSequence must be a project-owned duplicate with the same skeleton.
     * Output uses standard 120 fps; caller sets its montage segment rate to
     * output sequence length / original montage length to retain notify times.
     */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool BakeMontageRootMotion(UAnimMontage* SourceMontage, UAnimSequence* OwnedSequence,
        UAnimSequence* NeutralIdle);

    /** Explicit LowGrab editor migration only. Adds a smooth, designed forward
     * root-translation curve to an immutable owned baseline (mesh +Y). Times
     * are sequence seconds. Other bone tracks, curves and timing stay intact.
     * The caller supplies a fresh duplicate; this never edits the baseline.
     */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool ApplyLowGrabRootTranslationCurve(UAnimSequence* Baseline, UAnimSequence* OwnedSequence,
        const TArray<float>& Times, const TArray<float>& ForwardOffsets);

    /** Presentation migration: add a bounded horizontal attack trajectory to a
     * fresh owned root-motion duplicate. Bone poses and original timing remain.
     * Requires -SamuraiApplyEnemyAssets -SamuraiApplyBorisPresentation.
     */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool ApplyAttackRootTranslationCurve(UAnimSequence* Baseline, UAnimSequence* OwnedSequence,
        const TArray<float>& Times, const TArray<float>& ForwardOffsets);

    /** Strip the vendor Hit_Up body's global trajectory from an owned Air copy.
     * Actual launch physics supplies translation; original bone rotations and
     * relative poses remain. Only the explicit LowGrab migration may call it.
     */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool PrepareLowGrabAirPose(UAnimSequence* Source, UAnimSequence* OwnedSequence);

    /** Dedicated -SamuraiEnemyPIEValidate -SamuraiEnemyPIECapture sessions only. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Validation")
    static bool CapturePIEViewport(APlayerController* PlayerController, const FString& Filename, bool bIncludeUI = false);
    /** Explicit contact-validation PIE only. Routes pointer down/up through the
     * actual Slate widget path; never invokes Rematch or OnClicked directly. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Validation")
    static bool ClickPIEReplayButton(APlayerController* PlayerController);

    /** Explicit editor authoring for the separate Boris arena only. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Authoring")
    static bool BuildArenaNavigation(UWorld* World, ANavMeshBoundsVolume* Bounds);

    /** Read-only PIE query. Empty array means no complete path for this actor. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Validation")
    static TArray<FVector> QueryNavigationPath(UWorld* World, FVector Start, FVector End, AActor* PathContext);

    /** Editor-only read-only Cascade LOD audit. Returns JSON; never modifies a vendor particle package. */
    UFUNCTION(BlueprintCallable, Category="Enemy|Validation")
    static FString AuditParticleTrailTemplate(UParticleSystem* ParticleSystem);
};
