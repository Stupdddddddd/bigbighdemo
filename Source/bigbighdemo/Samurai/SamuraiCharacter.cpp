#include "SamuraiCharacter.h"
#include "SamuraiMovementComponent.h"
#include "SamuraiCameraComponent.h"
#include "SamuraiAnimInstance.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemGlobals.h"
#include "Combat/SamuraiCombatComponent.h"
#include "Combat/SamuraiCombatAttributeSet.h"
#include "Combat/SamuraiCombatConfig.h"
#include "Combat/SamuraiTrainingTarget.h"
#include "EngineUtils.h"
#include "SamuraiWeaponTraceComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "UObject/ConstructorHelpers.h"

namespace SamuraiInput
{
    enum EAction { Move, Mouse, Stick, Jump, Sprint, Walk, Focus, Previous, Next, Recenter, Debug, LightAttack, Skill, Block, Dodge, GuardPractice };
}

ASamuraiCharacter::ASamuraiCharacter(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer.SetDefaultSubobjectClass<USamuraiMovementComponent>(ACharacter::CharacterMovementComponentName))
{
    PrimaryActorTick.bCanEverTick = true;
    GetCharacterMovement()->AddTickPrerequisiteActor(this);
    GetCapsuleComponent()->InitCapsuleSize(34.f, 92.f);
    bUseControllerRotationYaw = bUseControllerRotationPitch = bUseControllerRotationRoll = false;
    JumpMaxHoldTime = 0.16f;
    GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -92.f));
    GetMesh()->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
    GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetMesh()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
    GetMesh()->SetAnimInstanceClass(USamuraiAnimInstance::StaticClass());
    static ConstructorHelpers::FObjectFinder<USkeletalMesh> SamuraiMesh(TEXT("/Game/GhostSamurai_Bundle/GhostSamurai/Character/Mesh/SK_GhostSamurai.SK_GhostSamurai"));
    if (SamuraiMesh.Succeeded()) GetMesh()->SetSkeletalMesh(SamuraiMesh.Object);
    SamuraiCamera = CreateDefaultSubobject<USamuraiCameraComponent>(TEXT("SamuraiCamera"));
    SamuraiCamera->SetupAttachment(GetCapsuleComponent());
    AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
    CombatAttributes = CreateDefaultSubobject<USamuraiCombatAttributeSet>(TEXT("CombatAttributes"));
    Combat = CreateDefaultSubobject<USamuraiCombatComponent>(TEXT("Combat"));
    WeaponTrace = CreateDefaultSubobject<USamuraiWeaponTraceComponent>(TEXT("WeaponTrace"));
    WeaponMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Katana"));
    WeaponMesh->SetupAttachment(GetMesh(), TEXT("katana_r"));
    WeaponMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    WeaponMesh->SetCanEverAffectNavigation(false);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Katana(TEXT("/Game/GhostSamurai_Bundle/GhostSamurai/Weapon/Mesh/Katana/SM_Katana01.SM_Katana01"));
    if (Katana.Succeeded()) WeaponMesh->SetStaticMesh(Katana.Object);
}

UAbilitySystemComponent* ASamuraiCharacter::GetAbilitySystemComponent() const { return AbilitySystem; }

void ASamuraiCharacter::BeginPlay()
{
    Super::BeginPlay();
    UAbilitySystemGlobals::Get().InitGlobalData();
    AbilitySystem->InitAbilityActorInfo(this, this);
    WeaponTrace->ConfigureBlade(WeaponMesh, NAME_None, FVector(0,5,0), NAME_None, FVector(0,96,0));
    Combat->Initialize(AbilitySystem, WeaponTrace);
    if (USamuraiAnimInstance* Animation = Cast<USamuraiAnimInstance>(GetMesh()->GetAnimInstance()))
    {
        Animation->TransitionBlendTime = LocomotionBlendTime;
        Animation->bEnableFootIK = bEnableFootPlacement;
        Animation->FootSoleHeight = FootSoleHeight;
    }
    AddInputMapping();
}

void ASamuraiCharacter::PawnClientRestart()
{
    Super::PawnClientRestart();
    AddInputMapping();
}

