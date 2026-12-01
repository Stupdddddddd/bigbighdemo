#include "SamuraiWeaponImpactComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/SkeletalBodySetup.h"

namespace SamuraiSwordImpact
{
    void GetViewFrame(const AActor* Owner, FVector& Position, FVector& Right, FVector& Up)
    {
        Position=Owner->GetActorLocation()-Owner->GetActorForwardVector()*200.f+FVector(0,0,100);
        Right=Owner->GetActorRightVector(); Up=FVector::UpVector;
        if (const APawn* Player=Cast<APawn>(Owner))
            if (const APlayerController* PC=Cast<APlayerController>(Player->GetController()))
                if (PC->PlayerCameraManager)
                {
                    Position=PC->PlayerCameraManager->GetCameraLocation();
                    const FRotationMatrix View(PC->PlayerCameraManager->GetCameraRotation());
                    Right=View.GetUnitAxis(EAxis::Y); Up=View.GetUnitAxis(EAxis::Z);
                }
    }

    FVector VisibleSurfacePoint(const USkeletalMeshComponent* Mesh, FVector RegionPoint,
        FName SurfaceBone, const FBox& LocalBounds, FVector ViewPosition, float Clearance)
    {
        // The contacted bone remains the anchor, but the ribbon lives just in
        // front of that body's visible surface. Boris has mesh collision off;
        // authored physics geometry remains available without enabling queries.
        FBox Bounds=SurfaceBone.IsNone() ? Mesh->Bounds.GetBox()
            : LocalBounds.TransformBy(Mesh->GetSocketTransform(SurfaceBone));
        if (!Bounds.IsValid) return RegionPoint;
        const FVector ToView=(ViewPosition-RegionPoint).GetSafeNormal();
        const FVector Extent=Bounds.GetExtent();
        const float SurfaceDepth=FVector::DotProduct(Bounds.GetCenter()-RegionPoint,ToView)
            +FVector::DotProduct(Extent,ToView.GetAbs());
        return RegionPoint+ToView*(FMath::Max(0.f,SurfaceDepth)+Clearance);
    }
}

