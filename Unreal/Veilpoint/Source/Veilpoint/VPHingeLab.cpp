#include "VPHingeLab.h"

#include "VPCharacter.h"
#include "VPHingedDoor.h"
#include "VPVisualSmoke.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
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
const FName BayTags[] = {TEXT("HingeLight"), TEXT("HingeHeavy"), TEXT("HingeCloser"), TEXT("HingeStopper")};
const FName BumperTag(TEXT("HingeBumper"));

template <typename T>
T* FindBayActor(UWorld* World, FName Tag)
{
    for (TActorIterator<T> Actor(World); Actor; ++Actor)
        if (Actor->ActorHasTag(Tag)) return *Actor;
    return nullptr;
}

bool PlaceCharacter(AVPCharacter& Character, const FVector& Floor, const FRotator& Heading)
{
    const FVector Centre = Floor + FVector(0., 0., Character.GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 4.);
    if (!Character.TeleportTo(Centre, FRotator(0., Heading.Yaw, 0.), false, false)) return false;
    Character.GetCharacterMovement()->StopMovementImmediately();
    Character.GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    Character.GetController()->SetControlRotation(Heading);
    return true;
}

bool DoorBlocksCapsule(const AVPCharacter& Character, const AVPHingedDoor& Door, const FVector& ClosedCentre)
{
    const UCapsuleComponent& Capsule = *Character.GetCapsuleComponent();
    const FVector Centre(ClosedCentre.X, ClosedCentre.Y + 24., Capsule.GetScaledCapsuleHalfHeight() + 4.);
    const FVector SampleOffset(120., 0., 0.);
    FHitResult Hit;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPHingePassage), false, &Character);
    return Door.GetWorld()->SweepSingleByProfile(Hit, Centre - SampleOffset, Centre + SampleOffset, FQuat::Identity,
        Capsule.GetCollisionProfileName(), Capsule.GetCollisionShape(), Query) && Door.OwnsLeaf(Hit.GetComponent());
}
}

void AVPHingeLabController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AVPHingeLabController::OnPushDoor);
    InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVPHingeLabController::ResetDoors);
    const FKey Keys[] = {EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four};
    static_assert(UE_ARRAY_COUNT(Keys) == UE_ARRAY_COUNT(BayTags));
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Keys); ++Index)
    {
        FInputKeyBinding Binding(FInputChord(Keys[Index]), IE_Pressed);
        Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Index] { GoToBay(Index); });
        InputComponent->KeyBindings.Add(MoveTemp(Binding));
    }
}

bool AVPHingeLabController::GoToBay(int32 Index)
{
    auto* PlayerPawn = Cast<AVPCharacter>(GetPawn());
    if (!PlayerPawn || !PlayerPawn->IsAlive() || GetNetMode() != NM_Standalone || IsDesktopMenuOpen()
        || Index < 0 || Index >= UE_ARRAY_COUNT(BayTags)) return false;
    const auto* Marker = FindBayActor<ATargetPoint>(GetWorld(), BayTags[Index]);
    if (!Marker || !PlaceCharacter(*PlayerPawn, Marker->GetActorLocation(), Marker->GetActorRotation())) return false;
    SelectedDoor = FindBayActor<AVPHingedDoor>(GetWorld(), BayTags[Index]);
    return SelectedDoor.IsValid();
}

AVPHingedDoor* AVPHingeLabController::FindDoorInReach() const
{
    const auto* PlayerPawn = Cast<AVPCharacter>(GetPawn());
    if (!PlayerPawn || !PlayerPawn->IsAlive() || !PlayerPawn->BodyCamera || GetNetMode() != NM_Standalone
        || IsDesktopMenuOpen()) return nullptr;
    const FVector Eye = PlayerPawn->BodyCamera->GetComponentLocation();
    const FVector Ahead = GetControlRotation().Vector();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPHingeInteract), false, PlayerPawn);
    FHitResult Hit;
    if (!GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + Ahead * AVPHingedDoor::ReachCm, ECC_Visibility, Query))
        return nullptr;
    auto* Door = Cast<AVPHingedDoor>(Hit.GetActor());
    return Door && Door->OwnsLeaf(Hit.GetComponent()) && Door->CanPushFrom(Eye) ? Door : nullptr;
}

bool AVPHingeLabController::PushDoor()
{
    auto* Door = FindDoorInReach();
    if (!Door || !Door->PushFrom(CastChecked<AVPCharacter>(GetPawn())->BodyCamera->GetComponentLocation())) return false;
    SelectedDoor = Door;
    return true;
}

void AVPHingeLabController::ResetDoors()
{
    if (!GoToBay(0)) return;
    for (TActorIterator<AVPHingedDoor> Door(GetWorld()); Door; ++Door) Door->ResetToClosed();
}

