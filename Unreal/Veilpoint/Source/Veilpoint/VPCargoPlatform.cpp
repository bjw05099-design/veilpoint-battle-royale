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
    constexpr double Accel = 230.;
    constexpr double MaxStepSeconds = .05;
    // Bound catch-up after a long pause while still advancing through short hitches.
    double TimeRemaining = FMath::Min(double(DeltaSeconds), .25);
    const FVector Previous = GetActorLocation();
    const double Cruise = FMath::Clamp(CruiseSpeedCmPerSecond, 25.f, 500.f);
    while (TimeRemaining > UE_SMALL_NUMBER)
    {
        if (HoldRemaining > 0.)
        {
            const double Wait = FMath::Min(HoldRemaining, TimeRemaining);
            HoldRemaining -= Wait;
            TimeRemaining -= Wait;
            continue;
        }

        const double Step = FMath::Min(TimeRemaining, MaxStepSeconds);
        TimeRemaining -= Step;
        const FVector Target = Home + TravelAxis * (bReturning ? 0. : DestinationCm);
        const FVector ToTarget = Target - GetActorLocation();
        const double Remaining = ToTarget.Size();
        const double Limit = FMath::Min(Cruise, FMath::Sqrt(2. * Accel * Remaining));
        const double NextSpeed = FMath::Clamp(Limit, Speed - Accel * Step, Speed + Accel * Step);
        const double Requested = FMath::Min(Remaining, (Speed + NextSpeed) * .5 * Step);
        FHitResult Hit;
        AddActorWorldOffset(ToTarget.GetSafeNormal() * Requested, true, &Hit);
        bTravelBlocked = Hit.bBlockingHit;
        if (bTravelBlocked)
        {
            Speed = 0.;
            return;
        }
        Speed = NextSpeed;
        if (GetActorLocation().Equals(Target, .01))
        {
            Speed = 0.;
            HoldRemaining = FMath::Clamp(HoldSeconds, 0.f, 10.f);
            bReturning = !bReturning;
            return;
        }
    }
    TravelVelocity = (GetActorLocation() - Previous) / DeltaSeconds;
}
