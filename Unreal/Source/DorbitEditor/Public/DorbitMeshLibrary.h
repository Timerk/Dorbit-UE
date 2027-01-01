#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DorbitMeshLibrary.generated.h"

class UMaterialInterface;
class UStaticMesh;

UCLASS()
class DORBITEDITOR_API UDorbitMeshLibrary : public UBlueprintFunctionLibrary
{
    GENERATED_BODY()

public:
    /** Import a DRB2 file with one material per section. Hulls also receive baked edge distances
        and exposure for their materials. Returns null on import or save failure. */
    UFUNCTION(BlueprintCallable, Category = "Dorbit")
    static UStaticMesh* ImportTrialMesh(const FString& FilePath, const FString& AssetName,
        const TArray<UMaterialInterface*>& Materials, bool bNanite, bool bHull = false);

    /** Import a station module written by facilities.py. Bakes its sky exposure into UV1 and keeps
        enough of its structure in the fallback mesh for cards without Nanite. */
    UFUNCTION(BlueprintCallable, Category = "Dorbit")
    static UStaticMesh* ImportFacility(const FString& FilePath, const FString& AssetName, UMaterialInterface* Material);
};