void ASamuraiCharacter::UnPossessed()
{
    MoveInput = FVector2D::ZeroVector;
    bSprintHeld = false;
    if (Combat) Combat->CancelCurrentAction();
    if (AbilitySystem) AbilitySystem->CancelAllAbilities();
    RemoveInputMapping();
    Super::UnPossessed();
}

void ASamuraiCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (Combat) Combat->CancelCurrentAction();
    if (AbilitySystem) AbilitySystem->CancelAllAbilities();
    if (WeaponTrace) WeaponTrace->ClearWeapon();
    RemoveInputMapping();
    Super::EndPlay(EndPlayReason);
}

void ASamuraiCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const FRotator ViewYaw(0.f, SamuraiCamera->GetViewYaw(), 0.f);
    const FVector Direction = ViewYaw.RotateVector(FVector(MoveInput.Y, MoveInput.X, 0.f));
    if (Combat)
        Combat->SubmitMovementIntent(Controller ? Direction : FVector::ZeroVector, Controller ? MoveInput.Size() : 0.f);
    if (Controller && !MoveInput.IsNearlyZero() && (!Combat || Combat->CanMove()))
    {
        AddMovementInput(Direction.GetSafeNormal(), FMath::Min(MoveInput.Size(), 1.f));
    }
    SamuraiCamera->SetSprinting(bSprintHeld && (!Combat || !Combat->IsGuarding()) && GetVelocity().SizeSquared2D() > FMath::Square(RunSpeed));
}

bool ASamuraiCharacter::IsFocusMoving() const
{
    return SamuraiCamera && IsValid(SamuraiCamera->GetFocusTarget()) && (!bSprintHeld || (Combat && Combat->IsGuarding()));
}

float ASamuraiCharacter::GetDesiredMaxSpeed() const
{
    if (Combat && Combat->IsGuarding()) return Combat->Config ? FMath::Clamp(Combat->Config->GuardMoveSpeed,30.f,300.f) : 176.47f;
    if (bSprintHeld && !bWalkToggled) return SprintSpeed;
    if (bWalkToggled) return IsFocusMoving() ? 176.f : WalkSpeed;
    if (IsFocusMoving())
    {
        const FVector Desired = FRotator(0.f, SamuraiCamera->GetViewYaw(), 0.f).RotateVector(FVector(MoveInput.Y, MoveInput.X, 0.f));
        const float Forward = FVector::DotProduct(Desired.GetSafeNormal(), GetActorForwardVector());
        return StrafeSpeed * FMath::Lerp(0.8f, 1.f, FMath::Clamp((Forward + 1.f) * 0.5f, 0.f, 1.f));
    }
    return RunSpeed;
}

void ASamuraiCharacter::Landed(const FHitResult& Hit)
{
    const float ImpactSpeed = FMath::Abs(GetVelocity().Z);
    Super::Landed(Hit);
    SamuraiCamera->NotifyLanded(ImpactSpeed);
    if (Combat) Combat->NotifyLanded();
}

void ASamuraiCharacter::SetMovementInput(FVector2D Value)
{
    MoveInput = Value.GetSafeNormal() * FMath::Min(Value.Size(), 1.f);
}
void ASamuraiCharacter::SetSprintHeld(bool bHeld)
{
    bSprintHeld = bHeld;
    if (bHeld) bWalkToggled = false;
}

