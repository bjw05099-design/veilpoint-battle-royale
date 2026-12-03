#include "VPWaterVolume.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"

AVPWaterVolume::AVPWaterVolume()
{
    Bounds = CreateDefaultSubobject<UBoxComponent>(TEXT("WaterBounds"));
    SetRootComponent(Bounds);
    Bounds->InitBoxExtent(HalfExtentCm);
    Bounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Bounds->SetCanEverAffectNavigation(false);

    Surface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("WaterSurface"));
    Surface->SetupAttachment(Bounds);
    Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Surface->SetCanEverAffectNavigation(false);
    Surface->SetCastShadow(false);
}

void AVPWaterVolume::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    Bounds->SetBoxExtent(HalfExtentCm);
    Surface->SetRelativeLocation(FVector(0., 0., HalfExtentCm.Z));
    // The author assigns a centred 100 cm XY plane.
    Surface->SetRelativeScale3D(FVector(HalfExtentCm.X / 50., HalfExtentCm.Y / 50., 1.));
}

double AVPWaterVolume::GetSurfaceHeightCm() const
{
    return GetActorTransform().TransformPosition(FVector(0., 0., HalfExtentCm.Z)).Z;
}

FVector AVPWaterVolume::GetFlowVelocity() const
{
    if (!bFlowEnabled || CurrentCmPerSecond.ContainsNaN()) return FVector::ZeroVector;
    return GetActorTransform().TransformVectorNoScale(FVector(CurrentCmPerSecond, 0.));
}

double AVPWaterVolume::SubmergedSegment(const FVector& Bottom, const FVector& Top, FVector& Centre) const
{
    if (HalfExtentCm.ContainsNaN() || HalfExtentCm.GetMin() <= 0. ||
        GetActorScale3D().GetMin() <= UE_SMALL_NUMBER || !GetActorUpVector().Equals(FVector::UpVector, 1.e-4))
        return 0.;

    const FTransform& Basin = GetActorTransform();
    const FVector Start = Basin.InverseTransformPosition(Bottom);
    const FVector Delta = Basin.InverseTransformPosition(Top) - Start;
    double Enter = 0.;
    double Exit = 1.;
    for (int32 Axis = 0; Axis < 3; ++Axis)
    {
        const double Half = HalfExtentCm[Axis];
        if (FMath::IsNearlyZero(Delta[Axis], UE_DOUBLE_SMALL_NUMBER))
        {
            if (FMath::Abs(Start[Axis]) > Half) return 0.;
            continue;
        }
        const double Near = (-Half - Start[Axis]) / Delta[Axis];
        const double Far = (Half - Start[Axis]) / Delta[Axis];
        Enter = FMath::Max(Enter, FMath::Min(Near, Far));
        Exit = FMath::Min(Exit, FMath::Max(Near, Far));
        if (Exit <= Enter) return 0.;
    }
    Centre = FMath::Lerp(Bottom, Top, (Enter + Exit) * .5);
    return Exit - Enter;
}
