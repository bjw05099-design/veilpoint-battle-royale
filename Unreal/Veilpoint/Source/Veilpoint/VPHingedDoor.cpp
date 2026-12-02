#include "VPHingedDoor.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "UObject/ConstructorHelpers.h"

AVPHingedDoor::AVPHingedDoor()
{
    bReplicates = true;
    SetReplicateMovement(true);

    Leaf = CreateDefaultSubobject<UBoxComponent>(TEXT("LeafCollision"));
    SetRootComponent(Leaf);
    Leaf->InitBoxExtent(FVector(6., 70., 104.));
    Leaf->SetCollisionProfileName(TEXT("PhysicsActor"));
    Leaf->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
    Leaf->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
    Leaf->SetGenerateOverlapEvents(false);
    Leaf->BodyInstance.bUseCCD = true;

    Hinge = CreateDefaultSubobject<UPhysicsConstraintComponent>(TEXT("Hinge"));
    Hinge->SetupAttachment(Leaf);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    Skin = CreateDetail(TEXT("Skin"), Cube.Object);
    EdgeRails.Add(CreateDetail(TEXT("HingeEdge"), Cube.Object));
    EdgeRails.Add(CreateDetail(TEXT("LatchEdge"), Cube.Object));
    Ribs.Add(CreateDetail(TEXT("LowerRib"), Cube.Object));
    Ribs.Add(CreateDetail(TEXT("CentreRib"), Cube.Object));
    Ribs.Add(CreateDetail(TEXT("UpperRib"), Cube.Object));
    Handles.Add(CreateDetail(TEXT("NearHandle"), Cube.Object));
    Handles.Add(CreateDetail(TEXT("FarHandle"), Cube.Object));
    Knuckles.Add(CreateDetail(TEXT("LowerKnuckle"), Cylinder.Object));
    Knuckles.Add(CreateDetail(TEXT("CentreKnuckle"), Cylinder.Object));
    Knuckles.Add(CreateDetail(TEXT("UpperKnuckle"), Cylinder.Object));
}

UStaticMeshComponent* AVPHingedDoor::CreateDetail(FName Name, UStaticMesh* Mesh)
{
    auto* Detail = CreateDefaultSubobject<UStaticMeshComponent>(Name);
    Detail->SetupAttachment(Leaf);
    Detail->SetStaticMesh(Mesh);
    Detail->SetCollisionProfileName(TEXT("NoCollision"));
    Detail->SetCanEverAffectNavigation(false);
    return Detail;
}

void AVPHingedDoor::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    UpdateGeometry();
}

void AVPHingedDoor::UpdateGeometry()
{
    const double Width = FMath::Clamp(WidthCm, 90.f, 240.f);
    const double Height = FMath::Clamp(HeightCm, 160.f, 320.f);
    const double HalfDepth = FMath::Clamp(ThicknessCm, 6.f, 20.f) * .5;
    Leaf->SetBoxExtent(FVector(HalfDepth, Width * .5, Height * .5));
    PivotLocal = FVector(0., -Width * .5, 0.);

    const auto Place = [](UStaticMeshComponent& Detail, const FVector& Centre, const FVector& Size,
        UMaterialInterface* Material)
    {
        Detail.SetRelativeLocation(Centre);
        Detail.SetRelativeScale3D(Size / 100.);
        Detail.SetMaterial(0, Material);
    };
    Place(*Skin, FVector::ZeroVector, FVector(HalfDepth * 1.25, Width - 8., Height - 3.), PanelMaterial);
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const double Sign = Side == 0 ? -1. : 1.;
        Place(*EdgeRails[Side], FVector(0., Sign * (Width * .5 - 3.), 0.),
            FVector(2. * HalfDepth, 6., Height), HardwareMaterial);
        Place(*Handles[Side], FVector(Sign * (HalfDepth - .9), Width * .40, -Height * .09),
            FVector(1.8, 11., 21.), HardwareMaterial);
    }
    for (int32 Index = 0; Index < Ribs.Num(); ++Index)
    {
        Place(*Ribs[Index], FVector(0., 0., (Index - 1) * Height * .28),
            FVector(HalfDepth * 1.6, Width - 12., 3.), HardwareMaterial);
    }
    for (int32 Index = 0; Index < Knuckles.Num(); ++Index)
    {
        Place(*Knuckles[Index], PivotLocal + FVector(0., 0., (Index - 1) * Height * .32),
            FVector(5.4, 5.4, 11.), HardwareMaterial);
    }
    Hinge->SetRelativeLocationAndRotation(PivotLocal, FRotator(90., 0., 0.));
}

