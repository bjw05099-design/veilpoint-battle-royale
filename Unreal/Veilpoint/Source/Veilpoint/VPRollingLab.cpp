#include "VPRollingLab.h"

#include "VPCharacter.h"
#include "VPRollingCart.h"
#include "VPVisualSmoke.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/Canvas.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputCoreTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
const FName LaneTags[] = {TEXT("RollingDry"), TEXT("RollingSmooth"), TEXT("RollingGrade")};
constexpr int32 TrialLanes[] = {0, 0, 1, 2};
constexpr double BrakeAt = .48;

template <typename T>
T* FindLaneActor(UWorld* World, int32 Index)
{
    for (TActorIterator<T> Actor(World); Actor; ++Actor)
        if (Actor->ActorHasTag(LaneTags[Index])) return *Actor;
    return nullptr;
}
}

void AVPRollingLabController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AVPRollingLabController::OnPush);
    InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AVPRollingLabController::OnBrake);
    InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVPRollingLabController::ResetCourse);
    const FKey Keys[] = {EKeys::One, EKeys::Two, EKeys::Three};
    static_assert(UE_ARRAY_COUNT(Keys) == UE_ARRAY_COUNT(LaneTags));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
    {
        FInputKeyBinding Binding(FInputChord(Keys[Index]), IE_Pressed);
        Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Index] { GoToLane(Index); });
        InputComponent->KeyBindings.Add(MoveTemp(Binding));
    }
}

bool AVPRollingLabController::GoToLane(int32 Index)
{
    auto* PlayerPawn = Cast<AVPCharacter>(GetPawn());
    if (!PlayerPawn || !PlayerPawn->IsAlive() || GetNetMode() != NM_Standalone || IsDesktopMenuOpen()
        || Index < 0 || Index >= UE_ARRAY_COUNT(LaneTags)) return false;
    const auto* Marker = FindLaneActor<ATargetPoint>(GetWorld(), Index);
    if (!Marker) return false;
    const FVector Centre = Marker->GetActorLocation()
        + FVector(0., 0., PlayerPawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 4.);
    const FRotator Heading = Marker->GetActorRotation();
    if (!PlayerPawn->TeleportTo(Centre, FRotator(0., Heading.Yaw, 0.), false, false)) return false;
    PlayerPawn->GetCharacterMovement()->StopMovementImmediately();
    PlayerPawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    SetControlRotation(Heading);
    SelectedCart = FindLaneActor<AVPRollingCart>(GetWorld(), Index);
    return SelectedCart.IsValid();
}

AVPRollingCart* AVPRollingLabController::FindAimedCart() const
{
    const auto* PlayerPawn = Cast<AVPCharacter>(GetPawn());
    if (!PlayerPawn || !PlayerPawn->IsAlive() || !PlayerPawn->BodyCamera || IsDesktopMenuOpen()
        || GetNetMode() != NM_Standalone) return nullptr;
    const FVector Eye = PlayerPawn->BodyCamera->GetComponentLocation();
    const FVector End = Eye + GetControlRotation().Vector() * AVPRollingCart::ReachCm;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPRollingInteract), false, PlayerPawn);
    FHitResult Hit;
    if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, End, ECC_Visibility, Query)) return nullptr;
    auto* Cart = Cast<AVPRollingCart>(Hit.GetActor());
    return Cart && Cart->OwnsChassis(Hit.GetComponent()) && Cart->IsReady()
        && FVector::DistSquared(Eye, Cart->HandlePoint()) <= FMath::Square(AVPRollingCart::ReachCm) ? Cart : nullptr;
}

const AVPRollingCart* AVPRollingLabController::GetSurveyedCart() const
{
    return SelectedCart.Get();
}

bool AVPRollingLabController::PushCart()
{
    auto* Cart = FindAimedCart();
    if (!Cart || !Cart->PushFrom(CastChecked<AVPCharacter>(GetPawn())->BodyCamera->GetComponentLocation())) return false;
    SelectedCart = Cart;
    return true;
}

bool AVPRollingLabController::ToggleCartBrake()
{
    auto* Cart = FindAimedCart();
    if (!Cart || !Cart->ToggleBrake()) return false;
    SelectedCart = Cart;
    return true;
}

void AVPRollingLabController::ResetCourse()
{
    if (!GoToLane(0)) return;
    for (TActorIterator<AVPRollingCart> Cart(GetWorld()); Cart; ++Cart) Cart->ResetToStart();
}

