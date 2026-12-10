#include "VPCharacter.h"

#include "VPAdenStoryGameMode.h"
#include "VPGameState.h"
#include "VPStoryGameState.h"
#include "VPTraversalLab.h"
#include "VPWeaponRules.h"
#include "VPWeaponViewPose.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
const FVector Rest(40., 19., -17.);
const FVector RaisedSight(36., 0., -5.);
const FVector MagazineRest(-3., 0., -5.);
constexpr TCHAR MetalFinish[] = TEXT("/Game/Materials/Equipment/M_VPEquipmentMetal.M_VPEquipmentMetal");
constexpr TCHAR PolymerFinish[] = TEXT("/Game/Materials/Equipment/M_VPEquipmentPolymer.M_VPEquipmentPolymer");
constexpr TCHAR LaminateFinish[] = TEXT("/Game/Materials/Equipment/M_VPEquipmentLaminate.M_VPEquipmentLaminate");
constexpr TCHAR EquipmentSurface[] = TEXT("/Game/Materials/Equipment/T_VPEquipmentSurface.T_VPEquipmentSurface");
constexpr TCHAR LaminateMesh[] = TEXT("/Game/Equipment/FirstPerson/SM_VPAKMLaminate.SM_VPAKMLaminate");
constexpr TCHAR TexturedLaminateFinish[] = TEXT("/Game/Equipment/FirstPerson/M_VPAKMLaminate.M_VPAKMLaminate");
constexpr TCHAR LaminateBaseColor[] = TEXT("/Game/Equipment/FirstPerson/T_VPAKMLaminateBaseColor.T_VPAKMLaminateBaseColor");
constexpr TCHAR LaminateRoughness[] = TEXT("/Game/Equipment/FirstPerson/T_VPAKMLaminateRoughness.T_VPAKMLaminateRoughness");
constexpr TCHAR LaminateNormal[] = TEXT("/Game/Equipment/FirstPerson/T_VPAKMLaminateNormal.T_VPAKMLaminateNormal");

bool HasEquipmentTexture(const UMaterialInterface& Material, FName Parameter, const TCHAR* ExpectedPath)
{
    UTexture* Texture = nullptr;
    return Material.GetTextureParameterValue(FMaterialParameterInfo(Parameter), Texture)
        && GetPathNameSafe(Texture) == ExpectedPath;
}
}

