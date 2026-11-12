#include "SamuraiGuardValidationDriver.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiCombatTags.h"
#include "SamuraiDamageEffect.h"
#include "SamuraiGameplayAbility.h"
#include "SamuraiTrainingTarget.h"
#include "SamuraiAirborneReactionComponent.h"
#include "SamuraiHitWindowNotifyState.h"
#include "../SamuraiCharacter.h"
#include "../SamuraiAnimInstance.h"
#include "../SamuraiCameraComponent.h"
#include "../SamuraiMovementComponent.h"
#include "../SamuraiWeaponTraceComponent.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace SamuraiGuardValidation
{
    enum EStep { Warmup, FourDirections, Reaction, MissedWindow, Precision, CounterCameraYield, CounterCameraObstruction, SlamWhiff, SlamEdges, SlamCancel, SlamDeath, CounterMoveCancel, CounterAirCancel, BlockMoveCancel, OrdinarySkill, CancelHold, CameraWall, DeathHold, Complete };
    using EAction = ESamuraiActionId;
    using EPhase = ESamuraiActionPhase;
    static const TCHAR* Names[] = {TEXT("warmup"),TEXT("four_directions"),TEXT("reaction"),TEXT("missed_window"),TEXT("precision_counter"),TEXT("counter_camera_yield"),TEXT("counter_camera_obstruction"),TEXT("slam_whiff"),TEXT("synthetic_slam_edges"),TEXT("synthetic_slam_cancel"),TEXT("synthetic_slam_death"),TEXT("counter_move_cancel"),TEXT("counter_air_cancel"),TEXT("block_move_cancel"),TEXT("ordinary_f_skill"),TEXT("cancel_hold"),TEXT("camera_wall"),TEXT("death_hold"),TEXT("complete")};
    static FVector2D Input(int32 I) { const FVector2D Values[]={{0.f,1.f},{1.f,0.f},{0.f,-1.f},{-1.f,0.f}}; return Values[I]; }
    static FVector Direction(int32 I) { const FVector Values[]={FVector::ForwardVector,FVector::RightVector,-FVector::ForwardVector,-FVector::RightVector}; return Values[I]; }
}

ASamuraiGuardValidationDriver::ASamuraiGuardValidationDriver()
{
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickGroup=TG_PostUpdateWork;
    Floor=CreateDefaultSubobject<UBoxComponent>(TEXT("GuardValidationFloor"));
    SetRootComponent(Floor);
    Floor->InitBoxExtent(FVector(3000.f,3000.f,50.f));
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetGenerateOverlapEvents(false);
    Wall=CreateDefaultSubobject<UBoxComponent>(TEXT("GuardCameraWall"));
    Wall->SetupAttachment(Floor);
    Wall->InitBoxExtent(FVector(10.f,1000.f,400.f));
    Wall->SetCollisionProfileName(TEXT("BlockAll"));
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Wall->SetGenerateOverlapEvents(false);
    CounterCameraWall=CreateDefaultSubobject<UBoxComponent>(TEXT("CounterCameraObstruction"));
    CounterCameraWall->SetupAttachment(Floor);
    CounterCameraWall->InitBoxExtent(FVector(10.f,180.f,350.f));
    // Camera-only geometry cannot alter the genuine uppercut, target reaction,
    // weapon traces or the player's authored root-motion path in this scenario.
    CounterCameraWall->SetCollisionResponseToAllChannels(ECR_Ignore);
    CounterCameraWall->SetCollisionResponseToChannel(ECC_Camera,ECR_Block);
    CounterCameraWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CounterCameraWall->SetGenerateOverlapEvents(false);
}

bool ASamuraiGuardValidationDriver::Connect()
{
    APlayerController* PC=GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Pawn=PC?Cast<ASamuraiCharacter>(PC->GetPawn()):nullptr;
    if (!Pawn || !Pawn->Combat || !Pawn->Combat->Config || !Pawn->AbilitySystem || !Pawn->GetMesh()->GetAnimInstance()) return false;
    Character=Pawn;
    ArenaOrigin=GetActorLocation()+FVector(0.f,0.f,50.f);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Target=GetWorld()->SpawnActor<ASamuraiTrainingTarget>(ArenaOrigin+FVector(240.f,0.f,0.f),FRotator::ZeroRotator,Params);
    if (!Target.IsValid()) return false;
    Target->StartingHealth=10000.f;
    Target->ResetTarget();
    Target->HitCapsule->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
    bCapture=FParse::Param(FCommandLine::Get(),TEXT("SamuraiGuardCapture"));
    CaptureDirectory=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("CodexCombat/GuardCaptures"));
    if (bCapture)
    {
        IFileManager::Get().MakeDirectory(*CaptureDirectory,true);
        ScreenshotHandle=FScreenshotRequest::OnScreenshotRequestProcessed().AddUObject(this,&ASamuraiGuardValidationDriver::OnScreenshotProcessed);
    }
    bConnected=true;
    ResetFixture();
    StepRealStart=GetWorld()->GetRealTimeSeconds();
    return true;
}

void ASamuraiGuardValidationDriver::ResetFixture()
{
    using namespace SamuraiGuardValidation;
    Character->SetMovementInput(FVector2D::ZeroVector);
    Character->ConsumeMovementInputVector();
    Character->SetSprintHeld(false);
    Character->Combat->ReleaseAction(EAction::Block);
    Character->Combat->CancelCurrentAction();
    Character->AbilitySystem->CancelAllAbilities();
    for(const auto& Victim : SyntheticTargets) if(Victim.IsValid()) Victim->Destroy();
    SyntheticTargets.Reset();
    Character->CustomTimeDilation=1.f;
    Target->CustomTimeDilation=1.f;
    Character->AbilitySystem->SetLooseGameplayTagCount(SamuraiTags::Dead,0);
    Character->AbilitySystem->SetLooseGameplayTagCount(SamuraiTags::Invulnerable,0);
    Character->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetHealthAttribute(),100.f);
    Character->GetMesh()->GetAnimInstance()->Montage_StopGroupByName(0.f,TEXT("GuardReactionGroup"));
    Character->StopJumping();
    Character->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));
    Character->SetActorLocationAndRotation(ArenaOrigin+FVector(0.f,0.f,96.f),FRotator::ZeroRotator,false,nullptr,ETeleportType::TeleportPhysics);
    Character->GetCharacterMovement()->StopMovementImmediately();
    Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Character->GetCharacterMovement()->bForceNextFloorCheck=true;
    if (APlayerController* PC=Cast<APlayerController>(Character->GetController())) PC->SetControlRotation(FRotator(-12.f,0.f,0.f));
    Character->SamuraiCamera->SetFocusTarget(nullptr);
    Character->SamuraiCamera->EndCombatPresentation(true);
    Character->SamuraiCamera->ResetCamera();
    Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CounterCameraWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Target->ResetTarget();
    Target->SetActorLocation(ArenaOrigin+FVector(240.f,0.f,0.f));
    StartLocation=Character->GetActorLocation();
    BaselineBlock=Character->Combat->BlockHitCount;
    BaselinePrecision=Character->Combat->PrecisionDefenseCount;
    BaselineCounter=Character->Combat->CounterSkillCount;
    bGuardStable=bFreezeStable=bAerialCameraStable=true;
    MaximumCounterHeight=MaximumEnemyHeight=0.f;
    EnemyHealthBefore=Target->GetHealth();
    BaselineLaunch=Target->AirborneReaction?Target->AirborneReaction->LaunchCount:0;
    BaselineSlam=Target->AirborneReaction?Target->AirborneReaction->SlamCount:0;
    ProtectionMask=AerialCameraSamples=0;
    HoldSamples=0;
    CameraInputSamples=CounterWallSamples=0;
    CameraLookDegrees=0.f;
    MinimumCounterWallClearance=BIG_NUMBER;
    CameraCounterSerial=INDEX_NONE;
    bCounterWallPlaced=bCounterWallObstructed=false;
    bCounterWallSafe=true;
    BaselineHitStop=Character->Combat->SlamHitStopCount;
    BaselineSlamFeedback=Character->SamuraiCamera->SlamFeedbackCount;
    bObservedRealSlamStop=false;
    MinimumSlamPlayerDilation=MinimumSlamTargetDilation=1.f;
    MaximumSlamPushWeight=MaximumSlamPushDistance=0.f;
}

