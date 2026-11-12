#include "SamuraiSkillValidationDriver.h"

#include "SamuraiActionPhaseNotify.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiGameplayAbility.h"
#include "SamuraiHitWindowNotifyState.h"
#include "SamuraiTrainingTarget.h"
#include "../SamuraiCharacter.h"
#include "../SamuraiCameraComponent.h"
#include "../SamuraiWeaponTraceComponent.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

namespace SamuraiSkillValidation
{
    enum EStep { Warmup, FreeMotion, Pause, Cancel, WallCollision, SingleWindow, MultipleWindows, Complete };
    static const TCHAR* Names[] = { TEXT("warmup"),TEXT("free_root_motion"),TEXT("pause_root_motion"),TEXT("cancel_root_motion"),TEXT("wall_collision"),TEXT("single_window"),TEXT("multiple_windows"),TEXT("complete") };
    using EAction = ESamuraiActionId;
    using EPhase = ESamuraiActionPhase;
    static bool IsIdle(const ASamuraiCharacter* Pawn) { return Pawn->Combat->GetCurrentAction() == EAction::None; }
    static float MarkerTime(const UAnimMontage* Montage, EPhase Phase)
    {
        if (Montage) for (const FAnimNotifyEvent& Event : Montage->Notifies)
            if (const USamuraiActionPhaseNotify* Marker = Cast<USamuraiActionPhaseNotify>(Event.Notify))
                if (Marker->Phase == Phase) return Event.GetTime();
        return -1.f;
    }
    static bool ExpectsWindow(const USamuraiGameplayAbility* Ability)
    {
        if (!Ability || Ability->GetPhase() != EPhase::Active || !Ability->GetActionMontage()) return false;
        const float Position = Ability->GetMontagePosition();
        for (const FAnimNotifyEvent& Event : Ability->GetActionMontage()->Notifies)
            if (Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass) && Position >= Event.GetTriggerTime() && Position < Event.GetEndTriggerTime()) return true;
        return false;
    }
}

ASamuraiSkillValidationDriver::ASamuraiSkillValidationDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    Floor = CreateDefaultSubobject<UBoxComponent>(TEXT("SkillValidationFloor"));
    SetRootComponent(Floor);
    Floor->InitBoxExtent(FVector(3000.f,3000.f,50.f));
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetGenerateOverlapEvents(false);
    Floor->SetCanEverAffectNavigation(false);
    Wall = CreateDefaultSubobject<UBoxComponent>(TEXT("SkillValidationWall"));
    Wall->SetupAttachment(Floor);
    Wall->InitBoxExtent(FVector(10.f,1000.f,300.f));
    Wall->SetCollisionProfileName(TEXT("BlockAll"));
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Wall->SetGenerateOverlapEvents(false);
    Wall->SetCanEverAffectNavigation(false);
}

bool ASamuraiSkillValidationDriver::Connect()
{
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Pawn = PC ? Cast<ASamuraiCharacter>(PC->GetPawn()) : nullptr;
    if (!Pawn || !Pawn->Combat || !Pawn->Combat->Config || !Pawn->AbilitySystem || !Pawn->WeaponTrace || !Pawn->GetMesh()->GetAnimInstance()) return false;
    USamuraiActionConfig* Skill = Pawn->Combat->GetActionConfig(SamuraiSkillValidation::EAction::Skill);
    if (!Skill || !Skill->Montage.IsValid()) return false;
    Character = Pawn;
    SavedMontage = Skill->Montage.Get();
    ArenaOrigin = GetActorLocation() + FVector(0.f,0.f,50.f);
    Pawn->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    FActorSpawnParameters Parameters;
    Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Target = GetWorld()->SpawnActor<ASamuraiTrainingTarget>(ArenaOrigin+FVector(1500.f,1500.f,0.f),FRotator::ZeroRotator,Parameters);
    if (!Target.IsValid()) { Check(false,TEXT("Skill physics target spawns")); Finish(); return false; }
    Target->StartingHealth = 10000.f;
    Target->ResetTarget();
    HealthHandle = Target->ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute()).AddUObject(this,&ASamuraiSkillValidationDriver::OnTargetHealthChanged);
    HitHandle = Pawn->WeaponTrace->OnWeaponHit.AddUObject(this,&ASamuraiSkillValidationDriver::OnWeaponHit);
    bConnected = true;
    ResetFixture();
    return true;
}

