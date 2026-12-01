#include "SamuraiCombatFeedbackComponent.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiAirborneReactionComponent.h"
#include "SamuraiGameplayAbility.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/SamuraiFocusTarget.h"
#include "Samurai/SamuraiWeaponTraceComponent.h"
#include "Animation/AnimMontage.h"
#include "AudioDeviceHandle.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProceduralMeshComponent.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace SamuraiFeedback
{
    struct FGeometry
    {
        TArray<FVector> Vertices, Normals;
        TArray<int32> Triangles;
        TArray<FVector2D> UV;
        TArray<FLinearColor> Colors;
        void Quad(FVector A, FVector B, FVector C, FVector D, FLinearColor Color, FVector Origin)
        {
            const int32 Start = Vertices.Num();
            const FVector Normal = FVector::CrossProduct(B-A,C-A).GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
            Vertices.Append({A-Origin,B-Origin,C-Origin,D-Origin});
            Normals.Append({Normal,Normal,Normal,Normal});
            Triangles.Append({Start,Start+1,Start+2,Start,Start+2,Start+3});
            UV.Append({FVector2D(0,0),FVector2D(0,1),FVector2D(1,1),FVector2D(1,0)});
            Colors.Append({Color,Color,Color,Color});
        }
        void Submit(UProceduralMeshComponent* Mesh, int32 Section) const
        {
            if (Vertices.IsEmpty()) { Mesh->ClearMeshSection(Section); return; }
            Mesh->CreateMeshSection_LinearColor(Section,Vertices,Triangles,Normals,UV,Colors,TArray<FProcMeshTangent>(),false);
        }
    };
    FVector SafeSide(FVector Axis, FVector ViewDirection)
    {
        FVector Side = FVector::CrossProduct(Axis,ViewDirection).GetSafeNormal();
        if (Side.IsNearlyZero()) Side = FVector::CrossProduct(Axis,FVector::RightVector).GetSafeNormal();
        return Side.IsNearlyZero() ? FVector::ForwardVector : Side;
    }
}

USamuraiCombatFeedbackComponent::USamuraiCombatFeedbackComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    // Damage traces run in PostPhysics. A later group orders presentation after
    // them without depending on a disabled trace tick: visiting that tick as a
    // prerequisite would suppress its first frame when a montage notify enables it.
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
    TrailMaterialAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Materials/M_CounterRibbon.M_CounterRibbon"));
    SoftMaterialAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Materials/M_CounterSoftPulse.M_CounterSoftPulse"));
    ImpactSoundAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/SW_CounterMetalImpact.SW_CounterMetalImpact"));
    GroundSoundAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/SW_CounterGroundImpact.SW_CounterGroundImpact"));
}

void USamuraiCombatFeedbackComponent::BeginPlay()
{
    Super::BeginPlay();
    TrailMaterial = TrailMaterialAsset.LoadSynchronous();
    SoftMaterial = SoftMaterialAsset.LoadSynchronous();
    ImpactSound = ImpactSoundAsset.LoadSynchronous();
    GroundSound = GroundSoundAsset.LoadSynchronous();
    bFeedbackAssetsReady = TrailMaterial && SoftMaterial && ImpactSound && GroundSound;
    if (!bFeedbackAssetsReady) UE_LOG(LogTemp,Warning,TEXT("Samurai feedback assets missing; run author_combat_feedback.py with its apply flag."));
    if (!GetOwner()) return;
    EffectMesh = NewObject<UProceduralMeshComponent>(GetOwner(),TEXT("CounterFeedbackMesh"),RF_Transient);
    EffectMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    EffectMesh->SetGenerateOverlapEvents(false);
    EffectMesh->SetCanEverAffectNavigation(false);
    EffectMesh->SetCastShadow(false);
    EffectMesh->bReceivesDecals = false;
    EffectMesh->SetAbsolute(true,true,true);
    EffectMesh->RegisterComponent();
    EffectMesh->SetMaterial(0,TrailMaterial);
    EffectMesh->SetMaterial(1,TrailMaterial);
    EffectMesh->SetMaterial(2,SoftMaterial);
    const auto MakeAudio = [this](const TCHAR* Name)
    {
        UAudioComponent* Audio = NewObject<UAudioComponent>(GetOwner(),FName(Name),RF_Transient);
        Audio->bAutoActivate = false;
        Audio->bAutoDestroy = false;
        Audio->bStopWhenOwnerDestroyed = true;
        Audio->bAllowSpatialization = true;
        Audio->bIsUISound = false;
        Audio->SetAbsolute(true,true,true);
        FSoundAttenuationSettings Settings;
        Settings.bAttenuate = true;
        Settings.bSpatialize = true;
        Settings.AttenuationShape = EAttenuationShape::Sphere;
        Settings.AttenuationShapeExtents = FVector(180.f,0.f,0.f);
        Settings.FalloffDistance = 1500.f;
        Settings.bEnableOcclusion = true;
        Settings.OcclusionTraceChannel = ECC_Visibility;
        Settings.OcclusionVolumeAttenuation = .45f;
        Settings.OcclusionLowPassFilterFrequency = 1800.f;
        Audio->AdjustAttenuation(Settings);
        Audio->RegisterComponent();
        return Audio;
    };
    ImpactAudio = MakeAudio(TEXT("CounterImpactAudio"));
    GroundAudio = MakeAudio(TEXT("CounterGroundAudio"));
    if (const ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner()))
    {
        if (Character->GetMesh()) AddTickPrerequisiteComponent(Character->GetMesh());
    }
    UpdateAudioState();
}

