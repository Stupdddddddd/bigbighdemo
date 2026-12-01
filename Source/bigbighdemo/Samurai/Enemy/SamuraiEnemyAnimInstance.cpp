#include "SamuraiEnemyAnimInstance.h"
#include "SamuraiEnemyCharacter.h"
#include "SamuraiEnemyConfig.h"
#include "SamuraiEnemyAttackComponent.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeSpaceConversions.h"
#include "Animation/AnimNode_SequencePlayer.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AnimNodes/AnimNode_SequenceEvaluator.h"
#include "AnimNodes/AnimNode_Slot.h"
#include "BoneControllers/AnimNode_ModifyBone.h"
#include "AnimationRuntime.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace SamuraiEnemyAnimation
{
    constexpr int32 Count = 5;

    struct FMovingAttackSlot : FAnimNode_Slot
    {
        FBoneReference Spine;
        TArray<float> BoneWeights;

        FMovingAttackSlot()
        {
            SlotName = TEXT("UpperBody");
            bAlwaysUpdateSourcePose = true;
            Spine.BoneName = TEXT("spine_01");
        }

        virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override
        {
            FAnimNode_Slot::CacheBones_AnyThread(Context);
            const FBoneContainer& Bones = Context.AnimInstanceProxy->GetRequiredBones();
            Spine.Initialize(Bones);
            BoneWeights.Init(0.f, Bones.GetCompactPoseNumBones());
            if (!Spine.IsValidToEvaluate(Bones)) { return; }
            const FCompactPoseBoneIndex SpineIndex = Spine.GetCompactPoseIndex(Bones);
            for (int32 Index = 0; Index < BoneWeights.Num(); ++Index)
            {
                int32 Depth = 0;
                for (FCompactPoseBoneIndex Parent(Index); Parent.GetInt() != INDEX_NONE;
                    Parent = Bones.GetParentBoneIndex(Parent), ++Depth)
                {
                    if (Parent == SpineIndex)
                    {
                        // Spread the hit across the three spine joints instead
                        // of creating a sharp hinge directly above the pelvis.
                        BoneWeights[Index] = FMath::Min(1.f, (Depth + 1.f) / 3.f);
                        break;
                    }
                }
            }
        }

        virtual void Evaluate_AnyThread(FPoseContext& Output) override
        {
            if (WeightData.SlotNodeWeight <= ZERO_ANIMWEIGHT_THRESH)
            {
                Source.Evaluate(Output);
                return;
            }
            FPoseContext Base(Output);
            Source.Evaluate(Base);
            const FAnimationPoseData SourceData(Base);
            FAnimationPoseData OutputData(Output);
            Output.AnimInstanceProxy->SlotEvaluatePose(SlotName, SourceData, WeightData.SourceWeight,
                OutputData, WeightData.SlotNodeWeight, WeightData.TotalNodeWeight);
            for (FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
            {
                const float Weight = BoneWeights.IsValidIndex(Bone.GetInt()) ? BoneWeights[Bone.GetInt()] : 0.f;
                if (Weight <= 0.f) { Output.Pose[Bone] = Base.Pose[Bone]; }
                else if (Weight < 1.f)
                {
                    FTransform Mixed;
                    Mixed.Blend(Base.Pose[Bone], Output.Pose[Bone], Weight);
                    Output.Pose[Bone] = Mixed;
                }
            }
            Output.Pose.NormalizeRotations();
        }
    };



    struct FLocomotionNode : FAnimNode_Base
    {
        FAnimNode_SequencePlayer_Standalone IdlePlayer;
        FAnimNode_SequenceEvaluator_Standalone Directions[Count - 1];
        bool bHasDirectionClip[Count - 1] = {};
        float Weights[Count] = {1.f, 0.f, 0.f, 0.f, 0.f};
        float EvaluatedWeights[Count] = {1.f, 0.f, 0.f, 0.f, 0.f};
        float Speed = 0.f;
        float Direction = 0.f;
        float ReferenceSpeed = 400.f;
        float BlendSeconds = .12f;
        float SpeedFilterSeconds = .10f;
        float DirectionFilterSeconds = .16f;
        float RateFilterSeconds = .12f;
        float StartSpeed = 25.f;
        float StopSpeed = 10.f;
        float DirectionHoldSpeed = 20.f;
        float FullJogSpeed = 80.f;
        float FilteredSpeed = 0.f;
        float FilteredDirection = 0.f;
        float EvaluatedJogPlayRate = 0.f;
        float GaitPhase = 0.f;
        bool bAllowed = false;
        bool bMoving = false;
        bool bDirectionInitialized = false;

        FAnimNode_Base& Player(int32 Index) { return Index == 0 ? static_cast<FAnimNode_Base&>(IdlePlayer) : Directions[Index - 1]; }
        UAnimSequenceBase* Sequence(int32 Index) const { return Index == 0 ? IdlePlayer.GetSequence() : Directions[Index - 1].GetSequence(); }

        static float FilterAlpha(float DeltaSeconds, float Seconds)
        {
            return 1.f - FMath::Exp(-FMath::Max(0.f, DeltaSeconds) * 3.f / FMath::Max(.01f, Seconds));
        }

        void Configure(const USamuraiEnemyAnimInstance& Anim)
        {
            IdlePlayer.SetSequence(Anim.Idle);
            IdlePlayer.SetLoopAnimation(true);
            for (int32 I = 1; I < Count; ++I)
            {
                UAnimSequence* Clip = Anim.JogDirections.IsValidIndex(I - 1) ? Anim.JogDirections[I - 1].Get() : nullptr;
                bHasDirectionClip[I - 1] = Clip && Clip->GetPlayLength() > SMALL_NUMBER;
                Directions[I - 1].SetSequence(Clip);
                Directions[I - 1].SetTeleportToExplicitTime(true);
                Directions[I - 1].SetReinitializationBehavior(ESequenceEvalReinit::NoReset);
                Directions[I - 1].SetGroupMethod(EAnimSyncMethod::DoNotSync);
            }
        }

        virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override
        {
            FilteredSpeed = 0.f;
            FilteredDirection = 0.f;
            EvaluatedJogPlayRate = 0.f;
            GaitPhase = 0.f;
            bMoving = false;
            bDirectionInitialized = false;
            for (int32 I = 0; I < Count; ++I)
            {
                EvaluatedWeights[I] = Weights[I] = I == 0 ? 1.f : 0.f;
                Player(I).Initialize_AnyThread(Context);
            }
        }

        virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override
        {
            for (int32 I = 0; I < Count; ++I) Player(I).CacheBones_AnyThread(Context);
        }

        virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override
        {
            const float Dt = FMath::Max(0.f, Context.GetDeltaTime());
            const float InputSpeed = bAllowed ? Speed : 0.f;
            FilteredSpeed = FMath::Lerp(FilteredSpeed, InputSpeed, FilterAlpha(Dt, SpeedFilterSeconds));
            if (FilteredSpeed < .01f) FilteredSpeed = 0.f;
            // Hysteresis uses measured speed; the filtered value only lets an
            // actual stop settle over the short blend, never inventing motion.
            if (!bAllowed || (bMoving && InputSpeed <= StopSpeed && FilteredSpeed <= StopSpeed)) bMoving = false;
            else if (!bMoving && InputSpeed >= StartSpeed) bMoving = true;
            if (bAllowed && InputSpeed >= DirectionHoldSpeed)
            {
                if (!bDirectionInitialized)
                {
                    FilteredDirection = Direction;
                    bDirectionInitialized = true;
                }
                else FilteredDirection = FMath::UnwindDegrees(FilteredDirection
                    + FMath::FindDeltaAngleDegrees(FilteredDirection, Direction) * FilterAlpha(Dt, DirectionFilterSeconds));
            }
            const float MovingWeight = bMoving ? FMath::Clamp(FilteredSpeed / FullJogSpeed, 0.f, 1.f) : 0.f;
            const float Sector = FMath::Fmod(FilteredDirection + 360.f, 360.f) / 90.f;
            const int32 A = FMath::FloorToInt(Sector) % 4;
            const int32 B = (A + 1) % 4;
            const float Fraction = Sector - FMath::FloorToFloat(Sector);
            float Desired[Count] = {1.f - MovingWeight, 0.f, 0.f, 0.f, 0.f};
            Desired[A + 1] += MovingWeight * (1.f - Fraction);
            Desired[B + 1] += MovingWeight * Fraction;
            // Missing directional clips degrade to the real idle pose, rather
            // than evaluating a null/reference pose or giving it gait timing.
            for (int32 I = 1; I < Count; ++I)
                if (!bHasDirectionClip[I - 1]) { Desired[0] += Desired[I]; Desired[I] = 0.f; }
            const float Blend = FilterAlpha(Dt, BlendSeconds);
            const float Rate = bMoving ? FMath::Clamp(FilteredSpeed / ReferenceSpeed, 0.f, 1.5f) : 0.f;
            EvaluatedJogPlayRate = FMath::Lerp(EvaluatedJogPlayRate, Rate, FilterAlpha(Dt, RateFilterSeconds));
            if (EvaluatedJogPlayRate < .0001f) EvaluatedJogPlayRate = 0.f;
            float JogLength = 0.f;
            float JogWeight = 0.f;
            for (int32 I = 0; I < Count; ++I)
            {
                Weights[I] = FMath::Lerp(Weights[I], Desired[I], Blend);
                if (I > 0 && bHasDirectionClip[I - 1])
                {
                    JogWeight += Weights[I];
                    JogLength += Weights[I] * Sequence(I)->GetPlayLength();
                }
            }
            // There is no changing sync-group leader. All directional poses
            // share this normalized clock even across a stop or a turn. Use a
            // weighted duration because the lateral and forward clips differ.
            if (JogWeight > ZERO_ANIMWEIGHT_THRESH && JogLength > SMALL_NUMBER)
                GaitPhase = FMath::Fmod(GaitPhase + Dt * EvaluatedJogPlayRate / (JogLength / JogWeight), 1.f);
            if (!bMoving && JogWeight < .001f) bDirectionInitialized = false;
            for (int32 I = 0; I < Count; ++I)
            {
                if (I > 0 && bHasDirectionClip[I - 1])
                    Directions[I - 1].SetExplicitTime(GaitPhase * Sequence(I)->GetPlayLength());
                if (Weights[I] > ZERO_ANIMWEIGHT_THRESH)
                    Player(I).Update_AnyThread(Context.FractionalWeight(Weights[I]));
            }
        }

        virtual void Evaluate_AnyThread(FPoseContext& Output) override
        {
            TArray<FCompactPose, TInlineAllocator<Count>> Poses;
            TArray<FBlendedCurve, TInlineAllocator<Count>> Curves;
            TArray<UE::Anim::FStackAttributeContainer, TInlineAllocator<Count>> Attributes;
            TArray<float, TInlineAllocator<Count>> ActiveWeights;
            float TotalWeight = 0.f;
            for (int32 I = 0; I < Count; ++I)
            {
                EvaluatedWeights[I] = 0.f;
                if (Weights[I] <= ZERO_ANIMWEIGHT_THRESH || !Sequence(I)) continue;
                FPoseContext Pose(Output);
                Player(I).Evaluate_AnyThread(Pose);
                Poses.AddDefaulted_GetRef().MoveBonesFrom(Pose.Pose);
                Curves.AddDefaulted_GetRef().MoveFrom(Pose.Curve);
                Attributes.AddDefaulted_GetRef().MoveFrom(Pose.CustomAttributes);
                ActiveWeights.Add(Weights[I]);
                EvaluatedWeights[I] = Weights[I];
                TotalWeight += Weights[I];
            }
            if (Poses.IsEmpty()) { Output.ResetToRefPose(); return; }
            for (float& Weight : ActiveWeights) Weight /= TotalWeight;
            for (float& Weight : EvaluatedWeights) Weight /= TotalWeight;
            FAnimationPoseData Result(Output);
            FAnimationRuntime::BlendPosesTogether(Poses, Curves, Attributes, ActiveWeights, Result);
            Output.Pose.NormalizeRotations();
        }
    };

    /** Uses the engine's skeletal control, while recording its actual emitted
     * transform for diagnostics. No actor/component is accessed on a worker. */
    struct FLightHitBone : FAnimNode_ModifyBone
    {
        FRotator LastAppliedRotation = FRotator::ZeroRotator;
        FVector LastAppliedTranslation = FVector::ZeroVector;
        bool bEvaluatedValidBone = false;

        void ResetDiagnostics()
        {
            LastAppliedRotation = FRotator::ZeroRotator;
            LastAppliedTranslation = FVector::ZeroVector;
            bEvaluatedValidBone = false;
        }

        virtual void EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output,
            TArray<FBoneTransform>& OutBoneTransforms) override
        {
            const FBoneContainer& Bones = Output.Pose.GetPose().GetBoneContainer();
            if (!BoneToModify.IsValidToEvaluate(Bones)) return;
            const FQuat Before = Output.Pose.GetComponentSpaceTransform(BoneToModify.GetCompactPoseIndex(Bones)).GetRotation();
            const FVector BeforeTranslation = Output.Pose.GetComponentSpaceTransform(BoneToModify.GetCompactPoseIndex(Bones)).GetTranslation();
            FAnimNode_ModifyBone::EvaluateSkeletalControl_AnyThread(Output, OutBoneTransforms);
            if (OutBoneTransforms.Num() == 1)
            {
                bEvaluatedValidBone = true;
                FQuat Delta = OutBoneTransforms[0].Transform.GetRotation() * Before.Inverse();
                Delta.Normalize();
                // Alpha is fixed at one; these are the transforms the base node
                // applies to the pose immediately after this callback returns.
                LastAppliedRotation = Delta.Rotator().GetNormalized();
                LastAppliedTranslation = OutBoneTransforms[0].Transform.GetTranslation() - BeforeTranslation;
            }
        }
    };
}

