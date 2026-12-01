#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SamuraiBattleResultWidget.generated.h"

UCLASS()
class BIGBIGHDEMO_API USamuraiBattleResultWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    UPROPERTY(BlueprintReadOnly, Category="Battle") bool bVictory = false;
    UFUNCTION(BlueprintCallable, Category="Battle") void Rematch();
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};