bool USamuraiCombatFeedbackComponent::OwnerAlive() const
{
    const ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner());
    return IsValid(GetOwner()) && !GetOwner()->IsActorBeingDestroyed()
        && (!Character || !Character->CombatAttributes || Character->CombatAttributes->GetHealth() > 0.f);
}

bool USamuraiCombatFeedbackComponent::SampleBlade(FBladeSample& Sample) const
{
    const ASamuraiCharacter* Character = Cast<ASamuraiCharacter>(GetOwner());
    const USamuraiCombatComponent* Combat = Character ? Character->Combat : nullptr;
    if (!Character || !IsValid(Character->WeaponMesh) || !Combat || !Combat->IsCounterSkill()
        || Combat->ActionSerial != CounterSerial || !Combat->GetActiveAbility()) return false;
    const UAnimMontage* Montage = Combat->GetActiveAbility()->GetActionMontage();
    const float TrackTime = Combat->GetActiveAbility()->GetMontagePosition();
    if (!Montage || Montage->SlotAnimTracks.IsEmpty()) return false;
    const FAnimSegment* Segment = Montage->SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(TrackTime);
    if (!Segment) return false;
    Sample.SourceTime = Segment->ConvertTrackPosToAnimPos(TrackTime);
    const FTransform Transform = Character->WeaponMesh->GetComponentTransform();
    Sample.Base = Transform.TransformPosition(FVector(0.f,5.f,0.f));
    Sample.Tip = Transform.TransformPosition(FVector(0.f,96.f,0.f));
    return FMath::IsFinite(Sample.SourceTime) && !Sample.Base.ContainsNaN() && !Sample.Tip.ContainsNaN();
}

void USamuraiCombatFeedbackComponent::CacheBlade()
{
    FBladeSample Sample;
    if (!SampleBlade(Sample)) return;
    // Store poses silently. A missing/immune/zero-damage Slam never reveals them.
    if (!BladeHistory.IsEmpty() && Sample.SourceTime < BladeHistory.Last().SourceTime) BladeHistory.Reset();
    if (BladeHistory.IsEmpty() || FVector::DistSquared(Sample.Tip,BladeHistory.Last().Tip) > .25f)
        BladeHistory.Add(Sample);
    while (BladeHistory.Num() > 2 && (BladeHistory.Num() > 32 || Sample.SourceTime-BladeHistory[0].SourceTime > .09f))
        BladeHistory.RemoveAt(0);
    if (TrailStarted >= 0. && Sample.SourceTime <= 1.335f)
    {
        if (VisibleTrail.IsEmpty() || FVector::DistSquared(Sample.Tip,VisibleTrail.Last().Tip) > .25f)
            VisibleTrail.Add(Sample);
        float Arc = 0.f;
        int32 First = VisibleTrail.Num()-1;
        while (First > 0)
        {
            const float Next = FVector::Distance(VisibleTrail[First].Tip,VisibleTrail[First-1].Tip);
            if (Sample.SourceTime-VisibleTrail[First-1].SourceTime > .09f) break;
            if (Arc+Next > 125.f)
            {
                // Keep a clipped piece of a fast between-frame blade segment,
                // rather than losing the whole tail at 30 Hz. This is cosmetic.
                const float Alpha = FMath::Clamp((125.f-Arc)/FMath::Max(.001f,Next),0.f,1.f);
                FBladeSample& Clip = VisibleTrail[First-1];
                Clip.Base = FMath::Lerp(VisibleTrail[First].Base,Clip.Base,Alpha);
                Clip.Tip = FMath::Lerp(VisibleTrail[First].Tip,Clip.Tip,Alpha);
                Clip.SourceTime = FMath::Lerp(VisibleTrail[First].SourceTime,Clip.SourceTime,Alpha);
                --First;
                break;
            }
            Arc += Next;
            --First;
        }
        if (First > 0) VisibleTrail.RemoveAt(0,First);
    }
}