struct FSamuraiEnemyAnimInstanceProxy : FAnimInstanceProxy
{
    SamuraiEnemyAnimation::FLocomotionNode Locomotion;
    SamuraiEnemyAnimation::FMovingAttackSlot UpperBodySlot;
    FAnimNode_Slot FullBodySlot;
    FAnimNode_Slot DeflectionSlot;
    FAnimNode_ConvertLocalToComponentSpace ToComponent;
    SamuraiEnemyAnimation::FLightHitBone LightHitRoot;
    SamuraiEnemyAnimation::FLightHitBone LightHitSpine;
    SamuraiEnemyAnimation::FLightHitBone LightHitChest;
    FAnimNode_ConvertComponentToLocalSpace ToLocal;

    explicit FSamuraiEnemyAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance)
    {
        UpperBodySlot.Source.SetLinkNode(&Locomotion);
        FullBodySlot.Source.SetLinkNode(&UpperBodySlot);
        FullBodySlot.SlotName = TEXT("FullBody");
        FullBodySlot.bAlwaysUpdateSourcePose = true;
        DeflectionSlot.Source.SetLinkNode(&FullBodySlot);
        DeflectionSlot.SlotName = TEXT("ComboDeflection");
        DeflectionSlot.bAlwaysUpdateSourcePose = true;
        ToComponent.LocalPose.SetLinkNode(&DeflectionSlot);
        LightHitRoot.ComponentPose.SetLinkNode(&ToComponent);
        LightHitSpine.ComponentPose.SetLinkNode(&LightHitRoot);
        LightHitChest.ComponentPose.SetLinkNode(&LightHitSpine);
        ToLocal.ComponentPose.SetLinkNode(&LightHitChest);
        LightHitSpine.BoneToModify.BoneName = TEXT("spine_02");
        LightHitRoot.BoneToModify.BoneName = TEXT("root");
        LightHitChest.BoneToModify.BoneName = TEXT("spine_03");
        for (auto* Bone : {&LightHitRoot, &LightHitSpine, &LightHitChest})
        {
            Bone->RotationMode = BMM_Additive;
            Bone->RotationSpace = BCS_ComponentSpace;
            Bone->TranslationMode = BMM_Ignore;
            Bone->ScaleMode = BMM_Ignore;
            Bone->Alpha = 1.f;
        }
        LightHitRoot.TranslationMode = BMM_Additive;
        LightHitRoot.TranslationSpace = BCS_ComponentSpace;
    }

    virtual void Initialize(UAnimInstance* Instance) override
    {
        Locomotion.Configure(*CastChecked<USamuraiEnemyAnimInstance>(Instance));
        FAnimInstanceProxy::Initialize(Instance);
    }

    virtual FAnimNode_Base* GetCustomRootNode() override { return &ToLocal; }

    virtual void GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes) override
    {
        OutNodes.Add(&Locomotion);
        OutNodes.Add(&Locomotion.IdlePlayer);
        for (auto& Direction : Locomotion.Directions) OutNodes.Add(&Direction);
        OutNodes.Add(&UpperBodySlot);
        OutNodes.Add(&FullBodySlot);
        OutNodes.Add(&DeflectionSlot);
        OutNodes.Add(&ToComponent);
        OutNodes.Add(&LightHitRoot);
        OutNodes.Add(&LightHitSpine);
        OutNodes.Add(&LightHitChest);
        OutNodes.Add(&ToLocal);
    }

    virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
    {
        FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
        USamuraiEnemyAnimInstance* Anim = CastChecked<USamuraiEnemyAnimInstance>(Instance);
        const APawn* Pawn = Anim->TryGetPawnOwner();
        const FVector LocalVelocity = Pawn ? Pawn->GetActorQuat().UnrotateVector(Pawn->GetVelocity()) : FVector::ZeroVector;
        Locomotion.Speed = LocalVelocity.Size2D();
        if (Locomotion.Speed > 2.f)
            Locomotion.Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X));
        Locomotion.ReferenceSpeed = FMath::Max(20.f, Anim->JogReferenceSpeed);
        Locomotion.BlendSeconds = FMath::Max(.01f, Anim->LocomotionBlendSeconds);
        Locomotion.SpeedFilterSeconds = FMath::Max(.01f, Anim->LocomotionSpeedFilterSeconds);
        Locomotion.DirectionFilterSeconds = FMath::Max(.01f, Anim->LocomotionDirectionFilterSeconds);
        Locomotion.RateFilterSeconds = FMath::Max(.01f, Anim->LocomotionRateFilterSeconds);
        Locomotion.StartSpeed = FMath::Max(1.f, Anim->LocomotionStartSpeed);
        Locomotion.StopSpeed = FMath::Clamp(Anim->LocomotionStopSpeed, 0.f, Locomotion.StartSpeed - .1f);
        Locomotion.DirectionHoldSpeed = FMath::Max(1.f, Anim->LocomotionDirectionHoldSpeed);
        Locomotion.FullJogSpeed = FMath::Max(Locomotion.StartSpeed, Anim->LocomotionFullJogSpeed);
        Locomotion.bAllowed = false;
        if (const ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(Pawn))
        {
            const UCharacterMovementComponent* Movement = Enemy->GetCharacterMovement();
            // Navigation owns walking. Attack/reaction root motion must not
            // advance the hidden jog and leak a run pose into montage blendout.
            // Light sword flinches do not make the character busy and therefore
            // keep their genuine walking pose and the existing additive pulse.
            Locomotion.bAllowed = Movement && Movement->IsMovingOnGround() && (!Enemy->IsBusy() || Enemy->CanMoveDuringExecution())
                && !Enemy->IsPlayingRootMotion() && !Movement->HasRootMotionSources();
        }
        Anim->GroundSpeed = Locomotion.Speed;
        Anim->MovementDirection = Locomotion.Direction;
        Anim->bLocomotionAllowed = Locomotion.bAllowed;
        FQuat ActorSpacePulse = FQuat::Identity;
        Anim->LightHitReactionEnvelope = 0.f;
        LightHitRoot.ResetDiagnostics();
        LightHitSpine.ResetDiagnostics();
        LightHitChest.ResetDiagnostics();
        FVector ActorSpaceOffset = FVector::ZeroVector;
        bool bFullBody = false;
        if (const ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(Pawn))
        {
            Enemy->SampleLightHitReaction(Anim->LightHitReactionEnvelope, ActorSpacePulse);
            bFullBody = Enemy->Config && Enemy->Config->bFullBodyLightHitReaction;
            ActorSpaceOffset = Enemy->SampleLightHitBodyOffset();
            const float Lean = Enemy->Attacks ? Enemy->Attacks->GetComboDeflectionLeanDegrees() : 0.f;
            if (Lean > 0.f)
            {
                // Visible recoil on top of the short authored flinch. Only
                // bones bend: capsule, focus anchor and attack clock stay owned.
                ActorSpacePulse = FQuat(-FVector::RightVector, FMath::DegreesToRadians(Lean)) * ActorSpacePulse;
                bFullBody = true;
            }
        }
        LightHitRoot.Translation = FVector::ZeroVector;
        FQuat ComponentSpacePulse = FQuat::Identity;
        if (Pawn && Anim->GetSkelMeshComponent())
        {
            // Snapshot the mesh/actor basis on the game thread (Boris's mesh
            // has a -90 degree yaw). Worker nodes receive only numeric values.
            const FQuat Basis = Anim->GetSkelMeshComponent()->GetComponentQuat().Inverse() * Pawn->GetActorQuat();
            ComponentSpacePulse = Basis * ActorSpacePulse * Basis.Inverse();
            ComponentSpacePulse.Normalize();
            LightHitRoot.Translation = Basis.RotateVector(ActorSpaceOffset);
        }
        LightHitRoot.Rotation = FQuat::Slerp(FQuat::Identity, ComponentSpacePulse, bFullBody ? .20f : 0.f).Rotator();
        LightHitSpine.Rotation = FQuat::Slerp(FQuat::Identity, ComponentSpacePulse, bFullBody ? .28f : .35f).Rotator();
        LightHitChest.Rotation = FQuat::Slerp(FQuat::Identity, ComponentSpacePulse, bFullBody ? .52f : .65f).Rotator();
    }
};

