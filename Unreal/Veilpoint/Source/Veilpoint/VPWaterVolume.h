#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VPWaterVolume.generated.h"

class UBoxComponent;
class UStaticMeshComponent;

// Finite, level water with a plane at the top of the bounds. Walls and the bed
// are ordinary level collision. A basin can be translated, scaled and yawed.
UCLASS(Blueprintable)
class VEILPOINT_API AVPWaterVolume : public AActor
{
    GENERATED_BODY()

public:
    AVPWaterVolume();
    virtual void OnConstruction(const FTransform& Transform) override;

    double GetSurfaceHeightCm() const;
    FVector GetFlowVelocity() const;
    void SetFlowEnabled(bool bEnabled) { bFlowEnabled = bEnabled; }
    bool IsFlowEnabled() const { return bFlowEnabled; }

    // Returns the fraction of a hull column inside the water and its centroid.
    double SubmergedSegment(const FVector& Bottom, const FVector& Top, FVector& Centre) const;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Water")
    TObjectPtr<UBoxComponent> Bounds;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Water")
    TObjectPtr<UStaticMeshComponent> Surface;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Water", meta=(ClampMin="1", Units="cm"))
    FVector HalfExtentCm = FVector(180., 170., 45.);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Water", meta=(ClampMin="1", ClampMax="2000"))
    double DensityKgPerCubicMetre = 1000.;

    // Horizontal current in the basin's local axes, in centimetres per second.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Water")
    FVector2D CurrentCmPerSecond = FVector2D::ZeroVector;

private:
    UPROPERTY(EditAnywhere, Category="Water")
    bool bFlowEnabled = true;
};
