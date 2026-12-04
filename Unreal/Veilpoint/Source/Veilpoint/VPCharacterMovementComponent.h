#pragma once

#include "GameFramework/CharacterMovementComponent.h"
#include "VPCharacterMovementComponent.generated.h"

UCLASS()
class VEILPOINT_API UVPCharacterMovementComponent : public UCharacterMovementComponent
{
    GENERATED_BODY()

public:
    virtual FVector ConsumeInputVector() override;
};
