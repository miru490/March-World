#pragma once

#include "CoreMinimal.h"

class UBoxComponent;
class UMaterialInterface;
class UStaticMesh;
class UWorld;

namespace StudyWood
{
    // Center and full extents are already in engine units. Destroy the owner to reclaim the piece.
    // VisualId selects a cut of timber. It never changes placement, mass or inventory.
    UBoxComponent* Create(UWorld* World, UStaticMesh* Cube, UMaterialInterface* Paint,
        const FVector& CenterUU, const FVector& SizeUU, int32 VisualId, bool bLoose = false,
        UBoxComponent* Mounted = nullptr);
    // Switch an existing loose root between kinematic and dynamic operation.
    // Keep a single full-size collision shape in both modes.
    bool SetHeld(UBoxComponent* Body, bool bHeld);
}
