#include "VPRollingCart.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
const FVector WheelCentres[] = {
    FVector(35., -26.5, -12.), FVector(35., 26.5, -12.),
    FVector(-35., -26.5, -12.), FVector(-35., 26.5, -12.)
};
constexpr double WheelWidth = 5.;
constexpr double WheelMassKg = 2.;

void ConfigureRollingBody(UPrimitiveComponent& Body)
{
    // The chassis and four contacts are solved in the same island. Keep the
    // axle joints stable when the front wheels meet the grade in a coarse step.
    Body.BodyInstance.SetOverrideIterationCounts(true);
    Body.BodyInstance.SetPositionSolverIterationCount(16);
    Body.BodyInstance.SetVelocitySolverIterationCount(8);
}

void PlaceMesh(UStaticMeshComponent& Mesh, const FVector& Centre, const FVector& Size,
    UMaterialInterface* Material, const FRotator& Rotation = FRotator::ZeroRotator)
{
    Mesh.SetRelativeLocationAndRotation(Centre, Rotation);
    Mesh.SetRelativeScale3D(Size / 100.);
    Mesh.SetMaterial(0, Material);
}
}

AVPRollingCart::AVPRollingCart()
{
    Chassis = CreateDefaultSubobject<UBoxComponent>(TEXT("DeckCollision"));
    SetRootComponent(Chassis);
    Chassis->InitBoxExtent(FVector(50., 30., 4.));
    Chassis->SetCollisionProfileName(TEXT("PhysicsActor"));
    Chassis->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Chassis->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Chassis->SetGenerateOverlapEvents(false);
    Chassis->BodyInstance.bUseCCD = true;

    Handle = CreateDefaultSubobject<UBoxComponent>(TEXT("HandleContact"));
    Handle->SetupAttachment(Chassis);
    Handle->InitBoxExtent(FVector(7., 28., 14.));
    Handle->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Handle->SetCollisionResponseToAllChannels(ECR_Ignore);
    Handle->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Handle->SetGenerateOverlapEvents(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    Details.Add(CreateDetail(TEXT("Deck"), *Chassis, Cube.Object));
    Details.Add(CreateDetail(TEXT("LeftEdge"), *Chassis, Cube.Object));
    Details.Add(CreateDetail(TEXT("RightEdge"), *Chassis, Cube.Object));
    Details.Add(CreateDetail(TEXT("LeftPost"), *Chassis, Cylinder.Object));
    Details.Add(CreateDetail(TEXT("RightPost"), *Chassis, Cylinder.Object));
    Details.Add(CreateDetail(TEXT("Grip"), *Chassis, Cylinder.Object));
    Details.Add(CreateDetail(TEXT("BrakePedal"), *Chassis, Cube.Object));

    for (int32 Index = 0; Index < UE_ARRAY_COUNT(WheelCentres); ++Index)
    {
        auto* Tyre = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Tyre%d"), Index + 1));
        Tyre->SetupAttachment(Chassis);
        Tyre->SetStaticMesh(Cylinder.Object);
        Tyre->SetCollisionProfileName(TEXT("PhysicsActor"));
        Tyre->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
        Tyre->SetGenerateOverlapEvents(false);
        Tyre->BodyInstance.bUseCCD = true;
        Tyres.Add(Tyre);
        Hubs.Add(CreateDetail(*FString::Printf(TEXT("Hub%d"), Index + 1), *Tyre, Cylinder.Object));

        auto* Axle = CreateDefaultSubobject<UPhysicsConstraintComponent>(*FString::Printf(TEXT("Axle%d"), Index + 1));
        Axle->SetupAttachment(Chassis);
        Axles.Add(Axle);
    }
}

UStaticMeshComponent* AVPRollingCart::CreateDetail(FName Name, USceneComponent& Parent, UStaticMesh* Mesh)
{
    auto* Detail = CreateDefaultSubobject<UStaticMeshComponent>(Name);
    Detail->SetupAttachment(&Parent);
    Detail->SetStaticMesh(Mesh);
    Detail->SetCollisionProfileName(TEXT("NoCollision"));
    Detail->SetCanEverAffectNavigation(false);
    return Detail;
}

void AVPRollingCart::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    UpdateGeometry();
}

