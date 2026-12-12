#include "VPWaterLab.h"

#include "VPBuoyancyComponent.h"
#include "VPCharacter.h"
#include "VPFloatingProp.h"
#include "VPVisualSmoke.h"
#include "VPWaterVolume.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

DEFINE_LOG_CATEGORY_STATIC(LogVPWaterLab, Log, All);

namespace
{
const FName TankTags[] = {TEXT("WaterLight"), TEXT("WaterBallast"), TEXT("WaterCurrent")};
const TCHAR* TankNames[] = {TEXT("Light float"), TEXT("Ballasted float"), TEXT("Current channel")};
constexpr double NudgeImpulse = 1600.;

template<class T>
T* FindTagged(UWorld* World, FName Tag)
{
    for (TActorIterator<T> It(World); It; ++It)
        if (It->ActorHasTag(Tag)) return *It;
    return nullptr;
}

double UprightDraft(const AVPFloatingProp& Float)
{
    return Float.Buoyancy->Water->GetSurfaceHeightCm() - Float.GetActorLocation().Z + Float.Buoyancy->HullHalfExtentCm.Z;
}

#if !UE_BUILD_SHIPPING
bool CheckWaterBounds(const AVPWaterVolume& Water)
{
    const FTransform& Transform = Water.GetActorTransform();
    const FVector Top = Transform.TransformPosition(FVector(0., 0., Water.HalfExtentCm.Z));
    const FVector Bottom = Transform.TransformPosition(FVector(0., 0., -Water.HalfExtentCm.Z));
    const FVector Side = Transform.TransformPosition(FVector(Water.HalfExtentCm.X, 0., 0.));
    FVector Centre;
    return FMath::IsNearlyEqual(Water.SubmergedSegment(Bottom, Top + (Top - Bottom), Centre), .5, .0001)
        && Centre.Equals((Bottom + Top) * .5, .01)
        && FMath::IsNearlyEqual(Water.SubmergedSegment(Top + (Bottom - Top) * 2., Top, Centre), .5, .0001)
        && Water.SubmergedSegment(Top + FVector(0., 0., 1.), Top + FVector(0., 0., 12.), Centre) == 0.
        && Water.SubmergedSegment(Side + Transform.TransformVector(FVector(1., 0., 0.)),
            Side + Transform.TransformVector(FVector(12., 0., 0.)), Centre) == 0.
        && FMath::IsNearlyEqual(Water.SubmergedSegment(Water.GetActorLocation(), Side * 2. - Water.GetActorLocation(),
            Centre), .5, .0001)
        && Water.Surface->GetCollisionEnabled() == ECollisionEnabled::NoCollision
        && FMath::IsNearlyEqual(Water.Surface->GetComponentLocation().Z, Top.Z, .01);
}
#endif
}

void AVPWaterLabController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->KeyBindings.RemoveAll([](const FInputKeyBinding& Binding)
    {
        return Binding.Chord.Key == EKeys::One || Binding.Chord.Key == EKeys::Two || Binding.Chord.Key == EKeys::F6;
    });
    const FKey Keys[] = {EKeys::One, EKeys::Two, EKeys::Three};
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
    {
        FInputKeyBinding Binding(FInputChord(Keys[Index]), IE_Pressed);
        Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Index] { SelectTank(Index); });
        InputComponent->KeyBindings.Add(MoveTemp(Binding));
    }
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AVPWaterLabController::OnNudge);
    InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AVPWaterLabController::OnToggleCurrent);
    InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVPWaterLabController::ResetLab);
}

void AVPWaterLabController::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    SelectTank(0);
}