void ASamuraiGuardValidationDriver::EnterStep(int32 Next)
{
    using namespace SamuraiGuardValidation;
    ResetFixture();
    Step=Next; StepElapsed=0.f; Substep=0; StepRealStart=GetWorld()->GetRealTimeSeconds();
    // Counter contact uses the real pawn-blocking target. Other cases retain the
    // existing damage fixture's ignored pawn response (notably free F travel).
    Target->HitCapsule->SetCollisionResponseToChannel(ECC_Pawn,
        Step==Precision||Step==CounterMoveCancel||Step==CounterAirCancel||Step==CounterCameraYield||Step==CounterCameraObstruction?ECR_Block:ECR_Ignore);
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"world_time\":%.5f,\"real_time\":%.5f}"),Names[Step],GetWorld()->GetTimeSeconds(),StepRealStart));
    UE_LOG(LogTemp,Display,TEXT("Samurai GUARD VALIDATE stage: %s"),Names[Step]);
    if (Step==Complete) return;
    if (Step==OrdinarySkill)
    {
        Check(Character->Combat->RequestAction(EAction::Skill),TEXT("Ordinary F skill remains directly activatable outside precision defense"));
        return;
    }
    Character->Combat->RequestAction(EAction::Block);
    if (Step==FourDirections) Character->SetMovementInput(Input(Direction));
    if (Step==CameraWall)
    {
        Wall->SetWorldLocation(ArenaOrigin+FVector(-155.f,0.f,200.f));
        Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    }
}

void ASamuraiGuardValidationDriver::CheckProtectedInputs(const TCHAR* StageName)
{
    using namespace SamuraiGuardValidation;
    USamuraiCombatComponent* Combat=Character->Combat;
    const EAction Before=Combat->GetCurrentAction();
    const int32 Serial=Combat->ActionSerial;
    bool bRejected=true;
    for (EAction InputAction : {EAction::Move,EAction::Jump,EAction::Light1,EAction::Light2,EAction::Light3,EAction::Skill,EAction::Block,EAction::Dodge,EAction::Parry,EAction::Counter})
        bRejected &= !Combat->RequestAction(InputAction,FVector::RightVector);
    bRejected &= !Combat->RequestLightAttack();
    // A physical right-button release must remain legal without cancelling the
    // confirmed sequence; movement intent is tested separately at Recovery.
    Combat->ReleaseAction(EAction::Block);
    Check(bRejected&&Combat->GetCurrentAction()==Before&&Combat->ActionSerial==Serial&&Combat->GetBufferedAction()==EAction::None,
        FString::Printf(TEXT("%s rejects all competing player action requests without cancellation or buffered attacks"),StageName));
}

void ASamuraiGuardValidationDriver::ApplyIncoming(float HealthDelta,bool bExternalInstigator)
{
    UAbilitySystemComponent* Source=bExternalInstigator?Target->ASC.Get():Character->AbilitySystem.Get();
    AActor* HitInstigator=bExternalInstigator?static_cast<AActor*>(Target.Get()):static_cast<AActor*>(Character.Get());
    FGameplayEffectContextHandle Context=Source->MakeEffectContext();
    Context.AddInstigator(HitInstigator,HitInstigator);
    FGameplayEffectSpecHandle Spec=Source->MakeOutgoingSpec(USamuraiDamageEffect::StaticClass(),1.f,Context);
    if (!Spec.IsValid()) { Check(false,TEXT("Incoming damage creates a real GAS effect spec")); return; }
    Spec.Data->SetSetByCallerMagnitude(SamuraiTags::DamageAmount,HealthDelta);
    Source->ApplyGameplayEffectSpecToTarget(*Spec.Data.Get(),Character->AbilitySystem);
    Events.Add(FString::Printf(TEXT("{\"damage\":%.3f,\"external\":%s,\"action\":%d,\"phase\":%d,\"health\":%.3f,\"precision_count\":%d,\"counter_count\":%d,\"holding\":%s}"),
        HealthDelta,bExternalInstigator?TEXT("true"):TEXT("false"),static_cast<int32>(Character->Combat->GetCurrentAction()),static_cast<int32>(Character->Combat->GetCurrentPhase()),
        Character->CombatAttributes->GetHealth(),Character->Combat->PrecisionDefenseCount,Character->Combat->CounterSkillCount,Character->Combat->IsPrecisionDefenseHolding()?TEXT("true"):TEXT("false")));
}

ASamuraiTrainingTarget* ASamuraiGuardValidationDriver::SpawnSyntheticSlamTarget(float Health,float TimeDilation,bool bWithoutReaction)
{
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ASamuraiTrainingTarget* Victim=GetWorld()->SpawnActor<ASamuraiTrainingTarget>(
        ArenaOrigin+FVector(1000.f,700.f+SyntheticTargets.Num()*180.f,0.f),FRotator::ZeroRotator,Params);
    if(!Victim) return nullptr;
    Victim->StartingHealth=Health;
    Victim->ResetTarget();
    Victim->CustomTimeDilation=TimeDilation;
    if(bWithoutReaction&&Victim->AirborneReaction)
    {
        Victim->AirborneReaction->DestroyComponent();
        Victim->AirborneReaction=nullptr;
    }
    SyntheticTargets.Add(Victim);
    return Victim;
}

void ASamuraiGuardValidationDriver::EmitSyntheticSlamHit(ASamuraiTrainingTarget* Victim)
{
    if(!IsValid(Victim)) return;
    // Deliberately synthetic contact for effect/lifetime edge cases. The actual
    // montage must already be in its authored Slam window; no window is opened
    // here. Real contact coverage stays in Precision and the original-map PIE.
    const FHitResult Hit(Victim,Victim->HitCapsule,Victim->GetActorLocation(),FVector::UpVector);
    Character->WeaponTrace->OnWeaponHit.Broadcast(Hit,Character->Combat->ActionSerial);
    Events.Add(FString::Printf(TEXT("{\"synthetic_slam_contact\":true,\"victim\":\"%s\",\"health\":%.3f,\"reaction\":%s,\"hit_stop_count\":%d,\"feedback_count\":%d}"),
        *Victim->GetName(),Victim->GetHealth(),Victim->AirborneReaction?TEXT("true"):TEXT("false"),
        Character->Combat->SlamHitStopCount,Character->SamuraiCamera->SlamFeedbackCount));
}