void USamuraiCombatFeedbackComponent::BeginCounter(int32 Serial)
{
    if (Serial < 0 || Serial <= LatestCounterSerial || !OwnerAlive() || !GetWorld()) return;
    ClearVisualsAndAudio();
    LatestCounterSerial = CounterSerial = Serial;
    bAccepting = true;
    bMainImpactConfirmed = bTrailCounted = false;
    BladeHistory.Reset();
    RenderOrigin = GetOwner()->GetActorLocation();
    if (EffectMesh) EffectMesh->SetWorldLocation(RenderOrigin);
    CounterStarted = GetWorld()->GetRealTimeSeconds();
    PruneGroundBatches(CounterStarted);
    SetComponentTickEnabled(true);
}

void USamuraiCombatFeedbackComponent::PlaySpatialCue(UAudioComponent* Audio, USoundBase* Sound, FVector Point, float Volume)
{
    UpdateAudioState();
    if (!Audio || !Sound || !bAudioDeviceAvailable) return;
    Audio->Stop();
    Audio->SetWorldLocation(Point);
    Audio->SetSound(Sound);
    Audio->SetVolumeMultiplier(FMath::Clamp(Volume,0.f,1.f));
    Audio->SetPitchMultiplier(1.f);
    Audio->Play();
    UpdateAudioState();
}

