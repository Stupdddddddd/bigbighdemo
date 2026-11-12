#include "SamuraiWeaponTraceComponent.h"

#include "AbilitySystemGlobals.h"
#include "Components/SceneComponent.h"
#include "Components/PrimitiveComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

USamuraiWeaponTraceComponent::USamuraiWeaponTraceComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void USamuraiWeaponTraceComponent::ConfigureBlade(USceneComponent* Source, FName BaseSocket, FVector BaseOffset, FName TipSocket, FVector TipOffset)
{
    ClearWeapon();
    if (!IsValid(Source)) { return; }
    TraceSource = Source;
    BladeBaseSocket = BaseSocket;
    BladeTipSocket = TipSocket;
    BladeBaseOffset = BaseOffset;
    BladeTipOffset = TipOffset;
    // Include the attachment chain: the source may be a non-ticking static sword
    // whose parent skeletal mesh evaluates the actual animated weapon bone.
    for (USceneComponent* Component = Source; Component; Component = Component->GetAttachParent())
    {
        AddTickPrerequisiteComponent(Component);
        PosePrerequisites.Add(Component);
    }
}

bool USamuraiWeaponTraceComponent::ReadBladePose(FBladePose& OutPose) const
{
    const USceneComponent* Source = TraceSource.Get();
    if (!IsValid(Source) || !Source->IsRegistered()
        || (!BladeBaseSocket.IsNone() && !Source->DoesSocketExist(BladeBaseSocket))
        || (!BladeTipSocket.IsNone() && !Source->DoesSocketExist(BladeTipSocket)))
    {
        return false;
    }
    const FTransform BaseFrame = BladeBaseSocket.IsNone() ? Source->GetComponentTransform() : Source->GetSocketTransform(BladeBaseSocket, RTS_World);
    const FTransform TipFrame = BladeTipSocket.IsNone() ? Source->GetComponentTransform() : Source->GetSocketTransform(BladeTipSocket, RTS_World);
    OutPose.Base = BaseFrame.TransformPosition(BladeBaseOffset);
    OutPose.Tip = TipFrame.TransformPosition(BladeTipOffset);
    OutPose.BaseRotation = BaseFrame.GetRotation().GetNormalized();
    OutPose.LocalBlade = OutPose.BaseRotation.UnrotateVector(OutPose.Tip - OutPose.Base);
    return !OutPose.Base.ContainsNaN() && !OutPose.Tip.ContainsNaN() && !OutPose.BaseRotation.ContainsNaN()
        && FVector::DistSquared(OutPose.Base, OutPose.Tip) > UE_SMALL_NUMBER;
}

void USamuraiWeaponTraceComponent::BeginSwing(int32 SwingId)
{
    if (bSwingActive && CurrentSwingId == SwingId) { return; }
    EndSwing();
    if (!ReadBladePose(PreviousPose))
    {
        UE_LOG(LogTemp, Warning, TEXT("Samurai weapon trace cannot begin: missing source, blade endpoints or socket on %s"), *GetNameSafe(GetOwner()));
        return;
    }
    CurrentSwingId = SwingId;
    bSwingActive = true;
    bHasPreviousPose = true;
    SetComponentTickEnabled(true);
}

void USamuraiWeaponTraceComponent::EndSwing()
{
    ++StateSerial;
    bSwingActive = false;
    bHasPreviousPose = false;
    CurrentSwingId = INDEX_NONE;
    UniqueHitCount = 0;
    LastSweepCount = 0;
    PreviousPose = FBladePose();
    HitActors.Reset();
    SetComponentTickEnabled(false);
}

void USamuraiWeaponTraceComponent::RemovePosePrerequisites()
{
    for (const TWeakObjectPtr<UActorComponent>& Component : PosePrerequisites)
    {
        if (Component.IsValid()) { RemoveTickPrerequisiteComponent(Component.Get()); }
    }
    PosePrerequisites.Reset();
}

void USamuraiWeaponTraceComponent::ClearWeapon()
{
    EndSwing();
    RemovePosePrerequisites();
    TraceSource.Reset();
    BladeBaseSocket = NAME_None;
    BladeTipSocket = NAME_None;
    BladeBaseOffset = FVector::ZeroVector;
    BladeTipOffset = FVector::ZeroVector;
}

void USamuraiWeaponTraceComponent::FillIgnoredActors(FCollisionQueryParams& Query) const
{
    if (GetOwner()) { Query.AddIgnoredActor(GetOwner()); }
    if (TraceSource.IsValid() && TraceSource->GetOwner()) { Query.AddIgnoredActor(TraceSource->GetOwner()); }
}

bool USamuraiWeaponTraceComponent::HasClearDamagePath(const FHitResult& Hit) const
{
    if (!GetWorld() || !GetOwner()) { return false; }
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiWeaponOcclusion), false);
    FillIgnoredActors(Query);
    if (Hit.GetActor()) { Query.AddIgnoredActor(Hit.GetActor()); }
    const FVector Start = GetOwner()->GetActorLocation();
    const FVector End = Hit.bStartPenetrating ? Hit.Location : Hit.ImpactPoint;
    FHitResult Obstruction;
    while (GetWorld()->LineTraceSingleByChannel(Obstruction, Start, End, TraceChannel, Query))
    {
        AActor* Actor = Obstruction.GetActor();
        if (IsValid(Actor) && UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor))
        {
            // A damageable character is not a world wall. Permit cleaving multiple targets.
            Query.AddIgnoredActor(Actor);
            continue;
        }
        return false;
    }
    return true;
}

