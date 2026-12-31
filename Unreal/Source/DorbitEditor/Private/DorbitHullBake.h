#pragma once

#include "CoreMinimal.h"

struct FMeshDescription;

namespace DorbitMesh
{
/**
 * Measures a hull made from closed, chamfered parts for its materials.
 * UV1, or UV2 where UV1 holds an unwrap, receives the distance in centimetres
 * to the two nearest exposed edges of each flat face. Corners interpolate it
 * exactly. White vertex paint becomes R sky exposure and G a tone per part,
 * or UV2 does on meshes that carry pigments in their vertices.
 * Returns the UV channel holding the distances.
 */
int32 BakeHull(FMeshDescription& Description);

/** Writes how much open sky each corner sees to UV1.X, measured in station-sized distances. */
void BakeExposure(FMeshDescription& Description);
}