FString AVPHingeLabController::DescribeDoor(const AVPHingedDoor* AimedDoor) const
{
    const auto* Door = AimedDoor ? AimedDoor : SelectedDoor.Get();
    if (!Door) return TEXT("Aim at a leaf and press F");
    return FString::Printf(TEXT("%.0f kg     %.0f deg     %.0f deg/s"), Door->BodyMassKg(),
        FMath::Abs(Door->SwingDegrees()), FMath::Abs(Door->SwingSpeedDegrees()));
}

void AVPHingeLabHUD::DrawHUD()
{
    const auto* Desktop = Cast<AVPHingeLabController>(PlayerOwner);
    if (!Canvas || !Desktop || !Desktop->GetPawn()) return;
    if (Desktop->IsDesktopMenuOpen()) return Super::DrawHUD();

    const float Scale = FMath::Clamp(Canvas->ClipX / 1280.f, .7f, 1.35f);
    const FLinearColor Ink(.9f, .92f, .89f);
    const FLinearColor Accent(.96f, .74f, .31f);
    const FLinearColor Back(.023f, .031f, .033f, .9f);
    const auto* AimedDoor = Desktop->FindDoorInReach();
    DrawRect(Back, 20.f * Scale, 20.f * Scale, 440.f * Scale, 117.f * Scale);
    DrawText(TEXT("WORKSHOP  /  HINGES"), Accent, 34.f * Scale, 30.f * Scale, nullptr, 1.14f * Scale);
    DrawText(TEXT("1 Light    2 Heavy    3 Closer    4 Stop"), Ink,
        34.f * Scale, 57.f * Scale, nullptr, .94f * Scale);
    DrawText(Desktop->DescribeDoor(AimedDoor), Ink, 34.f * Scale, 81.f * Scale, nullptr, Scale);
    DrawText(TEXT("WASD Move    F Push    F6 Reset    Esc Menu"), Ink,
        34.f * Scale, 106.f * Scale, nullptr, .9f * Scale);

    const float X = Canvas->ClipX * .5f;
    const float Y = Canvas->ClipY * .5f;
    const bool bCanPush = AimedDoor != nullptr;
    DrawRect(bCanPush ? Accent : Ink, X - 2.f * Scale, Y - 2.f * Scale, 4.f * Scale, 4.f * Scale);
    if (bCanPush)
    {
        DrawRect(Back, X - 41.f * Scale, Y + 13.f * Scale, 82.f * Scale, 27.f * Scale);
        DrawText(TEXT("F  Push"), Accent, X - 29.f * Scale, Y + 18.f * Scale, nullptr, Scale);
    }
}

