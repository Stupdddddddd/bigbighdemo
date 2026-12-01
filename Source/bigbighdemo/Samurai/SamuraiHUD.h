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
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|HUD") float PlayerHealthFraction = 1.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|HUD") float PlayerEnergyFraction = 0.f;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|HUD") FVector2D PlayerHealthPanelPosition;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Transient, Category="Samurai|HUD") FVector2D PlayerHealthPanelSize;
private:
    void DrawPlayerHealth(const class ASamuraiCharacter* Character, float Scale);
    TWeakObjectPtr<APawn> HealthPawn;
    float HealthTrailFraction = 1.f;
    double HealthTrailHoldUntil = 0.;
    TWeakObjectPtr<APawn> FeedbackPawn;
    int32 ObservedTapParries = 0;
    double TapParryFeedbackUntil = 0.;
};
