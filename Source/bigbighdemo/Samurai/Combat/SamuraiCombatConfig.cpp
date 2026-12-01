#include "SamuraiCombatConfig.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"

ESamuraiActionResponse FSamuraiCancelRule::ForLayer(ESamuraiActionLayer Layer) const
{
    switch (Layer)
    {
    case ESamuraiActionLayer::Locomotion: return Locomotion;
    case ESamuraiActionLayer::Basic: return Basic;
    case ESamuraiActionLayer::Skill: return Skill;
    case ESamuraiActionLayer::Defense: return Defense;
    default: return ESamuraiActionResponse::Deny;
    }
}

bool SamuraiCombat::IsLight(ESamuraiActionId Action)
{
    return Action == ESamuraiActionId::Light1 || Action == ESamuraiActionId::Light2 || Action == ESamuraiActionId::Light3 || Action == ESamuraiActionId::Light4;
}

ESamuraiActionId SamuraiCombat::NextLight(ESamuraiActionId Action)
{
    if (Action == ESamuraiActionId::Light1) return ESamuraiActionId::Light2;
    if (Action == ESamuraiActionId::Light2) return ESamuraiActionId::Light3;
    return ESamuraiActionId::Light1;
}

FName SamuraiCombat::ActionName(ESamuraiActionId Action)
{
    static const FName Names[] = { TEXT("None"), TEXT("Move"), TEXT("Jump"), TEXT("Light1"), TEXT("Light2"), TEXT("Light3"), TEXT("Skill"), TEXT("Block"), TEXT("Dodge"), TEXT("Parry"), TEXT("Counter"), TEXT("Light4") };
    const int32 Index = static_cast<int32>(Action);
    return Index >= 0 && Index < UE_ARRAY_COUNT(Names) ? Names[Index] : NAME_None;
}

USamuraiCombatConfig::USamuraiCombatConfig()
{
    for (uint8 Layer = 0; Layer < 4; ++Layer)
    {
        for (uint8 Phase = 1; Phase <= 3; ++Phase)
        {
            FSamuraiCancelRule& Row = CancelMatrix.AddDefaulted_GetRef();
            Row.CurrentLayer = static_cast<ESamuraiActionLayer>(Layer);
            Row.CurrentPhase = static_cast<ESamuraiActionPhase>(Phase);
            Row.Locomotion = ESamuraiActionResponse::Deny;
            Row.Basic = Layer < 1 ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Deny;
            Row.Skill = Layer < 2 ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Deny;
            Row.Defense = Layer < 3 ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Deny;
            if (Layer == 1) Row.Basic = Phase == 3 ? ESamuraiActionResponse::Interrupt : ESamuraiActionResponse::Buffer;
            if (Layer == 1 && Phase == 3) Row.Locomotion = ESamuraiActionResponse::Interrupt;
            if (Layer == 2 && Phase == 3) Row.Skill = ESamuraiActionResponse::Interrupt;
        }
    }
}

