#include "VPPlayerController.h"
#include "VPCharacter.h"
#include "VPGameMode.h"
#include "VPGameState.h"
#include "VPWorldBootstrap.h"
#include "VPZone.h"
#include "EngineUtils.h"
#include "VPStoryGameState.h"
#include "VPStoryGameMode.h"
#include "VPAdenStoryGameMode.h"
#include "VPAdenAtlasProjection.h"
#include "VPAdenMapBookmarks.h"
#include "VPAdenSourceWorld.h"
#include "VPHUD.h"
#include "VPGameUserSettings.h"
#include "Engine/World.h"
#include "Kismet/KismetSystemLibrary.h"
#include "InputCoreTypes.h"
#include "VPVisualSmoke.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"
#include "VPGameplaySmoke.h"
#include "VPLastBroadcastSmoke.h"
#include "Misc/CommandLine.h"
#include "Misc/App.h"
#include "Misc/Parse.h"
#include "Net/UnrealNetwork.h"
#include "HAL/PlatformTime.h"
#include "Components/InputComponent.h"
#include "Components/AudioComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"
#include "Components/SceneCaptureComponent2D.h"

namespace
{
float ResolutionPercent(const UVPGameUserSettings* Settings)
{
    float Normalized = 0.f, Current = 100.f, Minimum = 0.f, Maximum = 100.f;
    Settings->GetResolutionScaleInformationEx(Normalized, Current, Minimum, Maximum);
    // UE can store zero as its default-resolution sentinel. This project
    // explicitly configures r.ScreenPercentage=100; it is not a 0% image.
    return Current > 0.f && FMath::IsFinite(Current) ? Current : 100.f;
}
}

AVPPlayerController::AVPPlayerController()
{
    PrimaryActorTick.bTickEvenWhenPaused = true;
    bShouldPerformFullTickWhenPaused = true;
}

void AVPPlayerController::BeginPlay()
{
    Super::BeginPlay();
#if !UE_BUILD_SHIPPING
    if (IsLocalController() && GetNetMode() == NM_Standalone &&
        FParse::Param(FCommandLine::Get(), TEXT("VPVisualSmoke")))
    {
        VisualSmokeStep = 0;
        NextVisualSmokeAt = FPlatformTime::Seconds() + 8.0;
        VisualSmokeReport = MakeShared<FJsonObject>();
        VisualSmokeReport->SetStringField(TEXT("schema"), TEXT("veilpoint-native-visual-smoke-v1"));
        VisualSmokeReport->SetBoolField(TEXT("offscreenDiagnosticOnly"), !FParse::Param(FCommandLine::Get(), TEXT("VPWindowCapture")));
        VisualSmokeReport->SetBoolField(TEXT("humanInputVerified"), false);
        VisualSmokeReport->SetBoolField(TEXT("gpuPerformanceVerified"), false);
    }
#endif
}

void AVPPlayerController::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    TickAdenAtlasDrag();
    TickVisualSmoke();
    TickStoryFeedback();
    TickAdenAudio();
    if (!bAdenPinsLoaded && IsLocalController() && GetNetMode() == NM_Standalone) LoadAdenPins();
    TickBRDiagnostic();
}

void AVPPlayerController::TickVisualSmoke()
{
#if !UE_BUILD_SHIPPING
    if (VisualSmokeStep < 0 || !VisualSmokeReport) return;
    const bool bWindowCapture = FParse::Param(FCommandLine::Get(), TEXT("VPWindowCapture"));
    if (!bWindowCapture && !VisualSmokeCapture)
    {
        VisualSmokeCapture = VPCreateVisualSmokeCapture(this);
        NextVisualSmokeAt = FPlatformTime::Seconds() + 8.0;
        return;
    }
    if (FPlatformTime::Seconds() < NextVisualSmokeAt) return;
    if (VisualSmokeStep == 4)
    {
        if (!bWindowCapture && VisualSmokeCapture)
        {
            const FTransform SavedCamera = VisualSmokeCapture->GetRelativeTransform();
            VisualSmokeCapture->bCaptureEveryFrame = false;
            VisualSmokeCapture->SetWorldLocationAndRotation(FVector(4340., -4000., 240.), FRotator(-60., 180., 0.));
            VisualSmokeCapture->CaptureScene();
            const auto Surface = VPReadVisualSmokeFrame(this, VisualSmokeCapture, TEXT("wet-apron"));
            if (Surface) VisualSmokeReport->SetObjectField(TEXT("wet-apron"), Surface);
            VisualSmokeCapture->SetRelativeTransform(SavedCamera);
            VisualSmokeCapture->bCaptureEveryFrame = true;
        }
        PhysicsSmoke.Start(GetWorld());
        VPBeginGameplaySmoke(this,VisualSmokeReport.ToSharedRef());
        VisualSmokeStep=5;
        NextVisualSmokeAt=FPlatformTime::Seconds()+5.0;
        return;
    }
    if (VisualSmokeStep == 5)
    {
        PhysicsSmoke.Finish(GetWorld(), *VisualSmokeReport);
        VPFinishGameplaySmoke(this,VisualSmokeReport.ToSharedRef());
        VisualSmokeStep=6;
        NextVisualSmokeAt=FPlatformTime::Seconds()+.25;
        return;
    }
    if(VisualSmokeStep==6)
    {
        const int32 Result=VPTickLastBroadcastSmoke(this,VisualSmokeReport.ToSharedRef());
        if(Result==0){NextVisualSmokeAt=FPlatformTime::Seconds()+.25;return;}
        VisualSmokeReport->SetBoolField(TEXT("lastBroadcastGameplayPassed"),Result==1);
        VisualSmokeStep=7;NextVisualSmokeAt=FPlatformTime::Seconds()+2;return;
    }
    if(VisualSmokeStep==7)
    {
        if(bWindowCapture && !PrepareWindowScreenshot())return;
        const auto Frame=VPReadVisualSmokeFrame(this,VisualSmokeCapture,TEXT("last-broadcast"));
        VisualSmokeReport->SetBoolField(TEXT("lastBroadcastReadbackSucceeded"),Frame.IsValid());
        if(Frame)VisualSmokeReport->SetObjectField(TEXT("last-broadcast"),Frame);
        FVector Mark;
        float Remaining = 0.f;
        VisualSmokeReport->SetBoolField(TEXT("surfaceMarkExpired"), !GetLocalFieldMark(Mark, Remaining));
        VPWriteVisualSmokeReport(VisualSmokeReport.ToSharedRef());
        VisualSmokeStep = -1;
        UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
        return;
    }
    if (VisualSmokeStep == 2 && !bVisualMarkRequested)
    {
        PlaceLocalFieldMark();
        bVisualMarkRequested = true;
        NextVisualSmokeAt = FPlatformTime::Seconds() + .5;
        return; // Give the actual viewport a frame to draw the new mark.
    }
    if(bWindowCapture && !PrepareWindowScreenshot())
    {
        NextVisualSmokeAt=FPlatformTime::Seconds()+.1;
        return; // Engine captures at the end of a rendered frame, not during Tick.
    }
    const FString Name = VisualSmokeStep == 0 ? TEXT("world") : VisualSmokeStep == 1 ? TEXT("menu") : VisualSmokeStep == 2 ? TEXT("field-mark") : TEXT("sky-view");
    const TSharedPtr<FJsonObject> Frame = VPReadVisualSmokeFrame(this, VisualSmokeCapture, Name);
    if (!Frame)
    {
        UE_LOG(LogTemp, Error, TEXT("VEILPOINT visual smoke: scene/HUD render-target readback failed"));
        VisualSmokeReport->SetBoolField(TEXT("readbackSucceeded"), false);
        VPWriteVisualSmokeReport(VisualSmokeReport.ToSharedRef());
        VisualSmokeStep = -1;
        UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
        return;
    }
    VisualSmokeReport->SetObjectField(Name, Frame);
    if (VisualSmokeStep == 0)
    {
        // Opening and resuming the real menu are tested through the same
        // controller methods as input; this does not certify OS mouse input.
        ToggleDesktopMenu();
        VisualSmokeReport->SetBoolField(TEXT("menuOpened"), IsDesktopMenuOpen());
        VisualSmokeReport->SetBoolField(TEXT("offlinePaused"), IsPaused());
        ClickMenuRow(5);
        VisualSmokeReport->SetBoolField(TEXT("manualMissionSaveVerified"), GetLocalNotice().Contains(TEXT("saved and read back")));
        if (UVPGameUserSettings* Settings = UVPGameUserSettings::GetVeilpointSettings())
        {
            VisualSmokeReport->SetNumberField(TEXT("originalRenderScale"), ResolutionPercent(Settings));
            VisualSmokeReport->SetNumberField(TEXT("originalPreset"), static_cast<int32>(Settings->GetSelectedPreset()));
            Settings->SetCustomResolutionPercent(80.f, false);
            VisualSmokeReport->SetBoolField(TEXT("renderScaleChanged"),
                FMath::IsNearlyEqual(ResolutionPercent(Settings), 80.f, .1f) && GetMenuLabel(2).Contains(TEXT("80%")));
        }
    }
    else if (VisualSmokeStep == 1)
    {
        if (UVPGameUserSettings* Settings = UVPGameUserSettings::GetVeilpointSettings())
        {
            Settings->SetCustomResolutionPercent(float(VisualSmokeReport->GetNumberField(TEXT("originalRenderScale"))), false);
            Settings->ApplyVeilpointPreset(static_cast<EVPGraphicsPreset>(int32(VisualSmokeReport->GetNumberField(TEXT("originalPreset")))), false);
            VisualSmokeReport->SetBoolField(TEXT("renderScaleRestored"),
                FMath::IsNearlyEqual(ResolutionPercent(Settings), float(VisualSmokeReport->GetNumberField(TEXT("originalRenderScale"))), .1f));
        }
        FVector2D ResumeCentre;
        if (AVPHUD* HUD = Cast<AVPHUD>(GetHUD()); HUD && HUD->GetDesktopMenuRowCentre(0, ResumeCentre))
            HUD->ClickDesktopMenu(ResumeCentre);
        VisualSmokeReport->SetBoolField(TEXT("menuResumed"), !IsDesktopMenuOpen() && !IsPaused());
        SetControlRotation(FRotator(-25.f, 0.f, 0.f));
    }
    else if (VisualSmokeStep == 2)
    {
        FVector Mark;
        float Remaining = 0.f;
        VisualSmokeReport->SetBoolField(TEXT("surfaceMarkPlaced"), GetLocalFieldMark(Mark, Remaining));
        VisualSmokeReport->SetBoolField(TEXT("readbackSucceeded"), true);
        VPWriteVisualSmokeReport(VisualSmokeReport.ToSharedRef());
        VisualSmokeStep = 3;
        SetControlRotation(FRotator(45.f, 0.f, 0.f));
        NextVisualSmokeAt = FPlatformTime::Seconds() + 9.0;
        return;
    }
    else if (VisualSmokeStep == 3)
    {
        VisualSmokeStep = 4;
        NextVisualSmokeAt = FPlatformTime::Seconds();
        return;
    }
    ++VisualSmokeStep;
    NextVisualSmokeAt = FPlatformTime::Seconds() + 2.0;
#endif
}