void ASamuraiCharacter::CreateInputMapping()
{
    if (RuntimeMapping) return;
    RuntimeMapping = NewObject<UInputMappingContext>(this, TEXT("IMC_Samurai_Runtime"));
    const TCHAR* Names[] = { TEXT("Move"),TEXT("MouseLook"),TEXT("StickLook"),TEXT("Jump"),TEXT("Sprint"),TEXT("Walk"),TEXT("Focus"),TEXT("Previous"),TEXT("Next"),TEXT("Recenter"),TEXT("Debug"),TEXT("LightAttack"),TEXT("Skill"),TEXT("Block"),TEXT("Dodge"),TEXT("GuardPractice") };
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Names); ++Index)
    {
        UInputAction* Action = NewObject<UInputAction>(this, FName(Names[Index]));
        Action->ValueType = Index <= SamuraiInput::Stick ? EInputActionValueType::Axis2D : EInputActionValueType::Boolean;
        Action->AccumulationBehavior = EInputActionAccumulationBehavior::Cumulative;
        RuntimeActions.Add(Action);
    }
    const auto Map = [this](int32 Action, FKey Key, bool bNegate = false, bool bSwizzle = false)
    {
        FEnhancedActionKeyMapping& Mapping = RuntimeMapping->MapKey(RuntimeActions[Action], Key);
        if (bNegate) Mapping.Modifiers.Add(NewObject<UInputModifierNegate>(RuntimeMapping));
        if (bSwizzle) Mapping.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(RuntimeMapping));
    };
    Map(SamuraiInput::Move, EKeys::W, false, true);
    Map(SamuraiInput::Move, EKeys::S, true, true);
    Map(SamuraiInput::Move, EKeys::A, true);
    Map(SamuraiInput::Move, EKeys::D);
    for (const auto Pair : { TPair<int32,FKey>(SamuraiInput::Move,EKeys::Gamepad_Left2D), TPair<int32,FKey>(SamuraiInput::Stick,EKeys::Gamepad_Right2D) })
    {
        FEnhancedActionKeyMapping& Mapping = RuntimeMapping->MapKey(RuntimeActions[Pair.Key], Pair.Value);
        UInputModifierDeadZone* DeadZone = NewObject<UInputModifierDeadZone>(RuntimeMapping);
        DeadZone->LowerThreshold = 0.16f;
        DeadZone->UpperThreshold = 0.96f;
        DeadZone->Type = EDeadZoneType::Radial;
        Mapping.Modifiers.Add(DeadZone);
    }
    Map(SamuraiInput::Mouse, EKeys::Mouse2D);
    Map(SamuraiInput::Jump, EKeys::SpaceBar);
    Map(SamuraiInput::Jump, EKeys::Gamepad_FaceButton_Bottom);
    Map(SamuraiInput::Sprint, EKeys::LeftShift);
    Map(SamuraiInput::Sprint, EKeys::Gamepad_LeftShoulder);
    Map(SamuraiInput::Walk, EKeys::LeftControl);
    Map(SamuraiInput::Walk, EKeys::Gamepad_LeftThumbstick);
    Map(SamuraiInput::Focus, EKeys::MiddleMouseButton);
    Map(SamuraiInput::Focus, EKeys::Gamepad_RightThumbstick);
    Map(SamuraiInput::Previous, EKeys::Q);
    Map(SamuraiInput::Previous, EKeys::Gamepad_DPad_Left);
    Map(SamuraiInput::Next, EKeys::E);
    Map(SamuraiInput::Next, EKeys::Gamepad_DPad_Right);
    Map(SamuraiInput::Recenter, EKeys::R);
    Map(SamuraiInput::Recenter, EKeys::Gamepad_FaceButton_Top);
    Map(SamuraiInput::Debug, EKeys::F1);
    Map(SamuraiInput::GuardPractice, EKeys::T);
    Map(SamuraiInput::LightAttack, EKeys::LeftMouseButton);
    Map(SamuraiInput::LightAttack, EKeys::Gamepad_FaceButton_Left);
    Map(SamuraiInput::Skill, EKeys::F);
    Map(SamuraiInput::Skill, EKeys::Gamepad_RightShoulder);
    Map(SamuraiInput::Block, EKeys::RightMouseButton);
    Map(SamuraiInput::Block, EKeys::Gamepad_LeftTrigger);
    Map(SamuraiInput::Dodge, EKeys::LeftAlt);
    Map(SamuraiInput::Dodge, EKeys::Gamepad_FaceButton_Right);
}

void ASamuraiCharacter::AddInputMapping()
{
    CreateInputMapping();
    if (APlayerController* PC = Cast<APlayerController>(Controller))
    {
        if (ULocalPlayer* LP = PC->GetLocalPlayer())
        {
            UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
            if (Subsystem && MappingSubsystem.Get() != Subsystem)
            {
                RemoveInputMapping();
                Subsystem->AddMappingContext(RuntimeMapping, 20);
                MappingSubsystem = Subsystem;
            }
        }
    }
}