void ASamuraiGuardValidationDriver::AdvanceScenario()
{
    using namespace SamuraiGuardValidation;
    USamuraiCombatComponent* Combat=Character->Combat;
    UAnimInstance* Anim=Character->GetMesh()->GetAnimInstance();
    USamuraiGameplayAbility* Ability=Combat->GetActiveAbility();
    const EAction Action=Combat->GetCurrentAction();
    const EPhase Phase=Combat->GetCurrentPhase();
    const double RealNow=GetWorld()->GetRealTimeSeconds();
    const float Health=Character->CombatAttributes->GetHealth();
    const bool bCounterCameraScenario=Step==CounterCameraYield||Step==CounterCameraObstruction;
    const bool bSlamScenario=Step==SlamWhiff||Step==SlamEdges||Step==SlamCancel||Step==SlamDeath;
    FMinimalViewInfo View;
    Character->SamuraiCamera->GetCameraView(GetWorld()->GetDeltaSeconds(),View);
    switch(Step)
    {
    case Warmup:
        if (StepElapsed>.8f)
        {
            Check(Floor->IsPhysicsStateCreated()&&Character->GetCharacterMovement()->IsMovingOnGround(),TEXT("Isolated synchronous floor supports guard fixture"));
            const USamuraiActionConfig* Parry=Combat->GetActionConfig(EAction::Parry);
            Check(Parry&&Parry->Montage.IsValid()&&Parry->bRequireAnimationRootMotion&&Parry->Montage->HasRootMotion(),TEXT("Parry uses the authored enabled Root animation montage"));
            Check(Combat->Config->GuardHitMontages.Num()>=2&&Combat->Config->GuardHitMontages[0].IsValid()&&Combat->Config->GuardHitMontages[1].IsValid()
                && Combat->Config->GuardHitMontages[0]->GetGroupName()==FName(TEXT("GuardReactionGroup")),TEXT("Two guard reactions are loaded into the separate GuardReactionGroup"));
            const USamuraiActionConfig* Counter=Combat->GetActionConfig(EAction::Counter);
            const USamuraiActionConfig* Skill=Combat->GetActionConfig(EAction::Skill);
            Check(Counter&&Skill&&Counter->Montage.IsValid()&&Counter->Montage!=Skill->Montage&&Counter->Montage->HasRootMotion(),
                TEXT("Aerial Counter owns a separate Root Motion montage and does not replace the ordinary F skill"));
            CounterExpectedDamage=0.f;
            if(Counter&&Counter->Montage.IsValid())
                for(const FAnimNotifyEvent& Event : Counter->Montage->Notifies)
                    if(const USamuraiHitWindowNotifyState* Window=Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass))
                        if(Window->HitGroup==FName(TEXT("Launch"))||Window->HitGroup==FName(TEXT("Slam"))) CounterExpectedDamage+=Counter->Damage*Window->DamageMultiplier;
            Check(Target->AirborneReaction&&CounterExpectedDamage>0.f,TEXT("Target has the real airborne reaction component and Counter has authored launch/slam damage"));
            Check(!Combat->RequestAction(EAction::Counter),TEXT("Counter cannot be invoked as an unearned ordinary input action"));
            EnterStep(FourDirections);
        }
        break;
    case FourDirections:
        if (StepElapsed>.12f) bGuardStable &= Action==EAction::Block&&Combat->IsGuarding()&&Combat->CanMove()&&Character->GetVelocity().Size2D()<=Combat->Config->GuardMoveSpeed+2.f;
        if (StepElapsed>.9f)
        {
            const FVector Travel=Character->GetActorLocation()-StartLocation;
            Check(bGuardStable,FString::Printf(TEXT("Guard direction %d keeps Block active and respects guard speed"),Direction));
            Check(FVector::DotProduct(Travel,SamuraiGuardValidation::Direction(Direction))>90.f&&FMath::Abs(Character->GetActorRotation().Yaw)<3.f,
                FString::Printf(TEXT("Guard direction %d has real directional capsule movement with facing retained"),Direction));
            ++Direction;
            if(Direction<4) EnterStep(FourDirections); else EnterStep(Reaction);
        }
        break;
    case Reaction:
        if (Substep==0&&Phase==EPhase::Active)
        {
            SavedHealth=Health; ApplyIncoming(-10.f);
            UAnimMontage* Hit=Combat->GetGuardHitMontage();
            const FAnimMontageInstance* Instance=Hit?Anim->GetActiveInstanceForMontage(Hit):nullptr;
            ReactionInstance=Instance?Instance->GetInstanceID():INDEX_NONE;
            Check(Character->CombatAttributes->GetHealth()==SavedHealth&&Combat->BlockHitCount==BaselineBlock+1&&ReactionInstance!=INDEX_NONE,
                TEXT("Effective incoming GAS damage is blocked and starts the real guard-hit montage"));
            Substep=1; HoldRealStart=RealNow;
        }
        else if(Substep==1&&RealNow-HoldRealStart>.08)
        {
            Capture(TEXT("guard_hit"));
            ApplyIncoming(-10.f);
            UAnimMontage* Hit=Combat->GetGuardHitMontage();
            const FAnimMontageInstance* Instance=Hit?Anim->GetActiveInstanceForMontage(Hit):nullptr;
            Check(Instance&&Instance->GetInstanceID()!=ReactionInstance&&Combat->BlockHitCount==BaselineBlock+2&&Combat->IsGuarding(),
                TEXT("A newer blocked hit immediately replaces the low-priority reaction without cancelling Block"));
            Character->SetMovementInput(FVector2D(1.f,0.f));
            Check(Combat->RequestLightAttack()&&Combat->GetCurrentAction()==EAction::Parry,TEXT("Held Block plus left-attack route activates Parry instead of Light1"));
            Substep=2; HoldRealStart=RealNow;
        }
        else if(Substep==2&&RealNow-HoldRealStart>.15)
        {
            Check(!Combat->GetGuardHitMontage()||!Anim->Montage_IsPlaying(Combat->GetGuardHitMontage()),TEXT("Parry preempts the low-priority guard reaction"));
            EnterStep(MissedWindow);
        }
        break;
    case MissedWindow:
        if(Substep==0&&Phase==EPhase::Active)
        {
            Combat->RequestLightAttack(); SavedHealth=Health; ApplyIncoming(-10.f);
            Check(FMath::IsNearlyEqual(Character->CombatAttributes->GetHealth(),SavedHealth-10.f)&&Combat->PrecisionDefenseCount==BaselinePrecision,
                TEXT("An effective hit in Parry Windup damages health and does not precision-defend"));
            Substep=1;
        }
        else if(Substep==1&&Action==EAction::Parry&&Phase==EPhase::Recovery)
        {
            SavedHealth=Health; ApplyIncoming(-10.f);
            Check(FMath::IsNearlyEqual(Character->CombatAttributes->GetHealth(),SavedHealth-10.f)&&Combat->PrecisionDefenseCount==BaselinePrecision,
                TEXT("An effective hit after the precision window damages health and does not counter"));
            Substep=2;
        }
        else if(Substep==2&&Action==EAction::Block&&Phase==EPhase::Active)
        {
            Check(Combat->IsGuarding()&&Combat->IsActionHeld(EAction::Block),TEXT("A missed Parry returns to guard while right button remains held"));
            EnterStep(Precision);
        }
        break;
    case Precision:
    case CounterCameraYield:
    case CounterCameraObstruction:
    case SlamWhiff:
    case SlamEdges:
    case SlamCancel:
    case SlamDeath:
    case CounterMoveCancel:
    case CounterAirCancel:
    case CancelHold:
    case CameraWall:
    case DeathHold:
        if(Substep==0&&Action==EAction::Block&&Phase==EPhase::Active)
        {
            Combat->RequestLightAttack(); Substep=1;
        }
        else if(Substep==1&&Action==EAction::Parry&&Phase==EPhase::Active)
        {
            SavedHealth=Health;
            if(Step==Precision)
            {
                ApplyIncoming(0.f);
                Character->AbilitySystem->AddLooseGameplayTag(SamuraiTags::Invulnerable);
                ApplyIncoming(-10.f);
                Character->AbilitySystem->RemoveLooseGameplayTag(SamuraiTags::Invulnerable);
                Check(Combat->PrecisionDefenseCount==BaselinePrecision&&Character->CombatAttributes->GetHealth()==SavedHealth,
                    TEXT("Zero damage and invulnerability-rejected damage cannot trigger precision defense"));
                ApplyIncoming(-1.f,false);
                Check(Combat->PrecisionDefenseCount==BaselinePrecision,TEXT("Self-instigated damage cannot trigger precision defense or counter"));
                SavedHealth=Character->CombatAttributes->GetHealth();
            }
            ApplyIncoming(-10.f);
            HoldRealStart=RealNow; PausedPosition=Ability?Ability->GetMontagePosition():-1.f;
            FreezeLocation=Character->GetActorLocation();
            if(Step==Precision) Check(Combat->IsPrecisionDefenseHolding()&&Combat->PrecisionDefenseCount==BaselinePrecision+1&&Character->CombatAttributes->GetHealth()==SavedHealth,
                TEXT("Effective external GAS damage inside Active triggers exactly one precision defense and prevents health loss"));
            Substep=2;
        }
        else if(Substep==2)
        {
            if(Combat->IsPrecisionDefenseHolding())
            {
                ++HoldSamples;
                bFreezeStable &= Ability&&FMath::Abs(Ability->GetMontagePosition()-PausedPosition)<.002f&&FVector::Dist(Character->GetActorLocation(),FreezeLocation)<.05f;
                if(Step==Precision&&HoldSamples==1)
                {
                    ApplyIncoming(-10.f); Combat->ReleaseAction(EAction::Block);
                    Check(Combat->PrecisionDefenseCount==BaselinePrecision+1&&Character->CombatAttributes->GetHealth()==SavedHealth,
                        TEXT("Repeated damage during the confirmation hold cannot retrigger precision or bypass its protection"));
                }
                if((Step==CounterMoveCancel||Step==CounterAirCancel||bCounterCameraScenario||bSlamScenario)&&HoldSamples==1) Combat->ReleaseAction(EAction::Block);
                if(Step==Precision&&Character->SamuraiCamera->PrecisionDefenseWeight>.25f) Capture(TEXT("precision_closeup"));
                if(Step==CancelHold)
                {
                    Combat->CancelCurrentAction(); Substep=3; CounterRealStart=RealNow;
                }
                if(Step==DeathHold)
                {
                    // An authoritative kill may arrive from outside ordinary damage (e.g. a kill volume).
                    Character->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetHealthAttribute(),0.f);
                    Substep=3; CounterRealStart=RealNow;
                }
                if(Step==CameraWall&&RealNow-HoldRealStart>.07)
                {
                    Check(Character->SamuraiCamera->bCameraObstructed&&View.Location.X>ArenaOrigin.X-140.f,
                        TEXT("Precision close-up uses the final camera collision sweep and remains in front of the nearby wall"));
                    Check(FMath::IsFinite(View.FOV)&&View.FOV>=55.f&&View.FOV<=100.f&&FMath::Abs(View.Rotation.Roll)<.01f,
                        TEXT("Close-up keeps a finite bounded FOV and level horizon"));
                    Combat->CancelCurrentAction(); EnterStep(DeathHold);
                }
            }
            else if((Step==Precision||Step==CounterMoveCancel||Step==CounterAirCancel||bCounterCameraScenario||bSlamScenario)&&Action==EAction::Counter)
            {
                if(Step==Precision||Step==CounterMoveCancel)
                {
                    Check(HoldSamples>0&&bFreezeStable&&RealNow-HoldRealStart>=Combat->Config->PrecisionHoldSeconds-.03,
                        TEXT("Precision hold freezes the montage and capsule for its authored real-time duration"));
                    Check(Combat->IsCounterSkill()&&Combat->CounterSkillCount==BaselineCounter+1&&!Combat->IsActionHeld(EAction::Block),
                        TEXT("Confirmed precision automatically derives one separate aerial Counter after right-button release"));
                }
                Substep=3; CounterRealStart=RealNow; StartLocation=Character->GetActorLocation();
                // Keep the genuine counter's target out of blade range in the
                // isolated whiff/synthetic scenarios; ordinary tests stay intact.
                if(bSlamScenario) Target->SetActorLocation(ArenaOrigin+FVector(2000.f,0.f,0.f));
            }
        }
        else if(Substep==3)
        {
            if(Step==Precision)
            {
                bObservedRealSlamStop |= Combat->IsSlamHitStopActive();
                MinimumSlamPlayerDilation=FMath::Min(MinimumSlamPlayerDilation,Character->CustomTimeDilation);
                MinimumSlamTargetDilation=FMath::Min(MinimumSlamTargetDilation,Target->CustomTimeDilation);
                MaximumSlamPushWeight=FMath::Max(MaximumSlamPushWeight,Character->SamuraiCamera->SlamPushInWeight);
                MaximumSlamPushDistance=FMath::Max(MaximumSlamPushDistance,Character->SamuraiCamera->SlamPushInEffectiveDistance);
                if(Action==EAction::Counter)
                {
                    MaximumCounterHeight=FMath::Max(MaximumCounterHeight,static_cast<float>(Character->GetActorLocation().Z-StartLocation.Z));
                    MaximumEnemyHeight=FMath::Max(MaximumEnemyHeight,static_cast<float>(Target->GetActorLocation().Z-ArenaOrigin.Z));
                    const int32 Bit=Phase==EPhase::Windup?1:Phase==EPhase::Active?2:0;
                    if(Bit&&(ProtectionMask&Bit)==0) { CheckProtectedInputs(Phase==EPhase::Windup?TEXT("Counter Windup"):TEXT("Counter Active")); ProtectionMask|=Bit; }
                    if(MaximumCounterHeight>200.f&&Phase==EPhase::Active) Capture(TEXT("counter_dash"));
                    if(Character->GetActorLocation().Z-StartLocation.Z>60.f&&Character->SamuraiCamera->AerialCounterWeight>.75f)
                    {
                        ++AerialCameraSamples;
                        const float Horizontal=FMath::Tan(FMath::DegreesToRadians(View.FOV*.5f))*1.08f;
                        const float Vertical=Horizontal/FMath::Max(.1f,View.AspectRatio);
                        for(const FVector Point : {Character->GetActorLocation(),Target->GetActorLocation()+FVector(0.f,0.f,80.f)})
                        {
                            const FVector Local=View.Rotation.UnrotateVector(Point-View.Location);
                            bAerialCameraStable &= Local.X>1.f&&FMath::Abs(Local.Y)<Local.X*Horizontal&&FMath::Abs(Local.Z)<Local.X*Vertical;
                        }
                        bAerialCameraStable &= FMath::IsFinite(View.FOV)&&View.FOV>=55.f&&View.FOV<=110.f&&FMath::Abs(View.Rotation.Roll)<.01f;
                    }
                }
                if(Action==EAction::None&&RealNow-CounterRealStart>2.)
                {
                    Check(MaximumCounterHeight>200.f&&Character->GetCharacterMovement()->IsMovingOnGround()&&FMath::Abs(Character->GetActorLocation().Z-StartLocation.Z)<8.f,
                        FString::Printf(TEXT("Aerial Counter consumes actual root Z above 200cm and lands cleanly (peak %.2fcm)"),MaximumCounterHeight));
                    Check(Target->AirborneReaction&&Target->AirborneReaction->LaunchCount==BaselineLaunch+1&&Target->AirborneReaction->SlamCount==BaselineSlam+1&&MaximumEnemyHeight>100.f,
                        TEXT("Real weapon sweeps launch and slam the target exactly once without injected hit callbacks or target following"));
                    Check(FMath::IsNearlyEqual(EnemyHealthBefore-Target->GetHealth(),CounterExpectedDamage,.1f),
                        FString::Printf(TEXT("Real launch and slam windows apply their two damage budgets once (expected %.2f actual %.2f)"),CounterExpectedDamage,EnemyHealthBefore-Target->GetHealth()));
                    Check(Target->AirborneReaction&&!Target->AirborneReaction->IsAirborne()&&FMath::Abs(Target->GetActorLocation().Z-ArenaOrigin.Z)<10.f,
                        TEXT("The swept airborne target returns to the ground after the slam"));
                    Check(ProtectionMask==3&&AerialCameraSamples>0&&bAerialCameraStable,TEXT("Protected Counter phases are exercised and airborne camera keeps both actor centres framed with bounded FOV"));
                    Check(Combat->CounterSkillCount==BaselineCounter+1&&!Combat->IsPrecisionDefenseHolding(),TEXT("Counter completes once without leaving a precision hold"));
                    Check(bObservedRealSlamStop&&Combat->SlamHitStopCount==BaselineHitStop+1&&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback+1,
                        TEXT("One real swept Slam produces exactly one observed hit stop and one camera feedback event"));
                    Check(MinimumSlamPlayerDilation<.2f&&MinimumSlamTargetDilation<.2f&&!Combat->IsSlamHitStopActive()
                        &&FMath::IsNearlyEqual(Character->CustomTimeDilation,1.f)&&FMath::IsNearlyEqual(Target->CustomTimeDilation,1.f),
                        TEXT("Real Slam slows both actors together and restores their original time dilation"));
                    Check(MaximumSlamPushWeight>.1f&&MaximumSlamPushDistance>1.f,
                        TEXT("Real Slam produces a measurable camera push-in during its short contact beat"));
                    Events.Add(FString::Printf(TEXT("{\"real_slam_stop_count\":%d,\"real_slam_feedback_count\":%d,\"min_player_dilation\":%.5f,\"min_target_dilation\":%.5f,\"max_push_weight\":%.5f,\"max_push_distance_cm\":%.3f}"),
                        Combat->SlamHitStopCount-BaselineHitStop,Character->SamuraiCamera->SlamFeedbackCount-BaselineSlamFeedback,
                        MinimumSlamPlayerDilation,MinimumSlamTargetDilation,MaximumSlamPushWeight,MaximumSlamPushDistance));
                    Events.Add(FString::Printf(TEXT("{\"counter_peak_cm\":%.3f,\"enemy_peak_cm\":%.3f,\"damage\":%.3f,\"camera_samples\":%d}"),MaximumCounterHeight,MaximumEnemyHeight,EnemyHealthBefore-Target->GetHealth(),AerialCameraSamples));
                    Substep=4; CounterRealStart=RealNow;
                }
            }
            else if(Step==CounterCameraYield)
            {
                USamuraiCameraComponent* Camera=Character->SamuraiCamera;
                if(Action==EAction::Counter&&Phase==EPhase::Active)
                {
                    if(CameraInputSamples==0)
                    {
                        // Begin with an established authored shot, then only use
                        // the same look-input entry point as the playable camera.
                        if(Camera->AerialShotBlend<.65f) break;
                        CameraInputStartedAt=RealNow;
                        CameraInputStartYaw=View.Rotation.Yaw;
                        CameraInputStartOrbit=(View.Location-Character->GetActorLocation()).Rotation().Yaw;
                        CameraCounterSerial=Combat->ActionSerial;
                    }
                    if(CameraInputSamples>=6&&RealNow-CameraInputStartedAt>=.4)
                    {
                        const float YawChange=FMath::FindDeltaAngleDegrees(CameraInputStartYaw,View.Rotation.Yaw);
                        const float OrbitChange=FMath::FindDeltaAngleDegrees(CameraInputStartOrbit,
                            (View.Location-Character->GetActorLocation()).Rotation().Yaw);
                        const float ManualYawError=FMath::Abs(FMath::FindDeltaAngleDegrees(Camera->GetViewYaw(),View.Rotation.Yaw));
                        Check(Camera->AerialShotBlend<.2f&&Combat->ActionSerial==CameraCounterSerial&&Combat->IsCounterSkill()
                            &&Combat->CounterSkillCount==BaselineCounter+1,
                            TEXT("Sustained look input releases aerial shot control below 0.2 while the same earned Counter remains Active"));
                        Check(YawChange>8.f&&OrbitChange>8.f&&ManualYawError<10.f,
                            TEXT("Rendered camera orientation and actual relative position follow manual look after Counter shot yields"));
                        Events.Add(FString::Printf(TEXT("{\"counter_camera_input_samples\":%d,\"look_degrees\":%.3f,\"shot_blend\":%.5f,\"render_yaw_change\":%.3f,\"orbit_change\":%.3f,\"manual_yaw_error\":%.3f,\"source_time\":%.5f}"),
                            CameraInputSamples,CameraLookDegrees,Camera->AerialShotBlend,YawChange,OrbitChange,ManualYawError,Camera->AerialTimelineTime));
                        EnterStep(CounterCameraObstruction);
                    }
                    else
                    {
                        const float LookDegrees=120.f*GetWorld()->GetDeltaSeconds();
                        Camera->AddLookInput(FVector2D(LookDegrees,0.f));
                        CameraLookDegrees+=LookDegrees;
                        ++CameraInputSamples;
                    }
                }
            }
            else if(Step==CounterCameraObstruction)
            {
                USamuraiCameraComponent* Camera=Character->SamuraiCamera;
                if(Action==EAction::Counter&&Phase==EPhase::Active)
                {
                    if(!bCounterWallPlaced&&Camera->AerialTimelineTime>=.43f&&Camera->AerialShotBlend>.65f)
                    {
                        const FVector Pivot=Character->GetActorLocation()+Camera->PivotOffset;
                        CounterWallNormal=(Pivot-View.Location).GetSafeNormal2D();
                        FVector Centre=FMath::Lerp(View.Location,Pivot,.5f);
                        Centre.Z=ArenaOrigin.Z+250.f;
                        CounterCameraWall->SetWorldLocationAndRotation(Centre,CounterWallNormal.Rotation());
                        CounterCameraWall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
                        bCounterWallPlaced=true;
                        CameraCounterSerial=Combat->ActionSerial;
                        // The view above predates enabling collision. Inspect
                        // only subsequent rendered frames after the real sweep.
                        break;
                    }
                    if(bCounterWallPlaced&&Camera->AerialTimelineTime<Camera->AerialCraneStartSource)
                    {
                        const float Clearance=FVector::DotProduct(View.Location-CounterCameraWall->GetComponentLocation(),CounterWallNormal)
                            -CounterCameraWall->GetScaledBoxExtent().X-Camera->ProbeRadius;
                        const bool bOverlap=CounterCameraWall->OverlapComponent(View.Location,FQuat::Identity,
                            FCollisionShape::MakeSphere(Camera->ProbeRadius));
                        MinimumCounterWallClearance=FMath::Min(MinimumCounterWallClearance,Clearance);
                        bCounterWallSafe &= !bOverlap&&Clearance>=-.5f;
                        bCounterWallObstructed |= Camera->bCameraObstructed;
                        ++CounterWallSamples;
                    }
                    if(bCounterWallPlaced&&Camera->AerialTimelineTime>=Camera->AerialCraneStartSource)
                    {
                        Check(CounterWallSamples>=3&&bCounterWallObstructed&&Combat->ActionSerial==CameraCounterSerial,
                            TEXT("A real side-rear wall obstructs the active Counter low-angle camera across multiple rendered frames"));
                        Check(bCounterWallSafe&&MinimumCounterWallClearance>=-.5f,
                            TEXT("Final Counter camera probe sphere never overlaps or crosses the side-rear wall"));
                        Events.Add(FString::Printf(TEXT("{\"counter_wall_samples\":%d,\"obstructed\":%s,\"safe\":%s,\"minimum_surface_clearance_cm\":%.4f,\"source_time\":%.5f}"),
                            CounterWallSamples,bCounterWallObstructed?TEXT("true"):TEXT("false"),bCounterWallSafe?TEXT("true"):TEXT("false"),MinimumCounterWallClearance,Camera->AerialTimelineTime));
                        EnterStep(SlamWhiff);
                    }
                }
            }
            else if(Step==SlamWhiff)
            {
                if(Action==EAction::None&&RealNow-CounterRealStart>2.)
                {
                    Check(Combat->SlamHitStopCount==BaselineHitStop&&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback
                        &&!Combat->IsSlamHitStopActive()&&Character->SamuraiCamera->SlamPushInWeight<.001f,
                        TEXT("A complete naturally whiffed Counter never produces Slam hit stop or camera feedback"));
                    EnterStep(SlamEdges);
                }
            }
            else if((Step==SlamEdges||Step==SlamCancel||Step==SlamDeath)&&Action==EAction::Counter
                &&Phase==EPhase::Active&&Combat->IsWeaponScanning()&&Combat->GetActiveHitGroup()==FName(TEXT("Slam")))
            {
                Character->CustomTimeDilation=.7f;
                if(Step==SlamEdges)
                {
                    ASamuraiTrainingTarget* Immune=SpawnSyntheticSlamTarget(10000.f,1.f,false);
                    ASamuraiTrainingTarget* Zero=SpawnSyntheticSlamTarget(10000.f,1.f,false);
                    ASamuraiTrainingTarget* Lethal=SpawnSyntheticSlamTarget(1.f,.4f,true);
                    ASamuraiTrainingTarget* Living=SpawnSyntheticSlamTarget(10000.f,.6f,true);
                    if(!Immune||!Zero||!Lethal||!Living) { Check(false,TEXT("Synthetic Slam fixtures spawn")); Finish(); return; }
                    Immune->ASC->AddLooseGameplayTag(SamuraiTags::Invulnerable);
                    EmitSyntheticSlamHit(Immune);
                    {
                        USamuraiActionConfig* Definition=Combat->GetActionConfig(EAction::Counter);
                        TGuardValue<float> ZeroDamage(Definition->Damage,0.f);
                        EmitSyntheticSlamHit(Zero);
                    }
                    Check(Immune->GetHealth()==10000.f&&Zero->GetHealth()==10000.f&&Combat->SlamHitStopCount==BaselineHitStop
                        &&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback&&!Combat->IsSlamHitStopActive(),
                        TEXT("Synthetic immune and zero-damage Slam contacts do not trigger impact presentation"));
                    EmitSyntheticSlamHit(Lethal);
                    Check(Lethal->bIsDead&&!Lethal->AirborneReaction&&Combat->IsSlamHitStopActive()
                        &&Combat->SlamHitStopCount==BaselineHitStop+1&&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback+1,
                        TEXT("Synthetic lethal Slam on a target without an airborne reaction still confirms damage and starts feedback"));
                    EmitSyntheticSlamHit(Living);
                    const float LivingHealth=Living->GetHealth();
                    EmitSyntheticSlamHit(Living);
                    Check(LivingHealth<10000.f&&Living->GetHealth()==LivingHealth&&Combat->SlamHitStopCount==BaselineHitStop+1
                        &&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback+1,
                        TEXT("Synthetic additional target and duplicate contact share one Slam feedback budget without duplicate damage"));
                }
                else
                {
                    ASamuraiTrainingTarget* Living=SpawnSyntheticSlamTarget(10000.f,.6f,false);
                    if(!Living) { Check(false,TEXT("Synthetic Slam cleanup fixture spawns")); Finish(); return; }
                    EmitSyntheticSlamHit(Living);
                    Check(Combat->IsSlamHitStopActive()&&Combat->SlamHitStopCount==BaselineHitStop+1,
                        TEXT("Synthetic cleanup case reaches an active confirmed Slam hit stop"));
                    if(Step==SlamCancel) Combat->CancelCurrentAction();
                    else Character->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetHealthAttribute(),0.f);
                    Check(!Combat->IsSlamHitStopActive()&&FMath::IsNearlyEqual(Character->CustomTimeDilation,.7f)
                        &&FMath::IsNearlyEqual(Living->CustomTimeDilation,.6f)&&Combat->GetCurrentAction()==EAction::None,
                        Step==SlamCancel?TEXT("System cancellation immediately restores both original actor speeds during Slam hit stop")
                            :TEXT("Source death immediately restores both original actor speeds during Slam hit stop"));
                }
                CounterRealStart=RealNow;
                Substep=4;
            }
            else if(Step==CounterMoveCancel)
            {
                if(Action==EAction::Counter&&Phase==EPhase::Recovery)
                {
                    Check(Character->GetCharacterMovement()->IsMovingOnGround(),TEXT("Counter Recovery starts after authored descent and capsule landing"));
                    // The genuine launched target has just landed in front of the
                    // player. Test retreat locomotion into clear ground, not a
                    // forward input that is correctly blocked by its capsule.
                    // Pawn collision stays enabled throughout this scenario.
                    Character->SetMovementInput(FVector2D(0.f,-1.f));
                    Events.Add(FString::Printf(TEXT("{\"counter_move_request\":\"retreat\",\"pawn_x\":%.3f,\"pawn_y\":%.3f,\"target_x\":%.3f,\"target_y\":%.3f,\"capsule_distance_cm\":%.3f,\"combined_radius_cm\":%.3f}"),
                        Character->GetActorLocation().X,Character->GetActorLocation().Y,Target->GetActorLocation().X,Target->GetActorLocation().Y,
                        FVector::Dist2D(Character->GetActorLocation(),Target->GetActorLocation()),
                        Character->GetCapsuleComponent()->GetScaledCapsuleRadius()+Target->HitCapsule->GetScaledCapsuleRadius()));
                    RecoveryStartedAt=GetWorld()->GetTimeSeconds(); Substep=4;
                }
            }
            else if(Step==CounterAirCancel)
            {
                if(Action==EAction::Counter&&Character->GetActorLocation().Z-StartLocation.Z>120.f
                    && Target->AirborneReaction&&Target->AirborneReaction->LaunchCount==BaselineLaunch+1)
                {
                    USamuraiMovementComponent* Movement=Cast<USamuraiMovementComponent>(Character->GetCharacterMovement());
                    Check(Movement&&Movement->IsAerialRootMotionActive()&&Movement->MovementMode==MOVE_Flying,
                        TEXT("External-cancel case reaches real airborne Counter flight after a physical launch hit"));
                    Events.Add(FString::Printf(TEXT("{\"air_cancel_player_height_cm\":%.3f,\"air_cancel_target_height_cm\":%.3f,\"launch_count\":%d}"),
                        Character->GetActorLocation().Z-StartLocation.Z,Target->GetActorLocation().Z-ArenaOrigin.Z,Target->AirborneReaction->LaunchCount-BaselineLaunch));
                    Combat->CancelCurrentAction();
                    Check(Movement&&!Movement->IsAerialRootMotionActive()&&Movement->MovementMode==MOVE_Falling
                        &&Combat->GetCurrentAction()==EAction::None&&!Combat->IsCounterSkill(),
                        TEXT("System cancellation bypasses player input protection and immediately clears the authored Flying lease"));
                    Check(!Combat->IsWeaponScanning()&&Target->AirborneReaction->ActiveCounterSerial==INDEX_NONE&&Target->AirborneReaction->IsAirborne(),
                        TEXT("Airborne cancellation immediately closes scanning and releases the enemy into an ordinary physical fall"));
                    CounterRealStart=RealNow; Substep=4;
                }
            }
            else if((Step==CancelHold||Step==DeathHold)&&RealNow-CounterRealStart>Character->SamuraiCamera->CombatPresentationOutHalfLife*12.f+.1f)
            {
                Check(!Combat->IsPrecisionDefenseHolding()&&Combat->CounterSkillCount==BaselineCounter&&!Character->IsPlayingRootMotion(),
                    Step==CancelHold?TEXT("External cancellation clears the hold and prevents delayed counter activation"):TEXT("Death clears the hold and prevents delayed counter activation"));
                Check(!Character->SamuraiCamera->IsCombatPresentationActive(),TEXT("Cancelled/dead precision state clears combat camera presentation"));
                EnterStep(Step==CancelHold?CameraWall:Complete);
            }
        }
        else if(Substep==4&&Step==CounterMoveCancel&&Action==EAction::Move)
        {
            Check(GetWorld()->GetTimeSeconds()-RecoveryStartedAt<=GetWorld()->GetDeltaSeconds()*2.5f+.02f,
                TEXT("Unbuffered grounded Counter Recovery yields promptly to movement"));
            StartLocation=Character->GetActorLocation(); CounterRealStart=RealNow; Substep=5;
        }
        else if(Substep==5&&Step==CounterMoveCancel&&RealNow-CounterRealStart>.25)
        {
            const UCharacterMovementComponent* Movement=Character->GetCharacterMovement();
            const float Travel=FVector::Dist2D(StartLocation,Character->GetActorLocation());
            const bool bAnimationRoot=Character->IsPlayingRootMotion();
            const bool bTaskRoot=Movement->CurrentRootMotion.HasActiveRootMotionSources();
            const bool bGrounded=Movement->IsMovingOnGround();
            const float CapsuleDistance=FVector::Dist2D(Character->GetActorLocation(),Target->GetActorLocation());
            const FString Diagnostic=FString::Printf(TEXT("travel=%.2fcm speed=%.2f accel=%.2f mode=%d animRoot=%d taskRoot=%d targetDistance=%.2fcm"),
                Travel,Character->GetVelocity().Size2D(),Movement->GetCurrentAcceleration().Size2D(),static_cast<int32>(Movement->MovementMode.GetValue()),bAnimationRoot,bTaskRoot,CapsuleDistance);
            UE_LOG(LogTemp,Display,TEXT("Samurai GUARD VALIDATE counter move cancel: %s"),*Diagnostic);
            Check(Travel>15.f,TEXT("Counter movement cancel produces responsive retreat with target collision preserved: ")+Diagnostic);
            Check(!bAnimationRoot&&bGrounded&&!bTaskRoot,TEXT("Counter movement cancel clears old animation/root sources and flight: ")+Diagnostic);
            Events.Add(FString::Printf(TEXT("{\"counter_move_travel_cm\":%.3f,\"speed\":%.3f,\"animation_root\":%s,\"task_root\":%s,\"grounded\":%s,\"target_distance_cm\":%.3f}"),
                Travel,Character->GetVelocity().Size2D(),bAnimationRoot?TEXT("true"):TEXT("false"),bTaskRoot?TEXT("true"):TEXT("false"),bGrounded?TEXT("true"):TEXT("false"),CapsuleDistance));
            EnterStep(CounterAirCancel);
        }
        else if(Substep==4&&Step==CounterAirCancel&&RealNow-CounterRealStart>2.)
        {
            Check(Character->GetCharacterMovement()->IsMovingOnGround()&&FMath::Abs(Character->GetActorLocation().Z-StartLocation.Z)<8.f
                &&!Character->IsPlayingRootMotion()&&!Character->GetCharacterMovement()->CurrentRootMotion.HasActiveRootMotionSources()
                &&Target->AirborneReaction&&!Target->AirborneReaction->IsAirborne()&&FMath::Abs(Target->GetActorLocation().Z-ArenaOrigin.Z)<10.f,
                TEXT("After system cancellation both actor capsules physically land without stale root motion or suspended victims"));
            Check(!Combat->IsPrecisionDefenseHolding()&&!Combat->IsWeaponScanning()&&!Character->SamuraiCamera->IsCombatPresentationActive()
                &&Combat->CounterSkillCount==BaselineCounter+1&&Target->AirborneReaction->SlamCount==BaselineSlam,
                TEXT("Cancelled aerial Counter leaves no camera/scan state, second derivation or delayed slam"));
            EnterStep(BlockMoveCancel);
        }
        else if(Substep==4&&Step==Precision&&RealNow-CounterRealStart>Character->SamuraiCamera->CombatPresentationOutHalfLife*12.f+.1f)
        {
            Check(!Character->SamuraiCamera->IsCombatPresentationActive()&&Character->SamuraiCamera->AerialCounterWeight<.03f,
                TEXT("Finished counter returns smoothly to normal camera composition"));
            Check(Character->SamuraiCamera->SlamPushInWeight<.001f&&FMath::Abs(Character->SamuraiCamera->SlamPushInEffectiveDistance)<.01f,
                TEXT("Completed Slam push-in returns fully to its underlying camera composition"));
            EnterStep(CounterCameraYield);
        }
        else if(Substep==4&&Step==SlamEdges&&RealNow-CounterRealStart>.2)
        {
            const bool bTargetsRestored=SyntheticTargets.Num()==4&&SyntheticTargets[2].IsValid()&&SyntheticTargets[3].IsValid()
                &&FMath::IsNearlyEqual(SyntheticTargets[2]->CustomTimeDilation,.4f)&&FMath::IsNearlyEqual(SyntheticTargets[3]->CustomTimeDilation,.6f);
            Check(!Combat->IsSlamHitStopActive()&&FMath::IsNearlyEqual(Character->CustomTimeDilation,.7f)&&bTargetsRestored,
                TEXT("Synthetic Slam timeout restores pre-existing non-unit actor dilation, including lethal and additional targets"));
            EnterStep(SlamCancel);
        }
        else if(Substep==4&&(Step==SlamCancel||Step==SlamDeath)&&RealNow-CounterRealStart>.6)
        {
            Check(!Combat->IsSlamHitStopActive()&&Character->SamuraiCamera->SlamPushInWeight<.001f
                &&FMath::Abs(Character->SamuraiCamera->SlamPushInEffectiveDistance)<.01f
                &&Combat->SlamHitStopCount==BaselineHitStop+1&&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback+1,
                TEXT("Cancelled or dead Slam presentation settles cleanly without a delayed second impact"));
            EnterStep(Step==SlamCancel?SlamDeath:CounterMoveCancel);
        }
        break;
    case BlockMoveCancel:
        if(Substep==0&&Action==EAction::Block&&Phase==EPhase::Active)
        {
            Character->SetMovementInput(FVector2D(0.f,1.f));
            Combat->ReleaseAction(EAction::Block); RecoveryStartedAt=GetWorld()->GetTimeSeconds(); Substep=1;
        }
        else if(Substep==1&&Action==EAction::Move)
        {
            Check(GetWorld()->GetTimeSeconds()-RecoveryStartedAt<=GetWorld()->GetDeltaSeconds()*2.5f+.02f&&!Combat->IsActionHeld(EAction::Block),
                TEXT("Released Block Recovery yields promptly to movement without re-entering held guard"));
            StartLocation=Character->GetActorLocation(); CounterRealStart=RealNow; Substep=2;
        }
        else if(Substep==2&&RealNow-CounterRealStart>.2)
        {
            Check(FVector::Dist2D(StartLocation,Character->GetActorLocation())>15.f&&!Character->AbilitySystem->HasMatchingGameplayTag(SamuraiTags::Blocking),
                TEXT("Released guard recovery cancellation produces real movement and removes the blocking tag"));
            EnterStep(OrdinarySkill);
        }
        break;
    case OrdinarySkill:
        MaximumCounterHeight=FMath::Max(MaximumCounterHeight,static_cast<float>(Character->GetActorLocation().Z-StartLocation.Z));
        if(Action==EAction::None&&StepElapsed>.5f)
        {
            const USamuraiActionConfig* Skill=Combat->GetActionConfig(EAction::Skill);
            Check(Skill&&Skill->Montage.IsValid()&&Skill->Montage->GetName()==TEXT("AM_Skill")&&MaximumCounterHeight<15.f
                && FVector::Dist2D(StartLocation,Character->GetActorLocation())>450.f&&Combat->CounterSkillCount==BaselineCounter,
                TEXT("Ordinary F still plays AM_Skill as its original grounded root dash without earning or triggering Counter"));
            EnterStep(CancelHold);
        }
        break;
    case Complete: Finish(); break;
    default: break;
    }
}

