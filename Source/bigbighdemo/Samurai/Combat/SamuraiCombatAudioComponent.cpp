#include "SamuraiCombatAudioComponent.h"
#include "AudioDeviceHandle.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

USamuraiCombatAudioComponent::USamuraiCombatAudioComponent()
{
    PrimaryComponentTick.bCanEverTick = false;
    GuardMetalAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/User/SW_GuardMetal.SW_GuardMetal"));
    LightSwingAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/User/SW_LightSwing.SW_LightSwing"));
    SwordCutAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/User/SW_SwordCut.SW_SwordCut"));
    JustSuccessAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/Just/SW_JustSuccess.SW_JustSuccess"));
    JustFinishAsset = FSoftObjectPath(TEXT("/Game/SamuraiCombat/Feedback/Audio/Just/SW_JustFinish.SW_JustFinish"));
}

void USamuraiCombatAudioComponent::BeginPlay()
{
    Super::BeginPlay();
    GuardMetal = GuardMetalAsset.LoadSynchronous();
    LightSwing = LightSwingAsset.LoadSynchronous();
    SwordCut = SwordCutAsset.LoadSynchronous();
    JustSuccess = JustSuccessAsset.LoadSynchronous();
    JustFinish = JustFinishAsset.LoadSynchronous();
    bAssetsReady = GuardMetal && LightSwing && SwordCut && JustSuccess && JustFinish;
    if (!bAssetsReady) UE_LOG(LogTemp, Warning, TEXT("Samurai user combat audio missing; run import_user_audio.py -SamuraiApplyUserAudio."));
}

bool USamuraiCombatAudioComponent::PlayCue(USoundBase* Sound, FVector Point, float Volume, FName Cue)
{
    if (!Sound || !GetOwner() || !GetWorld() || !GetWorld()->GetAudioDevice().IsValid()
        || !FMath::IsFinite(Volume) || Volume <= 0.f) return false;
    if (Point.ContainsNaN()) Point = GetOwner()->GetActorLocation();

    // Independent voices let the contact sound overlap its swing and preserve
    // the previous hit's short tail during combos. The pool remains bounded.
    UAudioComponent* Voice = nullptr;
    for (UAudioComponent* Candidate : Voices)
        if (Candidate && !Candidate->IsPlaying()) { Voice = Candidate; break; }
    if (!Voice && Voices.Num() < 12)
    {
        Voice = NewObject<UAudioComponent>(GetOwner(), NAME_None, RF_Transient);
        Voice->bAutoActivate = false;
        Voice->bAutoDestroy = false;
        Voice->bStopWhenOwnerDestroyed = true;
        Voice->bAllowSpatialization = true;
        Voice->SetAbsolute(true, true, true);
        FSoundAttenuationSettings Settings;
        Settings.bAttenuate = Settings.bSpatialize = true;
        Settings.AttenuationShape = EAttenuationShape::Sphere;
        Settings.AttenuationShapeExtents = FVector(600.f, 0.f, 0.f);
        Settings.FalloffDistance = 1600.f;
        // Contact points can be inside a character capsule. Do not occlude the
        // player's own feedback against the contacted body.
        Settings.bEnableOcclusion = false;
        Voice->AdjustAttenuation(Settings);
        Voice->RegisterComponent();
        Voices.Add(Voice);
    }
    if (!Voice)
    {
        Voice = Voices[RecycleIndex++ % Voices.Num()];
        Voice->Stop();
    }
    Voice->SetWorldLocation(Point);
    Voice->SetSound(Sound);
    Voice->SetVolumeMultiplier(FMath::Clamp(Volume, 0.f, 1.f));
    Voice->SetPitchMultiplier(1.f);
    Voice->Play();
    if (!Voice->IsPlaying()) return false;
    LastPlayedAsset = Sound->GetFName();
    LastPlayedCue = Cue;
    LastPlayedVolume = FMath::Clamp(Volume, 0.f, 1.f);
    return true;
}

void USamuraiCombatAudioComponent::BeginLightSwing(int32 Serial, FVector Point)
{
    if (Serial < 0 || Serial == LastSwingSerial) return;
    LastSwingSerial = Serial;
    if (PlayCue(LightSwing, Point, SwingVolume, TEXT("LightSwing"))) ++SwingPlayCount;
}

bool USamuraiCombatAudioComponent::ConfirmBlock(FVector Point)
{
    // Receiver feedback already deduplicates attacker + attack serial + group.
    const bool bPlayed = PlayCue(GuardMetal, Point, GuardVolume, TEXT("Block"));
    if (bPlayed) ++BlockPlayCount;
    return bPlayed;
}

bool USamuraiCombatAudioComponent::ConfirmTap(FVector Point)
{
    // Same metal recording and original pitch; the successful deflection earns
    // a modest volume accent. Incoming contact owns attack/group deduplication.
    const bool bPlayed = PlayCue(GuardMetal, Point, TapVolume, TEXT("Tap"));
    if (bPlayed) ++TapPlayCount;
    return bPlayed;
}

void USamuraiCombatAudioComponent::ConfirmPrecision(int32 Serial, FVector Point)
{
    if (Serial < 0 || Serial == LastPrecisionSerial) return;
    LastPrecisionSerial = Serial;
    if (PlayCue(GuardMetal, Point, GuardVolume, TEXT("Precision"))) ++PrecisionPlayCount;
}

void USamuraiCombatAudioComponent::ConfirmHit(FVector Point)
{
    // OnWeaponHit owns positive-damage and serial/group/victim deduplication.
    if (PlayCue(SwordCut, Point, CutVolume, TEXT("SwordCut"))) ++HitPlayCount;
}

int32 USamuraiCombatAudioComponent::GetPlayingVoiceCount() const
{
    int32 Count = 0;
    for (const UAudioComponent* Voice : Voices) if (Voice && Voice->IsPlaying()) ++Count;
    return Count;
}

void USamuraiCombatAudioComponent::ConfirmJust(bool bFinisher, FVector Point)
{
    if (PlayCue(bFinisher ? JustFinish : JustSuccess, Point, JustVolume, bFinisher ? TEXT("JustFinish") : TEXT("Just")))
    {
        ++JustPlayCount;
        if (bFinisher) ++JustFinishPlayCount;
    }
}

void USamuraiCombatAudioComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    for (UAudioComponent* Voice : Voices)
        if (Voice) { Voice->Stop(); Voice->DestroyComponent(); }
    Voices.Reset();
    Super::EndPlay(Reason);
}