void USamuraiCombatConfig::BuildDefaultActions()
{
    if (!Actions.IsEmpty()) return;
    auto Add = [this](ESamuraiActionId Id, ESamuraiActionLayer Layer, float Windup, float Active, float Recovery, const TCHAR* Asset, float Damage, bool bMove)
    {
        USamuraiActionConfig* Action = NewObject<USamuraiActionConfig>(this);
        Action->Id = Id;
        Action->Layer = Layer;
        Action->WindupDuration = Windup;
        Action->ActiveDuration = Active;
        Action->RecoveryDuration = Recovery;
        Action->Damage = Damage;
        Action->bAllowMovement = bMove;
        Action->bAllowRecoveryMoveCancel = Layer == ESamuraiActionLayer::Basic;
        Action->bScanWeapon = Damage > 0.f;
        Action->bUseMontageHitWindows = Action->bScanWeapon;
        Action->bRequireAnimationRootMotion = SamuraiCombat::IsLight(Id) || Id == ESamuraiActionId::Skill;
        if (Asset) Action->Animation = TSoftObjectPtr<UAnimSequence>(FSoftObjectPath(Asset));
        Actions.Add(Action);
        return Action;
    };
    Add(ESamuraiActionId::Move, ESamuraiActionLayer::Locomotion, 0.01f, 1.f, 0.06f, nullptr, 0.f, true);
    Add(ESamuraiActionId::Jump, ESamuraiActionLayer::Locomotion, 0.01f, 1.f, 0.08f, nullptr, 0.f, true);
    Add(ESamuraiActionId::Light1, ESamuraiActionLayer::Basic, 0.18f, 0.34f, 1.21336f,
        TEXT("/Game/SamuraiCombat/Animations/A_Light1_Root.A_Light1_Root"), 22.f, false);
    Add(ESamuraiActionId::Light2, ESamuraiActionLayer::Basic, 0.16f, 0.312f, 1.10136f,
        TEXT("/Game/SamuraiCombat/Animations/A_Light2_Root.A_Light2_Root"), 26.f, false);
    Add(ESamuraiActionId::Light3, ESamuraiActionLayer::Basic, 0.24f, 0.42f, 1.34f,
        TEXT("/Game/SamuraiCombat/Animations/A_Light3_Root.A_Light3_Root"), 36.f, false);
    Add(ESamuraiActionId::Skill, ESamuraiActionLayer::Skill, 0.46f, 0.55f, 1.31f,
        TEXT("/Game/SamuraiCombat/Animations/A_Skill_Root.A_Skill_Root"), 55.f, false);
    Add(ESamuraiActionId::Block, ESamuraiActionLayer::Defense, 0.06f, 1.f, 0.14f,
        TEXT("/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Defense/Inplace/GhostSamurai_DefenseL_Loop_Inplace.GhostSamurai_DefenseL_Loop_Inplace"), 0.f, true)->AnimationPlayRate = 1.f;
    USamuraiActionConfig* Dodge = Add(ESamuraiActionId::Dodge, ESamuraiActionLayer::Defense, 0.04f, 0.34f, 0.22f,
        TEXT("/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Dodge/Inplace/GhostSamurai_APose_Dodge_F_Inplace.GhostSamurai_APose_Dodge_F_Inplace"), 0.f, false);
    Dodge->AnimationPlayRate = 1.33333f / 0.85f;
    const auto MontagePath = [](const TCHAR* Name)
    {
        return TSoftObjectPtr<UAnimMontage>(FSoftObjectPath(FString::Printf(TEXT("/Game/SamuraiCombat/Montages/%s.%s"), Name, Name)));
    };
    FindAction(ESamuraiActionId::Light1)->Montage = MontagePath(TEXT("AM_Light1"));
    FindAction(ESamuraiActionId::Light2)->Montage = MontagePath(TEXT("AM_Light2"));
    FindAction(ESamuraiActionId::Light3)->Montage = MontagePath(TEXT("AM_Light3"));
    FindAction(ESamuraiActionId::Skill)->Montage = MontagePath(TEXT("AM_Skill"));
    FindAction(ESamuraiActionId::Skill)->bAllowRecoveryMoveCancel = true;
    Dodge->Montage = MontagePath(TEXT("AM_DodgeF"));
    Dodge->DodgeBackwardMontage = MontagePath(TEXT("AM_DodgeB"));
    Dodge->DodgeLeftMontage = MontagePath(TEXT("AM_DodgeL"));
    Dodge->DodgeRightMontage = MontagePath(TEXT("AM_DodgeR"));
    USamuraiActionConfig* Parry = Add(ESamuraiActionId::Parry, ESamuraiActionLayer::Defense, .10f, .20f, .50f,
        TEXT("/Game/SamuraiCombat/Animations/A_Parry_Root.A_Parry_Root"), 0.f, false);
    Parry->AnimationPlayRate = 1.f;
    Parry->Montage = MontagePath(TEXT("AM_Parry"));
    Parry->bRequireAnimationRootMotion = true;
    FindAction(ESamuraiActionId::Block)->bAllowRecoveryMoveCancel = true;
    USamuraiActionConfig* Counter = Add(ESamuraiActionId::Counter, ESamuraiActionLayer::Skill, .39f, .97f, 1.80667f,
        TEXT("/Game/SamuraiCombat/Animations/A_Counter_Root.A_Counter_Root"), 40.f, false);
    Counter->AnimationPlayRate = 1.f;
    Counter->Montage = MontagePath(TEXT("AM_Counter"));
    Counter->bRequireAnimationRootMotion = true;
    Counter->bAllowRecoveryMoveCancel = true;
    Counter->BlendIn = .065f;
    Counter->BlendOut = .16f;
    USamuraiActionConfig* Finisher = Add(ESamuraiActionId::Light4, ESamuraiActionLayer::Basic, .4f, .35f, 1.35f,
        TEXT("/Game/SamuraiCombat/Animations/A_Light4_Root.A_Light4_Root"), 60.f, false);
    Finisher->Montage = MontagePath(TEXT("AM_Light4"));
    Finisher->AnimationPlayRate = 1.25f;
    Finisher->BlendIn = .09f;
    Finisher->BlendOut = .14f;
    Finisher->WindupTurnRate = 540.f;
    Finisher->WindupSteerFraction = .8f;
    Finisher->MaxWindupTurnDegrees = 180.f;
    GuardHitMontages = { MontagePath(TEXT("AM_GuardHit01")), MontagePath(TEXT("AM_GuardHit02")) };
}

USamuraiActionConfig* USamuraiCombatConfig::FindAction(ESamuraiActionId Id) const
{
    for (USamuraiActionConfig* Action : Actions) if (Action && Action->Id == Id) return Action;
    return nullptr;
}

ESamuraiActionResponse USamuraiCombatConfig::Evaluate(ESamuraiActionLayer Layer, ESamuraiActionPhase Phase, ESamuraiActionLayer Incoming) const
{
    if (Phase == ESamuraiActionPhase::None) return ESamuraiActionResponse::Interrupt;
    for (const FSamuraiCancelRule& Row : CancelMatrix)
        if (Row.CurrentLayer == Layer && Row.CurrentPhase == Phase) return Row.ForLayer(Incoming);
    return ESamuraiActionResponse::Deny;
}
