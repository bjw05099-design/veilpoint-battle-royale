#include "VPCargoPlatform.h"

#include "Components/StaticMeshComponent.h"

AVPCargoPlatform::AVPCargoPlatform()
{
    PrimaryActorTick.bCanEverTick = true;
    Deck = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Deck"));
    SetRootComponent(Deck);
    Deck->SetMobility(EComponentMobility::Movable);
    Deck->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Deck->SetGenerateOverlapEvents(false);
    bReplicates = true;
    SetReplicateMovement(true);
}

void AVPCargoPlatform::BeginPlay()
{
    Super::BeginPlay();
    if (!HasAuthority() || !Deck->GetStaticMesh() || !FMath::IsFinite(TravelCm)
        || !FMath::IsFinite(CruiseSpeedCmPerSecond) || !FMath::IsFinite(HoldSeconds))
    {
        SetActorTickEnabled(false);
        return;
    }
    Home = GetActorLocation();
    const FRotator Heading(0., GetActorRotation().Yaw, 0.);
    TravelAxis = Heading.Vector();
    DestinationCm = FMath::Clamp(TravelCm, 100.f, 5000.f);
    HoldRemaining = FMath::Clamp(HoldSeconds, 0.f, 10.f);
}

void AVPCargoPlatform::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (DeltaSeconds <= 0.f) return;
    TravelVelocity = FVector::ZeroVector;
    if (HoldRemaining > 0.)
    {
        HoldRemaining -= DeltaSeconds;
        return;
    }

    constexpr double Accel = 230.;
    const double Step = FMath::Min(double(DeltaSeconds), .05);
    const FVector Previous = GetActorLocation();
    const FVector Target = Home + TravelAxis * (bReturning ? 0. : DestinationCm);
    const double Remaining = FVector::Distance(Previous, Target);
    const double Limit = FMath::Min(double(FMath::Clamp(CruiseSpeedCmPerSecond, 25.f, 500.f)), FMath::Sqrt(2. * Accel * Remaining));
    Speed = FMath::Clamp(Limit, Speed - Accel * Step, Speed + Accel * Step);
    const double Requested = FMath::Min(Remaining, FMath::Max(Speed * Step, .01));
    FHitResult Hit;
    AddActorWorldOffset((Target - Previous).GetSafeNormal() * Requested, true, &Hit);
    TravelVelocity = (GetActorLocation() - Previous) / DeltaSeconds;
    bTravelBlocked = Hit.bBlockingHit;
    if (bTravelBlocked) Speed = 0.;
    else if (GetActorLocation().Equals(Target, .01))
    {
        Speed = 0.;
        HoldRemaining = FMath::Clamp(HoldSeconds, 0.f, 10.f);
        bReturning = !bReturning;
    }
}
