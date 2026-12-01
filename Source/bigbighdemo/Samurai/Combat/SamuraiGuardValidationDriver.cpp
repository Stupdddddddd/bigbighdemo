#include "SamuraiGuardValidationDriver.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiCombatFeedbackComponent.h"
#include "SamuraiCombatAudioComponent.h"
#include "SamuraiCombatTags.h"
#include "SamuraiDamageEffect.h"
#include "SamuraiGameplayAbility.h"
#include "SamuraiTrainingTarget.h"
#include "SamuraiAirborneReactionComponent.h"
#include "SamuraiHitWindowNotifyState.h"
#include "../SamuraiCharacter.h"
#include "../SamuraiGameMode.h"
#include "../SamuraiAnimInstance.h"
#include "../SamuraiCameraComponent.h"
#include "../SamuraiMovementComponent.h"
#include "../SamuraiWeaponTraceComponent.h"
#include "AbilitySystemComponent.h"
#include "AudioDeviceHandle.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Slate/SceneViewport.h"

namespace SamuraiGuardValidation
{
    enum EStep { Warmup, FourDirections, Reaction, MissedWindow, Precision, CounterCameraInputLock, CounterCameraObstruction, SlamWhiff, SlamEdges, SlamCancel, SlamDeath, CounterMoveCancel, CounterAirCancel, CounterDescentCancel, BlockMoveCancel, OrdinarySkill, CancelHold, CameraWall, DeathHold, Complete };
    using EAction = ESamuraiActionId;
    using EPhase = ESamuraiActionPhase;
    static const TCHAR* Names[] = {TEXT("warmup"),TEXT("four_directions"),TEXT("reaction"),TEXT("missed_window"),TEXT("precision_counter"),TEXT("counter_camera_input_lock"),TEXT("counter_camera_obstruction"),TEXT("slam_whiff"),TEXT("synthetic_slam_edges"),TEXT("synthetic_slam_cancel"),TEXT("synthetic_slam_death"),TEXT("counter_move_cancel"),TEXT("counter_air_cancel"),TEXT("counter_descent_cancel"),TEXT("block_move_cancel"),TEXT("ordinary_f_skill"),TEXT("cancel_hold"),TEXT("camera_wall"),TEXT("death_hold"),TEXT("complete")};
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

bool ASamuraiGuardValidationDriver::CapturePIEViewport(APlayerController* PlayerController, const FString& Filename)
{
    FString RequestedCaptureMode;
    if(!IsInGameThread()||!FParse::Param(FCommandLine::Get(),TEXT("SamuraiGuardPIEValidate"))
        ||!FParse::Value(FCommandLine::Get(),TEXT("SamuraiGuardPIECapture="),RequestedCaptureMode)
        ||RequestedCaptureMode.IsEmpty()||RequestedCaptureMode.Equals(TEXT("None"),ESearchCase::IgnoreCase)
        ||!IsValid(PlayerController)||!PlayerController->IsLocalController()||Filename.IsEmpty()) return false;
    UWorld* CaptureWorld=PlayerController->GetWorld();
    if(!CaptureWorld||CaptureWorld->WorldType!=EWorldType::PIE) return false;
    UGameViewportClient* CaptureClient=CaptureWorld->GetGameViewport();
    FViewport* CaptureViewport=CaptureClient?CaptureClient->Viewport:nullptr;
    if(!CaptureViewport||CaptureClient->GetWorld()!=CaptureWorld) return false;
    const FIntPoint CaptureSize=CaptureViewport->GetSizeXY();
    if(CaptureSize.X<=0||CaptureSize.Y<=0) return false;
    TArray<FColor> Pixels;
    // Read the already-rendered game surface. Do not redraw, advance the world,
    // pause an action, or leave a global request an editor viewport can consume.
    if(!GetViewportScreenShot(CaptureViewport,Pixels,FIntRect(FIntPoint::ZeroValue,CaptureSize))
        ||Pixels.Num()!=static_cast<int64>(CaptureSize.X)*CaptureSize.Y) return false;
    for(FColor& Pixel:Pixels) Pixel.A=255;
    TArray64<uint8> Compressed;
    FImageUtils::PNGCompressImageArray(CaptureSize.X,CaptureSize.Y,TArrayView64<const FColor>(Pixels.GetData(),Pixels.Num()),Compressed);
    const bool bSaved=!Compressed.IsEmpty()&&FFileHelper::SaveArrayToFile(Compressed,*Filename);
    UE_LOG(LogTemp,Display,TEXT("Samurai PIE viewport readback: world=%s size=%dx%d saved=%d path=%s"),
        *CaptureWorld->GetName(),CaptureSize.X,CaptureSize.Y,bSaved,*Filename);
    return bSaved;
}

bool ASamuraiGuardValidationDriver::Connect()
{
    APlayerController* PC=GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Pawn=PC?Cast<ASamuraiCharacter>(PC->GetPawn()):nullptr;
    if (!Pawn || !Pawn->Combat || !Pawn->Combat->Config || !Pawn->AbilitySystem || !Pawn->GetMesh()->GetAnimInstance()) return false;
    Character=Pawn;
    bAudioPlaybackEnabled=!FParse::Param(FCommandLine::Get(),TEXT("NoSound"))&&GetWorld()->GetAudioDevice().IsValid();
    Events.Add(FString::Printf(TEXT("{\"audio_device_available\":%s,\"cut_playback_validation\":\"%s\"}"),
        bAudioPlaybackEnabled?TEXT("true"):TEXT("false"),
        bAudioPlaybackEnabled?TEXT("enabled"):TEXT("skipped: no audio device; actual play counts must remain zero")));
    if(!bAudioPlaybackEnabled) UE_LOG(LogTemp,Display,TEXT("Guard validation: skipping audible cut playback checks because no audio device is available; validating zero actual plays."));
    ArenaOrigin=GetActorLocation()+FVector(0.f,0.f,50.f);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Target=GetWorld()->SpawnActor<ASamuraiTrainingTarget>(ArenaOrigin+FVector(240.f,0.f,0.f),FRotator::ZeroRotator,Params);
    if (!Target.IsValid()) return false;
    // This driver deliberately kills and resets its subject between isolated
    // scenarios. The separate battle-result tests own defeat UI and restart.
    if(ASamuraiGameMode* Mode=GetWorld()->GetAuthGameMode<ASamuraiGameMode>())
    {
        bOriginalBattleResultsEnabled=Mode->bEnableBattleResults;
        Mode->bEnableBattleResults=false;
    }
    OriginalPawnCollisionResponse=Character->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn);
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
    if(Character->DeathMontage)
        Character->GetMesh()->GetAnimInstance()->Montage_Stop(0.f,Character->DeathMontage);
    Character->DeathMontage=nullptr;
    Character->bPlayingDeath=false;
    Character->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,OriginalPawnCollisionResponse);
    for(const auto& Victim : SyntheticTargets) if(Victim.IsValid()) Victim->Destroy();
    SyntheticTargets.Reset();
    Character->CustomTimeDilation=1.f;
    Target->CustomTimeDilation=1.f;
    Character->AbilitySystem->SetLooseGameplayTagCount(SamuraiTags::Dead,0);
    Character->AbilitySystem->SetLooseGameplayTagCount(SamuraiTags::Invulnerable,0);
    Character->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetHealthAttribute(),100.f);
    Character->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetEnergyAttribute(),0.f);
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
    BaselineGroundImpact=Target->AirborneReaction?Target->AirborneReaction->GroundImpactCount:0;
    BaselineGroundRebound=Target->AirborneReaction?Target->AirborneReaction->GroundReboundCount:0;
    if(const USamuraiCombatFeedbackComponent* Feedback=Character->FindComponentByClass<USamuraiCombatFeedbackComponent>())
    {
        BaselineImpactVisual=Feedback->ImpactCount; BaselineImpactSound=Feedback->ImpactSoundCount;
        BaselineTrailVisual=Feedback->TrailCount;
        BaselineGroundVisual=Feedback->GroundImpactCount; BaselineGroundSound=Feedback->GroundSoundCount;
    }
    BaselineHitSound=Character->CombatAudio?Character->CombatAudio->HitPlayCount:0;
    MaximumGroundReboundHeight=0.f; FirstGroundRealTime=-1.; MaximumActiveAudio=0;
    FirstCounterCameraRealTime=-1.;
    bFeedbackBeforeHitClean=true;
    ProtectionMask=AerialCameraSamples=0;
    HoldSamples=0;
    CameraInputSamples=CounterWallSamples=0;
    CameraLookDegrees=0.f;
    CameraInputFocus.Reset();
    bCameraInputsRejected=bCameraFocusUnchanged=bCameraShotMaintained=true;
    bCameraTailLocked=false;
    PreContactSourceTime=-1.f;
    PreContactPitch=PreContactLocalHeight=PreContactFOV=PreContactDistance=0.f;
    BaselineHeroBeat=Character->Combat->CounterHeroBeatCount;
    BaselineDescentBoost=Character->Combat->CounterDescentBoostCount;
    DescentBoostSamples=0;
    LaunchDiagnosticSamples=0;
    MaximumDescentBoostScale=1.f;
    MaximumRealDescentSpeed=FirstSlamDamage=0.f;
    FirstSlamSource=-1.f;
    CounterLastEnemyHealth=Target->GetHealth();
    CounterApexRealTime=CounterFirstSlamRealTime=CounterLastSampleRealTime=-1.;
    CounterLastPosition=Character->GetActorLocation();
    bDescentBoostSynchronized=bDescentBoostNeedsRealLaunch=true;
    bFirstSlamScanValid=bClockReleasedAtSlam=false;
    HeroBeatSamples=0;
    MinimumHeroBeatScale=1.f;
    HeroPlayerBaselineDilation=Character->CustomTimeDilation;
    HeroTargetBaselineDilation=Target->CustomTimeDilation;
    HeroWindowRealStart=HeroWindowRealEnd=-1.;
    bHeroBeatSynchronized=bHeroBeatNeedsRealLaunch=bHeroLowViewStable=true;
    MinimumCounterWallClearance=BIG_NUMBER;
    CameraCounterSerial=INDEX_NONE;
    bCounterWallPlaced=bCounterWallObstructed=false;
    bCounterWallSafe=true;
    BaselineHitStop=Character->Combat->SlamHitStopCount;
    BaselineSlamFeedback=Character->SamuraiCamera->SlamFeedbackCount;
    bObservedRealSlamStop=false;
    MinimumSlamPlayerDilation=MinimumSlamTargetDilation=1.f;
    MaximumSlamPushWeight=MaximumSlamPushDistance=0.f;
    MinimumLiftDutchRoll=MaximumLateDutchRoll=MaximumDutchRenderError=0.f;
    DutchLiftSamples=DutchLateSamples=0;
    bDutchRollFiniteBounded=true;
}