bool AVPPlayerController::PrepareWindowScreenshot()
{
    if(WindowScreenshotPixels.Num()>0) return true;
    if(!bWindowScreenshotBound)
    {
        UGameViewportClient::OnScreenshotCaptured().AddUObject(this,&AVPPlayerController::OnWindowScreenshotCaptured);
        bWindowScreenshotBound=true;
    }
    if(!bWindowScreenshotPending)
    {
        bWindowScreenshotPending=true;
        FScreenshotRequest::RequestScreenshot(false,true);
    }
    return false;
}

void AVPPlayerController::OnWindowScreenshotCaptured(int32 Width,int32 Height,const TArray<FColor>& Pixels)
{
    if(!bWindowScreenshotPending || Width<=0 || Height<=0 || Pixels.Num()!=Width*Height) return;
    WindowScreenshotPixels=Pixels;
    WindowScreenshotSize=FIntPoint(Width,Height);
    bWindowScreenshotPending=false;
}

bool AVPPlayerController::ReadWindowScreenshot(TArray<FColor>& Pixels,FIntPoint& Size)
{
    if(WindowScreenshotPixels.Num()==0) return false;
    Size=WindowScreenshotSize;
    Pixels=MoveTemp(WindowScreenshotPixels);
    return true;
}

void AVPPlayerController::ShowLocalNotice(const FString& Message)
{
    LocalNotice=Message;
    NoticeExpiresAt=FPlatformTime::Seconds()+6.0;
}

FString AVPPlayerController::GetLocalNotice() const
{
    return FPlatformTime::Seconds()<NoticeExpiresAt?LocalNotice:FString();
}

bool AVPPlayerController::IsAdenOpening() const
{
    const auto* Aden = GetWorld() ? GetWorld()->GetGameState<AVPAdenStoryState>() : nullptr;
    return Aden && Aden->bOpeningActive;
}

bool AVPPlayerController::CanSaveMissionProgress() const
{
    const AVPCharacter* ControlledPawn=Cast<AVPCharacter>(GetPawn());
    return !IsAdenOpening() && IsLocalController() && GetNetMode()==NM_Standalone && ControlledPawn && ControlledPawn->IsAlive() &&
        GetWorld() && (GetWorld()->GetAuthGameMode<AVPStoryGameMode>() || GetWorld()->GetAuthGameMode<AVPAdenStoryGameMode>());
}

void AVPPlayerController::SaveMissionProgress()
{
    if(!CanSaveMissionProgress())
    {
        ShowLocalNotice(TEXT("Mission progress saving is available in offline CH01 while alive."));
        return;
    }
    if (auto* Aden = GetWorld()->GetAuthGameMode<AVPAdenStoryGameMode>())
    {
        ShowLocalNotice(Aden->PersistStoryCheckpoint()
            ? TEXT("Mission progress saved and read back.") : TEXT("Save failed. Current progress remains in memory."));
        return;
    }
    AVPStoryGameMode* Mode=GetWorld()->GetAuthGameMode<AVPStoryGameMode>();
    const bool bSaved=Mode && Mode->PersistStoryCheckpoint();
    ShowLocalNotice(bSaved?TEXT("Mission progress saved and read back. Resume restarts at the mission spawn."):
        TEXT("Save failed. Current progress remains in memory; do not quit yet."));
}

void AVPPlayerController::QuickSaveAden()
{
    if (!bDesktopMenuOpen && AdenAtlasPage == 0 && GetWorld() && GetWorld()->GetAuthGameMode<AVPAdenStoryGameMode>())
        SaveMissionProgress();
}

void AVPPlayerController::QuickRecoverAden()
{
    if (IsAdenOpening() || bDesktopMenuOpen || AdenAtlasPage || !IsLocalController() || !GetWorld()) return;
    auto* Mode = GetWorld()->GetAuthGameMode<AVPAdenStoryGameMode>();
    if (Mode && !Mode->ReturnToCheckpoint(Cast<AVPCharacter>(GetPawn())))
        ShowLocalNotice(TEXT("Could not safely return to the saved checkpoint."));
}

