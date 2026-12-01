#include "VPTraversalLab.h"

#include "VPCargoPlatform.h"
#include "VPCharacter.h"
#include "VPPhysicsProp.h"
#include "VPVisualSmoke.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TargetPoint.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerInput.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
const FName CourseStarts[] = {TEXT("LabStairStart"), TEXT("LabRampStart"), TEXT("LabCarrierDock"),
    TEXT("LabCrateStation"), TEXT("LabRunwayStart")};

const ATargetPoint* FindCourseMarker(UWorld* World, FName Tag)
{
    for (TActorIterator<ATargetPoint> Marker(World); Marker; ++Marker)
        if (Marker->ActorHasTag(Tag)) return *Marker;
    return nullptr;
}

bool PlaceAtCoursePoint(AVPCharacter& Pawn, const FVector& Floor, const FRotator& Heading, bool bCheckEncroachment)
{
    const FVector Centre = Floor + FVector(0., 0., Pawn.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 4.);
    if (!Pawn.TeleportTo(Centre, FRotator(0., Heading.Yaw, 0.), false, !bCheckEncroachment)) return false;
    auto* Movement = Pawn.GetCharacterMovement();
    Movement->StopMovementImmediately();
    Movement->SetMovementMode(MOVE_Falling);
    Pawn.GetController()->SetControlRotation(Heading);
    return true;
}
}

void AVPTraversalLabController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVPTraversalLabController::ResetCourse);
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AVPTraversalLabController::OnPracticePush);
    const FKey Keys[] = {EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4, EKeys::F10};
    static_assert(UE_ARRAY_COUNT(Keys) == UE_ARRAY_COUNT(CourseStarts));
    if (PlayerInput)
    {
        // The inherited development bindings execute alongside the course shortcuts.
        PlayerInput->DebugExecBindings.RemoveAll([&Keys](const FKeyBind& Binding)
        {
            return Binding.Command.StartsWith(TEXT("viewmode ")) && MakeArrayView(Keys).Contains(Binding.Key);
        });
    }
    for (int32 I = 0; I < int32(UE_ARRAY_COUNT(Keys)); ++I)
    {
        FInputKeyBinding Binding(FInputChord(Keys[I]), IE_Pressed);
        Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Tag = CourseStarts[I]] { GoToCourse(Tag); });
        InputComponent->KeyBindings.Add(MoveTemp(Binding));
    }
}

bool AVPTraversalLabController::GoToCourse(FName Tag)
{
    auto* LabCharacter = Cast<AVPCharacter>(GetPawn());
    if (!LabCharacter || !LabCharacter->IsAlive() || GetNetMode() != NM_Standalone || IsDesktopMenuOpen()) return false;
    const auto* Marker = FindCourseMarker(GetWorld(), Tag);
    return Marker && PlaceAtCoursePoint(*LabCharacter, Marker->GetActorLocation(), Marker->GetActorRotation(), true);
}

AVPPhysicsProp* AVPTraversalLabController::FindPracticeProp() const
{
    const auto* LabCharacter = Cast<AVPCharacter>(GetPawn());
    if (!LabCharacter || !LabCharacter->IsAlive() || !LabCharacter->BodyCamera || GetNetMode() != NM_Standalone
        || IsDesktopMenuOpen() || IsPracticeRunning()) return nullptr;
    const FVector Eye = LabCharacter->BodyCamera->GetComponentLocation();
    const FVector Forward = GetControlRotation().Vector();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPLabPropPush), false, LabCharacter);
    FHitResult Hit;
    if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Forward * 225., ECC_Visibility, Query)) return nullptr;
    auto* Prop = Cast<AVPPhysicsProp>(Hit.GetActor());
    return Prop && Hit.GetComponent() == Prop->Body.Get() && Prop->Body->IsSimulatingPhysics() ? Prop : nullptr;
}

bool AVPTraversalLabController::CanPushPracticeProp() const
{
    return !GetControlRotation().Vector().GetSafeNormal2D().IsNearlyZero() && FindPracticeProp();
}