void AVPRollingCart::UpdateGeometry()
{
    const FRotator WheelRotation(0., 0., 90.);
    Handle->SetRelativeLocation(FVector(-43., 0., 73.));
    PlaceMesh(*Details[0], FVector(0., 0., 1.8), FVector(100., 60., 4.4), DeckMaterial);
    PlaceMesh(*Details[1], FVector(0., -28., -1.5), FVector(100., 4., 5.), FrameMaterial);
    PlaceMesh(*Details[2], FVector(0., 28., -1.5), FVector(100., 4., 5.), FrameMaterial);
    PlaceMesh(*Details[3], FVector(-43., -24., 35.), FVector(2.5, 2.5, 73.), FrameMaterial);
    PlaceMesh(*Details[4], FVector(-43., 24., 35.), FVector(2.5, 2.5, 73.), FrameMaterial);
    PlaceMesh(*Details[5], FVector(-43., 0., 73.), FVector(3., 3., 52.), RubberMaterial, WheelRotation);
    PlaceMesh(*Details[6], FVector(-47., 21., -8.), FVector(10., 7., 2.), HubMaterial);

    for (int32 Index = 0; Index < Tyres.Num(); ++Index)
    {
        PlaceMesh(*Tyres[Index], WheelCentres[Index], FVector(2. * TyreRadiusCm, 2. * TyreRadiusCm, WheelWidth),
            RubberMaterial, WheelRotation);
        // Hub size is relative to the tyre's non-uniform mesh scale.
        PlaceMesh(*Hubs[Index], FVector::ZeroVector, FVector(59., 59., 118.), HubMaterial);
        Axles[Index]->SetRelativeLocationAndRotation(WheelCentres[Index], FRotator(0., 90., 0.));
    }
}

void AVPRollingCart::BeginPlay()
{
    Super::BeginPlay();
    UpdateGeometry();
    StartTransform = Chassis->GetComponentTransform();
    for (int32 Index = 0; Index < Tyres.Num(); ++Index) TyreStarts[Index] = Tyres[Index]->GetComponentTransform();

    Chassis->SetLinearDamping(.045f);
    Chassis->SetAngularDamping(.16f);
    Chassis->SetSimulatePhysics(true);
    ConfigureRollingBody(*Chassis);
    Chassis->SetMassOverrideInKg(NAME_None, FMath::Clamp(MassKg, 12.f, 200.f) - WheelMassKg * Tyres.Num(), true);
    for (UStaticMeshComponent* Tyre : Tyres)
    {
        Tyre->SetPhysMaterialOverride(TyreContact);
        Tyre->SetAngularDamping(FMath::Clamp(RollingDamping, .01f, 1.f));
        Tyre->SetSimulatePhysics(true);
        ConfigureRollingBody(*Tyre);
        Tyre->SetMassOverrideInKg(NAME_None, WheelMassKg, true);
        Tyre->SetPhysicsMaxAngularVelocityInRadians(45.f);
    }
    ConnectAxles();
}

void AVPRollingCart::ConnectAxles()
{
    for (int32 Index = 0; Index < Tyres.Num(); ++Index)
    {
        auto* Axle = Axles[Index].Get();
        Axle->SetDisableCollision(true);
        Axle->SetLinearXLimit(LCM_Locked, 0.);
        Axle->SetLinearYLimit(LCM_Locked, 0.);
        Axle->SetLinearZLimit(LCM_Locked, 0.);
        Axle->SetAngularSwing1Limit(ACM_Locked, 0.);
        Axle->SetAngularSwing2Limit(ACM_Locked, 0.);
        Axle->SetAngularTwistLimit(ACM_Free, 0.);
        Axle->SetAngularDriveMode(EAngularDriveMode::TwistAndSwing);
        Axle->SetAngularDriveAccelerationMode(false);
        Axle->SetAngularDriveParams(0.f, 46500.f, 480000.f);
        Axle->SetAngularVelocityTarget(FVector::ZeroVector);
        Axle->SetConstrainedComponents(Chassis, NAME_None, Tyres[Index], NAME_None);
    }
    SetBrake(false);
}

bool AVPRollingCart::IsReady() const
{
    if (!Chassis->IsSimulatingPhysics()) return false;
    for (int32 Index = 0; Index < Tyres.Num(); ++Index)
        if (!Tyres[Index]->IsSimulatingPhysics() || !Axles[Index]->ConstraintInstance.IsValidConstraintInstance()) return false;
    return true;
}