void ASamuraiCharacter::RemoveInputMapping()
{
    if (MappingSubsystem.IsValid() && RuntimeMapping) MappingSubsystem->RemoveMappingContext(RuntimeMapping);
    MappingSubsystem.Reset();
}

void ASamuraiCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);
    CreateInputMapping();
    UEnhancedInputComponent* Input = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);
    Input->BindAction(RuntimeActions[SamuraiInput::Move], ETriggerEvent::Triggered, this, &ASamuraiCharacter::Move);
    Input->BindAction(RuntimeActions[SamuraiInput::Move], ETriggerEvent::Completed, this, &ASamuraiCharacter::StopMove);
    Input->BindAction(RuntimeActions[SamuraiInput::Move], ETriggerEvent::Canceled, this, &ASamuraiCharacter::StopMove);
    Input->BindAction(RuntimeActions[SamuraiInput::Mouse], ETriggerEvent::Triggered, this, &ASamuraiCharacter::MouseLook);
    Input->BindAction(RuntimeActions[SamuraiInput::Stick], ETriggerEvent::Triggered, this, &ASamuraiCharacter::StickLook);
    Input->BindAction(RuntimeActions[SamuraiInput::Jump], ETriggerEvent::Started, this, &ASamuraiCharacter::JumpPressed);
    Input->BindAction(RuntimeActions[SamuraiInput::Jump], ETriggerEvent::Completed, this, &ASamuraiCharacter::JumpReleased);
    Input->BindAction(RuntimeActions[SamuraiInput::Jump], ETriggerEvent::Canceled, this, &ASamuraiCharacter::JumpReleased);
    Input->BindAction(RuntimeActions[SamuraiInput::Sprint], ETriggerEvent::Started, this, &ASamuraiCharacter::SprintPressed);
    Input->BindAction(RuntimeActions[SamuraiInput::Sprint], ETriggerEvent::Completed, this, &ASamuraiCharacter::SprintReleased);
    Input->BindAction(RuntimeActions[SamuraiInput::Sprint], ETriggerEvent::Canceled, this, &ASamuraiCharacter::SprintReleased);
    Input->BindAction(RuntimeActions[SamuraiInput::Walk], ETriggerEvent::Started, this, &ASamuraiCharacter::ToggleWalk);
    Input->BindAction(RuntimeActions[SamuraiInput::Focus], ETriggerEvent::Started, this, &ASamuraiCharacter::ToggleFocus);
    Input->BindAction(RuntimeActions[SamuraiInput::Previous], ETriggerEvent::Started, this, &ASamuraiCharacter::FocusPrevious);
    Input->BindAction(RuntimeActions[SamuraiInput::Next], ETriggerEvent::Started, this, &ASamuraiCharacter::FocusNext);
    Input->BindAction(RuntimeActions[SamuraiInput::Recenter], ETriggerEvent::Started, this, &ASamuraiCharacter::RecenterCamera);
    Input->BindAction(RuntimeActions[SamuraiInput::Debug], ETriggerEvent::Started, this, &ASamuraiCharacter::ToggleDebug);
    Input->BindAction(RuntimeActions[SamuraiInput::LightAttack], ETriggerEvent::Started, this, &ASamuraiCharacter::LightAttackPressed);
    Input->BindAction(RuntimeActions[SamuraiInput::Skill], ETriggerEvent::Started, this, &ASamuraiCharacter::SkillPressed);
    Input->BindAction(RuntimeActions[SamuraiInput::Block], ETriggerEvent::Started, this, &ASamuraiCharacter::BlockPressed);
    Input->BindAction(RuntimeActions[SamuraiInput::Block], ETriggerEvent::Completed, this, &ASamuraiCharacter::BlockReleased);
    Input->BindAction(RuntimeActions[SamuraiInput::Block], ETriggerEvent::Canceled, this, &ASamuraiCharacter::BlockReleased);
    Input->BindAction(RuntimeActions[SamuraiInput::Dodge], ETriggerEvent::Started, this, &ASamuraiCharacter::DodgePressed);
    Input->BindAction(RuntimeActions[SamuraiInput::GuardPractice], ETriggerEvent::Started, this, &ASamuraiCharacter::ToggleGuardPractice);
}

