#include "VPFractureLab.h"

#include "VPBreakablePanel.h"
#include "VPCharacter.h"
#include "VPVisualSmoke.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "HAL/FileManager.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PhysicsEngine/BodySetup.h"

DEFINE_LOG_CATEGORY_STATIC(LogVPFractureLab, Log, All);

namespace
{
const FName BenchTags[] = {TEXT("PanelLow"), TEXT("PanelHigh")};
const TCHAR* BenchNames[] = {TEXT("Low drop"), TEXT("High drop")};

template<class T>
T* FindBenchActor(UWorld* World, FName Tag)
{
    for (TActorIterator<T> It(World); It; ++It)
        if (It->ActorHasTag(Tag)) return *It;
    return nullptr;
}

#if !UE_BUILD_SHIPPING
bool IsPanelTraceBlocked(const AVPBreakablePanel& Panel)
{
    FHitResult Hit;
    const FVector Centre = Panel.GetActorLocation();
    return Panel.GetWorld()->LineTraceSingleByChannel(Hit, Centre + FVector(40., 15., 12.),
        Centre + FVector(40., 15., -12.), ECC_Pawn) && Hit.GetActor() == &Panel;
}
#endif
}

void AVPPanelDropWeight::BeginPlay()
{
    Super::BeginPlay();
    Body->SetSimulatePhysics(false);
}

bool AVPPanelDropWeight::Release()
{
    if (!HasAuthority() || !Body->GetStaticMesh() || Body->IsSimulatingPhysics()) return false;
    Body->SetSimulatePhysics(true);
    if (!Body->IsSimulatingPhysics()) return false;
    Body->WakeAllRigidBodies();
    return true;
}

void AVPFractureLabController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->KeyBindings.RemoveAll([](const FInputKeyBinding& Binding)
    {
        return Binding.Chord.Key == EKeys::One || Binding.Chord.Key == EKeys::Two || Binding.Chord.Key == EKeys::F6;
    });
    const FKey Keys[] = {EKeys::One, EKeys::Two};
    for (int32 Bench = 0; Bench < UE_ARRAY_COUNT(Keys); ++Bench)
    {
        FInputKeyBinding Binding(FInputChord(Keys[Bench]), IE_Pressed);
        Binding.KeyDelegate.GetDelegateForManualSet().BindWeakLambda(this, [this, Bench] { SelectBench(Bench); });
        InputComponent->KeyBindings.Add(MoveTemp(Binding));
    }
    InputComponent->BindKey(EKeys::F, IE_Pressed, this, &AVPFractureLabController::OnRelease);
    InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVPFractureLabController::ResetLab);
}

void AVPFractureLabController::OnPossess(APawn* InPawn)
{
    Super::OnPossess(InPawn);
    SelectBench(0);
}

bool AVPFractureLabController::SelectBench(int32 Bench)
{
    auto* ControlledCharacter = Cast<AVPCharacter>(GetPawn());
    if (!ControlledCharacter || !ControlledCharacter->IsAlive() || GetNetMode() != NM_Standalone ||
        IsDesktopMenuOpen() || Bench < 0 || Bench >= UE_ARRAY_COUNT(BenchTags)) return false;

    const FName Tag = BenchTags[Bench];
    const auto* Viewpoint = FindBenchActor<ATargetPoint>(GetWorld(), Tag);
    auto* Panel = FindBenchActor<AVPBreakablePanel>(GetWorld(), Tag);
    auto* Weight = FindBenchActor<AVPPanelDropWeight>(GetWorld(), Tag);
    if (!Viewpoint || !Panel || !Weight) return false;
    const FRotator Heading = Viewpoint->GetActorRotation();
    const FVector Base = Viewpoint->GetActorLocation();
    const FVector Lift(0., 0., ControlledCharacter->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 3.);
    if (!ControlledCharacter->TeleportTo(Base + Lift, FRotator(0., Heading.Yaw, 0.))) return false;
    ControlledCharacter->GetCharacterMovement()->StopMovementImmediately();
    ControlledCharacter->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    SetControlRotation(Heading);
    SelectedBench = Bench;
    SelectedPanel = Panel;
    SelectedWeight = Weight;
    UE_LOG(LogVPFractureLab, Display, TEXT("Selected %s"), BenchNames[Bench]);
    return true;
}

