#pragma once

#include "CoreMinimal.h"
#include "SamuraiBossTypes.generated.h"

/** Encounter intent outlives a single attack. Busy execution defers loss/leash exits. */
UENUM(BlueprintType)
enum class ESamuraiBossEncounterState : uint8 { Dormant, Engaged, Investigating, Returning, Disabled, Dead };

/** Tactical ownership. Attack and Reaction observe the pawn's independent execution lease. */
UENUM(BlueprintType)
enum class ESamuraiBossCombatState : uint8 { None, Alert, Assess, Approach, Reposition, Orbit, Attack, Reaction };

/** Visible, already-executed player behavior. These are observations, never input intentions. */
UENUM(BlueprintType)
enum class ESamuraiBossPlayerCue : uint8 { None, SustainedGuard, AttackCommitted, AttackRecovery, Retreat, RepeatedTap };