bool AVPWaterLabController::SelectTank(int32 Index)
{
    auto* ControlledCharacter = Cast<AVPCharacter>(GetPawn());
    if (!ControlledCharacter || !ControlledCharacter->IsAlive() || GetNetMode() != NM_Standalone || IsDesktopMenuOpen() ||
        Index < 0 || Index >= UE_ARRAY_COUNT(TankTags)) return false;

    const auto* Mark = FindTagged<ATargetPoint>(GetWorld(), TankTags[Index]);
    auto* Float = FindTagged<AVPFloatingProp>(GetWorld(), TankTags[Index]);
    if (!Mark || !Float) return false;

    const FRotator Heading = Mark->GetActorRotation();
    const FVector FeetToCentre(0., 0., ControlledCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 3.);
    if (!ControlledCharacter->TeleportTo(Mark->GetActorLocation() + FeetToCentre, FRotator(0., Heading.Yaw, 0.))) return false;
    ControlledCharacter->GetCharacterMovement()->StopMovementImmediately();
    ControlledCharacter->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    SetControlRotation(Heading);
    SelectedFloat = Float;
    SelectedTank = Index;
    UE_LOG(LogVPWaterLab, Display, TEXT("Selected %s"), TankNames[Index]);
    return true;
}

AVPFloatingProp* AVPWaterLabController::FindFloatInView(FHitResult& Hit) const
{
    const auto* ControlledCharacter = Cast<AVPCharacter>(GetPawn());
    if (!ControlledCharacter || !ControlledCharacter->IsAlive() || !ControlledCharacter->BodyCamera ||
        GetNetMode() != NM_Standalone || IsDesktopMenuOpen()) return nullptr;
    const FVector Eye = ControlledCharacter->BodyCamera->GetComponentLocation();
    const FVector Direction = GetControlRotation().Vector();
    if (Direction.GetSafeNormal2D().IsNearlyZero()) return nullptr;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPWaterLabNudge), false, ControlledCharacter);
    if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Direction * 285., ECC_Visibility, Query))
        return nullptr;
    auto* Target = Cast<AVPFloatingProp>(Hit.GetActor());
    return Target && Hit.GetComponent() == Target->Body.Get() && Target->Body->IsSimulatingPhysics() ? Target : nullptr;
}

bool AVPWaterLabController::NudgeFloat()
{
    FHitResult Hit;
    auto* Target = FindFloatInView(Hit);
    if (!Target) return false;
    Target->Body->AddImpulseAtLocation(GetControlRotation().Vector().GetSafeNormal2D() * NudgeImpulse, Hit.ImpactPoint);
    UE_LOG(LogVPWaterLab, Display, TEXT("Nudged %.0f kg float"), Target->Body->GetMass());
    return true;
}

bool AVPWaterLabController::ToggleCurrent()
{
    auto* Float = SelectedFloat.Get();
    auto* Water = Float ? Float->Buoyancy->Water.Get() : nullptr;
    if (!Water || Water->CurrentCmPerSecond.IsNearlyZero() || GetNetMode() != NM_Standalone || IsDesktopMenuOpen())
        return false;
    Water->SetFlowEnabled(!Water->IsFlowEnabled());
    UE_LOG(LogVPWaterLab, Display, TEXT("Channel current %s"), Water->IsFlowEnabled() ? TEXT("on") : TEXT("off"));
    return true;
}

void AVPWaterLabController::ResetLab()
{
    if (GetNetMode() != NM_Standalone || IsDesktopMenuOpen()) return;
    UE_LOG(LogVPWaterLab, Display, TEXT("Reset water lab"));
    UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Maps/WaterLab")));
}

