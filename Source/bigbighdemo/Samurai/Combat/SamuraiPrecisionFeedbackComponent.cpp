#include "SamuraiPrecisionFeedbackComponent.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/SamuraiCameraComponent.h"
#include "SamuraiCombatAttributeSet.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"

USamuraiPrecisionFeedbackComponent::USamuraiPrecisionFeedbackComponent()
{
    PrimaryComponentTick.bCanEverTick=true; PrimaryComponentTick.bStartWithTickEnabled=false;
    PrimaryComponentTick.TickGroup=TG_PostUpdateWork;
}
void USamuraiPrecisionFeedbackComponent::Confirm(AActor* Threat,float HoldSeconds,const FHitResult* Hit)
{ BeginContact(Threat,HoldSeconds,Hit,false); }

void USamuraiPrecisionFeedbackComponent::ConfirmTap(AActor* Threat,const FHitResult* Hit)
{
    if (ASamuraiCharacter* Player=Cast<ASamuraiCharacter>(GetOwner()))
        Player->SamuraiCamera->BeginPrecisionDefense(Threat,FMath::Clamp(TapCloseupSeconds,.2f,.6f));
    BeginContact(Threat,FMath::Clamp(TapTimeReleaseSeconds,.12f,.3f),Hit,true);
}

void USamuraiPrecisionFeedbackComponent::BeginContact(AActor* Threat,float HoldSeconds,const FHitResult* Hit,bool bTap)
{
    ASamuraiCharacter* Player=Cast<ASamuraiCharacter>(GetOwner());
    if (!Player || !GetWorld() || !Player->IsLocallyControlled()) return;
    ReleaseSlowMotion();
    const FTransform Weapon=Player->WeaponMesh->GetComponentTransform();
    const FVector Base=Weapon.TransformPosition(FVector(0,20,0)), Tip=Weapon.TransformPosition(FVector(0,96,0));
    const FVector Target=Hit ? (Hit->bStartPenetrating ? FVector(Hit->Location) : FVector(Hit->ImpactPoint))
        : (Threat ? Threat->GetActorLocation()+FVector(0,0,30) : (Base+Tip)*.5f);
    ContactPoint=FMath::ClosestPointOnSegment(Target,Base,Tip);
    Player->SamuraiCamera->SetPrecisionContactPoint(ContactPoint);
    Started=GetWorld()->GetRealTimeSeconds(); Hold=FMath::Clamp(HoldSeconds,.06f,.5f);
    OriginalScale=GetWorld()->GetWorldSettings()->TimeDilation; AppliedScale=OriginalScale;
    bSlowMotionActive=true; bTapPresentation=bTap;
    if (bTap)
    {
        ++TapContactCount; ++HitStopCount;
        // Physics, animation and attack movement share this stop. Real-time
        // input and camera continue, so a requested follow-up is never lost.
        AppliedScale=GetWorld()->GetWorldSettings()->SetTimeDilation(OriginalScale*FMath::Clamp(TapTimeScale,.01f,.2f));
    }
    else ++ContactCount;
    if (!Visual && GetNetMode()!=NM_DedicatedServer)
    {
        Visual=NewObject<UProceduralMeshComponent>(Player,TEXT("PrecisionBladeClash"),RF_Transient);
        Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision); Visual->SetGenerateOverlapEvents(false);
        Visual->SetCanEverAffectNavigation(false); Visual->SetCastShadow(false); Visual->SetAbsolute(true,true,true);
        Visual->RegisterComponent();
        Visual->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/SamuraiCombat/Feedback/Materials/M_CounterRibbon.M_CounterRibbon")));
    }
    SetComponentTickEnabled(true);
}
void USamuraiPrecisionFeedbackComponent::ReleaseSlowMotion()
{
    if (bSlowMotionActive && GetWorld())
    {
        AWorldSettings* Settings=GetWorld()->GetWorldSettings();
        // Never overwrite a later owner's time-scale change.
        if (FMath::IsNearlyEqual(Settings->TimeDilation,AppliedScale,.0001f)) Settings->SetTimeDilation(OriginalScale);
        ++RestoreCount;
    }
    bSlowMotionActive=false;
}
void USamuraiPrecisionFeedbackComponent::TickComponent(float DeltaTime,ELevelTick Type,FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime,Type,TickFunction);
    ASamuraiCharacter* Player=Cast<ASamuraiCharacter>(GetOwner());
    const float Age=GetWorld() ? static_cast<float>(GetWorld()->GetRealTimeSeconds()-Started) : 10.f;
    if (!Player || !Player->GetController() || !Player->CombatAttributes || Player->CombatAttributes->GetHealth()<=0.f || Age>.36f)
    {
        ReleaseSlowMotion(); if (Visual) Visual->ClearAllMeshSections(); VisualTriangles=0; SetComponentTickEnabled(false); return;
    }
    if (bSlowMotionActive)
    {
        AWorldSettings* Settings=GetWorld()->GetWorldSettings();
        if (!FMath::IsNearlyEqual(Settings->TimeDilation,AppliedScale,.0001f)) bSlowMotionActive=false;
        else if (Age>=Hold) ReleaseSlowMotion();
        else
        {
            if (bTapPresentation)
            {
                const float Stop=FMath::Min(FMath::Clamp(TapHitStopSeconds,.02f,.12f),Hold-.01f);
                AppliedScale=Settings->SetTimeDilation(OriginalScale*FMath::Lerp(FMath::Clamp(TapTimeScale,.01f,.2f),1.f,FMath::SmoothStep(Stop,Hold,Age)));
            }
            else
            {
                const float Envelope=FMath::SmoothStep(0.f,.035f,Age)*(1.f-FMath::SmoothStep(FMath::Max(.04f,Hold-.07f),Hold,Age));
                AppliedScale=Settings->SetTimeDilation(OriginalScale*FMath::Lerp(1.f,FMath::Clamp(TimeScale,.1f,1.f),Envelope));
            }
        }
    }
    if (!Visual) return;
    const APlayerController* PC=Cast<APlayerController>(Player->GetController());
    const FRotationMatrix View(PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraRotation() : Player->GetActorRotation());
    const FVector Right=View.GetUnitAxis(EAxis::Y), Up=View.GetUnitAxis(EAxis::Z), Normal=-View.GetUnitAxis(EAxis::X);
    const float Fade=FMath::Square(1.f-FMath::Clamp(Age/.36f,0.f,1.f));
    TArray<FVector> V,N; TArray<int32> T; TArray<FVector2D> UV; TArray<FLinearColor> C;
    auto Streak=[&](FVector A,FVector B,float Width,FLinearColor Color)
    {
        const FVector Side=FVector::CrossProduct((B-A).GetSafeNormal(),Normal).GetSafeNormal()*Width;
        const int32 I=V.Num();V.Append({A-Side-ContactPoint,A+Side-ContactPoint,B+Side-ContactPoint,B-Side-ContactPoint});
        N.Append({Normal,Normal,Normal,Normal}); UV.Append({FVector2D(0,0),FVector2D(0,1),FVector2D(1,1),FVector2D(1,0)});
        C.Append({Color,Color,Color,Color});T.Append({I,I+1,I+2,I,I+2,I+3});
    };
    FRandomStream Random(431);
    for (int32 I=0; I<36; ++I)
    {
        const float Angle=Random.FRandRange(0,2*PI); const FVector D=Right*FMath::Cos(Angle)+Up*FMath::Sin(Angle);
        const FVector P=ContactPoint+D*(Age*Random.FRandRange(160,390));
        Streak(P-D*(12.f*Fade),P+D*(18.f*Fade),.8f*Fade,FLinearColor(3.f,1.65f,.35f,Fade));
    }
    const float Core=45.f*Fade;
    Streak(ContactPoint-Right*Core,ContactPoint+Right*Core,2.f*Fade,FLinearColor(4.f,3.2f,1.2f,Fade));
    Streak(ContactPoint-Up*Core*.6f,ContactPoint+Up*Core*.6f,1.6f*Fade,FLinearColor(3.f,2.5f,1.f,Fade));
    Visual->SetWorldLocation(ContactPoint);Visual->CreateMeshSection_LinearColor(0,V,T,N,UV,C,TArray<FProcMeshTangent>(),false);
    VisualTriangles=T.Num()/3;
}
void USamuraiPrecisionFeedbackComponent::EndPlay(const EEndPlayReason::Type Reason)
{ ReleaseSlowMotion(); if (Visual) Visual->DestroyComponent(); Super::EndPlay(Reason); }