void ASamuraiSkillValidationDriver::ResetFixture()
{
    if (PausedMontage) Character->GetMesh()->GetAnimInstance()->Montage_Resume(PausedMontage);
    PausedMontage = nullptr;
    Character->SetMovementInput(FVector2D::ZeroVector);
    Character->SetSprintHeld(false);
    Character->Combat->CancelCurrentAction();
    Character->AbilitySystem->CancelAllAbilities();
    Character->Combat->GetActionConfig(SamuraiSkillValidation::EAction::Skill)->Montage = SavedMontage.Get();
    Character->StopJumping();
    Character->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));
    Character->SetActorLocationAndRotation(ArenaOrigin+FVector(0.f,0.f,96.f),FRotator::ZeroRotator,false,nullptr,ETeleportType::TeleportPhysics);
    Character->GetCharacterMovement()->StopMovementImmediately();
    Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Character->GetCharacterMovement()->bForceNextFloorCheck = true;
    if (APlayerController* PC = Cast<APlayerController>(Character->GetController())) PC->SetControlRotation(FRotator(-12.f,0.f,0.f));
    Character->SamuraiCamera->SetFocusTarget(nullptr);
    Character->SamuraiCamera->ResetCamera();
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Target->ResetTarget();
    Target->HitCapsule->SetCapsuleSize(32.5f,80.f);
    // Damage fixtures should test blade contacts without introducing a second movement obstacle.
    Target->HitCapsule->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
    Target->SetActorLocation(ArenaOrigin+FVector(1500.f,1500.f,0.f));
    StartLocation = Character->GetActorLocation();
    HealthBefore = Target->GetHealth();
    DamageEvents = Contacts = 0;
    ContactSwings.Reset();
    ContactWindows.Reset();
    bContactSerialsValid = true;
}

bool ASamuraiSkillValidationDriver::CreateMultiWindowMontage()
{
    using namespace SamuraiSkillValidation;
    MultiWindowMontage = DuplicateObject<UAnimMontage>(SavedMontage.Get(),this);
    const float Start = MarkerTime(MultiWindowMontage,EPhase::Active);
    const float End = MarkerTime(MultiWindowMontage,EPhase::Recovery);
    if (!MultiWindowMontage || End-Start < .3f) return false;
    MultiWindowMontage->Notifies.RemoveAll([](const FAnimNotifyEvent& Event) { return Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass) != nullptr; });
    for (int32 Index=0; Index<3; ++Index)
    {
        USamuraiHitWindowNotifyState* Window = NewObject<USamuraiHitWindowNotifyState>(MultiWindowMontage);
        Window->HitGroup = Index<2 ? FName(TEXT("A")) : FName(TEXT("B"));
        Window->DamageMultiplier = Index<2 ? .5f : 1.5f;
        FAnimNotifyEvent Event;
        Event.NotifyStateClass = Window;
        Event.NotifyName = Window->HitGroup;
        Event.MontageTickType = EMontageNotifyTickType::BranchingPoint;
        Event.Link(MultiWindowMontage,Start+(End-Start)*(.08f+.31f*Index));
        Event.EndLink.Link(MultiWindowMontage,Start+(End-Start)*(.29f+.31f*Index));
        Event.SetDuration((End-Start)*.21f);
        MultiWindowMontage->Notifies.Add(Event);
    }
    MultiWindowMontage->RefreshCacheData();
    return true;
}

