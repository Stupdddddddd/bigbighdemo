#include "SamuraiEnemyAttackNotifyState.h"

USamuraiEnemyHitWindow::USamuraiEnemyHitWindow()
{
#if WITH_EDITORONLY_DATA
    bShouldFireInEditor = false;
    NotifyColor = FColor(255, 100, 60);
#endif
}

FString USamuraiEnemyHitWindow::GetNotifyName_Implementation() const
{
    return FString::Printf(TEXT("Enemy Hit: %s / %s x%.2f"), *HitGroup.ToString(), *SocketName.ToString(), DamageMultiplier);
}

USamuraiEnemyPrecisionParryWindow::USamuraiEnemyPrecisionParryWindow()
{
#if WITH_EDITORONLY_DATA
    bShouldFireInEditor = false;
    NotifyColor = FColor(70, 220, 255);
#endif
}

FString USamuraiEnemyPrecisionParryWindow::GetNotifyName_Implementation() const
{
    return TEXT("Enemy Precision Parry Window (Tap x1.5)");
}
