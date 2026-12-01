#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SamuraiCombatTypes.h"
#include "SamuraiCombatConfig.generated.h"

class UAnimSequence;
class UAnimMontage;

/** Each granted ability spec holds one definition as its SourceObject. */
UCLASS(BlueprintType, EditInlineNew, DefaultToInstanced)
class BIGBIGHDEMO_API USamuraiActionConfig : public UObject
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESamuraiActionId Id = ESamuraiActionId::None;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESamuraiActionLayer Layer = ESamuraiActionLayer::Basic;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TSoftObjectPtr<UAnimSequence> Animation;
    /** Authored montage phase notifies are the timing source when set. Animation is the legacy fallback. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation", meta=(ToolTip="Attack, skill and dodge timing is authored with Samurai Action Phase notifies on this montage. Move, Jump and held Block use Logic Fallback times.")) TSoftObjectPtr<UAnimMontage> Montage;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation", meta=(EditCondition="Id == ESamuraiActionId::Dodge")) TSoftObjectPtr<UAnimMontage> DodgeBackwardMontage;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation", meta=(EditCondition="Id == ESamuraiActionId::Dodge")) TSoftObjectPtr<UAnimMontage> DodgeLeftMontage;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation", meta=(EditCondition="Id == ESamuraiActionId::Dodge")) TSoftObjectPtr<UAnimMontage> DodgeRightMontage;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0.1")) float AnimationPlayRate = 1.25f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Logic Fallback", meta=(ClampMin="0", Units="s", ToolTip="Logic seconds for Move, Jump, Block and legacy actions without a montage. Ignored by montage timeline actions.")) float WindupDuration = 0.18f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Logic Fallback", meta=(ClampMin="0.01", Units="s", ToolTip="Logic seconds only. Move/Block hold until input release; Jump holds until landing. Ignored by montage timeline actions.")) float ActiveDuration = 0.34f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Logic Fallback", meta=(ClampMin="0", Units="s", ToolTip="Logic seconds for actions without a montage timeline. Montage recovery ends at its Samurai Action End notify.")) float RecoveryDuration = 0.4f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0")) float Damage = 20.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bScanWeapon = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Damage", meta=(ToolTip="Use Samurai Hit Window notify states inside the montage Active phase. When disabled, legacy actions scan throughout Active.")) bool bUseMontageHitWindows = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation", meta=(ToolTip="Reject the action unless its montage contains enabled animation root motion and the AnimInstance consumes montage root motion.")) bool bRequireAnimationRootMotion = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bAllowMovement = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cancel") bool bAllowRecoveryMoveCancel = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter", meta=(ClampMin="0", Units="cm")) float CounterLaunchHeight = 300.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter", meta=(ClampMin="0", Units="cm")) float CounterLaunchForward = 125.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter", meta=(ClampMin="0.01", Units="s")) float CounterRiseSeconds = .36f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter", meta=(ClampMin="0", Units="s")) float CounterHoldSeconds = .04f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter", meta=(ClampMin="0.01", Units="s")) float CounterSlamSeconds = .16f;
    /** Source-animation seconds. Only a successful physical Launch earns this moving close-up beat. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Hero Beat", meta=(ClampMin="0", Units="s")) float CounterHeroBeatStartSource = .40f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Hero Beat", meta=(ClampMin="0", Units="s")) float CounterHeroBeatEndSource = .76f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Hero Beat", meta=(ClampMin="0.001", Units="s")) float CounterHeroBeatRampSource = .04f;
    /** Multiplies each participating actor's original time dilation; never pauses the montage. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Hero Beat", meta=(ClampMin="0.2", ClampMax="1")) float CounterHeroBeatMinimumScale = .45f;
    /** Real-time escape hatch for the entire earned lift/descent clock, including a stalled montage. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Hero Beat", meta=(ClampMin="0.25", ClampMax="10", Units="s")) float CounterHeroBeatMaximumRealSeconds = 2.5f;
    /** Source seconds. End is clamped at least .05 source seconds before the first authored Slam window; no Slam disables the boost. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Descent", meta=(ClampMin="0", Units="s")) float CounterDescentBoostStartSource = .78f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Descent", meta=(ClampMin="0", Units="s")) float CounterDescentBoostEndSource = 1.14f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Descent", meta=(ClampMin="0.001", Units="s")) float CounterDescentBoostRampSource = .04f;
    /** Multiplies the same original actor dilation as Hero Beat; 1 disables descent acceleration. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Descent", meta=(ClampMin="1", ClampMax="2.5")) float CounterDescentBoostMaximumScale = 1.9f;
    /** Real seconds; only a confirmed damaging Slam contact starts this local hit stop. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Impact", meta=(ClampMin="0", ClampMax="0.15", Units="s")) float CounterSlamHitStopSeconds = .075f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Counter|Impact", meta=(ClampMin="0.01", ClampMax="1")) float CounterSlamTimeScale = .03f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Facing", meta=(ClampMin="0", Units="deg/s")) float WindupTurnRate = 360.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Facing", meta=(ClampMin="0", ClampMax="1")) float WindupSteerFraction = 0.65f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Facing", meta=(ClampMin="0", ClampMax="180", Units="deg")) float MaxWindupTurnDegrees = 60.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0")) float DodgeDistance = 420.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0")) float BlendIn = 0.08f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0")) float BlendOut = 0.12f;
    bool RequiresAnimation() const { return Id != ESamuraiActionId::Move && Id != ESamuraiActionId::Jump && Id != ESamuraiActionId::Block; }
};

UCLASS(BlueprintType)
class BIGBIGHDEMO_API USamuraiCombatConfig : public UDataAsset
{
    GENERATED_BODY()
public:
    USamuraiCombatConfig();
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced) TArray<TObjectPtr<USamuraiActionConfig>> Actions;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FSamuraiCancelRule> CancelMatrix;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0.01")) float InputBufferSeconds = 0.32f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0")) float ComboResetSeconds = 0.65f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) FName MontageSlot = TEXT("FullBody");
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense") TArray<TSoftObjectPtr<UAnimMontage>> GuardHitMontages;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="30", ClampMax="300", Units="cm/s")) float GuardMoveSpeed = 176.47f;
    /** Minimum stance presentation after a fresh RMB press. Release disables defense immediately; repress reuses the same action until this expires. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense|Guard Stability", meta=(ClampMin="0", ClampMax="0.3", Units="s")) float GuardMinimumActionSeconds = .16f;
    /** Short settle after the defensive window closes, then explicit follow-ups / movement may cancel the tail. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense|Guard Stability", meta=(ClampMin="0", ClampMax="0.2", Units="s")) float DefenseRecoveryCancelSeconds = .045f;
    /** Grounded CMC displacement caused by an ordinary blocked hit. Tap/precision successes do not recoil the player. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense|Block Recoil", meta=(ClampMin="0", ClampMax="75", Units="cm")) float BlockRecoilDistance = 55.f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense|Block Recoil", meta=(ClampMin="0.05", ClampMax="0.3", Units="s")) float BlockRecoilDuration = .18f;
    /** Short blade-clash close-up in real seconds; Counter starts when it ends. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense", meta=(ClampMin="0.03", ClampMax="0.5", Units="s")) float PrecisionHoldSeconds = .24f;
    // Tap-parry duration is derived from the Parry montage's Active interval and
    // playback rate at a fixed 2:1 ratio (10 / 5 reference frames at 60 Hz).
    /** Full horizontal cone centred on player facing. Applies only to tap parry; ordinary block and precision Counter retain their rules. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense|Tap Parry", meta=(ClampMin="0", ClampMax="360", Units="deg")) float TapParryConeDegrees = 120.f;
    /** One explicit LMB follow-up after confirmed RMB deflection; game seconds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Defense|Tap Parry", meta=(ClampMin=".3", ClampMax="2", Units="s")) float TapFollowupSeconds = 1.15f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Combat|Recovery", meta=(ClampMin="0", ClampMax=".2", Units="s")) float SkillRecoveryCancelSeconds = .06f;
    UFUNCTION(BlueprintCallable, CallInEditor, Category="Samurai|Combat") void BuildDefaultActions();
    USamuraiActionConfig* FindAction(ESamuraiActionId Id) const;
    ESamuraiActionResponse Evaluate(ESamuraiActionLayer CurrentLayer, ESamuraiActionPhase Phase, ESamuraiActionLayer IncomingLayer) const;
};