bool AVPFractureLabController::AimAtRelease() const
{
    const auto* ControlledCharacter = Cast<AVPCharacter>(GetPawn());
    if (!ControlledCharacter || !ControlledCharacter->IsAlive() || !ControlledCharacter->BodyCamera ||
        IsDesktopMenuOpen() || GetNetMode() != NM_Standalone) return false;
    const FVector Eye = ControlledCharacter->BodyCamera->GetComponentLocation();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPPanelReleaseControl), false, ControlledCharacter);
    FHitResult Hit;
    return GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + GetControlRotation().Vector() * 245., ECC_Visibility, Query)
        && IsValid(Hit.GetActor()) && Hit.GetActor()->ActorHasTag(TEXT("PanelRelease"))
        && Hit.GetActor()->ActorHasTag(BenchTags[SelectedBench]);
}

bool AVPFractureLabController::CanReleaseWeight() const
{
    const auto* Weight = SelectedWeight.Get();
    return Weight && !Weight->Body->IsSimulatingPhysics() && AimAtRelease();
}

bool AVPFractureLabController::ReleaseWeight()
{
    if (!CanReleaseWeight() || !SelectedWeight->Release()) return false;
    UE_LOG(LogVPFractureLab, Display, TEXT("Released %.1f kg at %s"), SelectedWeight->Body->GetMass(), BenchNames[SelectedBench]);
    return true;
}

void AVPFractureLabController::ResetLab()
{
    if (GetNetMode() != NM_Standalone || IsDesktopMenuOpen()) return;
    UE_LOG(LogVPFractureLab, Display, TEXT("Reset fracture lab"));
    UGameplayStatics::OpenLevel(this, FName(TEXT("/Game/Maps/FractureLab")));
}

bool AVPFractureLabHUD::DrawModeHUD()
{
    const auto* Desktop = Cast<AVPFractureLabController>(PlayerOwner);
    const auto* Panel = Desktop ? Desktop->GetSelectedPanel() : nullptr;
    if (!Canvas || !Panel) return true;
    const float Scale = FMath::Clamp(Canvas->ClipX / 1280.f, .65f, 1.4f);
    const FLinearColor Ink(.92f, .94f, .93f);
    const FLinearColor Accent(.97f, .77f, .40f);
    DrawRect(FLinearColor(.022f, .035f, .043f, .92f), 20.f * Scale, 20.f * Scale, 322.f * Scale, 96.f * Scale);
    DrawText(BenchNames[Desktop->GetSelectedBench()], Accent, 34.f * Scale, 29.f * Scale, nullptr, 1.23f * Scale);
    DrawText(FString::Printf(TEXT("%s   |   %.1f / %.0f N s"), Panel->IsBroken() ? TEXT("Released fragments") : TEXT("Intact pane"),
        Panel->GetPeakNormalImpulseNs(), Panel->BreakImpulseNewtonSeconds), Ink, 34.f * Scale, 58.f * Scale, nullptr, Scale);
    DrawText(TEXT("1 Low   2 High   F6 Reset   ESC Menu"), Ink, 34.f * Scale, 83.f * Scale, nullptr, Scale);
    const float X = Canvas->ClipX * .5f;
    const float Y = Canvas->ClipY * .5f;
    const bool bCanRelease = Desktop->CanReleaseWeight();
    DrawRect(bCanRelease ? Accent : Ink, X - Scale, Y - Scale, 2.f * Scale, 2.f * Scale);
    if (bCanRelease)
        DrawText(TEXT("F  Release weight"), Accent, X - 54.f * Scale, Y + 12.f * Scale, nullptr, Scale);
    return true;
}