bool AVPTraversalLabController::PushPracticeProp()
{
    auto* Prop = FindPracticeProp();
    const FVector Along = GetControlRotation().Vector().GetSafeNormal2D();
    if (!Prop || Along.IsNearlyZero()) return false;
    PracticeProp = Prop;
    PracticeStart = Prop->GetActorLocation();
    PracticeUntil = GetWorld()->GetTimeSeconds() + 2.;
    PracticeMassKg = Prop->Body->GetMass();
    PracticeTravelCm = PracticePeakSpeed = 0.;
    Prop->Body->AddImpulse(Along * 1400.);
    return true;
}

void AVPTraversalLabController::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!IsPracticeRunning()) return;
    if (const auto* Prop = PracticeProp.Get())
    {
        PracticeTravelCm = FVector::Dist2D(PracticeStart, Prop->GetActorLocation());
        PracticePeakSpeed = FMath::Max(PracticePeakSpeed, Prop->Body->GetPhysicsLinearVelocity().Size2D());
        if (GetWorld()->GetTimeSeconds() < PracticeUntil) return;
    }
    PracticeUntil = -1.;
    PracticeProp.Reset();
}

FString AVPTraversalLabController::DescribePracticeProp() const
{
    if (PracticeMassKg <= 0.) return TEXT("Aim at a crate and press F to measure its slide");
    return FString::Printf(TEXT("%s   %.0f kg   |   %.0f cm travel   |   %.0f cm/s peak"),
        IsPracticeRunning() ? TEXT("Measuring") : TEXT("Result"), PracticeMassKg, PracticeTravelCm, PracticePeakSpeed);
}

void AVPTraversalLabController::ResetCourse()
{
    if (GetNetMode() == NM_Standalone && !IsDesktopMenuOpen())
        UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Maps/TraversalLab")));
}

void AVPTraversalLabHUD::DrawHUD()
{
    const auto* Desktop = Cast<AVPTraversalLabController>(PlayerOwner);
    const auto* Pawn = Desktop ? Cast<AVPCharacter>(Desktop->GetPawn()) : nullptr;
    if (!Canvas || !Pawn) return;
    if (Desktop->IsDesktopMenuOpen())
    {
        Super::DrawHUD();
        return;
    }
    const float Scale = FMath::Clamp(Canvas->ClipX / 1280.f, .72f, 1.35f);
    const FLinearColor Ink(.85f, .93f, .93f);
    const FLinearColor Accent(.93f, .72f, .28f);
    DrawRect(FLinearColor(.018f, .029f, .042f, .92f), 20.f * Scale, 20.f * Scale, 515.f * Scale, 142.f * Scale);
    DrawText(TEXT("TRAVERSAL LAB"), Accent, 35.f * Scale, 31.f * Scale, nullptr, 1.3f * Scale);
    DrawText(TEXT("F1 Stairs   F2 Ramp   F3 Carrier   F4 Crates   F10 Jump lane"), Ink,
        35.f * Scale, 62.f * Scale, nullptr, Scale);
    const auto* Movement = Pawn->GetCharacterMovement();
    const auto* Base = Cast<UPrimitiveComponent>(Pawn->GetMovementBaseObject());
    const auto* Platform = Base ? Cast<AVPCargoPlatform>(Base->GetOwner()) : nullptr;
    const TCHAR* Contact = Platform ? TEXT("Carrier") : Movement->IsMovingOnGround() ? TEXT("Grounded") : TEXT("Airborne");
    DrawText(FString::Printf(TEXT("%s   |   %.1f m/s   |   %u steps"), Contact,
        Movement->Velocity.Size2D() / 100., Pawn->GetFootstepSequence()), Ink, 35.f * Scale, 86.f * Scale, nullptr, Scale);
    DrawText(Desktop->DescribePracticeProp(), Ink, 35.f * Scale, 109.f * Scale, nullptr, .94f * Scale);
    DrawText(TEXT("Space Jump   C Crouch   F6 Reset   ESC Menu"), Ink,
        35.f * Scale, 133.f * Scale, nullptr, .9f * Scale);
    const bool bCanPush = Desktop->CanPushPracticeProp();
    DrawRect(bCanPush ? Accent : FLinearColor(1.f, 1.f, 1.f, .63f), Canvas->ClipX * .5f - 2. * Scale,
        Canvas->ClipY * .5f - 2. * Scale, 4. * Scale, 4. * Scale);
    if (bCanPush)
    {
        DrawRect(FLinearColor(.018f, .029f, .042f, .92f), Canvas->ClipX * .5f - 50.f * Scale,
            Canvas->ClipY * .5f + 13.f * Scale, 100.f * Scale, 30.f * Scale);
        DrawText(TEXT("F  Push crate"), Accent, Canvas->ClipX * .5f - 42.f * Scale,
            Canvas->ClipY * .5f + 19.f * Scale, nullptr, .95f * Scale);
    }
}