void ASamuraiSkillValidationDriver::EnterStep(int32 NewStep)
{
    using namespace SamuraiSkillValidation;
    ResetFixture();
    Step = NewStep;
    StepElapsed = 0.f;
    Substep = 0;
    if (Step == Complete) return;
    if (Step == WallCollision)
    {
        WallDistance = ExpectedTravel.Size2D()*.5f;
        Wall->SetWorldLocationAndRotation(StartLocation+TravelDirection*WallDistance+FVector(0.f,0.f,100.f),TravelDirection.Rotation());
        Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Check(Wall->IsPhysicsStateCreated(),TEXT("Root-motion wall fixture has synchronous blocking collision"));
    }
    if (Step == SingleWindow)
    {
        Target->SetActorLocation(ArenaOrigin+TravelDirection*(ExpectedTravel.Size2D()*.58f));
        for (const FAnimNotifyEvent& Event : SavedMontage->Notifies)
            if (const USamuraiHitWindowNotifyState* Window = Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass)) { SingleMultiplier=Window->DamageMultiplier; break; }
    }
    if (Step == MultipleWindows)
    {
        Check(CreateMultiWindowMontage(),TEXT("Transient A/A/B windows are authored independently inside the skill Active phase"));
        Character->Combat->GetActionConfig(EAction::Skill)->Montage=MultiWindowMontage.Get();
        Target->HitCapsule->SetCapsuleSize(80.f,150.f);
        FollowBladeForBudgetFixture();
    }
    Check(Character->Combat->RequestAction(EAction::Skill),FString::Printf(TEXT("%s starts the real skill GAS ability"),Names[Step]));
    UE_LOG(LogTemp,Display,TEXT("Samurai SKILL VALIDATE stage: %s"),Names[Step]);
}

void ASamuraiSkillValidationDriver::FollowBladeForBudgetFixture()
{
    // This moving contact fixture deliberately follows the real blade, so the test
    // isolates per-group damage accounting while still using actual physics sweeps.
    const FVector BladeCenter=Character->WeaponMesh->GetComponentTransform().TransformPosition(FVector(0.f,50.f,0.f));
    Target->SetActorLocation(BladeCenter-FVector(0.f,0.f,80.f));
}

void ASamuraiSkillValidationDriver::Observe()
{
    using namespace SamuraiSkillValidation;
    ++Samples;
    const USamuraiGameplayAbility* Ability=Character->Combat->GetActiveAbility();
    if (Character->Combat->GetCurrentAction()==EAction::Skill)
    {
        bNoSyntheticRootMotion &= !Character->GetCharacterMovement()->CurrentRootMotion.HasActiveRootMotionSources() && Character->MoveInput.IsNearlyZero();
        const bool bExpected=ExpectsWindow(Ability);
        bWindowGatesValid &= Ability && Ability->IsDamageWindowOpen()==bExpected && Character->Combat->IsWeaponScanning()==bExpected;
        if (Step==MultipleWindows && Ability && Ability->GetPhase()==EPhase::Active && !bExpected) ++ActiveGapSamples;
    }
    else bWindowGatesValid &= !Character->Combat->IsWeaponScanning();
    if (Step==WallCollision) MaximumWallAlong=FMath::Max(MaximumWallAlong,static_cast<float>(FVector::DotProduct(Character->GetActorLocation()-StartLocation,TravelDirection)));
}