void AVPPlayerController::ToggleAdenAudio()
{
    if (bDesktopMenuOpen || !IsLocalController() || !GetWorld() || !GetWorld()->GetGameState<AVPAdenStoryState>()) return;
    if (auto* Settings = UVPGameUserSettings::GetVeilpointSettings())
    {
        Settings->bFieldAudioEnabled = !Settings->bFieldAudioEnabled;
        Settings->SaveSettings();
        ShowLocalNotice(Settings->bFieldAudioEnabled ? TEXT("Field audio on.") : TEXT("Field audio muted."));
    }
}

void AVPPlayerController::TickAdenAudio()
{
    if (!IsLocalController() || !GetWorld()) return;
    const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>();
    const auto* Source = State ? State->Source.Get() : nullptr;
    auto* ControlledCharacter = Cast<AVPCharacter>(GetPawn());
    const auto* Settings = UVPGameUserSettings::GetVeilpointSettings();
    const bool bAudible = Source && !State->bOpeningActive && ControlledCharacter && !FApp::IsUnattended() &&
        (!Settings || Settings->bFieldAudioEnabled);
    if (!bAudible)
    {
        if (AdenWind)
        {
            AdenWind->Stop();
            AdenWind = nullptr;
            bAdenAudioPaused = false;
        }
        AdenFootstepPawn.Reset();
        if (State) LastAdenBeat = State->Progress.Beat;
        return;
    }
    if (!AdenWind)
    {
        AdenWind = UGameplayStatics::SpawnSound2D(this, Source->GetWindSound(), .22f, 1.f, 0.f, nullptr, false, false);
        LastAdenBeat = State->Progress.Beat;
    }
    if (AdenWind && bAdenAudioPaused != bDesktopMenuOpen)
    {
        bAdenAudioPaused = bDesktopMenuOpen;
        AdenWind->SetPaused(bAdenAudioPaused);
    }

    if (LastAdenBeat != State->Progress.Beat)
    {
        LastAdenBeat = State->Progress.Beat;
        if (!bDesktopMenuOpen && (LastAdenBeat == VPAdenCampaign::Barrier || LastAdenBeat == VPAdenCampaign::ReachSignal))
            UGameplayStatics::PlaySoundAtLocation(this, Source->GetDossierSound(), State->Objective, .28f);
    }
    const uint32 Footstep = ControlledCharacter->GetFootstepSequence();
    const bool bNewStep = AdenFootstepPawn.Get() == ControlledCharacter && Footstep != LastAdenFootstep;
    AdenFootstepPawn = ControlledCharacter;
    LastAdenFootstep = Footstep;
    const auto* Movement = ControlledCharacter->GetCharacterMovement();
    const auto& Floor = Movement->CurrentFloor;
    if (!bNewStep || bDesktopMenuOpen || AdenAtlasPage != 0 || !Movement->IsMovingOnGround()
        || !Floor.IsWalkableFloor() || !Source->IsPlayableGround(Floor.HitResult)) return;
    USoundBase* Soil = Source->GetStepSound(AdenStepIndex);
    USoundBase* Stone = Source->GetStepSound(AdenStepIndex, true);
    AdenStepIndex = (AdenStepIndex + 1) % 3;
    const float StoneWeight = Stone ? float(Source->GetStoneStepWeight(Floor.HitResult)) : 0.f;
    const float Volume = Movement->IsCrouching() ? .11f : .23f;
    if (Soil && StoneWeight < .96f)
        UGameplayStatics::PlaySoundAtLocation(this, Soil, Floor.HitResult.ImpactPoint, Volume * (1.f - StoneWeight));
    if (Stone && StoneWeight > .04f)
        UGameplayStatics::PlaySoundAtLocation(this, Stone, Floor.HitResult.ImpactPoint, Volume * StoneWeight);
}

void AVPPlayerController::TickStoryFeedback()
{
    if(!IsLocalController() || !GetWorld()) return;
    AVPStoryGameState* Story=GetWorld()->GetGameState<AVPStoryGameState>();
    if(FeedbackStory.Get()!=Story)
    {
        FeedbackStory=Story;
        SeenStoryRevision=Story?Story->ActionRevision:0;
        return; // Joining/restoring a world must not replay an old action toast.
    }
    if(!Story || SeenStoryRevision==Story->ActionRevision) return;
    SeenStoryRevision=Story->ActionRevision;
    FString Message=Story->GetLastActionFeedback();
    if(GetNetMode()==NM_Standalone)
        Message+=Story->bLastCheckpointSaved?TEXT(" | Progress saved."):TEXT(" | Disk save failed; memory only.");
    ShowLocalNotice(Message);
}

void AVPPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AVPPlayerController::ToggleDesktopMenu).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::Up, IE_Pressed, this, &AVPPlayerController::MenuUp).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::Down, IE_Pressed, this, &AVPPlayerController::MenuDown).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::Left, IE_Pressed, this, &AVPPlayerController::MenuLeft).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::Right, IE_Pressed, this, &AVPPlayerController::MenuRight).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AVPPlayerController::MenuActivate).bExecuteWhenPaused = true;
    // Consume the controller click: menu clicks must never also fire the pawn.
    InputComponent->BindKey(EKeys::LeftMouseButton, IE_Pressed, this, &AVPPlayerController::MenuClick).bExecuteWhenPaused = true;
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Pressed, this, &AVPPlayerController::BeginAdenAtlasDrag).bConsumeInput = false;
    InputComponent->BindKey(EKeys::RightMouseButton, IE_Released, this, &AVPPlayerController::EndAdenAtlasDrag).bConsumeInput = false;
    InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AVPPlayerController::ToggleRoundLoadout);
    InputComponent->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &AVPPlayerController::PlaceLocalFieldMark);
    InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AVPPlayerController::ChooseAdenFirst);
    InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AVPPlayerController::ChooseAdenSecond);
    InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AVPPlayerController::CycleAdenAtlas).bConsumeInput = false;
    InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AVPPlayerController::ToggleAdenAtlasRouteOverview).bConsumeInput = false;
    InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AVPPlayerController::ToggleAdenAtlasContours).bConsumeInput = false;
    InputComponent->BindKey(EKeys::MouseScrollUp, IE_Pressed, this, &AVPPlayerController::ZoomAdenAtlasIn).bConsumeInput = false;
    InputComponent->BindKey(EKeys::MouseScrollDown, IE_Pressed, this, &AVPPlayerController::ZoomAdenAtlasOut).bConsumeInput = false;
    InputComponent->BindKey(EKeys::Home, IE_Pressed, this, &AVPPlayerController::RecenterAdenAtlas);
    InputComponent->BindKey(EKeys::P, IE_Pressed, this, &AVPPlayerController::PlaceAdenPin);
    InputComponent->BindKey(EKeys::B, IE_Pressed, this, &AVPPlayerController::CycleAdenPin);
    InputComponent->BindKey(EKeys::Delete, IE_Pressed, this, &AVPPlayerController::ClearAdenPin);
    InputComponent->BindKey(EKeys::F6, IE_Pressed, this, &AVPPlayerController::QuickSaveAden);
    InputComponent->BindKey(EKeys::F7, IE_Pressed, this, &AVPPlayerController::QuickRecoverAden);
    InputComponent->BindKey(EKeys::K, IE_Pressed, this, &AVPPlayerController::ToggleAdenAudio);
    InputComponent->BindKey(EKeys::J, IE_Pressed, this, &AVPPlayerController::ToggleAdenJournal).bConsumeInput = false;
}

