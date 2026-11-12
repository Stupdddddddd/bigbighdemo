#include "SamuraiFocusTarget.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

ASamuraiFocusTarget::ASamuraiFocusTarget()
{
    PrimaryActorTick.bCanEverTick = false;
    Tags.Add(TEXT("SamuraiFocusTarget"));
    SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(SceneRoot);

    Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
    Body->SetupAttachment(SceneRoot);
    Body->SetRelativeLocation(FVector(0.f, 0.f, 80.f));
    Body->SetRelativeScale3D(FVector(0.65f, 0.65f, 1.6f));
    Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);

    Marker = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Marker"));
    Marker->SetupAttachment(SceneRoot);
    Marker->SetRelativeLocation(FVector(0.f, 0.f, 190.f));
    Marker->SetRelativeScale3D(FVector(0.22f));
    Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Marker->SetCastShadow(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (Cylinder.Succeeded()) { Body->SetStaticMesh(Cylinder.Object); }
    if (Sphere.Succeeded()) { Marker->SetStaticMesh(Sphere.Object); }
}

FVector ASamuraiFocusTarget::GetFocusPoint() const
{
    return GetActorTransform().TransformPosition(FocusOffset);
}