bool AVPRollingCart::OwnsChassis(const UPrimitiveComponent* Component) const
{
    return Component == Chassis.Get() || Component == Handle.Get();
}

float AVPRollingCart::ChassisMassKg() const
{
    float TotalMass = Chassis->GetMass();
    for (const UStaticMeshComponent* Tyre : Tyres) TotalMass += Tyre->GetMass();
    return TotalMass;
}

FVector AVPRollingCart::HandlePoint() const
{
    return Handle->GetComponentLocation();
}

double AVPRollingCart::SpeedCmPerSecond() const
{
    return Chassis->GetPhysicsLinearVelocity().Size2D();
}

double AVPRollingCart::MeanWheelGroundSpeedCmPerSecond() const
{
    double GroundSpeed = 0.;
    for (const UStaticMeshComponent* Tyre : Tyres)
        GroundSpeed += FMath::Abs(FVector::DotProduct(Tyre->GetPhysicsAngularVelocityInRadians(), Chassis->GetRightVector()));
    return GroundSpeed * TyreRadiusCm / Tyres.Num();
}

double AVPRollingCart::MaxAxleErrorCm() const
{
    double MaxError = 0.;
    for (int32 Index = 0; Index < Tyres.Num(); ++Index)
    {
        const FVector Expected = Chassis->GetComponentTransform().TransformPosition(WheelCentres[Index]);
        MaxError = FMath::Max(MaxError, FVector::Distance(Expected, Tyres[Index]->GetComponentLocation()));
    }
    return MaxError;
}

bool AVPRollingCart::PushFrom(const FVector& Origin)
{
    if (!HasAuthority() || !IsReady() || bBraked || Origin.ContainsNaN() || SpeedCmPerSecond() > 195.
        || FVector::DistSquared(Origin, HandlePoint()) > FMath::Square(ReachCm)) return false;
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now < LastPushAt + .30) return false;
    const FVector Along = Chassis->GetForwardVector();
    const double Side = FVector::DotProduct(Origin - HandlePoint(), Along);
    if (FMath::Abs(Side) < 22.) return false;
    Chassis->AddImpulse(Along * (Side < 0. ? 2600. : -2600.));
    LastPushAt = Now;
    return true;
}

void AVPRollingCart::SetBrake(bool bActive)
{
    bBraked = bActive;
    for (int32 Index = 0; Index < Axles.Num(); ++Index)
    {
        const bool bRearBrake = bActive && WheelCentres[Index].X < 0.;
        Axles[Index]->SetAngularVelocityDriveTwistAndSwing(bRearBrake, false);
        Tyres[Index]->SetAngularDamping(bRearBrake ? 22.f : FMath::Clamp(RollingDamping, .01f, 1.f));
        if (bRearBrake) Tyres[Index]->WakeAllRigidBodies();
    }
    Details[6]->SetRelativeRotation(FRotator(bActive ? 29. : 0., 0., 0.));
}

bool AVPRollingCart::ToggleBrake()
{
    if (!HasAuthority() || !IsReady()) return false;
    SetBrake(!bBraked);
    return true;
}

bool AVPRollingCart::ResetToStart()
{
    if (!HasAuthority() || !IsReady()) return false;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPRollingReset), false, this);
    const FCollisionResponseParams Response(Chassis->GetCollisionResponseToChannels());
    if (GetWorld()->OverlapBlockingTestByChannel(StartTransform.GetLocation(), StartTransform.GetRotation(),
        Chassis->GetCollisionObjectType(), Chassis->GetCollisionShape(), Query, Response)) return false;

    for (UPhysicsConstraintComponent* Axle : Axles) Axle->BreakConstraint();
    Chassis->SetWorldTransform(StartTransform, false, nullptr, ETeleportType::ResetPhysics);
    Chassis->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Chassis->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
    for (int32 Index = 0; Index < Tyres.Num(); ++Index)
    {
        Tyres[Index]->SetWorldTransform(TyreStarts[Index], false, nullptr, ETeleportType::ResetPhysics);
        Tyres[Index]->SetPhysicsLinearVelocity(FVector::ZeroVector);
        Tyres[Index]->SetPhysicsAngularVelocityInRadians(FVector::ZeroVector);
    }
    ConnectAxles();
    LastPushAt = -1.;
    return IsReady();
}