void AVPHingedDoor::BeginPlay()
{
    Super::BeginPlay();
    UpdateGeometry();
    ClosedTransform = Leaf->GetComponentTransform();
    const FVector Pivot = ClosedTransform.TransformPosition(PivotLocal);
    const FQuat HingeRotation = ClosedTransform.GetRotation() * FRotator(90., 0., 0.).Quaternion();
    // Keep the constraint component in the world while the root body moves.
    Hinge->SetAbsolute(true, true, true);
    Hinge->SetWorldLocationAndRotation(Pivot, HingeRotation);
    Hinge->SetWorldScale3D(FVector::OneVector);

    Hinge->SetLinearXLimit(LCM_Locked, 0.f);
    Hinge->SetLinearYLimit(LCM_Locked, 0.f);
    Hinge->SetLinearZLimit(LCM_Locked, 0.f);
    Hinge->SetAngularSwing1Limit(ACM_Locked, 0.f);
    Hinge->SetAngularSwing2Limit(ACM_Locked, 0.f);
    Hinge->SetAngularTwistLimit(ACM_Limited, FMath::Clamp(SwingLimitDegrees, 10.f, 120.f));
    Hinge->SetAngularDriveMode(EAngularDriveMode::TwistAndSwing);
    Hinge->SetAngularDriveAccelerationMode(true);
    SetCloserActive(bUseCloser);
    Hinge->SetAngularDriveParams(FMath::Clamp(CloserStrength, .1f, 20.f), FMath::Clamp(CloserDamping, 0.f, 20.f), 0.f);
    Hinge->SetAngularOrientationTarget(FRotator::ZeroRotator);
    Hinge->SetAngularVelocityTarget(FVector::ZeroVector);

    Leaf->SetPhysMaterialOverride(ContactMaterial);
    Leaf->SetMassOverrideInKg(NAME_None, FMath::Clamp(MassKg, 5.f, 500.f), true);
    Leaf->SetLinearDamping(.08f);
    Leaf->SetAngularDamping(FMath::Clamp(HingeDamping, 0.f, 10.f));
    Leaf->SetSimulatePhysics(true);
    Leaf->SetPhysicsMaxAngularVelocityInDegrees(150.f);
    ConnectHinge();
}

void AVPHingedDoor::ConnectHinge()
{
    Hinge->SetConstrainedComponents(nullptr, NAME_None, Leaf, NAME_None);
    bReady = Hinge->ConstraintInstance.IsValidConstraintInstance();
}

bool AVPHingedDoor::IsReady() const
{
    return bReady && Leaf->IsSimulatingPhysics() && Hinge->ConstraintInstance.IsValidConstraintInstance();
}

bool AVPHingedDoor::OwnsLeaf(const UPrimitiveComponent* Component) const
{
    return Component == Leaf.Get();
}

FVector AVPHingedDoor::HandlePoint() const
{
    return Leaf->GetComponentTransform().TransformPosition(FVector(0., Leaf->GetUnscaledBoxExtent().Y * .84,
        -Leaf->GetUnscaledBoxExtent().Z * .18));
}

double AVPHingedDoor::SwingDegrees() const
{
    const FVector Rest = ClosedTransform.GetUnitAxis(EAxis::Y);
    const FVector Axis = ClosedTransform.GetUnitAxis(EAxis::Z);
    const FVector Along = Leaf->GetRightVector();
    return FMath::RadiansToDegrees(FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(Rest, Along), Axis),
        FVector::DotProduct(Rest, Along)));
}

double AVPHingedDoor::PivotErrorCm() const
{
    return FVector::Distance(ClosedTransform.TransformPosition(PivotLocal),
        Leaf->GetComponentTransform().TransformPosition(PivotLocal));
}