void USamuraiCombatFeedbackComponent::ConfirmSlamImpact(const FHitResult& Hit, int32 Serial, float AppliedDamage)
{
    if (!bAccepting || Serial != CounterSerial || !OwnerAlive() || !GetWorld()
        || !FMath::IsFinite(AppliedDamage) || AppliedDamage <= 0.f) return;
    if (AActor* Victim = Hit.GetActor(); IsValid(Victim))
        if (USamuraiAirborneReactionComponent* Reaction = Victim->FindComponentByClass<USamuraiAirborneReactionComponent>())
            if (Reaction->IsAirborne() && Reaction->GetCounterSource()==GetOwner() && Reaction->ActiveCounterSerial==Serial)
            {
                FCommittedGroundBatch& Batch = GroundBatches.FindOrAdd(Serial);
                if (Batch.ExpiresAt <= 0.) Batch.ExpiresAt = GetWorld()->GetRealTimeSeconds()+3.;
                if (!Batch.ConfirmedVictims.Contains(Victim))
                {
                    Batch.ConfirmedVictims.Add(Victim);
                    Batch.PendingVictims.Add(Victim);
                }
                // Subscribe when the physical slam is committed. An older
                // cancelled batch may have expired during this Counter's lift;
                // its cleanup must not leave the new landing without a listener.
                Reaction->OnSlamGroundImpact.AddUniqueDynamic(this, &USamuraiCombatFeedbackComponent::HandleSlamGroundImpact);
            }
    if (bMainImpactConfirmed) return;
    bMainImpactConfirmed = true;
    CacheBlade();
    VisibleTrail = BladeHistory;
    TrailStarted = GetWorld()->GetRealTimeSeconds();
    FVector Point = Hit.bStartPenetrating ? Hit.Location : Hit.ImpactPoint;
    if (Point.ContainsNaN()) Point = !BladeHistory.IsEmpty() ? BladeHistory.Last().Tip : GetOwner()->GetActorLocation();
    const FVector PhysicalPoint = Point;
    FVector Normal = (Hit.bStartPenetrating ? Hit.Normal : Hit.ImpactNormal).GetSafeNormal();
    if (Normal.ContainsNaN() || Normal.IsNearlyZero()) Normal = (GetOwner()->GetActorLocation()-Point).GetSafeNormal();
    if (Normal.IsNearlyZero()) Normal = FVector::UpVector;
    // Generic initial-overlap hits provide an MTD for the swept shape centre,
    // not a surface contact. Move only the cosmetic anchor out by that amount.
    if (Hit.bStartPenetrating && FMath::IsFinite(Hit.PenetrationDepth))
        Point += Normal*FMath::Clamp(static_cast<double>(Hit.PenetrationDepth)+2.,0.,24.);
    // The training capsule's rounded cap is inside its visible flat-ended
    // cylinder. Resolve this known mesh analytically; arbitrary enemy bounds
    // are not reliable render surfaces and retain the normal hit/MTD fallback.
    const ASamuraiFocusTarget* FocusTarget = Cast<ASamuraiFocusTarget>(Hit.GetActor());
    const UStaticMeshComponent* Body = FocusTarget ? FocusTarget->Body.Get() : nullptr;
    const UStaticMesh* Shape = IsValid(Body) ? Body->GetStaticMesh() : nullptr;
    if (Shape && Shape->GetPathName()==TEXT("/Engine/BasicShapes/Cylinder.Cylinder"))
    {
        const FBox Bounds = Shape->GetBoundingBox();
        const FVector Extent = Bounds.GetExtent();
        const double Radius = FMath::Min(Extent.X,Extent.Y);
        const FTransform BodyWorld = Body->GetComponentTransform();
        const FVector LocalPoint = BodyWorld.InverseTransformPosition(PhysicalPoint)-Bounds.GetCenter();
        if (Bounds.IsValid && Radius>UE_SMALL_NUMBER && Extent.Z>UE_SMALL_NUMBER
            && LocalPoint.SizeSquared2D()<=FMath::Square(Radius)+UE_KINDA_SMALL_NUMBER
            && FMath::Abs(LocalPoint.Z)<=Extent.Z+UE_KINDA_SMALL_NUMBER)
        {
            FVector ReliefDirection = Normal;
            if (Hit.bStartPenetrating)
            {
                // An initial overlap has no unique entry surface. Its minimum
                // depenetration can point through the far side of the body;
                // use the attacker's side for this known shape, never the camera.
                const FVector TowardAttacker = (GetOwner()->GetActorLocation()-PhysicalPoint).GetSafeNormal();
                if (!TowardAttacker.ContainsNaN() && !TowardAttacker.IsNearlyZero()) ReliefDirection = TowardAttacker;
            }
            // Include inverse scale: the ray parameter remains world cm.
            const FVector LocalDirection = BodyWorld.InverseTransformVector(ReliefDirection);
            double ExitDistance = BIG_NUMBER;
            const double A = LocalDirection.SizeSquared2D();
            const double B = 2.*(LocalPoint.X*LocalDirection.X+LocalPoint.Y*LocalDirection.Y);
            const double C = LocalPoint.SizeSquared2D()-FMath::Square(Radius);
            if (A>UE_SMALL_NUMBER)
                ExitDistance = (-B+FMath::Sqrt(FMath::Max(0.,B*B-4.*A*C)))/(2.*A);
            if (FMath::Abs(LocalDirection.Z)>UE_SMALL_NUMBER)
                ExitDistance = FMath::Min(ExitDistance,
                    ((LocalDirection.Z>0. ? Extent.Z : -Extent.Z)-LocalPoint.Z)/LocalDirection.Z);
            if (FMath::IsFinite(ExitDistance) && ExitDistance >= 0. && ExitDistance < BIG_NUMBER)
            {
                Point = PhysicalPoint+ReliefDirection*FMath::Clamp(ExitDistance+2.,0.,Hit.bStartPenetrating ? 60. : 24.);
                Normal = ReliefDirection;
            }
        }
    }
    LastImpactPoint = PhysicalPoint;
    LastImpactVisualPoint = Point;
    if (FParse::Param(FCommandLine::Get(),TEXT("SamuraiGuardValidate")) || FParse::Param(FCommandLine::Get(),TEXT("SamuraiGuardPIEValidate")))
        UE_LOG(LogTemp,Display,TEXT("Samurai impact anchor serial=%d penetrating=%d depth=%.3f physical=%s visual=%s normal=%s offset=%.3f"),
            Serial,Hit.bStartPenetrating,Hit.PenetrationDepth,*PhysicalPoint.ToCompactString(),*Point.ToCompactString(),
            *Normal.ToCompactString(),FVector::Distance(PhysicalPoint,Point));
    Contacts.Add({Point,Normal,TrailStarted,Serial,false});
    ++ImpactCount;
    // The positive-damage contact already played SwordCut through CombatAudio.
    // Keep the separate victim-ground impact below, without a second metal hit.
    RebuildVisuals(TrailStarted);
}

