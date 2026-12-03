#pragma once

#include "VPPhysicsProp.h"
#include "VPFloatingProp.generated.h"

class UVPBuoyancyComponent;

UCLASS(Blueprintable)
class VEILPOINT_API AVPFloatingProp : public AVPPhysicsProp
{
    GENERATED_BODY()

public:
    AVPFloatingProp();

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Buoyancy")
    TObjectPtr<UVPBuoyancyComponent> Buoyancy;
};
