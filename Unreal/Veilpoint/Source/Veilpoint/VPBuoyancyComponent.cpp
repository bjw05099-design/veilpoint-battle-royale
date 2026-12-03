#include "VPBuoyancyComponent.h"

#include "VPWaterVolume.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"

UVPBuoyancyComponent::UVPBuoyancyComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
    SetIsReplicatedByDefault(false);
}

void UVPBuoyancyComponent::TickComponent(float DeltaSeconds, ELevelTick TickType,
    FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaSeconds, TickType, ThisTickFunction);
    SubmergedFraction = 0.;
    const auto* Owner = GetOwner();
    if (!IsValid(Water) || !Owner || !Owner->HasAuthority() || HullHalfExtentCm.ContainsNaN() ||
        HullHalfExtentCm.GetMin() <= 0. || !FMath::IsFinite(Water->DensityKgPerCubicMetre) ||
        Water->DensityKgPerCubicMetre <= 0.) return;

    auto* Body = Cast<UPrimitiveComponent>(Owner->GetRootComponent());
    if (!Body || !Body->IsSimulatingPhysics() || DeltaSeconds <= 0.f) return;

    constexpr int32 SamplesPerAxis = 4;
    constexpr double Columns = SamplesPerAxis * SamplesPerAxis;
    constexpr double CubicMetresPerCubicCm = 1.e-6;
    const double ColumnMass = 8. * HullHalfExtentCm.X * HullHalfExtentCm.Y * HullHalfExtentCm.Z *
        CubicMetresPerCubicCm * Water->DensityKgPerCubicMetre / Columns;
    if (!FMath::IsFinite(ColumnMass)) return;

    const FTransform& Hull = Body->GetComponentTransform();
    const FVector HalfHeight = Hull.TransformVectorNoScale(FVector(0., 0., HullHalfExtentCm.Z));
    const FVector Flow = Water->GetFlowVelocity();
    const FVector CentreOfMass = Body->GetCenterOfMass();
    const FVector Linear = Body->GetPhysicsLinearVelocity();
    const FVector Angular = Body->GetPhysicsAngularVelocityInRadians();
    const double Lift = FMath::Max(0., -double(GetWorld()->GetGravityZ()));
    const double Horizontal = FMath::IsFinite(HorizontalDragPerSecond) ? FMath::Clamp(HorizontalDragPerSecond, 0., 12.) : 0.;
    const double Vertical = FMath::IsFinite(VerticalDragPerSecond) ? FMath::Clamp(VerticalDragPerSecond, 0., 12.) : 0.;
    const FVector DragRates(Horizontal, Horizontal, Vertical);

    for (int32 X = 0; X < SamplesPerAxis; ++X)
    {
        for (int32 Y = 0; Y < SamplesPerAxis; ++Y)
        {
            const double U = (2. * X + 1.) / SamplesPerAxis - 1.;
            const double V = (2. * Y + 1.) / SamplesPerAxis - 1.;
            const FVector Mid = Hull.TransformPositionNoScale(FVector(U * HullHalfExtentCm.X, V * HullHalfExtentCm.Y, 0.));
            FVector ApplicationPoint;
            const double Fraction = Water->SubmergedSegment(Mid - HalfHeight, Mid + HalfHeight, ApplicationPoint);
            if (Fraction <= 0.) continue;

            SubmergedFraction += Fraction / Columns;
            const FVector RelativeVelocity = Linear + FVector::CrossProduct(Angular, ApplicationPoint - CentreOfMass) - Flow;
            const double DisplacedMass = ColumnMass * Fraction;
            const FVector Force = DisplacedMass * (FVector(0., 0., Lift) - DragRates * RelativeVelocity);
            Body->AddForceAtLocation(Force, ApplicationPoint);
        }
    }
}
