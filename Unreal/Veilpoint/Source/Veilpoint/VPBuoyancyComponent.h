#pragma once

#include "Components/ActorComponent.h"
#include "VPBuoyancyComponent.generated.h"

class AVPWaterVolume;

// Distributed displacement for a single Chaos body. Each hull column applies
// lift and water-relative drag at its submerged centre.
UCLASS(ClassGroup=(Veilpoint), meta=(BlueprintSpawnableComponent))
class VEILPOINT_API UVPBuoyancyComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    UVPBuoyancyComponent();
    virtual void TickComponent(float DeltaSeconds, ELevelTick TickType,
        FActorComponentTickFunction* ThisTickFunction) override;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Buoyancy")
    TObjectPtr<AVPWaterVolume> Water;

    // Centred displacement proxy in root-body axes, measured after mesh scale.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Buoyancy", meta=(ClampMin="1", Units="cm"))
    FVector HullHalfExtentCm = FVector(40., 25., 12.);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Buoyancy", meta=(ClampMin="0", ClampMax="12"))
    double HorizontalDragPerSecond = 2.8;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Buoyancy", meta=(ClampMin="0", ClampMax="12"))
    double VerticalDragPerSecond = 6.;

    double GetSubmergedFraction() const { return SubmergedFraction; }

private:
    double SubmergedFraction = 0.;
};
