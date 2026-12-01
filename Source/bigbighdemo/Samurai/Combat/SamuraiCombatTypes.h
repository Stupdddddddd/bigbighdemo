#pragma once

#include "CoreMinimal.h"
#include "SamuraiCombatTypes.generated.h"

UENUM(BlueprintType)
enum class ESamuraiActionId : uint8 { None, Move, Jump, Light1, Light2, Light3, Skill, Block, Dodge, Parry, Counter, Light4 };

UENUM(BlueprintType)
enum class ESamuraiActionLayer : uint8 { Locomotion, Basic, Skill, Defense };

UENUM(BlueprintType)
enum class ESamuraiActionPhase : uint8 { None, Windup, Active, Recovery };

UENUM(BlueprintType)
enum class ESamuraiActionResponse : uint8 { Deny, Buffer, Interrupt };

/** One current-layer/current-phase row; columns select the incoming action's layer. */
USTRUCT(BlueprintType)
struct BIGBIGHDEMO_API FSamuraiCancelRule
{
    GENERATED_BODY()
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESamuraiActionLayer CurrentLayer = ESamuraiActionLayer::Locomotion;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESamuraiActionPhase CurrentPhase = ESamuraiActionPhase::Windup;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESamuraiActionResponse Locomotion = ESamuraiActionResponse::Deny;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESamuraiActionResponse Basic = ESamuraiActionResponse::Deny;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESamuraiActionResponse Skill = ESamuraiActionResponse::Deny;
    UPROPERTY(EditAnywhere, BlueprintReadWrite) ESamuraiActionResponse Defense = ESamuraiActionResponse::Deny;
    ESamuraiActionResponse ForLayer(ESamuraiActionLayer Layer) const;
};

namespace SamuraiCombat
{
    BIGBIGHDEMO_API bool IsLight(ESamuraiActionId Action);
    BIGBIGHDEMO_API ESamuraiActionId NextLight(ESamuraiActionId Action);
    BIGBIGHDEMO_API FName ActionName(ESamuraiActionId Action);
}
