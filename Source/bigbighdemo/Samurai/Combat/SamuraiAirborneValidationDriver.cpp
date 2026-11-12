#include "SamuraiAirborneValidationDriver.h"

#include "SamuraiAirborneReactionComponent.h"
#include "SamuraiTrainingTarget.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatTags.h"
#include "SamuraiDamageEffect.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformMisc.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/ConstructorHelpers.h"

namespace SamuraiAirborneValidation
{
    enum EStep { Warmup, LaunchSlam, Cancel, Death, ResetCase, CeilingCase, WallCase, CharacterCase, Edge, Complete };
}

ASamuraiAirborneValidationDriver::ASamuraiAirborneValidationDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    auto MakeBox = [&](const TCHAR* Name, const FVector& Location, const FVector& Scale)
    {
        UStaticMeshComponent* Box = CreateDefaultSubobject<UStaticMeshComponent>(Name);
        Box->SetupAttachment(GetRootComponent());
        Box->SetStaticMesh(Cube.Object);
        Box->SetRelativeLocation(Location);
        Box->SetRelativeScale3D(Scale);
        Box->SetCollisionProfileName(TEXT("BlockAll"));
        Box->SetCollisionObjectType(ECC_WorldStatic);
        return Box;
    };
    Floor = MakeBox(TEXT("Floor"), FVector(0,0,-25), FVector(40,40,.5));
    Ceiling = MakeBox(TEXT("Ceiling"), FVector(0,0,250), FVector(4,4,.3f));
    Wall = MakeBox(TEXT("Wall"), FVector(110,0,250), FVector(.3f,4,5));
    Ceiling->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void ASamuraiAirborneValidationDriver::BeginPlay()
{
    Super::BeginPlay();
    SetActorLocation(FVector(0,-65000,0));
    Origin = GetActorLocation();
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Target = GetWorld()->SpawnActor<ASamuraiTrainingTarget>(Origin+FVector(0,0,2),FRotator::ZeroRotator,Params);
    ForeignSource = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(),Origin+FVector(-1000,0,100),FRotator::ZeroRotator,Params);
}

void ASamuraiAirborneValidationDriver::Check(bool bPassed, const FString& Description)
{
    if (!bPassed) ++Failures;
    Checks.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"),bPassed?TEXT("true"):TEXT("false"),*Description.Replace(TEXT("\""),TEXT("\\\""))));
    UE_LOG(LogTemp,Display,TEXT("Samurai AIRBORNE VALIDATE %s: %s"),bPassed?TEXT("PASS"):TEXT("FAIL"),*Description);
}

void ASamuraiAirborneValidationDriver::ResetTarget()
{
    if (!Target.IsValid()) return;
    Target->ResetTarget();
    Target->SetActorLocation(Origin+FVector(0,0,2),false,nullptr,ETeleportType::TeleportPhysics);
    MaximumTop = 0.f;
    MaximumX = 0.f;
}

void ASamuraiAirborneValidationDriver::RecordCharacterSample(const TCHAR* Label)
{
    if (!CharacterTarget.IsValid() || !CharacterReaction.IsValid()) return;
    const UCharacterMovementComponent* Movement=CharacterTarget->GetCharacterMovement();
    const FVector Position=CharacterTarget->GetActorLocation()-Origin;
    const FString Sample=FString::Printf(TEXT("{\"stage\":\"%s\",\"position\":[%.4f,%.4f,%.4f],\"mode\":%d,\"reaction_state\":%d,\"saved_mode\":%d,\"velocity_z\":%.4f,\"walkable_floor\":%s}"),
        Label,Position.X,Position.Y,Position.Z,static_cast<int32>(Movement->MovementMode.GetValue()),
        static_cast<int32>(CharacterReaction->State),static_cast<int32>(CharacterReaction->GetSavedCharacterMovementMode()),
        Movement->Velocity.Z,Movement->CurrentFloor.IsWalkableFloor()?TEXT("true"):TEXT("false"));
    CharacterSamples.Add(Sample);
    UE_LOG(LogTemp,Display,TEXT("Samurai AIRBORNE CHARACTER %s"),*Sample);
}

