#include "SamuraiEnergyComponent.h"
#include "SamuraiEnergyConfig.h"
#include "SamuraiCombatAttributeSet.h"
#include "SamuraiCombatComponent.h"
#include "SamuraiCombatTags.h"
#include "SamuraiJustComponent.h"
#include "Samurai/SamuraiCharacter.h"
#include "Samurai/SamuraiWeaponTraceComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "Engine/World.h"

USamuraiEnergyDeltaEffect::USamuraiEnergyDeltaEffect()
{
    DurationPolicy = EGameplayEffectDurationType::Instant;
    FGameplayModifierInfo& M = Modifiers.AddDefaulted_GetRef();
    M.Attribute = USamuraiCombatAttributeSet::GetEnergyAttribute();
    M.ModifierOp = EGameplayModOp::Additive;
    FSetByCallerFloat Value; Value.DataTag = SamuraiTags::EnergyAmount;
    M.ModifierMagnitude = FGameplayEffectModifierMagnitude(Value);
}
USamuraiEnergyComponent::USamuraiEnergyComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}
void USamuraiEnergyComponent::Initialize()
{
    Player = Cast<ASamuraiCharacter>(GetOwner());
    if (!Player || !Player->AbilitySystem || !GetWorld()) return;
    if (!Config) Config = LoadObject<USamuraiEnergyConfig>(nullptr,TEXT("/Game/SamuraiCombat/Energy/DA_SamuraiEnergy.DA_SamuraiEnergy"));
    if (!Config) Config = NewObject<USamuraiEnergyConfig>(this);
    if (Player->HasAuthority())
    {
        Player->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetMaxEnergyAttribute(), FMath::Max(1.f,Config->Maximum));
        Player->AbilitySystem->SetNumericAttributeBase(USamuraiCombatAttributeSet::GetEnergyAttribute(), FMath::Clamp(Config->InitialEnergy,0.f,Config->Maximum));
    }
    AddTickPrerequisiteComponent(Player->GetMesh());
    AddTickPrerequisiteComponent(Player->WeaponTrace);
    for (int32 I=0; I<Player->WeaponMesh->GetNumMaterials(); ++I)
    {
        OriginalMaterials.Add(Player->WeaponMesh->GetMaterial(I));
        GlowingMaterials.Add(Config->BladeMaterials.IsValidIndex(I) && Config->BladeMaterials[I]
            ? UMaterialInstanceDynamic::Create(Config->BladeMaterials[I],this) : nullptr);
    }
    if (GetNetMode()!=NM_DedicatedServer)
    {
        TrailMesh = NewObject<UProceduralMeshComponent>(Player,TEXT("EnergySwordTrail"),RF_Transient);
        TrailMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); TrailMesh->SetGenerateOverlapEvents(false);
        TrailMesh->SetCanEverAffectNavigation(false); TrailMesh->SetCastShadow(false); TrailMesh->SetAbsolute(true,true,true);
        TrailMesh->RegisterComponent(); TrailMesh->SetMaterial(0,Config->RibbonMaterial);
    }
    LastRealTime = GetWorld()->GetRealTimeSeconds(); SetComponentTickEnabled(true);
}
bool USamuraiEnergyComponent::Alive() const { return Player && Player->CombatAttributes && Player->CombatAttributes->GetHealth()>0.f; }
float USamuraiEnergyComponent::GetEnergy() const { return Player && Player->CombatAttributes ? Player->CombatAttributes->GetEnergy() : 0.f; }
float USamuraiEnergyComponent::GetMaximumEnergy() const
{ return Player && Player->CombatAttributes ? FMath::Max(0.f, Player->CombatAttributes->GetMaxEnergy()) : 0.f; }
float USamuraiEnergyComponent::GetEnergyFraction() const
{ return FMath::Clamp(GetEnergy()/FMath::Max(1.f,GetMaximumEnergy()),0.f,1.f); }
bool USamuraiEnergyComponent::CanBlock() const { return !bEnabled || (Alive() && GetEnergy() > UE_SMALL_NUMBER); }
int32 USamuraiEnergyComponent::GetTier() const
{
    if (!bEnabled || !Alive()) return 0;
    // Compare in energy units: dividing an exact one-cell amount by Maximum
    // again can round below 1/3 and wrongly leave a full first cell in tier 0.
    const float Third = GetMaximumEnergy() / 3.f;
    if (Third <= 0.f) return 0;
    return GetEnergy() >= Third * 2.f ? 2 : (GetEnergy() >= Third ? 1 : 0);
}
int32 USamuraiEnergyComponent::GetVisualTier() const
{
    // Spending the bar ends live buffs immediately; the paid finishing swing
    // still presents the strength captured when it began.
    if (bEnabled && Alive() && Player->Combat && Player->JustCombat
        && Player->Combat->GetCurrentAction() == ESamuraiActionId::Light4
        && Player->Combat->ActionSerial == LastFinisherSpendSerial && Player->JustCombat->bEnteredFromJust)
        return FMath::Max(GetTier(), Player->JustCombat->AttackTierSnapshot);
    return GetTier();
}
bool USamuraiEnergyComponent::ConsumeForJustFinisher(int32 ActionSerial)
{
    if (!bEnabled || !Alive() || !Player->HasAuthority() || !Player->Combat || !Player->JustCombat
        || ActionSerial < 0 || Player->Combat->ActionSerial != ActionSerial
        || Player->Combat->GetCurrentAction() != ESamuraiActionId::Light4 || !Player->JustCombat->bEnteredFromJust) return false;
    if (LastFinisherSpendSerial == ActionSerial) return true;
    const float Before = GetEnergy();
    ChangeEnergy(-Before);
    if (GetEnergy() > UE_KINDA_SMALL_NUMBER) return false;
    LastFinisherSpendSerial = ActionSerial;
    ++FinisherSpendCount;
    TotalFinisherEnergySpent += Before;
    return true;
}
float USamuraiEnergyComponent::GetAttackSpeedMultiplier() const { return Config && GetTier()>=1 ? FMath::Clamp(Config->AttackSpeedMultiplier,1.f,2.f) : 1.f; }
float USamuraiEnergyComponent::GetOutgoingDamageMultiplier() const { return Config && GetTier()==2 ? FMath::Clamp(Config->HighDamageMultiplier,1.f,2.f) : 1.f; }
float USamuraiEnergyComponent::GetIncomingDamageMultiplier() const { return Config && GetTier()==2 ? FMath::Clamp(Config->HighIncomingDamageMultiplier,1.f,2.f) : 1.f; }
void USamuraiEnergyComponent::ChangeEnergy(float Delta)
{
    if (!bEnabled || !Alive() || !Player->HasAuthority() || !FMath::IsFinite(Delta) || FMath::IsNearlyZero(Delta)) return;
    FGameplayEffectSpecHandle Spec=Player->AbilitySystem->MakeOutgoingSpec(USamuraiEnergyDeltaEffect::StaticClass(),1.f,Player->AbilitySystem->MakeEffectContext());
    if (!Spec.IsValid()) return;
    Spec.Data->SetSetByCallerMagnitude(SamuraiTags::EnergyAmount,Delta);
    Player->AbilitySystem->ApplyGameplayEffectSpecToSelf(*Spec.Data.Get());
}
void USamuraiEnergyComponent::ConfirmLightHit(float GainMultiplier)
{
    if (bEnabled && Alive() && Config && FMath::IsFinite(GainMultiplier))
    {
        ++LightAwards;
        ChangeEnergy(FMath::Max(0.f,Config->LightHitGain) * FMath::Clamp(GainMultiplier,0.f,4.f));
    }
}
void USamuraiEnergyComponent::ConfirmPrecisionParry()
{
    if (bEnabled && Alive())
    {
        ++PrecisionAwards;
        ChangeEnergy(FMath::Max(0.f,GetMaximumEnergy()-GetEnergy()));
    }
}
void USamuraiEnergyComponent::ConfirmTapParry()
{
    if (bEnabled && Alive())
    {
        ++TapAwards;
        ChangeEnergy(GetMaximumEnergy()/3.f);
    }
}
void USamuraiEnergyComponent::ConfirmBlockHit() { if (bEnabled && Alive() && Config) { ++BlockCosts; ChangeEnergy(-Config->BlockHitCost); } }
void USamuraiEnergyComponent::ClearVisuals()
{
    if (Player && Player->WeaponMesh)
        for (int32 I=0; I<OriginalMaterials.Num(); ++I) Player->WeaponMesh->SetMaterial(I,OriginalMaterials[I]);
    if (TrailMesh) TrailMesh->ClearAllMeshSections();
    Samples.Reset(); bWasScanning=false; TrailTriangles=0; BladeEmission=0.f; LastVisualTier=0;
}
void USamuraiEnergyComponent::UpdateVisuals(float RealDelta)
{
    if (!Config || !Player || !Player->WeaponMesh) return;
    const int32 Tier=GetVisualTier();
    const float Goal=Tier==2 ? Config->HighEmission : (Tier==1 ? Config->MediumEmission : 0.f);
    BladeEmission=FMath::FInterpTo(BladeEmission,Goal,RealDelta,14.f);
    if (Tier!=LastVisualTier)
    {
        for (int32 I=0; I<OriginalMaterials.Num(); ++I)
            Player->WeaponMesh->SetMaterial(I,Tier>0 && GlowingMaterials[I] ? GlowingMaterials[I].Get() : OriginalMaterials[I].Get());
        LastVisualTier=Tier;
    }
    for (UMaterialInstanceDynamic* M : GlowingMaterials) if (M)
    {
        M->SetScalarParameterValue(TEXT("EnergyEmission"),BladeEmission);
        M->SetVectorParameterValue(TEXT("EnergyColor"),Tier==2 ? FLinearColor(1.f,.12f,.015f) : FLinearColor(1.f,.008f,.012f));
    }
    const double Now=GetWorld()->GetRealTimeSeconds();
    const bool Scanning=Tier>0 && Player->Combat->IsWeaponScanning();
    const FTransform W=Player->WeaponMesh->GetComponentTransform();
    if (Scanning)
    {
        const FVector Base=W.TransformPosition(FVector(0,14,0)), Tip=W.TransformPosition(FVector(0,96,0));
        if (!bWasScanning || (!Samples.IsEmpty() && (Samples.Last().Serial!=Player->Combat->ActionSerial || FVector::Dist(Samples.Last().Tip,Tip)>250.f))) Samples.Reset();
        Samples.Add({Base,Tip,Now,Tier,Player->Combat->ActionSerial});
    }
    bWasScanning=Scanning;
    const float Life=Tier==2 ? Config->HighTrailSeconds : Config->MediumTrailSeconds;
    Samples.RemoveAll([&](const FBladeSample& S){ return Now-S.Time>FMath::Clamp(Life,.04f,.5f); });
    if (Samples.Num()>32) Samples.RemoveAt(0,Samples.Num()-32);
    TArray<FVector> V,N; TArray<int32> T; TArray<FVector2D> UV; TArray<FLinearColor> C;
    const FVector Origin=Player->GetActorLocation();
    auto Quad=[&](FVector A,FVector B,FVector D,FVector E,FLinearColor Color)
    {
        const int32 I=V.Num(); const FVector Normal=FVector::CrossProduct(B-A,D-A).GetSafeNormal();
        V.Append({A-Origin,B-Origin,D-Origin,E-Origin}); N.Append({Normal,Normal,Normal,Normal});
        UV.Append({FVector2D(0,0),FVector2D(0,1),FVector2D(1,1),FVector2D(1,0)});
        C.Append({Color,Color,Color,Color}); T.Append({I,I+1,I+2,I,I+2,I+3});
    };
    if (Tier>0)
    for (int32 I=1; I<Samples.Num(); ++I)
    {
        const auto& A=Samples[I-1]; const auto& B=Samples[I];
        const float Fade=FMath::Square(1.f-FMath::Clamp(static_cast<float>((Now-A.Time)/Life),0.f,1.f));
        if (FVector::DistSquared(A.Tip,B.Tip)<1.f) continue;
        Quad(FMath::Lerp(A.Base,A.Tip,.35f),A.Tip,B.Tip,FMath::Lerp(B.Base,B.Tip,.35f),FLinearColor(2.f,.015f,.025f,.48f*Fade));
        if (Tier==2)
        {
            const FVector DA=A.Tip-A.Base, DB=B.Tip-B.Base;
            Quad(A.Tip-DA*.035f,A.Tip+DA*.035f,B.Tip+DB*.035f,B.Tip-DB*.035f,FLinearColor(4.f,1.7f,.16f,Fade));
            Quad(A.Base+DA*.72f,A.Base+DA*.79f,B.Base+DB*.79f,B.Base+DB*.72f,FLinearColor(3.f,.25f,.06f,.8f*Fade));
            const FVector Side=FVector::CrossProduct((B.Tip-A.Tip).GetSafeNormal(),DA.GetSafeNormal()).GetSafeNormal()*2.f;
            const FVector Spark=A.Tip+(A.Tip-A.Base).GetSafeNormal()*FMath::Sin(I*2.4f)*12.f;
            Quad(Spark-Side,Spark+Side,Spark+Side+DA*.1f,Spark-Side+DA*.1f,FLinearColor(4.f,2.f,.25f,Fade));
        }
    }
    TrailTriangles=T.Num()/3;
    if (TrailMesh)
    {
        TrailMesh->SetWorldLocation(Origin);
        if (V.IsEmpty()) TrailMesh->ClearAllMeshSections();
        else TrailMesh->CreateMeshSection_LinearColor(0,V,T,N,UV,C,TArray<FProcMeshTangent>(),false);
    }
}
void USamuraiEnergyComponent::TickComponent(float DeltaTime,ELevelTick Type,FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime,Type,TickFunction);
    if (!GetWorld() || !Alive() || !bEnabled) { ClearVisuals(); return; }
    if (Config && Player->Combat->IsGuardDefenseActive() && DeltaTime>0.f)
    {
        const float Before=GetEnergy(); ChangeEnergy(-FMath::Max(0.f,Config->GuardDrainPerSecond)*DeltaTime);
        TotalGuardDrain+=FMath::Max(0.f,Before-GetEnergy());
    }
    const double Now=GetWorld()->GetRealTimeSeconds();
    UpdateVisuals(FMath::Clamp(static_cast<float>(Now-LastRealTime),0.f,.1f)); LastRealTime=Now;
}
void USamuraiEnergyComponent::EndPlay(const EEndPlayReason::Type Reason)
{ ClearVisuals(); if (TrailMesh) TrailMesh->DestroyComponent(); Super::EndPlay(Reason); }