void AVPWaterLabHUD::DrawHUD()
{
    const auto* Desktop = Cast<AVPWaterLabController>(PlayerOwner);
    if (!Canvas || !Desktop) return;
    if (Desktop->IsDesktopMenuOpen()) { Super::DrawHUD(); return; }

    const float Scale = FMath::Clamp(Canvas->ClipX / 1280.f, .64f, 1.4f);
    const FLinearColor Ink(.90f, .93f, .93f);
    const FLinearColor Accent(.52f, .86f, .81f);
    DrawRect(FLinearColor(.026f, .046f, .052f, .93f), 20.f * Scale, 20.f * Scale, 344.f * Scale, 108.f * Scale);
    DrawText(TankNames[Desktop->GetSelectedTank()], Accent, 34.f * Scale, 30.f * Scale, nullptr, 1.25f * Scale);
    DrawText(TEXT("1 Light   2 Ballast   3 Current"), Ink, 34.f * Scale, 58.f * Scale, nullptr, Scale);
    if (const auto* Float = Desktop->GetSelectedFloat(); Float && IsValid(Float->Buoyancy->Water))
    {
        const auto* Water = Float->Buoyancy->Water.Get();
        DrawText(FString::Printf(TEXT("%.0f kg   |   %.0f%% submerged   |   %.2f m/s flow"), Float->Body->GetMass(),
            100. * Float->Buoyancy->GetSubmergedFraction(), Water->GetFlowVelocity().Size2D() / 100.),
            Ink, 34.f * Scale, 80.f * Scale, nullptr, Scale);
    }
    DrawText(TEXT("T Toggle current   F6 Reset   ESC Menu"), Ink, 34.f * Scale, 102.f * Scale, nullptr, Scale);
    FHitResult Hit;
    const bool bCanNudge = Desktop->FindFloatInView(Hit) != nullptr;
    const float CentreX = Canvas->ClipX * .5f;
    const float CentreY = Canvas->ClipY * .5f;
    DrawRect(bCanNudge ? Accent : Ink, CentreX - Scale, CentreY - Scale, 2.f * Scale, 2.f * Scale);
    if (bCanNudge)
        DrawText(TEXT("F  Nudge float"), Accent, CentreX - 38.f * Scale, CentreY + 14.f * Scale, nullptr, Scale);
    if (const auto* ControlledCharacter = Cast<AVPCharacter>(Desktop->GetPawn()))
        DrawLocalFieldMark(*Desktop, *ControlledCharacter);
}