void AVPPlayerController::CycleAdenAtlas()
{
    if (!IsAdenOpening() && !bDesktopMenuOpen && GetWorld() && GetWorld()->GetGameState<AVPAdenStoryState>())
    {
        AdenAtlasPage = (AdenAtlasPage + 1) % 3;
        ApplyDesktopCursorMode();
        bAdenAtlasRouteOverview = false;
        AdenAtlasCentre.Reset();
        AdenPreviewChoice = VPAdenCampaign::EInput::Interact;
        if (AdenAtlasPage == 1)
        {
            if (auto* ControlledPawn = Cast<AVPCharacter>(GetPawn()))
            {
                ControlledPawn->ReleaseDesktopActions();
                ControlledPawn->ConsumeMovementInputVector();
                ControlledPawn->GetCharacterMovement()->StopMovementImmediately();
            }
        }
    }
}

bool AVPPlayerController::IsAdenAtlasRouteOverview() const
{
    const auto* State = GetWorld() ? GetWorld()->GetGameState<AVPAdenStoryState>() : nullptr;
    return AdenAtlasPage == 1 && bAdenAtlasRouteOverview && State && State->HasAtlasRoute();
}

void AVPPlayerController::ToggleAdenAtlasContours()
{
    if (!bDesktopMenuOpen && AdenAtlasPage == 1) bAdenContoursVisible = !bAdenContoursVisible;
}

void AVPPlayerController::ToggleAdenAtlasRouteOverview()
{
    if (bDesktopMenuOpen || AdenAtlasPage != 1 || !GetWorld()) return;
    if (const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>(); State && State->HasAtlasRoute())
    {
        EndAdenAtlasDrag();
        AdenPreviewChoice = VPAdenCampaign::EInput::Interact;
        bAdenAtlasRouteOverview = !bAdenAtlasRouteOverview;
    }
}

void AVPPlayerController::ZoomAdenAtlasIn()
{
    ZoomAdenAtlas(1);
}

void AVPPlayerController::ZoomAdenAtlasOut()
{
    ZoomAdenAtlas(-1);
}

void AVPPlayerController::ZoomAdenAtlas(int32 Direction)
{
    if (!CanAdjustAdenFieldView()) return;
    const int32 Next = FMath::Clamp(AdenAtlasZoom + Direction, 0, VPAdenAtlas::MaxZoomLevel);
    if (Next == AdenAtlasZoom) return;
    EndAdenAtlasDrag();
    if (const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>())
    {
        const auto View = AdenFieldCrop(*State, GetPawn()->GetActorLocation());
        int32 Width = 0, Height = 0;
        GetViewportSize(Width, Height);
        float X = 0.f, Y = 0.f;
        VPAdenAtlas::FPoint Anchor;
        if (GetMousePosition(X, Y)
            && VPAdenAtlas::PointAtPixel(VPAdenAtlas::ScreenMap(View, Width, Height), View, {X, Y}, Anchor))
        {
            const auto Focus = VPAdenAtlas::Centre(VPAdenAtlas::ZoomAt(VPAdenAtlas::Playable, View, Anchor, Next));
            AdenAtlasCentre.Emplace(Focus.X, Focus.Y);
        }
    }
    AdenAtlasZoom = Next;
}

bool AVPPlayerController::CanAdjustAdenFieldView() const
{
    return !bDesktopMenuOpen && AdenAtlasPage == 1 && !IsAdenAtlasRouteOverview()
        && AdenPreviewChoice == VPAdenCampaign::EInput::Interact && GetWorld() && GetPawn();
}

void AVPPlayerController::BeginAdenAtlasDrag()
{
    if (!CanAdjustAdenFieldView()) return;
    FIntPoint Viewport = FIntPoint::ZeroValue;
    GetViewportSize(Viewport.X, Viewport.Y);
    float X = 0.f, Y = 0.f;
    if (GetMousePosition(X, Y)) DragAdenAtlasAtPixel({X, Y}, Viewport, true);
}

void AVPPlayerController::EndAdenAtlasDrag()
{
    AdenAtlasDrag.Reset();
}

void AVPPlayerController::TickAdenAtlasDrag()
{
    if (!AdenAtlasDrag.IsSet()) return;
    float X = 0.f, Y = 0.f;
    if (!IsInputKeyDown(EKeys::RightMouseButton) || !GetMousePosition(X, Y))
    {
        EndAdenAtlasDrag();
        return;
    }
    FIntPoint Viewport = FIntPoint::ZeroValue;
    GetViewportSize(Viewport.X, Viewport.Y);
    DragAdenAtlasAtPixel({X, Y}, Viewport, false);
}

bool AVPPlayerController::DragAdenAtlasAtPixel(FVector2D Pixel, FIntPoint Viewport, bool bBegin)
{
    const auto* State = CanAdjustAdenFieldView() ? GetWorld()->GetGameState<AVPAdenStoryState>() : nullptr;
    if (!State || !FMath::IsFinite(Pixel.X) || !FMath::IsFinite(Pixel.Y)
        || (!bBegin && (!AdenAtlasDrag.IsSet() || AdenAtlasDrag->Viewport != Viewport)))
    {
        EndAdenAtlasDrag();
        return false;
    }
    const auto View = AdenFieldCrop(*State, GetPawn()->GetActorLocation());
    const auto Screen = VPAdenAtlas::ScreenMap(View, Viewport.X, Viewport.Y);
    if (!Screen.IsValid() || (bBegin && !Screen.Map.Contains({Pixel.X, Pixel.Y})))
    {
        EndAdenAtlasDrag();
        return false;
    }
    if (!bBegin)
    {
        const FVector2D Delta = Pixel - AdenAtlasDrag->Pixel;
        if (Delta.IsZero()) return true;
        const auto Centre = VPAdenAtlas::Centre(VPAdenAtlas::Drag(VPAdenAtlas::Playable, View, Screen, {Delta.X, Delta.Y}));
        AdenAtlasCentre.Emplace(Centre.X, Centre.Y);
    }
    AdenAtlasDrag.Emplace(FAdenAtlasDrag{Pixel, Viewport});
    return true;
}

VPAdenAtlas::FExtent AVPPlayerController::AdenFieldCrop(const AVPAdenStoryState& State, const FVector& PlayerLocation) const
{
    VPAdenCampaign::FProgress Preview;
    if (GetAdenRoutePreview(State, Preview))
    {
        VPAdenAtlas::FExtent Bounds{PlayerLocation.X, PlayerLocation.Y, PlayerLocation.X, PlayerLocation.Y};
        for (const FVector& Point : State.Source->CampaignLeg(Preview)) Bounds.Include({Point.X, Point.Y});
        return VPAdenAtlas::FitRoute(VPAdenAtlas::Playable, Bounds, VPAdenAtlas::MaxZoomLevel);
    }
    const bool bFitRoute = IsAdenAtlasRouteOverview();
    if (bFitRoute || !AdenAtlasCentre.IsSet()) return State.AtlasCrop(PlayerLocation, AdenAtlasZoom, bFitRoute);
    const auto Focus = AdenAtlasCentre.GetValue();
    return VPAdenAtlas::Crop(VPAdenAtlas::Playable, {Focus.X, Focus.Y}, AdenAtlasZoom);
}

void AVPPlayerController::PanAdenAtlas(double X, double Y)
{
    if (bDesktopMenuOpen || AdenAtlasPage != 1 || IsAdenAtlasRouteOverview() || !GetWorld() || !GetPawn()) return;
    const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>();
    if (!State) return;
    EndAdenAtlasDrag();
    AdenPreviewChoice = VPAdenCampaign::EInput::Interact;
    const auto View = AdenFieldCrop(*State, GetPawn()->GetActorLocation());
    const auto Focus = VPAdenAtlas::Centre(VPAdenAtlas::Pan(VPAdenAtlas::Playable, View, {X, Y}));
    AdenAtlasCentre.Emplace(Focus.X, Focus.Y);
}