void ASamuraiGuardValidationDriver::EnterStep(int32 Next)
{
    using namespace SamuraiGuardValidation;
    ResetFixture();
    Step=Next; StepElapsed=0.f; Substep=0; StepRealStart=GetWorld()->GetRealTimeSeconds();
    // Counter contact uses the real pawn-blocking target. Other cases retain the
    // existing damage fixture's ignored pawn response (notably free F travel).
    Target->HitCapsule->SetCollisionResponseToChannel(ECC_Pawn,
        Step==Precision||Step==CounterMoveCancel||Step==CounterAirCancel||Step==CounterDescentCancel||Step==CounterCameraInputLock||Step==CounterCameraObstruction?ECR_Block:ECR_Ignore);
    Events.Add(FString::Printf(TEXT("{\"stage\":\"%s\",\"world_time\":%.5f,\"real_time\":%.5f}"),Names[Step],GetWorld()->GetTimeSeconds(),StepRealStart));
    UE_LOG(LogTemp,Display,TEXT("Samurai GUARD VALIDATE stage: %s"),Names[Step]);
    if (Step==Complete) return;
    if (Step==CounterCameraInputLock)
    {
        // Make an erroneously accepted Recenter observable: raw view yaw begins
        // off the character's forward axis before the cinematic takes control.
        Character->SamuraiCamera->AddLookInput(FVector2D(23.f,5.f));
    }
    if (Step==CounterAirCancel||Step==CounterDescentCancel)
    {
        // Exercise restoration to a pre-existing rate, not merely back to 1.
        Character->CustomTimeDilation=.7f;
        Target->CustomTimeDilation=.7f;
        HeroPlayerBaselineDilation=HeroTargetBaselineDilation=.7f;
    }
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
    USamuraiCombatFeedbackComponent* Feedback=Character->CombatFeedback;
    const USamuraiCombatAudioComponent* CombatAudio=Character->CombatAudio;
    UAnimInstance* Anim=Character->GetMesh()->GetAnimInstance();
    USamuraiGameplayAbility* Ability=Combat->GetActiveAbility();
    const EAction Action=Combat->GetCurrentAction();
    const EPhase Phase=Combat->GetCurrentPhase();
    const float MontagePosition=Ability?Ability->GetMontagePosition():-1.f;
    float SourcePosition=MontagePosition;
    if(Ability)
        if(const UAnimMontage* Montage=Ability->GetActionMontage())
            if(!Montage->SlotAnimTracks.IsEmpty())
                if(const FAnimSegment* Segment=Montage->SlotAnimTracks[0].AnimTrack.GetSegmentAtTime(SourcePosition))
                    SourcePosition=Segment->ConvertTrackPosToAnimPos(SourcePosition);
    const double RealNow=GetWorld()->GetRealTimeSeconds();
    const float Health=Character->CombatAttributes->GetHealth();
    const bool bCounterCameraScenario=Step==CounterCameraInputLock||Step==CounterCameraObstruction;
    const bool bSlamScenario=Step==SlamWhiff||Step==SlamEdges||Step==SlamCancel||Step==SlamDeath;
    FMinimalViewInfo View;
    Character->SamuraiCamera->GetCameraView(GetWorld()->GetDeltaSeconds(),View);
    // Inspect the actual output camera and the independent gameplay controller;
    // cinematic roll must never enter the movement/aim reference frame.
    const float ControlRoll=Character->GetController()?Character->GetController()->GetControlRotation().Roll:BIG_NUMBER;
    MaximumObservedControlRoll=FMath::Max(MaximumObservedControlRoll,FMath::Abs(ControlRoll));
    bControlRollAlwaysZero &= FMath::IsFinite(ControlRoll)&&FMath::Abs(ControlRoll)<.01f;
    const auto IsCameraLevel = [&](float Tolerance)
    {
        return FMath::IsFinite(View.Rotation.Roll)&&FMath::Abs(View.Rotation.Roll)<Tolerance
            &&FMath::IsFinite(Character->SamuraiCamera->AerialDutchRoll)
            &&FMath::Abs(Character->SamuraiCamera->AerialDutchRoll)<Tolerance&&FMath::Abs(ControlRoll)<.01f;
    };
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
            CounterExpectedDamage=CounterExpectedSlamDamage=0.f;
            if(Counter&&Counter->Montage.IsValid())
                for(const FAnimNotifyEvent& Event : Counter->Montage->Notifies)
                    if(const USamuraiHitWindowNotifyState* Window=Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass))
                        if(Window->HitGroup==FName(TEXT("Launch"))||Window->HitGroup==FName(TEXT("Slam")))
                        {
                            CounterExpectedDamage+=Counter->Damage*Window->DamageMultiplier;
                            if(Window->HitGroup==FName(TEXT("Slam"))) CounterExpectedSlamDamage=Counter->Damage*Window->DamageMultiplier;
                        }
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
            Check(Combat->RequestLightAttack() && Combat->GetBufferedAction()==EAction::Parry
                && Combat->GetCurrentAction()==EAction::Block && Combat->IsBlockRecoilActive(),
                TEXT("Held Block plus left-attack queues Parry and preserves the physical recoil"));
            Substep=2; HoldRealStart=RealNow;
        }
        else if(Substep==2&&RealNow-HoldRealStart>.15)
        {
            Check(Combat->GetCurrentAction()==EAction::Parry && !Combat->IsBlockRecoilActive()
                && (!Combat->GetGuardHitMontage()||!Anim->Montage_IsPlaying(Combat->GetGuardHitMontage())),
                TEXT("After recoil, buffered Parry takes over the low-priority guard reaction"));
            EnterStep(MissedWindow);
        }
        break;
    case MissedWindow:
        if(Substep==0&&Action==EAction::Block&&Phase==EPhase::Active)
        {
            // Precision now opens on input, before the animation's Active marker.
            // Let the actual defense permission expire before testing a miss.
            Combat->RequestLightAttack(); Substep=1;
        }
        else if(Substep==1&&Action==EAction::Parry&&!Combat->IsPrecisionInputWindowOpen())
        {
            SavedHealth=Health; ApplyIncoming(-10.f);
            Check(FMath::IsNearlyEqual(Character->CombatAttributes->GetHealth(),SavedHealth-10.f)&&Combat->PrecisionDefenseCount==BaselinePrecision,
                TEXT("An effective hit after the immediate precision input window expires damages health and does not precision-defend"));
            Substep=2;
        }
        else if(Substep==2&&Action==EAction::Parry&&Phase==EPhase::Recovery)
        {
            RecoveryStartedAt=GetWorld()->GetTimeSeconds();
            SavedHealth=Health; ApplyIncoming(-10.f);
            Check(FMath::IsNearlyEqual(Character->CombatAttributes->GetHealth(),SavedHealth-10.f)&&Combat->PrecisionDefenseCount==BaselinePrecision,
                TEXT("An effective hit after the precision window damages health and does not counter"));
            Substep=3;
        }
        else if(Substep==3&&Action==EAction::Block&&Phase==EPhase::Active)
        {
            Check(Combat->IsGuarding()&&Combat->IsActionHeld(EAction::Block),TEXT("A missed Parry returns to guard while right button remains held"));
            Check(GetWorld()->GetTimeSeconds()-RecoveryStartedAt <= Combat->Config->DefenseRecoveryCancelSeconds
                + GetWorld()->GetDeltaSeconds()*3.f + .05f,
                TEXT("Missed precision releases its tail promptly after the short recovery settle, without waiting for the whole montage"));
            Check(Combat->RequestLightAttack(),TEXT("Held guard can begin the next precision attempt"));
            BufferedParrySerial=Combat->ActionSerial;
            Substep=4;
        }
        else if(Substep==4&&Action==EAction::Parry&&Phase==EPhase::Recovery)
        {
            Check(Combat->RequestLightAttack() && (Combat->GetBufferedAction()==EAction::Parry
                || (Combat->ActionSerial>BufferedParrySerial && Combat->GetCurrentAction()==EAction::Parry)),
                TEXT("LMB during held-RMB precision recovery queues precision, never an unintended normal attack"));
            RecoveryStartedAt=GetWorld()->GetTimeSeconds();Substep=5;
        }
        else if(Substep==5&&Combat->ActionSerial>BufferedParrySerial)
        {
            Check(Action==EAction::Parry && GetWorld()->GetTimeSeconds()-RecoveryStartedAt
                <= Combat->Config->DefenseRecoveryCancelSeconds+GetWorld()->GetDeltaSeconds()*3.f+.02f,
                TEXT("Buffered repeat precision begins as soon as the short protected recovery expires"));
            EnterStep(Precision);
        }
        break;
    case Precision:
    case CounterCameraInputLock:
    case CounterCameraObstruction:
    case SlamWhiff:
    case SlamEdges:
    case SlamCancel:
    case SlamDeath:
    case CounterMoveCancel:
    case CounterAirCancel:
    case CounterDescentCancel:
    case CancelHold:
    case CameraWall:
    case DeathHold:
        if(Substep==0&&Action==EAction::Block&&Phase==EPhase::Active)
        {
            Combat->RequestLightAttack(); Substep=1;
        }
        else if(Substep==1&&Action==EAction::Parry&&Combat->IsPrecisionInputWindowOpen())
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
                TEXT("Effective external GAS damage inside the immediate input window triggers exactly one precision defense and prevents health loss"));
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
                if((Step==CounterMoveCancel||Step==CounterAirCancel||Step==CounterDescentCancel||bCounterCameraScenario||bSlamScenario)&&HoldSamples==1) Combat->ReleaseAction(EAction::Block);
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
                if(Step==CameraWall&&RealNow-HoldRealStart>=FMath::Min(.05f,Combat->Config->PrecisionHoldSeconds*.5f))
                {
                    Check(Character->SamuraiCamera->bCameraObstructed&&View.Location.X>ArenaOrigin.X-140.f,
                        TEXT("Precision close-up uses the final camera collision sweep and remains in front of the nearby wall"));
                    Check(FMath::IsFinite(View.FOV)&&View.FOV>=55.f&&View.FOV<=100.f&&IsCameraLevel(.01f),
                        TEXT("Close-up keeps a finite bounded FOV and level horizon"));
                    Combat->CancelCurrentAction(); EnterStep(DeathHold);
                }
            }
            else if((Step==Precision||Step==CounterMoveCancel||Step==CounterAirCancel||Step==CounterDescentCancel||bCounterCameraScenario||bSlamScenario)&&Action==EAction::Counter)
            {
                if(Step==Precision||Step==CounterMoveCancel)
                {
                    Check(HoldSamples>0&&bFreezeStable&&RealNow-HoldRealStart>=Combat->Config->PrecisionHoldSeconds-.03,
                        TEXT("Precision hold freezes the montage and capsule for its authored real-time duration"));
                    Check(RealNow-HoldRealStart<=Combat->Config->PrecisionHoldSeconds+.06f,
                        FString::Printf(TEXT("Precision close-up hands to Counter within configured hold plus 60ms (%.5fs)"),RealNow-HoldRealStart));
                    Check(Combat->IsCounterSkill()&&Combat->CounterSkillCount==BaselineCounter+1&&!Combat->IsActionHeld(EAction::Block),
                        TEXT("Confirmed precision automatically derives one separate aerial Counter after right-button release"));
                }
                if(Character->SamuraiCamera->AerialCounterWeight>0.f) FirstCounterCameraRealTime=RealNow;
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
                if(FirstCounterCameraRealTime<0.&&Character->SamuraiCamera->AerialCounterWeight>0.f) FirstCounterCameraRealTime=RealNow;
                if(Feedback&&Target->AirborneReaction)
                {
                    MaximumActiveAudio=FMath::Max(MaximumActiveAudio,Feedback->ActiveAudioCount);
                    if(Target->AirborneReaction->SlamCount==BaselineSlam)
                        bFeedbackBeforeHitClean &= Feedback->ImpactCount==BaselineImpactVisual&&Feedback->ImpactSoundCount==BaselineImpactSound
                            &&Feedback->TrailCount==BaselineTrailVisual&&!Feedback->bTrailVisible
                            &&Feedback->GroundImpactCount==BaselineGroundVisual&&Feedback->GroundSoundCount==BaselineGroundSound;
                    if(Target->AirborneReaction->GroundImpactCount>BaselineGroundImpact&&FirstGroundRealTime<0.)
                    {
                        FirstGroundRealTime=RealNow;
                        FirstGroundPosition=Target->GetActorLocation();
                        FirstGroundPosition.Z-=Target->AirborneReaction->ReboundPeakHeight;
                        GroundReboundDirection=(FirstGroundPosition-Character->GetActorLocation()).GetSafeNormal2D();
                    }
                    MaximumGroundReboundHeight=FMath::Max(MaximumGroundReboundHeight,Target->AirborneReaction->ReboundPeakHeight);
                }
                if(Combat->bCounterHeroBeatActive)
                {
                    ++HeroBeatSamples;
                    MinimumHeroBeatScale=FMath::Min(MinimumHeroBeatScale,Combat->CounterHeroBeatScale);
                    bHeroBeatNeedsRealLaunch &= Target->AirborneReaction&&Target->AirborneReaction->LaunchCount==BaselineLaunch+1;
                    bHeroBeatSynchronized &= FMath::IsNearlyEqual(Character->CustomTimeDilation/HeroPlayerBaselineDilation,Combat->CounterHeroBeatScale,.02f)
                        &&FMath::IsNearlyEqual(Target->CustomTimeDilation/HeroTargetBaselineDilation,Combat->CounterHeroBeatScale,.02f);
                }
                bObservedRealSlamStop |= Combat->IsSlamHitStopActive();
                MinimumSlamPlayerDilation=FMath::Min(MinimumSlamPlayerDilation,Character->CustomTimeDilation);
                MinimumSlamTargetDilation=FMath::Min(MinimumSlamTargetDilation,Target->CustomTimeDilation);
                MaximumSlamPushWeight=FMath::Max(MaximumSlamPushWeight,Character->SamuraiCamera->SlamPushInWeight);
                MaximumSlamPushDistance=FMath::Max(MaximumSlamPushDistance,Character->SamuraiCamera->SlamPushInEffectiveDistance);
                if(Action==EAction::Counter)
                {
                    const USamuraiCameraComponent* Camera=Character->SamuraiCamera;
                    const FVector ActualPosition=Character->GetActorLocation();
                    // Read-only post-pose diagnostics: retain the genuine blade
                    // geometry and every sampled opening-window frame. A small
                    // cap prevents a successful slow-motion beat flooding JSON.
                    if(SourcePosition>=.30f&&SourcePosition<=.62f&&LaunchDiagnosticSamples<12
                        &&Character->WeaponMesh&&Character->WeaponTrace)
                    {
                        ++LaunchDiagnosticSamples;
                        const auto JsonVector=[](const FVector& V)
                        {
                            return FString::Printf(TEXT("[%.4f,%.4f,%.4f]"),V.X,V.Y,V.Z);
                        };
                        const FTransform BladeTransform=Character->WeaponMesh->GetComponentTransform();
                        const USamuraiWeaponTraceComponent* Trace=Character->WeaponTrace;
                        const UCharacterMovementComponent* Movement=Character->GetCharacterMovement();
                        Events.Add(FString::Printf(TEXT("{\"diagnostic\":\"launch_window_pose\",\"sample\":%d,\"real_time\":%.6f,\"world_dt\":%.6f,\"source\":%.6f,\"montage_position\":%.6f,\"actor_xyz\":%s,\"actor_yaw\":%.4f,\"actor_velocity\":%s,\"target_xyz\":%s,\"target_yaw\":%.4f,\"target_capsule_xyz\":%s,\"target_capsule_radius\":%.4f,\"target_capsule_half_height\":%.4f,\"blade_base_xyz\":%s,\"blade_tip_xyz\":%s,\"katana_r_xyz\":%s,\"scanning\":%s,\"trace_active\":%s,\"hit_group\":\"%s\",\"swing_id\":%d,\"unique_hit_count\":%d,\"last_sweep_count\":%d,\"phase\":%d,\"movement_mode\":%d,\"owner_dilation\":%.5f,\"target_dilation\":%.5f,\"target_health\":%.4f,\"launch_count\":%d}"),
                            LaunchDiagnosticSamples,RealNow,GetWorld()->GetDeltaSeconds(),SourcePosition,MontagePosition,
                            *JsonVector(ActualPosition),Character->GetActorRotation().Yaw,*JsonVector(Movement->Velocity),
                            *JsonVector(Target->GetActorLocation()),Target->GetActorRotation().Yaw,*JsonVector(Target->HitCapsule->GetComponentLocation()),
                            Target->HitCapsule->GetScaledCapsuleRadius(),Target->HitCapsule->GetScaledCapsuleHalfHeight(),
                            *JsonVector(BladeTransform.TransformPosition(FVector(0.f,5.f,0.f))),
                            *JsonVector(BladeTransform.TransformPosition(FVector(0.f,96.f,0.f))),
                            *JsonVector(Character->GetMesh()->GetSocketLocation(TEXT("katana_r"))),
                            Combat->IsWeaponScanning()?TEXT("true"):TEXT("false"),Trace->IsSwingActive()?TEXT("true"):TEXT("false"),
                            *Combat->GetActiveHitGroup().ToString(),Trace->CurrentSwingId,Trace->UniqueHitCount,Trace->LastSweepCount,
                            static_cast<int32>(Phase),static_cast<int32>(Movement->MovementMode.GetValue()),
                            Character->CustomTimeDilation,Target->CustomTimeDilation,Target->GetHealth(),
                            Target->AirborneReaction?Target->AirborneReaction->LaunchCount:0));
                    }
                    if(CounterFirstSlamRealTime<0.)
                    {
                        if(ActualPosition.Z-StartLocation.Z>=MaximumCounterHeight) CounterApexRealTime=RealNow;
                        const double SampleDt=RealNow-CounterLastSampleRealTime;
                        if(CounterLastSampleRealTime>=0.&&SampleDt>=.008&&SampleDt<=.06)
                            MaximumRealDescentSpeed=FMath::Max(MaximumRealDescentSpeed,static_cast<float>((CounterLastPosition.Z-ActualPosition.Z)/SampleDt));
                        if(Target->AirborneReaction&&Target->AirborneReaction->SlamCount>BaselineSlam)
                        {
                            CounterFirstSlamRealTime=RealNow;
                            FirstSlamSource=SourcePosition;
                            FirstSlamDamage=CounterLastEnemyHealth-Target->GetHealth();
                            bFirstSlamScanValid=Combat->IsWeaponScanning()&&Combat->GetActiveHitGroup()==FName(TEXT("Slam"));
                            bClockReleasedAtSlam=!Combat->IsCounterHeroBeatActive()&&!Combat->IsCounterDescentBoostActive()
                                &&FMath::IsNearlyEqual(Combat->CounterHeroBeatScale,1.f)&&FMath::IsNearlyEqual(Combat->CounterDescentBoostScale,1.f);
                        }
                    }
                    CounterLastSampleRealTime=RealNow;
                    CounterLastPosition=ActualPosition;
                    CounterLastEnemyHealth=Target->GetHealth();
                    if(Combat->IsCounterDescentBoostActive())
                    {
                        ++DescentBoostSamples;
                        MaximumDescentBoostScale=FMath::Max(MaximumDescentBoostScale,Combat->CounterDescentBoostScale);
                        bDescentBoostNeedsRealLaunch &= Target->AirborneReaction&&Target->AirborneReaction->LaunchCount==BaselineLaunch+1;
                        bDescentBoostSynchronized &= !Combat->IsCounterHeroBeatActive()
                            &&FMath::IsNearlyEqual(Character->CustomTimeDilation/HeroPlayerBaselineDilation,Combat->CounterDescentBoostScale,.02f)
                            &&FMath::IsNearlyEqual(Target->CustomTimeDilation/HeroTargetBaselineDilation,Combat->CounterDescentBoostScale,.02f);
                    }
                    if(SourcePosition>=1.12f&&SourcePosition<1.19f&&Target->AirborneReaction
                        &&Target->AirborneReaction->LaunchCount>BaselineLaunch&&Target->AirborneReaction->SlamCount==BaselineSlam)
                    {
                        // The final rendered view must arrive before the contact;
                        // a requested crane/dive weight is not proof of framing.
                        PreContactSourceTime=SourcePosition;
                        PreContactPitch=static_cast<float>(View.Rotation.Pitch);
                        PreContactLocalHeight=static_cast<float>(View.Location.Z-Character->GetActorLocation().Z);
                        PreContactFOV=View.FOV;
                        PreContactDistance=static_cast<float>(FVector::Distance(View.Location,Character->GetActorLocation()));
                    }
                    if(Camera->AerialTimelineTime>=.44f&&Camera->AerialTimelineTime<=.72f)
                    {
                        if(HeroWindowRealStart<0.) HeroWindowRealStart=RealNow;
                        HeroWindowRealEnd=RealNow;
                        bHeroLowViewStable &= Camera->AerialShotBlend>.75f&&Camera->AerialLiftWeight>.65f&&View.Rotation.Pitch>3.f;
                    }
                    bDutchRollFiniteBounded &= FMath::IsFinite(View.Rotation.Roll)&&FMath::Abs(View.Rotation.Roll)<=12.f
                        &&FMath::IsFinite(Camera->AerialDutchRoll)&&FMath::Abs(Camera->AerialDutchRoll)<=12.f;
                    MaximumDutchRenderError=FMath::Max(MaximumDutchRenderError,
                        static_cast<float>(FMath::Abs(FMath::FindDeltaAngleDegrees(Camera->AerialDutchRoll,View.Rotation.Roll))));
                    if(Camera->AerialTimelineTime>=.22f&&Camera->AerialTimelineTime<=.60f&&Camera->AerialShotBlend>.65f)
                    {
                        ++DutchLiftSamples;
                        MinimumLiftDutchRoll=FMath::Min(MinimumLiftDutchRoll,static_cast<float>(View.Rotation.Roll));
                    }
                    if(Camera->AerialTimelineTime>=1.05f||Phase==EPhase::Recovery||Combat->GetActiveHitGroup()==FName(TEXT("Slam")))
                    {
                        ++DutchLateSamples;
                        MaximumLateDutchRoll=FMath::Max(MaximumLateDutchRoll,FMath::Abs(static_cast<float>(View.Rotation.Roll)));
                    }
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
                            // Full rendered orientation includes Dutch roll; do
                            // not flatten Roll when checking the real frustum.
                            const FVector Local=View.Rotation.UnrotateVector(Point-View.Location);
                            bAerialCameraStable &= Local.X>1.f&&FMath::Abs(Local.Y)<Local.X*Horizontal&&FMath::Abs(Local.Z)<Local.X*Vertical;
                        }
                        bAerialCameraStable &= FMath::IsFinite(View.FOV)&&View.FOV>=55.f&&View.FOV<=110.f&&FMath::Abs(View.Rotation.Roll)<=12.f;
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
                    Check(CounterApexRealTime>=0.&&CounterFirstSlamRealTime>CounterApexRealTime&&CounterFirstSlamRealTime-CounterApexRealTime<=.34
                        &&FMath::IsNearlyEqual(FirstSlamDamage,CounterExpectedSlamDamage,.1f),
                        FString::Printf(TEXT("Real capsule apex reaches the first full damaging Slam within 0.34 seconds (%.5fs, damage %.2f)"),
                            CounterFirstSlamRealTime-CounterApexRealTime,FirstSlamDamage));
                    Check(DescentBoostSamples>=3&&MaximumDescentBoostScale>1.5f&&MaximumDescentBoostScale<=1.901f
                        &&bDescentBoostNeedsRealLaunch&&bDescentBoostSynchronized&&Combat->CounterDescentBoostCount==BaselineDescentBoost+1,
                        TEXT("One actual launch earns one synchronized descent boost on both real actor baselines"));
                    Check(bFirstSlamScanValid&&bClockReleasedAtSlam&&FirstSlamSource>=1.19f,
                        TEXT("The first real Slam damage comes from its weapon scan after hero and descent clock multipliers have both cleared"));
                    Check(!Combat->IsCounterDescentBoostActive()&&FMath::IsNearlyEqual(Combat->CounterDescentBoostScale,1.f)
                        &&FMath::IsNearlyEqual(Character->CustomTimeDilation,HeroPlayerBaselineDilation)
                        &&FMath::IsNearlyEqual(Target->CustomTimeDilation,HeroTargetBaselineDilation),
                        TEXT("Completed descent acceleration leaves no owner or victim time-scale residue"));
                    Events.Add(FString::Printf(TEXT("{\"descent_boost_samples\":%d,\"descent_boost_count\":%d,\"maximum_descent_scale\":%.5f,\"apex_to_first_slam_seconds\":%.5f,\"maximum_real_downward_speed_cm_s\":%.3f,\"first_slam_source\":%.5f,\"first_slam_damage\":%.3f,\"first_slam_scan_valid\":%s,\"clock_released_at_slam\":%s}"),
                        DescentBoostSamples,Combat->CounterDescentBoostCount-BaselineDescentBoost,MaximumDescentBoostScale,
                        CounterFirstSlamRealTime-CounterApexRealTime,MaximumRealDescentSpeed,FirstSlamSource,FirstSlamDamage,
                        bFirstSlamScanValid?TEXT("true"):TEXT("false"),bClockReleasedAtSlam?TEXT("true"):TEXT("false")));
                    Check(Target->AirborneReaction&&!Target->AirborneReaction->IsAirborne()&&FMath::Abs(Target->GetActorLocation().Z-ArenaOrigin.Z)<10.f,
                        TEXT("The swept airborne target returns to the ground after the slam"));
                    Check(Feedback&&Feedback->bFeedbackAssetsReady&&bFeedbackBeforeHitClean
                        &&Feedback->TrailCount==BaselineTrailVisual+1
                        &&Feedback->ImpactCount==BaselineImpactVisual+1&&Feedback->ImpactSoundCount==BaselineImpactSound
                        &&CombatAudio&&CombatAudio->HitPlayCount==BaselineHitSound+(bAudioPlaybackEnabled?2:0),
                        TEXT("Real Launch and Slam each play one cut when audio is enabled (zero plays without a device); only Slam adds visual feedback, without the old metallic cue"));
                    Check(Feedback&&Target->AirborneReaction&&FirstGroundRealTime>CounterFirstSlamRealTime
                        &&FMath::Abs(FirstGroundPosition.Z-ArenaOrigin.Z)<8.f
                        &&Target->AirborneReaction->GroundImpactCount==BaselineGroundImpact+1&&Target->AirborneReaction->GroundReboundCount==BaselineGroundRebound+1
                        &&Feedback->GroundImpactCount==BaselineGroundVisual+1&&Feedback->GroundSoundCount==BaselineGroundSound+1,
                        TEXT("One later real floor contact starts one ground effect, one ground-sound request and one physical rebound"));
                    const float ReboundBackward=FVector::DotProduct(Target->GetActorLocation()-FirstGroundPosition,GroundReboundDirection);
                    Check(Target->AirborneReaction&&MaximumGroundReboundHeight>=Target->AirborneReaction->GroundReboundHeight*.65f
                        &&MaximumGroundReboundHeight<=Target->AirborneReaction->GroundReboundHeight+3.f
                        &&ReboundBackward>Target->AirborneReaction->GroundReboundDistance*.6f&&MaximumActiveAudio<=2,
                        FString::Printf(TEXT("Ground rebound physically rises and retreats without stacked primary sounds (height %.3fcm, backward %.3fcm, peak audio %d)"),
                            MaximumGroundReboundHeight,ReboundBackward,MaximumActiveAudio));
                    Events.Add(FString::Printf(TEXT("{\"first_ground_real_time\":%.5f,\"ground_after_slam_seconds\":%.5f,\"rebound_height_cm\":%.3f,\"rebound_backward_cm\":%.3f,\"maximum_active_audio\":%d}"),
                        FirstGroundRealTime,FirstGroundRealTime-CounterFirstSlamRealTime,MaximumGroundReboundHeight,ReboundBackward,MaximumActiveAudio));
                    Check(ProtectionMask==3&&AerialCameraSamples>0&&bAerialCameraStable,TEXT("Protected Counter phases are exercised and airborne camera keeps both actor centres framed with bounded FOV"));
                    Check(PreContactSourceTime>=1.12f&&PreContactPitch>=-20.f&&PreContactPitch<=-7.f&&PreContactLocalHeight>80.f,
                        FString::Printf(TEXT("Stable shallow downward camera arrives before source 1.19 and the real Slam hit (source %.4f pitch %.2f height %.2fcm)"),
                            PreContactSourceTime,PreContactPitch,PreContactLocalHeight));
                    Events.Add(FString::Printf(TEXT("{\"precontact_source\":%.5f,\"precontact_pitch\":%.4f,\"precontact_player_relative_height_cm\":%.3f,\"precontact_fov\":%.3f,\"precontact_player_centre_distance_cm\":%.3f}"),
                        PreContactSourceTime,PreContactPitch,PreContactLocalHeight,PreContactFOV,PreContactDistance));
                    Check(DutchLiftSamples>0&&MinimumLiftDutchRoll<-3.f&&bDutchRollFiniteBounded&&MaximumDutchRenderError<.05f,
                        TEXT("The rendered uppercut visibly enters the intended negative Dutch angle, stays within 12 degrees and matches camera diagnostics"));
                    Check(DutchLateSamples>0&&MaximumLateDutchRoll<1.f,
                        TEXT("Dutch roll returns below one degree before the late descent, Slam window and Recovery"));
                    Events.Add(FString::Printf(TEXT("{\"dutch_lift_samples\":%d,\"minimum_lift_roll\":%.4f,\"dutch_late_samples\":%d,\"maximum_late_roll\":%.4f,\"maximum_render_diagnostic_error\":%.4f}"),
                        DutchLiftSamples,MinimumLiftDutchRoll,DutchLateSamples,MaximumLateDutchRoll,MaximumDutchRenderError));
                    Check(Combat->CounterSkillCount==BaselineCounter+1&&!Combat->IsPrecisionDefenseHolding(),TEXT("Counter completes once without leaving a precision hold"));
                    Check(FirstCounterCameraRealTime>=0.&&FirstCounterCameraRealTime-HoldRealStart<=Combat->Config->PrecisionHoldSeconds+.06f,
                        FString::Printf(TEXT("Counter camera begins within configured hold plus 60ms (%.5fs)"),FirstCounterCameraRealTime-HoldRealStart));
                    Check(HeroBeatSamples>=3&&bHeroBeatNeedsRealLaunch&&bHeroBeatSynchronized&&MinimumHeroBeatScale>=.43f&&MinimumHeroBeatScale<.6f
                        &&Combat->CounterHeroBeatCount==BaselineHeroBeat+1,
                        TEXT("One genuine launch starts one synchronized owner/victim hero beat without synthetic contacts"));
                    Check(HeroWindowRealStart>=0.&&HeroWindowRealEnd-HeroWindowRealStart>=.48&&bHeroLowViewStable,
                        FString::Printf(TEXT("Source 0.44-0.72 holds the real low upward view for at least 0.48 seconds (observed %.4fs)"),HeroWindowRealEnd-HeroWindowRealStart));
                    Check(!Combat->bCounterHeroBeatActive&&FMath::IsNearlyEqual(Combat->CounterHeroBeatScale,1.f)
                        &&FMath::IsNearlyEqual(Character->CustomTimeDilation,HeroPlayerBaselineDilation)
                        &&FMath::IsNearlyEqual(Target->CustomTimeDilation,HeroTargetBaselineDilation),
                        TEXT("Completed hero beat releases both actor time scales to their original baselines"));
                    Events.Add(FString::Printf(TEXT("{\"hero_beat_samples\":%d,\"hero_beat_count\":%d,\"minimum_hero_scale\":%.5f,\"hero_low_view_real_seconds\":%.5f}"),
                        HeroBeatSamples,Combat->CounterHeroBeatCount-BaselineHeroBeat,MinimumHeroBeatScale,HeroWindowRealEnd-HeroWindowRealStart));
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
            else if(Step==CounterCameraInputLock)
            {
                USamuraiCameraComponent* Camera=Character->SamuraiCamera;
                if(Camera->IsAerialCameraInputLocked())
                {
                    if(CameraInputSamples==0)
                    {
                        if(Camera->AerialShotBlend<.65f) break;
                        CameraInputStartedAt=RealNow;
                        CameraInputStartYaw=Camera->GetViewYaw();
                        CameraInputFocus=Camera->GetFocusTarget();
                        CameraCounterSerial=Combat->ActionSerial;
                    }
                    // Authored render yaw/position keep moving. Only the input
                    // baseline and player-selected focus must remain untouched.
                    const float BeforeYaw=Camera->GetViewYaw();
                    const float LookDegrees=120.f*GetWorld()->GetDeltaSeconds();
                    Camera->AddLookInput(FVector2D(LookDegrees,.25f*LookDegrees));
                    bCameraInputsRejected &= FMath::Abs(FMath::FindDeltaAngleDegrees(BeforeYaw,Camera->GetViewYaw()))<.01f
                        &&FMath::Abs(FMath::FindDeltaAngleDegrees(CameraInputStartYaw,Camera->GetViewYaw()))<.01f;
                    Camera->Recenter();
                    Camera->ToggleFocus();
                    bCameraFocusUnchanged &= Camera->GetFocusTarget()==CameraInputFocus.Get();
                    Camera->CycleFocus(1.f);
                    bCameraFocusUnchanged &= Camera->GetFocusTarget()==CameraInputFocus.Get();
                    Camera->CycleFocus(-1.f);
                    bCameraFocusUnchanged &= Camera->GetFocusTarget()==CameraInputFocus.Get();
                    if(Action==EAction::Counter&&Phase==EPhase::Active)
                        bCameraShotMaintained &= Camera->AerialShotBlend>.65f&&Combat->ActionSerial==CameraCounterSerial;
                    bCameraTailLocked |= Action==EAction::Counter&&Phase==EPhase::Recovery
                        &&Camera->CombatCameraMode==ESamuraiCombatCameraMode::None&&Camera->AerialCounterWeight>0.f;
                    CameraLookDegrees+=LookDegrees;
                    ++CameraInputSamples;
                }
                else if(CameraInputSamples>0)
                {
                    Check(CameraInputSamples>=6&&CameraLookDegrees>60.f&&bCameraInputsRejected&&bCameraFocusUnchanged,
                        TEXT("Continuous look, recenter, focus toggle and both focus cycles are rejected throughout the earned camera shot"));
                    Check(bCameraShotMaintained&&bCameraTailLocked&&Combat->CounterSkillCount==BaselineCounter+1,
                        TEXT("Camera exclusivity preserves Counter Windup/Active and continues through the blend-out tail inside Recovery"));
                    Check(Action==EAction::Counter&&Phase==EPhase::Recovery&&SourcePosition>0.f&&SourcePosition<=2.05f,
                        FString::Printf(TEXT("Camera lock clears inside Counter Recovery by source 2.05s (observed %.4fs)"),SourcePosition));
                    Check(Target->AirborneReaction&&Target->AirborneReaction->LaunchCount==BaselineLaunch+1
                        &&Target->AirborneReaction->SlamCount==BaselineSlam+1&&FMath::IsNearlyEqual(EnemyHealthBefore-Target->GetHealth(),CounterExpectedDamage,.1f),
                        TEXT("Rejected camera input does not alter real launch/slam contacts or their damage budget"));
                    const float BeforeYaw=Camera->GetViewYaw();
                    Camera->AddLookInput(FVector2D(7.f,0.f));
                    const float AcceptedDelta=FMath::FindDeltaAngleDegrees(BeforeYaw,Camera->GetViewYaw());
                    Check(FMath::IsNearlyEqual(AcceptedDelta,7.f,.02f),
                        TEXT("A fresh look input is accepted immediately after the camera lock clears without replaying discarded input"));
                    CameraInputStartYaw=Camera->GetViewYaw();
                    Events.Add(FString::Printf(TEXT("{\"counter_camera_input_samples\":%d,\"discarded_look_degrees\":%.3f,\"locked_real_seconds\":%.5f,\"fresh_look_degrees\":%.4f,\"tail_lock_seen\":%s,\"recovery_camera_release_source\":%.5f}"),
                        CameraInputSamples,CameraLookDegrees,RealNow-CameraInputStartedAt,AcceptedDelta,bCameraTailLocked?TEXT("true"):TEXT("false"),SourcePosition));
                    CounterRealStart=RealNow; Substep=4;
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
                    Check(Combat->CounterHeroBeatCount==BaselineHeroBeat&&!Combat->bCounterHeroBeatActive
                        &&Combat->CounterDescentBoostCount==BaselineDescentBoost&&!Combat->IsCounterDescentBoostActive()
                        &&FMath::IsNearlyEqual(Character->CustomTimeDilation,HeroPlayerBaselineDilation),
                        TEXT("A Counter without a real launch hit never starts hero slowdown or descent acceleration"));
                    Check(Feedback&&Feedback->ImpactCount==BaselineImpactVisual&&Feedback->ImpactSoundCount==BaselineImpactSound
                        &&CombatAudio&&CombatAudio->HitPlayCount==BaselineHitSound
                        &&Feedback->TrailCount==BaselineTrailVisual&&!Feedback->bTrailVisible
                        &&Feedback->GroundImpactCount==BaselineGroundVisual&&Feedback->GroundSoundCount==BaselineGroundSound
                        &&Target->AirborneReaction->GroundImpactCount==BaselineGroundImpact,
                        TEXT("A complete real whiff has no impact/ground visual or audio cue and no enemy ground rebound"));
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
                        &&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback&&!Combat->IsSlamHitStopActive()
                        &&Feedback&&Feedback->ImpactCount==BaselineImpactVisual&&Feedback->ImpactSoundCount==BaselineImpactSound
                        &&CombatAudio&&CombatAudio->HitPlayCount==BaselineHitSound
                        &&Feedback->TrailCount==BaselineTrailVisual&&!Feedback->bTrailVisible
                        &&Feedback->GroundImpactCount==BaselineGroundVisual&&Feedback->GroundSoundCount==BaselineGroundSound,
                        TEXT("Synthetic immune and zero-damage Slam contacts do not trigger impact presentation"));
                    EmitSyntheticSlamHit(Lethal);
                    Check(Lethal->bIsDead&&!Lethal->AirborneReaction&&Combat->IsSlamHitStopActive()
                        &&Combat->SlamHitStopCount==BaselineHitStop+1&&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback+1
                        &&CombatAudio&&CombatAudio->HitPlayCount==BaselineHitSound+(bAudioPlaybackEnabled?1:0),
                        TEXT("Synthetic lethal Slam confirms damage and feedback, with one cut when audio is enabled or zero plays without a device"));
                    EmitSyntheticSlamHit(Living);
                    const float LivingHealth=Living->GetHealth();
                    EmitSyntheticSlamHit(Living);
                    Check(LivingHealth<10000.f&&Living->GetHealth()==LivingHealth&&Combat->SlamHitStopCount==BaselineHitStop+1
                        &&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback+1
                        &&Feedback&&Feedback->ImpactSoundCount==BaselineImpactSound&&Feedback->ActiveAudioCount<=2
                        &&CombatAudio&&CombatAudio->HitPlayCount==BaselineHitSound+(bAudioPlaybackEnabled?2:0),
                        TEXT("Synthetic Slam plays one cut per damaged victim when audio is enabled; duplicate contact and disabled audio add no plays, and the old metallic cue remains silent"));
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
                        &&FMath::IsNearlyEqual(Living->CustomTimeDilation,.6f)&&Combat->GetCurrentAction()==EAction::None
                        &&(Step!=SlamDeath||!Character->SamuraiCamera->IsAerialCameraInputLocked()),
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
            else if(Step==CounterAirCancel||Step==CounterDescentCancel)
            {
                if(Action==EAction::Counter&&Character->GetActorLocation().Z-StartLocation.Z>120.f
                    &&Target->AirborneReaction&&Target->AirborneReaction->LaunchCount==BaselineLaunch+1
                    &&(Step==CounterAirCancel||(Combat->IsCounterDescentBoostActive()&&Combat->CounterDescentBoostScale>1.2f&&SourcePosition>=.86f)))
                {
                    USamuraiMovementComponent* Movement=Cast<USamuraiMovementComponent>(Character->GetCharacterMovement());
                    Check(Movement&&Movement->IsAerialRootMotionActive()&&Movement->MovementMode==MOVE_Flying,
                        TEXT("External-cancel case reaches real airborne Counter flight after a physical launch hit"));
                    if(Step==CounterAirCancel)
                        Check(Combat->bCounterHeroBeatActive&&Combat->CounterHeroBeatCount==BaselineHeroBeat+1
                            &&Character->CustomTimeDilation<HeroPlayerBaselineDilation&&Target->CustomTimeDilation<HeroTargetBaselineDilation,
                            TEXT("Airborne cancellation exercises the actual hero beat on actors with pre-existing non-unit time scales"));
                    else
                        Check(!Combat->IsCounterHeroBeatActive()&&Combat->CounterDescentBoostCount==BaselineDescentBoost+1
                            &&Character->CustomTimeDilation>HeroPlayerBaselineDilation&&Target->CustomTimeDilation>HeroTargetBaselineDilation,
                            TEXT("Descent cancellation exercises the actual earned acceleration on actors whose original time scales are 0.7"));
                    Events.Add(FString::Printf(TEXT("{\"air_cancel_player_height_cm\":%.3f,\"air_cancel_target_height_cm\":%.3f,\"launch_count\":%d}"),
                        Character->GetActorLocation().Z-StartLocation.Z,Target->GetActorLocation().Z-ArenaOrigin.Z,Target->AirborneReaction->LaunchCount-BaselineLaunch));
                    Combat->CancelCurrentAction();
                    Check(!Combat->bCounterHeroBeatActive&&FMath::IsNearlyEqual(Combat->CounterHeroBeatScale,1.f)
                        &&!Combat->IsCounterDescentBoostActive()&&FMath::IsNearlyEqual(Combat->CounterDescentBoostScale,1.f)
                        &&FMath::IsNearlyEqual(Character->CustomTimeDilation,HeroPlayerBaselineDilation)
                        &&FMath::IsNearlyEqual(Target->CustomTimeDilation,HeroTargetBaselineDilation),
                        TEXT("System cancellation immediately releases the shared action clock back to both original non-unit baselines"));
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
                Check(!Character->SamuraiCamera->IsCombatPresentationActive()&&IsCameraLevel(.05f),TEXT("Cancelled/dead precision state clears combat camera presentation and stays level"));
                EnterStep(Step==CancelHold?CameraWall:Complete);
            }
        }
        else if(Substep==4&&Step==CounterCameraInputLock&&RealNow-CounterRealStart>.25)
        {
            Check(!Character->SamuraiCamera->IsAerialCameraInputLocked()
                &&FMath::Abs(FMath::FindDeltaAngleDegrees(CameraInputStartYaw,Character->SamuraiCamera->GetViewYaw()))<.05f&&IsCameraLevel(.05f),
                TEXT("After look release the camera remains stable and level with no queued look or recenter request"));
            Check(Action==EAction::Counter&&Phase==EPhase::Recovery,
                TEXT("Fresh camera look and its no-queue settling interval complete while the Counter is still in Recovery"));
            Character->SetMovementInput(FVector2D(0.f,-1.f));
            RecoveryStartedAt=GetWorld()->GetTimeSeconds(); Substep=5;
        }
        else if(Substep==5&&Step==CounterCameraInputLock&&Action==EAction::Move)
        {
            Check(GetWorld()->GetTimeSeconds()-RecoveryStartedAt<=GetWorld()->GetDeltaSeconds()*2.5f+.02f
                &&!Character->SamuraiCamera->IsAerialCameraInputLocked()&&Character->GetCharacterMovement()->IsMovingOnGround(),
                TEXT("After camera control returns, retreat input still cancels Counter Recovery promptly without restoring the shot"));
            EnterStep(CounterCameraObstruction);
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
            CounterRealStart=RealNow; Substep=6;
        }
        else if(Substep==6&&Step==CounterMoveCancel&&Target->AirborneReaction
            &&(!Target->AirborneReaction->IsAirborne()||RealNow-CounterRealStart>2.))
        {
            Check(!Target->AirborneReaction->IsAirborne()&&Target->AirborneReaction->SlamCount==BaselineSlam+1
                &&Target->AirborneReaction->GroundImpactCount==BaselineGroundImpact+1
                &&Target->AirborneReaction->GroundReboundCount==BaselineGroundRebound+1
                &&Target->AirborneReaction->ReboundPeakHeight>=Target->AirborneReaction->GroundReboundHeight*.65f
                &&Feedback&&Feedback->GroundImpactCount==BaselineGroundVisual+1&&Feedback->GroundSoundCount==BaselineGroundSound+1,
                TEXT("Movement cancel in Recovery preserves the already-damaging Slam until its one real floor impact, rebound and ground feedback finish"));
            EnterStep(CounterAirCancel);
        }
        else if(Substep==4&&(Step==CounterAirCancel||Step==CounterDescentCancel)&&RealNow-CounterRealStart>2.)
        {
            Check(Character->GetCharacterMovement()->IsMovingOnGround()&&FMath::Abs(Character->GetActorLocation().Z-StartLocation.Z)<8.f
                &&!Character->IsPlayingRootMotion()&&!Character->GetCharacterMovement()->CurrentRootMotion.HasActiveRootMotionSources()
                &&Target->AirborneReaction&&!Target->AirborneReaction->IsAirborne()&&FMath::Abs(Target->GetActorLocation().Z-ArenaOrigin.Z)<10.f,
                TEXT("After system cancellation both actor capsules physically land without stale root motion or suspended victims"));
            Check(!Combat->IsPrecisionDefenseHolding()&&!Combat->IsWeaponScanning()&&!Character->SamuraiCamera->IsCombatPresentationActive()
                &&Combat->CounterSkillCount==BaselineCounter+1&&Target->AirborneReaction->SlamCount==BaselineSlam&&IsCameraLevel(.05f)
                &&Target->AirborneReaction->GroundImpactCount==BaselineGroundImpact&&Target->AirborneReaction->GroundReboundCount==BaselineGroundRebound
                &&Feedback&&Feedback->GroundImpactCount==BaselineGroundVisual&&Feedback->GroundSoundCount==BaselineGroundSound,
                TEXT("Cancelled aerial Counter leaves no camera/scan state, residual Dutch roll, second derivation or delayed slam"));
            EnterStep(Step==CounterAirCancel?CounterDescentCancel:BlockMoveCancel);
        }
        else if(Substep==4&&Step==Precision&&RealNow-CounterRealStart>Character->SamuraiCamera->CombatPresentationOutHalfLife*12.f+.1f)
        {
            Check(!Character->SamuraiCamera->IsCombatPresentationActive()&&Character->SamuraiCamera->AerialCounterWeight<.03f&&IsCameraLevel(.05f),
                TEXT("Finished counter returns smoothly to normal level camera composition"));
            Check(Character->SamuraiCamera->SlamPushInWeight<.001f&&FMath::Abs(Character->SamuraiCamera->SlamPushInEffectiveDistance)<.01f,
                TEXT("Completed Slam push-in returns fully to its underlying camera composition"));
            EnterStep(CounterCameraInputLock);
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
                &&Combat->SlamHitStopCount==BaselineHitStop+1&&Character->SamuraiCamera->SlamFeedbackCount==BaselineSlamFeedback+1&&IsCameraLevel(.05f),
                TEXT("Cancelled or dead Slam presentation settles level without residual Dutch roll or a delayed second impact"));
            EnterStep(Step==SlamCancel?SlamDeath:CounterMoveCancel);
        }
        break;
    case BlockMoveCancel:
        // This case verifies ordinary recovery cancellation. The independent
        // enemy suite covers release/repress inside the new short stance guard.
        if(Substep==0&&Action==EAction::Block&&Phase==EPhase::Active&&!Combat->IsGuardActionProtected())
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
                && FVector::Dist2D(StartLocation,Character->GetActorLocation())>450.f&&Combat->CounterSkillCount==BaselineCounter
                &&Combat->CounterDescentBoostCount==BaselineDescentBoost&&!Combat->IsCounterDescentBoostActive(),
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
    if(bConnected)
    {
        Check(bControlRollAlwaysZero,TEXT("Gameplay ControlRotation Roll remains zero throughout all guard, Counter, manual-look and cleanup samples"));
        Events.Add(FString::Printf(TEXT("{\"maximum_control_roll\":%.6f}"),MaximumObservedControlRoll));
    }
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
    if(bConnected&&GetWorld())
        if(ASamuraiGameMode* Mode=GetWorld()->GetAuthGameMode<ASamuraiGameMode>())
            Mode->bEnableBattleResults=bOriginalBattleResultsEnabled;
    if(Character.IsValid()&&Character->Combat) { Character->Combat->ReleaseAction(ESamuraiActionId::Block); Character->Combat->CancelCurrentAction(); }
    if(bConnected&&Character.IsValid())
        Character->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn,OriginalPawnCollisionResponse);
    for(const auto& Victim : SyntheticTargets) if(Victim.IsValid()) Victim->Destroy();
    Super::EndPlay(Reason);
}
