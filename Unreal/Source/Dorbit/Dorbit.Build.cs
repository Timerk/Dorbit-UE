using UnrealBuildTool;

public class Dorbit : ModuleRules
{
    public Dorbit(ReadOnlyTargetRules Target) : base(Target)
    {
        RuntimeDependencies.Add("$(ProjectDir)/Server/map1.colliders", StagedFileType.UFS);
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore" });
        PrivateDependencyModuleNames.AddRange(new[] { "Niagara", "Json", "Sockets", "ImageCore", "VorbisAudioDecoder" });
        PrivateIncludePathModuleNames.Add("TargetPlatform"); // FSoundQualityInfo, no runtime dependency
        AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");
    }
}
