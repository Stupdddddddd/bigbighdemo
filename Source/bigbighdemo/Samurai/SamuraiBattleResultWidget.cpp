#include "SamuraiBattleResultWidget.h"
#include "SamuraiGameMode.h"
#include "Engine/World.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Input/SButton.h"

TSharedRef<SWidget> USamuraiBattleResultWidget::RebuildWidget()
{
    return SNew(SBorder)
        .BorderImage(FCoreStyle::Get().GetBrush("WhiteBrush"))
        .BorderBackgroundColor(FLinearColor(0.f,0.f,0.f,.32f))
        .HAlign(HAlign_Center).VAlign(VAlign_Center)
        [ SNew(SVerticalBox)
          +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0,0,0,30)
          [ SNew(STextBlock).Text(FText::FromString(bVictory ? TEXT("胜利") : TEXT("失败")))
            .Font(FCoreStyle::GetDefaultFontStyle("Bold",64))
            .ColorAndOpacity(FLinearColor(.92f,.92f,.92f)).ShadowOffset(FVector2D(0,3)) ]
          +SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
          [ SNew(SBox).WidthOverride(220).HeightOverride(64)
            [ SNew(SButton).HAlign(HAlign_Center).VAlign(VAlign_Center)
              .OnClicked_Lambda([WeakThis=TWeakObjectPtr<USamuraiBattleResultWidget>(this)]()
              { if (WeakThis.IsValid()) WeakThis->Rematch(); return FReply::Handled(); })
              [ SNew(STextBlock).Text(FText::FromString(TEXT("再战")))
                .Font(FCoreStyle::GetDefaultFontStyle("Bold",26)).ColorAndOpacity(FLinearColor(.9f,.9f,.9f)) ] ] ] ];
}

void USamuraiBattleResultWidget::Rematch()
{
    if (ASamuraiGameMode* Mode=GetWorld() ? GetWorld()->GetAuthGameMode<ASamuraiGameMode>() : nullptr)
        Mode->RestartBattle();
}
