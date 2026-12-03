#include "VPFloatingProp.h"

#include "VPBuoyancyComponent.h"

AVPFloatingProp::AVPFloatingProp()
{
    Buoyancy = CreateDefaultSubobject<UVPBuoyancyComponent>(TEXT("Buoyancy"));
}
