#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Samurai/SamuraiCameraComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSamuraiCameraDampingTest, "Samurai.3C.Camera.FrameRateIndependentDamping", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSamuraiCameraDampingTest::RunTest(const FString& Parameters)
{
    auto Simulate = [](int32 FPS)
    {
        float Value = 0.f;
        for (int32 Frame = 0; Frame < FPS; ++Frame)
        {
            Value = FMath::Lerp(Value, 100.f, USamuraiCameraComponent::HalfLifeAlpha(1.f / FPS, 0.16f));
        }
        return Value;
    };
    TestTrue(TEXT("30 and 120 FPS converge to the same location"), FMath::IsNearlyEqual(Simulate(30), Simulate(120), 0.001f));
    TestEqual(TEXT("Paused camera does not integrate"), USamuraiCameraComponent::HalfLifeAlpha(0.f, 0.1f), 0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSamuraiCameraEllipseTest, "Samurai.3C.Camera.ContinuousEllipse", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSamuraiCameraEllipseTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Along-axis radius"), FMath::IsNearlyEqual(USamuraiCameraComponent::EllipseRadius(1.f, 0.f, 600.f, 400.f), 600.f, 0.01f));
    TestTrue(TEXT("Across-axis radius"), FMath::IsNearlyEqual(USamuraiCameraComponent::EllipseRadius(0.f, 1.f, 600.f, 400.f), 400.f, 0.01f));
    float Previous = 600.f;
    for (int32 Degree = 0; Degree <= 360; ++Degree)
    {
        const float Angle = FMath::DegreesToRadians(static_cast<float>(Degree));
        const float Radius = USamuraiCameraComponent::EllipseRadius(FMath::Cos(Angle), FMath::Sin(Angle), 600.f, 400.f);
        TestTrue(TEXT("Finite radius around the whole orbit"), FMath::IsFinite(Radius));
        TestTrue(TEXT("No 90-degree discontinuity or sign flip"), FMath::Abs(Radius - Previous) < 5.f);
        Previous = Radius;
    }
    TestTrue(TEXT("Degenerate subject separation stays finite"), FMath::IsFinite(USamuraiCameraComponent::EllipseRadius(0.f, 0.f, 0.f, 0.f)));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSamuraiCameraCollisionTest, "Samurai.3C.Camera.CollisionRecovery", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSamuraiCameraCollisionTest::RunTest(const FString& Parameters)
{
    TestEqual(TEXT("Obstruction contracts on this frame"), USamuraiCameraComponent::RecoverArmLength(400.f, 80.f, 1.f / 60.f, 0.16f), 80.f);
    const float Expanded = USamuraiCameraComponent::RecoverArmLength(80.f, 400.f, 1.f / 60.f, 0.16f);
    TestTrue(TEXT("Leaving wall expands gradually without overshoot"), Expanded > 80.f && Expanded < 400.f);
    TestEqual(TEXT("Unsafe negative distance clamps to pivot"), USamuraiCameraComponent::RecoverArmLength(80.f, -10.f, 1.f / 60.f, 0.16f), 0.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSamuraiCameraVisibilityTest, "Samurai.3C.Camera.NearCharacterVisibilityHysteresis", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSamuraiCameraVisibilityTest::RunTest(const FString& Parameters)
{
    TestTrue(TEXT("Close wall camera hides the body"), USamuraiCameraComponent::ShouldHideCharacter(false, 76.f, 140.f, 170.f));
    TestTrue(TEXT("Small outward movement keeps the body hidden"), USamuraiCameraComponent::ShouldHideCharacter(true, 155.f, 140.f, 170.f));
    TestFalse(TEXT("The same band does not hide a currently visible body"), USamuraiCameraComponent::ShouldHideCharacter(false, 155.f, 140.f, 170.f));
    TestFalse(TEXT("Leaving the wall restores the body"), USamuraiCameraComponent::ShouldHideCharacter(true, 200.f, 140.f, 170.f));
    TestFalse(TEXT("Misordered designer thresholds are clamped safely"), USamuraiCameraComponent::ShouldHideCharacter(true, 150.f, 140.f, 100.f));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSamuraiCameraFocusYawTest, "Samurai.3C.Camera.FocusTrackingYaw", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSamuraiCameraFocusYawTest::RunTest(const FString& Parameters)
{
    using Camera = USamuraiCameraComponent;
    const float Wrapped = Camera::StepFocusYaw(179.f, -179.f, 1.f / 60.f, 0.12f, 180.f);
    TestTrue(TEXT("Tracking crosses the yaw seam by the short route"), FMath::FindDeltaAngleDegrees(179.f, Wrapped) > 0.f);
    TestTrue(TEXT("A target on the opposite side never causes a one-frame snap"),
        FMath::Abs(FMath::FindDeltaAngleDegrees(0.f, Camera::StepFocusYaw(0.f, 180.f, 1.f / 60.f, 0.12f, 180.f))) <= 3.001f);
    TestEqual(TEXT("Paused lock tracking preserves orientation"), Camera::StepFocusYaw(25.f, 130.f, 0.f, 0.12f, 180.f), 25.f);
    const auto Simulate = [](int32 FPS)
    {
        float Yaw = 0.f;
        for (int32 Frame = 0; Frame < 2 * FPS; ++Frame)
        {
            const float Next = Camera::StepFocusYaw(Yaw, 150.f, 1.f / FPS, 0.12f, 120.f);
            Yaw = Next;
        }
        return Yaw;
    };
    const float At30 = Simulate(30), At120 = Simulate(120);
    TestTrue(TEXT("Stationary target is actively centred without look input"), FMath::Abs(FMath::FindDeltaAngleDegrees(At30, 150.f)) < 0.5f);
    TestTrue(TEXT("Limited turn and damping remain consistent across fixed steps"), FMath::Abs(FMath::FindDeltaAngleDegrees(At30, At120)) < 0.02f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSamuraiCameraFocusPitchTest, "Samurai.3C.Camera.FocusTrackingPitch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSamuraiCameraFocusPitchTest::RunTest(const FString& Parameters)
{
    using Camera = USamuraiCameraComponent;
    TestEqual(TEXT("Level subjects retain the authored composition pitch"), Camera::ComputeFocusPitch(-12.f, 0.f, 650.f, 0.55f, -35.f, 25.f), -12.f);
    const float Elevated = Camera::ComputeFocusPitch(-12.f, 450.f, 650.f, 0.55f, -35.f, 25.f);
    const float Lowered = Camera::ComputeFocusPitch(-12.f, -450.f, 650.f, 0.55f, -35.f, 25.f);
    TestTrue(TEXT("Elevated and lowered targets actively affect pitch"), Elevated > -5.f && Lowered < -19.f);
    const float Near = Camera::ComputeFocusPitch(-12.f, 10000.f, 0.f, 0.55f, -35.f, 25.f);
    TestTrue(TEXT("A near vertical target has finite bounded pitch"), FMath::IsFinite(Near) && Near >= -35.f && Near <= 25.f);
    return true;
}
#endif