void USamuraiWeaponTraceComponent::SweepSegment(const FVector& From, const FVector& To, float Radius, uint64 ExpectedSerial)
{
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SamuraiWeaponBlade), false);
    FillIgnoredActors(Query);
    Query.bFindInitialOverlaps = true;
    const FCollisionShape Sphere = FCollisionShape::MakeSphere(Radius);
    // Multi-sweep stops at its first blocking actor. Requery after ignoring a
    // damageable blocker, so two targets can both be struck without penetrating a wall.
    while (bSwingActive && StateSerial == ExpectedSerial)
    {
        TArray<FHitResult> Hits;
        ++LastSweepCount;
        GetWorld()->SweepMultiByChannel(Hits, From, To, FQuat::Identity, TraceChannel, Sphere, Query);
        Hits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Time < B.Time; });
        bool bRequery = false;
        for (const FHitResult& Hit : Hits)
        {
            AActor* Actor = Hit.GetActor();
            const bool bDamageable = IsValid(Actor) && UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Actor) != nullptr;
            if (bDamageable)
            {
                if (Hit.bBlockingHit) { Query.AddIgnoredActor(Actor); bRequery = true; }
                if (!HitActors.Contains(Actor) && (!StopAtBlockingWorld || HasClearDamagePath(Hit)))
                {
                    HitActors.Add(Actor);
                    UniqueHitCount = HitActors.Num();
                    if (bDrawDebug) { DrawDebugPoint(GetWorld(), Hit.ImpactPoint, 12.f, FColor::Red, false, DebugLifetime); }
                    OnWeaponHit.Broadcast(Hit, CurrentSwingId);
                    // A hit callback may kill the owner, cancel or start another action.
                    if (!bSwingActive || StateSerial != ExpectedSerial) { return; }
                }
            }
            else if (Hit.bBlockingHit)
            {
                if (StopAtBlockingWorld) { return; }
                if (Actor) { Query.AddIgnoredActor(Actor); bRequery = true; }
                else if (Hit.GetComponent()) { Query.AddIgnoredComponent(Hit.GetComponent()); bRequery = true; }
            }
        }
        if (!bRequery) { break; }
    }
    if (bDrawDebug)
    {
        DrawDebugLine(GetWorld(), From, To, FColor::Cyan, false, DebugLifetime, 0, 0.5f);
        DrawDebugSphere(GetWorld(), To, Radius, 6, FColor::Cyan, false, DebugLifetime, 0, 0.5f);
    }
}

FVector USamuraiWeaponTraceComponent::SampleBlade(const FBladePose& Previous, const FBladePose& Current, float TimeAlpha, float BladeAlpha)
{
    const FVector Base = FMath::Lerp(Previous.Base, Current.Base, TimeAlpha);
    const FQuat Rotation = FQuat::Slerp(Previous.BaseRotation, Current.BaseRotation, TimeAlpha).GetNormalized();
    const FVector LocalBlade = FMath::Lerp(Previous.LocalBlade, Current.LocalBlade, TimeAlpha);
    return Base + Rotation.RotateVector(LocalBlade * BladeAlpha);
}

void USamuraiWeaponTraceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    if (!bSwingActive) { return; }
    FBladePose CurrentPose;
    if (!GetWorld() || !IsValid(GetOwner()) || GetOwner()->IsActorBeingDestroyed() || !ReadBladePose(CurrentPose)) { EndSwing(); return; }
    if (!bHasPreviousPose) { PreviousPose = CurrentPose; bHasPreviousPose = true; }
    const double BaseTravel = FVector::Distance(PreviousPose.Base, CurrentPose.Base);
    const double TipTravel = FVector::Distance(PreviousPose.Tip, CurrentPose.Tip);
    if (FMath::Max(BaseTravel, TipTravel) > FMath::Max(MaximumTrackedDisplacement, 100.f)) { EndSwing(); return; }

    const uint64 ExpectedSerial = StateSerial;
    const double BladeLength = FMath::Max(PreviousPose.LocalBlade.Size(), CurrentPose.LocalBlade.Size());
    const double RotationAngle = PreviousPose.BaseRotation.AngularDistance(CurrentPose.BaseRotation);
    const double MotionBound = BaseTravel + RotationAngle * BladeLength + FVector::Distance(PreviousPose.LocalBlade, CurrentPose.LocalBlade);
    const float Radius = FMath::Max(TraceRadius, 0.5f);
    // Cover both blade length and between-frame travel. A rotating blade follows
    // quaternion-interpolated arcs, rather than only the chord between two tips.
    const int32 SpatialSegments = FMath::Max(1, FMath::CeilToInt32(BladeLength / Radius));
    const int32 TemporalSegments = FMath::Max(1, FMath::CeilToInt32(MotionBound / (2.f * Radius)));
    LastSweepCount = 0;
    for (int32 TimeIndex = 1; TimeIndex <= TemporalSegments; ++TimeIndex)
    {
        const float FromAlpha = float(TimeIndex - 1) / TemporalSegments;
        const float ToAlpha = float(TimeIndex) / TemporalSegments;
        for (int32 BladeIndex = 0; BladeIndex <= SpatialSegments; ++BladeIndex)
        {
            const float BladeAlpha = float(BladeIndex) / SpatialSegments;
            SweepSegment(SampleBlade(PreviousPose, CurrentPose, FromAlpha, BladeAlpha), SampleBlade(PreviousPose, CurrentPose, ToAlpha, BladeAlpha), Radius, ExpectedSerial);
            if (!bSwingActive || StateSerial != ExpectedSerial) { return; }
        }
    }
    PreviousPose = CurrentPose;
}

void USamuraiWeaponTraceComponent::Deactivate()
{
    EndSwing();
    Super::Deactivate();
}

void USamuraiWeaponTraceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ClearWeapon();
    OnWeaponHit.Clear();
    Super::EndPlay(EndPlayReason);
}
