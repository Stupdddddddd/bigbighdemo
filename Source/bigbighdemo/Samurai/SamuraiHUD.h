#pragma once
#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "SamuraiHUD.generated.h"

UCLASS()
class BIGBIGHDEMO_API ASamuraiHUD : public AHUD
{
    GENERATED_BODY()
public:
    virtual void DrawHUD() override;
};