AVPHingeLabMode::AVPHingeLabMode()
{
    DefaultPawnClass = AVPCharacter::StaticClass();
    PlayerControllerClass = AVPHingeLabController::StaticClass();
    HUDClass = AVPHingeLabHUD::StaticClass();
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void AVPHingeLabMode::BeginPlay()
{
    Super::BeginPlay();
#if !UE_BUILD_SHIPPING
    if (GetNetMode() == NM_Standalone && FParse::Param(FCommandLine::Get(), TEXT("VPHingeSmoke")))
    {
        StartedAt = GetWorld()->GetTimeSeconds();
        SetActorTickEnabled(true);
    }
#endif
}

bool AVPHingeLabMode::PrepareTrial(AVPHingeLabController& Desktop)
{
    FDoorTrial& Trial = Trials[Bay];
    Trial.Door = FindBayActor<AVPHingedDoor>(GetWorld(), BayTags[Bay]);
    if (!Trial.Door.IsValid() || !Trial.Door->IsReady() || !Desktop.GoToBay(Bay)) return false;
    Trial.ClosedCentre = Trial.Door->GetActorLocation();
    Trial.bClosedBlocksCapsule = DoorBlocksCapsule(*CastChecked<AVPCharacter>(Desktop.GetPawn()), *Trial.Door.Get(),
        Trial.ClosedCentre);
    if (Bay == 3)
    {
        Trial.Door->Leaf->SetNotifyRigidBodyCollision(true);
        Trial.Door->Leaf->OnComponentHit.AddDynamic(this, &AVPHingeLabMode::OnBumperContact);
    }
    if (Bay == 0 && FParse::Param(FCommandLine::Get(), TEXT("VPHingeCapture")))
        Capture = VPCreateVisualSmokeCapture(&Desktop);
    return Trial.bClosedBlocksCapsule;
}

void AVPHingeLabMode::OnBumperContact(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent*, FVector,
    const FHitResult&)
{
    bHitBumper |= OtherActor && OtherActor->ActorHasTag(BumperTag);
}

void AVPHingeLabMode::CollectTrial(AVPHingeLabController& Desktop)
{
    FDoorTrial& Trial = Trials[Bay];
    const auto* Door = Trial.Door.Get();
    Trial.PeakAngle = FMath::Max(Trial.PeakAngle, FMath::Abs(Door->SwingDegrees()));
    Trial.PeakSpeed = FMath::Max(Trial.PeakSpeed, FMath::Abs(Door->SwingSpeedDegrees()));
    Trial.PivotError = FMath::Max(Trial.PivotError, Door->PivotErrorCm());

    auto& Character = *CastChecked<AVPCharacter>(Desktop.GetPawn());
    if ((Bay != 0 && Bay != 2) || Door->SwingDegrees() > -65.) return;
    if (Bay == 0 && Capture && !OpenFrame)
    {
        Capture->CaptureScene();
        OpenFrame = VPReadVisualSmokeFrame(&Desktop, Capture, TEXT("open-passage"));
    }
    if (Character.GetActorLocation().X < Trial.ClosedCentre.X + 145.)
        Character.AddMovementInput(FVector::ForwardVector);
    else if (Character.GetCharacterMovement()->IsMovingOnGround() && !DoorBlocksCapsule(Character, *Door, Trial.ClosedCentre))
    {
        if (Bay == 0) bPassedOpenDoor = true;
        else if (GetWorld()->GetTimeSeconds() - PushTime < Door->CloserDelaySeconds) bPassedCloserBeforeReturn = true;
    }
}

void AVPHingeLabMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    auto* Desktop = Cast<AVPHingeLabController>(GetWorld()->GetFirstPlayerController());
    if (!Desktop || !Cast<AVPCharacter>(Desktop->GetPawn())) return;
    const double Now = GetWorld()->GetTimeSeconds();
    if (Now - StartedAt < .35) return;
    ObservedTickSeconds += DeltaSeconds;
    ++ObservedTicks;

    if (Bay == UE_ARRAY_COUNT(Trials))
    {
        if (Now - PushTime < .45) return;
        bOppositeSwing = Trials[0].Door->SwingDegrees() > 20.;
        return Finish(*Desktop, FString());
    }
    if (!Trials[Bay].Door.IsValid())
    {
        if (!PrepareTrial(*Desktop)) return Finish(*Desktop, TEXT("Bay missing, unconstrained or closed leaf failed capsule test"));
        PushTime = Now;
        return;
    }
    if (!bPushed)
    {
        if (Now - PushTime < .20) return;
        if (!Desktop->PushDoor()) return Finish(*Desktop, TEXT("F interaction failed on selected leaf"));
        if (Bay == 0)
        {
            auto* Door = Trials[0].Door.Get();
            const FVector Handle = Door->HandlePoint();
            bRejectedRepeatPush = !Door->PushFrom(Handle - FVector(140., 0., 0.));
        }
        bPushed = true;
        PushTime = Now;
        return;
    }

    CollectTrial(*Desktop);
    if (Bay == 2 && Now - PushTime < Trials[Bay].Door->CloserDelaySeconds)
        CloserClearanceAngle = FMath::Abs(Trials[Bay].Door->SwingDegrees());
    const double Duration = Bay == 2 ? Trials[Bay].Door->CloserDelaySeconds + 8.5 : 3.3;
    if (Now - PushTime < Duration) return;
    if (Bay == 0)
    {
        auto& Character = *CastChecked<AVPCharacter>(Desktop->GetPawn());
        auto& Trial = Trials[0];
        const FVector Threshold(Trial.ClosedCentre.X, Trial.ClosedCentre.Y + 24., 0.);
        if (!PlaceCharacter(Character, Threshold, FRotator::ZeroRotator))
            return Finish(*Desktop, TEXT("Open leaf left no room at the threshold"));
        const double AngleBeforeReset = Trial.Door->SwingDegrees();
        bRejectedOccupiedReset = !Trial.Door->ResetToClosed() && Trial.Door->IsReady()
            && FMath::IsNearlyEqual(Trial.Door->SwingDegrees(), AngleBeforeReset, .02);
    }
    if (Bay == 2) CloserRestAngle = FMath::Abs(Trials[Bay].Door->SwingDegrees());
    bPushed = false;
    if (++Bay < UE_ARRAY_COUNT(Trials)) return;

    Desktop->ResetDoors();
    auto& Character = *CastChecked<AVPCharacter>(Desktop->GetPawn());
    bResetVerified = true;
    for (const auto& Trial : Trials)
        bResetVerified &= Trial.Door->IsReady() && FMath::Abs(Trial.Door->SwingDegrees()) < 1.
            && DoorBlocksCapsule(Character, *Trial.Door.Get(), Trial.ClosedCentre);
    auto* LightDoor = Trials[0].Door.Get();
    bRejectedFarPush = !LightDoor->PushFrom(LightDoor->HandlePoint() + FVector(400., 0., 0.));
    const FVector FarFloor(173., Trials[0].ClosedCentre.Y + 28., 0.);
    if (!PlaceCharacter(Character, FarFloor, FRotator(-10., 180., 0.)) || !Desktop->PushDoor())
        return Finish(*Desktop, TEXT("Opposite-side F interaction failed"));
    PushTime = Now;
}

