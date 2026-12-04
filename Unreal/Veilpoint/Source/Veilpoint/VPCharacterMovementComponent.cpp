#include "VPCharacterMovementComponent.h"
#include "VPCharacter.h"
#include "VPFootingRules.h"

FVector UVPCharacterMovementComponent::ConsumeInputVector()
{
    const FVector Input = Super::ConsumeInputVector();
    const auto* Pawn = Cast<AVPCharacter>(GetPawnOwner());
    if (!Pawn || !Pawn->IsPrecisionWalking()) return Input;

    // Scale the combined input so diagonal movement uses the same analog cap.
    // CharacterMovement carries the resulting acceleration in its saved moves.
    return Input.GetClampedToMaxSize(1.) * VPFooting::PrecisionWalkInputScale;
}
