using UnrealBuildTool;

public class Dorbit : ModuleRules
{
    public Dorbit(ReadOnlyTargetRules Target) : base(Target)
    {
        RuntimeDependencies.Add("$(ProjectDir)/Server/map1.colliders", StagedFileType.UFS);
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("MeshDescription");
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore" });
        PrivateDependencyModuleNames.AddRange(new[] { "SlateCore", "Niagara", "Json", "Sockets", "ImageCore", "Nanosvg", "VorbisAudioDecoder" });
        PrivateIncludePathModuleNames.Add("TargetPlatform"); // FSoundQualityInfo, no runtime dependency
        PrivateDependencyModuleNames.AddRange(new[] { "RHI", "RenderCore" });
        AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");
    }
}