USamuraiEnemyAnimInstance::USamuraiEnemyAnimInstance()
{
    RootMotionMode = ERootMotionMode::RootMotionFromMontagesOnly;
    auto Find = [](const TCHAR* Name) -> UAnimSequence*
    {
        const FString Path = FString::Printf(TEXT("/Game/ParagonBoris/Characters/Heroes/Boris/Animations/%s.%s"), Name, Name);
        ConstructorHelpers::FObjectFinder<UAnimSequence> Asset(*Path);
        return Asset.Object;
    };
    Idle = Find(TEXT("Idle"));
    for (const TCHAR* Name : {TEXT("Jog_Fwd"), TEXT("Jog_Right"), TEXT("Jog_Bwd"), TEXT("Jog_Left")})
        JogDirections.Add(Find(Name));
}

void USamuraiEnemyAnimInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();
    if (USkeletalMeshComponent* Mesh = GetSkelMeshComponent())
        if (USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset())
            if (USkeleton* Skeleton = Asset->GetSkeleton())
            {
                Skeleton->SetSlotGroupName(TEXT("FullBody"), TEXT("DefaultGroup"));
                Skeleton->SetSlotGroupName(TEXT("UpperBody"), TEXT("DefaultGroup"));
                Skeleton->SetSlotGroupName(TEXT("ComboDeflection"), TEXT("ComboDeflectionGroup"));
            }
}

