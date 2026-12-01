#include "SamuraiHUD.h"
#include "SamuraiGameMode.h"
#include "SamuraiCharacter.h"
#include "SamuraiCameraComponent.h"
#include "Combat/SamuraiCombatComponent.h"
#include "Combat/SamuraiCombatAttributeSet.h"
#include "Combat/SamuraiEnergyComponent.h"
#include "Combat/SamuraiGameplayAbility.h"
#include "Combat/SamuraiTrainingTarget.h"
#include "Enemy/SamuraiEnemyCharacter.h"
#include "Enemy/SamuraiEnemyAttackComponent.h"
#include "Enemy/SamuraiEnemyAIController.h"
#include "Enemy/SamuraiEnemyMove.h"
#include "Enemy/SamuraiEnemyConfig.h"
#include "Animation/AnimMontage.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

void ASamuraiHUD::DrawPlayerHealth(const ASamuraiCharacter* Character, float Scale)
{
    if (!Character->CombatAttributes) return;
    const float Maximum = FMath::Max(1.f, Character->CombatAttributes->GetMaxHealth());
    const float Health = FMath::Clamp(Character->CombatAttributes->GetHealth(), 0.f, Maximum);
    const float Fraction = Health / Maximum;
    const double Now = GetWorld()->GetRealTimeSeconds();
    if (HealthPawn.Get() != Character)
    {
        HealthPawn = const_cast<ASamuraiCharacter*>(Character);
        PlayerHealthFraction = HealthTrailFraction = Fraction;
        HealthTrailHoldUntil = 0.;
    }
    if (Fraction < PlayerHealthFraction) HealthTrailHoldUntil = Now + .3;
    if (Fraction > HealthTrailFraction) HealthTrailFraction = Fraction;
    if (Now >= HealthTrailHoldUntil)
        HealthTrailFraction = FMath::FInterpConstantTo(HealthTrailFraction, Fraction, GetWorld()->GetDeltaSeconds(), .7f);
    PlayerHealthFraction = Fraction;
    PlayerHealthPanelSize = FVector2D(FMath::Min(300.f * Scale, Canvas->ClipX * .35f), 68.f * Scale);
    PlayerHealthPanelPosition = FVector2D(22.f, Canvas->ClipY - 88.f * Scale);
    const float X = PlayerHealthPanelPosition.X, Y = PlayerHealthPanelPosition.Y;
    const float Width = PlayerHealthPanelSize.X;
    DrawRect(FLinearColor(.025f,.03f,.04f,.88f), X, Y, Width, PlayerHealthPanelSize.Y);
    DrawRect(FLinearColor(.65f,.12f,.12f), X, Y, 3.f * Scale, PlayerHealthPanelSize.Y);
    const FString Value = FString::Printf(TEXT("%.0f / %.0f"), Health, Maximum);
    float TextWidth = 0.f, TextHeight = 0.f;
    GetTextSize(Value, TextWidth, TextHeight, GEngine->GetSmallFont(), Scale);
    DrawText(Value, FLinearColor(.94f,.94f,.9f), X+Width-16.f*Scale-TextWidth, Y+9.f*Scale, GEngine->GetSmallFont(), Scale);
    const float BarX = X+16.f*Scale, BarY = Y+28.f*Scale, BarWidth = Width-32.f*Scale, BarHeight = 12.f*Scale;
    DrawRect(FLinearColor(.16f,.17f,.18f), BarX-Scale, BarY-Scale, BarWidth+2.f*Scale, BarHeight+2.f*Scale);
    DrawRect(FLinearColor(.06f,.06f,.07f), BarX, BarY, BarWidth, BarHeight);
    DrawRect(FLinearColor(.85f,.55f,.28f), BarX, BarY, BarWidth*HealthTrailFraction, BarHeight);
    DrawRect(Fraction <= .25f ? FLinearColor(.95f,.23f,.12f) : FLinearColor(.75f,.13f,.16f), BarX, BarY, BarWidth*Fraction, BarHeight);
    DrawRect(FLinearColor(1.f,.65f,.55f,.45f), BarX, BarY, BarWidth*Fraction, Scale);
    PlayerEnergyFraction = Character->Energy ? Character->Energy->GetEnergyFraction() : 0.f;
    const int32 Tier = Character->Energy ? Character->Energy->GetTier() : 0;
    const float EnergyY = Y+48.f*Scale, EnergyH=8.f*Scale;
    DrawRect(FLinearColor(.18f,.15f,.10f),BarX-Scale,EnergyY-Scale,BarWidth+2.f*Scale,EnergyH+2.f*Scale);
    DrawRect(FLinearColor(.055f,.045f,.035f),BarX,EnergyY,BarWidth,EnergyH);
    const FLinearColor EnergyColor=Tier==2 ? FLinearColor(1.f,.62f,.12f) : (Tier==1 ? FLinearColor(.94f,.18f,.08f) : FLinearColor(.56f,.43f,.18f));
    DrawRect(EnergyColor,BarX,EnergyY,BarWidth*PlayerEnergyFraction,EnergyH);
    DrawRect(FLinearColor(1.f,.85f,.48f,.65f),BarX,EnergyY,BarWidth*PlayerEnergyFraction,Scale);
    for (int32 I=1; I<=2; ++I) DrawRect(FLinearColor(.9f,.78f,.55f,.8f),BarX+BarWidth*I/3.f,EnergyY-2.f*Scale,Scale,EnergyH+4.f*Scale);
}