AVPTraversalLabMode::AVPTraversalLabMode()
{
    DefaultPawnClass = AVPCharacter::StaticClass();
    PlayerControllerClass = AVPTraversalLabController::StaticClass();
    HUDClass = AVPTraversalLabHUD::StaticClass();
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
}

void AVPTraversalLabMode::BeginPlay()
{
    Super::BeginPlay();
#if !UE_BUILD_SHIPPING
    if (GetNetMode() == NM_Standalone && FParse::Param(FCommandLine::Get(), TEXT("VPLabSmoke")))
    {
        StartedAt = GetWorld()->GetTimeSeconds();
        SetActorTickEnabled(true);
    }
#endif
}

bool AVPTraversalLabMode::PlacePawn(AVPCharacter& Pawn, const FVector& Floor, const FRotator& Heading) const
{
    return PlaceAtCoursePoint(Pawn, Floor, Heading, false);
}

bool AVPTraversalLabMode::StartRoute(AVPCharacter& Pawn, FName Start, FName End)
{
    const auto* First = FindCourseMarker(GetWorld(), Start);
    const auto* Last = FindCourseMarker(GetWorld(), End);
    if (!First || !Last) return false;
    RouteStart = First->GetActorLocation();
    RouteEnd = Last->GetActorLocation();
    FirstStep = Pawn.GetFootstepSequence();
    return PlacePawn(Pawn, RouteStart, (RouteEnd - RouteStart).GetSafeNormal2D().Rotation());
}

void AVPTraversalLabMode::OnRunwayLanding(const FHitResult&)
{
    if (Stage != EProof::RunningJump) return;
    if (const auto* Player = GetWorld()->GetFirstPlayerController())
        if (const APawn* Pawn = Player->GetPawn()) RunwayContact = Pawn->GetActorLocation();
}

void AVPTraversalLabMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
#if !UE_BUILD_SHIPPING
    auto* Desktop = Cast<AVPTraversalLabController>(GetWorld()->GetFirstPlayerController());
    auto* Pawn = Desktop ? Cast<AVPCharacter>(Desktop->GetPawn()) : nullptr;
    if (!Pawn) return;
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now > StartedAt + 55.)
    {
        FinishDiagnostic(*Desktop, false);
        return;
    }
    switch (Stage)
    {
    case EProof::Prepare:
        if (!DiagnosticCapture) DiagnosticCapture = VPCreateVisualSmokeCapture(Desktop);
        if (Now < StartedAt + 1.5) return;
        for (TActorIterator<AVPCargoPlatform> It(GetWorld()); It; ++It) Carrier = *It;
        for (FName Tag : CourseStarts)
        {
            const auto* Marker = FindCourseMarker(GetWorld(), Tag);
            if (Marker && Desktop->GoToCourse(Tag) && FVector::Dist2D(Pawn->GetActorLocation(), Marker->GetActorLocation()) < 1.)
                ++VerifiedCourseStarts;
        }
        if (VerifiedCourseStarts != int32(UE_ARRAY_COUNT(CourseStarts))
            || !Desktop->GoToCourse(TEXT("LabCrateStation")) || !Desktop->CanPushPracticeProp())
            return FinishDiagnostic(*Desktop, false);
        if (!DiagnosticCapture || !Carrier.IsValid() || !StartRoute(*Pawn, TEXT("LabStairStart"), TEXT("LabStairEnd")))
            return FinishDiagnostic(*Desktop, false);
        Stage = EProof::Stance;
        break;
    case EProof::Stance:
    {
        auto* Movement = Pawn->GetCharacterMovement();
        if (!Movement->IsMovingOnGround()) break;
        FMinimalViewInfo StandingView, CrouchedView, RestoredView;
        Pawn->CalcCamera(0.f, StandingView);
        Movement->Crouch();
        if (!Movement->IsCrouching()) return FinishDiagnostic(*Desktop, false);
        Pawn->CalcCamera(0.f, CrouchedView);
        const auto* RenderAnchor = Cast<USceneComponent>(Pawn->GetDefaultSubobjectByName(TEXT("FirstPersonRenderAnchor")));
        bFirstPersonAnchorVerified = RenderAnchor && RenderAnchor->GetComponentLocation().Equals(CrouchedView.Location, .1);
        CrouchEntryPopCm = FMath::Abs(CrouchedView.Location.Z - StandingView.Location.Z);
        Movement->UnCrouch();
        if (Movement->IsCrouching()) return FinishDiagnostic(*Desktop, false);
        Pawn->CalcCamera(0.f, RestoredView);
        CrouchExitPopCm = FMath::Abs(RestoredView.Location.Z - CrouchedView.Location.Z);
        bFirstPersonAnchorVerified &= RenderAnchor && RenderAnchor->GetComponentLocation().Equals(RestoredView.Location, .1);
        if (CrouchEntryPopCm > 4. || CrouchExitPopCm > 4. || !bFirstPersonAnchorVerified)
            return FinishDiagnostic(*Desktop, false);
        Stage = EProof::Stairs;
        break;
    }
    case EProof::Stairs:
    case EProof::Ramp:
    {
        const FVector Axis = (RouteEnd - RouteStart).GetSafeNormal2D();
        if (Stage == EProof::Stairs)
        {
            FMinimalViewInfo Rendered;
            Pawn->CalcCamera(0.f, Rendered);
            PeakStairView = FMath::Max(PeakStairView, Pawn->BodyCamera->GetComponentLocation().Z - Rendered.Location.Z);
        }
        if (FVector::DotProduct(RouteEnd - Pawn->GetActorLocation(), Axis) > 45.)
        {
            Pawn->AddMovementInput(Axis, .6f);
            return;
        }
        const auto* Movement = Pawn->GetCharacterMovement();
        const double Rise = Movement->CurrentFloor.HitResult.ImpactPoint.Z - RouteStart.Z;
        if (!Movement->IsMovingOnGround() || !Movement->CurrentFloor.IsWalkableFloor()
            || Pawn->GetFootstepSequence() - FirstStep < 3 || !FMath::IsNearlyEqual(Rise, RouteEnd.Z - RouteStart.Z, 5.))
            return FinishDiagnostic(*Desktop, false);
        if (Stage == EProof::Stairs)
        {
            StairsRise = Rise;
            if (!StartRoute(*Pawn, TEXT("LabRampStart"), TEXT("LabRampEnd"))) return FinishDiagnostic(*Desktop, false);
            Stage = EProof::Ramp;
        }
        else
        {
            RampRise = Rise;
            Pawn->GetCharacterMovement()->StopMovementImmediately();
            JumpStartZ = Pawn->GetActorLocation().Z;
            JumpStepCount = Pawn->GetFootstepSequence();
            Pawn->Jump();
            Stage = EProof::Jump;
        }
        break;
    }
    case EProof::Jump:
    {
        const auto* Movement = Pawn->GetCharacterMovement();
        if (Movement->IsFalling())
        {
            JumpApexCm = FMath::Max(JumpApexCm, Pawn->GetActorLocation().Z - JumpStartZ);
            if (Pawn->GetFootstepSequence() != JumpStepCount) return FinishDiagnostic(*Desktop, false);
            break;
        }
        if (JumpApexCm < 1. || !Movement->IsMovingOnGround()) break;
        if (JumpLandedAt < 0.) JumpLandedAt = Now;
        FMinimalViewInfo View;
        Pawn->CalcCamera(0.f, View);
        const double Dip = Pawn->BodyCamera->GetComponentLocation().Z - View.Location.Z;
        LandingDipCm = FMath::Max(LandingDipCm, Dip);
        if (Now < JumpLandedAt + .4) break;
        if (JumpApexCm < 65. || JumpApexCm > 125. || LandingDipCm < .40 || LandingDipCm > 3.01 || FMath::Abs(Dip) > .05)
            return FinishDiagnostic(*Desktop, false);
        Pawn->StopJumping();
        if (!Desktop->GoToCourse(TEXT("LabRunwayStart"))) return FinishDiagnostic(*Desktop, false);
        Stage = EProof::Runup;
        break;
    }
    case EProof::Runup:
    {
        if (!Pawn->GetCharacterMovement()->IsMovingOnGround()) break;
        Pawn->AddMovementInput(FVector::ForwardVector);
        if (Pawn->GetActorLocation().X < -1410.) break;
        RunningJumpStart = Pawn->GetActorLocation();
        RunningJumpAt = Now;
        JumpStepCount = Pawn->GetFootstepSequence();
        Pawn->LandedDelegate.AddDynamic(this, &AVPTraversalLabMode::OnRunwayLanding);
        Pawn->Jump();
        Stage = EProof::RunningJump;
        break;
    }
    case EProof::RunningJump:
    {
        const auto* Movement = Pawn->GetCharacterMovement();
        const FVector Location = Pawn->GetActorLocation();
        FMinimalViewInfo View;
        Pawn->CalcCamera(0.f, View);
        RunwayFrames.Add({Now - RunningJumpAt, Location.X, Location.Z,
            View.Location.Z - Pawn->BodyCamera->GetComponentLocation().Z,
            Pawn->GetFootstepProgress(), Movement->IsMovingOnGround()});
        if (Movement->IsFalling())
        {
            if (Pawn->GetFootstepSequence() != JumpStepCount || Pawn->GetFootstepProgress() != 0.)
                return FinishDiagnostic(*Desktop, false);
            Pawn->AddMovementInput(FVector::ForwardVector);
            break;
        }
        if (!RunwayContact.IsSet() || !Movement->IsMovingOnGround()) break;
        Pawn->LandedDelegate.RemoveDynamic(this, &AVPTraversalLabMode::OnRunwayLanding);
        RunningJumpTravel = FVector::Dist2D(RunningJumpStart, *RunwayContact);
        LandingGroundTravel = FVector::Dist2D(Location, *RunwayContact);
        LandingCadenceTravel = Pawn->GetFootstepProgress() * VPFooting::StepLengthCm(false, false);
        bRunningLandingVerified = RunningJumpTravel > 250. && Pawn->GetFootstepSequence() == JumpStepCount
            && FMath::IsNearlyEqual(LandingCadenceTravel, LandingGroundTravel, .05);
        if (!bRunningLandingVerified) return FinishDiagnostic(*Desktop, false);
        Pawn->StopJumping();
        Pawn->GetCharacterMovement()->StopMovementImmediately();
        Stage = EProof::Board;
        break;
    }
    case EProof::Board:
    {
        const auto* Platform = Carrier.Get();
        if (!Platform) return FinishDiagnostic(*Desktop, false);
        if (Platform->GetTravelFraction() > .17 || FVector::DotProduct(Platform->GetVelocity(), Platform->GetTravelAxis()) < 40.) return;
        const FVector Floor(Platform->GetActorLocation().X, Platform->GetActorLocation().Y, Platform->Deck->Bounds.GetBox().Max.Z);
        if (!PlacePawn(*Pawn, Floor, Platform->GetTravelAxis().Rotation())) return FinishDiagnostic(*Desktop, false);
        RideAnchor = Platform->GetActorLocation();
        BoardStepCount = Pawn->GetFootstepSequence();
        Stage = EProof::Ride;
        break;
    }
    case EProof::Ride:
    {
        auto* Platform = Carrier.Get();
        if (!Platform) return FinishDiagnostic(*Desktop, false);
        const FVector Axis = Platform->GetTravelAxis();
        const FVector Current = Platform->GetActorLocation();
        RideDistance = FVector::DotProduct(Current - RideAnchor, Axis);
        if (RideDistance < 50.) return;
        if (Pawn->GetMovementBaseObject() != Platform->Deck.Get()) return FinishDiagnostic(*Desktop, false);
        const FVector Relative = Pawn->GetActorLocation() - Current;
        if (RideDistance < 70. || BoardPosition.IsZero()) BoardPosition = Relative;
        RiderDrift = FMath::Max(RiderDrift, FVector::Dist2D(Relative, BoardPosition));
        if (RideDistance < 225.) return;
        bRiderCadenceVerified = Pawn->GetFootstepSequence() == BoardStepCount && Pawn->GetFootstepProgress() < .01;
        if (!bRiderCadenceVerified || RiderDrift > 8. || !PlacePawn(*Pawn, RouteEnd, FRotator::ZeroRotator))
            return FinishDiagnostic(*Desktop, false);
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        const double Extent = Platform->Deck->Bounds.BoxExtent.X * FMath::Abs(Axis.X)
            + Platform->Deck->Bounds.BoxExtent.Y * FMath::Abs(Axis.Y);
        auto* Fixture = GetWorld()->SpawnActor<AStaticMeshActor>(Current + Axis * (Extent + 100.), Axis.Rotation(), Params);
        if (!Fixture) return FinishDiagnostic(*Desktop, false);
        auto* Mesh = Fixture->GetStaticMeshComponent();
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetStaticMesh(Platform->Deck->GetStaticMesh());
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Fixture->SetActorScale3D(FVector(.20, 2.8, .65));
        Obstacle = Fixture;
        Stage = EProof::Block;
        break;
    }
    case EProof::Block:
    {
        const auto* Platform = Carrier.Get();
        if (!Platform || !Obstacle.IsValid()) return FinishDiagnostic(*Desktop, false);
        if (!Platform->IsTravelBlocked()) return;
        if (BlockedAt < 0.)
        {
            BlockedAt = Now;
            BlockPosition = Platform->GetActorLocation();
        }
        if (Now - BlockedAt < .35) return;
        if (!BlockPosition.Equals(Platform->GetActorLocation(), 1.) || !Platform->GetVelocity().IsNearlyZero())
            return FinishDiagnostic(*Desktop, false);
        Obstacle->Destroy();
        Stage = EProof::Resume;
        break;
    }
    case EProof::Resume:
    {
        const auto* Platform = Carrier.Get();
        if (!Platform) return FinishDiagnostic(*Desktop, false);
        ResumeDistance = FVector::DotProduct(Platform->GetActorLocation() - BlockPosition, Platform->GetTravelAxis());
        if (ResumeDistance >= 105. && !Platform->IsTravelBlocked()) Stage = EProof::Practice;
        break;
    }
    case EProof::Practice:
    {
        const FName TrialTags[] = {TEXT("LabLightSmooth"), TEXT("LabHeavySmooth"), TEXT("LabLightCoarse")};
        if (PracticeIndex == int32(UE_ARRAY_COUNT(TrialTags)))
        {
            const bool bMassDifference = PracticeSpeed[0] > 75. && PracticeSpeed[1] > 16.
                && PracticeSpeed[0] > 2. * PracticeSpeed[1];
            const bool bGripDifference = PracticeTravel[0] > 32. && PracticeTravel[2] < .55 * PracticeTravel[0];
            if (!bMassDifference || !bGripDifference
                || !StartRoute(*Pawn, TEXT("LabLowClearanceStart"), TEXT("LabLowClearanceEnd")))
                return FinishDiagnostic(*Desktop, false);
            Pawn->Crouch();
            Stage = EProof::LowClearance;
            break;
        }
        if (!bPracticeStarted)
        {
            AVPPhysicsProp* Prop = nullptr;
            for (TActorIterator<AVPPhysicsProp> It(GetWorld()); It; ++It)
                if (It->ActorHasTag(TrialTags[PracticeIndex])) { Prop = *It; break; }
            if (!Prop) return FinishDiagnostic(*Desktop, false);
            const FVector Target = Prop->GetActorLocation();
            // Approach from the side of the pad so previously moved crates cannot occlude the test.
            const FVector SideFloor(Target.X, Target.Y + (Target.Y > 0. ? -145. : 145.), 22.);
            if (!PlacePawn(*Pawn, SideFloor, (Target - SideFloor).GetSafeNormal2D().Rotation()))
                return FinishDiagnostic(*Desktop, false);
            Desktop->SetControlRotation((Target - Pawn->BodyCamera->GetComponentLocation()).Rotation());
            if (!Desktop->PushPracticeProp()) return FinishDiagnostic(*Desktop, false);
            const double ExpectedMass = PracticeIndex == 1 ? 38. : 12.;
            if (!FMath::IsNearlyEqual(Desktop->GetPracticeMassKg(), ExpectedMass, .05)) return FinishDiagnostic(*Desktop, false);
            bPracticeStarted = true;
            return;
        }
        if (Desktop->IsPracticeRunning()) return;
        PracticeTravel[PracticeIndex] = Desktop->GetPracticeTravelCm();
        PracticeSpeed[PracticeIndex] = Desktop->GetPracticePeakSpeed();
        ++PracticeIndex;
        bPracticeStarted = false;
        break;
    }
    case EProof::LowClearance:
    {
        const auto* Movement = Pawn->GetCharacterMovement();
        if (ClearAttemptAt < 0.)
        {
            if (!Movement->IsCrouching()) return;
            if (Pawn->GetActorLocation().X < 1640.)
            {
                Pawn->AddMovementInput(FVector::ForwardVector, .7f);
                return;
            }
            Pawn->UnCrouch();
            ClearAttemptAt = Now;
            return;
        }
        if (Now - ClearAttemptAt < .2) return;
        if (Pawn->GetActorLocation().X < 1790.)
        {
            FMinimalViewInfo View;
            Pawn->CalcCamera(0.f, View);
            CrouchCameraZ = View.Location.Z;
            if (!Movement->IsCrouching() || CrouchCameraZ <= 40. || CrouchCameraZ >= 96.)
                return FinishDiagnostic(*Desktop, false);
            bStandBlockedUnderRoof = true;
        }
        if (Pawn->GetActorLocation().X < RouteEnd.X - 25.)
        {
            Pawn->AddMovementInput(FVector::ForwardVector, .7f);
            return;
        }
        Stage = EProof::Stand;
        break;
    }
    case EProof::Stand:
    {
        if (Pawn->GetCharacterMovement()->IsCrouching()) return;
        FMinimalViewInfo View;
        Pawn->CalcCamera(0.f, View);
        if (View.Location.Z > 120.) FinishDiagnostic(*Desktop, bStandBlockedUnderRoof);
        break;
    }
    }