void AVPRollingLabHUD::DrawHUD()
{
    const auto* Desktop = Cast<AVPRollingLabController>(PlayerOwner);
    if (!Canvas || !Desktop || !Desktop->GetPawn()) return;
    if (Desktop->IsDesktopMenuOpen()) return Super::DrawHUD();
    const float Scale = FMath::Clamp(Canvas->ClipX / 1280.f, .7f, 1.35f);
    const FLinearColor Accent(.96f, .73f, .32f);
    const FLinearColor Ink(.9f, .92f, .89f);
    const FLinearColor Back(.032f, .039f, .043f, .91f);
    DrawRect(Back, 20. * Scale, 20. * Scale, 412. * Scale, 116. * Scale);
    DrawText(TEXT("WORKSHOP  /  ROLLING CONTACT"), Accent, 34. * Scale, 31. * Scale, nullptr, 1.1f * Scale);
    DrawText(TEXT("1 Dry    2 Smooth    3 Grade"), Ink, 34. * Scale, 58. * Scale, nullptr, Scale);
    const auto* Aimed = Desktop->FindAimedCart();
    const auto* Cart = Aimed ? Aimed : Desktop->GetSurveyedCart();
    const FString Readout = Cart
        ? FString::Printf(TEXT("%s    %.0f kg    %.2f m/s"), Cart->IsBraked() ? TEXT("Brake on") : TEXT("Free rolling"),
            Cart->ChassisMassKg(), Cart->SpeedCmPerSecond() * .01)
        : TEXT("Aim at the cart handle");
    DrawText(Readout, Ink, 34. * Scale, 81. * Scale, nullptr, Scale);
    DrawText(TEXT("F Push    T Brake    F6 Reset    Esc Menu"), Ink, 34. * Scale, 106. * Scale, nullptr, .9f * Scale);
    const float X = Canvas->ClipX * .5f;
    const float Y = Canvas->ClipY * .5f;
    DrawRect(Aimed ? Accent : Ink, X - 2. * Scale, Y - 2. * Scale, 4. * Scale, 4. * Scale);
    if (Aimed)
    {
        DrawRect(Back, X - 76. * Scale, Y + 13. * Scale, 152. * Scale, 25. * Scale);
        DrawText(Aimed->IsBraked() ? TEXT("T  Release brake") : TEXT("F  Push    T  Brake"), Accent,
            X - 67. * Scale, Y + 17. * Scale, nullptr, .9f * Scale);
    }
}

AVPRollingLabMode::AVPRollingLabMode()
{
    DefaultPawnClass = AVPCharacter::StaticClass();
    PlayerControllerClass = AVPRollingLabController::StaticClass();
    HUDClass = AVPRollingLabHUD::StaticClass();
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void AVPRollingLabMode::BeginPlay()
{
    Super::BeginPlay();
#if !UE_BUILD_SHIPPING
    if (GetNetMode() == NM_Standalone && FParse::Param(FCommandLine::Get(), TEXT("VPRollingSmoke")))
    {
        StartedAt = GetWorld()->GetTimeSeconds();
        SetActorTickEnabled(true);
    }
#endif
}

void AVPRollingLabMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    auto* Desktop = Cast<AVPRollingLabController>(GetWorld()->GetFirstPlayerController());
    auto* PlayerPawn = Desktop ? Cast<AVPCharacter>(Desktop->GetPawn()) : nullptr;
    const double Now = GetWorld()->GetTimeSeconds();
    if (!PlayerPawn || Now - StartedAt < .7) return;
    ObservedSeconds += DeltaSeconds;
    ++ObservedTicks;
    if (Phase >= UE_ARRAY_COUNT(Runs)) return Finish(*Desktop, FString());
    FRun& Run = Runs[Phase];
    if (!ActiveCart.IsValid())
    {
        const int32 Lane = TrialLanes[Phase];
        ActiveCart = FindLaneActor<AVPRollingCart>(GetWorld(), Lane);
        if (!ActiveCart.IsValid() || !ActiveCart->IsReady() || !Desktop->GoToLane(Lane))
            return Finish(*Desktop, TEXT("Lane, player position or wheel constraint is missing"));
        if (Phase == 1 && !ActiveCart->ResetToStart()) return Finish(*Desktop, TEXT("Could not reset the dry cart"));
        if (Phase == 0 && FParse::Param(FCommandLine::Get(), TEXT("VPRollingCapture")))
            Capture = VPCreateVisualSmokeCapture(Desktop);
        PhaseAt = Now;
        return;
    }
    auto& Cart = *ActiveCart.Get();
    if (!bPushed)
    {
        if (Now - PhaseAt < .30) return;
        Run.Start = Cart.GetActorLocation();
        // Focus the handle after the wheels have settled on the lane, as a
        // player would, while still using the regular visibility and reach checks.
        const FVector ToHandle = Cart.HandlePoint() - PlayerPawn->BodyCamera->GetComponentLocation();
        Desktop->SetControlRotation(ToHandle.Rotation());
        if (!Desktop->PushCart())
            return Finish(*Desktop, FString::Printf(TEXT("F could not push cart in trial %d at %.1f cm"), Phase, ToHandle.Size()));
        bPushed = true;
        PhaseAt = Now;
        NextGradePushAt = BrakeAt;
        return;
    }

    const FVector Position = Cart.GetActorLocation();
    const double Speed = Cart.SpeedCmPerSecond();
    const double Time = Now - PhaseAt;
    Run.PeakSpeed = FMath::Max(Run.PeakSpeed, Speed);
    Run.AxleError = FMath::Max(Run.AxleError, Cart.MaxAxleErrorCm());
    Run.PeakRise = FMath::Max(Run.PeakRise, Position.Z - Run.Start.Z);
    if (!bSecondaryAction && Time >= BrakeAt)
    {
        Run.BrakeStart = Position;
        if (Speed > 1.) Run.RollingRatio = Cart.MeanWheelGroundSpeedCmPerSecond() / Speed;
        if (Phase == 1 || Phase == 2)
        {
            if (!Cart.ToggleBrake()) return Finish(*Desktop, TEXT("Brake failed to engage"));
            Run.bRejectedBrakedPush = !Cart.PushFrom(Cart.HandlePoint() - FVector(100., 0., 0.));
        }
        bSecondaryAction = true;
    }
    if (Phase == 3 && Time >= NextGradePushAt && Time < 5.9 && Run.PeakRise < 15. && Speed < 125.)
    {
        if (!Cart.PushFrom(Cart.HandlePoint() - FVector(100., 0., 0.)))
            return Finish(*Desktop, TEXT("Grade cart did not accept a follow-up push"));
        NextGradePushAt = Time + .40;
    }
    if (bSecondaryAction) Run.TravelAfterBrake = FMath::Max(Run.TravelAfterBrake, FVector::Dist2D(Position, Run.BrakeStart));
    if (Time < (Phase == 3 ? 7.0 : 2.1)) return;
    Run.FinalSpeed = Speed;
    bPushed = false;
    bSecondaryAction = false;
    ActiveCart.Reset();
    ++Phase;
}