void ASamuraiHUD::DrawHUD()
{
    Super::DrawHUD();
    if (const ASamuraiGameMode* Mode=GetWorld()->GetAuthGameMode<ASamuraiGameMode>())
        if (Mode->bBattleResolved) return;
    const ASamuraiCharacter* Character = PlayerOwner ? Cast<ASamuraiCharacter>(PlayerOwner->GetPawn()) : nullptr;
    if (!Canvas || !Character) return;
    const FLinearColor Ivory(0.9f, 0.92f, 0.9f);
    const FLinearColor Accent(0.35f, 0.85f, 0.75f);
    const float Scale = FMath::Clamp(Canvas->ClipY / 900.f, 0.75f, 1.35f);
    const FString Mode = Character->IsFocusMoving() ? TEXT("FOCUS / ORBIT") : TEXT("FREE / EXPLORE");
    const FString Gait = Character->Combat && Character->Combat->IsGuarding() ? TEXT("GUARD") : Character->bSprintHeld ? TEXT("SPRINT") : Character->bWalkToggled ? TEXT("WALK") : TEXT("RUN");
    if (Character->bShowMovementDebug)
        DrawText(Mode + TEXT("   -   ") + Gait, Accent, 37.f, 59.f * Scale, GEngine->GetSmallFont(), Scale);
    DrawPlayerHealth(Character, Scale);

    if (Character->bShowMovementDebug)
        DrawRect(FLinearColor(0,0,0,0.7f), 22.f, 110.f, 465.f, 390.f);

    if (const AActor* Target = Character->SamuraiCamera->GetFocusTarget())
    {
        // Canvas projection uses the same constrained view rectangle as DrawHUD.
        // PlayerController screen coordinates include viewport offsets/letterboxing.
        const FVector Projected = Project(Character->SamuraiCamera->GetFocusPoint(), true);
        FVector2D Screen(Projected.X, Projected.Y);
        if (Projected.Z > 0.f)
        {
            constexpr float Radius = 9.f;
            DrawLine(Screen.X-Radius, Screen.Y, Screen.X, Screen.Y-Radius, Accent, 2.f);
            DrawLine(Screen.X, Screen.Y-Radius, Screen.X+Radius, Screen.Y, Accent, 2.f);
            DrawLine(Screen.X+Radius, Screen.Y, Screen.X, Screen.Y+Radius, Accent, 2.f);
            DrawLine(Screen.X, Screen.Y+Radius, Screen.X-Radius, Screen.Y, Accent, 2.f);
            if (const ASamuraiTrainingTarget* Dummy = Cast<ASamuraiTrainingTarget>(Target))
            {
                if (Dummy->IsGuardPracticeEnabled()) DrawText(TEXT("GUARD PRACTICE"), FLinearColor(1.f,.6f,.15f), Screen.X-48.f, Screen.Y-50.f, GEngine->GetSmallFont());
                DrawRect(FLinearColor(0,0,0,0.8f), Screen.X-40.f, Screen.Y-30.f, 80.f, 5.f);
                DrawRect(Accent, Screen.X-40.f, Screen.Y-30.f,
                    80.f * FMath::Clamp(Dummy->GetHealth()/FMath::Max(1.f,Dummy->GetMaxHealth()),0.f,1.f), 5.f);
            }
            if (const ASamuraiEnemyCharacter* Enemy = Cast<ASamuraiEnemyCharacter>(Target))
            {
                const FVector HealthScreen = Project(Enemy->GetHealthBarPoint(), true);
                Screen = FVector2D(HealthScreen.X, HealthScreen.Y + 30.f);
                DrawRect(FLinearColor(0,0,0,.8f), Screen.X-60.f, Screen.Y-30.f, 120.f, 6.f);
                DrawRect(FLinearColor(.85f,.25f,.15f), Screen.X-60.f, Screen.Y-30.f,
                    120.f * FMath::Clamp(Enemy->GetHealth()/FMath::Max(1.f, Enemy->GetMaxHealth()),0.f,1.f), 6.f);
                if (Character->bShowMovementDebug && Enemy->Attacks)
                {
                    const USamuraiEnemyMove* Move = Enemy->Attacks->GetCurrentMove();
                    DrawText(FString::Printf(TEXT("%s %.3fs | LMB %s / RMB %s"),
                        *GetNameSafe(Move), Enemy->Attacks->GetSourceTime(),
                        Enemy->Attacks->IsPrecisionParryWindowOpen() ? TEXT("OPEN") : TEXT("CLOSED"),
                        Enemy->Attacks->IsTapParryWindowOpen() ? TEXT("OPEN") : TEXT("CLOSED")),
                        Accent, 35.f, 395.f, GEngine->GetSmallFont());
                    if (const ASamuraiEnemyAIController* AI = Cast<ASamuraiEnemyAIController>(Enemy->GetController()))
                    {
                        DrawText(FString::Printf(TEXT("BOSS %s / %s / %s"),
                            *UEnum::GetDisplayValueAsText(AI->EncounterState).ToString(),
                            *UEnum::GetDisplayValueAsText(AI->CombatState).ToString(),
                            *UEnum::GetDisplayValueAsText(Enemy->Attacks->GetAttackPhase()).ToString()),
                            Ivory, 35.f, 415.f, GEngine->GetSmallFont());
                        DrawText(FString::Printf(TEXT("%s | %.2fs | remaining %.2fs | %.0f cm"),
                            *AI->LastTransitionReason.ToString(), AI->StateElapsed,
                            FMath::Max(0., AI->StateDeadline - GetWorld()->GetTimeSeconds()), AI->DistanceToTarget),
                            Accent, 35.f, 435.f, GEngine->GetSmallFont());
                        DrawText(FString::Printf(TEXT("Observe %s | ready in %.2fs"),
                            *UEnum::GetDisplayValueAsText(AI->PendingPlayerCue).ToString(),
                            FMath::Max(0., AI->PlayerCueReadyAt - GetWorld()->GetTimeSeconds())),
                            Ivory, 35.f, 455.f, GEngine->GetSmallFont());
                        DrawText(FString::Printf(TEXT("Response %s #%d | root x%.2f | orbit %.0f cm"),
                            *UEnum::GetDisplayValueAsText(AI->LastPlayerResponse).ToString(), AI->PlayerResponseCount,
                            Enemy->Attacks->CommittedRootMotionScale, AI->StrafeTravelDistance),
                            Accent, 35.f, 475.f, GEngine->GetSmallFont());
                    }
                }
            }
        }
    }
    if (Character->Combat && Character->Combat->IsPrecisionDefenseHolding())
        DrawText(TEXT("PRECISION DEFENSE"), FLinearColor(1.f,.82f,.3f), Canvas->ClipX*.5f-80.f, Canvas->ClipY*.28f, GEngine->GetMediumFont(), Scale);
    if (Character->Combat)
    {
        if (FeedbackPawn.Get() != Character)
        {
            FeedbackPawn = const_cast<ASamuraiCharacter*>(Character);
            ObservedTapParries = Character->Combat->TapParryCount;
            TapParryFeedbackUntil = 0.;
        }
        if (Character->Combat->TapParryCount > ObservedTapParries)
        {
            ObservedTapParries = Character->Combat->TapParryCount;
            TapParryFeedbackUntil = GetWorld()->GetTimeSeconds() + .45;
        }
        if (GetWorld()->GetTimeSeconds() < TapParryFeedbackUntil)
            DrawText(TEXT("DEFLECT"), Accent, Canvas->ClipX*.5f-35.f, Canvas->ClipY*.32f, GEngine->GetMediumFont(), Scale);
    }
    if (Character->bShowMovementDebug)
    {
        const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
        const FString Debug = FString::Printf(TEXT("Speed %.0f / %.0f cm/s\nInput %.2f  %.2f\nYaw %.1f  Camera %.1f\n%s | %s\nGhostSamurai locomotion / CMC collision"),
            Character->GetVelocity().Size2D(), Character->GetDesiredMaxSpeed(), Character->MoveInput.X, Character->MoveInput.Y,
            Character->GetActorRotation().Yaw, Character->SamuraiCamera->GetViewYaw(),
            Movement->IsFalling() ? TEXT("AIR") : TEXT("GROUND"),
            *GetNameSafe(Character->GetMesh()->GetAnimInstance()));
        DrawText(Debug, Ivory, 35.f, 120.f, GEngine->GetSmallFont());
        if (const USamuraiCombatComponent* Combat = Character->Combat)
        {
            const FString State = FString::Printf(TEXT("GAS %s / %s\nBuffer %s | Blade %s | Hits %d"),
                *UEnum::GetDisplayValueAsText(Combat->GetCurrentAction()).ToString(), *UEnum::GetDisplayValueAsText(Combat->GetCurrentPhase()).ToString(),
                *UEnum::GetDisplayValueAsText(Combat->GetBufferedAction()).ToString(), Combat->IsWeaponScanning() ? TEXT("ON") : TEXT("OFF"), Combat->DamageApplicationCount);
            DrawText(State, Accent, 35.f, 245.f, GEngine->GetSmallFont());
            DrawText(FString::Printf(TEXT("RMB %s %.2fs / LMB %.2fs | Deflects %d | Precision %d"),
                Combat->IsTapParryWindowOpen() ? TEXT("OPEN") : TEXT("CLOSED"),
                Combat->GetTapParryWindowSeconds(), Combat->GetPrecisionParryWindowSeconds(),
                Combat->TapParryCount, Combat->PrecisionDefenseCount),
                Accent, 35.f, 375.f, GEngine->GetSmallFont());
            if (const USamuraiGameplayAbility* Ability = Combat->GetActiveAbility())
            {
                const UAnimMontage* Montage = Ability->GetActionMontage();
                if (Montage)
                {
                    const float Position = Ability->GetMontagePosition();
                    const float Length = FMath::Max(.001f, Montage->GetPlayLength());
                    DrawText(FString::Printf(TEXT("%s  %.3fs | Phase %.0f%%"), *Montage->GetName(), Position,
                        Ability->GetPhaseProgress()*100.f), Ivory, 35.f, 294.f, GEngine->GetSmallFont());
                    DrawRect(FLinearColor(.15f,.16f,.18f), 35.f, 326.f, 420.f, 7.f);
                    DrawRect(Accent, 35.f, 326.f, 420.f * FMath::Clamp(Position/Length,0.f,1.f), 7.f);
                    DrawText(FString::Printf(TEXT("Hit group %s x%.2f | Animation root %s"),
                        *Combat->GetActiveHitGroup().ToString(), Combat->GetDamageWindowMultiplier(),
                        Montage->HasRootMotion() ? TEXT("ON") : TEXT("OFF")), Accent, 35.f, 345.f, GEngine->GetSmallFont());
                }
            }
        }
    }
}