void AVPPlayerController::RecenterAdenAtlas()
{
    if (bDesktopMenuOpen || AdenAtlasPage != 1) return;
    EndAdenAtlasDrag();
    AdenAtlasCentre.Reset();
    bAdenAtlasRouteOverview = false;
    AdenPreviewChoice = VPAdenCampaign::EInput::Interact;
}

void AVPPlayerController::PlaceAdenPin()
{
    if (bDesktopMenuOpen || AdenAtlasPage != 1 || !GetWorld() || !GetPawn()) return;
    const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>();
    const auto* Source = State ? State->Source.Get() : nullptr;
    if (!Source) return;
    const auto Point = VPAdenAtlas::Centre(AdenFieldCrop(*State, GetPawn()->GetActorLocation()));
    FVector Floor;
    if (Source->TraceAtlasGround(Point, Floor)) SetAdenPin(TOptional<FVector>(Floor));
}

bool AVPPlayerController::PlaceAdenPinAtPixel(FVector2D Pixel, int32 Width, int32 Height)
{
    if (bDesktopMenuOpen || AdenAtlasPage != 1 || !GetWorld() || !GetPawn()) return false;
    const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>();
    const auto* Source = State ? State->Source.Get() : nullptr;
    if (!Source) return false;
    const auto View = AdenFieldCrop(*State, GetPawn()->GetActorLocation());
    VPAdenAtlas::FPoint Point;
    FVector Floor;
    if (!VPAdenAtlas::PointAtPixel(VPAdenAtlas::ScreenMap(View, Width, Height), View, {Pixel.X, Pixel.Y}, Point)
        || !Source->TraceAtlasGround(Point, Floor)) return false;
    return SetAdenPin(TOptional<FVector>(Floor));
}

namespace
{
FString LocalAdenBookmarkSlot(int64 Generation)
{
    const TCHAR* Name = TEXT("aden-field-bookmarks");
#if !UE_BUILD_SHIPPING
    if (FParse::Param(FCommandLine::Get(), TEXT("VPAdenSmoke"))) Name = UVPAdenMapBookmarks::DiagnosticSlot;
#endif
    return FString(Name) + (Generation % 2 == 0 ? TEXT("-a") : TEXT("-b"));
}
}

void AVPPlayerController::LoadAdenPins()
{
    if (!GetWorld()) return;
    const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>();
    const auto* Source = State ? State->Source.Get() : nullptr;
    if (!Source || !IsLocalController() || GetNetMode() != NM_Standalone) return;
    bAdenPinsLoaded = true;
    for (auto& Pin : AdenPins) Pin.Reset();
    SelectedAdenPin = 0;
    AdenPinGeneration = 0;
    const UVPAdenMapBookmarks* Best = nullptr;
    for (int32 Candidate = 0; Candidate < 2; ++Candidate)
    {
        const FString Slot = LocalAdenBookmarkSlot(Candidate);
        if (!UGameplayStatics::DoesSaveGameExist(Slot, 0)) continue;
        const auto* Bookmarks = Cast<UVPAdenMapBookmarks>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
        if (!Bookmarks || Bookmarks->Version != UVPAdenMapBookmarks::CurrentVersion
            || Bookmarks->SourceRevision != Source->Revision() || Bookmarks->Pins.Num() > VPAdenAtlas::BookmarkLimit
            || Bookmarks->Generation <= 0 || Bookmarks->Generation % 2 != Candidate) continue;
        if (!Best || Bookmarks->Generation > Best->Generation) Best = Bookmarks;
    }
    if (!Best) return;
    AdenPinGeneration = Best->Generation;
    for (const auto& Pin : Best->Pins)
    {
        const auto Point = VPAdenAtlas::FPoint{Pin.Position.X, Pin.Position.Y};
        if (!VPAdenAtlas::IsBookmarkSlot(Pin.Slot) || AdenPins[Pin.Slot].IsSet()) continue;
        FVector Ground;
        if (Source->TraceAtlasGround(Point, Ground)) AdenPins[Pin.Slot] = Ground;
    }
    if (VPAdenAtlas::IsBookmarkSlot(Best->SelectedSlot)) SelectedAdenPin = Best->SelectedSlot;
}

bool AVPPlayerController::SaveAdenPins()
{
    const auto* State = GetWorld() ? GetWorld()->GetGameState<AVPAdenStoryState>() : nullptr;
    const auto* Source = State ? State->Source.Get() : nullptr;
    if (!Source || !IsLocalController() || GetNetMode() != NM_Standalone || AdenPinGeneration == MAX_int64) return false;
    auto* Bookmarks = NewObject<UVPAdenMapBookmarks>();
    Bookmarks->Generation = AdenPinGeneration + 1;
    Bookmarks->SourceRevision = Source->Revision();
    Bookmarks->SelectedSlot = SelectedAdenPin;
    for (int32 Id = 0; Id < VPAdenAtlas::BookmarkLimit; ++Id)
    {
        const auto& Pin = AdenPins[Id];
        if (!Pin.IsSet()) continue;
        auto& Entry = Bookmarks->Pins.AddDefaulted_GetRef();
        Entry.Slot = Id;
        Entry.Position = FVector2D(Pin->X, Pin->Y);
    }

    // Write the alternate slot first, keeping the last verified pins available
    // if the write is interrupted or the disk later returns a damaged entry.
    const FString Slot = LocalAdenBookmarkSlot(Bookmarks->Generation);
    TArray<uint8> Bytes, Checked;
    if (!UGameplayStatics::SaveGameToMemory(Bookmarks, Bytes) || !UGameplayStatics::SaveDataToSlot(Bytes, Slot, 0)
        || !UGameplayStatics::LoadDataFromSlot(Checked, Slot, 0) || Bytes != Checked) return false;
    AdenPinGeneration = Bookmarks->Generation;
    return true;
}

bool AVPPlayerController::SetAdenPin(const TOptional<FVector>& Pin)
{
    if (!bAdenPinsLoaded) LoadAdenPins();
    if (!bAdenPinsLoaded) return false;
    auto& Value = AdenPins[SelectedAdenPin];
    const auto Previous = Value;
    Value = Pin;
    if (SaveAdenPins()) return true;
    Value = Previous;
    ShowLocalNotice(TEXT("Could not save the map pin."));
    return false;
}

void AVPPlayerController::CycleAdenPin()
{
    if (bDesktopMenuOpen || AdenAtlasPage != 1) return;
    if (!bAdenPinsLoaded) LoadAdenPins();
    if (!bAdenPinsLoaded) return;
    const int32 Previous = SelectedAdenPin;
    SelectedAdenPin = (SelectedAdenPin + 1) % VPAdenAtlas::BookmarkLimit;
    if (SaveAdenPins()) return;
    SelectedAdenPin = Previous;
    ShowLocalNotice(TEXT("Could not save the selected pin slot."));
}

void AVPPlayerController::ClearAdenPin()
{
    if (!bDesktopMenuOpen && GetAdenPin().IsSet()) SetAdenPin({});
}

bool AVPPlayerController::GetAdenRoutePreview(const AVPAdenStoryState& State, VPAdenCampaign::FProgress& Result) const
{
    Result = State.Progress;
    return AdenAtlasPage == 1 && State.Source.IsValid() && State.bChoosing
        && VPAdenCampaign::Decide(Result, AdenPreviewChoice, true, true);
}