void ASamuraiCharacter::Move(const FInputActionValue& Value) { SetMovementInput(Value.Get<FVector2D>()); }
void ASamuraiCharacter::StopMove(const FInputActionValue&) { SetMovementInput(FVector2D::ZeroVector); }
void ASamuraiCharacter::MouseLook(const FInputActionValue& Value)
{
    FVector2D Look = Value.Get<FVector2D>() * MouseSensitivity;
    Look.Y *= bInvertLookY ? -1.f : 1.f;
    SamuraiCamera->AddLookInput(Look);
}
void ASamuraiCharacter::StickLook(const FInputActionValue& Value)
{
    FVector2D Look = Value.Get<FVector2D>();
    const float Magnitude = Look.Size();
    Look *= FMath::Lerp(0.35f, 1.f, FMath::Clamp(Magnitude, 0.f, 1.f));
    Look *= GamepadLookRate * GetWorld()->GetDeltaSeconds();
    Look.Y *= bInvertLookY ? -1.f : 1.f;
    SamuraiCamera->AddLookInput(Look);
}
void ASamuraiCharacter::SprintPressed() { SetSprintHeld(true); }
void ASamuraiCharacter::SprintReleased() { SetSprintHeld(false); }
void ASamuraiCharacter::ToggleWalk() { bWalkToggled = !bWalkToggled; }
void ASamuraiCharacter::ToggleFocus() { SamuraiCamera->ToggleFocus(); }
void ASamuraiCharacter::FocusPrevious() { SamuraiCamera->CycleFocus(-1.f); }
void ASamuraiCharacter::FocusNext() { SamuraiCamera->CycleFocus(1.f); }
void ASamuraiCharacter::RecenterCamera() { SamuraiCamera->Recenter(); }
void ASamuraiCharacter::ToggleDebug() { bShowMovementDebug = !bShowMovementDebug; }
void ASamuraiCharacter::JumpPressed() { if (Combat) Combat->RequestAction(ESamuraiActionId::Jump); }
void ASamuraiCharacter::JumpReleased() { if (Combat) Combat->ReleaseAction(ESamuraiActionId::Jump); StopJumping(); }
void ASamuraiCharacter::LightAttackPressed() { if (Combat) Combat->RequestLightAttack(); }
void ASamuraiCharacter::SkillPressed() { if (Combat) Combat->RequestAction(ESamuraiActionId::Skill); }
void ASamuraiCharacter::BlockPressed() { if (Combat) Combat->RequestAction(ESamuraiActionId::Block); }
void ASamuraiCharacter::BlockReleased() { if (Combat) Combat->ReleaseAction(ESamuraiActionId::Block); }
void ASamuraiCharacter::ToggleGuardPractice()
{
    ASamuraiTrainingTarget* Selected = Cast<ASamuraiTrainingTarget>(SamuraiCamera->GetFocusTarget());
    float Nearest = TNumericLimits<float>::Max();
    if (!Selected)
        for (TActorIterator<ASamuraiTrainingTarget> It(GetWorld()); It; ++It)
        {
            const float Distance = FVector::DistSquared(GetActorLocation(), It->GetActorLocation());
            if (!It->bIsDead && Distance < Nearest) { Selected = *It; Nearest = Distance; }
        }
    if (!Selected) return;
    const bool bEnable = !Selected->IsGuardPracticeEnabled();
    for (TActorIterator<ASamuraiTrainingTarget> It(GetWorld()); It; ++It) It->SetGuardPracticeEnabled(false);
    Selected->SetGuardPracticeEnabled(bEnable);
}
void ASamuraiCharacter::DodgePressed()
{
    if (!Combat) return;
    const FRotator Yaw(0.f, Controller ? Controller->GetControlRotation().Yaw : GetActorRotation().Yaw, 0.f);
    FVector Direction = FRotationMatrix(Yaw).GetUnitAxis(EAxis::X) * MoveInput.Y
        + FRotationMatrix(Yaw).GetUnitAxis(EAxis::Y) * MoveInput.X;
    if (!Direction.Normalize()) Direction = GetActorForwardVector();
    Combat->RequestAction(ESamuraiActionId::Dodge, Direction);
}