void AVPCharacter::BuildWeaponView()
{
    FirstPersonRenderAnchor = CreateDefaultSubobject<USceneComponent>(TEXT("FirstPersonRenderAnchor"));
    FirstPersonRenderAnchor->SetupAttachment(BodyCamera);
    WeaponViewRoot = CreateDefaultSubobject<USceneComponent>(TEXT("FirstPersonWeaponRoot"));
    WeaponViewRoot->SetupAttachment(FirstPersonRenderAnchor);
    WeaponViewRoot->SetRelativeLocation(Rest);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> Box(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    WeaponViewBox = Box.Object;
    WeaponViewCylinder = Cylinder.Object;
}

void AVPCharacter::CreateWeaponPresentation(FVPFirstPersonWeapon& View, EVPWeaponModel Model)
{
    if (!WeaponViewBox || !WeaponViewCylinder) return;
    const auto Pivot = [&](USceneComponent* Parent, const FVector& Position)
    {
        auto* Component = NewObject<USceneComponent>(this);
        AddInstanceComponent(Component);
        Component->SetupAttachment(Parent);
        Component->SetRelativeLocation(Position);
        Component->RegisterComponent();
        return Component;
    };
    View.Root = Pivot(WeaponViewRoot.Get(), FVector::ZeroVector);
    View.Magazine = Pivot(View.Root.Get(), MagazineRest);

    // The factory only produces exterior render components with no gameplay collision.
    auto* Metal = LoadObject<UMaterialInterface>(nullptr, MetalFinish, nullptr, LOAD_NoWarn);
    auto* Polymer = Model == EVPWeaponModel::M4A1
        ? LoadObject<UMaterialInterface>(nullptr, PolymerFinish, nullptr, LOAD_NoWarn) : nullptr;
    auto* Laminate = Model == EVPWeaponModel::AKM
        ? LoadObject<UMaterialInterface>(nullptr, LaminateFinish, nullptr, LOAD_NoWarn) : nullptr;
    const auto AddMesh = [&](UStaticMesh* Shape, USceneComponent* Parent, const FTransform& Transform, UMaterialInterface* Finish)
    {
        auto* Mesh = NewObject<UStaticMeshComponent>(this);
        AddInstanceComponent(Mesh);
        Mesh->SetupAttachment(Parent ? Parent : View.Root.Get());
        Mesh->SetStaticMesh(Shape);
        Mesh->SetRelativeTransform(Transform);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetOnlyOwnerSee(true);
        Mesh->SetCastShadow(false);
        if (Finish) Mesh->SetMaterial(0, Finish);
        Mesh->RegisterComponent();
        if (Finish && (Finish == Metal || Finish == Polymer))
            Mesh->SetCustomPrimitiveDataVector3(0, Mesh->GetComponentScale().GetAbs());
        return Mesh;
    };
    const auto Part = [&](const FVector& Position, const FVector& Size, UMaterialInterface* Finish,
        const FRotator& Rotation = FRotator::ZeroRotator, bool bRound = false, USceneComponent* Parent = nullptr)
    {
        return AddMesh(bRound ? WeaponViewCylinder.Get() : WeaponViewBox.Get(), Parent,
            FTransform(Rotation, Position, Size / 100.), Finish);
    };

    // Render-space blockouts are authored independently from the models' gameplay parameters.
    if (Model == EVPWeaponModel::AKM)
    {
        View.Receiver = Part({1., 0., .1}, {24., 5.6, 6.5}, Metal);
        // The cylinder runs along local Z, which becomes X after the pitch.
        Part({.5, 0., 3.1}, {2.9, 5.1, 22.}, Metal, {90., 0., 0.}, true);
        auto* Furniture = LoadObject<UStaticMesh>(nullptr, LaminateMesh, nullptr, LOAD_NoWarn);
        if (Furniture && GetPathNameSafe(Furniture->GetMaterial(0)) == TexturedLaminateFinish)
            View.Stock = AddMesh(Furniture, View.Root.Get(), FTransform::Identity, nullptr);
        else
        {
            // Keep editor maps playable before asset authoring. Visual proof requires the imported mesh.
            View.Stock = Part({-22., 0., -1.5}, {22., 4.4, 6.5}, Laminate, {-7., 0., 0.});
            Part({17.2, 0., 1.1}, {14., 5.4, 4.9}, Laminate);
            Part({18., 0., 4.}, {12., 4., 2.4}, Laminate);
        }
        Part({-32., 0., -2.3}, {1.1, 4.7, 7.1}, Metal);
        Part({32., 0., 1.6}, {2.4, 2.4, 19.}, Metal, {90., 0., 0.}, true);
        Part({35., 0., 3.}, {2.3, 3.2, 3.8}, Metal);
        Part({35., -1.3, 5.}, {2.3, .8, 2.7}, Metal);
        Part({35., 1.3, 5.}, {2.3, .8, 2.7}, Metal);
        Part({11., 0., 5.}, {2.5, 4.6, 1.3}, Metal);
        Part({-10., 0., -7.9}, {4.6, 3.6, 9.5}, Laminate, {-19., 0., 0.});
        Part({0., 0., -1.9}, {6.1, 3.2, 5.3}, Metal, {10., 0., 0.}, false, View.Magazine.Get());
        Part({.9, 0., -6.1}, {6.1, 3.2, 5.3}, Metal, {24., 0., 0.}, false, View.Magazine.Get());
        Part({3.1, 0., -10.3}, {6., 3.2, 5.9}, Metal, {42., 0., 0.}, false, View.Magazine.Get());
        View.Action = Part({-3., 3., 1.4}, {3.4, 2., 1.6}, Metal);
    }
    else
    {
        View.Receiver = Part({1., 0., 0.}, {23., 5.8, 6.3}, Metal);
        Part({2., 0., 3.8}, {22., 4.6, 1.6}, Metal);
        Part({-18., 0., 2.}, {3.5, 3.5, 14.}, Metal, {90., 0., 0.}, true);
        View.Stock = Part({-24., 0., .1}, {13., 4.4, 5.2}, Polymer);
        Part({-30., 0., -2.2}, {2.2, 4.7, 9.7}, Polymer);
        Part({20., 0., 1.7}, {16., 5.7, 5.1}, Polymer);
        Part({20., 0., 4.3}, {16., 3.8, 1.}, Metal);
        Part({33., 0., 1.6}, {2.2, 2.2, 14.}, Metal, {90., 0., 0.}, true);
        Part({29., 0., 3.2}, {3., 3.3, 3.4}, Metal);
        Part({29., -.95, 5.}, {1.8, .7, 2.4}, Metal);
        Part({29., .95, 5.}, {1.8, .7, 2.4}, Metal);
        Part({-7., -1.6, 5.}, {2.8, 1.4, 2.4}, Metal);
        Part({-7., 1.6, 5.}, {2.8, 1.4, 2.4}, Metal);
        Part({-10., 0., -8.}, {4.9, 3.8, 10.4}, Polymer, {-17., 0., 0.});
        Part({0., 0., -2.5}, {6.1, 3.2, 6.}, Metal, {}, false, View.Magazine.Get());
        Part({.7, 0., -7.4}, {6.1, 3.2, 5.8}, Metal, {15., 0., 0.}, false, View.Magazine.Get());
        View.Action = Part({-7., 3., 1.8}, {4.9, 1.3, 1.4}, Metal);
    }
}

bool AVPCharacter::HasWeaponView() const
{
    const auto& Active = WeaponModel == EVPWeaponModel::AKM ? AKMView : M4A1View;
    const auto& Inactive = WeaponModel == EVPWeaponModel::AKM ? M4A1View : AKMView;
    const bool bValid = FirstPersonRenderAnchor && FirstPersonRenderAnchor->GetAttachParent() == BodyCamera.Get()
        && WeaponViewRoot && WeaponViewRoot->GetAttachParent() == FirstPersonRenderAnchor.Get()
        && Active.Root && Active.Root->IsVisible() && (!Inactive.Root || !Inactive.Root->IsVisible())
        && Active.Receiver && Active.Receiver->GetStaticMesh()
        && Active.Magazine && Active.Magazine->GetAttachParent() == Active.Root.Get()
        && Active.Stock && Active.Stock->GetStaticMesh() && Active.Action && Active.Action->GetStaticMesh()
        && GetPathNameSafe(Active.Receiver->GetMaterial(0)) == MetalFinish
        && Active.Receiver->GetCollisionEnabled() == ECollisionEnabled::NoCollision
        && Active.Stock->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
    if (!bValid) return false;
    if (!HasEquipmentTexture(*Active.Receiver->GetMaterial(0), TEXT("EquipmentSurface"), EquipmentSurface)) return false;
    const auto* Finish = Active.Stock->GetMaterial(0);
    if (WeaponModel != EVPWeaponModel::AKM)
        return Finish && Finish->GetPathName() == PolymerFinish
            && HasEquipmentTexture(*Finish, TEXT("EquipmentSurface"), EquipmentSurface);

    return GetPathNameSafe(Active.Stock->GetStaticMesh()) == LaminateMesh
        && Active.Stock->GetRelativeTransform().Equals(FTransform::Identity)
        && Finish && Finish->GetPathName() == TexturedLaminateFinish
        && HasEquipmentTexture(*Finish, TEXT("LaminateBaseColor"), LaminateBaseColor)
        && HasEquipmentTexture(*Finish, TEXT("LaminateRoughness"), LaminateRoughness)
        && HasEquipmentTexture(*Finish, TEXT("LaminateNormal"), LaminateNormal);
}

void AVPCharacter::Landed(const FHitResult& Hit)
{
    if (IsLocallyControlled() && IsAlive() && GetWorld())
    {
        LandedAt = GetWorld()->GetTimeSeconds();
        const FVector Velocity = GetCharacterMovement()->Velocity;
        LandedStrength = VPWeaponView::LandingStrength(-FVector::DotProduct(Velocity, Hit.ImpactNormal));
    }
    Super::Landed(Hit);
}

void AVPCharacter::BeginSight()
{
    if (IsLocallyControlled() && IsAlive() && !IsDesktopInputBlocked()) bSightHeld = true;
}

void AVPCharacter::EndSight()
{
    bSightHeld = false;
}

void AVPCharacter::UpdateWeaponView(float DeltaSeconds)
{
    if (!WeaponViewRoot) return;
    bool bShow = false;
    if (IsLocallyControlled() && IsAlive() && GetWorld() && !IsDesktopInputBlocked())
    {
        if (const auto* Aden = GetWorld()->GetGameState<AVPAdenStoryState>())
            bShow = VPAdenCampaign::Mode(Aden->Progress.Beat) == VPAdenCampaign::EMode::Encounter;
        else if (const auto* Match = GetWorld()->GetGameState<AVPGameState>())
            bShow = Cast<AVPStoryGameState>(Match) != nullptr || (Match->bRoundStarted && !Match->bRoundComplete);
        else if (const auto* Lab = Cast<AVPTraversalLabController>(GetController()))
            bShow = Lab->IsEquipmentReview();
    }
    auto& View = WeaponModel == EVPWeaponModel::AKM ? AKMView : M4A1View;
    auto& Hidden = WeaponModel == EVPWeaponModel::AKM ? M4A1View : AKMView;
    if (Hidden.Root && Hidden.Root->IsVisible()) Hidden.Root->SetVisibility(false, true);
    if (bShow && !View.Root) CreateWeaponPresentation(View, WeaponModel);
    if (View.Root && View.Root->IsVisible() != bShow) View.Root->SetVisibility(bShow, true);
    if (!bShow || !View.Root)
    {
        if (IsLocallyControlled()) BodyCamera->SetFieldOfView(VPWeaponView::HipFov);
        WeaponViewMotion = {};
        WeaponViewTranslationLag = {};
        PreviousWeaponViewRotation.Reset();
        ObstructionBlend = 0.;
        bSightBlockedBySurface = false;
        SightBlend = 0.;
        EquipProgress = 1.;
        SprintWeaponBlend = 0.;
        return;
    }
    if (!PresentedWeapon.IsSet() || PresentedWeapon.GetValue() != WeaponModel)
    {
        PresentedWeapon = WeaponModel;
        EquipProgress = 0.;
        SightBlend = 0.;
    }
    EquipProgress = VPWeaponView::Approach(EquipProgress, true, DeltaSeconds, 5.);
    const double Equip = VPWeaponView::EquipWeight(EquipProgress);
    const bool bReadyForSight = Equip <= .01;

    const FRotator Rotation = GetControlRotation();
    const bool bAimingPose = bSightHeld && bReadyForSight && !bReloading && !bSprinting;
    const FVector& PoseOffset = bAimingPose ? RaisedSight : Rest;
    // Probe the presentation's shoulder offset so a door jamb can lower the rig.
    const FVector Origin = BodyCamera->GetComponentLocation() + Rotation.RotateVector({0., PoseOffset.Y, PoseOffset.Z});
    const FVector End = Origin + Rotation.Vector() * VPWeaponView::ClearanceProbeLength;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPWeaponViewClearance), true, this);
    FHitResult Hit;
    double SurfaceBlend = 0.;
    if (GetWorld()->SweepSingleByChannel(Hit, Origin, End, FQuat::Identity, ECC_Visibility,
        FCollisionShape::MakeSphere(5.f), Query))
        SurfaceBlend = VPWeaponView::ClearanceBlend(Hit.bStartPenetrating ? 0. : Hit.Distance);
    bSightBlockedBySurface = VPWeaponView::SightBlockedBySurface(SurfaceBlend, bSightBlockedBySurface);
    const bool bRaiseSight = VPWeaponView::CanRaiseSight(bSightHeld, bReadyForSight, bReloading, bSprinting, bSightBlockedBySurface);
    SightBlend = VPWeaponView::Approach(SightBlend, bRaiseSight, DeltaSeconds, 6.);
    ObstructionBlend = VPWeaponView::ApproachClearance(ObstructionBlend, SurfaceBlend, DeltaSeconds);
    BodyCamera->SetFieldOfView(FMath::Lerp(VPWeaponView::HipFov, VPWeaponView::SightFov, float(SightBlend)));

    const bool bEmpty = MagazineRounds == 0;
    const double Phase = bReloading ? 1. - double(ReloadSecondsRemaining()) /
        VPWeaponRules::ReloadDuration(GetWeaponProfile(), MagazineRounds) : -1.;
    float ShotPulse = 0.f;
    GetShotCue(ShotPulse);
    const bool bRunPose = bSprinting && !bReloading;
    SprintWeaponBlend = VPWeaponView::Approach(SprintWeaponBlend, bRunPose, DeltaSeconds, bRunPose ? 7. : 9.);
    const auto Pose = VPWeaponView::Pose(Phase, bEmpty, SprintWeaponBlend, ShotPulse);
    const FVector Position = FMath::Lerp(Rest, RaisedSight, SightBlend);
    const double Landing = VPWeaponView::LandingDip(GetWorld()->GetTimeSeconds() - LandedAt, LandedStrength);
    const FRotator Turn = (Rotation - PreviousWeaponViewRotation.Get(Rotation)).GetNormalized();
    const auto* Movement = GetCharacterMovement();
    const bool bGrounded = Movement->IsMovingOnGround();
    const FVector GroundVelocity = bGrounded ? Movement->Velocity : FVector::ZeroVector;
    const FRotator GroundRotation(0., Rotation.Yaw, 0.);
    const FVector Right = GroundRotation.RotateVector(FVector::RightVector);
    const FVector Forward = GroundRotation.Vector();
    const bool bCrouching = Movement->IsCrouching();
    VPWeaponView::AdvanceMotion(WeaponViewMotion, GroundVelocity.Size2D(), FVector::DotProduct(GroundVelocity, Right),
        Turn.Pitch, Turn.Yaw, DeltaSeconds, bCrouching, Movement->IsFalling());
    WeaponViewTranslationLag.Advance(GroundVelocity.X, GroundVelocity.Y, Forward.X, Forward.Y, DeltaSeconds, bGrounded);
    PreviousWeaponViewRotation = Rotation;
    const double Cycle = LocomotionCadence.Cycle() * 2. * UE_DOUBLE_PI;
    const double MotionBlend = (1. - Equip) * (1. - SightBlend) * (1. - ObstructionBlend) * (bReloading ? .35 : 1.);
    const double Gait = WeaponViewMotion.Pace * (1. - .5 * WeaponViewMotion.Crouch) * (1. - WeaponViewMotion.Air);
    const double StepSide = FMath::Sin(Cycle) * Gait;
    const double StepRise = -FMath::Cos(2. * Cycle) * Gait;
    const double StanceLower = 2.2 * WeaponViewMotion.Crouch + 3. * WeaponViewMotion.Air;
    const double ForwardLag = WeaponViewTranslationLag.Forward * MotionBlend;
    WeaponViewRoot->SetRelativeLocation(Position + FVector(-1.8 * ShotPulse - 10. * ObstructionBlend - 2.5 * ForwardLag,
        (1.4 * StepSide + 1.2 * WeaponViewMotion.Strafe) * MotionBlend,
        -Pose.Lower - 12. * Equip - 9. * ObstructionBlend - Landing * (1. - .65 * SightBlend)
            + (StepRise - StanceLower) * MotionBlend));
    WeaponViewRoot->SetRelativeRotation(FRotator(
        1.5 * ShotPulse - 10. * Equip - 22. * ObstructionBlend + WeaponViewMotion.PitchLag * MotionBlend - 2. * ForwardLag,
        WeaponViewMotion.YawLag * MotionBlend,
        Pose.Roll - 8. * Equip + (1.8 * StepSide - 3. * WeaponViewMotion.Strafe) * MotionBlend));
    View.Magazine->SetRelativeLocation(MagazineRest - FVector(0., 0., Pose.MagazineDrop));
    const double Bias = WeaponModel == EVPWeaponModel::AKM ? 19. : 7.;
    View.Magazine->SetRelativeRotation(FRotator(-Bias * Pose.MagazineDrop / VPWeaponView::MagazineTravel, 0., 0.));
    const FVector ActionRest(WeaponModel == EVPWeaponModel::AKM ? -3. : -7., 3.,
        WeaponModel == EVPWeaponModel::AKM ? 1.4 : 1.8);
    View.Action->SetRelativeLocation(ActionRest - FVector(Pose.BoltPull, 0., 0.));
}