void AVPHingeLabMode::Finish(AVPHingeLabController& Desktop, const FString& Failure)
{
    const auto Report = MakeShared<FJsonObject>();
    Report->SetStringField(TEXT("schema"), TEXT("veilpoint-native-hinge-lab-v1"));
    Report->SetStringField(TEXT("map"), GetWorld()->GetMapName());
    Report->SetStringField(TEXT("failure"), Failure);
    TArray<TSharedPtr<FJsonValue>> BayResults;
    bool bWithinLimits = true;
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Trials); ++Index)
    {
        const FDoorTrial& Trial = Trials[Index];
        const auto BayResult = MakeShared<FJsonObject>();
        BayResult->SetStringField(TEXT("bay"), BayTags[Index].ToString());
        BayResult->SetNumberField(TEXT("massKg"), Trial.Door.IsValid() ? Trial.Door->BodyMassKg() : 0.);
        BayResult->SetNumberField(TEXT("peakAngleDeg"), Trial.PeakAngle);
        BayResult->SetNumberField(TEXT("peakSpeedDegPerSec"), Trial.PeakSpeed);
        BayResult->SetNumberField(TEXT("maxPivotErrorCm"), Trial.PivotError);
        BayResult->SetBoolField(TEXT("closedBlocksCapsule"), Trial.bClosedBlocksCapsule);
        BayResults.Add(MakeShared<FJsonValueObject>(BayResult));
        bWithinLimits &= Trial.bClosedBlocksCapsule && Trial.Door.IsValid() && Trial.PeakAngle < 100. && Trial.PivotError < 2.5;
    }
    Report->SetArrayField(TEXT("bays"), BayResults);
    Report->SetNumberField(TEXT("averageGameTickHz"), ObservedTickSeconds > 0. ? ObservedTicks / ObservedTickSeconds : 0.);
    Report->SetNumberField(TEXT("closerRestDeg"), CloserRestAngle);
    Report->SetNumberField(TEXT("closerAngleBeforeReturnDeg"), CloserClearanceAngle);
    Report->SetBoolField(TEXT("bumperContact"), bHitBumper);
    Report->SetBoolField(TEXT("characterCrossedOpenDoor"), bPassedOpenDoor);
    Report->SetBoolField(TEXT("characterCrossedBeforeCloserReturn"), bPassedCloserBeforeReturn);
    Report->SetBoolField(TEXT("resetBlockedAgain"), bResetVerified);
    Report->SetBoolField(TEXT("occupiedResetRejected"), bRejectedOccupiedReset);
    Report->SetBoolField(TEXT("oppositeSideSwing"), bOppositeSwing);
    Report->SetBoolField(TEXT("unreachablePushRejected"), bRejectedFarPush);
    Report->SetBoolField(TEXT("repeatPushRejected"), bRejectedRepeatPush);
    bool bVisual = true;
    if (FParse::Param(FCommandLine::Get(), TEXT("VPHingeCapture")))
    {
        if (OpenFrame) Report->SetObjectField(TEXT("open-passage"), OpenFrame);
        if (Capture)
        {
            Capture->SetWorldLocationAndRotation(FVector(-690., -770., 298.), FRotator(-10., 35., 0.));
            Capture->CaptureScene();
            const auto Overview = VPReadVisualSmokeFrame(&Desktop, Capture, TEXT("workshop-overview"));
            if (Overview) Report->SetObjectField(TEXT("workshop-overview"), Overview);
            bVisual = OpenFrame.IsValid() && Overview.IsValid();
        }
        else bVisual = false;
    }
    Report->SetBoolField(TEXT("passed"), Failure.IsEmpty() && bVisual && bWithinLimits && bHitBumper
        && bPassedOpenDoor && bResetVerified && bRejectedOccupiedReset && bOppositeSwing && bRejectedFarPush && bRejectedRepeatPush
        && Trials[0].PeakAngle > 87. && Trials[0].PeakSpeed > 1.7 * Trials[1].PeakSpeed
        && Trials[1].PeakAngle > 30. && CloserClearanceAngle > 80. && bPassedCloserBeforeReturn && CloserRestAngle < 5.
        && Trials[3].PeakAngle > 15. && Trials[3].PeakAngle < 63.);
    VPWriteVisualSmokeReport(Report);
    SetActorTickEnabled(false);
    UKismetSystemLibrary::QuitGame(&Desktop, &Desktop, EQuitPreference::Quit, false);
}