#endif
}

void AVPTraversalLabMode::FinishDiagnostic(AVPTraversalLabController& Desktop, bool bPassed)
{
#if !UE_BUILD_SHIPPING
    const auto Report = MakeShared<FJsonObject>();
    int32 Props = 0;
    for (TActorIterator<AVPPhysicsProp> Prop(GetWorld()); Prop; ++Prop)
        if (Prop->Body->IsSimulatingPhysics()) ++Props;
    bool bPavingDetail = false;
    for (TActorIterator<AStaticMeshActor> Surface(GetWorld()); Surface && !bPavingDetail; ++Surface)
    {
        const auto* Material = Surface->GetStaticMeshComponent()->GetMaterial(0);
        UTexture* Texture = nullptr;
        bPavingDetail = Material && Material->GetName() == TEXT("M_CH01_Paving")
            && Material->GetTextureParameterValue(FMaterialParameterInfo(TEXT("PavingDetail")), Texture)
            && Texture && Texture->GetName() == TEXT("T_VPPavingDetail");
    }
    if (DiagnosticCapture)
    {
        DiagnosticCapture->SetWorldLocationAndRotation(FVector(-1750., 0., 1420.), FRotator(-23., 0., 0.));
        DiagnosticCapture->CaptureScene();
        const auto Frame = VPReadVisualSmokeFrame(&Desktop, DiagnosticCapture, TEXT("traversal-lab"));
        if (Frame) Report->SetObjectField(TEXT("traversal-lab"), Frame);
        else bPassed = false;
        DiagnosticCapture->SetWorldLocationAndRotation(FVector(-1650., 115., 128.), FRotator(-67., 0., 0.));
        DiagnosticCapture->CaptureScene();
        const auto Detail = VPReadVisualSmokeFrame(&Desktop, DiagnosticCapture, TEXT("lab-paving-detail"));
        if (Detail) Report->SetObjectField(TEXT("lab-paving-detail"), Detail);
        else bPassed = false;
        DiagnosticCapture->SetWorldLocationAndRotation(FVector(-900., -635., 190.), FRotator(-15., 0., 0.));
        DiagnosticCapture->CaptureScene();
        const auto Treads = VPReadVisualSmokeFrame(&Desktop, DiagnosticCapture, TEXT("lab-stair-treads"));
        if (Treads) Report->SetObjectField(TEXT("lab-stair-treads"), Treads);
        else bPassed = false;
    }
    else bPassed = false;
    Report->SetStringField(TEXT("schema"), TEXT("veilpoint-traversal-lab-v1"));
    Report->SetBoolField(TEXT("passed"), bPassed && Props == 4 && bPavingDetail && PeakStairView >= 2. && PeakStairView <= 8.01);
    Report->SetNumberField(TEXT("stage"), int32(Stage));
    Report->SetNumberField(TEXT("stairsRiseCm"), StairsRise);
    Report->SetNumberField(TEXT("peakCameraStepCm"), PeakStairView);
    Report->SetBoolField(TEXT("metricPavingVerified"), bPavingDetail);
    Report->SetNumberField(TEXT("rampRiseCm"), RampRise);
    Report->SetNumberField(TEXT("jumpApexCm"), JumpApexCm);
    Report->SetNumberField(TEXT("landingDipCm"), LandingDipCm);
    Report->SetBoolField(TEXT("runningLandingCadenceVerified"), bRunningLandingVerified);
    Report->SetNumberField(TEXT("runningJumpTravelCm"), RunningJumpTravel);
    Report->SetNumberField(TEXT("landingGroundTravelCm"), LandingGroundTravel);
    Report->SetNumberField(TEXT("landingCadenceTravelCm"), LandingCadenceTravel);
    TArray<TSharedPtr<FJsonValue>> Frames;
    for (const auto& Sample : RunwayFrames)
    {
        const auto Frame = MakeShared<FJsonObject>();
        Frame->SetNumberField(TEXT("seconds"), Sample.TimeSeconds);
        Frame->SetNumberField(TEXT("xCm"), Sample.X);
        Frame->SetNumberField(TEXT("zCm"), Sample.Z);
        Frame->SetNumberField(TEXT("cameraOffsetCm"), Sample.CameraOffset);
        Frame->SetNumberField(TEXT("contactProgress"), Sample.ContactProgress);
        Frame->SetBoolField(TEXT("grounded"), Sample.bGrounded);
        Frames.Add(MakeShared<FJsonValueObject>(Frame));
    }
    Report->SetArrayField(TEXT("runningJumpFrames"), Frames);
    Report->SetNumberField(TEXT("crouchEntryPopCm"), CrouchEntryPopCm);
    Report->SetNumberField(TEXT("crouchExitPopCm"), CrouchExitPopCm);
    Report->SetBoolField(TEXT("firstPersonAnchorVerified"), bFirstPersonAnchorVerified);
    Report->SetNumberField(TEXT("baseTravelCm"), RideDistance);
    Report->SetNumberField(TEXT("riderDriftCm"), RiderDrift);
    Report->SetBoolField(TEXT("riderCadenceVerified"), bRiderCadenceVerified);
    Report->SetNumberField(TEXT("resumedAfterBlockCm"), ResumeDistance);
    Report->SetNumberField(TEXT("movingProps"), Props);
    Report->SetNumberField(TEXT("practiceTrials"), PracticeIndex);
    Report->SetNumberField(TEXT("verifiedCourseStarts"), VerifiedCourseStarts);
    Report->SetNumberField(TEXT("practiceLightSmoothTravelCm"), PracticeTravel[0]);
    Report->SetNumberField(TEXT("practiceLightCoarseTravelCm"), PracticeTravel[2]);
    Report->SetNumberField(TEXT("practiceLightPeakCmPerSec"), PracticeSpeed[0]);
    Report->SetNumberField(TEXT("practiceHeavyPeakCmPerSec"), PracticeSpeed[1]);
    Report->SetBoolField(TEXT("standingBlockedUnderRoof"), bStandBlockedUnderRoof);
    Report->SetNumberField(TEXT("crouchedViewUnderRoofCm"), CrouchCameraZ);
    VPWriteVisualSmokeReport(Report);
    SetActorTickEnabled(false);
    UKismetSystemLibrary::QuitGame(&Desktop, &Desktop, EQuitPreference::Quit, false);
#endif
}