void ASamuraiAirborneValidationDriver::Enter(int32 NewStep)
{
    using namespace SamuraiAirborneValidation;
    StepIndex=NewStep;
    StepElapsed=0.f;
    Substep=0;
    ++Serial;
    if (NewStep==Complete) { Finish(); return; }
    if (NewStep!=Warmup && NewStep!=CharacterCase) ResetTarget();
    if (!Target.IsValid()) { Check(false,TEXT("Physical training target exists")); Finish(); return; }
    USamuraiAirborneReactionComponent* Reaction=Target->AirborneReaction;
    if (NewStep==LaunchSlam)
    {
        Check(Reaction->LaunchFromCounter(Source.Get(),Serial,300,.36f,.3f,0),TEXT("Fresh source and serial launch the real capsule"));
        Check(!Reaction->LaunchFromCounter(Source.Get(),Serial,300,.36f,.3f,0)
            && !Reaction->SlamFromCounter(ForeignSource.Get(),Serial,.16f)
            && !Reaction->CancelCounterReaction(Source.Get(),Serial-1),TEXT("Duplicate launch, foreign slam and stale cancel cannot steal the active reaction"));
    }
    else if (NewStep==Cancel || NewStep==Death || NewStep==ResetCase)
        Reaction->LaunchFromCounter(Source.Get(),Serial,300,.36f,.3f,0);
    else if (NewStep==CeilingCase)
    {
        this->Ceiling->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Reaction->LaunchFromCounter(Source.Get(),Serial,300,.36f,.04f,0);
    }
    else if (NewStep==WallCase)
    {
        this->Ceiling->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        this->Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Reaction->LaunchFromCounter(Source.Get(),Serial,300,.36f,.04f,125);
    }
    else if (NewStep==CharacterCase)
    {
        this->Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        const FTransform SpawnTransform(FRotator::ZeroRotator,Origin+FVector(0,400,100));
        CharacterTarget=GetWorld()->SpawnActorDeferred<ACharacter>(ACharacter::StaticClass(),SpawnTransform,
            nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if (!CharacterTarget.IsValid()) { Check(false,TEXT("Character reaction fixture spawns")); Finish(); return; }
        // ACharacter::PostInitializeComponents only initializes the default
        // movement mode for an unpossessed pawn when this flag is already set.
        // Setting it after a completed SpawnActor left the old fixture in None,
        // which the reaction correctly restored instead of the asserted Walking.
        CharacterTarget->GetCharacterMovement()->bRunPhysicsWithNoController=true;
        CharacterTarget->FinishSpawning(SpawnTransform);
        USamuraiAirborneReactionComponent* NewReaction=NewObject<USamuraiAirborneReactionComponent>(CharacterTarget.Get(),TEXT("AirborneReaction"));
        CharacterTarget->AddInstanceComponent(NewReaction);
        NewReaction->RegisterComponent();
        CharacterReaction=NewReaction;
        RecordCharacterSample(TEXT("spawned"));
    }
    else if (NewStep==Edge)
    {
        Target->SetActorLocation(Origin+FVector(2100,0,2),false,nullptr,ETeleportType::TeleportPhysics);
        Reaction->LaunchFromCounter(Source.Get(),Serial,100,.2f,0,0);
    }
}

void ASamuraiAirborneValidationDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bFinished) return;
    using namespace SamuraiAirborneValidation;
    ++Samples;
    StepElapsed+=DeltaSeconds;
    TotalElapsed+=DeltaSeconds;
    if (!Source.IsValid())
    {
        if (APlayerController* PC=GetWorld()->GetFirstPlayerController()) Source=PC->GetPawn();
    }
    if (TotalElapsed>30.f || StepElapsed>6.f)
    {
        Check(false,FString::Printf(TEXT("Physical reaction scenario %d completes within timeout"),StepIndex));
        Finish(); return;
    }
    if (!Source.IsValid() || !Target.IsValid()) return;
    USamuraiAirborneReactionComponent* Reaction=Target->AirborneReaction;
    MaximumTop=FMath::Max(MaximumTop,static_cast<float>(Target->HitCapsule->GetComponentLocation().Z+Target->HitCapsule->GetScaledCapsuleHalfHeight()-Origin.Z));
    MaximumX=FMath::Max(MaximumX,static_cast<float>(Target->GetActorLocation().X-Origin.X));
    if (StepIndex==Warmup && StepElapsed>.4f)
    {
        Check(Floor->IsPhysicsStateCreated() && Reaction && !Reaction->IsAirborne(),TEXT("Synchronous floor and initially idle capsule reaction are ready"));
        Enter(LaunchSlam);
    }
    else if (StepIndex==LaunchSlam)
    {
        if (Substep==0 && Reaction->State==ESamuraiAirborneReactionState::Holding)
        {
            const float Offset=Target->HitCapsule->GetComponentLocation().Z-Target->GetActorLocation().Z;
            Check(Reaction->PeakHeight>295.f && Reaction->PeakHeight<305.f && FMath::Abs(Offset-80.f)<.1f,
                TEXT("Actor and real hit capsule rise together by the configured 300cm"));
            Check(Reaction->SlamFromCounter(Source.Get(),Serial,.16f) && !Reaction->SlamFromCounter(Source.Get(),Serial,.16f),
                TEXT("Owned slam starts once and rejects duplicate slam"));
            Substep=1;
        }
        if (Substep==1 && !Reaction->IsAirborne())
        {
            Check(FMath::Abs(Target->GetActorLocation().Z-Origin.Z)<=3.f && Reaction->LaunchCount==1 && Reaction->SlamCount==1 && Reaction->LandingCount==1,
                TEXT("Slam returns the capsule to legal ground and clears the reaction"));
            Check(!Reaction->LaunchFromCounter(Source.Get(),Serial,300,.36f,.04f,0),TEXT("A completed counter serial cannot be replayed after landing"));
            Enter(Cancel);
        }
    }
    else if (StepIndex==Cancel)
    {
        if (Substep==0 && StepElapsed>.12f)
        {
            Check(Target->GetActorLocation().Z>Origin.Z+20.f && Reaction->CancelCounterReaction(Source.Get(),Serial)
                && Reaction->ActiveCounterSerial==INDEX_NONE,TEXT("Midair cancellation clears the source lease without teleporting to ground"));
            Substep=1;
        }
        if (Substep==1 && !Reaction->IsAirborne())
        {
            Check(FMath::Abs(Target->GetActorLocation().Z-Origin.Z)<=3.f,TEXT("Cancelled training target falls naturally to the floor"));
            Enter(Death);
        }
    }
    else if (StepIndex==Death)
    {
        if (Substep==0 && Reaction->State==ESamuraiAirborneReactionState::Holding)
        {
            UAbilitySystemComponent* SourceASC=UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Source.Get());
            if (!SourceASC) { Check(false,TEXT("Damage source ASC exists")); Finish(); return; }
            FGameplayEffectSpecHandle Spec=SourceASC->MakeOutgoingSpec(USamuraiDamageEffect::StaticClass(),1.f,SourceASC->MakeEffectContext());
            Spec.Data->SetSetByCallerMagnitude(SamuraiTags::DamageAmount,-10000.f);
            SourceASC->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(),Target->ASC);
            Check(Target->bIsDead && Reaction->State==ESamuraiAirborneReactionState::Falling && Reaction->ActiveCounterSerial==INDEX_NONE,
                TEXT("Real lethal GameplayEffect cancels aerial control and starts corpse descent"));
            Substep=1;
        }
        if (Substep==1 && !Reaction->IsAirborne())
        {
            Check(Target->bIsDead && Target->GetHealth()==0.f && FMath::Abs(Target->GetActorLocation().Z-Origin.Z)<=3.f,
                TEXT("Dead target lands even after damage collision is disabled, without regenerating health"));
            Enter(ResetCase);
        }
    }
    else if (StepIndex==ResetCase && StepElapsed>.12f)
    {
        Target->ResetTarget();
        Check(!Reaction->IsAirborne() && !Target->bIsDead && FMath::Abs(Target->GetActorLocation().Z-Origin.Z)<=3.f
            && Target->HitCapsule->GetCollisionEnabled()==ECollisionEnabled::QueryOnly,
            TEXT("Explicit reset sweeps an airborne target to legal ground and restores its damage capsule"));
        Enter(CeilingCase);
    }
    else if (StepIndex==CeilingCase && !Reaction->IsAirborne() && StepElapsed>.1f)
    {
        Check(MaximumTop<=235.5f && Reaction->PeakHeight>10.f && Reaction->PeakHeight<80.f,
            TEXT("Low ceiling blocks upward capsule travel without penetration"));
        Check(FMath::Abs(Target->GetActorLocation().Z-Origin.Z)<=3.f,TEXT("Ceiling-clipped launch still falls and lands"));
        Enter(WallCase);
    }
    else if (StepIndex==WallCase && !Reaction->IsAirborne() && StepElapsed>.1f)
    {
        Check(MaximumX<=63.5f && Reaction->PeakHeight>290.f,TEXT("Wall blocks the 125cm knockback while swept sliding preserves upward motion"));
        Check(FMath::Abs(Target->GetActorLocation().Z-Origin.Z)<=3.f,TEXT("Wall-constrained target returns to legal ground"));
        Enter(CharacterCase);
    }
    else if (StepIndex==CharacterCase)
    {
        UCharacterMovementComponent* Movement=CharacterTarget->GetCharacterMovement();
        if (Substep==0 && StepElapsed>.3f)
        {
            RecordCharacterSample(TEXT("before_launch"));
            const bool bInitiallyGrounded=Movement->IsMovingOnGround() && Movement->CurrentFloor.IsWalkableFloor();
            Check(bInitiallyGrounded && CharacterReaction->LaunchFromCounter(Source.Get(),Serial,180,.25f,.2f,20) && Movement->MovementMode==MOVE_None,
                TEXT("Grounded Character branch takes explicit capsule movement ownership during launch"));
            RecordCharacterSample(TEXT("controlled_launch"));
            Substep=1;
            StepElapsed=0.f;
        }
        if (Substep==1 && StepElapsed>.12f)
        {
            Check(CharacterReaction->CancelCounterReaction(Source.Get(),Serial) && Movement->MovementMode==MOVE_Falling,
                TEXT("Character cancellation hands descent back to native CMC falling"));
            RecordCharacterSample(TEXT("cancelled"));
            Substep=2;
        }
        if (Substep==2 && !CharacterReaction->IsAirborne())
        {
            RecordCharacterSample(TEXT("landed"));
            Check(Movement->IsMovingOnGround() && CharacterTarget->GetActorLocation().Z-Origin.Z<110.f,
                TEXT("Character lands through native CMC and restores its original walking mode"));
            Enter(Edge);
        }
    }
    else if (StepIndex==Edge && Target->GetActorLocation().Z<Origin.Z-350.f)
    {
        Check(Reaction->IsAirborne() && Reaction->State==ESamuraiAirborneReactionState::Falling,
            TEXT("A launch beyond the platform edge keeps falling instead of hovering at its spawn height"));
        Enter(Complete);
    }
}

void ASamuraiAirborneValidationDriver::Finish()
{
    if (bFinished) return;
    bFinished=true;
    int32 FPS=60;
    FParse::Value(FCommandLine::Get(),TEXT("Samurai3CTestFPS="),FPS);
    const FString Directory=FPaths::ProjectSavedDir()/TEXT("CodexCombat");
    IFileManager::Get().MakeDirectory(*Directory,true);
    const FString Report=FString::Printf(TEXT("{\"suite\":\"airborne_physics\",\"fps\":%d,\"failures\":%d,\"samples\":%d,\"seconds\":%.5f,\"checks\":[%s],\"character_samples\":[%s]}"),
        FPS,Failures,Samples,TotalElapsed,*FString::Join(Checks,TEXT(",")),*FString::Join(CharacterSamples,TEXT(",")));
    FFileHelper::SaveStringToFile(Report,*(Directory/FString::Printf(TEXT("airborne-validation-%d.json"),FPS)),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    if (Target.IsValid()) Target->Destroy();
    if (CharacterTarget.IsValid()) CharacterTarget->Destroy();
    if (ForeignSource.IsValid()) ForeignSource->Destroy();
    FPlatformMisc::RequestExit(false);
}
