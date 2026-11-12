#include "SamuraiCombatValidationDriver.h"

#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatConfig.h"
#include "SamuraiCombatTags.h"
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
#include "Engine/StaticMesh.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedActionKeyMapping.h"
#include "InputAction.h"
#include "InputActionValue.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/ConstructorHelpers.h"
#include "UnrealClient.h"

namespace SamuraiCombatValidation
{
    enum EStep { Warmup, MoveScenario, Jump, OneBuffer, Combo, FullSkill, SkillCancel, CancelAll, PhysicalDamage, IncomingNormal, IncomingBlock, IncomingDodge, Complete };
    static const TCHAR* Names[] = { TEXT("warmup"), TEXT("move"), TEXT("jump"), TEXT("one_buffer"), TEXT("combo"), TEXT("full_skill"), TEXT("skill_cancel"), TEXT("cancel_all"), TEXT("physical_damage"), TEXT("injected_normal_hit"), TEXT("injected_block_hit"), TEXT("injected_invulnerable_hit"), TEXT("complete") };
    using EAction = ESamuraiActionId;
    using EPhase = ESamuraiActionPhase;
    static bool IsIdle(const USamuraiCombatComponent* Combat) { return Combat->GetCurrentAction() == EAction::None; }
    static int32 PhaseBit(EPhase Phase) { return Phase == EPhase::None ? 0 : 1 << static_cast<int32>(Phase); }
    static constexpr int32 AllPhases = (1 << 1) | (1 << 2) | (1 << 3);
    static bool IsClean(const ASamuraiCharacter* Pawn)
    {
        const UAbilitySystemComponent* ASC = Pawn->AbilitySystem;
        return IsIdle(Pawn->Combat) && Pawn->Combat->GetCurrentPhase() == EPhase::None
            && Pawn->Combat->GetBufferedAction() == EAction::None && !Pawn->WeaponTrace->IsSwingActive()
            && !ASC->HasMatchingGameplayTag(SamuraiTags::PhaseWindup)
            && !ASC->HasMatchingGameplayTag(SamuraiTags::PhaseActive)
            && !ASC->HasMatchingGameplayTag(SamuraiTags::PhaseRecovery)
            && !ASC->HasMatchingGameplayTag(SamuraiTags::Blocking)
            && !ASC->HasMatchingGameplayTag(SamuraiTags::Invulnerable);
    }
}

ASamuraiCombatValidationDriver::ASamuraiCombatValidationDriver()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    Floor = CreateDefaultSubobject<UBoxComponent>(TEXT("CombatValidationFloor"));
    SetRootComponent(Floor);
    Floor->InitBoxExtent(FVector(3000.f, 3000.f, 50.f));
    Floor->SetMobility(EComponentMobility::Movable);
    Floor->SetCollisionProfileName(TEXT("BlockAll"));
    Floor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Floor->SetGenerateOverlapEvents(false);
    Floor->SetCanEverAffectNavigation(false);
    VisualFloor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CombatValidationFloorVisual"));
    VisualFloor->SetupAttachment(Floor);
    VisualFloor->SetRelativeScale3D(FVector(60.f, 60.f, 1.f));
    VisualFloor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    VisualFloor->SetCanEverAffectNavigation(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (Cube.Succeeded()) { VisualFloor->SetStaticMesh(Cube.Object); }
}

