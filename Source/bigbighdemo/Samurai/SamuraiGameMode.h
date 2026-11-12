#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SamuraiGameMode.generated.h"

UCLASS(Blueprintable)
class BIGBIGHDEMO_API ASamuraiGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ASamuraiGameMode();
    virtual void BeginPlay() override;
};