AVPWaterLabMode::AVPWaterLabMode()
{
    DefaultPawnClass = AVPCharacter::StaticClass();
    PlayerControllerClass = AVPWaterLabController::StaticClass();
    HUDClass = AVPWaterLabHUD::StaticClass();
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void AVPWaterLabMode::BeginPlay()
{
    Super::BeginPlay();
#if !UE_BUILD_SHIPPING
    if (GetNetMode() == NM_Standalone && FParse::Param(FCommandLine::Get(), TEXT("VPWaterSmoke")))
    {
        Report = MakeShared<FJsonObject>();
        bUseCapture = FParse::Param(FCommandLine::Get(), TEXT("VPWaterCapture"));
        SetActorTickEnabled(true);
    }
#endif
}

void AVPWaterLabMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
#if !UE_BUILD_SHIPPING
    auto* Desktop = Cast<AVPWaterLabController>(GetWorld()->GetFirstPlayerController());
    if (!Desktop || !Desktop->GetPawn()) return;
    DiagnosticSeconds += DeltaSeconds;
    ++DiagnosticFrames;
    TrialElapsed += DeltaSeconds;

    switch (Trial)
    {
    case ETrial::Settle:
    {
        if (TrialElapsed < 4.) return;
        TArray<TSharedPtr<FJsonValue>> Results;
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(TankTags); ++Index)
        {
            const auto* Float = FindTagged<AVPFloatingProp>(GetWorld(), TankTags[Index]);
            const auto* Water = Float ? Float->Buoyancy->Water.Get() : nullptr;
            if (!Float || !Water || !CheckWaterBounds(*Water) || !Float->Body->IsSimulatingPhysics())
                return FinishTrial(*Desktop, TEXT("Missing basin, hull or collision bounds"));
            const double Mass = Float->Body->GetMass();
            const double ExpectedMass = Index == 1 ? 60. : 24.;
            const FVector Half = Float->Buoyancy->HullHalfExtentCm;
            const double ExpectedDraft = Mass / (4. * Half.X * Half.Y * Water->DensityKgPerCubicMetre * 1.e-6);
            const double Draft = UprightDraft(*Float);
            const double Tilt = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Float->GetActorUpVector().Z, -1., 1.)));
            const double Fraction = Float->Buoyancy->GetSubmergedFraction();
            auto Row = MakeShared<FJsonObject>();
            Row->SetStringField(TEXT("tank"), TankNames[Index]);
            Row->SetNumberField(TEXT("massKg"), Mass);
            Row->SetNumberField(TEXT("referenceDraftCm"), ExpectedDraft);
            Row->SetNumberField(TEXT("draftCm"), Draft);
            Row->SetNumberField(TEXT("tiltDeg"), Tilt);
            Row->SetNumberField(TEXT("submergedFraction"), Fraction);
            Results.Add(MakeShared<FJsonValueObject>(Row));
            Report->SetArrayField(TEXT("tanks"), Results);
            if (!FMath::IsNearlyEqual(Mass, ExpectedMass, .01) || !FMath::IsNearlyEqual(Draft, ExpectedDraft, .75) ||
                Tilt > 1.25 || Float->Body->GetPhysicsLinearVelocity().Size() > 3. ||
                !FMath::IsNearlyEqual(Fraction, ExpectedDraft / (2. * Half.Z), .035))
                return FinishTrial(*Desktop, TEXT("Float did not settle within the displacement and trim tolerances"));
        }
        if (!Desktop->SelectTank(0)) return FinishTrial(*Desktop, TEXT("Light tank viewpoint is blocked"));
        TestFloat = FindTagged<AVPFloatingProp>(GetWorld(), TankTags[0]);
        if (bUseCapture && !FParse::Param(FCommandLine::Get(), TEXT("VPWindowCapture")))
            Capture = VPCreateVisualSmokeCapture(Desktop);
        Trial = ETrial::Nudge;
        TrialElapsed = 0.;
        break;
    }
    case ETrial::Nudge:
    {
        auto* Float = TestFloat.Get();
        if (!Float) return FinishTrial(*Desktop, TEXT("Missing light float"));
        if (TrialElapsed < .75) return;
        if (!bNudged)
        {
            if (bUseCapture)
            {
                const auto Frame = VPReadVisualSmokeFrame(Desktop, Capture, TEXT("light-float"));
                if (!Frame) return FinishTrial(*Desktop, TEXT("Light tank render readback failed"));
                Report->SetObjectField(TEXT("light-float"), Frame);
            }
            const auto* Pawn = CastChecked<AVPCharacter>(Desktop->GetPawn());
            const FRotator Heading = (Float->GetActorLocation() + FVector(0., 0., 4.) -
                Pawn->BodyCamera->GetComponentLocation()).Rotation();
            // The normal input entry point must reject a push aimed away from the pool.
            Desktop->SetControlRotation(FRotator(0., Heading.Yaw + 180., 0.));
            if (Desktop->NudgeFloat()) return FinishTrial(*Desktop, TEXT("Nudge accepted while looking away"));
            Desktop->SetControlRotation(Heading);
            TrialStart = Float->GetActorLocation();
            bNudged = Desktop->NudgeFloat();
            if (!bNudged) return FinishTrial(*Desktop, TEXT("Nudge failed at the light tank"));
            return;
        }
        const double Speed = Float->Body->GetPhysicsLinearVelocity().Size2D();
        NudgePeakSpeed = FMath::Max(NudgePeakSpeed, Speed);
        if (TrialElapsed < 3.25) return;
        const double Travel = FVector::Dist2D(TrialStart, Float->GetActorLocation());
        Report->SetNumberField(TEXT("nudgeTravelCm"), Travel);
        Report->SetNumberField(TEXT("nudgePeakCmPerSecond"), NudgePeakSpeed);
        Report->SetNumberField(TEXT("nudgeFinalCmPerSecond"), Speed);
        if (Travel < 13. || Travel > 32. || NudgePeakSpeed < 45. || Speed > 4.)
            return FinishTrial(*Desktop, TEXT("Still-water nudge did not slow and settle as expected"));

        TestFloat = FindTagged<AVPFloatingProp>(GetWorld(), TankTags[2]);
        auto* CurrentFloat = TestFloat.Get();
        if (!CurrentFloat || !Desktop->SelectTank(2) || !Desktop->ToggleCurrent())
            return FinishTrial(*Desktop, TEXT("Could not activate the current channel"));
        CurrentFloat->Body->OnComponentHit.AddDynamic(this, &AVPWaterLabMode::ObserveBumper);
        CurrentFloat->Body->SetNotifyRigidBodyCollision(true);
        TrialStart = CurrentFloat->GetActorLocation();
        Trial = ETrial::Drift;
        TrialElapsed = 0.;
        break;
    }
    case ETrial::Drift:
    case ETrial::Stop:
    {
        const auto* Float = TestFloat.Get();
        if (!Float) return FinishTrial(*Desktop, TEXT("Missing current float"));
        const FVector Flow = Float->Buoyancy->Water->GetFlowVelocity();
        const FVector Direction = Flow.GetSafeNormal2D();
        const double Speed = FVector::DotProduct(Float->Body->GetPhysicsLinearVelocity(), Direction);
        const double Travel = FVector::DotProduct(Float->GetActorLocation() - TrialStart, Direction);
        if (TrialElapsed >= NextMotionSample)
        {
            auto Sample = MakeShared<FJsonObject>();
            Sample->SetNumberField(TEXT("seconds"), TrialElapsed);
            Sample->SetNumberField(TEXT("alongChannelCm"), Travel);
            Sample->SetNumberField(TEXT("alongChannelCmPerSecond"), Speed);
            Sample->SetNumberField(TEXT("draftCm"), UprightDraft(*Float));
            Sample->SetBoolField(TEXT("bumperContact"), bBumperContact);
            CurrentMotion.Add(MakeShared<FJsonValueObject>(Sample));
            NextMotionSample += .1;
        }
        if (Trial == ETrial::Drift && TrialElapsed >= 2.)
        {
            Report->SetNumberField(TEXT("currentFlowCmPerSecond"), Flow.Size2D());
            Report->SetNumberField(TEXT("driftCmPerSecond"), Speed);
            if (Travel < 45. || !FMath::IsNearlyEqual(Speed, Flow.Size2D(), 3.) || bBumperContact)
                return FinishTrial(*Desktop, TEXT("Float did not match the current before reaching the bumper"));
            if (bUseCapture)
            {
                const auto Frame = VPReadVisualSmokeFrame(Desktop, Capture, TEXT("current-drift"));
                if (!Frame) return FinishTrial(*Desktop, TEXT("Moving float render readback failed"));
                Report->SetObjectField(TEXT("current-drift"), Frame);
            }
            Trial = ETrial::Stop;
        }
        if (TrialElapsed < 8.) return;
        Report->SetBoolField(TEXT("bumperContact"), bBumperContact);
        Report->SetNumberField(TEXT("bumperTravelCm"), Travel);
        Report->SetNumberField(TEXT("bumperFinalCmPerSecond"), Speed);
        if (!bBumperContact || Travel < 155. || Travel > 210. || FMath::Abs(Speed) > 4.)
            return FinishTrial(*Desktop, TEXT("Channel bumper did not stop the float"));
        if (bUseCapture)
        {
            const auto Frame = VPReadVisualSmokeFrame(Desktop, Capture, TEXT("current-bumper"));
            if (!Frame) return FinishTrial(*Desktop, TEXT("Current channel render readback failed"));
            Report->SetObjectField(TEXT("current-bumper"), Frame);
        }
        return FinishTrial(*Desktop, nullptr);
    }
    }
