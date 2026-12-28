using UnrealBuildTool;

public class Farwing : ModuleRules
{
	public Farwing(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "ProceduralMeshComponent", "Landscape"
		});

		// UDP-Empfang der Tracker-Werte
		PrivateDependencyModuleNames.AddRange(new string[] {
			"Sockets", "Networking", "Json"
		});
	}
}