void USamuraiEnemyAnimInstance::NativePostEvaluateAnimation()
{
    Super::NativePostEvaluateAnimation();
    const FSamuraiEnemyAnimInstanceProxy& Proxy = GetProxyOnGameThread<FSamuraiEnemyAnimInstanceProxy>();
    CurrentJogPlayRate = Proxy.Locomotion.EvaluatedJogPlayRate;
    CurrentJogWeight = 1.f - Proxy.Locomotion.EvaluatedWeights[0];
    FilteredGroundSpeed = Proxy.Locomotion.FilteredSpeed;
    FilteredMovementDirection = Proxy.Locomotion.FilteredDirection;
    bLocomotionMoving = Proxy.Locomotion.bMoving;
    NormalizedGaitPhase = Proxy.Locomotion.GaitPhase;
    EvaluatedLocomotionWeights.SetNumUninitialized(SamuraiEnemyAnimation::Count);
    for (int32 I = 0; I < SamuraiEnemyAnimation::Count; ++I)
        EvaluatedLocomotionWeights[I] = Proxy.Locomotion.EvaluatedWeights[I];
    LastLightHitSpineRotation = Proxy.LightHitSpine.LastAppliedRotation;
    LastLightHitChestRotation = Proxy.LightHitChest.LastAppliedRotation;
    LastLightHitRootRotation = Proxy.LightHitRoot.LastAppliedRotation;
    LastLightHitRootTranslation = Proxy.LightHitRoot.LastAppliedTranslation;
    bLightHitBonesValid = Proxy.LightHitRoot.bEvaluatedValidBone && Proxy.LightHitSpine.bEvaluatedValidBone && Proxy.LightHitChest.bEvaluatedValidBone;
    AppliedLightHitBoneCount = (Proxy.LightHitRoot.bEvaluatedValidBone && !LastLightHitRootRotation.IsNearlyZero(.0001f) ? 1 : 0)
        + (Proxy.LightHitSpine.bEvaluatedValidBone && !LastLightHitSpineRotation.IsNearlyZero(.0001f) ? 1 : 0)
        + (Proxy.LightHitChest.bEvaluatedValidBone && !LastLightHitChestRotation.IsNearlyZero(.0001f) ? 1 : 0);
}

FAnimInstanceProxy* USamuraiEnemyAnimInstance::CreateAnimInstanceProxy() { return new FSamuraiEnemyAnimInstanceProxy(this); }
void USamuraiEnemyAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) { delete InProxy; }
