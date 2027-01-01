#include "DorbitMeshLibrary.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "DorbitHullBake.h"
#include "DorbitMeshDecoder.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "StaticMeshCompiler.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogDorbitMesh, Log, All);

namespace
{
enum class EBake : uint8 { None, Hull, Facility };

UStaticMesh* Import(const FString& FilePath, const FString& AssetName,
    const TArray<UMaterialInterface*>& Materials, bool bNanite, EBake Bake)
{
    const FString PackageName = TEXT("/Game/Trial/") + AssetName;
    if (AssetName.IsEmpty() || AssetName.Contains(TEXT("/")) || PackageName.Len() >= NAME_SIZE ||
        !FPackageName::IsValidLongPackageName(PackageName) || FName(*AssetName).IsNone() ||
        !FPackageName::IsValidObjectPath(PackageName + TEXT(".") + AssetName))
    {
        UE_LOG(LogDorbitMesh, Error, TEXT("Invalid trial mesh name '%s'"), *AssetName);
        return nullptr;
    }
    for (UMaterialInterface* Material : Materials)
    {
        if (!IsValid(Material))
        {
            UE_LOG(LogDorbitMesh, Error, TEXT("%s has a missing material"), *AssetName);
            return nullptr;
        }
    }

    FMeshDescription Description;
    bool bConstantUV = false;
    {
        TArray<uint8> Bytes;
        if (!FFileHelper::LoadFileToArray(Bytes, *FilePath))
        {
            UE_LOG(LogDorbitMesh, Error, TEXT("Cannot read %s"), *FilePath);
            return nullptr;
        }
        const FString Error = DorbitMesh::Decode(Bytes, Materials.Num(), Description, bConstantUV);
        if (!Error.IsEmpty())
        {
            UE_LOG(LogDorbitMesh, Error, TEXT("%s: %s"), *FilePath, *Error);
            return nullptr;
        }
        if (Bake == EBake::Hull) DorbitMesh::BakeHull(Description);
        if (Bake == EBake::Facility) DorbitMesh::BakeExposure(Description);
    }

    const bool bOnDisk = FPackageName::DoesPackageExist(PackageName);
    UPackage* Package = bOnDisk ? LoadPackage(nullptr, *PackageName, LOAD_None) : CreatePackage(*PackageName);
    if (!Package)
    {
        UE_LOG(LogDorbitMesh, Error, TEXT("Cannot open %s"), *PackageName);
        return nullptr;
    }
    Package->FullyLoad();
    const FName Name(*AssetName);
    UObject* Existing = FindObjectFast<UObject>(Package, Name);
    UStaticMesh* Mesh = Cast<UStaticMesh>(Existing);
    if ((Existing || bOnDisk) && !Mesh)
    {
        UE_LOG(LogDorbitMesh, Error, TEXT("Refusing to overwrite a different asset at %s"), *PackageName);
        return nullptr;
    }

    if (Mesh)
    {
        Mesh->PreEditChange(nullptr);
    }
    else
    {
        Mesh = NewObject<UStaticMesh>(Package, Name, RF_Public | RF_Standalone | RF_Transactional);
    }
    Mesh->SetNumSourceModels(1);
    // Map One supplies authored boxes and spheres separately from visual geometry.
    TArray<FStaticMaterial> Slots;
    Slots.Reserve(Materials.Num());
    Mesh->GetSectionInfoMap().Clear();
    Mesh->GetOriginalSectionInfoMap().Clear();
    for (int32 Section = 0; Section < Materials.Num(); ++Section)
    {
        const FName Slot = DorbitMesh::SlotName(Section);
        Slots.Emplace(Materials[Section], Slot, Slot);
        FMeshSectionInfo Info(Section);
        Info.bEnableCollision = false;
        Mesh->GetSectionInfoMap().Set(0, Section, Info);
        Mesh->GetOriginalSectionInfoMap().Set(0, Section, Info);
    }
    Mesh->SetStaticMaterials(Slots);

    FMeshBuildSettings& Settings = Mesh->GetSourceModel(0).BuildSettings;
    Settings.bRecomputeNormals = false;
    Settings.bRecomputeTangents = !bConstantUV;
    Settings.bUseMikkTSpace = !bConstantUV;
    Settings.bUseFullPrecisionUVs = true;
    Settings.bGenerateLightmapUVs = false;
    Mesh->SetLightMapCoordinateIndex(0);
    Mesh->MarkAsNotHavingNavigationData();
    FMeshNaniteSettings Nanite;
    Nanite.bEnabled = bNanite;
    Nanite.bExplicitTangents = bNanite;
    Nanite.bLerpUVs = !bConstantUV;
    // The thin girders of the wreck can disappear in a single Nanite root
    // page. Keep their silhouette intact while the launch view streams in.
    if (bNanite)
        Nanite.TargetMinimumResidencyInKB = AssetName == TEXT("Outpost") ? 4096 : 1024;
    if (Bake == EBake::Facility)
    {
        // The default error is relative to size, which would erase the bays of a
        // kilometre-long hull. Cards without Nanite draw the whole module, since
        // any reduction takes the windows and light rings first.
        Nanite.FallbackTarget = ENaniteFallbackTarget::PercentTriangles;
        Nanite.FallbackPercentTriangles = 1.f;
        // Flat parts can derive their tangents.
        Nanite.bExplicitTangents = false;
    }
    Mesh->SetNaniteSettings(Nanite);

    Mesh->CreateMeshDescription(0, MoveTemp(Description));
    UStaticMesh::FCommitMeshDescriptionParams Commit;
    Commit.bUseHashAsGuid = true;
    Mesh->CommitMeshDescription(0, Commit);
    // PostEditChange builds the mesh. Finish its asynchronous build before saving.
    Mesh->PostEditChange();
    FStaticMeshCompilingManager::Get().FinishCompilation({Mesh});
    if (!Mesh->HasValidRenderData() || Mesh->GetNumTriangles(0) == 0 ||
        Mesh->GetNumSections(0) != Materials.Num() || (bNanite && !Mesh->HasValidNaniteData()))
    {
        UE_LOG(LogDorbitMesh, Error, TEXT("Static mesh build failed for %s (Nanite=%d)"), *PackageName, int32(bNanite));
        return nullptr;
    }
    if (!Existing)
    {
        FAssetRegistryModule::AssetCreated(Mesh);
    }
    const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
    FSavePackageArgs SaveArgs;
    SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
    SaveArgs.SaveFlags = SAVE_NoError;
    if (!UPackage::SavePackage(Package, Mesh, *Filename, SaveArgs))
    {
        UE_LOG(LogDorbitMesh, Error, TEXT("Cannot save %s"), *Filename);
        return nullptr;
    }
    return Mesh;
}
}

UStaticMesh* UDorbitMeshLibrary::ImportTrialMesh(const FString& FilePath, const FString& AssetName,
    const TArray<UMaterialInterface*>& Materials, bool bNanite, bool bHull)
{
    return Import(FilePath, AssetName, Materials, bNanite, bHull ? EBake::Hull : EBake::None);
}

UStaticMesh* UDorbitMeshLibrary::ImportFacility(const FString& FilePath, const FString& AssetName, UMaterialInterface* Material)
{
    return Import(FilePath, AssetName, {Material}, true, EBake::Facility);
}
