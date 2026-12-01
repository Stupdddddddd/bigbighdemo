#include "SamuraiAnimInstance.h"
#include "SamuraiCharacter.h"
#include "Combat/SamuraiCombatComponent.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNode_SequencePlayer.h"
#include "Animation/AnimNodeSpaceConversions.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AnimNodes/AnimNode_Slot.h"
#include "AnimationRuntime.h"
#include "BoneControllers/AnimNode_ModifyBone.h"
#include "BoneControllers/AnimNode_TwoBoneIK.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace SamuraiAnimation
{
    enum ESlot : int32
    {
        Idle, WalkFirst, RunFirst = WalkFirst + 8, Sprint = RunFirst + 8,
        WalkStart, RunStart, WalkStop, RunStop, JumpStart, Fall, Land, ForwardWalk, ForwardRun,
        GuardIdle, GuardWalkFirst, Count = GuardWalkFirst + 8
    };

    enum class EState : uint8 { Idle, Start, Move, Stop, Pivot, Jump, Fall, Land, GuardIdle, GuardMove };

    static float Follow(float Current, float Target, float Speed, float Dt)
    {
        return FMath::Lerp(Current, Target, 1.f - FMath::Exp(-Speed * Dt));
    }

    // All mutable UObject/world data is copied on the game thread in PreUpdate.
    struct FSnapshot
    {
        float Speed = 0.f;
        float Direction = 0.f;
        float VerticalSpeed = 0.f;
        float DesiredSpeed = 470.f;
        float InputVelocityDot = 1.f;
        bool bHasInput = false;
        bool bFalling = false;
        bool bWasFalling = false;
        bool bStrafing = false;
        bool bGuarding = false;
        float WalkSpeed = 180.f;
        float RunSpeed = 470.f;
        float SprintSpeed = 700.f;
        float BlendTime = .12f;
        float GuardCaptureSpeeds[8] = { 176.47059f,176.47059f,176.47059f,176.47059f,176.47059f,176.47059f,176.47059f,176.47059f };
    };

    /** Captures the authored/inertialized pose before IK, avoiding an IK feedback loop.
     *  PreUpdate reads the previous completed evaluation after the engine's task barrier.
     */
    struct FGroundPoseNode : FAnimNode_Base
    {
        FComponentSpacePoseLink Source;
        FBoneReference Feet[2];
        FBoneReference Knees[2];
        FVector FootPositions[2] = {};
        FVector KneePositions[2] = {};
        bool bHavePose = false;

        FGroundPoseNode()
        {
            Feet[0].BoneName = TEXT("foot_l"); Feet[1].BoneName = TEXT("foot_r");
            Knees[0].BoneName = TEXT("calf_l"); Knees[1].BoneName = TEXT("calf_r");
        }
        virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override
        {
            bHavePose = false;
            Source.Initialize(Context);
        }
        virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override
        {
            Source.CacheBones(Context);
            const FBoneContainer& Bones = Context.AnimInstanceProxy->GetRequiredBones();
            for (int32 I = 0; I < 2; ++I) { Feet[I].Initialize(Bones); Knees[I].Initialize(Bones); }
        }
        virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override { Source.Update(Context); }
        virtual void EvaluateComponentSpace_AnyThread(FComponentSpacePoseContext& Output) override
        {
            Source.EvaluateComponentSpace(Output);
            const FBoneContainer& Bones = Output.Pose.GetPose().GetBoneContainer();
            bHavePose = true;
            for (int32 I = 0; I < 2; ++I)
            {
                if (!Feet[I].IsValidToEvaluate(Bones) || !Knees[I].IsValidToEvaluate(Bones)) { bHavePose = false; break; }
                FootPositions[I] = Output.Pose.GetComponentSpaceTransform(Feet[I].GetCompactPoseIndex(Bones)).GetLocation();
                KneePositions[I] = Output.Pose.GetComponentSpaceTransform(Knees[I].GetCompactPoseIndex(Bones)).GetLocation();
            }
        }
    };

    /** A normal engine montage slot with an upper-body pose mask. Evaluate its
     *  source once even at full montage weight, so the pelvis/legs continue the
     *  current guard stride rather than replaying a second locomotion update.
     *  The guard reaction clips are Inplace and must not extract Root Motion.
     */
    struct FUpperBodyGuardSlot : FAnimNode_Slot
    {
        float PoseStrength = 1.f;
        FBoneReference Spine;
        TArray<float> BoneWeights;

        FUpperBodyGuardSlot()
        {
            SlotName = TEXT("GuardReaction");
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
                const float Weight = BoneWeights.IsValidIndex(Bone.GetInt()) ? BoneWeights[Bone.GetInt()] * PoseStrength : 0.f;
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

    /** Native pose selection is independent of capsule motion. No world access here. */
    struct FLocomotionNode : FAnimNode_Base
    {
        FAnimNode_SequencePlayer_Standalone Players[Count];
        float Weights[Count] = {};
        FSnapshot Data;
        EState State = EState::Idle;
        float StateTime = 0.f;
        float PreviousSpeed = 0.f;
        float PivotCooldown = 0.f;
        float StartSpeed = 0.f;
        int32 TransientSlot = Idle;
        bool bFirstUpdate = true;
        bool bPreviousStrafing = false;
        bool bPreviousGuarding = false;
        uint32 TransitionSerial = 0;

        void Configure(const USamuraiAnimInstance& Instance)
        {
            Players[Idle].SetSequence(Instance.Idle);
            for (int32 I = 0; I < 8; ++I)
            {
                Players[WalkFirst + I].SetSequence(Instance.WalkDirections.IsValidIndex(I) ? Instance.WalkDirections[I].Get() : Instance.Idle.Get());
                Players[RunFirst + I].SetSequence(Instance.RunDirections.IsValidIndex(I) ? Instance.RunDirections[I].Get() : Instance.Idle.Get());
                for (int32 Slot : { WalkFirst + I, RunFirst + I })
                {
                    Players[Slot].SetGroupName(TEXT("SamuraiStride"));
                    Players[Slot].SetGroupMethod(EAnimSyncMethod::SyncGroup);
                }
            }
            Players[Sprint].SetSequence(Instance.Sprint);
            Players[Sprint].SetGroupName(TEXT("SamuraiStride"));
            Players[Sprint].SetGroupMethod(EAnimSyncMethod::SyncGroup);
            Players[WalkStart].SetSequence(Instance.WalkStart);
            Players[RunStart].SetSequence(Instance.RunStart);
            Players[WalkStop].SetSequence(Instance.WalkStop);
            Players[RunStop].SetSequence(Instance.RunStop);
            Players[JumpStart].SetSequence(Instance.JumpStart);
            Players[Fall].SetSequence(Instance.FallLoop);
            Players[Land].SetSequence(Instance.Land);
            Players[ForwardWalk].SetSequence(Instance.ForwardWalk);
            Players[ForwardRun].SetSequence(Instance.ForwardRun);
            Players[GuardIdle].SetSequence(Instance.GuardIdle);
            for (int32 I = 0; I < 8; ++I)
            {
                Players[GuardWalkFirst + I].SetSequence(Instance.GuardWalkDirections.IsValidIndex(I)
                    ? Instance.GuardWalkDirections[I].Get() : Instance.GuardIdle.Get());
                Players[GuardWalkFirst + I].SetGroupName(TEXT("SamuraiGuardStride"));
                Players[GuardWalkFirst + I].SetGroupMethod(EAnimSyncMethod::SyncGroup);
            }
            for (int32 Slot : { ForwardWalk, ForwardRun })
            {
                Players[Slot].SetGroupName(TEXT("SamuraiStride"));
                Players[Slot].SetGroupMethod(EAnimSyncMethod::SyncGroup);
            }
            for (int32 I = 0; I < Count; ++I)
            {
                Players[I].SetLoopAnimation(I < WalkStart || I == Fall || I >= ForwardWalk);
            }
        }

        virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override
        {
            for (auto& Player : Players) { Player.Initialize_AnyThread(Context); }
            State = EState::Idle;
            StateTime = PreviousSpeed = PivotCooldown = 0.f;
            bFirstUpdate = true;
            bPreviousStrafing = false;
            bPreviousGuarding = false;
        }

        virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override
        {
            for (auto& Player : Players) { Player.CacheBones_AnyThread(Context); }
        }

        void Enter(EState NewState, int32 Slot, const FAnimationUpdateContext& Context)
        {
            if (State == NewState && TransientSlot == Slot) { return; }
            State = NewState;
            StateTime = 0.f;
            TransientSlot = Slot;
            StartSpeed = FMath::Max(Data.Speed, PreviousSpeed);
            if (Slot >= WalkStart && Slot != Fall && Slot < ForwardWalk)
            {
                Players[Slot].SetAccumulatedTime(0.f);
            }
            ++TransitionSerial;
        }

        void SetWeight(int32 Slot, float Weight)
        {
            // Missing optional clips fall back to idle instead of an invalid/reference pose.
            Weights[Players[Slot].GetSequence() ? Slot : Idle] += Weight;
        }

        void SetDirectionalWeights(int32 First, float GaitWeight, float Rate)
        {
            const float Sector = FMath::Fmod(Data.Direction + 360.f, 360.f) / 45.f;
            const int32 A = FMath::FloorToInt(Sector) % 8;
            const int32 B = (A + 1) % 8;
            const float Blend = Sector - FMath::FloorToFloat(Sector);
            SetWeight(First + A, GaitWeight * (1.f - Blend));
            SetWeight(First + B, GaitWeight * Blend);
            for (int32 I = 0; I < 8; ++I) { Players[First + I].SetPlayRate(Rate); }
        }

        virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override
        {
            const float Dt = Context.GetDeltaTime();
            StateTime += Dt;
            PivotCooldown = FMath::Max(0.f, PivotCooldown - Dt);
            if (!bFirstUpdate && bPreviousStrafing != Data.bStrafing)
            {
                ++TransitionSerial;
                // A focus switch must not continue a forward-only start/stop pose.
                if (Data.bStrafing && (State == EState::Start || State == EState::Stop || State == EState::Pivot))
                {
                    Enter(Data.Speed > 10.f ? EState::Move : EState::Idle, Idle, Context);
                }
            }
            bPreviousStrafing = Data.bStrafing;
            if (!bFirstUpdate && bPreviousGuarding != Data.bGuarding) { ++TransitionSerial; }
            bPreviousGuarding = Data.bGuarding;
            if (bFirstUpdate)
            {
                State = Data.bFalling ? EState::Fall : (Data.Speed > 10.f ? EState::Move : EState::Idle);
                bFirstUpdate = false;
            }

            if (Data.bFalling)
            {
                if (!Data.bWasFalling && Data.VerticalSpeed > 80.f) { Enter(EState::Jump, JumpStart, Context); }
                else if (State != EState::Jump || StateTime > .20f || Data.VerticalSpeed < 0.f) { Enter(EState::Fall, Fall, Context); }
            }
            else if (Data.bGuarding)
            {
                // Guard is a held locomotion stance. Do not enter a forward-only
                // start/stop clip when the player strafes or reverses direction.
                Enter(Data.Speed > 4.f ? EState::GuardMove : EState::GuardIdle, GuardIdle, Context);
            }
            else if (State == EState::GuardIdle || State == EState::GuardMove)
            {
                Enter(Data.Speed > 12.f ? EState::Move : EState::Idle, Idle, Context);
            }
            else if (Data.bWasFalling)
            {
                Enter(EState::Land, Land, Context);
            }
            else if (State == EState::Land && StateTime < (Data.bHasInput ? .10f : .26f))
            {
                // Visual compression only: movement and jump input remain immediately available.
            }
            else if (Data.bHasInput)
            {
                if (State == EState::Idle || State == EState::Stop || State == EState::Land)
                {
                    if (!Data.bStrafing && FMath::Abs(Data.Direction) < 55.f && Data.Speed < 180.f)
                    {
                        Enter(EState::Start, Data.DesiredSpeed <= 250.f ? WalkStart : RunStart, Context);
                    }
                    else { Enter(EState::Move, Idle, Context); }
                }
                else if (!Data.bStrafing && State == EState::Move && Data.InputVelocityDot < -.6f && Data.Speed > 120.f && PivotCooldown <= 0.f)
                {
                    Enter(EState::Pivot, RunStart, Context);
                    PivotCooldown = .4f;
                }
                else if ((State == EState::Start && StateTime > .22f) || (State == EState::Pivot && StateTime > .13f)
                    || State == EState::Fall || State == EState::Jump || State == EState::Land)
                {
                    Enter(EState::Move, Idle, Context);
                }
            }
            else
            {
                if ((State == EState::Move || State == EState::Start || State == EState::Pivot) && PreviousSpeed > 65.f
                    && !Data.bStrafing && FMath::Abs(Data.Direction) < 55.f)
                {
                    Enter(EState::Stop, PreviousSpeed > 260.f ? RunStop : WalkStop, Context);
                }
                else if (State != EState::Stop || StateTime > .26f)
                {
                    Enter(Data.Speed > 12.f ? EState::Move : EState::Idle, Idle, Context);
                }
            }

            FMemory::Memzero(Weights, sizeof(Weights));
            if (State == EState::GuardIdle) { SetWeight(GuardIdle, 1.f); }
            else if (State == EState::GuardMove)
            {
                const float Sector = FMath::Fmod(Data.Direction + 360.f, 360.f) / 45.f;
                const int32 A = FMath::FloorToInt(Sector) % 8;
                const int32 B = (A + 1) % 8;
                const float Blend = Sector - FMath::FloorToFloat(Sector);
                const float CaptureSpeed = FMath::Lerp(Data.GuardCaptureSpeeds[A], Data.GuardCaptureSpeeds[B], Blend);
                const float MovingWeight = FMath::Clamp(Data.Speed / 12.f, 0.f, 1.f);
                const float Rate = FMath::Clamp(Data.Speed / FMath::Max(1.f, CaptureSpeed * MovingWeight), .02f, 1.5f);
                SetWeight(GuardIdle, 1.f - MovingWeight);
                SetDirectionalWeights(GuardWalkFirst, MovingWeight, Rate);
            }
            else if (State == EState::Idle) { SetWeight(Idle, 1.f); }
            else if (State == EState::Move)
            {
                const float RunWeight = FMath::Clamp((Data.Speed - Data.WalkSpeed) / FMath::Max(1.f, Data.RunSpeed - Data.WalkSpeed), 0.f, 1.f);
                const float SprintWeight = (Data.bStrafing ? 0.f : 1.f) * FMath::Clamp((Data.Speed - Data.RunSpeed) / FMath::Max(1.f, Data.SprintSpeed - Data.RunSpeed), 0.f, 1.f)
                    * FMath::Clamp(1.f - FMath::Abs(Data.Direction) / 50.f, 0.f, 1.f);
                // A small stick deflection must slow the actual foot cycle. A .65 rate
                // floor made the feet travel at 144 cm/s while the capsule moved at 55.
                // Blend idle only below 12 cm/s, compensating the reduced stride amplitude.
                const float MovingWeight = FMath::Clamp(Data.Speed / 12.f, 0.f, 1.f);
                const float BlendedCaptureSpeed = FMath::Lerp(Data.WalkSpeed, Data.RunSpeed, RunWeight);
                const float CommonRate = FMath::Clamp(Data.Speed / FMath::Max(1.f, BlendedCaptureSpeed * MovingWeight), .02f, 1.35f);
                SetWeight(Idle, 1.f - MovingWeight);
                if (Data.bStrafing)
                {
                    SetDirectionalWeights(WalkFirst, (1.f - RunWeight) * MovingWeight, CommonRate);
                    SetDirectionalWeights(RunFirst, RunWeight * MovingWeight, CommonRate);
                }
                else
                {
                    SetWeight(ForwardWalk, (1.f - RunWeight) * (1.f - SprintWeight) * MovingWeight);
                    SetWeight(ForwardRun, RunWeight * (1.f - SprintWeight) * MovingWeight);
                    Players[ForwardWalk].SetPlayRate(CommonRate);
                    Players[ForwardRun].SetPlayRate(CommonRate);
                }
                SetWeight(Sprint, SprintWeight * MovingWeight);
                Players[Sprint].SetPlayRate(FMath::Clamp(Data.Speed / Data.SprintSpeed, .8f, 1.2f));
            }
            else
            {
                SetWeight(TransientSlot, 1.f);
                Players[TransientSlot].SetPlayRate(State == EState::Start || State == EState::Pivot ? 1.2f : 1.f);
            }
            float Total = 0.f;
            for (float W : Weights) { Total += W; }
            if (Total < UE_SMALL_NUMBER) { Weights[Idle] = Total = 1.f; }
            for (int32 I = 0; I < Count; ++I)
            {
                Weights[I] /= Total;
                if (Weights[I] > ZERO_ANIMWEIGHT_THRESH)
                {
                    Players[I].Update_AnyThread(Context.FractionalWeight(Weights[I]));
                }
            }
            PreviousSpeed = Data.Speed;
        }

        virtual void Evaluate_AnyThread(FPoseContext& Output) override
        {
            TArray<FCompactPose, TInlineAllocator<6>> Poses;
            TArray<FBlendedCurve, TInlineAllocator<6>> Curves;
            TArray<UE::Anim::FStackAttributeContainer, TInlineAllocator<6>> Attributes;
            TArray<float, TInlineAllocator<6>> ActiveWeights;
            for (int32 I = 0; I < Count; ++I)
            {
                if (Weights[I] <= ZERO_ANIMWEIGHT_THRESH) { continue; }
                FPoseContext Pose(Output);
                Players[I].Evaluate_AnyThread(Pose);
                Poses.AddDefaulted_GetRef().MoveBonesFrom(Pose.Pose);
                Curves.AddDefaulted_GetRef().MoveFrom(Pose.Curve);
                Attributes.AddDefaulted_GetRef().MoveFrom(Pose.CustomAttributes);
                ActiveWeights.Add(Weights[I]);
            }
            if (Poses.IsEmpty()) { Output.ResetToRefPose(); return; }
            FAnimationPoseData Result(Output);
            FAnimationRuntime::BlendPosesTogether(Poses, Curves, Attributes, ActiveWeights, Result);
            Output.Pose.NormalizeRotations();
        }
    };

    /** Standalone pose inertia. Unlike the engine's blueprint-only inertialization node,
     *  this node has no dependency on baked AnimBlueprint node indexes or trace data.
     *  Source clips switch immediately; critically damped local-pose offsets preserve
     *  the outgoing pose and its bounded velocity, and decay over the authored blend.
     */
    struct FNativeInertiaNode : FAnimNode_Base
    {
        FPoseLink Source;
        const FLocomotionNode* Locomotion = nullptr;
        TArray<FTransform> LastPose;
        TArray<FTransform> PreviousPose;
        TArray<FVector> TranslationOffsets;
        TArray<FVector> RotationOffsets;
        TArray<FVector> ScaleOffsets;
        TArray<FVector> TranslationVelocities;
        TArray<FVector> RotationVelocities;
        uint32 SeenTransition = 0;
        float Elapsed = 1.f;
        float AccumulatedDelta = 0.f;
        float LastPoseDelta = 1.f / 60.f;

        void ClearHistory()
        {
            LastPose.Reset(); PreviousPose.Reset();
            TranslationOffsets.Reset(); RotationOffsets.Reset(); ScaleOffsets.Reset();
            TranslationVelocities.Reset(); RotationVelocities.Reset();
            Elapsed = 1.f;
            AccumulatedDelta = 0.f;
        }
        virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override
        {
            ClearHistory();
            SeenTransition = 0;
            Source.Initialize(Context);
        }
        virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override
        {
            ClearHistory();
            Source.CacheBones(Context);
        }
        virtual bool NeedsDynamicReset() const override { return true; }
        virtual void ResetDynamics(ETeleportType InType) override { ClearHistory(); }
        virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override
        {
            Source.Update(Context);
            AccumulatedDelta += Context.GetDeltaTime();
        }
        static FVector RotationDifference(const FQuat& A, const FQuat& B)
        {
            FQuat Delta = A * B.Inverse();
            if (Delta.W < 0.f) { Delta = Delta * -1.f; }
            return Delta.GetNormalized().ToRotationVector();
        }
        virtual void Evaluate_AnyThread(FPoseContext& Output) override
        {
            Source.Evaluate(Output);
            const int32 BoneCount = Output.Pose.GetNumBones();
            const float Duration = Locomotion ? Locomotion->Data.BlendTime : .12f;
            const uint32 Serial = Locomotion ? Locomotion->TransitionSerial : 0;
            const bool bTransition = Serial != SeenTransition;
            SeenTransition = Serial;
            if (bTransition && LastPose.Num() == BoneCount)
            {
                TranslationOffsets.SetNum(BoneCount);
                RotationOffsets.SetNum(BoneCount);
                ScaleOffsets.SetNum(BoneCount);
                TranslationVelocities.SetNum(BoneCount);
                RotationVelocities.SetNum(BoneCount);
                for (FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
                {
                    const int32 I = Bone.GetInt();
                    const FTransform& Incoming = Output.Pose[Bone];
                    TranslationOffsets[I] = LastPose[I].GetTranslation() - Incoming.GetTranslation();
                    RotationOffsets[I] = RotationDifference(LastPose[I].GetRotation(), Incoming.GetRotation());
                    ScaleOffsets[I] = LastPose[I].GetScale3D() - Incoming.GetScale3D();
                    TranslationVelocities[I] = PreviousPose.Num() == BoneCount
                        ? ((LastPose[I].GetTranslation() - PreviousPose[I].GetTranslation()) / FMath::Max(.001f, LastPoseDelta)).GetClampedToMaxSize(100.f)
                        : FVector::ZeroVector;
                    RotationVelocities[I] = PreviousPose.Num() == BoneCount
                        ? (RotationDifference(LastPose[I].GetRotation(), PreviousPose[I].GetRotation()) / FMath::Max(.001f, LastPoseDelta)).GetClampedToMaxSize(10.f)
                        : FVector::ZeroVector;
                }
                Elapsed = 0.f;
            }
            else { Elapsed += AccumulatedDelta; }

            if (Elapsed < Duration && TranslationOffsets.Num() == BoneCount)
            {
                const float Lambda = 7.f / FMath::Max(.03f, Duration);
                const float Decay = FMath::Exp(-Lambda * Elapsed);
                for (FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
                {
                    const int32 I = Bone.GetInt();
                    FTransform& Pose = Output.Pose[Bone];
                    const FVector PositionOffset = (TranslationOffsets[I] + (TranslationVelocities[I] + Lambda * TranslationOffsets[I]) * Elapsed) * Decay;
                    const FVector RotationOffset = (RotationOffsets[I] + (RotationVelocities[I] + Lambda * RotationOffsets[I]) * Elapsed) * Decay;
                    Pose.AddToTranslation(PositionOffset);
                    Pose.SetRotation((FQuat::MakeFromRotationVector(RotationOffset) * Pose.GetRotation()).GetNormalized());
                    Pose.SetScale3D(Pose.GetScale3D() + ScaleOffsets[I] * ((1.f + Lambda * Elapsed) * Decay));
                }
            }

            Swap(PreviousPose, LastPose);
            LastPose.SetNum(BoneCount);
            for (FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex()) { LastPose[Bone.GetInt()] = Output.Pose[Bone]; }
            LastPoseDelta = FMath::Max(.001f, AccumulatedDelta);
            AccumulatedDelta = 0.f;
        }
    };
}

class FSamuraiAnimInstanceProxy : public FAnimInstanceProxy
{
public:
    explicit FSamuraiAnimInstanceProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance)
    {
        Inertialization.Source.SetLinkNode(&Locomotion);
        Inertialization.Locomotion = &Locomotion;
        ToComponent.LocalPose.SetLinkNode(&Inertialization);
        GroundPose.Source.SetLinkNode(&ToComponent);
        Pelvis.ComponentPose.SetLinkNode(&GroundPose);
        Pelvis.BoneToModify.BoneName = TEXT("pelvis");
        Pelvis.TranslationMode = BMM_Additive;
        Pelvis.TranslationSpace = BCS_ComponentSpace;
        LeftFoot.ComponentPose.SetLinkNode(&Pelvis);
        RightFoot.ComponentPose.SetLinkNode(&LeftFoot);
        LeftFoot.IKBone.BoneName = TEXT("foot_l");
        RightFoot.IKBone.BoneName = TEXT("foot_r");
        for (auto* Foot : { &LeftFoot, &RightFoot })
        {
            Foot->EffectorLocationSpace = BCS_ComponentSpace;
            Foot->JointTargetLocationSpace = BCS_ComponentSpace;
            Foot->bAllowStretching = false;
            Foot->bMaintainEffectorRelRot = true;
            Foot->Alpha = 0.f;
        }
        ToLocal.ComponentPose.SetLinkNode(&RightFoot);
        GuardReactionSlot.Source.SetLinkNode(&ToLocal);
        // GAS action montages own the final full-body pose. Locomotion keeps ticking
        // underneath, so returning from a montage uses the current movement state.
        // Use standard montage blends: the native graph has no inertialization requester.
        FullBodySlot.Source.SetLinkNode(&GuardReactionSlot);
        FullBodySlot.SlotName = TEXT("FullBody");
        FullBodySlot.bAlwaysUpdateSourcePose = true;
        LightHitSlot.Source.SetLinkNode(&FullBodySlot);
        LightHitSlot.SlotName = TEXT("IncomingLightHit");
        LightHitSlot.PoseStrength = .55f;
    }

protected:
    virtual void Initialize(UAnimInstance* Instance) override
    {
        Locomotion.Configure(*CastChecked<USamuraiAnimInstance>(Instance));
        FAnimInstanceProxy::Initialize(Instance);
        bPreviousFalling = false;
        PelvisOffset = 0.f;
        IKAlpha = 0.f;
        FootOffsets[0] = FootOffsets[1] = 0.f;
        FootContactAlphas[0] = FootContactAlphas[1] = 0.f;
    }

    virtual FAnimNode_Base* GetCustomRootNode() override { return &LightHitSlot; }

    virtual void GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes) override
    {
        OutNodes.Add(&Locomotion);
        for (auto& Player : Locomotion.Players) { OutNodes.Add(&Player); }
        OutNodes.Add(&Inertialization);
        OutNodes.Add(&ToComponent);
        OutNodes.Add(&GroundPose);
        OutNodes.Add(&Pelvis);
        OutNodes.Add(&LeftFoot);
        OutNodes.Add(&RightFoot);
        OutNodes.Add(&ToLocal);
        OutNodes.Add(&GuardReactionSlot);
        OutNodes.Add(&FullBodySlot);
        OutNodes.Add(&LightHitSlot);
    }

    virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
    {
        FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
        USamuraiAnimInstance* Anim = CastChecked<USamuraiAnimInstance>(Instance);
        ACharacter* Character = Cast<ACharacter>(Anim->TryGetPawnOwner());
        if (!Character) { return; }
        const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
        const ASamuraiCharacter* Samurai = Cast<ASamuraiCharacter>(Character);
        USkeletalMeshComponent* Mesh = Character->GetMesh();
        auto& Data = Locomotion.Data;
        const FVector Velocity = Character->GetVelocity();
        const FVector LocalVelocity = Character->GetActorQuat().UnrotateVector(Velocity);
        Data.Speed = Velocity.Size2D();
        if (Data.Speed > 8.f) { Data.Direction = FMath::RadiansToDegrees(FMath::Atan2(LocalVelocity.Y, LocalVelocity.X)); }
        Data.VerticalSpeed = Velocity.Z;
        const float InputMagnitude = Samurai ? FMath::Clamp(Samurai->MoveInput.Size(), 0.f, 1.f) : Movement->GetAnalogInputModifier();
        Data.DesiredSpeed = Movement->GetMaxSpeed() * InputMagnitude;
        Data.bHasInput = Movement->GetCurrentAcceleration().SizeSquared2D() > 1.f;
        Data.InputVelocityDot = FVector::DotProduct(Movement->GetCurrentAcceleration().GetSafeNormal2D(), Velocity.GetSafeNormal2D());
        Data.bFalling = Movement->IsFalling();
        Data.bWasFalling = bPreviousFalling;
        bPreviousFalling = Data.bFalling;
        Data.bGuarding = Samurai && Samurai->Combat && Samurai->Combat->IsGuarding() && !Data.bFalling;
        Data.bStrafing = Data.bGuarding || (Samurai && Samurai->IsFocusMoving());
        for (int32 I = 0; I < 8; ++I)
        {
            Data.GuardCaptureSpeeds[I] = Anim->GuardWalkReferenceSpeeds.IsValidIndex(I)
                ? FMath::Max(20.f, Anim->GuardWalkReferenceSpeeds[I]) : 176.47059f;
        }
        Data.WalkSpeed = FMath::Max(20.f, Data.bStrafing ? Anim->StrafeWalkReferenceSpeed : Anim->WalkReferenceSpeed);
        Data.RunSpeed = FMath::Max(Data.WalkSpeed + 1.f, Data.bStrafing ? Anim->StrafeRunReferenceSpeed : Anim->RunReferenceSpeed);
        Data.SprintSpeed = FMath::Max(Data.RunSpeed + 1.f, Anim->SprintReferenceSpeed);
        Data.BlendTime = FMath::Clamp(Anim->TransitionBlendTime, .03f, .3f);
        Anim->GroundSpeed = Data.Speed;
        Anim->MovementDirection = Data.Direction;
        Anim->bInAir = Data.bFalling;
        Anim->bGuarding = Data.bGuarding;

        // Ground traces are intentionally confined to this game-thread callback.
        // Running uses authored contact; IK fades out before it can pin a swinging foot.
        const float DesiredIK = Anim->bEnableFootIK && !Data.bFalling && GroundPose.bHavePose
            ? FMath::Clamp(1.f - Data.Speed / 280.f, 0.f, 1.f) : 0.f;
        IKAlpha = SamuraiAnimation::Follow(IKAlpha, DesiredIK, 15.f, DeltaSeconds);
        const FTransform MeshTransform = Mesh->GetComponentTransform();
        const float GroundZ = Character->GetActorLocation().Z - Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiFootIK), false, Character);
        FAnimNode_TwoBoneIK* FootNodes[] = { &LeftFoot, &RightFoot };
        float LowestOffset = 0.f;
        for (int32 I = 0; I < 2; ++I)
        {
            const FVector FootWorld = MeshTransform.TransformPosition(GroundPose.FootPositions[I]);
            FHitResult Hit;
            const bool bHit = DesiredIK > .01f && Character->GetWorld()->LineTraceSingleByChannel(Hit,
                FVector(FootWorld.X, FootWorld.Y, GroundZ + 45.f), FVector(FootWorld.X, FootWorld.Y, GroundZ - 45.f), ECC_Visibility, Query);
            const float TargetOffset = bHit && Hit.ImpactNormal.Z > .65f
                ? FMath::Clamp(Hit.ImpactPoint.Z + Anim->FootSoleHeight - FootWorld.Z, -20.f, 20.f) : 0.f;
            // Derive contact from the original pose's foot lift, never from an IK-corrected
            // socket. This lets a slow walking foot swing instead of being dragged down.
            const float AuthoredFootLift = FootWorld.Z - GroundZ - Anim->FootSoleHeight;
            const float ContactMask = bHit && Hit.ImpactNormal.Z > .65f
                ? 1.f - FMath::SmoothStep(4.f, 16.f, AuthoredFootLift) : 0.f;
            FootContactAlphas[I] = SamuraiAnimation::Follow(FootContactAlphas[I], ContactMask,
                ContactMask < FootContactAlphas[I] ? 30.f : 14.f, DeltaSeconds);
            FootOffsets[I] = SamuraiAnimation::Follow(FootOffsets[I], TargetOffset, 18.f, DeltaSeconds);
            LowestOffset = FMath::Min(LowestOffset, FootOffsets[I] * FootContactAlphas[I]);
            FootNodes[I]->EffectorLocation = MeshTransform.InverseTransformPosition(FootWorld + FVector(0.f, 0.f, FootOffsets[I]));
            FootNodes[I]->JointTargetLocation = GroundPose.KneePositions[I] + MeshTransform.InverseTransformVectorNoScale(Character->GetActorForwardVector() * 65.f);
            FootNodes[I]->Alpha = IKAlpha * FootContactAlphas[I];
        }
        PelvisOffset = SamuraiAnimation::Follow(PelvisOffset, FMath::Clamp(LowestOffset, -15.f, 0.f), 12.f, DeltaSeconds);
        Pelvis.Translation = MeshTransform.InverseTransformVectorNoScale(FVector(0.f, 0.f, PelvisOffset));
        Pelvis.Alpha = IKAlpha;
    }

    virtual void PostUpdate(UAnimInstance* Instance) const override
    {
        FAnimInstanceProxy::PostUpdate(Instance);
        static const FName Names[] = { TEXT("Idle"), TEXT("Start"), TEXT("Move"), TEXT("Stop"), TEXT("Pivot"), TEXT("Jump"), TEXT("Fall"), TEXT("Land"), TEXT("GuardIdle"), TEXT("GuardMove") };
        CastChecked<USamuraiAnimInstance>(Instance)->LocomotionState = Names[static_cast<uint8>(Locomotion.State)];
    }

private:
    SamuraiAnimation::FLocomotionNode Locomotion;
    SamuraiAnimation::FNativeInertiaNode Inertialization;
    FAnimNode_ConvertLocalToComponentSpace ToComponent;
    SamuraiAnimation::FGroundPoseNode GroundPose;
    FAnimNode_ModifyBone Pelvis;
    FAnimNode_TwoBoneIK LeftFoot;
    FAnimNode_TwoBoneIK RightFoot;
    FAnimNode_ConvertComponentToLocalSpace ToLocal;
    SamuraiAnimation::FUpperBodyGuardSlot GuardReactionSlot;
    FAnimNode_Slot FullBodySlot;
    SamuraiAnimation::FUpperBodyGuardSlot LightHitSlot;
    bool bPreviousFalling = false;
    float IKAlpha = 0.f;
    float PelvisOffset = 0.f;
    float FootOffsets[2] = {};
    float FootContactAlphas[2] = {};
};