bool ASamuraiCombatValidationDriver::Connect()
{
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ASamuraiCharacter* Pawn = PC ? Cast<ASamuraiCharacter>(PC->GetPawn()) : nullptr;
    if (!Pawn || !Pawn->Combat || !Pawn->AbilitySystem || !Pawn->WeaponTrace || !Pawn->CombatAttributes) { return false; }
    UEnhancedPlayerInput* PlayerInput = Cast<UEnhancedPlayerInput>(PC->PlayerInput);
    ULocalPlayer* LocalPlayer = PC->GetLocalPlayer();
    UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
    if (!PlayerInput || !Subsystem) { return false; }
    for (const FEnhancedActionKeyMapping& Mapping : PlayerInput->GetEnhancedActionMappingsView())
    {
        if (Mapping.Key == EKeys::LeftMouseButton && Mapping.Action) { LightInputAction = Mapping.Action.Get(); break; }
    }
    if (!LightInputAction.IsValid()) { return false; }
    InputSubsystem = Subsystem;
    Character = Pawn;
    ArenaOrigin = GetActorLocation() + FVector(0.f, 0.f, 50.f);
    PC->SetControlRotation(FRotator(-12.f, 0.f, 0.f));
    Pawn->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    if (Pawn->SamuraiCamera) { Pawn->SamuraiCamera->SetFocusTarget(nullptr); Pawn->SamuraiCamera->ResetCamera(); }
    FActorSpawnParameters SpawnParameters;
    SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    Target = GetWorld()->SpawnActor<ASamuraiTrainingTarget>(ArenaOrigin + FVector(1200.f, 500.f, 0.f), FRotator::ZeroRotator, SpawnParameters);
    Attacker = GetWorld()->SpawnActor<ASamuraiCharacter>(ArenaOrigin + FVector(1800.f, 0.f, 96.f), FRotator(0.f, 180.f, 0.f), SpawnParameters);
    if (!Target.IsValid() || !Attacker.IsValid()) { Check(false, TEXT("Transient damage target and attacker spawn")); Finish(); return false; }
    Attacker->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    TargetHealthHandle = Target->ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute()).AddUObject(this, &ASamuraiCombatValidationDriver::OnTargetHealthChanged);
    WeaponHitHandle = Pawn->WeaponTrace->OnWeaponHit.AddUObject(this, &ASamuraiCombatValidationDriver::OnPlayerWeaponHit);
    Pawn->Combat->OnActionChanged.AddDynamic(this, &ASamuraiCombatValidationDriver::OnActionChanged);
    bCaptureEnabled = FParse::Param(FCommandLine::Get(), TEXT("SamuraiCombatCapture"));
    CaptureDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CodexCombat/Captures"));
    if (bCaptureEnabled)
    {
        IFileManager::Get().MakeDirectory(*CaptureDirectory, true);
        ScreenshotHandle = FScreenshotRequest::OnScreenshotRequestProcessed().AddUObject(this, &ASamuraiCombatValidationDriver::OnScreenshotProcessed);
    }
    bConnected = true;
    ResetPlayer();
    return true;
}

