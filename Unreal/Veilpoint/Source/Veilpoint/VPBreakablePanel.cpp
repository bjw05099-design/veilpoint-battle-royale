#include "VPBreakablePanel.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "TimerManager.h"

AVPPanelShard::AVPPanelShard()
{
    Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
    // Thin faces need more contact iterations when several pieces settle on
    // the same support. Keep the settings on the fragment bodies.
    Body->BodyInstance.SetOverrideIterationCounts(true);
    Body->BodyInstance.SetPositionSolverIterationCount(16);
    Body->BodyInstance.SetVelocitySolverIterationCount(8);
    Body->SetLinearDamping(.32f);
    Body->SetAngularDamping(1.5f);
    bUseContinuousCollision = true;
}

void AVPPanelShard::SetShardSetup(const FVPPanelPiece& Piece, UPhysicalMaterial* Surface)
{
    Setup.Mesh = Piece.Mesh;
    Setup.Surface = Surface;
    Setup.MassKg = Piece.MassKg;
}

void AVPPanelShard::BeginPlay()
{
    Body->SetStaticMesh(Setup.Mesh);
    SurfaceMaterial = Setup.Surface;
    MassKg = Setup.MassKg;
    Super::BeginPlay();
}

void AVPPanelShard::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(AVPPanelShard, Setup, COND_InitialOnly);
}

AVPBreakablePanel::AVPBreakablePanel()
{
    IntactCollision = CreateDefaultSubobject<UBoxComponent>(TEXT("IntactCollision"));
    SetRootComponent(IntactCollision);
    IntactCollision->InitBoxExtent(HalfSizeCm);
    IntactCollision->SetCollisionProfileName(TEXT("BlockAll"));

    IntactSurface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("IntactSurface"));
    IntactSurface->SetupAttachment(IntactCollision);
    IntactSurface->SetCollisionProfileName(TEXT("NoCollision"));
    IntactSurface->SetCanEverAffectNavigation(false);
    bReplicates = true;
}

void AVPBreakablePanel::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    IntactCollision->SetBoxExtent(HalfSizeCm);
    // The editor assigns a centred 100 cm cube.
    IntactSurface->SetRelativeScale3D(HalfSizeCm / 50.);
}

void AVPBreakablePanel::BeginPlay()
{
    Super::BeginPlay();
    IntactSurface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    ApplyBrokenState();
    if (HasAuthority())
    {
        IntactCollision->SetNotifyRigidBodyCollision(true);
        IntactCollision->OnComponentHit.AddDynamic(this, &AVPBreakablePanel::OnPanelHit);
    }
}

void AVPBreakablePanel::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVPBreakablePanel, bBroken);
}

void AVPBreakablePanel::ApplyBrokenState()
{
    IntactSurface->SetVisibility(!bBroken);
    IntactCollision->SetCollisionEnabled(bBroken ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
}

void AVPBreakablePanel::OnPanelHit(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent* OtherComponent,
    FVector NormalImpulse, const FHitResult& Hit)
{
    if (!HasAuthority() || bBroken || bFractureQueued || !IsValid(Other) || !IsValid(OtherComponent) ||
        !OtherComponent->IsSimulatingPhysics() || NormalImpulse.ContainsNaN() || Hit.ImpactPoint.ContainsNaN() ||
        !FMath::IsFinite(BreakImpulseNewtonSeconds) || BreakImpulseNewtonSeconds <= 0.f) return;

    const FVector Up = GetActorUpVector();
    const double ImpulseAlongNormal = FMath::Abs(FVector::DotProduct(NormalImpulse, Up));
    const double ImpulseNs = ImpulseAlongNormal * .01; // Chaos uses kg cm/s.
    PeakNormalImpulseNs = FMath::Max(PeakNormalImpulseNs, ImpulseNs);
    if (!FMath::IsFinite(BreakImpulseNewtonSeconds) || BreakImpulseNewtonSeconds <= 0.f ||
        ImpulseNs < BreakImpulseNewtonSeconds) return;

    const double Side = FVector::DotProduct(OtherComponent->GetCenterOfMass() - GetActorLocation(), Up);
    const FVector Direction = Side >= 0. ? -Up : Up;
    bFractureQueued = true;
    // Dispatch after the physics collision callback, once per intact pane.
    GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this,
        [this, Contact = Hit.ImpactPoint, Direction, ImpulseAlongNormal] { Fracture(Contact, Direction, ImpulseAlongNormal); }));
}

void AVPBreakablePanel::Fracture(const FVector& Contact, const FVector& Direction, double NormalImpulse)
{
    bFractureQueued = false;
    if (!HasAuthority() || bBroken || Pieces.Num() < 2 || Pieces.Num() > 32 ||
        !GetActorScale3D().Equals(FVector::OneVector)) return;

    const FVector2D LocalContact(GetActorTransform().InverseTransformPositionNoScale(Contact));
    TArray<double, TInlineAllocator<32>> WeightedMasses;
    double TotalMass = 0.;
    double TotalWeightedMass = 0.;
    for (const FVPPanelPiece& Piece : Pieces)
    {
        const auto* BodySetup = IsValid(Piece.Mesh) ? Piece.Mesh->GetBodySetup() : nullptr;
        if (!BodySetup || BodySetup->AggGeom.GetElementCount() == 0 || Piece.CentreCm.ContainsNaN() ||
            !FMath::IsFinite(Piece.MassKg) || Piece.MassKg < .1f || Piece.MassKg > 5000.f) return;
        const double DistanceSquared = FVector2D::DistSquared(LocalContact, Piece.CentreCm);
        const double WeightedMass = Piece.MassKg / (1. + DistanceSquared / FMath::Square(45.));
        TotalMass += Piece.MassKg;
        WeightedMasses.Add(WeightedMass);
        TotalWeightedMass += WeightedMass;
    }
    if (!(TotalWeightedMass > 0.)) return;

    TArray<AVPPanelShard*, TInlineAllocator<32>> Spawned;
    for (const FVPPanelPiece& Piece : Pieces)
    {
        const FVector Origin = GetActorTransform().TransformPositionNoScale(FVector(Piece.CentreCm, 0.)) + .5 * Direction;
        const FTransform Pose(GetActorQuat(), Origin);
        auto* Shard = GetWorld()->SpawnActorDeferred<AVPPanelShard>(AVPPanelShard::StaticClass(), Pose, this, nullptr,
            ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if (!Shard)
        {
            for (auto* Pending : Spawned) Pending->Destroy();
            return;
        }
        Shard->SetShardSetup(Piece, FragmentSurface);
        Spawned.Add(Shard);
    }

    bBroken = true;
    ApplyBrokenState();
    ForceNetUpdate();
    // The rigid body has already delivered its impact. Transfer a bounded
    // fraction to the new bodies and let Chaos handle their subsequent contact.
    const double Transferred = FMath::Min(.45 * NormalImpulse, 180. * TotalMass);
    for (int32 Index = 0; Index < Spawned.Num(); ++Index)
    {
        auto* Shard = Spawned[Index];
        Shard->FinishSpawning(Shard->GetActorTransform());
        const FVector Centre = Shard->GetActorLocation();
        const FVector Lever = (Contact - Centre).GetClampedToMaxSize(2.5);
        Shard->Body->AddImpulseAtLocation(Direction * (Transferred * WeightedMasses[Index] / TotalWeightedMass), Centre + Lever);
    }
}