bool AVPPlayerController::PreviewAdenRoute(VPAdenCampaign::EInput Choice)
{
    if (bDesktopMenuOpen || AdenAtlasPage != 1 || !GetWorld()) return false;
    const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>();
    if (!State) return false;
    AdenPreviewChoice = Choice;
    VPAdenCampaign::FProgress Confirmed;
    if (GetAdenRoutePreview(*State, Confirmed))
    {
        bAdenAtlasRouteOverview = false;
        return true;
    }
    AdenPreviewChoice = VPAdenCampaign::EInput::Interact;
    return false;
}

void AVPPlayerController::ToggleAdenJournal()
{
    if (!IsAdenOpening() && !bDesktopMenuOpen && GetWorld() && GetWorld()->GetGameState<AVPAdenStoryState>())
        bAdenJournalOpen = !bAdenJournalOpen;
}

void AVPPlayerController::ChooseAdenFirst() { SendAdenChoice(VPAdenCampaign::EInput::OptionOne); }
void AVPPlayerController::ChooseAdenSecond() { SendAdenChoice(VPAdenCampaign::EInput::OptionTwo); }

void AVPPlayerController::SendAdenChoice(VPAdenCampaign::EInput Choice)
{
    if (bDesktopMenuOpen || !IsLocalController() || !GetWorld()) return;
    if (AdenAtlasPage != 0)
    {
        PreviewAdenRoute(Choice);
        return;
    }
    if (auto* Aden = GetWorld()->GetAuthGameMode<AVPAdenStoryGameMode>(); Aden && Aden->IsChoosing())
        Aden->TryInteraction(Cast<AVPCharacter>(GetPawn()), Choice);
}

void AVPPlayerController::ToggleDesktopMenu()
{
    if (!IsLocalController()) return;
    if (bDesktopMenuOpen) { CloseDesktopMenu(); return; }
    bDesktopMenuOpen = true;
    MenuRow = 0;
    SetIgnoreMoveInput(true);
    SetIgnoreLookInput(true);
    if (AVPCharacter* ControlledPawn = Cast<AVPCharacter>(GetPawn())) ControlledPawn->ReleaseDesktopActions();
    ApplyDesktopCursorMode();
    bOwnsPause = GetNetMode() == NM_Standalone && !IsPaused() && SetPause(true);
}

void AVPPlayerController::CloseDesktopMenu()
{
    if (!bDesktopMenuOpen) return;
    bDesktopMenuOpen = false;
    if (bOwnsPause) SetPause(false);
    bOwnsPause = false;
    SetIgnoreMoveInput(false);
    SetIgnoreLookInput(false);
    ApplyDesktopCursorMode();
}

void AVPPlayerController::ApplyDesktopCursorMode()
{
    EndAdenAtlasDrag();
    bShowMouseCursor = bDesktopMenuOpen || AdenAtlasPage != 0;
    if (bShowMouseCursor)
    {
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(false);
        SetInputMode(Mode);
    }
    else
        SetInputMode(FInputModeGameOnly());
}

void AVPPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if(bWindowScreenshotBound) UGameViewportClient::OnScreenshotCaptured().RemoveAll(this);
    if (VisualSmokeCapture) VisualSmokeCapture->DestroyComponent();
    if (AdenWind) AdenWind->Stop();
    CloseDesktopMenu();
    Super::EndPlay(EndPlayReason);
}

void AVPPlayerController::MenuUp()
{
    if (bDesktopMenuOpen) MenuRow = (MenuRow + MenuRowCount - 1) % MenuRowCount;
    else PanAdenAtlas(0., -1.);
}
void AVPPlayerController::MenuDown()
{
    if (bDesktopMenuOpen) MenuRow = (MenuRow + 1) % MenuRowCount;
    else PanAdenAtlas(0., 1.);
}
void AVPPlayerController::MenuLeft()
{
    if (bDesktopMenuOpen) ChangeMenuValue(-1);
    else PanAdenAtlas(-1., 0.);
}
void AVPPlayerController::MenuRight()
{
    if (bDesktopMenuOpen) ChangeMenuValue(1);
    else PanAdenAtlas(1., 0.);
}
void AVPPlayerController::ToggleRoundLoadout()
{
    if (!IsLocalController() || !GetWorld() || GetNetMode() == NM_Standalone
        || bDesktopMenuOpen || IsRoundReady() || IsRoundReadyPending()) return;
    const auto* State = GetWorld()->GetGameState<AVPGameState>();
    const auto* ControlledPawn = Cast<AVPCharacter>(GetPawn());
    if (State && State->bReadyRequired && !State->bRoundStarted && ControlledPawn && ControlledPawn->IsAlive())
        ServerSetRoundLoadout(VPWeaponModels::Alternate(ControlledPawn->GetWeaponModel()));
}

void AVPPlayerController::ServerSetRoundLoadout_Implementation(EVPWeaponModel Model)
{
    if (GetWorld())
        if (auto* Mode = GetWorld()->GetAuthGameMode<AVPGameMode>())
            Mode->SetLoadoutFromController(this, Model);
}

void AVPPlayerController::ToggleRoundReady()
{
    if (!IsLocalController() || !GetWorld() || GetNetMode() == NM_Standalone) return;
    const auto* State = GetWorld()->GetGameState<AVPGameState>();
    if (!State || !State->bReadyRequired || State->bRoundStarted || IsRoundReadyPending()) return;
    bRequestedRoundReady = !bRoundReady;
    RoundReadyRequestExpiresAt = FPlatformTime::Seconds() + 2.;
    ServerSetRoundReady(bRequestedRoundReady);
}

bool AVPPlayerController::IsRoundReadyPending() const
{
    return bRequestedRoundReady != bRoundReady && FPlatformTime::Seconds() < RoundReadyRequestExpiresAt;
}

void AVPPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(AVPPlayerController, bRoundReady, COND_OwnerOnly);
}

void AVPPlayerController::ServerSetRoundReady_Implementation(bool bReady)
{
    if (GetWorld())
        if (auto* Mode = GetWorld()->GetAuthGameMode<AVPGameMode>())
            Mode->SetReadyFromController(this, bReady);
}