void ASamuraiCombatValidationDriver::ResetPlayer()
{
    Character->SetMovementInput(FVector2D::ZeroVector);
    Character->SetSprintHeld(false);
    Character->Combat->CancelCurrentAction();
    Character->AbilitySystem->CancelAllAbilities();
    Character->StopJumping();
    Character->SetBase(static_cast<UPrimitiveComponent*>(nullptr));
    Character->SetActorLocationAndRotation(ArenaOrigin + FVector(0.f, 0.f, 96.f), FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
    Character->GetCharacterMovement()->StopMovementImmediately();
    Character->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
    Character->GetCharacterMovement()->bForceNextFloorCheck = true;
    StepStartLocation = Character->GetActorLocation();
    bHadBladePose = false;
}

void ASamuraiCombatValidationDriver::EnterStep(int32 NewStep)
{
    using namespace SamuraiCombatValidation;
    ResetPlayer();
    Step = NewStep;
    StepElapsed = 0.f;
    Substep = 0;
    PhaseMask = 0;
    LastBufferedAction = INDEX_NONE;
    PreviousAction = PreviousPhase = INDEX_NONE;
    ComboSequence.Reset();
    USamuraiCombatComponent* Combat = Character->Combat;
    switch (Step)
    {
        case MoveScenario: Character->SetMovementInput(FVector2D(0.f, 1.f)); break;
        case Jump: Check(Combat->RequestAction(EAction::Jump), TEXT("Jump request activates a granted GAS ability")); break;
        case OneBuffer: break; // First attack is injected through the live LMB mapping on two ticks.
        case Combo:
        case PhysicalDamage:
            if (Step == PhysicalDamage)
            {
                Target->ResetTarget();
                Target->SetActorLocation(ArenaOrigin + FVector(95.f, 0.f, 0.f));
                DamageEventsBefore = DamageEvents;
                TargetHealthBefore = Target->GetHealth();
                TargetContactsBySwing.Reset();
                PhysicalContacts = 0;
                PhysicalDamageDelta = 0.f;
                PhysicalMaximumDeltaSeconds = 0.f;
            }
            Check(Combat->RequestAction(EAction::Light1), TEXT("Light1 request activates a granted GAS ability"));
            break;
        case FullSkill:
        case SkillCancel:
        case CancelAll:
            Check(Combat->RequestAction(EAction::Skill), TEXT("Skill request activates a granted GAS ability"));
            break;
        case IncomingNormal:
        case IncomingBlock:
        case IncomingDodge:
            Target->SetActorLocation(ArenaOrigin + FVector(1200.f, 500.f, 0.f));
            Attacker->Combat->CancelCurrentAction();
            Attacker->AbilitySystem->CancelAllAbilities();
            HealthBefore = Character->CombatAttributes->GetHealth();
            Check(Attacker->Combat->RequestAction(EAction::Light1), TEXT("Independent attacker activates a real damage ability for injected-hit integration"));
            if (Step == IncomingBlock) { Check(Combat->RequestAction(EAction::Block), TEXT("Block ability activates before incoming hit")); }
            break;
        default: break;
    }
    UE_LOG(LogTemp, Display, TEXT("Samurai COMBAT VALIDATE stage: %s"), Names[Step]);
}

void ASamuraiCombatValidationDriver::Observe()
{
    using namespace SamuraiCombatValidation;
    ++Samples;
    USamuraiCombatComponent* Combat = Character->Combat;
    const EAction Action = Combat->GetCurrentAction();
    const EPhase Phase = Combat->GetCurrentPhase();
    const USamuraiActionConfig* Definition = Combat->GetActionConfig(Action);
    bool bExpectedScan = Definition && Definition->bScanWeapon && Phase == EPhase::Active;
    if (bExpectedScan && Definition->bUseMontageHitWindows)
    {
        bExpectedScan = false;
        const USamuraiGameplayAbility* Ability = Combat->GetActiveAbility();
        if (Ability && Ability->GetActionMontage())
            for (const FAnimNotifyEvent& Event : Ability->GetActionMontage()->Notifies)
                if (Cast<USamuraiHitWindowNotifyState>(Event.NotifyStateClass) && Ability->GetMontagePosition() >= Event.GetTriggerTime() && Ability->GetMontagePosition() < Event.GetEndTriggerTime()) bExpectedScan = true;
    }
    bAllScanGatesValid &= Character->WeaponTrace->IsSwingActive() == bExpectedScan;
    if (USamuraiGameplayAbility* Ability = Combat->GetActiveAbility())
    {
        if (Ability->IsActive() && Definition)
        {
            ObservedLayers.Add(static_cast<int32>(Definition->Layer));
            ActivatedAbilityClasses.Add(Ability->GetClass()->GetFName());
        }
    }
    PhaseMask |= PhaseBit(Phase);
    if (SamuraiCombat::IsLight(Action) || Action == EAction::Skill)
    {
        const FVector LocalBlade = Character->GetActorTransform().InverseTransformPosition(Character->GetMesh()->GetSocketLocation(TEXT("katana_r")));
        if (bHadBladePose) { MaximumBladeTravel = FMath::Max(MaximumBladeTravel, FVector::Distance(LocalBlade, ReferenceBladeLocation)); }
        else { ReferenceBladeLocation = LocalBlade; }
        bHadBladePose = true;
        UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
        bObservedMontage |= Anim && Anim->IsAnyMontagePlaying();
    }
    if (bCaptureEnabled && !bCapturePending && Phase == EPhase::Active && Combat->GetPhaseElapsed() >= .04f)
    {
        // Screenshot readback can stall simulation for hundreds of milliseconds.
        // Measure a real blade contact first; a missing hit still fails both the
        // physical assertions and the required capture count.
        if (!bAttackCaptured && Step == PhysicalDamage && Action == EAction::Light1 && !TargetContactsBySwing.IsEmpty()) { Capture(TEXT("attack")); bAttackCaptured = true; }
        else if (!bSkillCaptured && Action == EAction::Skill) { Capture(TEXT("skill")); bSkillCaptured = true; }
        else if (!bBlockCaptured && Action == EAction::Block) { Capture(TEXT("block")); bBlockCaptured = true; }
        else if (!bDodgeCaptured && Action == EAction::Dodge) { Capture(TEXT("dodge")); bDodgeCaptured = true; }
    }
}

void ASamuraiCombatValidationDriver::AdvanceScenario()
{
    using namespace SamuraiCombatValidation;
    USamuraiCombatComponent* Combat = Character->Combat;
    const EAction Action = Combat->GetCurrentAction();
    const EPhase Phase = Combat->GetCurrentPhase();
    switch (Step)
    {
        case Warmup:
            if (StepElapsed > (bCaptureEnabled ? 4.f : .8f))
            {
                Check(Floor->IsPhysicsStateCreated() && Character->GetCharacterMovement()->IsMovingOnGround(), TEXT("Isolated synchronous collision floor supports the player"));
                TSet<int32> GrantedLayers;
                for (const FGameplayAbilitySpec& Spec : Character->AbilitySystem->GetActivatableAbilities())
                {
                    if (const USamuraiActionConfig* Definition = Cast<USamuraiActionConfig>(Spec.SourceObject.Get())) { GrantedLayers.Add(static_cast<int32>(Definition->Layer)); }
                }
                Check(GrantedLayers.Num() == 4, TEXT("ASC has granted GAS ability specs for all four action layers"));
                Check(Combat->Config && Combat->Config->GetPathName() == TEXT("/Game/SamuraiCombat/DA_SamuraiCombatConfig.DA_SamuraiCombatConfig"), TEXT("Player uses the saved SamuraiCombat config DataAsset assigned by bootstrap"));
                EnterStep(MoveScenario);
            }
            break;
        case MoveScenario:
            if (StepElapsed > .35f)
            {
                Check(Action == EAction::Move && Combat->GetActiveAbility() && Combat->GetActiveAbility()->IsActive(), TEXT("Movement input runs the Locomotion GAS ability"));
                Check(FVector::Dist2D(StepStartLocation, Character->GetActorLocation()) > 20.f, TEXT("Locomotion ability permits real capsule movement"));
                EnterStep(Jump);
            }
            break;
        case Jump:
            bObservedJump |= Character->GetCharacterMovement()->IsFalling() && Character->GetActorLocation().Z > StepStartLocation.Z + 15.f;
            if (StepElapsed > .2f && bObservedJump && Character->GetCharacterMovement()->IsMovingOnGround() && IsIdle(Combat))
            {
                Check(true, TEXT("Jump GAS ability produces airborne motion and ends on actual landing"));
                EnterStep(OneBuffer);
            }
            break;
        case OneBuffer:
        case Combo:
        {
            if (Step == OneBuffer && Substep < 2)
            {
                if (Substep == 0)
                {
                    InputSubsystem->InjectInputForAction(LightInputAction.Get(), FInputActionValue(true), {}, {});
                    Substep = 1;
                    break;
                }
                InputSubsystem->InjectInputForAction(LightInputAction.Get(), FInputActionValue(false), {}, {});
                if (Action == EAction::Light1 && Combat->GetActiveAbility() && Combat->GetActiveAbility()->IsActive())
                {
                    Check(true, TEXT("The live LMB Enhanced Input mapping activates Light1 through its Started callback"));
                    Substep = 2;
                }
                else if (StepElapsed > .3f)
                {
                    Check(false, TEXT("The live LMB Enhanced Input mapping activates Light1 within 300ms"));
                    Substep = 2;
                }
                else { break; }
            }
            const USamuraiActionConfig* Definition = Combat->GetActionConfig(Action);
            const bool bWantNext = Action == EAction::Light1 || (Step == Combo && Action == EAction::Light2);
            if (bWantNext && Phase == EPhase::Active && Definition && Combat->GetActiveAbility() && Combat->GetActiveAbility()->GetPhaseProgress() >= .65f && LastBufferedAction != static_cast<int32>(Action))
            {
                Check(Combat->RequestLightAttack(), TEXT("One late-active attack press is accepted into the combo buffer"));
                LastBufferedAction = static_cast<int32>(Action);
            }
            if (IsIdle(Combat) && StepElapsed > .2f)
            {
                const TArray<int32> Expected = Step == OneBuffer
                    ? TArray<int32>{static_cast<int32>(EAction::Light1), static_cast<int32>(EAction::Light2)}
                    : TArray<int32>{static_cast<int32>(EAction::Light1), static_cast<int32>(EAction::Light2), static_cast<int32>(EAction::Light3)};
                Check(ComboSequence == Expected, Step == OneBuffer ? TEXT("A single buffered press runs exactly Light1 then Light2 and never duplicates into Light3") : TEXT("One buffered press per transition runs exactly Light1 then Light2 then Light3"));
                Check(Combat->GetBufferedAction() == EAction::None, TEXT("Consumed combo input leaves no stale buffered action"));
                EnterStep(Step == OneBuffer ? Combo : FullSkill);
            }
            break;
        }
        case FullSkill:
            if (Substep == 0 && Action == EAction::Skill)
            {
                USamuraiGameplayAbility* Before = Combat->GetActiveAbility();
                const int32 Serial = Combat->ActionSerial;
                const EPhase BeforePhase = Combat->GetCurrentPhase();
                const bool bNoneAccepted = Combat->RequestAction(EAction::None);
                const bool bLightAccepted = Combat->RequestAction(EAction::Light1);
                Check(!bNoneAccepted && !bLightAccepted && Combat->GetActiveAbility() == Before && Before && Before->IsActive() && Combat->ActionSerial == Serial && Combat->GetCurrentPhase() == BeforePhase, TEXT("Invalid and lower-priority requests leave the active skill, phase and activation serial unchanged"));
                Substep = 1;
            }
            if (IsIdle(Combat) && StepElapsed > .2f)
            {
                Check((PhaseMask & AllPhases) == AllPhases, TEXT("Uninterrupted skill visits Windup, Active and Recovery before ending"));
                CancelScenario = 0;
                EnterStep(SkillCancel);
            }
            break;
        case SkillCancel:
        {
            const EPhase WantedPhase = static_cast<EPhase>(1 + CancelScenario % 3);
            const EAction Incoming = CancelScenario < 3 ? EAction::Dodge : EAction::Block;
            if (Substep == 0 && Action == EAction::Skill && Phase == WantedPhase)
            {
                USamuraiGameplayAbility* OldAbility = Combat->GetActiveAbility();
                const bool bAccepted = Combat->RequestAction(Incoming, FVector::ForwardVector);
                Check(bAccepted && Combat->GetCurrentAction() == Incoming && OldAbility && !OldAbility->IsActive() && !Combat->IsWeaponScanning(), FString::Printf(TEXT("%s interrupts Skill phase %d and immediately closes the outgoing weapon scan"), *SamuraiCombat::ActionName(Incoming).ToString(), static_cast<int32>(WantedPhase)));
                StepStartLocation = Character->GetActorLocation();
                Substep = 1;
            }
            else if (Substep == 1)
            {
                DodgeTravel = FMath::Max(DodgeTravel, FVector::Dist2D(StepStartLocation, Character->GetActorLocation()));
                if (Incoming == EAction::Block && Action == EAction::Block && Phase == EPhase::Active && Combat->GetPhaseElapsed() > .15f) { Combat->ReleaseAction(EAction::Block); }
                if (IsIdle(Combat))
                {
                    ++CancelScenario;
                    if (CancelScenario == 6) { EnterStep(CancelAll); }
                    else
                    {
                        ResetPlayer();
                        Substep = 0;
                        StepElapsed = 0.f;
                        Check(Combat->RequestAction(EAction::Skill), TEXT("Next cancellation scenario activates a fresh skill"));
                    }
                }
            }
            break;
        }
        case CancelAll:
            if (Substep == 0 && Action == EAction::Skill && Phase == EPhase::Active)
            {
                Character->AbilitySystem->CancelAllAbilities();
                Check(IsClean(Character.Get()), TEXT("External ASC CancelAllAbilities immediately clears action, phase tags, defense tags, buffer and blade scan"));
                Substep = 1;
                StepElapsed = 0.f;
            }
            else if (Substep == 1)
            {
                bCleanupStayedIdle &= IsClean(Character.Get());
                if (StepElapsed > 3.2f)
                {
                    UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
                    bool bAnyActive = false;
                    for (const FGameplayAbilitySpec& Spec : Character->AbilitySystem->GetActivatableAbilities()) { bAnyActive |= Spec.IsActive(); }
                    Check(bCleanupStayedIdle && !bAnyActive && Anim && !Anim->IsAnyMontagePlaying(), TEXT("After cancellation, expired phase timers never revive abilities, tags, montage or scans during 3.2 seconds"));
                    EnterStep(PhysicalDamage);
                }
            }
            break;
        case PhysicalDamage:
            if (IsIdle(Combat) && StepElapsed > .2f)
            {
                int32 Contacts = 0;
                for (const auto& Pair : TargetContactsBySwing) { Contacts += Pair.Value; }
                const float ExpectedDamage = Combat->GetActionConfig(EAction::Light1)->Damage;
                PhysicalContacts = Contacts;
                PhysicalDamageDelta = TargetHealthBefore - Target->GetHealth();
                Check(Contacts == 1 && TargetContactsBySwing.Num() == 1, TEXT("Real animated blade sweeps contact the stationary training target once in one swing"));
                Check(DamageEvents - DamageEventsBefore == 1 && FMath::IsNearlyEqual(TargetHealthBefore - Target->GetHealth(), ExpectedDamage, .1f), TEXT("Physical sweep callback applies one real damage GameplayEffect with no repeated target damage"));
                EnterStep(IncomingNormal);
            }
            break;
        case IncomingNormal:
        case IncomingBlock:
        case IncomingDodge:
            if (Substep == 0 && Attacker->Combat->GetCurrentPhase() == EPhase::Active && Attacker->Combat->IsWeaponScanning())
            {
                if (Step == IncomingDodge)
                {
                    Check(Combat->RequestAction(EAction::Dodge, FVector::RightVector), TEXT("Dodge activates in response to the incoming attacker"));
                    Substep = 1;
                }
                else { Substep = 2; }
            }
            if (Substep == 1 && Action == EAction::Dodge && Phase == EPhase::Active) { Substep = 2; }
            if (Substep == 2)
            {
                const bool bDefending = Step != IncomingNormal;
                const FGameplayTag RequiredTag = Step == IncomingBlock ? SamuraiTags::Blocking : SamuraiTags::Invulnerable;
                if (bDefending) { Check(Character->AbilitySystem->HasMatchingGameplayTag(RequiredTag), TEXT("Real defense ability owns the expected protection tag before contact")); }
                Check(Attacker->Combat->GetCurrentPhase() == EPhase::Active && Attacker->WeaponTrace->IsSwingActive(), TEXT("Injected defense contact enters the same callback while the source attack is really Active"));
                // This explicitly isolates damage/tag integration from blade placement. The
                // separate PhysicalDamage scenario above uses only real collision sweeps.
                const FHitResult Contact(Character.Get(), Character->GetCapsuleComponent(), Character->GetActorLocation(), -FVector::ForwardVector);
                Attacker->WeaponTrace->OnWeaponHit.Broadcast(Contact, Attacker->WeaponTrace->CurrentSwingId);
                const float Damage = HealthBefore - Character->CombatAttributes->GetHealth();
                Check(bDefending ? FMath::IsNearlyZero(Damage, .01f) : Damage > 0.f, Step == IncomingNormal ? TEXT("Injected active-hit control applies real damage GE to an unguarded character") : (Step == IncomingBlock ? TEXT("Real Block ability rejects effective incoming damage on the receiver before health loss") : TEXT("Real Dodge invulnerability prevents the attack callback from applying damage GE")));
                Combat->ReleaseAction(EAction::Block);
                Substep = 3;
            }
            if (Substep == 3 && IsIdle(Combat) && StepElapsed > .3f)
            {
                Attacker->AbilitySystem->CancelAllAbilities();
                if (Step == IncomingDodge) { EnterStep(Complete); }
                else { EnterStep(Step + 1); }
            }
            break;
        case Complete: Finish(); break;
        default: break;
    }
}

void ASamuraiCombatValidationDriver::OnTargetHealthChanged(const FOnAttributeChangeData& Data)
{
    if (Data.NewValue < Data.OldValue - .001f) { ++DamageEvents; }
}

void ASamuraiCombatValidationDriver::OnPlayerWeaponHit(const FHitResult& Hit, int32 SwingId)
{
    if (Hit.GetActor() == Target.Get()) { ++TargetContactsBySwing.FindOrAdd(SwingId); }
}

void ASamuraiCombatValidationDriver::OnActionChanged(ESamuraiActionId Action, ESamuraiActionPhase Phase)
{
    using namespace SamuraiCombatValidation;
    PhaseMask |= PhaseBit(Phase);
    if (PreviousAction == static_cast<int32>(Action) && PreviousPhase == static_cast<int32>(Phase)) { return; }
    const USamuraiCombatComponent* Combat = Character->Combat;
    Events.Add(FString::Printf(TEXT("{\"step\":\"%s\",\"time\":%.4f,\"action\":\"%s\",\"phase\":%d,\"serial\":%d,\"scan\":%s}"), Names[Step], TotalElapsed, *SamuraiCombat::ActionName(Action).ToString(), static_cast<int32>(Phase), Combat->ActionSerial, Combat->IsWeaponScanning() ? TEXT("true") : TEXT("false")));
    if (PreviousAction != static_cast<int32>(Action) && SamuraiCombat::IsLight(Action)) { ComboSequence.Add(static_cast<int32>(Action)); }
    PreviousAction = static_cast<int32>(Action);
    PreviousPhase = static_cast<int32>(Phase);
}

void ASamuraiCombatValidationDriver::Check(bool bPass, const FString& Message)
{
    if (!bPass) { ++Failures; }
    FString Escaped = Message.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\""));
    Checks.Add(FString::Printf(TEXT("{\"pass\":%s,\"check\":\"%s\"}"), bPass ? TEXT("true") : TEXT("false"), *Escaped));
    UE_LOG(LogTemp, Display, TEXT("Samurai COMBAT VALIDATE %s: %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), *Message);
}

void ASamuraiCombatValidationDriver::Capture(const TCHAR* Name)
{
    if (bCapturePending || FScreenshotRequest::IsScreenshotRequested()) { return; }
    PendingCapturePath = CaptureDirectory / (FString(Name) + TEXT(".png"));
    IFileManager::Get().Delete(*PendingCapturePath, false, true, true);
    bCapturePending = true;
    CaptureWait = 0.f;
    FScreenshotRequest::RequestScreenshot(PendingCapturePath, true, false, false, FIntRect(), true);
}

void ASamuraiCombatValidationDriver::OnScreenshotProcessed()
{
    if (!bCapturePending) { return; }
    const bool bExists = IFileManager::Get().FileSize(*PendingCapturePath) > 1024;
    Check(bExists, FString::Printf(TEXT("Rendered capture saved: %s"), *FPaths::GetCleanFilename(PendingCapturePath)));
    if (bExists) { ++CapturesCompleted; }
    bCapturePending = false;
}

void ASamuraiCombatValidationDriver::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bFinished) { return; }
    TotalElapsed += DeltaSeconds;
    if (!bConnected && !Connect())
    {
        if (!bFinished && TotalElapsed > 10.f) { Check(false, TEXT("Combat fixture initialization timed out")); Finish(); }
        return;
    }
    if (!Character.IsValid() || !Attacker.IsValid() || !Target.IsValid()) { Check(false, TEXT("Combat fixture actors remain valid")); Finish(); return; }
    StepElapsed += DeltaSeconds;
    if (Step == SamuraiCombatValidation::PhysicalDamage) PhysicalMaximumDeltaSeconds = FMath::Max(PhysicalMaximumDeltaSeconds, DeltaSeconds);
    Observe();
    if (bCapturePending)
    {
        CaptureWait += DeltaSeconds;
        if (CaptureWait > 3.f) { Check(false, TEXT("Combat screenshot processing timed out")); bCapturePending = false; }
    }
    if (!bCapturePending) { AdvanceScenario(); }
    if (!bFinished && StepElapsed > 8.f) { Check(false, FString::Printf(TEXT("State-driven scenario %s completed before its 8-second timeout"), SamuraiCombatValidation::Names[Step])); Finish(); }
    if (!bFinished && TotalElapsed > 45.f) { Check(false, TEXT("Complete combat integration suite finished within 45 simulated seconds")); Finish(); }
}

