using UnrealBuildTool;

public class HuntRendering : ModuleRules
{
	public HuntRendering(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Core", "CoreUObject", "Engine", "Renderer", "RenderCore", "RHI"
		});
	}
}
