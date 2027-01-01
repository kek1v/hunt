// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class hunt : ModuleRules
{
	public hunt(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Unoptimized game module in Debug / DebugGame; optimized in Development / Test / Shipping.
		OptimizeCode = CodeOptimization.InNonDebugBuilds;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"DeveloperSettings"
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"InputCore",
				"Slate",
				"SlateCore",
				"EnhancedInput",
				"MotionWarping",
				"AnimationCore",
				"RenderCore",
				"RHI",
				"Projects",
				"DLSSBlueprint",
				"Water",
				"WaterAdvanced",
				"Niagara",
				"GameplayTags"
			}
		);

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("PCG");
			PrivateDependencyModuleNames.Add("Landscape");
			PrivateDependencyModuleNames.Add("NiagaraEditor");
		}

		bool bEnableHuntDebug = Target.Configuration != UnrealTargetConfiguration.Shipping;
		PublicDefinitions.Add(bEnableHuntDebug ? "HUNT_WITH_DEBUG=1" : "HUNT_WITH_DEBUG=0");
	}
}