#endif
}

void AVPWaterLabMode::ObserveBumper(UPrimitiveComponent*, AActor* Other, UPrimitiveComponent*, FVector, const FHitResult&)
{
    bBumperContact |= Other && Other->ActorHasTag(TEXT("WaterBumper"));
}

void AVPWaterLabMode::FinishTrial(AVPWaterLabController& Desktop, const TCHAR* Failure)
{
    SetActorTickEnabled(false);
    Report->SetStringField(TEXT("schema"), TEXT("veilpoint-water-lab-v1"));
    Report->SetStringField(TEXT("map"), GetWorld()->GetMapName());
    Report->SetNumberField(TEXT("averageGameTickHz"), DiagnosticFrames / DiagnosticSeconds);
    Report->SetBoolField(TEXT("passed"), !Failure);
    Report->SetArrayField(TEXT("currentMotion"), CurrentMotion);
    if (Failure) Report->SetStringField(TEXT("failure"), Failure);
    const bool bWritten = VPWriteVisualSmokeReport(Report.ToSharedRef());
    UE_LOG(LogVPWaterLab, Display, TEXT("VP_WATER_LAB: %s"), bWritten && !Failure ? TEXT("PASS") :
        (Failure ? Failure : TEXT("Could not write evidence")));
    UKismetSystemLibrary::QuitGame(this, &Desktop, EQuitPreference::Quit, false);
}