AVPFractureLabMode::AVPFractureLabMode()
{
    DefaultPawnClass = AVPCharacter::StaticClass();
    PlayerControllerClass = AVPFractureLabController::StaticClass();
    HUDClass = AVPFractureLabHUD::StaticClass();
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = false;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void AVPFractureLabMode::BeginPlay()
{
    Super::BeginPlay();
    if (GetNetMode() == NM_Standalone)
        if (auto* Scene = GetWorld()->GetPhysicsScene())
            Scene->OnPhysScenePreTick.AddUObject(this, &AVPFractureLabMode::LimitPhysicsStep);
#if !UE_BUILD_SHIPPING
    if (GetNetMode() == NM_Standalone && FParse::Param(FCommandLine::Get(), TEXT("VPFractureSmoke")))
    {
        Report = MakeShared<FJsonObject>();
        bCapture = FParse::Param(FCommandLine::Get(), TEXT("VPFractureCapture"));
        SetActorTickEnabled(true);
    }
#endif
}

void AVPFractureLabMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (auto* Scene = GetWorld()->GetPhysicsScene()) Scene->OnPhysScenePreTick.RemoveAll(this);
    Super::EndPlay(EndPlayReason);
}

void AVPFractureLabMode::LimitPhysicsStep(FPhysScene_Chaos* Scene, float DeltaSeconds)
{
    // Resolve contact on this lab's thin fragments with the same small
    // Chaos step at each tested game rate.
    const FVector Gravity(0., 0., GetWorld()->GetGravityZ());
    Scene->SetUpForFrame(&Gravity, DeltaSeconds, 0.f, 0.f, 1.f / 120.f, 8, true);
}

void AVPFractureLabMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
#if !UE_BUILD_SHIPPING
    auto* Desktop = Cast<AVPFractureLabController>(GetWorld()->GetFirstPlayerController());
    if (!Desktop || !Desktop->GetPawn()) return;
    Elapsed += DeltaSeconds;
    StageTime += DeltaSeconds;
    ++Frames;
    const auto* Panel = Desktop->GetSelectedPanel();
    if (!Panel) return FinishTrial(*Desktop, TEXT("Missing panel at the observation bench"));
    if (bCapture && !Capture) Capture = VPCreateVisualSmokeCapture(Desktop);

    switch (Trial)
    {
    case ETrial::LowReady:
    case ETrial::HighReady:
    {
        if (StageTime < .8) return;
        if (Panel->IsBroken() || !IsPanelTraceBlocked(*Panel))
            return FinishTrial(*Desktop, TEXT("Intact collision was missing"));
        const FRotator View = Desktop->GetControlRotation();
        Desktop->SetControlRotation(FRotator(View.Pitch, View.Yaw + 180., 0.));
        const bool bReleasedAway = Desktop->ReleaseWeight();
        Desktop->SetControlRotation(View);
        if (bReleasedAway || !Desktop->ReleaseWeight() || Desktop->ReleaseWeight())
            return FinishTrial(*Desktop, TEXT("Release did not enforce range, facing and single-use state"));
        Trial = Trial == ETrial::LowReady ? ETrial::LowReleased : ETrial::HighReleased;
        StageTime = 0.;
        break;
    }
    case ETrial::LowReleased:
        if (StageTime < 1.4) return;
        Report->SetNumberField(TEXT("lowImpulseNs"), Panel->GetPeakNormalImpulseNs());
        if (Panel->IsBroken() || !IsPanelTraceBlocked(*Panel) || Panel->GetPeakNormalImpulseNs() < 3. ||
            Panel->GetPeakNormalImpulseNs() >= Panel->BreakImpulseNewtonSeconds)
            return FinishTrial(*Desktop, TEXT("The low drop did not leave an intact, collidable pane"));
        if (!ReadFrame(*Desktop, TEXT("intact-pane")) || !Desktop->SelectBench(1))
            return FinishTrial(*Desktop, TEXT("Could not record the intact pane or select the high bench"));
        Trial = ETrial::HighReady;
        StageTime = 0.;
        break;
    case ETrial::HighReleased:
    {
        int32 Count = 0;
        int32 ValidHullCount = 0;
        double MassKg = 0.;
        double FinalSpeed = 0.;
        double HighestZ = 0.;
        double LowestZ = TNumericLimits<double>::Max();
        for (TActorIterator<AVPPanelShard> It(GetWorld()); It; ++It)
        {
            if (It->GetOwner() != Panel) continue;
            auto* Body = It->Body.Get();
            const auto* Setup = Body->GetBodySetup();
            ValidHullCount += Setup && Setup->AggGeom.ConvexElems.Num() == 1 && Body->IsSimulatingPhysics();
            ++Count;
            MassKg += Body->GetMass();
            FinalSpeed = FMath::Max(FinalSpeed, Body->GetPhysicsLinearVelocity().Size());
            HighestZ = FMath::Max(HighestZ, It->GetActorLocation().Z);
            LowestZ = FMath::Min(LowestZ, It->GetActorLocation().Z);
        }
        MaxShardSpeed = FMath::Max(MaxShardSpeed, FinalSpeed);
        QuietSeconds = Count == 12 && FinalSpeed <= 5. && LowestZ >= 15. && HighestZ <= 42. ?
            QuietSeconds + DeltaSeconds : 0.;
        if (!bMotionCaptured && Count > 0 && StageTime >= .54)
        {
            bMotionCaptured = true;
            if (!ReadFrame(*Desktop, TEXT("moving-fragments")))
                return FinishTrial(*Desktop, TEXT("Fragment motion capture failed"));
        }
        constexpr double RestWindowSeconds = .6;
        if (StageTime < 10. && QuietSeconds < RestWindowSeconds) return;
        Report->SetNumberField(TEXT("highImpulseNs"), Panel->GetPeakNormalImpulseNs());
        Report->SetNumberField(TEXT("fragmentCount"), Count);
        Report->SetNumberField(TEXT("convexHullCount"), ValidHullCount);
        Report->SetNumberField(TEXT("fragmentMassKg"), MassKg);
        Report->SetNumberField(TEXT("peakFragmentSpeedCmPerSecond"), MaxShardSpeed);
        Report->SetNumberField(TEXT("finalFragmentSpeedCmPerSecond"), FinalSpeed);
        Report->SetNumberField(TEXT("highestSettledFragmentCm"), HighestZ);
        Report->SetNumberField(TEXT("lowestSettledFragmentCm"), Count > 0 ? LowestZ : 0.);
        Report->SetNumberField(TEXT("secondsSinceHighRelease"), StageTime);
        Report->SetNumberField(TEXT("verifiedRestSeconds"), QuietSeconds);
        if (!Panel->IsBroken() || IsPanelTraceBlocked(*Panel) || Panel->GetPeakNormalImpulseNs() < Panel->BreakImpulseNewtonSeconds ||
            Count != 12 || ValidHullCount != Count || !FMath::IsNearlyEqual(MassKg, 13.7088, .05)
            || MaxShardSpeed < 50. || QuietSeconds < RestWindowSeconds)
            return FinishTrial(*Desktop, TEXT("Fragment mass, solid collision or settling check failed"));
        if (!ReadFrame(*Desktop, TEXT("settled-fragments")))
            return FinishTrial(*Desktop, TEXT("Settled fragment capture failed"));
        FinishTrial(*Desktop, nullptr);
        break;
    }
    }