void ASamuraiSkillValidationDriver::AdvanceScenario()
{
    using namespace SamuraiSkillValidation;
    USamuraiCombatComponent* Combat=Character->Combat;
    USamuraiGameplayAbility* Ability=Combat->GetActiveAbility();
    UAnimInstance* Anim=Character->GetMesh()->GetAnimInstance();
    const EPhase Phase=Combat->GetCurrentPhase();
    switch (Step)
    {
    case Warmup:
        if (StepElapsed>.8f)
        {
            const USamuraiActionConfig* Skill=Combat->GetActionConfig(EAction::Skill);
            Check(Floor->IsPhysicsStateCreated() && Character->GetCharacterMovement()->IsMovingOnGround(),TEXT("Isolated skill fixture supports the capsule before playback"));
            Check(Skill->bRequireAnimationRootMotion && Skill->bUseMontageHitWindows && SavedMontage->HasRootMotion() && Anim->RootMotionMode==ERootMotionMode::RootMotionFromMontagesOnly,TEXT("Skill requires actual animation root motion and independent montage hit windows"));
            const float End=MarkerTime(SavedMontage,EPhase::None);
            const FTransform LocalRoot=SavedMontage->ExtractRootMotionFromTrackRange(0.f,End,FAnimExtractContext(0.,true));
            ExpectedTravel=Character->GetMesh()->ConvertLocalRootMotionToWorld(LocalRoot).GetTranslation();
            ExpectedTravel.Z=0.f;
            TravelDirection=ExpectedTravel.GetSafeNormal2D();
            Check(End>0.f && ExpectedTravel.Size2D()>100.f,TEXT("Authored skill root extraction contains measurable capsule travel before its End marker"));
            EnterStep(FreeMotion);
        }
        break;
    case FreeMotion:
        if (IsIdle(Character.Get()) && StepElapsed>.2f)
        {
            FreeTravel=Character->GetActorLocation()-StartLocation;
            const float Error=FVector::Dist2D(FreeTravel,ExpectedTravel);
            Check(FreeTravel.Size2D()>100.f && Error<=FMath::Max(15.f,static_cast<float>(ExpectedTravel.Size2D())*.07f),TEXT("With no movement input, real capsule travel follows extracted animation root displacement within seven percent or 15cm"));
            Check(bNoSyntheticRootMotion,TEXT("Skill movement occurs without player input or synthetic root-motion source tasks"));
            EnterStep(Pause);
        }
        break;
    case Pause:
        if (Substep==0 && Ability && Phase==EPhase::Active && Ability->GetPhaseProgress()>=.62f)
        {
            PausedMontage=Ability->GetActionMontage();
            PausedPosition=Ability->GetMontagePosition();
            CheckpointLocation=Character->GetActorLocation();
            SubstepTime=StepElapsed;
            Anim->Montage_Pause(PausedMontage);
            Substep=1;
        }
        else if (Substep==1)
        {
            MaximumPauseDrift=FMath::Max(MaximumPauseDrift,static_cast<float>(FVector::Dist2D(CheckpointLocation,Character->GetActorLocation())));
            bPauseStable &= Ability && FMath::IsNearlyEqual(Ability->GetMontagePosition(),PausedPosition,.001f);
            if (StepElapsed-SubstepTime>.5f)
            {
                Check(bPauseStable && MaximumPauseDrift<1.f,TEXT("Pausing the montage freezes its source time and actual capsule root motion within one centimeter"));
                Anim->Montage_Resume(PausedMontage);
                PausedMontage=nullptr;
                Substep=2;
            }
        }
        else if (Substep==2 && IsIdle(Character.Get()))
        {
            Check(FVector::Dist2D(Character->GetActorLocation()-StartLocation,FreeTravel)<15.f,TEXT("Resuming a paused root-motion skill finishes at the uninterrupted endpoint"));
            EnterStep(Cancel);
        }
        break;
    case Cancel:
        if (Substep==0 && Ability && Phase==EPhase::Active && Ability->GetPhaseProgress()>=.62f && Combat->IsWeaponScanning())
        {
            USamuraiGameplayAbility* Outgoing=Ability;
            Check(Combat->RequestAction(EAction::Block) && !Outgoing->IsActive() && !Combat->IsWeaponScanning(),TEXT("Block interrupts a moving skill and immediately closes the authored damage window"));
            SubstepTime=StepElapsed;
            Substep=1;
        }
        else if (Substep==1 && StepElapsed-SubstepTime>.2f)
        {
            CheckpointLocation=Character->GetActorLocation();
            SubstepTime=StepElapsed;
            Substep=2;
        }
        else if (Substep==2)
        {
            MaximumCancelDrift=FMath::Max(MaximumCancelDrift,static_cast<float>(FVector::Dist2D(CheckpointLocation,Character->GetActorLocation())));
            bCancelledClean &= Combat->GetCurrentAction()==EAction::Block && !Combat->IsWeaponScanning();
            if (StepElapsed-SubstepTime>.4f)
            {
                Check(bCancelledClean && MaximumCancelDrift<1.f,TEXT("After the configured interruption blend, old skill root motion and hit windows stay stopped"));
                Combat->ReleaseAction(EAction::Block);
                Substep=3;
            }
        }
        else if (Substep==3 && IsIdle(Character.Get())) EnterStep(WallCollision);
        break;
    case WallCollision:
        if (IsIdle(Character.Get()) && StepElapsed>.2f)
        {
            const float Limit=WallDistance-Wall->GetScaledBoxExtent().X-Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
            Check(MaximumWallAlong>Limit-25.f && MaximumWallAlong<=Limit+3.f,TEXT("CharacterMovement applies animation root motion up to the blocking wall without capsule penetration"));
            Check(FVector::DotProduct(FreeTravel,TravelDirection)>WallDistance+50.f && !Combat->IsWeaponScanning(),TEXT("Wall blocks a path that the same free skill crosses, and the blocked ability still cleans up"));
            EnterStep(SingleWindow);
        }
        break;
    case SingleWindow:
        if (IsIdle(Character.Get()) && StepElapsed>.2f)
        {
            SingleContacts=Contacts;
            SingleDamage=HealthBefore-Target->GetHealth();
            Check(Contacts==1 && ContactSwings.Num()==1 && ContactWindows.Num()==1 && bContactSerialsValid,TEXT("Real moving skill blade sweeps contact a stationary target once in its authored window"));
            Check(DamageEvents==1 && FMath::IsNearlyEqual(SingleDamage,Combat->GetActionConfig(EAction::Skill)->Damage*SingleMultiplier,.1f),TEXT("Single-window skill applies one real GAS damage effect with the authored multiplier"));
            EnterStep(MultipleWindows);
        }
        break;
    case MultipleWindows:
        FollowBladeForBudgetFixture();
        if (IsIdle(Character.Get()) && StepElapsed>.2f)
        {
            MultiContacts=Contacts;
            MultiDamage=HealthBefore-Target->GetHealth();
            Check(Contacts==3 && ContactWindows.Num()==3 && ContactSwings.Num()==1 && bContactSerialsValid,TEXT("Three separated authored windows each perform a fresh real physics scan against the same target"));
            Check(DamageEvents==2 && FMath::IsNearlyEqual(MultiDamage,Combat->GetActionConfig(EAction::Skill)->Damage*2.f,.1f),TEXT("A/A/B windows share damage once for group A and apply group B separately: 0.5 + 1.5 times base damage"));
            Check(ActiveGapSamples>=2,TEXT("Active contains sampled gaps with damage scanning closed between authored windows"));
            EnterStep(Complete);
        }
        break;
    case Complete: Finish(); break;
    default: break;
    }
}