void ASamuraiGuardValidationDriver::Check(bool bPass,const FString& Message)
{
    if(!bPass) ++Failures;
    FString Safe=Message.Replace(TEXT("\\"),TEXT("\\\\")).Replace(TEXT("\""),TEXT("\\\""));
    Checks.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"),bPass?TEXT("true"):TEXT("false"),*Safe));
    UE_LOG(LogTemp,Display,TEXT("Samurai GUARD VALIDATE %s: %s"),bPass?TEXT("PASS"):TEXT("FAIL"),*Message);
}

void ASamuraiGuardValidationDriver::Capture(const TCHAR* Name)
{
    if(!bCapture||bCapturePending||FScreenshotRequest::IsScreenshotRequested()) return;
    const FString Path=CaptureDirectory/(FString(Name)+TEXT(".png"));
    if(IFileManager::Get().FileSize(*Path)>1024) return;
    PendingCapture=Path; bCapturePending=true;
    FScreenshotRequest::RequestScreenshot(Path,true,false,false,FIntRect(),true);
}

void ASamuraiGuardValidationDriver::OnScreenshotProcessed()
{
    if(!bCapturePending) return;
    const bool bSaved=IFileManager::Get().FileSize(*PendingCapture)>1024;
    Check(bSaved,TEXT("Guard presentation screenshot saved: ")+FPaths::GetCleanFilename(PendingCapture));
    if(bSaved) ++Captures;
    bCapturePending=false;
}

void ASamuraiGuardValidationDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if(bFinished) return;
    TotalElapsed+=DeltaSeconds;
    if(!bConnected)
    {
        if(!Connect()&&TotalElapsed>20.f) { Check(false,TEXT("Guard fixture connected to the actual default pawn")); Finish(); }
        return;
    }
    ++Samples; StepElapsed+=DeltaSeconds;
    if(GetWorld()->GetRealTimeSeconds()-StepRealStart>12. || StepElapsed>30.f)
    { Check(false,FString::Printf(TEXT("Guard scenario timed out: %s substep %d"),SamuraiGuardValidation::Names[Step],Substep)); Finish(); return; }
    AdvanceScenario();
}

void ASamuraiGuardValidationDriver::Finish()
{
    if(bFinished) return;
    bFinished=true;
    if(bCapture) Check(Captures==3,TEXT("Guard hit, precision close-up and aerial Counter captures completed"));
    int32 FPS=60; FParse::Value(FCommandLine::Get(),TEXT("Samurai3CTestFPS="),FPS);
    const FString Out=FPaths::ProjectSavedDir()/TEXT("CodexCombat");
    IFileManager::Get().MakeDirectory(*Out,true);
    const FString File=bCapture?TEXT("guard-rendered.json"):FString::Printf(TEXT("guard-validation-%d.json"),FPS);
    const FString Json=FString::Printf(TEXT("{\"fps\":%d,\"elapsed\":%.4f,\"samples\":%d,\"failures\":%d,\"captures\":%d,\"checks\":[%s],\"events\":[%s]}"),FPS,TotalElapsed,Samples,Failures,Captures,*FString::Join(Checks,TEXT(",")),*FString::Join(Events,TEXT(",")));
    FFileHelper::SaveStringToFile(Json,*(Out/File));
    FPlatformMisc::RequestExit(false);
}

void ASamuraiGuardValidationDriver::EndPlay(const EEndPlayReason::Type Reason)
{
    FScreenshotRequest::OnScreenshotRequestProcessed().Remove(ScreenshotHandle);
    if(Character.IsValid()&&Character->Combat) { Character->Combat->ReleaseAction(ESamuraiActionId::Block); Character->Combat->CancelCurrentAction(); }
    for(const auto& Victim : SyntheticTargets) if(Victim.IsValid()) Victim->Destroy();
    Super::EndPlay(Reason);
}
