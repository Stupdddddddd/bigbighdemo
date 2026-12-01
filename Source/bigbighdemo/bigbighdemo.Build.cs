// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class bigbighdemo : ModuleRules
{
	public bigbighdemo(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AnimGraphRuntime",
			"GameplayAbilities",
			"GameplayTags",
			"GameplayTasks",
			"AIModule",
			"NavigationSystem",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate", "SlateCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[] { "ProceduralMeshComponent" });

		PublicIncludePaths.AddRange(new string[] {
			"bigbighdemo",
			"bigbighdemo/Variant_Platforming",
			"bigbighdemo/Variant_Platforming/Animation",
			"bigbighdemo/Variant_Combat",
			"bigbighdemo/Variant_Combat/AI",
			"bigbighdemo/Variant_Combat/Animation",
			"bigbighdemo/Variant_Combat/Gameplay",
			"bigbighdemo/Variant_Combat/Interfaces",
			"bigbighdemo/Variant_Combat/UI",
			"bigbighdemo/Variant_SideScrolling",
			"bigbighdemo/Variant_SideScrolling/AI",
			"bigbighdemo/Variant_SideScrolling/Gameplay",
			"bigbighdemo/Variant_SideScrolling/Interfaces",
			"bigbighdemo/Variant_SideScrolling/UI"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