double AVPHingedDoor::SwingSpeedDegrees() const
{
    return FVector::DotProduct(ClosedTransform.GetUnitAxis(EAxis::Z), Leaf->GetPhysicsAngularVelocityInDegrees());
}

float AVPHingedDoor::BodyMassKg() const
{
    return Leaf->GetMass();
}

FVector AVPHingedDoor::ResolvePushDirection(const FVector& Origin) const
{
    if (!HasAuthority() || !IsReady() || Origin.ContainsNaN()) return FVector::ZeroVector;
    const FVector Handle = HandlePoint();
    if (FVector::DistSquared(Origin, Handle) > FMath::Square(ReachCm)
        || GetWorld()->GetTimeSeconds() < LastPushAt + .23) return FVector::ZeroVector;

    const FVector Normal = Leaf->GetForwardVector();
    const double Side = FVector::DotProduct(Origin - Handle, Normal);
    if (FMath::Abs(Side) < 18.) return FVector::ZeroVector;
    return Side > 0. ? -Normal : Normal;
}

bool AVPHingedDoor::CanPushFrom(const FVector& Origin) const
{
    return !ResolvePushDirection(Origin).IsNearlyZero();
}

bool AVPHingedDoor::PushFrom(const FVector& Origin)
{
    const FVector Direction = ResolvePushDirection(Origin);
    if (Direction.IsNearlyZero()) return false;
    if (bUseCloser && CloserDelaySeconds > 0.f)
    {
        GetWorldTimerManager().ClearTimer(CloserWakeTimer);
        SetCloserActive(false);
        GetWorldTimerManager().SetTimer(CloserDelayTimer, this, &AVPHingedDoor::ResumeCloser,
            FMath::Clamp(CloserDelaySeconds, .01f, 8.f), false);
    }
    Leaf->AddImpulseAtLocation(Direction * FMath::Clamp(PushImpulse, 100.f, 4200.f), HandlePoint());
    if (bUseCloser && CloserDelaySeconds <= 0.f) ResumeCloser();
    LastPushAt = GetWorld()->GetTimeSeconds();
    return true;
}

void AVPHingedDoor::SetCloserActive(bool bActive)
{
    Hinge->SetOrientationDriveTwistAndSwing(bActive, false);
    Hinge->SetAngularVelocityDriveTwistAndSwing(bActive, false);
}

void AVPHingedDoor::ResumeCloser()
{
    SetCloserActive(true);
    Leaf->WakeAllRigidBodies();
    CloserWakeUntil = GetWorld()->GetTimeSeconds() + 10.;
    GetWorldTimerManager().SetTimer(CloserWakeTimer, this, &AVPHingedDoor::KeepCloserMoving, .14f, true);
}

void AVPHingedDoor::KeepCloserMoving()
{
    if (!IsReady() || GetWorld()->GetTimeSeconds() >= CloserWakeUntil || FMath::Abs(SwingDegrees()) <= 1.5)
    {
        GetWorldTimerManager().ClearTimer(CloserWakeTimer);
        return;
    }

    // A solver island may sleep during a slow return with the drive still active.
    if (!Leaf->IsAnyRigidBodyAwake()) Leaf->WakeAllRigidBodies();
}

bool AVPHingedDoor::ResetToClosed()
{
    if (!HasAuthority() || !bReady) return false;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPHingeReset), false, this);
    const FCollisionResponseParams Response(Leaf->GetCollisionResponseToChannels());
    if (GetWorld()->OverlapBlockingTestByChannel(ClosedTransform.GetLocation(), ClosedTransform.GetRotation(),
        Leaf->GetCollisionObjectType(), Leaf->GetCollisionShape(), Query, Response)) return false;

    Hinge->BreakConstraint();
    Leaf->SetWorldTransform(ClosedTransform, false, nullptr, ETeleportType::ResetPhysics);
    Leaf->SetPhysicsLinearVelocity(FVector::ZeroVector);
    Leaf->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector);
    GetWorldTimerManager().ClearTimer(CloserDelayTimer);
    GetWorldTimerManager().ClearTimer(CloserWakeTimer);
    SetCloserActive(bUseCloser);
    ConnectHinge();
    LastPushAt = -1.;
    ForceNetUpdate();
    return IsReady();
}