void ASamuraiCombatValidationDriver::Finish()
{
    if (bFinished) { return; }
    bFinished = true;
    Check(bAllScanGatesValid, TEXT("Every sampled weapon scan matches authored notify-state windows within Active"));
    Check(ObservedLayers.Num() == 4, TEXT("Abilities in all four layers actually activate during the integration run"));
    Check(bObservedMontage && MaximumBladeTravel > 40.f, TEXT("FullBody montage playback moves the real katana bone more than 40cm independently of capsule motion"));
    Check(DodgeTravel > 100.f, TEXT("Dodge GAS root-motion task produces more than 100cm of actual displacement"));
    if (bCaptureEnabled) { Check(CapturesCompleted == 4, TEXT("Attack, skill, block and dodge rendered captures all completed")); }
    int32 FPS = 60;
    FParse::Value(FCommandLine::Get(), TEXT("FPS="), FPS);
    FParse::Value(FCommandLine::Get(), TEXT("Samurai3CTestFPS="), FPS);
    const FString Directory = FPaths::ProjectSavedDir() / TEXT("CodexCombat");
    IFileManager::Get().MakeDirectory(*Directory, true);
    const FString ReportName = bCaptureEnabled ? TEXT("combat-rendered.json") : FString::Printf(TEXT("combat-validation-%d.json"), FPS);
    const FString Json = FString::Printf(TEXT("{\"mode\":\"%s\",\"configured_fps\":%d,\"seconds\":%.4f,\"samples\":%d,\"captures\":%d,\"failures\":%d,\"max_blade_pose_displacement\":%.4f,\"dodge_travel\":%.4f,\"physical_contacts\":%d,\"physical_damage_delta\":%.4f,\"physical_max_delta_seconds\":%.5f,\"damage_validation\":{\"training_target\":\"real_physics_sweeps\",\"defense\":\"injected_hit_through_real_active_ability_callback\"},\"checks\":[%s],\"events\":[%s]}"),
        bCaptureEnabled ? TEXT("rendered") : TEXT("fixed_step"), FPS, TotalElapsed, Samples, CapturesCompleted, Failures, MaximumBladeTravel, DodgeTravel, PhysicalContacts, PhysicalDamageDelta, PhysicalMaximumDeltaSeconds, *FString::Join(Checks, TEXT(",")), *FString::Join(Events, TEXT(",")));
    const bool bSaved = FFileHelper::SaveStringToFile(Json, *(Directory / ReportName));
    UE_LOG(LogTemp, Display, TEXT("Samurai COMBAT VALIDATE COMPLETE: %d failures, %d samples, %.3f seconds, saved=%d"), Failures, Samples, TotalElapsed, bSaved);
    FPlatformMisc::RequestExitWithStatus(false, Failures == 0 && bSaved ? 0 : 1);
}

void ASamuraiCombatValidationDriver::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (InputSubsystem.IsValid() && LightInputAction.IsValid()) { InputSubsystem->InjectInputForAction(LightInputAction.Get(), FInputActionValue(false), {}, {}); }
    FScreenshotRequest::OnScreenshotRequestProcessed().Remove(ScreenshotHandle);
    if (Character.IsValid() && Character->WeaponTrace) { Character->WeaponTrace->OnWeaponHit.Remove(WeaponHitHandle); }
    if (Character.IsValid() && Character->Combat) { Character->Combat->OnActionChanged.RemoveDynamic(this, &ASamuraiCombatValidationDriver::OnActionChanged); }
    if (Target.IsValid() && Target->ASC) { Target->ASC->GetGameplayAttributeValueChangeDelegate(USamuraiCombatAttributeSet::GetHealthAttribute()).Remove(TargetHealthHandle); }
    if (Attacker.IsValid()) { Attacker->Destroy(); }
    if (Target.IsValid()) { Target->Destroy(); }
    Super::EndPlay(EndPlayReason);
}