void AVPRollingLabMode::Finish(AVPRollingLabController& Desktop, const FString& Failure)
{
    const auto Report = MakeShared<FJsonObject>();
    Report->SetStringField(TEXT("schema"), TEXT("veilpoint-native-rolling-lab-v1"));
    Report->SetStringField(TEXT("map"), GetWorld()->GetMapName());
    Report->SetStringField(TEXT("failure"), Failure);
    const TCHAR* Names[] = {TEXT("Dry coast"), TEXT("Dry brake"), TEXT("Smooth brake"), TEXT("Grade")};
    TArray<TSharedPtr<FJsonValue>> Results;
    bool bAxlesStable = true;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Runs); ++Index)
    {
        const FRun& Run = Runs[Index];
        const auto Result = MakeShared<FJsonObject>();
        Result->SetStringField(TEXT("trial"), Names[Index]);
        Result->SetNumberField(TEXT("peakSpeedCmPerSec"), Run.PeakSpeed);
        Result->SetNumberField(TEXT("travelAfterBrakeCm"), Run.TravelAfterBrake);
        Result->SetNumberField(TEXT("finalSpeedCmPerSec"), Run.FinalSpeed);
        Result->SetNumberField(TEXT("wheelToChassisSpeedRatio"), Run.RollingRatio);
        Result->SetNumberField(TEXT("maxAxleErrorCm"), Run.AxleError);
        Result->SetNumberField(TEXT("riseCm"), Run.PeakRise);
        Result->SetBoolField(TEXT("brakedPushRejected"), Run.bRejectedBrakedPush);
        Results.Add(MakeShared<FJsonValueObject>(Result));
        bAxlesStable &= Run.PeakSpeed > 30. && Run.AxleError < 3.;
    }
    Report->SetArrayField(TEXT("trials"), Results);
    Report->SetNumberField(TEXT("averageGameTickHz"), ObservedSeconds > 0. ? ObservedTicks / ObservedSeconds : 0.);
    bool bVisual = true;
    if (FParse::Param(FCommandLine::Get(), TEXT("VPRollingCapture")))
    {
        if (Capture)
        {
            Capture->SetWorldLocationAndRotation(FVector(-570., -550., 260.), FRotator(-12., 27., 0.));
            Capture->CaptureScene();
            const auto Frame = VPReadVisualSmokeFrame(&Desktop, Capture, TEXT("rolling-workshop"));
            if (Frame) Report->SetObjectField(TEXT("rolling-workshop"), Frame);
            bVisual = Frame.IsValid();
        }
        else bVisual = false;
    }
    Report->SetBoolField(TEXT("passed"), Failure.IsEmpty() && bVisual && bAxlesStable
        && Runs[0].RollingRatio > .65 && Runs[0].RollingRatio < 1.25
        && Runs[1].bRejectedBrakedPush && Runs[2].bRejectedBrakedPush && Runs[1].FinalSpeed < 10.
        && Runs[1].TravelAfterBrake < .70 * Runs[0].TravelAfterBrake
        && Runs[2].TravelAfterBrake > 1.2 * Runs[1].TravelAfterBrake && Runs[3].PeakRise > 10.);
    VPWriteVisualSmokeReport(Report);
    SetActorTickEnabled(false);
    UKismetSystemLibrary::QuitGame(&Desktop, &Desktop, EQuitPreference::Quit, false);
}