#endif
}

bool AVPFractureLabMode::ReadFrame(AVPFractureLabController& Desktop, const TCHAR* Label)
{
    if (!bCapture) return true;
    const auto Frame = VPReadVisualSmokeFrame(&Desktop, Capture, Label);
    if (!Frame) return false;
    Report->SetObjectField(Label, Frame);
    return true;
}

void AVPFractureLabMode::FinishTrial(AVPFractureLabController& Desktop, const TCHAR* Failure)
{
    SetActorTickEnabled(false);
    Report->SetStringField(TEXT("schema"), TEXT("veilpoint-fracture-lab-v1"));
    Report->SetStringField(TEXT("map"), GetWorld()->GetMapName());
    Report->SetNumberField(TEXT("averageGameTickHz"), Frames / Elapsed);
    Report->SetBoolField(TEXT("passed"), !Failure);
    if (Failure) Report->SetStringField(TEXT("failure"), Failure);
    IFileManager::Get().MakeDirectory(*FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Automation/VisualSmoke")), true);
    const bool bWritten = VPWriteVisualSmokeReport(Report.ToSharedRef());
    UE_LOG(LogVPFractureLab, Display, TEXT("VP_FRACTURE: %s"), bWritten && !Failure ? TEXT("PASS") :
        Failure ? Failure : TEXT("Could not write evidence"));
    UKismetSystemLibrary::QuitGame(this, &Desktop, EQuitPreference::Quit, false);
}
