#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VPCargoPlatform.generated.h"

class UStaticMeshComponent;

UCLASS(Blueprintable)
class VEILPOINT_API AVPCargoPlatform : public AActor
{
    GENERATED_BODY()
public:
    AVPCargoPlatform();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual FVector GetVelocity() const override { return TravelVelocity; }

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Platform")
    TObjectPtr<UStaticMeshComponent> Deck;

    // A horizontal trip expressed in the actor's local X axis, in world centimetres.
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Platform", meta=(Units="cm", ClampMin="100", ClampMax="5000"))
    float TravelCm = 800.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Platform", meta=(ClampMin="25", ClampMax="500"))
    float CruiseSpeedCmPerSecond = 155.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Platform", meta=(ClampMin="0", ClampMax="10"))
    float HoldSeconds = 1.5f;

    FVector GetTravelAxis() const { return TravelAxis; }
    double GetTravelFraction() const { return FVector::DotProduct(GetActorLocation() - Home, TravelAxis) / FMath::Max(DestinationCm, 1.); }
    bool IsTravelBlocked() const { return bTravelBlocked; }

private:
    FVector Home = FVector::ZeroVector;
    FVector TravelAxis = FVector::ForwardVector;
    FVector TravelVelocity = FVector::ZeroVector;
    double Speed = 0.;
    double HoldRemaining = 0.;
    double DestinationCm = 0.;
    bool bReturning = false;
    bool bTravelBlocked = false;
};