void ASamuraiSkillValidationDriver::OnTargetHealthChanged(const FOnAttributeChangeData& Change)
{
    if (Change.NewValue<Change.OldValue-.001f)
    {
        ++DamageEvents;
        DamageSamples.Add(FString::Printf(TEXT("{\"step\":\"%s\",\"time\":%.5f,\"damage\":%.4f}"),SamuraiSkillValidation::Names[Step],StepElapsed,Change.OldValue-Change.NewValue));
    }
}

void ASamuraiSkillValidationDriver::OnWeaponHit(const FHitResult& Hit,int32 SwingId)
{
    if (Hit.GetActor()==Target.Get())
    {
        ++Contacts;
        ContactSwings.Add(SwingId);
        // SwingId identifies the action activation; all windows in that action share it.
        // Identify the actual window independently from its authored montage interval.
        const USamuraiCombatComponent* Combat=Character->Combat;
        const USamuraiGameplayAbility* Ability=Combat->GetActiveAbility();
        bContactSerialsValid &= SwingId==Combat->ActionSerial && Ability && Ability->IsDamageWindowOpen();
        if (Ability && Ability->GetActionMontage())
        {
            const UAnimMontage* Montage=Ability->GetActionMontage();
            const float Position=Ability->GetMontagePosition();
            for (int32 Index=0; Index<Montage->Notifies.Num(); ++Index)
            {
                const FAnimNotifyEvent& Event=Montage->Notifies[Index];
                if (Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass) && Position>=Event.GetTriggerTime() && Position<Event.GetEndTriggerTime())
                    ContactWindows.Add(Index);
            }
        }
    }
}