void USamuraiCombatFeedbackComponent::HandleSlamGroundImpact(AActor* Attacker, AActor* Victim, int32 Serial, FVector Point, FVector Normal)
{
    FCommittedGroundBatch* Batch = GroundBatches.Find(Serial);
    if (!Batch || Attacker != GetOwner() || !OwnerAlive() || !IsValid(Victim) || !Batch->PendingVictims.Contains(Victim)
        || !GetWorld() || Point.ContainsNaN() || Normal.ContainsNaN() || Normal.GetSafeNormal().Z < .5f) return;
    const double Now = GetWorld()->GetRealTimeSeconds();
    if (Now > Batch->ExpiresAt) { PruneGroundBatches(Now); return; }
    Batch->PendingVictims.Remove(Victim);
    ++Batch->LandedCount;
    ++GroundImpactCount;
    // Cleaving a group may mark several real landings; keep the visual/audio budget bounded.
    if (Batch->LandedCount <= 4)
    {
        // Read the actual scaled collision footprint at contact. Tiny puffs
        // hidden inside a wide victim communicate no impact at all.
        const UCapsuleComponent* Capsule = Victim->FindComponentByClass<UCapsuleComponent>();
        const float Radius = Capsule ? Capsule->GetScaledCapsuleRadius() : 24.f;
        const float Footprint = FMath::IsFinite(Radius) ? FMath::Clamp(Radius,12.f,80.f) : 24.f;
        Contacts.Add({Point,Normal.GetSafeNormal(),Now,Serial+Batch->LandedCount*31,true,Footprint});
    }
    if (!Batch->bSoundIssued)
    {
        Batch->bSoundIssued = true;
        ++GroundSoundCount;
        PlaySpatialCue(GroundAudio,GroundSound,Point,GroundVolume);
    }
    // A previous action's short visual exit must not erase a newly committed
    // physical landing. Its own .30 s tail is independent of the current action.
    EndFadeStarted = -1.;
    UnbindGroundIfUnused(Victim);
    SetComponentTickEnabled(true);
    RebuildVisuals(GetWorld()->GetRealTimeSeconds());
}

