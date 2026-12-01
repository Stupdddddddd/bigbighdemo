#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SamuraiGameMode.generated.h"
class USamuraiBattleResultWidget;

UCLASS(Blueprintable)
class BIGBIGHDEMO_API ASamuraiGameMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    ASamuraiGameMode();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    void NotifyCombatDeath(AActor* Victim);
    UFUNCTION(BlueprintCallable, Category="Battle") void RestartBattle();
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Battle") bool bEnableBattleResults = true;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Battle") bool bBattleResolved = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Battle") bool bPlayerWon = false;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Battle") TObjectPtr<USamuraiBattleResultWidget> ResultWidget;
private:
    void ResolveBattle();
    double ResolvedAt = -1.;
    bool bRestarting = false;
};