void AVPPlayerController::TickBRDiagnostic()
{
#if !UE_BUILD_SHIPPING
    if (!IsLocalController() || !GetWorld() || !FParse::Param(FCommandLine::Get(), TEXT("VPBRVerify"))) return;
    const auto* State = GetWorld()->GetGameState<AVPGameState>();
    const auto* LocalBRPawn = Cast<AVPCharacter>(GetPawn());
    if (!State || !LocalBRPawn || !State->bReadyRequired) return;
    const double Now = GetWorld()->GetTimeSeconds();
    if (FParse::Param(FCommandLine::Get(), TEXT("VPBRRejoin")))
    {
        TickBRRejoinDiagnostic(*State, Now);
        return;
    }
    if (!State->bRoundStarted && State->JoinedPlayers == 2 && State->ReadyPlayers < 2 && !bBRObservedLobby)
    {
        bBRObservedLobby = true;
        BRObserveAt = Now;
    }
    const bool bTestLoadout = GetNetMode() == NM_Client
        && !FParse::Param(FCommandLine::Get(), TEXT("VPBRDepart"));
    if (bTestLoadout && bBRObservedLobby && !bBRLoadoutTestRequested)
    {
        bBRLoadoutTestRequested = true;
        ToggleRoundLoadout();
    }
    const bool bKitConfirmed = !bTestLoadout || (LocalBRPawn->GetWeaponModel() == EVPWeaponModel::AKM
        && LocalBRPawn->MagazineRounds == VPWeaponRules::AKM.MagazineCapacity
        && LocalBRPawn->Charges == VPWeaponRules::AKM.MagazineCapacity + 18);
    if (bBRObservedLobby && !bBRReadyRequested && !State->bRoundStarted && Now - BRObserveAt >= 1.5 && bKitConfirmed)
    {
        bBRReadyRequested = true;
        ToggleRoundReady();
    }
    if (bTestLoadout && bRoundReady && !bBRLoadoutLockTestRequested)
    {
        bBRLoadoutLockTestRequested = true;
        ServerSetRoundLoadout(EVPWeaponModel::M4A1);
    }
    if (!State->bRoundStarted && State->LobbyCountdownEndsAt > 0. && bRoundReady)
    {
        bBRObservedCountdown = true;
        if (GetNetMode() == NM_Client && !bBRRequestedCancel)
        {
            bBRRequestedCancel = true;
            ToggleRoundReady();
        }
    }
    if (!State->bRoundStarted && bBRObservedCountdown && !bBRObservedCancellation
        && State->LobbyCountdownEndsAt == 0. && State->ReadyPlayers == 1
        && (GetNetMode() != NM_Client || (bBRRequestedCancel && !bRoundReady)))
    {
        bBRObservedCancellation = true;
        UE_LOG(LogTemp, Display, TEXT("VPBR_COUNTDOWN_CANCELLED"));
        if (GetNetMode() == NM_Client)
            ToggleRoundReady();
    }
    if (FParse::Param(FCommandLine::Get(), TEXT("VPBRDepart")))
    {
        if (State->bRoundStarted && !bBRProofPrinted)
        {
            if (GetNetMode() == NM_Client && bBRObservedCancellation && !State->bRoundComplete
                && State->RoundElapsedMs >= 4500)
            {
                UE_LOG(LogTemp, Display, TEXT("VPBR_CLIENT_DEPARTED: leaving an active round"));
                BRQuitAt = Now;
                bBRProofPrinted = true;
            }
            else if (GetNetMode() == NM_ListenServer && State->bRoundComplete && State->JoinedPlayers == 2
                && State->DepartedPlayers == 1 && State->ActiveSurvivors == 1 && LocalBRPawn->IsAlive()
                && LocalBRPawn->GetRoundPlacement() == 1 && LocalBRPawn->GetRoundReview().Num() >= 2)
            {
                UE_LOG(LogTemp, Display, TEXT("VPBR_DEPARTURE_PASS: one departure, one survivor, winner record finalized"));
                BRQuitAt = Now;
                bBRProofPrinted = true;
            }
        }
    }
    else if (State->bRoundComplete && State->JoinedPlayers == 2 && State->ReadyPlayers == 2
        && bBRObservedCancellation && bRoundReady && !bBRProofPrinted && LocalBRPawn->GetRoundReview().Num() >= 2)
    {
        FBox2D Bounds(ForceInit);
        TArray<FBox2D> Buildings;
        TActorIterator<AVPWorldBootstrap> Overview(GetWorld());
        TActorIterator<AVPZone> Zone(GetWorld());
        if (!Overview || !Zone || !Overview->GetPublicOverview(Bounds, Buildings)
            || !Bounds.GetSize().Equals(FVector2D(35000., 35000.), 1.) || Zone->Radius <= 0.f) return;
        const auto& Events = LocalBRPawn->GetRoundReviewEvents();
        const auto Result = LocalBRPawn->IsAlive() ? EVPRoundEventKind::Finished : EVPRoundEventKind::Eliminated;
        if (Events.Num() < 4 || Events[0].Kind != EVPRoundEventKind::Started || Events[0].Milliseconds != 0
            || Events.Last().Kind != Result || Events.Last().Milliseconds != LocalBRPawn->GetRoundReview().Last().Milliseconds)
            return;
        bool bLeftZone = false, bCameBack = false;
        for (int32 I = 1; I < Events.Num(); ++I)
        {
            if (Events[I].Milliseconds < Events[I - 1].Milliseconds) return;
            bLeftZone |= Events[I].Kind == EVPRoundEventKind::OutsideZone;
            bCameBack |= bLeftZone && Events[I].Kind == EVPRoundEventKind::BackInside;
        }
        if (!bCameBack) return;
        UE_LOG(LogTemp, Display, TEXT("VPBR_FIELD_MAP_PASS: local public geometry and replicated zone (%d blocks)"), Buildings.Num());
        if (GetNetMode() == NM_Client)
        {
            int32 Others = 0;
            for (TActorIterator<AVPCharacter> It(GetWorld()); It; ++It)
            {
                if (*It == LocalBRPawn) continue;
                if (!It->GetRoundReview().IsEmpty() || !It->GetRoundReviewEvents().IsEmpty() || It->GetRoundPlacement() != 0) return;
                ++Others;
            }
            if (Others != 1 || !LocalBRPawn->IsAlive() || State->ActiveSurvivors != 1 || LocalBRPawn->GetRoundPlacement() != 1
                || !bBRLoadoutLockTestRequested || !bKitConfirmed) return;
            UE_LOG(LogTemp, Display, TEXT("VPBR_LOADOUT_PASS: owner received AKM and kept it after ready"));
            UE_LOG(LogTemp, Display, TEXT("VPBR_CLIENT_PASS: owner-only place #1 and finished record (%d samples)"), LocalBRPawn->GetRoundReview().Num());
            BRQuitAt = Now + .25;
        }
        else if (GetNetMode() == NM_ListenServer)
        {
            if (LocalBRPawn->IsAlive() || State->ActiveSurvivors != 1 || LocalBRPawn->GetRoundPlacement() != 2) return;
            UE_LOG(LogTemp, Display, TEXT("VPBR_HOST_PASS: authoritative place #2 and finished record (%d samples)"), LocalBRPawn->GetRoundReview().Num());
            BRQuitAt = Now + 4.;
        }
        UE_LOG(LogTemp, Display, TEXT("VPBR_EVENT_TIMELINE_PASS: owner-only start, exit, return and result"));
        bBRProofPrinted = true;
    }
    if (BRQuitAt >= 0. && Now >= BRQuitAt)
        UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
#endif
}