void USamuraiCombatFeedbackComponent::RebuildVisuals(double Now)
{
    ActiveVisualCount = 0;
    bTrailVisible = false;
    if (!EffectMesh) return;
    SamuraiFeedback::FGeometry Ribbon, Sparks, Soft;
    const float EndFade = EndFadeStarted >= 0. ? FMath::Clamp(1.f-static_cast<float>(Now-EndFadeStarted)/.10f,0.f,1.f) : 1.f;
    FVector ViewLocation = GetOwner() ? GetOwner()->GetActorLocation()+FVector(-300.f,0.f,150.f) : FVector::ZeroVector;
    if (const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
        if (PC->PlayerCameraManager) ViewLocation = PC->PlayerCameraManager->GetCameraLocation();
    const float TrailAge = TrailStarted >= 0. ? static_cast<float>(Now-TrailStarted) : BIG_NUMBER;
    const float TrailFade = FMath::Clamp(1.f-TrailAge/FMath::Clamp(TrailLifetime,.08f,.3f),0.f,1.f)*EndFade;
    if (TrailFade > .002f && TrailMaterial)
    {
        for (int32 I=1; I<VisibleTrail.Num(); ++I)
        {
            const FBladeSample& A = VisibleTrail[I-1];
            const FBladeSample& B = VisibleTrail[I];
            if (FVector::DistSquared(A.Tip,B.Tip) < .25f) continue;
            const float Tail = float(I)/FMath::Max(1,VisibleTrail.Num()-1);
            Ribbon.Quad(FMath::Lerp(A.Base,A.Tip,.70f),A.Tip,B.Tip,FMath::Lerp(B.Base,B.Tip,.70f),
                FLinearColor(.8f,.93f,1.f,.40f*TrailFade*Tail),RenderOrigin);
        }
    }
    bTrailVisible = !Ribbon.Vertices.IsEmpty();
    if (bTrailVisible)
    {
        ++ActiveVisualCount;
        if (!bTrailCounted) { bTrailCounted = true; ++TrailCount; }
    }
    if (TrailAge > FMath::Clamp(TrailLifetime,.08f,.3f)) { TrailStarted = -1.; VisibleTrail.Reset(); }
    for (int32 I=Contacts.Num()-1; I>=0; --I)
    {
        const FContactVisual& Contact = Contacts[I];
        const float Age = FMath::Max(0.f,static_cast<float>(Now-Contact.Started));
        const float Life = Contact.bGround ? .30f : .16f;
        if (Age >= Life || EndFade <= .001f) { Contacts.RemoveAtSwap(I); continue; }
        ++ActiveVisualCount;
        const float Fade = FMath::Square(1.f-Age/Life)*EndFade;
        FRandomStream Random(Contact.Seed);
        const FVector N = Contact.Normal;
        const FVector T = SamuraiFeedback::SafeSide(N,FVector::ForwardVector);
        const FVector B = FVector::CrossProduct(N,T).GetSafeNormal();
        if (Contact.bGround)
        {
            // Three separate low puffs just beyond the real footprint; their
            // small local quads do not form a continuous ring or fog wall.
            for (int32 J=0; J<3; ++J)
            {
                const float Angle = Random.FRandRange(0.f,2.f*PI);
                const FVector Direction = T*FMath::Cos(Angle)+B*FMath::Sin(Angle);
                const FVector P = Contact.Point+N*(1.5f+Age*6.f)+Direction*(Contact.FootprintRadius+5.f+Age*55.f);
                const float Size = Random.FRandRange(7.f,12.f)+Age*14.f;
                Soft.Quad(P-T*Size-B*Size,P+T*Size-B*Size,P+T*Size+B*Size,P-T*Size+B*Size,
                    FLinearColor(.56f,.43f,.27f,.22f*Fade),RenderOrigin);
            }
        }
        else if (Age < .075f)
        {
            const FVector View = (ViewLocation-Contact.Point).GetSafeNormal();
            const FVector Right = SamuraiFeedback::SafeSide(View,FVector::UpVector);
            const FVector Up = FVector::CrossProduct(View,Right).GetSafeNormal();
            const float Size = 9.f+Age*32.f;
            const FVector P = Contact.Point+N*1.5f;
            Soft.Quad(P-Right*Size-Up*Size,P+Right*Size-Up*Size,P+Right*Size+Up*Size,P-Right*Size+Up*Size,
                FLinearColor(1.5f,1.1f,.55f,.65f*Fade),RenderOrigin);
        }
        for (int32 J=0; J<6; ++J)
        {
            const float Angle = Random.FRandRange(0.f,2.f*PI);
            const FVector Radial = T*FMath::Cos(Angle)+B*FMath::Sin(Angle);
            const FVector Dir = (Radial+N*Random.FRandRange(.2f,.65f)).GetSafeNormal();
            const float Speed = Contact.bGround ? Random.FRandRange(90.f,170.f) : Random.FRandRange(160.f,260.f);
            const FVector EdgeOffset = Contact.bGround ? Radial*(Contact.FootprintRadius+5.f) : FVector::ZeroVector;
            const FVector P = Contact.Point+EdgeOffset+N*2.f+Dir*Speed*Age-FVector::UpVector*(Contact.bGround ? 130.f : 45.f)*Age*Age;
            const FVector Side = SamuraiFeedback::SafeSide(Dir,(ViewLocation-P).GetSafeNormal())*(Contact.bGround ? .8f : .65f);
            const float Length = (Contact.bGround ? 2.5f : 6.f)*(1.f-Age/Life);
            Sparks.Quad(P-Dir*Length-Side,P-Dir*Length+Side,P+Dir*Length+Side,P+Dir*Length-Side,
                Contact.bGround ? FLinearColor(.65f,.48f,.26f,.28f*Fade) : FLinearColor(1.3f,.95f,.4f,.8f*Fade),RenderOrigin);
        }
    }
    Ribbon.Submit(EffectMesh,0); Sparks.Submit(EffectMesh,1); Soft.Submit(EffectMesh,2);
}

void USamuraiCombatFeedbackComponent::UpdateAudioState()
{
    bAudioDeviceAvailable = GetWorld() && GetWorld()->GetAudioDevice().IsValid();
    ActiveAudioCount = (ImpactAudio && ImpactAudio->IsPlaying() ? 1 : 0)+(GroundAudio && GroundAudio->IsPlaying() ? 1 : 0);
}

void USamuraiCombatFeedbackComponent::EndCounter(int32 Serial, bool bImmediate)
{
    // Death can arrive after recovery advanced ActionSerial. It must still clear
    // committed old landings immediately; stale live-action callbacks cannot.
    if (Serial != CounterSerial && !(bImmediate && !OwnerAlive())) return;
    bAccepting = false;
    CounterSerial = INDEX_NONE;
    BladeHistory.Reset();
    if (bImmediate) { PruneGroundBatches(0.,true); ClearVisualsAndAudio(); SetComponentTickEnabled(false); }
    else
    {
        EndFadeStarted = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.;
        if (ImpactAudio && ImpactAudio->IsPlaying()) ImpactAudio->FadeOut(.05f,0.f);
        if (GroundAudio && GroundAudio->IsPlaying()) GroundAudio->FadeOut(.05f,0.f);
    }
}

void USamuraiCombatFeedbackComponent::UnbindGroundIfUnused(AActor* Victim)
{
    if (!IsValid(Victim)) return;
    for (const auto& Pair : GroundBatches)
        if (Pair.Value.PendingVictims.Contains(Victim)) return;
    if (USamuraiAirborneReactionComponent* Reaction = Victim->FindComponentByClass<USamuraiAirborneReactionComponent>())
        Reaction->OnSlamGroundImpact.RemoveDynamic(this,&USamuraiCombatFeedbackComponent::HandleSlamGroundImpact);
}

void USamuraiCombatFeedbackComponent::PruneGroundBatches(double Now, bool bClearAll)
{
    TSet<TWeakObjectPtr<AActor>> Released;
    for (auto It=GroundBatches.CreateIterator(); It; ++It)
    {
        FCommittedGroundBatch& Batch = It.Value();
        for (auto Victim=Batch.PendingVictims.CreateIterator(); Victim; ++Victim)
            if (!Victim->IsValid()) Victim.RemoveCurrent();
        if (bClearAll || Now > Batch.ExpiresAt || (Batch.PendingVictims.IsEmpty() && It.Key()!=CounterSerial))
        {
            Released.Append(Batch.PendingVictims);
            It.RemoveCurrent();
        }
    }
    for (const auto& Victim : Released) UnbindGroundIfUnused(Victim.Get());
}

void USamuraiCombatFeedbackComponent::ClearVisualsAndAudio()
{
    VisibleTrail.Reset(); Contacts.Reset();
    TrailStarted = EndFadeStarted = -1.;
    ActiveVisualCount = ActiveAudioCount = 0;
    bTrailVisible = false;
    if (EffectMesh) EffectMesh->ClearAllMeshSections();
    if (ImpactAudio) ImpactAudio->Stop();
    if (GroundAudio) GroundAudio->Stop();
}

void USamuraiCombatFeedbackComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime,TickType,TickFunction);
    if (!GetWorld()) return;
    const double Now = GetWorld()->GetRealTimeSeconds();
    if (!OwnerAlive() || (bAccepting && Now-CounterStarted > 6.))
    {
        EndCounter(CounterSerial,true);
        PruneGroundBatches(Now,true);
        ClearVisualsAndAudio();
        SetComponentTickEnabled(false);
        return;
    }
    if (bAccepting) CacheBlade();
    PruneGroundBatches(Now);
    RebuildVisuals(Now);
    UpdateAudioState();
    if (!bAccepting && GroundBatches.IsEmpty() && ActiveVisualCount == 0 && ActiveAudioCount == 0) SetComponentTickEnabled(false);
}

void USamuraiCombatFeedbackComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    bAccepting = false;
    PruneGroundBatches(0.,true);
    ClearVisualsAndAudio();
    if (EffectMesh) EffectMesh->DestroyComponent();
    if (ImpactAudio) ImpactAudio->DestroyComponent();
    if (GroundAudio) GroundAudio->DestroyComponent();
    Super::EndPlay(Reason);
}
