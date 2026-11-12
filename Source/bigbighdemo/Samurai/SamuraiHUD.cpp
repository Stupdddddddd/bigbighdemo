#include "SamuraiHUD.h"
#include "SamuraiCharacter.h"
#include "SamuraiCameraComponent.h"
#include "Combat/SamuraiCombatComponent.h"
#include "Combat/SamuraiGameplayAbility.h"
#include "Combat/SamuraiTrainingTarget.h"
#include "Animation/AnimMontage.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

void ASamuraiHUD::DrawHUD()
{
    Super::DrawHUD();
    const ASamuraiCharacter* Character = PlayerOwner ? Cast<ASamuraiCharacter>(PlayerOwner->GetPawn()) : nullptr;
    if (!Canvas || !Character) return;
    const FLinearColor Ivory(0.9f, 0.92f, 0.9f);
    const FLinearColor Accent(0.35f, 0.85f, 0.75f);
    const float Scale = FMath::Clamp(Canvas->ClipY / 900.f, 0.75f, 1.35f);
    DrawRect(FLinearColor(0.025f,0.035f,0.045f,0.72f), 22.f, 20.f, 284.f * Scale, 76.f * Scale);
    DrawRect(Accent, 22.f, 20.f, 3.f, 76.f * Scale);
    DrawText(TEXT("SAMURAI  /  COMBAT LAB"), Ivory, 37.f, 29.f, GEngine->GetMediumFont(), Scale);
    const FString Mode = Character->IsFocusMoving() ? TEXT("FOCUS / ORBIT") : TEXT("FREE / EXPLORE");
    const FString Gait = Character->Combat && Character->Combat->IsGuarding() ? TEXT("GUARD") : Character->bSprintHeld ? TEXT("SPRINT") : Character->bWalkToggled ? TEXT("WALK") : TEXT("RUN");
    DrawText(Mode + TEXT("   -   ") + Gait, Accent, 37.f, 59.f * Scale, GEngine->GetSmallFont(), Scale);
    DrawRect(FLinearColor(0.025f,0.035f,0.045f,0.74f), 22.f, Canvas->ClipY - 88.f * Scale, FMath::Min(Canvas->ClipX - 44.f, 1230.f * Scale), 68.f * Scale);
    DrawText(TEXT("LMB Combo   F Skill   RMB Hold block   Alt Dodge   MMB Focus   Q/E Switch   F1 Details"), Ivory,
        35.f, Canvas->ClipY - 77.f * Scale, GEngine->GetSmallFont(), Scale);
    DrawText(TEXT("WASD Move   Shift Sprint   Ctrl Walk   Space Jump   R Recenter   RMB+LMB Parry   T Guard practice"), Ivory,
        35.f, Canvas->ClipY - 57.f * Scale, GEngine->GetSmallFont(), Scale * 0.9f);
    DrawText(TEXT("GAMEPAD: X Combo | RB Skill | LT Block | B Dodge | A Jump | LB Sprint | R3 Focus | Y Recenter"), FLinearColor(0.65f,0.72f,0.74f),
        35.f, Canvas->ClipY - 38.f * Scale, GEngine->GetSmallFont(), Scale * 0.85f);

    if (const AActor* Target = Character->SamuraiCamera->GetFocusTarget())
    {
        FVector2D Screen;
        if (PlayerOwner->ProjectWorldLocationToScreen(Target->GetActorLocation() + FVector(0,0,110), Screen))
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
        }
    }
    if (Character->Combat && Character->Combat->IsPrecisionDefenseHolding())
        DrawText(TEXT("PRECISION DEFENSE"), FLinearColor(1.f,.82f,.3f), Canvas->ClipX*.5f-80.f, Canvas->ClipY*.28f, GEngine->GetMediumFont(), Scale);
    if (Character->bShowMovementDebug)
    {
        const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
        const FString Debug = FString::Printf(TEXT("Speed %.0f / %.0f cm/s\nInput %.2f  %.2f\nYaw %.1f  Camera %.1f\n%s | %s\nGhostSamurai locomotion / CMC collision"),
            Character->GetVelocity().Size2D(), Character->GetDesiredMaxSpeed(), Character->MoveInput.X, Character->MoveInput.Y,
            Character->GetActorRotation().Yaw, Character->SamuraiCamera->GetViewYaw(),
            Movement->IsFalling() ? TEXT("AIR") : TEXT("GROUND"),
            *GetNameSafe(Character->GetMesh()->GetAnimInstance()));
        DrawRect(FLinearColor(0,0,0,0.7f), 22.f, 110.f, 465.f, 270.f);
        DrawText(Debug, Ivory, 35.f, 120.f, GEngine->GetSmallFont());
        if (const USamuraiCombatComponent* Combat = Character->Combat)
        {
            const FString State = FString::Printf(TEXT("GAS %s / %s\nBuffer %s | Blade %s | Hits %d"),
                *UEnum::GetDisplayValueAsText(Combat->GetCurrentAction()).ToString(), *UEnum::GetDisplayValueAsText(Combat->GetCurrentPhase()).ToString(),
                *UEnum::GetDisplayValueAsText(Combat->GetBufferedAction()).ToString(), Combat->IsWeaponScanning() ? TEXT("ON") : TEXT("OFF"), Combat->DamageApplicationCount);
            DrawText(State, Accent, 35.f, 245.f, GEngine->GetSmallFont());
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