void AVPPlayerController::TickBRRejoinDiagnostic(const AVPGameState& State, double Now)
{
#if !UE_BUILD_SHIPPING
    const bool bHost = GetNetMode() == NM_ListenServer;
    const bool bFirstClient = !bHost && FParse::Param(FCommandLine::Get(), TEXT("VPBRLeaveDuringCountdown"));
    const bool bCountdown = State.LobbyCountdownEndsAt > 0.;
    if (!bBRObservedLobby && !State.bRoundStarted && State.JoinedPlayers == 2 && !bRoundReady && !bCountdown
        && (bHost || bFirstClient || State.ReadyPlayers == 1))
    {
        bBRObservedLobby = true;
        BRObserveAt = Now;
        if (!bHost && !bFirstClient)
            UE_LOG(LogTemp, Display, TEXT("VPBR_REJOIN_UNREADY_CONFIRMED"));
    }
    if (bBRObservedLobby && !bBRReadyRequested && !State.bRoundStarted && State.JoinedPlayers == 2
        && !bCountdown && !bRoundReady && Now - BRObserveAt >= 1.5 && (bHost || bFirstClient || State.ReadyPlayers == 1))
    {
        bBRReadyRequested = true;
        ToggleRoundReady();
        if (bFirstClient) ServerSetRoundReady(true);
    }
    if (bBRReadyRequested && !State.bRoundStarted && bCountdown && State.JoinedPlayers == 2 && State.ReadyPlayers == 2)
    {
        if (bHost && !bBRObservedCountdown) BRFirstCountdownEnd = State.LobbyCountdownEndsAt;
        bBRObservedCountdown = true;
        if (!bBRRestartObserved && !bFirstClient
            && (!bHost || (bBRObservedCancellation && State.LobbyCountdownEndsAt > BRFirstCountdownEnd)))
        {
            bBRRestartObserved = true;
            if (bHost) UE_LOG(LogTemp, Display, TEXT("VPBR_REJOIN_FRESH_DEADLINE"));
        }
        if (bFirstClient && !bBRProofPrinted)
        {
            UE_LOG(LogTemp, Display, TEXT("VPBR_REJOIN_DUPLICATE_READY_OK"));
            UE_LOG(LogTemp, Display, TEXT("VPBR_REJOIN_FIRST_CLIENT_LEFT"));
            bBRProofPrinted = true;
            BRQuitAt = Now;
        }
    }
    if (bHost && bBRObservedCountdown && !bBRObservedCancellation && !State.bRoundStarted
        && State.JoinedPlayers == 1 && State.ReadyPlayers == 1 && !bCountdown)
    {
        bBRObservedCancellation = true;
        UE_LOG(LogTemp, Display, TEXT("VPBR_REJOIN_HOST_CANCELLED"));
    }
    if (!bBRProofPrinted && bBRRestartObserved && State.bRoundStarted && State.JoinedPlayers == 2 && State.ReadyPlayers == 2)
    {
        UE_LOG(LogTemp, Display, TEXT("%s"), bHost ? TEXT("VPBR_REJOIN_HOST_PASS") : TEXT("VPBR_REJOIN_CLIENT_PASS"));
        bBRProofPrinted = true;
        BRQuitAt = Now + (bHost ? 2. : .25);
    }
    if (BRQuitAt >= 0. && Now >= BRQuitAt)
        UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
#endif
}

void AVPPlayerController::MenuActivate()
{
    if (!bDesktopMenuOpen)
    {
        ToggleRoundReady();
        return;
    }
    if (MenuRow == 0) CloseDesktopMenu();
    else if (MenuRow == 5) SaveMissionProgress();
    else if (MenuRow == QuitMenuRow) UKismetSystemLibrary::QuitGame(this, this, EQuitPreference::Quit, false);
    else ChangeMenuValue(1);
}

void AVPPlayerController::MenuClick()
{
    if (bDesktopMenuOpen)
    {
        float X = 0.f, Y = 0.f;
        if (AVPHUD* HUD = Cast<AVPHUD>(GetHUD()); HUD && GetMousePosition(X, Y))
            HUD->ClickDesktopMenu(FVector2D(X, Y));
    }
    else if (AdenAtlasPage != 0)
    {
        float X = 0.f, Y = 0.f;
        int32 Width = 0, Height = 0;
        GetViewportSize(Width, Height);
        if (GetMousePosition(X, Y)) PlaceAdenPinAtPixel({X, Y}, Width, Height);
    }
    else if (AVPCharacter* ControlledPawn = Cast<AVPCharacter>(GetPawn()))
        ControlledPawn->RequestPrimaryAction();
}

void AVPPlayerController::ClickMenuRow(int32 Row)
{
    if (!bDesktopMenuOpen || Row < 0 || Row >= MenuRowCount) return;
    MenuRow = Row;
    MenuActivate();
}

void AVPPlayerController::ChangeMenuValue(int32 Direction)
{
    UVPGameUserSettings* Settings = UVPGameUserSettings::GetVeilpointSettings();
    if (!Settings) return;
    switch (MenuRow)
    {
    case 1:
    {
        const int32 Current = static_cast<int32>(Settings->GetSelectedPreset());
        const int32 Next = Current >= 6 ? (Direction > 0 ? 0 : 5) : (Current + Direction + 6) % 6;
        Settings->ApplyVeilpointPreset(static_cast<EVPGraphicsPreset>(Next));
        break;
    }
    case 2:
        Settings->SetCustomResolutionPercent(ResolutionPercent(Settings) + Direction * 5.f);
        break;
    case 3:
        Settings->SetCustomFrameCap(Settings->GetFrameRateLimit() + Direction * 5.f);
        break;
    case 4:
        Settings->SetCustomVSync(!Settings->IsVSyncEnabled());
        break;
    case CrouchModeMenuRow:
        Settings->bToggleCrouch = !Settings->bToggleCrouch;
        // Clear the old input intent. CharacterMovement retries standing when it has clearance.
        if (auto* Pawn = Cast<AVPCharacter>(GetPawn())) Pawn->UnCrouch();
        Settings->SaveSettings();
        break;
    default: break;
    }
}

FString AVPPlayerController::GetMenuLabel(int32 Row) const
{
    const UVPGameUserSettings* Settings = UVPGameUserSettings::GetVeilpointSettings();
    if (Row == 0) return TEXT("Resume");
    if (Row == 5) return CanSaveMissionProgress()?TEXT("Save mission progress"):TEXT("Save mission progress (offline CH01 only)");
    if (Row == QuitMenuRow) return TEXT("Quit game");
    if (!Settings) return TEXT("Settings unavailable");
    switch (Row)
    {
    case 1:
    {
        static const TCHAR* Names[] = {TEXT("Maximum / 165 cap"), TEXT("Maximum / 60 cap"),
            TEXT("Ultra / 144 cap"), TEXT("Balanced / 120 cap"), TEXT("Smooth / 165 cap"), TEXT("Power saver / 60 cap"), TEXT("Custom")};
        return FString::Printf(TEXT("Graphics: %s"), Names[FMath::Clamp(static_cast<int32>(Settings->GetSelectedPreset()), 0, 6)]);
    }
    case 2: return FString::Printf(TEXT("Render scale: %.0f%%"), ResolutionPercent(Settings));
    case 3: return FString::Printf(TEXT("Frame limit: %.0f FPS"), Settings->GetFrameRateLimit());
    case 4: return Settings->IsVSyncEnabled() ? TEXT("V-Sync: On") : TEXT("V-Sync: Off");
    case CrouchModeMenuRow: return Settings->bToggleCrouch ? TEXT("Crouch: Tap C to toggle") : TEXT("Crouch: Hold C");
    default: return FString();
    }
}

bool AVPPlayerController::IsToggleCrouchEnabled() const
{
    const auto* Settings = IsLocalController() ? UVPGameUserSettings::GetVeilpointSettings() : nullptr;
    return Settings && Settings->bToggleCrouch;
}

void AVPPlayerController::PlaceLocalFieldMark()
{
    const AVPCharacter* ControlledPawn = Cast<AVPCharacter>(GetPawn());
    if (IsAdenOpening() || bDesktopMenuOpen || AdenAtlasPage || !ControlledPawn || !ControlledPawn->IsAlive() || !GetWorld()) return;
    FVector Eye;
    FRotator View;
    GetPlayerViewPoint(Eye, View);
    FHitResult Hit;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VPLocalFieldMark), true, ControlledPawn);
    if (GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye + View.Vector() * 5000.f, ECC_Visibility, Query)
        && !Cast<APawn>(Hit.GetActor()))
    {
        FieldMark = Hit.ImpactPoint + Hit.ImpactNormal * 2.f;
        FieldMarkExpiresAt = GetWorld()->GetTimeSeconds() + 8.0;
    }
}

bool AVPPlayerController::GetLocalFieldMark(FVector& OutPosition, float& OutRemaining) const
{
    if (!GetWorld() || bDesktopMenuOpen) return false;
    OutRemaining = float(FieldMarkExpiresAt - GetWorld()->GetTimeSeconds());
    OutPosition = FieldMark;
    return OutRemaining > 0.f;
}
