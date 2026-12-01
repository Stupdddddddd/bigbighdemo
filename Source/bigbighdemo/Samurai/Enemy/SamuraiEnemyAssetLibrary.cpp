#include "SamuraiEnemyAssetLibrary.h"
#include "SamuraiEnemyMove.h"
#include "SamuraiEnemyAttackNotifyState.h"
#include "Samurai/SamuraiGameMode.h"
#include "Samurai/SamuraiBattleResultWidget.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/WidgetPath.h"
#include "Widgets/SWindow.h"

#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "AI/NavigationSystemBase.h"
#include "NavigationSystem.h"
#include "NavigationData.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "GameFramework/Pawn.h"
#include "EngineUtils.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "Animation/Skeleton.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/CurveIdentifier.h"
#include "Animation/AnimCurveTypes.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleEmitter.h"
#include "Particles/ParticleLODLevel.h"
#include "Particles/ParticleModuleRequired.h"
#include "Particles/TypeData/ParticleModuleTypeDataAnimTrail.h"
#endif

bool USamuraiEnemyAssetLibrary::ConfigureSlamImpactParticle(UParticleSystem* ParticleSystem)
{
#if WITH_EDITOR
    if (!FParse::Param(FCommandLine::Get(),TEXT("SamuraiApplyEnemyAssets"))
        || !FParse::Param(FCommandLine::Get(),TEXT("SamuraiApplyBorisSlamImpact"))
        || !IsValid(ParticleSystem) || !ParticleSystem->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/Feedback/"))) return false;
    ParticleSystem->Modify();
    for (UParticleEmitter* Emitter : ParticleSystem->Emitters)
        if (Emitter) for (UParticleLODLevel* Lod : Emitter->LODLevels)
            if (Lod && Lod->RequiredModule)
            {
                Lod->RequiredModule->Modify();
                Lod->RequiredModule->EmitterLoops = 1;
            }
    ParticleSystem->PostEditChange();
    ParticleSystem->MarkPackageDirty();
    return true;
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::MeasureMoveRootMotion(USamuraiEnemyMove* Move)
{
#if WITH_EDITOR
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyEnemyAssets"))
        || !(FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisRootMotion"))
            || FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisLowGrab"))
            || FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisPresentation"))
            || FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisUltimate")))
        || !IsValid(Move) || !Move->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/"))
        || !Move->Montage || !Move->Montage->HasRootMotion()) return false;
    const float Length = Move->Montage->GetPlayLength();
    float FirstHit = Length;
    for (const FAnimNotifyEvent& Event : Move->Montage->Notifies)
        if (Cast<USamuraiEnemyHitWindow>(Event.NotifyStateClass.Get())) FirstHit = FMath::Min(FirstHit, Event.GetTriggerTime());
    if (FirstHit >= Length || Length <= 0.f) return false;
    const auto ForwardAt = [Move](float Time)
    {
        return static_cast<float>(Move->Montage->ExtractRootMotionFromTrackRange(0.f, Time, FAnimExtractContext()).GetTranslation().Y);
    };
    float Minimum = 0.f, Maximum = 0.f;
    const int32 Frames = FMath::CeilToInt(Length * 120.f);
    for (int32 Frame = 0; Frame <= Frames; ++Frame)
    {
        const float Value = ForwardAt(FMath::Min(Length, Frame / 120.f));
        if (!FMath::IsFinite(Value)) return false;
        Minimum = FMath::Min(Minimum, Value);
        Maximum = FMath::Max(Maximum, Value);
    }
    Move->Modify();
    Move->bUsesAuthoredRootMotion = true;
    Move->RootMotionMinForward = Minimum;
    Move->RootMotionMaxForward = Maximum;
    Move->RootMotionEndForward = ForwardAt(Length);
    Move->RootMotionForwardAtFirstHit = ForwardAt(FirstHit);
    Move->MarkPackageDirty();
    return true;
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::ApplySlamRootHeightCurve(UAnimSequence* Baseline, UAnimSequence* OwnedSequence,
    const TArray<float>& Times, const TArray<float>& Heights)
{
#if WITH_EDITOR
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyEnemyAssets"))
        || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisUltimate"))
        || !Baseline || !OwnedSequence || Baseline == OwnedSequence
        || !Baseline->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/RootMotion/"))
        || !OwnedSequence->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/RootMotion/"))) return false;
    const IAnimationDataModel* Model = Baseline->GetDataModel();
    const IAnimationDataModel* TargetModel = OwnedSequence->GetDataModel();
    if (!Model || !TargetModel || !Baseline->GetSkeleton() || !Baseline->bEnableRootMotion
        || Baseline->GetSkeleton() != OwnedSequence->GetSkeleton()
        || Model->GetNumberOfFrames() != TargetModel->GetNumberOfFrames()
        || Model->GetFrameRate() != TargetModel->GetFrameRate() || !Model->IsValidBoneTrackName(TEXT("root"))
        || Times.Num() < 3 || Times.Num() != Heights.Num()
        || !FMath::IsNearlyZero(Times[0]) || !FMath::IsNearlyZero(Heights[0])
        || !FMath::IsNearlyZero(Heights.Last())
        || !FMath::IsNearlyEqual(Times.Last(), Baseline->GetPlayLength(), .0001f)) return false;
    for (int32 I = 0; I < Times.Num(); ++I)
        if (!FMath::IsFinite(Times[I]) || !FMath::IsFinite(Heights[I]) || Heights[I] < 0.f || Heights[I] > 350.f
            || (I > 0 && Times[I] <= Times[I - 1])) return false;
    TArray<FVector3f> Positions, Scales;
    TArray<FQuat4f> Rotations;
    TArray<FName> BoneNames;
    Model->GetBoneTrackNames(BoneNames);
    int32 Segment = 0;
    for (int32 Frame = 0; Frame <= Model->GetNumberOfFrames(); ++Frame)
    {
        const FFrameTime FrameTime(Frame);
        const float Time = Model->GetFrameRate().AsSeconds(FrameTime);
        for (const FName Name : BoneNames)
            if (!TargetModel->IsValidBoneTrackName(Name) || !Model->EvaluateBoneTrackTransform(Name, FrameTime, EAnimInterpolationType::Linear).Equals(
                TargetModel->EvaluateBoneTrackTransform(Name, FrameTime, EAnimInterpolationType::Linear), .00001)) return false;
        const FTransform Root = Model->EvaluateBoneTrackTransform(TEXT("root"), FrameTime, EAnimInterpolationType::Linear);
        if (FMath::Abs(Root.GetTranslation().Z) > .001) return false;
        while (Segment + 1 < Times.Num() - 1 && Time > Times[Segment + 1]) ++Segment;
        const float A = FMath::Clamp((Time - Times[Segment]) / (Times[Segment + 1] - Times[Segment]), 0.f, 1.f);
        FVector P = Root.GetTranslation();
        P.Z = FMath::Lerp(Heights[Segment], Heights[Segment + 1], A*A*(3.f-2.f*A));
        Positions.Add(FVector3f(P)); Rotations.Add(FQuat4f(Root.GetRotation())); Scales.Add(FVector3f(Root.GetScale3D()));
    }
    OwnedSequence->Modify();
    IAnimationDataController& Controller = OwnedSequence->GetController();
    IAnimationDataController::FScopedBracket Bracket(Controller, NSLOCTEXT("SamuraiEnemy", "UltimateHeight", "Author Ultimate root ascent and descent"), false);
    if (!Controller.SetBoneTrackKeys(TEXT("root"), Positions, Rotations, Scales, false)) return false;
    OwnedSequence->MarkPackageDirty();
    return true;
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::BakeMontageRootMotion(UAnimMontage* SourceMontage,
    UAnimSequence* OwnedSequence, UAnimSequence* NeutralIdle)
{
#if WITH_EDITOR
    const auto Reject = [SourceMontage](const TCHAR* Reason)
    {
        UE_LOG(LogTemp, Error, TEXT("BORIS_ROOT_BAKE_REJECT %s: %s"), *GetNameSafe(SourceMontage), Reason);
        return false;
    };
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyEnemyAssets"))
        || !(FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisRootMotion"))
            || FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisPresentation"))
            || FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisUltimate")))
        || !IsValid(SourceMontage) || !IsValid(OwnedSequence) || !IsValid(NeutralIdle)
        || !SourceMontage->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/Montages/"))
        || !OwnedSequence->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/RootMotion/")))
        return Reject(TEXT("requires owned packages and both explicit editor migration flags"));
    USkeleton* Skeleton = SourceMontage->GetSkeleton();
    const IAnimationDataModel* NeutralModel = NeutralIdle->GetDataModel();
    if (!Skeleton || OwnedSequence->GetSkeleton() != Skeleton || NeutralIdle->GetSkeleton() != Skeleton
        || !NeutralModel || !OwnedSequence->GetDataModel() || SourceMontage->SlotAnimTracks.Num() != 1
        || SourceMontage->SlotAnimTracks[0].SlotName != TEXT("FullBody")
        || NeutralIdle->IsValidAdditive()) return Reject(TEXT("skeleton, FullBody slot or neutral source invalid"));
    const FReferenceSkeleton& Ref = Skeleton->GetReferenceSkeleton();
    const int32 BoneCount = Ref.GetRawBoneNum();
    const int32 RootIndex = Ref.FindBoneIndex(TEXT("root"));
    const int32 PelvisIndex = Ref.FindBoneIndex(TEXT("pelvis"));
    if (RootIndex != 0 || PelvisIndex < 1 || Ref.GetParentIndex(PelvisIndex) != RootIndex)
        return Reject(TEXT("requires audited pelvis -> root hierarchy"));
    const double SourceLength = SourceMontage->GetPlayLength();
    if (!FMath::IsFinite(SourceLength) || SourceLength <= 0. || SourceLength > 20.)
        return Reject(TEXT("invalid montage duration"));
    const int32 NumFrames = FMath::Max(2, FMath::RoundToInt(SourceLength * 120.));
    // AnimationDataController only accepts compatible frame rates. Standard
    // 120 fps is a multiple of the 30 fps source. A single montage segment uses
    // OutputLength/SourceLength to preserve the exact original gameplay clock.
    const FFrameRate OutputRate(120, 1);
    const double OutputLength = static_cast<double>(NumFrames) / 120.;
    const TArray<FAnimSegment>& Segments = SourceMontage->SlotAnimTracks[0].AnimTrack.AnimSegments;
    if (Segments.IsEmpty()) return Reject(TEXT("empty montage"));
    TMap<FName, int32> CurveFlags;
    const auto GatherCurves = [&CurveFlags](const IAnimationDataModel* Model)
    {
        if (!Model || Model->GetNumberOfTransformCurves() || Model->GetNumberOfAttributes()) return false;
        for (const FFloatCurve& Curve : Model->GetFloatCurves())
            CurveFlags.FindOrAdd(Curve.GetName()) |= Curve.GetCurveTypeFlags();
        return true;
    };
    if (!GatherCurves(NeutralModel)) return Reject(TEXT("neutral has transform curves or attributes; explicit support required"));
    double Cursor = 0.;
    for (const FAnimSegment& Segment : Segments)
    {
        const UAnimSequence* Clip = Cast<UAnimSequence>(Segment.GetAnimReference());
        if (!Clip || Clip == OwnedSequence || Clip->GetSkeleton() != Skeleton || Clip->IsValidAdditive()
            || Segment.LoopingCount != 1 || Segment.AnimPlayRate <= 0.f || !FMath::IsFinite(Segment.AnimPlayRate)
            || !FMath::IsNearlyEqual(Clip->RateScale, 1.f) || FMath::Abs(Segment.StartPos - Cursor) > .001
            || Segment.AnimStartTime < 0.f || Segment.AnimEndTime <= Segment.AnimStartTime
            || Segment.AnimEndTime > Clip->GetPlayLength() + .0001f)
            return Reject(TEXT("source must be contiguous, non-additive, positive-rate non-looping sequences"));
        if (!GatherCurves(Clip->GetDataModel()))
            return Reject(TEXT("source has transform curves or attributes; refusing to silently drop data"));
        Cursor += Segment.GetLength();
    }
    if (FMath::Abs(Cursor - SourceLength) > .001) return Reject(TEXT("segments do not cover the full montage"));
    const auto SampleBone = [&Ref](const IAnimationDataModel* Model, int32 BoneIndex, double Time)
    {
        const FName Name = Ref.GetBoneName(BoneIndex);
        return Model->IsValidBoneTrackName(Name)
            ? Model->EvaluateBoneTrackTransform(Name, Model->GetFrameRate().AsFrameTime(Time), EAnimInterpolationType::Linear)
            : Ref.GetRefBonePose()[BoneIndex];
    };
    TArray<FTransform> Neutral;
    Neutral.SetNum(BoneCount);
    for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
        Neutral[BoneIndex] = SampleBone(NeutralModel, BoneIndex, 0.);
    if (!Neutral[RootIndex].Equals(FTransform::Identity, .0001))
        return Reject(TEXT("neutral root is not the audited identity transform"));
    const FVector NeutralPelvis = Neutral[PelvisIndex].GetTranslation();
    const float BlendSeconds = SourceMontage->BlendIn.GetBlendTime();
    if (!FMath::IsFinite(BlendSeconds) || BlendSeconds <= 0.f)
        return Reject(TEXT("an explicit initial blend interval is required for neutral root zero"));
    struct FBoneKeys
    {
        TArray<FVector3f> Positions;
        TArray<FQuat4f> Rotations;
        TArray<FVector3f> Scales;
    };
    TArray<FBoneKeys> Baked;
    Baked.SetNum(BoneCount);
    for (FBoneKeys& Keys : Baked)
    {
        Keys.Positions.Reserve(NumFrames + 1);
        Keys.Rotations.Reserve(NumFrames + 1);
        Keys.Scales.Reserve(NumFrames + 1);
    }
    TMap<FName, TArray<FRichCurveKey>> BakedCurves;
    for (const auto& Pair : CurveFlags) BakedCurves.Add(Pair.Key).Reserve(NumFrames + 1);
    TArray<FTransform> SourceLocal, BakedLocal, SourceComponent, BakedComponent;
    SourceLocal.SetNum(BoneCount); BakedLocal.SetNum(BoneCount);
    SourceComponent.SetNum(BoneCount); BakedComponent.SetNum(BoneCount);
    double MaximumPoseError = 0.;
    double MinimumForward = 0., MaximumForward = 0., EndForward = 0.;
    // Sample the complete montage timeline, rather than accumulating independent
    // clip offsets. This retains the authored A -> B transition in DoubleClaw.
    for (int32 Frame = 0; Frame <= NumFrames; ++Frame)
    {
        const double Time = SourceLength * static_cast<double>(Frame) / NumFrames;
        const double OutputTime = static_cast<double>(Frame) / 120.;
        const FAnimSegment* Selected = &Segments.Last();
        for (const FAnimSegment& Segment : Segments)
            if (Time < Segment.StartPos + Segment.GetLength() - 1.e-7) { Selected = &Segment; break; }
        const UAnimSequence* Clip = CastChecked<UAnimSequence>(Selected->GetAnimReference());
        const IAnimationDataModel* Model = Clip->GetDataModel();
        const double SourceTime = FMath::Clamp(Selected->AnimStartTime + (Time - Selected->StartPos) * Selected->AnimPlayRate,
            static_cast<double>(Selected->AnimStartTime), static_cast<double>(Selected->AnimEndTime));
        const float U = FMath::Clamp(static_cast<float>(Time / BlendSeconds), 0.f, 1.f);
        const float Alpha = U * U * (3.f - 2.f * U);
        for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
        {
            const FTransform Source = SampleBone(Model, BoneIndex, SourceTime);
            if (Source.ContainsNaN()) return Reject(TEXT("nonfinite source pose"));
            SourceLocal[BoneIndex].Blend(Neutral[BoneIndex], Source, Alpha);
            SourceLocal[BoneIndex].NormalizeRotation();
        }
        if (!SourceLocal[RootIndex].Equals(FTransform::Identity, .0001))
            return Reject(TEXT("source root motion already exists; this pelvis fallback must not replace it"));
        const FVector Pelvis = SourceLocal[PelvisIndex].GetTranslation();
        const FVector Delta(Pelvis.X - NeutralPelvis.X, Pelvis.Y - NeutralPelvis.Y, 0.);
        MinimumForward = FMath::Min(MinimumForward, Delta.Y);
        MaximumForward = FMath::Max(MaximumForward, Delta.Y);
        EndForward = Delta.Y;
        for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
        {
            FTransform Value = SourceLocal[BoneIndex];
            if (BoneIndex == RootIndex) Value.SetTranslation(Delta);
            else if (Ref.GetParentIndex(BoneIndex) == RootIndex)
                Value.AddToTranslation(-Delta); // Includes IK root children, not just pelvis.
            FBoneKeys& Keys = Baked[BoneIndex];
            Keys.Positions.Add(FVector3f(Value.GetTranslation()));
            Keys.Rotations.Add(FQuat4f(Value.GetRotation()));
            Keys.Scales.Add(FVector3f(Value.GetScale3D()));
            BakedLocal[BoneIndex] = FTransform(FQuat(Keys.Rotations.Last()), FVector(Keys.Positions.Last()), FVector(Keys.Scales.Last()));
            BakedLocal[BoneIndex].NormalizeRotation();
            const int32 Parent = Ref.GetParentIndex(BoneIndex);
            SourceComponent[BoneIndex] = Parent == INDEX_NONE ? SourceLocal[BoneIndex] : SourceLocal[BoneIndex] * SourceComponent[Parent];
            BakedComponent[BoneIndex] = Parent == INDEX_NONE ? BakedLocal[BoneIndex] : BakedLocal[BoneIndex] * BakedComponent[Parent];
            SourceComponent[BoneIndex].NormalizeRotation();
            BakedComponent[BoneIndex].NormalizeRotation();
            // Root is intentionally relocated; every descendant retains its pose.
            if (BoneIndex != RootIndex)
            {
                const double Error = FVector::Distance(SourceComponent[BoneIndex].GetTranslation(), BakedComponent[BoneIndex].GetTranslation());
                MaximumPoseError = FMath::Max(MaximumPoseError, Error);
                if (Error > .02 || SourceComponent[BoneIndex].GetRotation().AngularDistance(BakedComponent[BoneIndex].GetRotation()) > .0002)
                    return Reject(TEXT("root/pelvis compensation failed component-space pose preservation"));
            }
        }
        for (auto& Pair : BakedCurves)
        {
            const FAnimationCurveIdentifier Id(Pair.Key, ERawCurveTrackTypes::RCT_Float);
            const FFloatCurve* Curve = Model->FindFloatCurve(Id);
            const FFloatCurve* IdleCurve = NeutralModel->FindFloatCurve(Id);
            const float Value = FMath::Lerp(IdleCurve ? IdleCurve->FloatCurve.Eval(0.f) : 0.f,
                Curve ? Curve->FloatCurve.Eval(static_cast<float>(SourceTime)) : 0.f, Alpha);
            if (!FMath::IsFinite(Value)) return Reject(TEXT("nonfinite animation curve"));
            FRichCurveKey& Key = Pair.Value.Emplace_GetRef(static_cast<float>(OutputTime), Value);
            Key.InterpMode = RCIM_Linear;
        }
    }
    if (!Baked[RootIndex].Positions[0].IsNearlyZero(.0001f)) return Reject(TEXT("baked root must begin at zero"));
    // Only now touch the owned duplicate. No source model, skeleton or montage
    // is modified; caller retains all montage notifies and their original times.
    OwnedSequence->Modify();
    IAnimationDataController& Controller = OwnedSequence->GetController();
    {
        IAnimationDataController::FScopedBracket Bracket(Controller, FText::FromString(TEXT("Boris authored pelvis root motion")), false);
        Controller.ResetModel(false);
        Controller.SetFrameRate(OutputRate, false);
        Controller.SetNumberOfFrames(FFrameNumber(NumFrames), false);
        for (int32 BoneIndex = 0; BoneIndex < BoneCount; ++BoneIndex)
        {
            const FName BoneName = Ref.GetBoneName(BoneIndex);
            const FBoneKeys& Keys = Baked[BoneIndex];
            if (!Controller.AddBoneCurve(BoneName, false)
                || !Controller.SetBoneTrackKeys(BoneName, Keys.Positions, Keys.Rotations, Keys.Scales, false))
                return Reject(TEXT("animation controller refused baked bone keys"));
        }
        for (const auto& Pair : BakedCurves)
        {
            const FAnimationCurveIdentifier Id(Pair.Key, ERawCurveTrackTypes::RCT_Float);
            if (!Controller.AddCurve(Id, CurveFlags[Pair.Key], false) || !Controller.SetCurveKeys(Id, Pair.Value, false))
                return Reject(TEXT("animation controller refused preserved float curve"));
        }
        Controller.NotifyPopulated();
    }
    OwnedSequence->Notifies.Reset();
    OwnedSequence->AuthoredSyncMarkers.Reset();
    // The baker has produced absolute local transforms, regardless of the
    // metadata inherited by the destination duplicate.
    OwnedSequence->AdditiveAnimType = AAT_None;
    OwnedSequence->RateScale = 1.f;
    OwnedSequence->Interpolation = EAnimInterpolationType::Linear;
    OwnedSequence->bEnableRootMotion = true;
    OwnedSequence->bForceRootLock = false;
    OwnedSequence->RootMotionRootLock = ERootMotionRootLock::AnimFirstFrame;
    OwnedSequence->PostEditChange();
    OwnedSequence->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("BORIS_ROOT_BAKE_COMPLETE %s frames=%d rate=%d/%d length=%.8f original_montage_length=%.8f segment_rate=%.8f curves=%d neutral_pelvis=(%.4f,%.4f) forward_min=%.4f max=%.4f end=%.4f max_pose_error_cm=%.8f"),
        *GetNameSafe(OwnedSequence), NumFrames, OutputRate.Numerator, OutputRate.Denominator, OwnedSequence->GetPlayLength(),
        SourceLength, OutputLength / SourceLength, BakedCurves.Num(), NeutralPelvis.X, NeutralPelvis.Y,
        MinimumForward, MaximumForward, EndForward, MaximumPoseError);
    return FMath::Abs(OwnedSequence->GetPlayLength() - OutputLength) <= .00002;
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::ApplyLowGrabRootTranslationCurve(UAnimSequence* Baseline,
    UAnimSequence* OwnedSequence, const TArray<float>& Times, const TArray<float>& ForwardOffsets)
{
    return ApplyAttackRootTranslationCurve(Baseline, OwnedSequence, Times, ForwardOffsets);
}

bool USamuraiEnemyAssetLibrary::ApplyAttackRootTranslationCurve(UAnimSequence* Baseline,
    UAnimSequence* OwnedSequence, const TArray<float>& Times, const TArray<float>& ForwardOffsets)
{
#if WITH_EDITOR
    const auto Reject = [](const TCHAR* Reason)
    {
        UE_LOG(LogTemp, Error, TEXT("BORIS_ATTACK_ROOT_CURVE_REJECT: %s"), Reason);
        return false;
    };
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyEnemyAssets"))
        || !IsValid(Baseline) || !IsValid(OwnedSequence) || Baseline == OwnedSequence)
        return Reject(TEXT("requires distinct owned packages and explicit editor flags"));
    const bool bLegacyLowGrab = FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisLowGrab"))
        && Baseline->GetPathName() == TEXT("/Game/SamuraiEnemy/Boris/RootMotion/AS_Boris_LowGrab_LungeBaseline.AS_Boris_LowGrab_LungeBaseline")
        && OwnedSequence->GetPathName() == TEXT("/Game/SamuraiEnemy/Boris/RootMotion/AS_Boris_LowGrab_Lunge_RM.AS_Boris_LowGrab_Lunge_RM");
    const bool bPresentation = FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisPresentation"))
        && Baseline->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/RootMotion/"))
        && OwnedSequence->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/RootMotion/"));
    if (!bLegacyLowGrab && !bPresentation) return Reject(TEXT("requires approved owned root-motion packages and migration flag"));
    const float MaximumOffset = bPresentation ? 650.f : 150.f;
    const IAnimationDataModel* SourceModel = Baseline->GetDataModel();
    const IAnimationDataModel* TargetModel = OwnedSequence->GetDataModel();
    if (!SourceModel || !TargetModel || !Baseline->GetSkeleton()
        || Baseline->GetSkeleton() != OwnedSequence->GetSkeleton() || Baseline->IsValidAdditive()
        || !Baseline->bEnableRootMotion || !SourceModel->IsValidBoneTrackName(TEXT("root"))
        || SourceModel->GetFrameRate() != TargetModel->GetFrameRate()
        || SourceModel->GetNumberOfFrames() != TargetModel->GetNumberOfFrames()
        || !FMath::IsNearlyEqual(Baseline->GetPlayLength(), OwnedSequence->GetPlayLength(), .00001f)
        || !FMath::IsNearlyEqual(Baseline->RateScale, 1.f))
        return Reject(TEXT("target must be a fresh compatible duplicate of the immutable baseline"));
    const float Length = Baseline->GetPlayLength();
    if (Times.Num() < 3 || Times.Num() != ForwardOffsets.Num()
        || !FMath::IsNearlyZero(Times[0]) || !FMath::IsNearlyZero(ForwardOffsets[0])
        || !FMath::IsNearlyEqual(Times.Last(), Length, .00002f))
        return Reject(TEXT("curve must cover the exact sequence timeline and start at zero"));
    for (int32 Index = 0; Index < Times.Num(); ++Index)
    {
        if (!FMath::IsFinite(Times[Index]) || !FMath::IsFinite(ForwardOffsets[Index])
            || ForwardOffsets[Index] < 0.f || ForwardOffsets[Index] > MaximumOffset
            || (Index > 0 && (Times[Index] <= Times[Index - 1] || ForwardOffsets[Index] < ForwardOffsets[Index - 1])))
            return Reject(TEXT("curve keys must be finite, increasing and within the migration authoring bound"));
    }
    const FReferenceSkeleton& Ref = Baseline->GetSkeleton()->GetReferenceSkeleton();
    if (Ref.FindBoneIndex(TEXT("root")) != 0) return Reject(TEXT("root hierarchy differs from audited Boris skeleton"));
    const int32 NumFrames = SourceModel->GetNumberOfFrames();
    TArray<FVector3f> Positions, Scales;
    TArray<FQuat4f> Rotations;
    Positions.Reserve(NumFrames + 1); Scales.Reserve(NumFrames + 1); Rotations.Reserve(NumFrames + 1);
    int32 Interval = 0;
    float Minimum = TNumericLimits<float>::Max(), Maximum = TNumericLimits<float>::Lowest();
    for (int32 Frame = 0; Frame <= NumFrames; ++Frame)
    {
        const FFrameTime FrameTime(Frame);
        const float Time = FMath::Min(Length, static_cast<float>(SourceModel->GetFrameRate().AsSeconds(FrameTime)));
        const FTransform Root = SourceModel->EvaluateBoneTrackTransform(TEXT("root"), FrameTime, EAnimInterpolationType::Linear);
        // Verify the complete duplicate before any mutation, including the root.
        // A repeated helper call cannot silently add another lunge to its result.
        for (int32 BoneIndex = 0; BoneIndex < Ref.GetRawBoneNum(); ++BoneIndex)
        {
            const FName Name = Ref.GetBoneName(BoneIndex);
            const bool HasSource = SourceModel->IsValidBoneTrackName(Name);
            if (HasSource != TargetModel->IsValidBoneTrackName(Name)
                || (HasSource && !SourceModel->EvaluateBoneTrackTransform(Name, FrameTime, EAnimInterpolationType::Linear).Equals(
                    TargetModel->EvaluateBoneTrackTransform(Name, FrameTime, EAnimInterpolationType::Linear), .00001)))
                return Reject(TEXT("target bone data differs from the immutable baseline; refusing to accumulate offsets"));
        }
        if (!Root.GetRotation().Equals(FQuat::Identity, .00001) || FMath::Abs(Root.GetTranslation().Z) > .001)
            return Reject(TEXT("audited horizontal-only identity-rotation root required"));
        while (Interval + 1 < Times.Num() - 1 && Time > Times[Interval + 1]) ++Interval;
        const float Alpha = FMath::Clamp((Time - Times[Interval]) / (Times[Interval + 1] - Times[Interval]), 0.f, 1.f);
        const float Smooth = Alpha * Alpha * (3.f - 2.f * Alpha);
        const float AddedForward = FMath::Lerp(ForwardOffsets[Interval], ForwardOffsets[Interval + 1], Smooth);
        FVector Translation = Root.GetTranslation();
        Translation.Y += AddedForward;
        Positions.Add(FVector3f(Translation)); Rotations.Add(FQuat4f(Root.GetRotation())); Scales.Add(FVector3f(Root.GetScale3D()));
        Minimum = FMath::Min(Minimum, static_cast<float>(Translation.Y));
        Maximum = FMath::Max(Maximum, static_cast<float>(Translation.Y));
    }
    OwnedSequence->Modify();
    IAnimationDataController& Controller = OwnedSequence->GetController();
    {
        IAnimationDataController::FScopedBracket Bracket(Controller, NSLOCTEXT("SamuraiEnemy", "AttackRootCurve", "Author attack forward root trajectory"), false);
        // Only root keys change: every float curve, bone pose, notify and frame
        // remains inherited byte-for-byte in the animation data model.
        if (!Controller.SetBoneTrackKeys(TEXT("root"), Positions, Rotations, Scales, false))
            return Reject(TEXT("animation controller refused root track keys"));
    }
    OwnedSequence->bEnableRootMotion = true;
    OwnedSequence->bForceRootLock = false;
    OwnedSequence->RootMotionRootLock = ERootMotionRootLock::AnimFirstFrame;
    OwnedSequence->PostEditChange();
    OwnedSequence->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("BORIS_ATTACK_ROOT_CURVE_COMPLETE %s added=%.3fcm forward_min=%.3f max=%.3f end=%.3f frames=%d"),
        *OwnedSequence->GetName(), ForwardOffsets.Last(), Minimum, Maximum, Positions.Last().Y, NumFrames);
    return FMath::IsNearlyEqual(OwnedSequence->GetPlayLength(), Length, .00001f);
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::PrepareLowGrabAirPose(UAnimSequence* Source, UAnimSequence* OwnedSequence)
{
#if WITH_EDITOR
    const auto Reject = [](const TCHAR* Reason)
    {
        UE_LOG(LogTemp, Error, TEXT("BORIS_LOWGRAB_AIR_REJECT: %s"), Reason);
        return false;
    };
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyEnemyAssets"))
        || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisLowGrab"))
        || !IsValid(Source) || !IsValid(OwnedSequence) || Source == OwnedSequence
        || Source->GetPathName() != TEXT("/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Hit/Inplace/GhostSamurai_APose_Hit_Up_Inplace.GhostSamurai_APose_Hit_Up_Inplace")
        || OwnedSequence->GetPathName() != TEXT("/Game/SamuraiEnemy/Boris/Reactions/AS_Player_Boris_LowGrabAir.AS_Player_Boris_LowGrabAir"))
        return Reject(TEXT("requires exact source/owned target and explicit LowGrab authoring flags"));
    const IAnimationDataModel* SourceModel = Source->GetDataModel();
    const IAnimationDataModel* TargetModel = OwnedSequence->GetDataModel();
    if (!SourceModel || !TargetModel || !Source->GetSkeleton() || Source->GetSkeleton() != OwnedSequence->GetSkeleton()
        || Source->IsValidAdditive() || SourceModel->GetFrameRate() != TargetModel->GetFrameRate()
        || SourceModel->GetNumberOfFrames() != TargetModel->GetNumberOfFrames()
        || !SourceModel->IsValidBoneTrackName(TEXT("Pelvis")) || !SourceModel->IsValidBoneTrackName(TEXT("Root")))
        return Reject(TEXT("requires an unmodified source duplicate and complete Root/Pelvis tracks"));
    const FReferenceSkeleton& Ref = Source->GetSkeleton()->GetReferenceSkeleton();
    const int32 RootIndex = Ref.FindBoneIndex(TEXT("Root")), PelvisIndex = Ref.FindBoneIndex(TEXT("Pelvis"));
    if (RootIndex != 0 || PelvisIndex < 1 || Ref.GetParentIndex(PelvisIndex) != RootIndex)
        return Reject(TEXT("player skeleton must have direct Root -> Pelvis hierarchy"));
    const FVector InitialPelvis = SourceModel->EvaluateBoneTrackTransform(TEXT("Pelvis"), FFrameTime(0), EAnimInterpolationType::Linear).GetTranslation();
    struct FChildKeys { FName Name; TArray<FVector3f> Positions, Scales; TArray<FQuat4f> Rotations; };
    TArray<FChildKeys> Children;
    for (int32 Bone = 1; Bone < Ref.GetRawBoneNum(); ++Bone)
    {
        if (Ref.GetParentIndex(Bone) == RootIndex)
        {
            FChildKeys& Keys = Children.AddDefaulted_GetRef();
            Keys.Name = Ref.GetBoneName(Bone);
            if (!SourceModel->IsValidBoneTrackName(Keys.Name)) return Reject(TEXT("all direct root children need source tracks"));
        }
    }
    const int32 NumFrames = SourceModel->GetNumberOfFrames();
    for (int32 Frame = 0; Frame <= NumFrames; ++Frame)
    {
        const FFrameTime Time(Frame);
        const FTransform Root = SourceModel->EvaluateBoneTrackTransform(TEXT("Root"), Time, EAnimInterpolationType::Linear);
        if (!Root.Equals(FTransform::Identity, .0001)) return Reject(TEXT("in-place source root must stay identity"));
        for (int32 Bone = 0; Bone < Ref.GetRawBoneNum(); ++Bone)
        {
            const FName Name = Ref.GetBoneName(Bone);
            const bool Present = SourceModel->IsValidBoneTrackName(Name);
            if (Present != TargetModel->IsValidBoneTrackName(Name)
                || (Present && !SourceModel->EvaluateBoneTrackTransform(Name, Time, EAnimInterpolationType::Linear).Equals(
                    TargetModel->EvaluateBoneTrackTransform(Name, Time, EAnimInterpolationType::Linear), .00001)))
                return Reject(TEXT("target has already changed; refusing to strip its trajectory twice"));
        }
        const FVector Travel = SourceModel->EvaluateBoneTrackTransform(TEXT("Pelvis"), Time, EAnimInterpolationType::Linear).GetTranslation() - InitialPelvis;
        for (FChildKeys& Keys : Children)
        {
            const FTransform Pose = SourceModel->EvaluateBoneTrackTransform(Keys.Name, Time, EAnimInterpolationType::Linear);
            Keys.Positions.Add(FVector3f(Pose.GetTranslation() - Travel));
            Keys.Rotations.Add(FQuat4f(Pose.GetRotation())); Keys.Scales.Add(FVector3f(Pose.GetScale3D()));
        }
    }
    OwnedSequence->Modify();
    IAnimationDataController& Controller = OwnedSequence->GetController();
    {
        IAnimationDataController::FScopedBracket Bracket(Controller, NSLOCTEXT("SamuraiEnemy", "LowGrabAir", "Remove launch trajectory from player air pose"), false);
        for (const FChildKeys& Keys : Children)
            if (!Controller.SetBoneTrackKeys(Keys.Name, Keys.Positions, Keys.Rotations, Keys.Scales, false))
                return Reject(TEXT("animation controller refused normalized root-child tracks"));
    }
    OwnedSequence->bEnableRootMotion = false;
    OwnedSequence->bForceRootLock = false;
    OwnedSequence->PostEditChange();
    OwnedSequence->MarkPackageDirty();
    UE_LOG(LogTemp, Display, TEXT("BORIS_LOWGRAB_AIR_COMPLETE %s pelvis=(%.3f,%.3f,%.3f) frames=%d compensated_root_children=%d"),
        *OwnedSequence->GetName(), InitialPelvis.X, InitialPelvis.Y, InitialPelvis.Z, NumFrames, Children.Num());
    return FMath::IsNearlyEqual(OwnedSequence->GetPlayLength(), Source->GetPlayLength(), .00001f);
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::BuildMovingCombo(UAnimMontage* Montage, UAnimSequence* OwnedSequence, UAnimSequence* Left, UAnimSequence* Right)
{
#if WITH_EDITOR
    if (!FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisExchange"))
        || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyEnemyAssets"))
        || !IsValid(Montage) || !IsValid(OwnedSequence) || !IsValid(Left) || !IsValid(Right)
        || !OwnedSequence->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/"))
        || !Montage->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/Boris/"))
        || Left == OwnedSequence || Right == OwnedSequence || Left->IsValidAdditive() || Right->IsValidAdditive()
        || Left->GetSkeleton() != Right->GetSkeleton() || Left->GetSkeleton() != OwnedSequence->GetSkeleton()) return false;
    const FReferenceSkeleton& Ref = Left->GetSkeleton()->GetReferenceSkeleton();
    constexpr float Step = .6f;
    constexpr int32 Frames = 744; // 6.2s; ten .6s strikes, then .2s follow-through.
    struct FKeys { TArray<FVector3f> P, S; TArray<FQuat4f> Q; };
    TArray<FKeys> Keys;
    Keys.SetNum(Ref.GetRawBoneNum());
    const auto Sample = [&Ref](UAnimSequence* Clip, int32 Bone, double T)
    {
        const IAnimationDataModel* Model = Clip->GetDataModel();
        const FName Name = Ref.GetBoneName(Bone);
        return Model->IsValidBoneTrackName(Name) ? Model->EvaluateBoneTrackTransform(Name,
            Model->GetFrameRate().AsFrameTime(FMath::Min(T, static_cast<double>(Clip->GetPlayLength()))), EAnimInterpolationType::Linear)
            : Ref.GetRefBonePose()[Bone];
    };
    for (int32 Frame = 0; Frame <= Frames; ++Frame)
    {
        const double T = Frame / 120.;
        const int32 Strike = FMath::Min(9, FMath::FloorToInt((T + .000001) / Step));
        const double Local = FMath::Max(0., T - Strike * Step);
        UAnimSequence* Clip = Strike % 2 == 0 ? Left : Right;
        UAnimSequence* Previous = Strike % 2 == 0 ? Right : Left;
        const float Alpha = FMath::SmoothStep(0.f, .08f, static_cast<float>(Local));
        for (int32 Bone = 0; Bone < Keys.Num(); ++Bone)
        {
            FTransform Value = Sample(Clip, Bone, Local);
            if (Strike > 0 && Local < .08) Value.Blend(Sample(Previous, Bone, Step), Value, Alpha);
            if (Bone == 0) Value = FTransform::Identity;
            Value.NormalizeRotation();
            Keys[Bone].P.Add(FVector3f(Value.GetTranslation()));
            Keys[Bone].Q.Add(FQuat4f(Value.GetRotation()));
            Keys[Bone].S.Add(FVector3f(Value.GetScale3D()));
        }
    }
    OwnedSequence->Modify();
    IAnimationDataController& C = OwnedSequence->GetController();
    {
        IAnimationDataController::FScopedBracket Bracket(C, FText::FromString(TEXT("Boris alternating moving combo")), false);
        C.ResetModel(false);
        C.SetFrameRate(FFrameRate(120,1), false);
        C.SetNumberOfFrames(FFrameNumber(Frames), false);
        for (int32 B = 0; B < Keys.Num(); ++B)
            if (!C.AddBoneCurve(Ref.GetBoneName(B),false)
                || !C.SetBoneTrackKeys(Ref.GetBoneName(B),Keys[B].P,Keys[B].Q,Keys[B].S,false)) return false;
        C.NotifyPopulated();
    }
    OwnedSequence->Notifies.Reset();
    OwnedSequence->AuthoredSyncMarkers.Reset();
    OwnedSequence->AdditiveAnimType = AAT_None;
    OwnedSequence->bEnableRootMotion = false;
    OwnedSequence->bForceRootLock = true;
    OwnedSequence->RateScale = 1.f;
    OwnedSequence->PostEditChange();
    OwnedSequence->MarkPackageDirty();
    if (!ConfigureMontage(Montage, {OwnedSequence}, {0.f}, {6.2f}, {1.f})) return false;
    Montage->SlotAnimTracks[0].SlotName = TEXT("UpperBody");
    Montage->PostEditChange();
    Montage->MarkPackageDirty();
    return true;
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::ConfigurePlayerLightHit(UAnimMontage* Montage, UAnimSequence* Clip)
{
#if WITH_EDITOR
    if (!FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyPlayerImpact"))
        || !IsValid(Montage) || !IsValid(Clip) || Clip->HasRootMotion()
        || !ConfigureMontage(Montage, {Clip}, {0.f}, {Clip->GetPlayLength()}, {1.35f})) return false;
    Montage->SlotAnimTracks[0].SlotName = TEXT("FullBody");
    Montage->BlendIn.SetBlendTime(.035f);
    Montage->BlendOut.SetBlendTime(.10f);
    Montage->BlendOutTriggerTime = 0.f; // Play the complete reaction before its natural blend-out.
    Montage->PostEditChange();
    Montage->MarkPackageDirty();
    return true;
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::ConfigureComboDeflection(UAnimMontage* Montage, UAnimSequence* Clip)
{
#if WITH_EDITOR
    if (!FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyComboDeflection"))
        || !IsValid(Montage) || !IsValid(Clip) || Clip->HasRootMotion()
        || !ConfigureMontage(Montage, {Clip}, {0.f}, {.30f}, {1.25f})) return false;
    Montage->SlotAnimTracks[0].SlotName = TEXT("ComboDeflection");
    // Runtime registers the group in memory. Never save the vendor skeleton.
    Montage->BlendIn.SetBlendTime(.035f);
    Montage->BlendOut.SetBlendTime(.06f);
    Montage->PostEditChange();
    Montage->MarkPackageDirty();
    return true;
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::ConfigureMontage(UAnimMontage* Montage,
    const TArray<UAnimSequence*>& Clips, const TArray<float>& Starts,
    const TArray<float>& Ends, const TArray<float>& Rates)
{
#if WITH_EDITOR
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyEnemyAssets"))
        || !IsValid(Montage) || !Montage->GetPathName().StartsWith(TEXT("/Game/SamuraiEnemy/"))
        || Clips.IsEmpty() || Clips.Num() != Starts.Num() || Clips.Num() != Ends.Num() || Clips.Num() != Rates.Num())
        return false;
    TArray<FAnimSegment> Segments;
    float Cursor = 0.f;
    for (int32 I = 0; I < Clips.Num(); ++I)
    {
        if (!IsValid(Clips[I]) || Clips[I]->GetSkeleton() != Montage->GetSkeleton()
            || !FMath::IsFinite(Starts[I]) || !FMath::IsFinite(Ends[I]) || !FMath::IsFinite(Rates[I])
            || Starts[I] < 0.f || Ends[I] <= Starts[I] || Ends[I] > Clips[I]->GetPlayLength() + KINDA_SMALL_NUMBER
            || FMath::Abs(Rates[I]) <= UE_SMALL_NUMBER
            || (Rates[I] < 0.f && !FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisBalance")))
            || !FMath::IsNearlyEqual(Clips[I]->RateScale, 1.f)) return false;
        FAnimSegment& Segment = Segments.AddDefaulted_GetRef();
        Segment.SetAnimReference(Clips[I], true);
        Segment.StartPos = Cursor;
        Segment.AnimStartTime = Starts[I];
        Segment.AnimEndTime = FMath::Min(Ends[I], Clips[I]->GetPlayLength());
        Segment.AnimPlayRate = Rates[I];
        Segment.LoopingCount = 1;
        Cursor += Segment.GetLength();
    }
    Montage->Modify();
    Montage->SlotAnimTracks.SetNum(1);
    Montage->SlotAnimTracks[0].SlotName = TEXT("FullBody");
    Montage->SlotAnimTracks[0].AnimTrack.AnimSegments = MoveTemp(Segments);
    Montage->SetCompositeLength(Cursor);
    Montage->UpdateLinkableElements();
    Montage->RefreshCacheData();
    Montage->PostEditChange();
    Montage->MarkPackageDirty();
    return FMath::IsNearlyEqual(Montage->GetPlayLength(), Cursor, .001f)
        && FMath::IsNearlyEqual(Montage->CalculateSequenceLength(), Cursor, .001f);
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::CapturePIEViewport(APlayerController* PlayerController, const FString& Filename, bool bIncludeUI)
{
    const FString OutputPath = FPaths::ConvertRelativePathToFull(Filename);
    const FString AllowedDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CodexEnemy"));
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiEnemyPIEValidate"))
        || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiEnemyPIECapture"))
        || !IsValid(PlayerController) || !PlayerController->IsLocalController()
        || !FPaths::IsUnderDirectory(OutputPath, AllowedDirectory)) return false;
    UWorld* World = PlayerController->GetWorld();
    if (!World || World->WorldType != EWorldType::PIE) return false;
    UGameViewportClient* Client = World->GetGameViewport();
    FViewport* Viewport = Client ? Client->Viewport : nullptr;
    if (!Viewport || Client->GetWorld() != World) return false;
    FIntPoint Size = Viewport->GetSizeXY();
    if (Size.X <= 0 || Size.Y <= 0) return false;
    TArray<FColor> Pixels;
    // Read the already-rendered PIE surface; never pause, advance or substitute a pose.
    if (bIncludeUI)
    {
        if (!FSlateApplication::IsInitialized() || !Client->GetWindow().IsValid()) return false;
        FIntVector CapturedSize;
        if (!FSlateApplication::Get().TakeScreenshot(Client->GetWindow().ToSharedRef(),Pixels,CapturedSize)) return false;
        Size=FIntPoint(CapturedSize.X,CapturedSize.Y);
    }
    else if (!GetViewportScreenShot(Viewport, Pixels, FIntRect(FIntPoint::ZeroValue, Size))) return false;
    if (Pixels.Num() != static_cast<int64>(Size.X) * Size.Y) return false;
    for (FColor& Pixel : Pixels) Pixel.A = 255;
    TArray64<uint8> PNG;
    FImageUtils::PNGCompressImageArray(Size.X, Size.Y, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), PNG);
    return !PNG.IsEmpty() && FFileHelper::SaveArrayToFile(PNG, *OutputPath);
}

bool USamuraiEnemyAssetLibrary::ClickPIEReplayButton(APlayerController* PlayerController)
{
#if WITH_EDITOR
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(),TEXT("SamuraiContactValidate"))
        || !FParse::Param(FCommandLine::Get(),TEXT("SamuraiEnemyPIEValidate"))
        || !IsValid(PlayerController) || !PlayerController->IsLocalController()
        || PlayerController->GetWorld()->WorldType!=EWorldType::PIE || !FSlateApplication::IsInitialized()) return false;
    ASamuraiGameMode* Mode=PlayerController->GetWorld()->GetAuthGameMode<ASamuraiGameMode>();
    if (!Mode || !Mode->ResultWidget || !Mode->ResultWidget->IsInViewport()) return false;
    TFunction<TSharedPtr<SWidget>(TSharedRef<SWidget>)> FindButton;
    FindButton=[&FindButton](TSharedRef<SWidget> Widget)->TSharedPtr<SWidget>
    {
        if (Widget->GetType()==FName(TEXT("SButton"))) return Widget;
        FChildren* Children=Widget->GetChildren();
        for (int32 Index=0;Index<Children->Num();++Index)
            if (TSharedPtr<SWidget> Found=FindButton(Children->GetChildAt(Index))) return Found;
        return nullptr;
    };
    TSharedPtr<SWidget> Button=FindButton(Mode->ResultWidget->TakeWidget());
    FWidgetPath Path;
    if (!Button || !FSlateApplication::Get().GeneratePathToWidgetUnchecked(Button.ToSharedRef(),Path)) return false;
    // A generated focus path has no virtual-pointer array. Pointer routing
    // requires the input-path constructor even for ordinary screen coordinates.
    TArray<FWidgetAndPointer> PointerWidgets;
    for (int32 Index=0;Index<Path.Widgets.Num();++Index) PointerWidgets.Emplace(Path.Widgets[Index]);
    Path=FWidgetPath(MakeArrayView(PointerWidgets));
    const FVector2D Position=Button->GetCachedGeometry().GetAbsolutePosition()+Button->GetCachedGeometry().GetAbsoluteSize()*.5f;
    TSet<FKey> Pressed;
    const FPointerEvent Move(0,Position,Position,Pressed,EKeys::Invalid,0,FModifierKeysState());
    FSlateApplication::Get().RoutePointerMoveEvent(Path,Move,true);
    Pressed.Add(EKeys::LeftMouseButton);
    const FPointerEvent Down(0,Position,Position,Pressed,EKeys::LeftMouseButton,0,FModifierKeysState());
    // Route through Slate's generated hit path. RenderOffscreen deliberately
    // uses a null platform application, so OS-window hit testing is unavailable.
    FSlateApplication::Get().RoutePointerDownEvent(Path,Down);
    Pressed.Reset();
    const FPointerEvent Up(0,Position,Position,Pressed,EKeys::LeftMouseButton,0,FModifierKeysState());
    return FSlateApplication::Get().RoutePointerUpEvent(Path,Up).IsEventHandled();
#else
    return false;
#endif
}

bool USamuraiEnemyAssetLibrary::BuildArenaNavigation(UWorld* World, ANavMeshBoundsVolume* Bounds)
{
#if WITH_EDITOR
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiCreateEnemyArena"))
        || !IsValid(World) || !IsValid(Bounds) || Bounds->GetWorld() != World
        || World->GetOutermost()->GetName() != TEXT("/Game/SamuraiEnemy/Maps/L_BorisCombatArena")) return false;
    UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    if (!Navigation)
    {
        FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::EditorMode);
        Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    }
    if (!Navigation) return false;
    // Commandlets do not run the editor's deferred 16-frame async-unlock ticker.
    // Finish the actual pending work before releasing only that loading lock.
    FlushAsyncLoading();
    FAssetCompilingManager::Get().FinishAllCompilation();
    FlushAsyncLoading();
    if (IsAsyncLoading() || FAssetCompilingManager::Get().GetNumRemainingAssets() != 0) return false;
    Navigation->RemoveNavigationBuildLock(ENavigationBuildLock::AsyncLoadLock,
        UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
    // Only the named navigation actor created by this task may be replaced.
    // Unsupported historical per-instance dimensions are not a supported-agent config.
    for (TActorIterator<ARecastNavMesh> It(World); It; ++It)
    {
        ARecastNavMesh* Existing = *It;
        if (Existing->GetActorLabel() == TEXT("BorisArena_RecastNavigation")
            && (!FMath::IsNearlyEqual(Existing->GetConfig().AgentRadius, 52.f)
                || !FMath::IsNearlyEqual(Existing->GetConfig().AgentHeight, 216.f)))
        {
            Navigation->UnregisterNavData(Existing);
            World->DestroyActor(Existing);
        }
    }
    Navigation->OnNavigationBoundsUpdated(Bounds);
    ANavigationData* Data = Navigation->GetDefaultNavDataInstance(FNavigationSystem::Create);
    if (!Data) return false;
    // The engine owns navigation-data creation. Python may then set the ordinary
    // EditAnywhere RuntimeGeneration property before saving the new arena.
    Data->Modify();
    Data->SetActorLabel(TEXT("BorisArena_RecastNavigation"));
    Navigation->Build();
    Data->EnsureBuildCompletion();
    Data->MarkPackageDirty();
    World->MarkPackageDirty();
    ARecastNavMesh* Recast = Cast<ARecastNavMesh>(Data);
    FNavLocation Projected;
    const bool bUsable = Recast && FMath::IsNearlyEqual(Data->GetConfig().AgentRadius, 52.f)
        && FMath::IsNearlyEqual(Data->GetConfig().AgentHeight, 216.f) && Recast->GetNumActiveTiles() > 0
        && Navigation->ProjectPointToNavigation(FVector(0, 0, 50), Projected, FVector(100, 100, 250), Data);
    UE_LOG(LogTemp, Display, TEXT("Boris arena navigation build: radius=%.1f height=%.1f active_tiles=%d projected_center=%d locked=%d"),
        Data->GetConfig().AgentRadius, Data->GetConfig().AgentHeight, Recast ? Recast->GetNumActiveTiles() : 0,
        bUsable, Navigation->IsNavigationBuildingLocked());
    return bUsable;
#else
    return false;
#endif
}

TArray<FVector> USamuraiEnemyAssetLibrary::QueryNavigationPath(UWorld* World, FVector Start, FVector End, AActor* PathContext)
{
    TArray<FVector> Points;
    if (!IsInGameThread() || !FParse::Param(FCommandLine::Get(), TEXT("SamuraiEnemyPIEValidate"))
        || !IsValid(World) || World->WorldType != EWorldType::PIE || !IsValid(PathContext)
        || PathContext->GetWorld() != World) return Points;
    UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
    if (!Navigation) return Points;
    const APawn* Pawn = Cast<APawn>(PathContext);
    const ANavigationData* Data = Pawn ? Navigation->GetNavDataForProps(Pawn->GetNavAgentPropertiesRef(), Start)
        : Navigation->GetDefaultNavDataInstance();
    if (!Data) return Points;
    const FPathFindingQuery Query(PathContext, *Data, Start, End, Data->GetDefaultQueryFilter());
    const FPathFindingResult Result = Navigation->FindPathSync(Query, EPathFindingMode::Regular);
    if (Result.IsSuccessful() && Result.Path.IsValid() && !Result.Path->IsPartial())
        for (const FNavPathPoint& Point : Result.Path->GetPathPoints()) Points.Add(Point.Location);
    return Points;
}

FString USamuraiEnemyAssetLibrary::AuditParticleTrailTemplate(UParticleSystem* ParticleSystem)
{
#if WITH_EDITOR
    if (!IsInGameThread() || !(FParse::Param(FCommandLine::Get(), TEXT("SamuraiApplyBorisPresentation"))
        || FParse::Param(FCommandLine::Get(), TEXT("SamuraiBorisSlamAudit")))
        || !IsValid(ParticleSystem) || !ParticleSystem->GetPathName().StartsWith(TEXT("/Game/ParagonBoris/FX/")))
        return TEXT("{\"error\":\"Dedicated presentation audit and Boris particle asset required\"}");
    FString Rows;
    int32 EnabledAnimTrailLods = 0;
    for (int32 EmitterIndex = 0; EmitterIndex < ParticleSystem->Emitters.Num(); ++EmitterIndex)
    {
        const UParticleEmitter* Emitter = ParticleSystem->Emitters[EmitterIndex];
        if (!Emitter) continue;
        for (int32 LodIndex = 0; LodIndex < Emitter->LODLevels.Num(); ++LodIndex)
        {
            const UParticleLODLevel* Lod = Emitter->LODLevels[LodIndex];
            if (!Lod) continue;
            const bool bAnimTrail = Lod->TypeDataModule && Lod->TypeDataModule->IsA<UParticleModuleTypeDataAnimTrail>();
            if (Lod->bEnabled && bAnimTrail) ++EnabledAnimTrailLods;
            if (!Rows.IsEmpty()) Rows += TEXT(",");
            // Native class identifiers contain no JSON escaping characters.
            const FString Type = Lod->TypeDataModule ? Lod->TypeDataModule->GetClass()->GetName() : TEXT("None");
            Rows += FString::Printf(TEXT("{\"emitter\":%d,\"lod\":%d,\"enabled\":%s,\"class\":\"%s\",\"loops\":%d,\"duration\":%.4f}"),
                EmitterIndex, LodIndex, Lod->bEnabled ? TEXT("true") : TEXT("false"), *Type,
                Lod->RequiredModule ? Lod->RequiredModule->EmitterLoops : -1,
                Lod->RequiredModule ? Lod->RequiredModule->EmitterDuration : 0.f);
        }
    }
    return FString::Printf(TEXT("{\"enabled_anim_trail_lods\":%d,\"lods\":[%s]}"), EnabledAnimTrailLods, *Rows);
#else
    return TEXT("{\"error\":\"Editor-only particle inspection\"}");
#endif
}