void ASamuraiSkillValidationDriver::Check(bool bPass,const FString& Message)
{
    if (!bPass) ++Failures;
    const FString Escaped=Message.Replace(TEXT("\\"),TEXT("\\\\")).Replace(TEXT("\""),TEXT("\\\""));
    Checks.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"),bPass?TEXT("true"):TEXT("false"),*Escaped));
    UE_LOG(LogTemp,Display,TEXT("Samurai SKILL VALIDATE %s: %s"),bPass?TEXT("PASS"):TEXT("FAIL"),*Message);
}

void ASamuraiSkillValidationDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bFinished) return;
    TotalElapsed+=DeltaSeconds;
    if (!bConnected && !Connect())
    {
        if (!bFinished && TotalElapsed>10.f) { Check(false,TEXT("Skill validation initialization completed before timeout")); Finish(); }
        return;
    }
    if (!Character.IsValid() || !Target.IsValid()) { Check(false,TEXT("Skill fixture actors remain valid")); Finish(); return; }
    StepElapsed+=DeltaSeconds;
    Observe();
    AdvanceScenario();
    if (!bFinished && StepElapsed>10.f) { Check(false,FString::Printf(TEXT("Skill scenario %s completes within ten seconds"),SamuraiSkillValidation::Names[Step])); Finish(); }
}

void ASamuraiSkillValidationDriver::Finish()
{
    if (bFinished) return;
    bFinished=true;
    Check(bWindowGatesValid,TEXT("GAS damage state and real blade scanning exactly match asset notify-state intervals within Active"));
    if (Character.IsValid() && Target.IsValid()) ResetFixture();
    int32 FPS=60;
    FParse::Value(FCommandLine::Get(),TEXT("Samurai3CTestFPS="),FPS);
    const FString Directory=FPaths::ProjectSavedDir()/TEXT("CodexCombat");
    IFileManager::Get().MakeDirectory(*Directory,true);
    const FString Json=FString::Printf(TEXT("{\"configured_fps\":%d,\"seconds\":%.5f,\"samples\":%d,\"failures\":%d,\"extracted_root_distance_cm\":%.4f,\"actual_root_distance_cm\":%.4f,\"root_endpoint_error_cm\":%.4f,\"pause_drift_cm\":%.4f,\"cancel_drift_cm\":%.4f,\"wall_max_along_cm\":%.4f,\"single_contacts\":%d,\"single_damage\":%.4f,\"multi_contacts\":%d,\"multi_damage\":%.4f,\"active_gap_samples\":%d,\"checks\":[%s],\"damage_events\":[%s]}"),FPS,TotalElapsed,Samples,Failures,ExpectedTravel.Size2D(),FreeTravel.Size2D(),FVector::Dist2D(ExpectedTravel,FreeTravel),MaximumPauseDrift,MaximumCancelDrift,MaximumWallAlong,SingleContacts,SingleDamage,MultiContacts,MultiDamage,ActiveGapSamples,*FString::Join(Checks,TEXT(",")),*FString::Join(DamageSamples,TEXT(",")));
    const bool bSaved=FFileHelper::SaveStringToFile(Json,*(Directory/FString::Printf(TEXT("skill-validation-%d.json"),FPS)));
    UE_LOG(LogTemp,Display,TEXT("Samurai SKILL VALIDATE COMPLETE: %d checks, %d failures, saved=%d"),Checks.Num(),Failures,bSaved);
    FPlatformMisc::RequestExitWithStatus(false,Failures==0 && bSaved?0:1);
}

void ASamuraiSkillValidationDriver::EndPlay(const EEndPlayReason::Type Reason)
{
    if (Character.IsValid())
    {
        Character->WeaponTrace->OnWeaponHit.Remove(HitHandle);
        if (PausedMontage) Character->GetMesh()->GetAnimInstance()->Montage_Resume(PausedMontage);
        if (USamuraiActionConfig* Skill=Character->Combat->GetActionConfig(SamuraiSkillValidation::EAction::Skill)) Skill->Montage=SavedMontage.Get();
    }
    if (Target.IsValid())
    {
        Target->ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute()).Remove(HealthHandle);
        Target->Destroy();
    }
    Super::EndPlay(Reason);
}