USamuraiAnimInstance::USamuraiAnimInstance()
{
    RootMotionMode = ERootMotionMode::RootMotionFromMontagesOnly;
    auto Find = [](const FString& Name) -> UAnimSequence*
    {
        const FString Path = TEXT("/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Common/Inplace/") + Name + TEXT(".") + Name;
        ConstructorHelpers::FObjectFinder<UAnimSequence> Asset(*Path);
        return Asset.Object;
    };
    Idle = Find(TEXT("GhostSamurai_Common_Idle_Inplace"));
    Sprint = Find(TEXT("GhostSamurai_Common_Run_Sprint_Inplace"));
    ForwardWalk = Find(TEXT("GhostSamurai_Common_Walk_Loop_Inplace"));
    ForwardRun = Find(TEXT("GhostSamurai_Common_Run_Loop_Inplace"));
    WalkStart = Find(TEXT("GhostSamurai_Common_Walk_Start_Inplace"));
    RunStart = Find(TEXT("GhostSamurai_Common_Run_Start_Inplace"));
    WalkStop = Find(TEXT("GhostSamurai_Common_Walk_End_Inplace"));
    RunStop = Find(TEXT("GhostSamurai_Common_Run_End_Inplace"));
    JumpStart = Find(TEXT("GhostSamurai_Common_Jump_Start_Inplace"));
    FallLoop = Find(TEXT("GhostSamurai_Common_Jump_Loop_Inplace"));
    Land = Find(TEXT("GhostSamurai_Common_Jump_End_Inplace"));
    const TCHAR* Directions[] = { TEXT("F"), TEXT("FR"), TEXT("R"), TEXT("BR"), TEXT("B"), TEXT("BL"), TEXT("L"), TEXT("FL") };
    auto FindGuard = [](const FString& Name) -> UAnimSequence*
    {
        const FString Path = TEXT("/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Defense/Inplace/") + Name + TEXT(".") + Name;
        ConstructorHelpers::FObjectFinder<UAnimSequence> Asset(*Path);
        return Asset.Object;
    };
    GuardIdle = FindGuard(TEXT("GhostSamurai_DefenseL_Loop_Inplace"));
    for (int32 I = 0; I < 8; ++I)
    {
        WalkDirections.Add(Find(FString::Printf(TEXT("GhostSamurai_Common_StrafeWalk%s_Inplace"), Directions[I])));
        RunDirections.Add(Find(FString::Printf(TEXT("GhostSamurai_Common_StrafeRun_%s_Inplace"), Directions[I])));
        GuardWalkDirections.Add(FindGuard(FString::Printf(TEXT("GhostSamurai_DefenseL_Walk_%s_Inplace"), Directions[I])));
        GuardWalkReferenceSpeeds.Add(176.47059f);
    }
}

void USamuraiAnimInstance::NativeInitializeAnimation()
{
    Super::NativeInitializeAnimation();
    // Register the cosmetic group in memory, without saving or dirtying vendor
    // skeleton assets. Foreground FullBody actions retain their existing group.
    if (USkeletalMeshComponent* Mesh = GetSkelMeshComponent())
    {
        if (USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset())
        {
            if (USkeleton* Skeleton = Asset->GetSkeleton())
            {
                Skeleton->SetSlotGroupName(TEXT("GuardReaction"), TEXT("GuardReactionGroup"));
                Skeleton->SetSlotGroupName(TEXT("IncomingLightHit"), TEXT("IncomingLightHitGroup"));
            }
        }
    }
}

FAnimInstanceProxy* USamuraiAnimInstance::CreateAnimInstanceProxy() { return new FSamuraiAnimInstanceProxy(this); }
void USamuraiAnimInstance::DestroyAnimInstanceProxy(FAnimInstanceProxy* InProxy) { delete InProxy; }