USamuraiWeaponImpactComponent::USamuraiWeaponImpactComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}
void USamuraiWeaponImpactComponent::BeginPlay()
{
    Super::BeginPlay();
    Material = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/SamuraiCombat/Feedback/Materials/M_CounterRibbon.M_CounterRibbon"));
    if (GetNetMode() == NM_DedicatedServer) return;
    Visual = NewObject<UProceduralMeshComponent>(GetOwner(), TEXT("ConfirmedSwordCuts"), RF_Transient);
    Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Visual->SetGenerateOverlapEvents(false);
    Visual->SetCanEverAffectNavigation(false);
    Visual->SetCastShadow(false);
    Visual->SetAbsolute(true,true,true);
    Visual->RegisterComponent();
    Visual->SetMaterial(0,Material);
}
void USamuraiWeaponImpactComponent::ConfirmHit(const FHitResult& Hit, int32 Serial, FName Group, ESamuraiActionId Action)
{
    const ACharacter* Victim = Cast<ACharacter>(Hit.GetActor());
    if (!GetWorld() || !Victim || !Victim->GetMesh() || Serial < SeenSerial || Group.IsNone()) return;
    if (Serial != SeenSerial) { SeenGroups.Reset(); SeenSerial = Serial; }
    TSet<FName>& Seen = SeenGroups.FindOrAdd(Hit.GetActor());
    if (Seen.Contains(Group)) return;
    Seen.Add(Group);
    USkeletalMeshComponent* Mesh = Victim->GetMesh();
    FVector Point = Hit.bStartPenetrating ? FVector(Hit.Location) : FVector(Hit.ImpactPoint);
    if (Point.ContainsNaN()) return;
    FVector BoneLocation;
    const FName Bone = Mesh->FindClosestBone(Point, &BoneLocation);
    if (Bone.IsNone()) return;
    // Preserve the contacted region in bone space; an internal bone position
    // alone is not a visible skin position on Boris's thick chest and shoulders.
    Point = BoneLocation + (Point - BoneLocation).GetClampedToMaxSize(28.f);
    FName SurfaceBone=NAME_None;
    FBox SurfaceBounds(ForceInit);
    if (const UPhysicsAsset* Physics=Mesh->GetPhysicsAsset())
        for (FName Candidate=Bone; !Candidate.IsNone(); Candidate=Mesh->GetParentBone(Candidate))
        {
            const int32 Index=Physics->FindBodyIndex(Candidate);
            if (!Physics->SkeletalBodySetups.IsValidIndex(Index) || !Physics->SkeletalBodySetups[Index]) continue;
            const FBox LocalBounds=Physics->SkeletalBodySetups[Index]->AggGeom.CalcAABB(FTransform::Identity);
            if (!LocalBounds.IsValid) continue;
            SurfaceBone=Candidate; SurfaceBounds=LocalBounds; break;
        }
    FVector ViewPosition,Right,Up;
    SamuraiSwordImpact::GetViewFrame(GetOwner(),ViewPosition,Right,Up);
    float Degrees = Action == ESamuraiActionId::Light1 ? 40.f
        : (Action == ESamuraiActionId::Light2 ? -42.f : (Action == ESamuraiActionId::Light3 ? 4.f : 78.f));
    Degrees += static_cast<float>(GetTypeHash(Group) % 13) - 6.f;
    const float Angle = FMath::DegreesToRadians(Degrees);
    const FVector Direction = (Right*FMath::Cos(Angle)+Up*FMath::Sin(Angle)).GetSafeNormal();
    const FTransform Anchor = Mesh->GetSocketTransform(Bone);
    if (Cuts.Num() >= 16) Cuts.RemoveAt(0);
    Cuts.Add({Mesh,Bone,Anchor.InverseTransformPosition(Point),SurfaceBone,SurfaceBounds,Angle,GetWorld()->GetRealTimeSeconds()});
    LastSlashPoint=SamuraiSwordImpact::VisibleSurfacePoint(Mesh,Point,SurfaceBone,SurfaceBounds,ViewPosition,FMath::Clamp(SurfaceClearance,2.f,35.f));
    LastSurfaceOffset=FVector::Distance(Point,LastSlashPoint);
    LastSlashDirection = Direction; LastSlashBone = Bone; LastSurfaceBone=SurfaceBone;
    ++SlashCount;
    SetComponentTickEnabled(true);
}
void USamuraiWeaponImpactComponent::TickComponent(float Delta, ELevelTick Type, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(Delta,Type,TickFunction);
    TArray<FVector> Vertices, Normals;
    TArray<int32> Triangles;
    TArray<FVector2D> UV;
    TArray<FLinearColor> Colors;
    const double Now = GetWorld()->GetRealTimeSeconds();
    const float Lifetime = FMath::Clamp(SlashLifetime,.08f,.4f);
    const FVector Origin = GetOwner()->GetActorLocation();
    FVector ViewPosition,Right,Up;
    SamuraiSwordImpact::GetViewFrame(GetOwner(),ViewPosition,Right,Up);
    for (int32 I=Cuts.Num()-1; I>=0; --I)
    {
        const FCut& Cut = Cuts[I];
        const float Age = static_cast<float>(Now-Cut.Started);
        if (!Cut.Mesh.IsValid() || Age >= Lifetime) { Cuts.RemoveAtSwap(I); continue; }
        const FTransform Anchor = Cut.Mesh->GetSocketTransform(Cut.Bone);
        const FVector Centre=SamuraiSwordImpact::VisibleSurfacePoint(Cut.Mesh.Get(),Anchor.TransformPosition(Cut.Point),
            Cut.SurfaceBone,Cut.SurfaceBounds,ViewPosition,FMath::Clamp(SurfaceClearance,2.f,35.f));
        // Keep the cut readable while a hit reaction rotates the body or the
        // parry camera moves. Its position still follows the struck bone.
        const FVector Direction=(Right*FMath::Cos(Cut.Angle)+Up*FMath::Sin(Cut.Angle)).GetSafeNormal();
        const FVector Across=(-Right*FMath::Sin(Cut.Angle)+Up*FMath::Cos(Cut.Angle)).GetSafeNormal();
        const FVector Normal = FVector::CrossProduct(Direction,Across).GetSafeNormal();
        const float Fade = FMath::Square(1.f-Age/Lifetime);
        const float Length = FMath::Clamp(SlashLength,30.f,250.f)*(0.8f+0.2f*FMath::Clamp(Age/.04f,0.f,1.f));
        for (int32 Layer=0; Layer<2; ++Layer)
            for (int32 Segment=0; Segment<10; ++Segment)
            {
                const float T0=Segment/10.f, T1=(Segment+1)/10.f;
                const FVector A=Centre+Direction*((T0-.5f)*Length)+Across*(FMath::Sin(T0*PI)*Length*.075f)+Normal*(Layer*.15f);
                const FVector B=Centre+Direction*((T1-.5f)*Length)+Across*(FMath::Sin(T1*PI)*Length*.075f)+Normal*(Layer*.15f);
                const float Width=FMath::Clamp(SlashWidth,2.f,20.f)*(Layer==0 ? 1.f : .23f);
                const FVector W0=Across*(Width*FMath::Sin(T0*PI)*Fade), W1=Across*(Width*FMath::Sin(T1*PI)*Fade);
                const int32 First=Vertices.Num();
                Vertices.Append({A-W0-Origin,A+W0-Origin,B+W1-Origin,B-W1-Origin});
                Normals.Append({Normal,Normal,Normal,Normal});
                UV.Append({FVector2D(T0,0),FVector2D(T0,1),FVector2D(T1,1),FVector2D(T1,0)});
                const FLinearColor Color=Layer==0 ? FLinearColor(2.4f,.72f,.2f,.85f*Fade) : FLinearColor(4.f,3.7f,2.6f,Fade);
                Colors.Append({Color,Color,Color,Color});
                Triangles.Append({First,First+1,First+2,First,First+2,First+3});
            }
    }
    ActiveSlashCount = Cuts.Num();
    if (Visual)
    {
        Visual->SetWorldLocation(Origin);
        if (Vertices.IsEmpty()) Visual->ClearAllMeshSections();
        else Visual->CreateMeshSection_LinearColor(0,Vertices,Triangles,Normals,UV,Colors,TArray<FProcMeshTangent>(),false);
    }
    if (Cuts.IsEmpty()) SetComponentTickEnabled(false);
}
void USamuraiWeaponImpactComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    Cuts.Reset(); SeenGroups.Reset();
    if (Visual) Visual->DestroyComponent();
    Super::EndPlay(Reason);
}
