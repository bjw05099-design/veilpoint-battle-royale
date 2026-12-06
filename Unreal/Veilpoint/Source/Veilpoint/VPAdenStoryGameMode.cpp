#include "VPAdenStoryGameMode.h"

#include "VPAdenCampaign.h"
#include "VPWeaponRules.h"
#include "VPWeaponViewPose.h"
#include "VPAdenCampaignMigration.h"
#include "VPAdenContact.h"
#include "VPAdenPrologue.h"
#include "VPAdenSourceWorld.h"
#include "VPAdenDispatch.h"
#include "VPAdenMapBookmarks.h"
#include "VPFootingRules.h"
#include "VPCharacter.h"
#include "VPHUD.h"
#include "VPLastBroadcastEscort.h"
#include "VPPhysicsSmoke.h"
#include "VPPlayerController.h"
#include "VPVisualSmoke.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#include "CollisionShape.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogVPAdenStory, Log, All);

namespace
{
constexpr int32 RescueBarrierBeats[] = {VPAdenCampaign::Barrier, VPAdenCampaign::OpenShelter,
    VPAdenCampaign::OpenRelay, VPAdenCampaign::OpenYard};

int32 RescueBarrierSlot(int32 Beat)
{
    for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(RescueBarrierBeats); ++Slot)
        if (RescueBarrierBeats[Slot] == Beat) return Slot;
    return INDEX_NONE;
}

bool IsAdenDiagnostic()
{
#if UE_BUILD_SHIPPING
    return false;
#else
    return FParse::Param(FCommandLine::Get(), TEXT("VPAdenSmoke"));
#endif
}

const TCHAR* AdenSlot()
{
    return IsAdenDiagnostic() ? TEXT("AdenCampaignDiagnostic") : TEXT("AdenCH01v1");
}

const TCHAR* SignalWarning()
{
    return TEXT("현지: 불이 약해집니다. 이 대위님, 꺼지면 살마 씨 쪽으로 가십시오.");
}

#if !UE_BUILD_SHIPPING
bool VerifyRoadBraking(UWorld& World, const AVPAdenSourceWorld& Source, const FVPAdenRoadSurfaceCheck& Road,
    FJsonObject& Report)
{
    if (Road.Across.IsZero()) return false;
    const FVector Samples[] = {Road.Centre.ImpactPoint, Road.Shoulder.ImpactPoint, Road.Beyond.ImpactPoint};
    FHitResult Contacts[UE_ARRAY_COUNT(Samples)];
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPAdenBrakeContact), true);
    const FVector Up(0., 0., 40.);
    for (int32 I = 0; I < UE_ARRAY_COUNT(Samples); ++I)
    {
        // Use the world collision channel to get a blocking floor result.
        if (!World.LineTraceSingleByChannel(Contacts[I], Samples[I] + Up, Samples[I] - Up, ECC_Visibility, Query)
            || !Source.IsPlayableGround(Contacts[I])) return false;
    }
    FActorSpawnParameters Spawn;
    Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    auto* Probe = World.SpawnActor<AVPCharacter>(AVPCharacter::StaticClass(),
        Road.Centre.ImpactPoint + FVector(0., 0., 120.), FRotator::ZeroRotator, Spawn);
    if (!Probe) return false;

    auto* Movement = Probe->GetCharacterMovement();
    Movement->SetMovementMode(MOVE_Walking);
    const float BaseFriction = Movement->GroundFriction;
    const float BaseBraking = Movement->BrakingDecelerationWalking;
    const auto Measure = [&](const FHitResult& Contact, int32 Rate)
    {
        Movement->CurrentFloor.SetFromSweep(Contact, 0.f, Movement->IsWalkable(Contact));
        Probe->Tick(0.f);
        return VPMeasureBrakingDistance(*Movement, Rate);
    };
    bool bOrdered = true;
    for (const int32 Rate : {30, 60, 120})
    {
        const double Asphalt = Measure(Contacts[0], Rate);
        const double Shoulder = Measure(Contacts[1], Rate);
        const double Natural = Measure(Contacts[2], Rate);
        bOrdered &= Asphalt > 5. && Asphalt < Shoulder && Shoulder < Natural;
        if (Rate == 60)
        {
            Report.SetNumberField(TEXT("asphaltBrakeCmAt60Hz"), Asphalt);
            Report.SetNumberField(TEXT("shoulderBrakeCmAt60Hz"), Shoulder);
            Report.SetNumberField(TEXT("naturalBrakeCmAt60Hz"), Natural);
        }
    }
    Movement->SetMovementMode(MOVE_Falling);
    Probe->Tick(0.f);
    const bool bRestored = FMath::IsNearlyEqual(Movement->GroundFriction, BaseFriction)
        && FMath::IsNearlyEqual(Movement->BrakingDecelerationWalking, BaseBraking);
    Probe->Destroy();
    return bOrdered && bRestored;
}
#endif
}

AVPAdenStoryGameMode::AVPAdenStoryGameMode()
{
    DefaultPawnClass = AVPCharacter::StaticClass();
    PlayerControllerClass = AVPPlayerController::StaticClass();
    GameStateClass = AVPAdenStoryState::StaticClass();
    HUDClass = AVPHUD::StaticClass();
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bStartWithTickEnabled = true;
}

bool AVPAdenStoryGameMode::PrepareSource()
{
    if (bSourceChecked) return Source != nullptr;
    bSourceChecked = true;
    if (GetNetMode() != NM_Standalone) return false;
    for (TActorIterator<AVPAdenSourceWorld> It(GetWorld()); It; ++It)
    {
        if (Source)
        {
            Source = nullptr;
            UE_LOG(LogVPAdenStory, Error, TEXT("Duplicate Aden source actor"));
            return false;
        }
        Source = *It;
    }
    if (!Source || !Source->GetActorTransform().Equals(FTransform::Identity) || !Source->BuildSource())
    {
        Source = nullptr;
        UE_LOG(LogVPAdenStory, Error, TEXT("Aden story source is not playable"));
        return false;
    }
    if (IsAdenDiagnostic())
    {
        UGameplayStatics::DeleteGameInSlot(AdenSlot(), 0);
        UGameplayStatics::DeleteGameInSlot(FString(UVPAdenMapBookmarks::DiagnosticSlot) + TEXT("-a"), 0);
        UGameplayStatics::DeleteGameInSlot(FString(UVPAdenMapBookmarks::DiagnosticSlot) + TEXT("-b"), 0);
        UGameplayStatics::DeleteGameInSlot(FString(AdenSlot()) + TEXT("-backup"), 0);
    }
    const auto Saved = ReadCheckpoint();
    bOpeningActive = !Saved.IsSet();
    ApplyCheckpoint(Saved.Get(VPAdenCampaign::FCheckpoint{}));
    return true;
}

AActor* AVPAdenStoryGameMode::ChoosePlayerStart_Implementation(AController* Controller)
{
    if (!PrepareSource()) return nullptr;
    if (IsValid(PlayerStart)) return PlayerStart;
    const FTransform Spawn = RecoveryTransform(Progress);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    PlayerStart = GetWorld()->SpawnActor<APlayerStart>(APlayerStart::StaticClass(),
        Spawn.GetLocation(), Spawn.Rotator(), Params);
    return PlayerStart;
}

void AVPAdenStoryGameMode::StartPlay()
{
    PrepareSource();
    PublishScene();
    Super::StartPlay();
    if (Source && !bOpeningActive) ShowChapterCard(VPAdenCampaign::EChapterCard::Resumed);
    if (IsAdenDiagnostic())
    {
        FTimerHandle Timer;
        GetWorldTimerManager().SetTimer(Timer, this, &AVPAdenStoryGameMode::BeginDiagnostic, 1.f, false);
    }
}

FTransform AVPAdenStoryGameMode::RecoveryTransform(VPAdenCampaign::FProgress Saved) const
{
    const auto& Leg = Source->CampaignLeg(Saved);
    const bool bDone = Saved.Beat == VPAdenCampaign::Complete;
    const FVector Here = bDone ? Leg.Last() : Leg[0];
    const FVector Facing = bDone ? Leg.Last() - Leg[Leg.Num() - 2] : Leg[1] - Leg[0];
    return FTransform(FRotator(0., Facing.Rotation().Yaw, 0.), Here + FVector(0., 0., 102.));
}

bool AVPAdenStoryGameMode::ReturnToCheckpoint(AVPCharacter* Pawn)
{
    if (bOpeningActive || !Source || !Pawn || !Pawn->IsAlive() || GetNetMode() != NM_Standalone || !HasAuthority()) return false;
    bool bUsedBackup = false;
    const auto Saved = ReadCheckpoint(&bUsedBackup);
    if (!Saved.IsSet() || !RestorePosition(Pawn, Saved.GetValue().Progress)) return false;
    if (auto* View = GetWorld()->GetGameState<AVPAdenStoryState>()) View->RecentCalls.Reset();
    ApplyCheckpoint(Saved.GetValue());
    ShowChapterCard(VPAdenCampaign::EChapterCard::Resumed);
    if (bUsedBackup) SetDialogue(TEXT("백업 지점에서 계속합니다."));
    return true;
}

bool AVPAdenStoryGameMode::RestorePosition(AVPCharacter* Pawn, VPAdenCampaign::FProgress Beat) const
{
    const auto& Leg = Source->CampaignLeg(Beat);
    const bool bDone = Beat.Beat == VPAdenCampaign::Complete;
    const FVector Anchor = bDone ? Leg.Last() : Leg[0];
    const FVector Next = bDone ? Leg[Leg.Num() - 2] : Leg[1];
    const FVector Along = (Next - Anchor).GetSafeNormal2D();
    const double SegmentLength = FVector::Dist2D(Anchor, Next);
    const FRotator Facing = RecoveryTransform(Beat).Rotator();
    const auto* Capsule = Pawn->GetCapsuleComponent();
    auto* Movement = Pawn->GetCharacterMovement();
    const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    const float Radius = Capsule->GetScaledCapsuleRadius();
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, HalfHeight);
    // Use the capsule's movement collision semantics for props and terrain.
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPAdenRecovery), false, Pawn);
    const FCollisionResponseParams Responses(Capsule->GetCollisionResponseToChannels());
    double PreviousOffset = -1.;
    int32 GroundSamples = 0, WalkableSamples = 0, ClearSamples = 0;
    for (const double Requested : VPAdenCampaign::RecoveryOffsetsCm)
    {
        const double Offset = VPAdenCampaign::RecoveryOffset(Requested, SegmentLength);
        if (Offset <= PreviousOffset) break;
        PreviousOffset = Offset;
        const FVector Candidate = Anchor + Along * Offset;
        FVector Ground;
        FHitResult Hit;
        if (!Source->TraceAtlasGround({Candidate.X, Candidate.Y}, Ground, &Hit)) continue;
        ++GroundSamples;
        // A direct trace of the heightfield describes its slope without a world blocking-hit flag.
        const double FloorNormalZ = FMath::Abs(Hit.ImpactNormal.Z);
        if (FloorNormalZ <= 0. || FloorNormalZ < Movement->GetWalkableFloorZ()) continue;
        ++WalkableSamples;
        // A capsule's rounded foot touches a slope before the point below its centre.
        const double SlopeClearance = Radius * (1. / FloorNormalZ - 1.);
        const FVector Clear = Ground + FVector(0., 0., HalfHeight + SlopeClearance + 3.);
        if (GetWorld()->OverlapBlockingTestByChannel(Clear, FQuat::Identity, Capsule->GetCollisionObjectType(),
            Shape, Query, Responses)) continue;
        ++ClearSamples;
        if (!Pawn->TeleportTo(Clear, Facing, false, true)) continue;
        Pawn->ConsumeMovementInputVector();
        Movement->StopMovementImmediately();
        if (AController* Controller = Pawn->GetController()) Controller->SetControlRotation(Facing);
        return true;
    }
    if (IsAdenDiagnostic())
    {
        UE_LOG(LogVPAdenStory, Display, TEXT("Checkpoint footing at beat %d: %d ground, %d walkable, %d clear"),
            Beat.Beat, GroundSamples, WalkableSamples, ClearSamples);
    }
    return false;
}

FVector AVPAdenStoryGameMode::GetObjective() const
{
    return Source && Progress.Beat != VPAdenCampaign::Complete
        ? Source->CampaignLeg(Progress).Last() + FVector(0., 0., 130.) : FVector::ZeroVector;
}

bool AVPAdenStoryGameMode::CanReach(const AVPCharacter* Pawn) const
{
    return Source && Progress.Beat != VPAdenCampaign::Complete && AVPAdenStoryState::CanReach(Pawn, GetObjective());
}

VPAdenAtlas::FExtent AVPAdenStoryState::AtlasCrop(const FVector& Player, int32 Zoom, bool bRouteOverview) const
{
    using namespace VPAdenAtlas;
    if (!bRouteOverview || !HasAtlasRoute()) return Crop(Playable, {Player.X, Player.Y}, Zoom);
    FExtent Bounds{Player.X, Player.Y, Player.X, Player.Y};
    for (const FVector& Point : ActiveLeg) Bounds.Include({Point.X, Point.Y});
    if (bHasEscort) Bounds.Include({EscortPoint.X, EscortPoint.Y});
    Bounds.Include({Objective.X, Objective.Y});
    return FitRoute(Playable, Bounds, MaxZoomLevel);
}

VPAdenCampaign::EReach AVPAdenStoryState::InspectReach(const AVPCharacter* Pawn, const FVector& Point,
    bool bRequireFacing, const UPrimitiveComponent* OperatingBarrier)
{
    using namespace VPAdenCampaign;
    if (!IsValid(Pawn) || !Pawn->IsAlive() || !Pawn->GetWorld()) return EReach::Unavailable;
    const FVector Eye = Pawn->GetPawnViewLocation();
    const double Facing = FVector::DotProduct(Pawn->GetViewRotation().Vector(), (Point - Eye).GetSafeNormal());
    const auto Reach = ReachWithoutTrace(FVector::DistSquared2D(Pawn->GetActorLocation(), Point),
        Point.Z - Eye.Z, Facing, bRequireFacing);
    if (Reach != EReach::Ready) return Reach;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VPAdenStorySight), true, Pawn);
    if (OperatingBarrier) Query.AddIgnoredComponent(OperatingBarrier);
    return Pawn->GetWorld()->LineTraceTestByChannel(Eye, Point, ECC_Visibility, Query) ? EReach::Occluded : EReach::Ready;
}

bool AVPAdenStoryState::CanReach(const AVPCharacter* Pawn, const FVector& Point, bool bRequireFacing)
{
    return InspectReach(Pawn, Point, bRequireFacing) == VPAdenCampaign::EReach::Ready;
}

void AVPAdenStoryGameMode::TryInteraction(const AVPCharacter* Pawn, VPAdenCampaign::EInput Input)
{
    using namespace VPAdenCampaign;
    if (bOpeningActive || !HasAuthority() || !Source) return;
    const bool bReachable = CanReach(Pawn);
    if (!bReachable)
    {
        bChoosing = false;
        if (auto* View = GetWorld()->GetGameState<AVPAdenStoryState>()) View->bChoosing = false;
        return;
    }

    auto Next = Progress;
    if (Input != EInput::Interact)
    {
        if (Decide(Next, Input, bChoosing, bReachable)) EnterBeat(Next);
        return;
    }
    const auto Action = Mode(Progress.Beat);
    if (Action == EMode::Decide)
    {
        bChoosing = true;
        if (auto* View = GetWorld()->GetGameState<AVPAdenStoryState>()) View->bChoosing = true;
    }
    else if (Action == EMode::Operate && OperationStarted < 0. && !bResettingOperation)
    {
        OperationLastTick = OperationStarted = GetWorld()->GetTimeSeconds();
        OperationProgress = 0.;
        if (auto* View = GetWorld()->GetGameState<AVPAdenStoryState>()) View->bOperating = true;
    }
    else if (Action == EMode::Encounter && Contacts.Num() == EncounterSize(Progress)
        && FinishEncounter(Next, StandingContacts(), bReachable))
        EnterBeat(Next);
    else if (Interact(Next, bReachable, GetWorld()->GetTimeSeconds() < WindowEndsAt))
        EnterBeat(Next);
}

void AVPAdenStoryGameMode::EnterBeat(VPAdenCampaign::FProgress Next)
{
    const auto Card = VPAdenCampaign::ChapterTransition(Progress.Beat, Next.Beat);
    ApplyCheckpoint({Next, Next.Beat == VPAdenCampaign::ReachSignal ? VPAdenCampaign::SignalWindowMs : 0});
    ShowChapterCard(Card);
    PersistStoryCheckpoint();
}

void AVPAdenStoryGameMode::ApplyCheckpoint(VPAdenCampaign::FCheckpoint Checkpoint)
{
    using namespace VPAdenCampaign;
    if (IsValid(Escort.Get())) Escort->Destroy();
    Escort = nullptr;
    if (IsValid(FinalNeighbor.Get())) FinalNeighbor->Destroy();
    FinalNeighbor = nullptr;
    ClearContacts();
    Progress = Checkpoint.Progress;
    OperationStarted = -1.;
    OperationProgress = 0.;
    bChoosing = false;
    bSignalFading = Progress.Beat == ReachSignal && Checkpoint.WindowMs > 0 && Checkpoint.WindowMs <= SignalWarningMs;
    bEncounterResolvedCall = false;
    bMovingLinePlayed = bSignalFading || (Progress.Beat == ReachSignal && Checkpoint.WindowMs == 0);
    bSaveFailed = false;
    NextEscortAttempt = 0.;
    NextContactAttempt = 0.;
    WindowEndsAt = Checkpoint.WindowMs > 0 ? GetWorld()->GetTimeSeconds() + Checkpoint.WindowMs * .001 : -1.;
    SetDialogue(Progress.Beat == ReachSignal && Checkpoint.WindowMs == 0
        ? TEXT("현지: 불이 꺼졌습니다. 이 대위님, 기사에게 건널목은 닫혔다고 알려 주세요.")
        : bSignalFading ? SignalWarning() : Scene(Progress).Opening);
    bResettingOperation = !UpdateRescueProps(0.f);
    PublishScene();
}

void AVPAdenStoryGameMode::PublishScene()
{
    auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
    if (!View) return;
    View->bSourceReady = Source != nullptr;
    View->bOpeningActive = bOpeningActive;
    View->Source = Source.Get();
    View->Progress = Progress;
    View->bChoosing = false;
    View->bOperating = false;
    View->bOperationObstructed = bResettingOperation;
    View->bHasEscort = false;
    View->bEscortWaiting = false;
    View->bEscortArrived = false;
    View->bSaveFailed = bSaveFailed;
    View->ContactsRemaining = EncounterSize(Progress);
    View->bContactAiming = false;
    View->OperationFraction = 0.f;
    View->WindowSeconds = Progress.Beat == VPAdenCampaign::ReachSignal
        ? (CaptureCheckpoint().WindowMs + 999) / 1000 : -1;
    View->Dialogue = Dialogue;
    View->ActiveLeg.Reset();
    if (!Source) return;
    const bool bActive = !bOpeningActive && Progress.Beat != VPAdenCampaign::Complete;
    if (bActive) View->ActiveLeg = Source->CampaignLeg(Progress);
    View->Objective = GetObjective();
    const auto& Leg = Source->CampaignLeg(Progress);
    Source->ShowFieldStation(0, bActive, View->Objective, Leg.Last() - Leg[Leg.Num() - 2]);
}

void AVPAdenStoryGameMode::ShowChapterCard(VPAdenCampaign::EChapterCard Card)
{
    if (Card == VPAdenCampaign::EChapterCard::None || bOpeningActive) return;
    if (auto* View = GetWorld()->GetGameState<AVPAdenStoryState>())
    {
        View->ChapterCard = Card;
        View->ChapterCardBeat = Progress.Beat;
        View->ChapterCardEndsAt = GetWorld()->GetTimeSeconds() + 4.;
    }
}

void AVPAdenStoryGameMode::SetDialogue(const TCHAR* Line, double CueTime)
{
    Dialogue = Line;
    DialogueStarted = CueTime >= 0. ? CueTime : GetWorld()->GetTimeSeconds();
    DialogueUntil = DialogueStarted + FMath::Clamp(3. + Dialogue.Len() * .085, 5., 11.);
    if (auto* View = GetWorld()->GetGameState<AVPAdenStoryState>())
    {
        View->Dialogue = Dialogue;
        if (!bOpeningActive) View->RememberCall(Dialogue);
    }
}

void AVPAdenStoryState::RememberCall(const FString& Line)
{
    if (Line.IsEmpty() || (!RecentCalls.IsEmpty() && RecentCalls.Last() == Line)) return;
    if (RecentCalls.Num() == RecentCallLimit) RecentCalls.RemoveAt(0);
    RecentCalls.Add(Line);
}

bool AVPAdenStoryGameMode::UpdateRescueProps(float Fraction)
{
    if (!Source) return false;
    bool bActiveClear = true;
    bRescuePlacementPending = false;
    using namespace VPAdenCampaign;
    for (int32 Slot = 0; Slot < UE_ARRAY_COUNT(RescueBarrierBeats); ++Slot)
    {
        auto Pose = Progress;
        Pose.Beat = RescueBarrierBeats[Slot] + 1;
        const bool bVisible = Progress.Beat >= RescueBarrierBeats[Slot];
        const auto& Leg = Source->CampaignLeg(Pose);
        const bool bPlaced = Source->SetRescueBarrier(Slot, bVisible, Leg[0], Leg[1],
            Progress.Beat > RescueBarrierBeats[Slot] ? 1.f : Fraction);
        if (Progress.Beat == RescueBarrierBeats[Slot]) bActiveClear = bPlaced;
        else if (!bPlaced) bRescuePlacementPending = true;
    }
    auto Signal = Progress;
    Signal.Beat = ReachSignal;
    Source->SetCrossingLight(Source->CampaignLeg(Signal).Last(), WindowEndsAt >= 0., bSignalFading);
    return bActiveClear;
}

void AVPAdenStoryGameMode::EnsureEscort(AVPCharacter* Pawn)
{
    using namespace VPAdenCampaign;
    const double Now = GetWorld()->GetTimeSeconds();
    const bool bPair = Progress.Beat == LeadFinal;
    if (!BeginEscort(Progress) || Now < NextEscortAttempt
        || (IsValid(Escort.Get()) && (!bPair || IsValid(FinalNeighbor.Get())))) return;
    NextEscortAttempt = Now + 1.;
    const auto& Leg = Source->CampaignLeg(Progress);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector Direction = (Leg[1] - Leg[0]).GetSafeNormal2D();
    const auto Spawn = [&](const TArray<FVector>& Walk, float Pace, const FLinearColor& Jacket, bool bCarriesPack)
        -> AVPLastBroadcastEscort*
    {
        FVector Ground;
        if (!Source->TraceStoryGround(Walk[0], Ground)) return nullptr;
        auto* Person = GetWorld()->SpawnActor<AVPLastBroadcastEscort>(AVPLastBroadcastEscort::StaticClass(),
            Ground + FVector(0., 0., 100.), Direction.Rotation(), Params);
        if (Person) Person->FollowAden(Walk, Pawn, Source.Get(), Pace, Source->StationMaterial.Get(), Jacket, bCarriesPack);
        return Person;
    };
    if (!IsValid(Escort.Get()))
    {
        const bool bCarriesPack = Progress.Beat == LeadPassenger && Progress.Route == Clinic;
        const bool bSlower = Progress.Beat == LeadDogyeom;
        const FLinearColor Jacket = bCarriesPack ? FLinearColor(.14f, .26f, .35f)
            : bSlower ? FLinearColor(.44f, .41f, .28f) : FLinearColor(.25f, .44f, .41f);
        if (bPair)
        {
            TArray<FVector> Front = Leg;
            Front[0] += Direction * 140.;
            Escort = Spawn(Front, 245.f, Jacket, false);
        }
        else Escort = Spawn(Leg, bSlower ? 230.f : 310.f, Jacket, bCarriesPack);
    }
    if (bPair && !IsValid(FinalNeighbor.Get()))
        FinalNeighbor = Spawn(Leg, 230.f, FLinearColor(.49f, .36f, .20f), false);
    if (IsValid(FinalNeighbor.Get()) && IsValid(Escort.Get()))
    {
        Escort->Capsule->IgnoreActorWhenMoving(FinalNeighbor.Get(), true);
        FinalNeighbor->Capsule->IgnoreActorWhenMoving(Escort.Get(), true);
    }
}

int32 AVPAdenStoryGameMode::StandingContacts() const
{
    int32 Count = 0;
    for (const auto& Contact : Contacts)
        if (IsValid(Contact.Get()) && Contact->IsStanding()) ++Count;
    return Count;
}

bool AVPAdenStoryGameMode::CanFireInEncounter(const AVPCharacter* Pawn) const
{
    const auto* Desktop = GetWorld()->GetFirstPlayerController();
    return !bOpeningActive && Desktop && Pawn == Desktop->GetPawn() && StandingContacts() > 0;
}

void AVPAdenStoryGameMode::ClearContacts()
{
    for (auto& Contact : Contacts)
        if (IsValid(Contact.Get())) Contact->Destroy();
    Contacts.Reset();
}

void AVPAdenStoryGameMode::PrepareEncounter(AVPCharacter* Pawn, double Now)
{
    using namespace VPAdenCampaign;
    const int32 Count = EncounterSize(Progress);
    if (Count == 0 || !Contacts.IsEmpty() || Now < NextContactAttempt) return;
    NextContactAttempt = Now + 1.;
    const auto& Leg = Source->CampaignLeg(Progress);
    const FVector Heading = (Leg.Last() - Leg[Leg.Num() - 2]).GetSafeNormal2D();
    const FVector Across(-Heading.Y, Heading.X, 0.);
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    for (int32 Index = 0; Index < Count; ++Index)
    {
        FVector Ground;
        // The sourced route has 78 cm of footprint clearance along this centreline.
        const double Lateral = Count == 2 ? (Index == 0 ? -38. : 38.) : 0.;
        const FVector Stand = Leg.Last() - Heading * (900. - Index * 550.) + Across * Lateral;
        if (!Source->TraceStoryGround(Stand, Ground))
        {
            ClearContacts();
            return;
        }
        auto* Contact = GetWorld()->SpawnActor<AVPAdenContact>(AVPAdenContact::StaticClass(),
            Ground + FVector(0., 0., 90.), (-Heading).Rotation(), Params);
        if (!IsValid(Contact))
        {
            ClearContacts();
            return;
        }
        Contact->SetClothing(Source->StationMaterial.Get());
        Contacts.Add(Contact);
    }
    Pawn->Health = 100.f;
    const bool bUsesAKM = UsesAKMAtEncounter(Progress);
    Pawn->SetWeaponLoadout(bUsesAKM ? EVPWeaponModel::AKM : EVPWeaponModel::M4A1, 18, bUsesAKM ? 9 : 12);
}

bool AVPAdenStoryGameMode::UpdateEncounter(AVPCharacter* Pawn, AVPAdenStoryState* View, double Now)
{
    using namespace VPAdenCampaign;
    PrepareEncounter(Pawn, Now);
    if (Contacts.IsEmpty()) return false;
    View->ContactsRemaining = StandingContacts();
    View->bContactAiming = false;
    if (View->ContactsRemaining == 0)
    {
        if (!bEncounterResolvedCall)
        {
            bEncounterResolvedCall = true;
            bMovingLinePlayed = true;
            SetDialogue(EncounterClearedCall(Progress));
        }
        return false;
    }
    for (const auto& Contact : Contacts)
    {
        if (!IsValid(Contact.Get())) continue;
        if (Contact->UpdateAim(Pawn, Now))
        {
            if (Pawn->Health <= ContactDamage && RestorePosition(Pawn, Progress))
            {
                ApplyCheckpoint(CaptureCheckpoint());
                SetDialogue(TEXT("도겸: 대위님, 후퇴 지점입니다. 이곳에서 다시 들어갑니다."));
                return true;
            }
            UGameplayStatics::ApplyDamage(Pawn, FMath::Clamp(Pawn->Health - 1.f, 0.f, ContactDamage), nullptr,
                Contact.Get(), nullptr);
        }
        View->bContactAiming |= Contact->IsAiming();
    }
    return false;
}

void AVPAdenStoryGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!Source) return;
    auto* Desktop = Cast<AVPPlayerController>(GetWorld()->GetFirstPlayerController());
    auto* Pawn = Desktop ? Cast<AVPCharacter>(Desktop->GetPawn()) : nullptr;
    if (!Pawn || !Pawn->IsAlive()) return;
    if (bOpeningActive) UpdateOpening(Desktop, Pawn, DeltaSeconds);
    else UpdateBeat(Pawn, GetWorld()->GetTimeSeconds());
}

void AVPAdenStoryGameMode::UpdateOpening(AVPPlayerController* Desktop, AVPCharacter* Pawn, float DeltaSeconds)
{
    if (!Opening)
    {
        auto* Camera = Pawn->BodyCamera.Get();
        const FRotator FirstLook = RecoveryTransform(Progress).Rotator();
        Opening = GetWorld()->SpawnActor<AVPAdenPrologue>();
        if (!Opening || !Camera || !Opening->Build(*Source.Get(), *Camera, FirstLook))
        {
            UE_LOG(LogVPAdenStory, Error, TEXT("Aden opening camera could not be prepared"));
            if (Opening) Opening->Destroy();
            Opening = nullptr;
            bOpeningActive = false;
            SetDialogue(VPAdenCampaign::Scene(Progress).Opening);
            PublishScene();
            ShowChapterCard(VPAdenCampaign::EChapterCard::Entered);
            return;
        }
        Desktop->SetIgnoreMoveInput(true);
        Desktop->SetIgnoreLookInput(true);
        Pawn->ReleaseDesktopActions();
        Desktop->SetViewTarget(Opening.Get());
        return;
    }

    OpeningTime = VPAdenPrologue::Advance(OpeningTime, DeltaSeconds);
    const auto Frame = VPAdenPrologue::At(OpeningTime);
    if (Frame.Shot == VPAdenPrologue::Count)
    {
        FinishOpening(Desktop, Pawn);
        return;
    }
    Opening->Present(Frame, true);
    if (auto* View = GetWorld()->GetGameState<AVPAdenStoryState>()) View->OpeningFrame = Frame;
}

void AVPAdenStoryGameMode::FinishOpening(AVPPlayerController* Desktop, AVPCharacter* Pawn)
{
    Desktop->SetControlRotation(RecoveryTransform(Progress).Rotator());
    Desktop->SetViewTarget(Pawn);
    Desktop->SetIgnoreMoveInput(false);
    Desktop->SetIgnoreLookInput(false);
    Opening->StopAudio();
    Opening->Destroy();
    Opening = nullptr;
    bOpeningActive = false;
    SetDialogue(VPAdenCampaign::Scene(Progress).Opening);
    PublishScene();
    ShowChapterCard(VPAdenCampaign::EChapterCard::Entered);
    PersistStoryCheckpoint();
}

void AVPAdenStoryGameMode::UpdateBeat(AVPCharacter* Pawn, double Now)
{
    using namespace VPAdenCampaign;
    auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
    if (!View) return;
    if (bChoosing && !CanReach(Pawn)) View->bChoosing = bChoosing = false;
    if (Mode(Progress.Beat) == EMode::Encounter && UpdateEncounter(Pawn, View, Now)) return;
    if (Mode(Progress.Beat) == EMode::Handoff)
    {
        auto Next = Progress;
        const FVector Point = GetObjective();
        const bool bAtMeetingPoint = FVector::DistSquared(Pawn->GetActorLocation(), Point) <= FMath::Square(ReachCm)
            && AVPAdenStoryState::CanReach(Pawn, Point, false);
        if (FinishHandoff(Next, bAtMeetingPoint))
        {
            EnterBeat(Next);
            return;
        }
    }
    if (bResettingOperation)
    {
        bResettingOperation = !UpdateRescueProps(0.f);
        View->bOperationObstructed = bResettingOperation;
        if (!bResettingOperation) View->OperationFraction = 0.f;
    }
    else if (bRescuePlacementPending && OperationStarted < 0.)
        UpdateRescueProps(0.f);
    if (OperationStarted >= 0.)
    {
        // The moving panel can cross the sightline to its own control point.
        const auto* OperatingBarrier = Source->GetRescueBarrier(RescueBarrierSlot(Progress.Beat));
        if (AVPAdenStoryState::InspectReach(Pawn, GetObjective(), true, OperatingBarrier) != EReach::Ready)
        {
            OperationStarted = -1.;
            View->bOperating = false;
            bResettingOperation = !UpdateRescueProps(0.f);
            View->bOperationObstructed = bResettingOperation;
            if (!bResettingOperation) View->OperationFraction = 0.f;
            SetDialogue(Progress.Beat == RestorePower
                ? TEXT("수혁: 잠깐. 전원 장치를 다시 확인하겠습니다.")
                : TEXT("수혁: 잠깐. 다시 잡고 올리겠습니다."));
        }
        else
        {
            const double Duration = OperationSeconds(Progress.Beat);
            const double Requested = AdvanceOperation(OperationProgress, Now - OperationLastTick, Duration);
            OperationLastTick = Now;
            const float Fraction = float(Requested / Duration);
            View->bOperationObstructed = !UpdateRescueProps(Fraction);
            if (!View->bOperationObstructed)
            {
                OperationProgress = Requested;
                View->OperationFraction = Fraction;
                auto Next = Progress;
                if (FinishOperation(Next, OperationProgress, true))
                {
                    EnterBeat(Next);
                    return;
                }
            }
        }
    }

    if (Progress.Beat == ReachSignal)
    {
        if (WindowEndsAt >= 0. && Now >= WindowEndsAt)
        {
            WindowEndsAt = -1.;
            bMovingLinePlayed = true;
            UpdateRescueProps(0.f);
            SetDialogue(TEXT("현지: 불이 꺼졌습니다. 이 대위님, 기사에게 알려 주세요. 살마 씨가 골목 쪽에 있습니다."), Now);
            PersistStoryCheckpoint();
        }
        else if (!bSignalFading && WindowEndsAt >= 0. && WindowEndsAt - Now <= SignalWarningMs * .001)
        {
            bSignalFading = true;
            bMovingLinePlayed = true;
            UpdateRescueProps(0.f);
            SetDialogue(SignalWarning(), Now);
        }
        View->WindowSeconds = (CaptureCheckpoint().WindowMs + 999) / 1000;
    }

    EnsureEscort(Pawn);
    if (IsValid(Escort.Get()))
    {
        const auto* Nearby = IsValid(FinalNeighbor.Get()) ? FinalNeighbor.Get() : Escort.Get();
        const bool bAllArrived = Escort->bAtGoal && (Progress.Beat != LeadFinal
            || (IsValid(FinalNeighbor.Get()) && FinalNeighbor->bAtGoal));
        View->bHasEscort = true;
        View->bEscortWaiting = Nearby->IsWaitingForAdenLeader() && !Nearby->bAtGoal;
        View->bEscortArrived = bAllArrived;
        View->EscortPoint = Nearby->GetActorLocation();
        const bool bClose = FVector::DistSquared2D(Pawn->GetActorLocation(), View->EscortPoint)
            <= FMath::Square(EscortArrivalCm);
        auto Next = Progress;
        if (FinishEscort(Next, bAllArrived, bClose))
        {
            EnterBeat(Next);
            return;
        }
    }

    const auto& Leg = Source->CampaignLeg(Progress);
    const auto* Moving = Scene(Progress).Moving;
    const bool bCueReady = MovingCueReady(Progress.Beat == Complete, Now - DialogueStarted,
        !Dialogue.IsEmpty() && Now < DialogueUntil, FVector::DistSquared2D(Pawn->GetActorLocation(), Leg[0]));
    if (!bMovingLinePlayed && *Moving && bCueReady)
    {
        bMovingLinePlayed = true;
        SetDialogue(Moving);
        return;
    }
    if (!Dialogue.IsEmpty() && Now >= DialogueUntil)
    {
        Dialogue.Reset();
        View->Dialogue.Reset();
    }
}

VPAdenCampaign::FCheckpoint AVPAdenStoryGameMode::CaptureCheckpoint() const
{
    using namespace VPAdenCampaign;
    const double Remaining = Progress.Beat == ReachSignal ? (WindowEndsAt - GetWorld()->GetTimeSeconds()) * 1000. : 0.;
    return {Progress, FMath::CeilToInt(float(FMath::Clamp(Remaining, 0., double(SignalWindowMs))))};
}

TOptional<VPAdenCampaign::FCheckpoint> AVPAdenStoryGameMode::ReadCheckpoint(bool* bUsedBackup) const
{
    if (bUsedBackup) *bUsedBackup = false;
    const FString Slot = AdenSlot();
    const auto Primary = ReadCheckpointSlot(Slot);
    if (Primary.IsSet() && Primary.GetValue().Progress.Beat != VPAdenCampaign::ReachSignal) return Primary;
    const auto Backup = ReadCheckpointSlot(Slot + TEXT("-backup"));
    if (Primary.IsSet() && (!Backup.IsSet()
        || VPAdenCampaign::RecoveryBackup(Primary.GetValue(), Backup.GetValue()) == Primary.GetValue())) return Primary;
    if (bUsedBackup) *bUsedBackup = Backup.IsSet();
    return Backup;
}

TOptional<VPAdenCampaign::FCheckpoint> AVPAdenStoryGameMode::ReadCheckpointSlot(const FString& Slot) const
{
    using namespace VPAdenCampaign;
    if (!Source || !UGameplayStatics::DoesSaveGameExist(Slot, 0)) return {};
    const auto* Saved = Cast<UVPAdenStoryCheckpoint>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
    if (!Saved || Saved->Revision != Source->Revision()) return {};
    if (Saved->Version == SaveVersion)
    {
        const FCheckpoint Candidate{{Saved->CampaignBeat, Saved->CampaignRoute, Saved->CampaignPassage, Saved->CampaignRelay},
            Saved->SignalMilliseconds};
        return ValidCheckpoint(Candidate) ? TOptional<FCheckpoint>(Candidate) : TOptional<FCheckpoint>();
    }
    FCheckpoint Migrated;
    if (Migrate(Saved->Version, {Saved->Confirmed, Saved->Notes},
        {Saved->DispatchPhase, Saved->DispatchRoute, Saved->DispatchDisposition, Saved->DispatchFollowup,
         Saved->DispatchReceipt, Saved->DispatchReply}, Migrated)) return Migrated;
    return {};
}

bool AVPAdenStoryGameMode::WriteCheckpointSlot(const FString& Slot, VPAdenCampaign::FCheckpoint Checkpoint) const
{
    if (!VPAdenCampaign::ValidCheckpoint(Checkpoint)) return false;
    auto* Saved = NewObject<UVPAdenStoryCheckpoint>();
    Saved->Revision = Source->Revision();
    Saved->Version = VPAdenCampaign::SaveVersion;
    Saved->CampaignBeat = Checkpoint.Progress.Beat;
    Saved->CampaignRoute = Checkpoint.Progress.Route;
    Saved->CampaignPassage = Checkpoint.Progress.Passage;
    Saved->CampaignRelay = Checkpoint.Progress.Relay;
    Saved->SignalMilliseconds = Checkpoint.WindowMs;
    if (!UGameplayStatics::SaveGameToSlot(Saved, Slot, 0)) return false;
    const auto Observed = ReadCheckpointSlot(Slot);
    return Observed.IsSet() && Observed.GetValue() == Checkpoint;
}

bool AVPAdenStoryGameMode::PersistStoryCheckpoint()
{
    if (bOpeningActive || !Source || GetNetMode() != NM_Standalone || !HasAuthority()) return false;
    const FString Slot = AdenSlot();
    const FString Backup = Slot + TEXT("-backup");
    const auto Primary = ReadCheckpointSlot(Slot);
    const auto Current = CaptureCheckpoint();
    const bool bUnchanged = Primary.IsSet() && Primary.GetValue() == Current;
    const bool bRotated = bUnchanged
        ? ReadCheckpointSlot(Backup).IsSet() || WriteCheckpointSlot(Backup, Current)
        : !Primary.IsSet() || WriteCheckpointSlot(Backup, VPAdenCampaign::RecoveryBackup(Primary.GetValue(), Current));
    const bool bSaved = bRotated && (bUnchanged || WriteCheckpointSlot(Slot, Current));
    bSaveFailed = !bSaved;
    if (auto* View = GetWorld()->GetGameState<AVPAdenStoryState>()) View->bSaveFailed = bSaveFailed;
    return bSaved;
}

void AVPAdenStoryGameMode::BeginDiagnostic()
{
#if !UE_BUILD_SHIPPING
    DiagnosticReport = MakeShared<FJsonObject>();
    DiagnosticReport->SetStringField(TEXT("schema"), TEXT("veilpoint-native-aden-visual-v2"));
    auto* Desktop = Cast<AVPPlayerController>(GetWorld()->GetFirstPlayerController());
    auto* Pawn = Desktop ? Cast<AVPCharacter>(Desktop->GetPawn()) : nullptr;
    if (Pawn && bOpeningActive)
    {
        if (!Opening) UpdateOpening(Desktop, Pawn, 0.f);
        DiagnosticCapture = VPCreateVisualSmokeCapture(Desktop);
        if (DiagnosticCapture && VerifyOpening(Desktop, Pawn))
        {
            Desktop->SetControlRotation(FRotator(-19., Desktop->GetControlRotation().Yaw, 0.));
            FTimerHandle Timer;
            GetWorldTimerManager().SetTimer(Timer, this, &AVPAdenStoryGameMode::RunDiagnostic, 8.f, false);
            return;
        }
    }
    UE_LOG(LogVPAdenStory, Error, TEXT("Aden opening failed camera, audio, or gameplay-handoff validation"));
    FinishDiagnostic(false);
#endif
}

bool AVPAdenStoryGameMode::VerifyOpening(AVPPlayerController* Desktop, AVPCharacter* Pawn)
{
#if !UE_BUILD_SHIPPING
    using namespace VPAdenPrologue;
    auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
    if (!View || !Opening || !Opening->HasAudio() || !View->bOpeningActive || Desktop->GetViewTarget() != Opening.Get()
        || !Desktop->IsMoveInputIgnored() || !Desktop->IsLookInputIgnored() || View->HasAtlasRoute()) return false;
    const FVector Start = Pawn->GetActorLocation();
    const int32 Ammo = Pawn->Charges;
    Desktop->CycleAdenAtlas();
    Pawn->RequestInteraction();
    Pawn->RequestPrimaryAction();
    if (Desktop->GetAdenAtlasPage() != 0 || Pawn->Charges != Ammo || Progress.Beat != VPAdenCampaign::Radio
        || PersistStoryCheckpoint() || ReturnToCheckpoint(Pawn) || ReadCheckpoint().IsSet()) return false;
    DiagnosticReport->SetBoolField(TEXT("openingInputLocked"), true);
    DiagnosticReport->SetBoolField(TEXT("openingAudioStaged"), true);

    struct FShotCapture { VPAdenPrologue::FFrame Frame; const TCHAR* Name; };
    constexpr FShotCapture ShotsToCapture[] = {
        {{OldPort, 4.}, TEXT("aden-opening-old-port")},
        {{Government, 7.}, TEXT("aden-opening-government-news")},
        {{Front, 7.}, TEXT("aden-opening-front-news")},
        {{Fighting, 9.}, TEXT("aden-opening-fighting")},
        {{Aftermath, 9.}, TEXT("aden-opening-aftermath")},
        {{Execution, 10.5}, TEXT("aden-opening-closed-door")},
        {{Hostages, 10.}, TEXT("aden-opening-hostages")},
        {{Council, 8.}, TEXT("aden-opening-council")},
        {{Corridor, 8.}, TEXT("aden-opening-corridor")},
        {{Briefing, 20.}, TEXT("aden-opening-briefing")},
        {{Embark, 9.}, TEXT("aden-opening-embark")},
        {{Cabin, 9.}, TEXT("aden-opening-first-person")},
        {{Deck, 6.}, TEXT("aden-opening-deck")},
        {{Approach, 9.}, TEXT("aden-opening-approach")},
        {{Landfall, 15.}, TEXT("aden-opening-landfall")},
        {{Quay, 10.}, TEXT("aden-opening-quay")},
        {{Street, 5.8}, TEXT("aden-opening-street")},
    };
    static_assert(UE_ARRAY_COUNT(ShotsToCapture) == Count);
    const FTransform Original = DiagnosticCapture->GetRelativeTransform();
    const auto Grade = DiagnosticCapture->PostProcessSettings;
    const float OriginalFov = DiagnosticCapture->FOVAngle;
    DiagnosticCapture->bCaptureEveryFrame = false;
    bool bCaptured = true;
    for (const auto& Sample : ShotsToCapture)
    {
        Opening->Present(Sample.Frame, false);
        View->OpeningFrame = Sample.Frame;
        DiagnosticCapture->SetWorldLocationAndRotation(Opening->GetActorLocation(), Opening->GetActorRotation());
        DiagnosticCapture->FOVAngle = Opening->GetCameraComponent()->FieldOfView;
        DiagnosticCapture->PostProcessSettings = Opening->GetCameraComponent()->PostProcessSettings;
        DiagnosticCapture->CaptureScene();
        bCaptured &= CaptureFrame(Desktop, Sample.Name);
    }
    DiagnosticCapture->PostProcessSettings = Grade;
    DiagnosticCapture->FOVAngle = OriginalFov;
    DiagnosticCapture->SetRelativeTransform(Original);
    DiagnosticCapture->bCaptureEveryFrame = true;
    if (!bCaptured) return false;
    DiagnosticReport->SetNumberField(TEXT("openingFrames"), UE_ARRAY_COUNT(ShotsToCapture));
    DiagnosticReport->SetNumberField(TEXT("openingSeconds"), Total);

    OpeningTime = Total - .16;
    UpdateOpening(Desktop, Pawn, .05f);
    if (!bOpeningActive || View->OpeningFrame.Shot != Street || !Desktop->IsMoveInputIgnored()
        || !Opening->GetActorLocation().Equals(Pawn->BodyCamera->GetComponentLocation(), 1.)) return false;
    UpdateOpening(Desktop, Pawn, .2f);
    const auto Saved = ReadCheckpoint();
    const bool bPassed = !bOpeningActive && !View->bOpeningActive && !Opening
        && Desktop->GetViewTarget() == Pawn && !Desktop->IsMoveInputIgnored() && !Desktop->IsLookInputIgnored()
        && Pawn->GetActorLocation().Equals(Start, 1.) && View->HasAtlasRoute() && !View->Dialogue.IsEmpty()
        && Saved.IsSet() && Saved.GetValue().Progress.Beat == VPAdenCampaign::Radio
        && View->ChapterCard == VPAdenCampaign::EChapterCard::Entered && View->ChapterCardBeat == VPAdenCampaign::Radio;
    DiagnosticReport->SetBoolField(TEXT("openingHandoffVerified"), bPassed);
    return bPassed;
#else
    return false;
#endif
}

bool AVPAdenStoryGameMode::SweepDiagnosticLeg(AVPCharacter* Pawn, const FVector& A, const FVector& B) const
{
    if (!Pawn || !Source) return false;
    const int32 Steps = FMath::CeilToInt(FVector::Dist2D(A, B) / 50.);
    for (int32 Step = 1; Step < Steps - 2; ++Step)
    {
        const FVector P = FMath::Lerp(A, B, double(Step) / Steps);
        FHitResult Ground;
        const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPAdenSmokeGround), true, Pawn);
        if (!GetWorld()->LineTraceSingleByChannel(Ground, P + FVector(0., 0., 400.),
                P - FVector(0., 0., 400.), ECC_Visibility, Query) || Ground.GetActor() != Source)
            return false;
        FHitResult Hit;
        const double Above = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 6.;
        const FVector Position = Ground.ImpactPoint + FVector(0., 0., Above);
        Pawn->SetActorLocation(Position, true, &Hit);
        if (Hit.bBlockingHit || !Pawn->GetActorLocation().Equals(Position, 1.))
            return false;
    }
    if (AController* Controller = Pawn->GetController())
        Controller->SetControlRotation(FRotator(0., (B - A).Rotation().Yaw, 0.));
    return true;
}

bool AVPAdenStoryGameMode::VerifyWestTerrain(AVPPlayerController* Desktop, AVPCharacter* Pawn)
{
    const FTransform Original = Pawn->GetActorTransform();
    const FRotator View = Desktop->GetControlRotation();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(VPAdenWestGround), true, Pawn);
    // This lowland transect begins inside the original footprint and crosses
    // two new render sectors. Every position uses the packaged world's collision.
    constexpr int32 Steps = 1024;
    const FVector Start(VPAdenAtlas::West.East + 1200., -83040., 0.);
    const FVector Up(0., 0., 60000.);
    double MaxRise = 0., PreviousHeight = 0.;
    int32 Checked = 0, CadenceSlopeSamples = 0;
    bool bGradeDirectionsVerified = true;
    for (int32 Step = 0; Step <= Steps; ++Step)
    {
        const FVector P = Start - FVector(Step * 100., 0., 0.);
        FHitResult Ground;
        if (!GetWorld()->LineTraceSingleByChannel(Ground, P + Up, P - Up, ECC_Visibility, Query)
            || !Source->IsPlayableGround(Ground) || !Pawn->GetCharacterMovement()->IsWalkable(Ground)) break;
        const FVector Normal = Ground.ImpactNormal;
        const float Westbound = VPFooting::AdenGradeScale(true, Normal.X, Normal.Y, Normal.Z, -1., 0.);
        const float Eastbound = VPFooting::AdenGradeScale(true, Normal.X, Normal.Y, Normal.Z, 1., 0.);
        bGradeDirectionsVerified &= Westbound >= .78f && Westbound <= 1.06f
            && Eastbound >= .78f && Eastbound <= 1.06f
            && (Westbound == 1.f) == (Eastbound == 1.f)
            && (Westbound == 1.f || ((Westbound < 1.f) != (Eastbound < 1.f)));
        const double PlaneRise = 100. * Normal.X / Normal.Z;
        if (FMath::Abs(PlaneRise) >= 4.)
        {
            const double OnPlane = VPFooting::GroundedTravelCm(-100., 0., PlaneRise, Normal.X, Normal.Y, Normal.Z);
            const double Adjusted = VPFooting::GroundedTravelCm(-100., 0., PlaneRise * 2., Normal.X, Normal.Y, Normal.Z);
            const double Opposite = VPFooting::GroundedTravelCm(-100., 0., -PlaneRise, Normal.X, Normal.Y, Normal.Z);
            if (OnPlane > 100. && FMath::IsNearlyEqual(OnPlane, Adjusted, .001) && Opposite == 100.) ++CadenceSlopeSamples;
        }
        const double Above = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 14.;
        const FVector Position = Ground.ImpactPoint + FVector(0., 0., Above);
        if (Step == 0)
        {
            if (!Pawn->TeleportTo(Position, FRotator::ZeroRotator)) break;
        }
        else
        {
            FHitResult Hit;
            Pawn->SetActorLocation(Position, true, &Hit);
            if (Hit.bBlockingHit || !Pawn->GetActorLocation().Equals(Position, 1.)) break;
            MaxRise = FMath::Max(MaxRise, FMath::Abs(Ground.ImpactPoint.Z - PreviousHeight));
        }
        PreviousHeight = Ground.ImpactPoint.Z;
        ++Checked;
    }
    const auto Capture = [&](const TCHAR* Name)
    {
        const auto Frame = VPReadVisualSmokeFrame(Desktop, DiagnosticCapture, Name);
        if (Frame) DiagnosticReport->SetObjectField(Name, Frame);
        return Frame.IsValid();
    };
    bool bRendered = false, bMapVerified = false;
    if (Checked == Steps + 1)
    {
        const FTransform Camera = DiagnosticCapture->GetRelativeTransform();
        DiagnosticCapture->bCaptureEveryFrame = false;
        DiagnosticCapture->SetWorldLocationAndRotation(
            Pawn->GetActorLocation() + FVector(-23500., -25500., 31500.), FRotator(-27., 49., 0.));
        DiagnosticCapture->CaptureScene();
        bRendered = Capture(TEXT("aden-west-terrain"));
        DiagnosticCapture->SetRelativeTransform(Camera);
        DiagnosticCapture->bCaptureEveryFrame = true;

        const int32 Zoom = Desktop->GetAdenAtlasZoom();
        Desktop->CycleAdenAtlas();
        for (int32 I = 0; I < Zoom; ++I) Desktop->ZoomAdenAtlasOut();
        const auto* State = GetWorld()->GetGameState<AVPAdenStoryState>();
        const FVector Position = Pawn->GetActorLocation();
        const auto Crop = State ? State->AtlasCrop(Position, Desktop->GetAdenAtlasZoom(), false) : VPAdenAtlas::Local;
        bMapVerified = Desktop->GetAdenAtlasPage() == 1 && Crop.West == VPAdenAtlas::West.West
            && Crop.Contains({Position.X, Position.Y})
            && Source->VisitAtlasLines(VPAdenAtlas::West, [](const FVPAdenAtlasLine&) {}) == 0
            && Capture(TEXT("aden-west-field-map"));
        for (int32 I = 0; I < Zoom; ++I) Desktop->ZoomAdenAtlasIn();
        Desktop->CycleAdenAtlas();
        Desktop->CycleAdenAtlas();
    }
    const bool bRestored = Pawn->TeleportTo(Original.GetLocation(), Original.Rotator());
    Desktop->SetControlRotation(View);
    DiagnosticReport->SetNumberField(TEXT("westGroundSamples"), Checked);
    DiagnosticReport->SetNumberField(TEXT("westCapsuleSweepMetres"), FMath::Max(0, Checked - 1));
    DiagnosticReport->SetNumberField(TEXT("westMaxRiseCmPerMetre"), MaxRise);
    DiagnosticReport->SetBoolField(TEXT("westFieldMapVerified"), bMapVerified);
    DiagnosticReport->SetBoolField(TEXT("westGradeDirectionsVerified"), bGradeDirectionsVerified && Checked == Steps + 1);
    DiagnosticReport->SetNumberField(TEXT("groundedCadenceSlopeSamples"), CadenceSlopeSamples);
    return Checked == Steps + 1 && bRendered && bMapVerified && bRestored && bGradeDirectionsVerified;
}

bool AVPAdenStoryGameMode::VerifyCheckpointFooting(AVPPlayerController* Desktop, AVPCharacter* Pawn)
{
#if !UE_BUILD_SHIPPING
    const FTransform Original = Pawn->GetActorTransform();
    const FRotator OriginalView = Desktop->GetControlRotation();
    const bool bInitialFooting = RestorePosition(Pawn, Progress);
    DiagnosticReport->SetBoolField(TEXT("checkpointInitialFootingVerified"), bInitialFooting);
    if (!bInitialFooting) return false;
    const FVector Anchor = Pawn->GetActorLocation();
    auto* Fixture = NewObject<UBoxComponent>(Source.Get());
    Source->AddInstanceComponent(Fixture);
    Fixture->SetupAttachment(Source->GetRootComponent());
    Fixture->SetMobility(EComponentMobility::Movable);
    Fixture->SetBoxExtent(FVector(28., 28., 52.));
    Fixture->SetCollisionProfileName(TEXT("BlockAllDynamic"));
    Fixture->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Fixture->SetRelativeLocation(Anchor);
    Fixture->RegisterComponent();
    const bool bRestoredBesideBlock = RestorePosition(Pawn, Progress);
    const FVector Recovered = Pawn->GetActorLocation();
    Fixture->DestroyComponent();

    const auto& Leg = Source->CampaignLeg(Progress);
    const FVector Along = (Leg[1] - Leg[0]).GetSafeNormal2D();
    const FVector Delta = Recovered - Anchor;
    const double DistanceAlong = FVector::DotProduct(Delta, Along);
    const bool bOnLeg = FMath::Abs(FVector::DotProduct(Delta, FVector(-Along.Y, Along.X, 0.))) < .05;
    const FVector Eye = Pawn->GetPawnViewLocation();
    const FVector HeightTest(0., 0., 350.);
    const auto Above = AVPAdenStoryState::InspectReach(Pawn, Eye + HeightTest, false);
    const auto Below = AVPAdenStoryState::InspectReach(Pawn, Eye - HeightTest, false);
    const bool bSeparateLevel = Above == VPAdenCampaign::EReach::DifferentLevel
        && Below == VPAdenCampaign::EReach::DifferentLevel;
    const bool bRestored = Pawn->TeleportTo(Original.GetLocation(), Original.Rotator(), false, true);
    Desktop->SetControlRotation(OriginalView);
    DiagnosticReport->SetBoolField(TEXT("checkpointRestoredBesideBlock"), bRestoredBesideBlock);
    DiagnosticReport->SetBoolField(TEXT("checkpointFallbackStayedOnLeg"), bOnLeg);
    DiagnosticReport->SetNumberField(TEXT("checkpointFallbackCentimetres"), DistanceAlong);
    DiagnosticReport->SetBoolField(TEXT("checkpointRejectsOtherLevel"), bSeparateLevel);
    DiagnosticReport->SetBoolField(TEXT("checkpointDiagnosticPoseRestored"), bRestored);
    return bRestoredBesideBlock && bOnLeg && DistanceAlong > 0. && DistanceAlong <= 300.05
        && bSeparateLevel && bRestored;
#else
    return false;
#endif
}

void AVPAdenStoryGameMode::RunDiagnostic()
{
#if !UE_BUILD_SHIPPING
    using namespace VPAdenCampaign;
    auto* Desktop = Cast<AVPPlayerController>(GetWorld()->GetFirstPlayerController());
    auto* Pawn = Desktop ? Cast<AVPCharacter>(Desktop->GetPawn()) : nullptr;
    auto& Report = DiagnosticReport;
    const auto ReadFrame = [&](const TCHAR* Name) { return CaptureFrame(Desktop, Name); };
    const bool bKoreanFont = IFileManager::Get().FileExists(*DialogueFontPath());
    Report->SetBoolField(TEXT("koreanFontStaged"), bKoreanFont);
    const auto* AtlasState = GetWorld()->GetGameState<AVPAdenStoryState>();
    bool bPassed = Pawn && AtlasState && Source && Progress.Beat == Radio && DiagnosticCapture && bKoreanFont;
    if (bPassed)
    {
        bPassed = ReadFrame(TEXT("aden-world"));
        const auto Backdrop = Source->VerifyRegionalTiles();
        const int32 RoadTriangles = Source->RoadOverlayTriangles();
        const int32 FootprintTriangles = Source->FootprintOverlayTriangles();
        uint32 StreetClasses = 0;
        Source->VisitAtlasLines(VPAdenAtlas::Local, [&](const FVPAdenAtlasLine& Line)
        {
            if (Line.IsRoad()) StreetClasses |= 1u << static_cast<uint32>(Line.Highway);
        });
        const bool bRoadClasses = StreetClasses == 0xfeu;
        const bool bRecovery = VerifyCheckpointFooting(Desktop, Pawn);
        Report->SetBoolField(TEXT("sourcedRoadClassesVerified"), bRoadClasses);
        Report->SetBoolField(TEXT("safeCheckpointFootingVerified"), bRecovery);
        bPassed = bPassed && bRoadClasses && bRecovery;
        Report->SetNumberField(TEXT("regionalBackdropTriangles"), Backdrop.Triangles);
        Report->SetNumberField(TEXT("regionalRenderTiles"), Backdrop.Tiles);
        Report->SetNumberField(TEXT("regionalCoarsenedTiles"), Backdrop.CoarsenedTiles);
        Report->SetNumberField(TEXT("regionalSharedEdges"), Backdrop.SharedEdges);
        Report->SetNumberField(TEXT("regionalPlayableBorderVertices"), Backdrop.PlayableBorderVertices);
        Report->SetNumberField(TEXT("regionalGridFitErrorCm"), Backdrop.GridFitErrorCm);
        const auto Terrain = Source->VerifyTerrainSectors();
        const auto Road = Source->VerifyRoadSurface();
        bool bStepClips = true;
        bool bAsphaltStepClips = true;
        for (int32 I = 0; I < 3; ++I)
        {
            const auto* Soil = Source->GetStepSound(I);
            const auto* Stone = Source->GetStepSound(I, true);
            const auto* Asphalt = Source->GetAsphaltStepSound(I);
            bStepClips &= Soil && Stone && Soil != Stone
                && Stone->GetName() == FString::Printf(TEXT("SW_AdenStoneFoot%d"), I + 1);
            bAsphaltStepClips &= Asphalt && Asphalt != Soil && Asphalt != Stone
                && Asphalt->GetName() == FString::Printf(TEXT("SW_AdenAsphaltFoot%d"), I + 1);
        }
        Report->SetBoolField(TEXT("adenStoneStepClipsStaged"), bStepClips);
        Report->SetBoolField(TEXT("adenAsphaltStepClipsStaged"), bAsphaltStepClips);
        Report->SetBoolField(TEXT("roadCoverageTexturesVerified"), Road.bPackedTextures);
        Report->SetBoolField(TEXT("roadCoverageNaturalGroundVerified"), Road.bNaturalGroundOutside);
        Report->SetNumberField(TEXT("roadCoverageMips"), Road.CoverageMips);
        Report->SetNumberField(TEXT("roadMaterialSectors"), Road.MaterialSectors);
        Report->SetNumberField(TEXT("roadSurfaceSegments"), Road.Segments);
        Report->SetNumberField(TEXT("roadGroundedCentres"), Road.GroundedCentres);
        Report->SetNumberField(TEXT("roadShoulderGroups"), Road.ShoulderGroups);
        const bool bRoadBraking = VerifyRoadBraking(*GetWorld(), *Source, Road, *Report);
        Report->SetBoolField(TEXT("roadBrakingVerified"), bRoadBraking);
        bPassed = bPassed && Road.Segments >= 183 && Road.GroundedCentres == Road.Segments
            && Road.ShoulderGroups == 3 && Road.bPackedTextures && Road.CoverageMips > 1
            && Road.MaterialSectors > 0 && Road.MaterialSectors < 49
            && Road.bNaturalGroundOutside && bAsphaltStepClips && bRoadBraking && RoadTriangles == 0;
        Report->SetNumberField(TEXT("adenMinStoneStepWeight"), Terrain.MinStoneStepWeight);
        Report->SetNumberField(TEXT("adenMaxStoneStepWeight"), Terrain.MaxStoneStepWeight);
        Report->SetNumberField(TEXT("terrainRenderSectors"), Terrain.Sectors);
        Report->SetNumberField(TEXT("terrainRenderTriangles"), Terrain.Triangles);
        Report->SetNumberField(TEXT("terrainSharedEdges"), Terrain.SharedEdges);
        Report->SetNumberField(TEXT("terrainWestJoinEdges"), Terrain.WestJoinEdges);
        Report->SetNumberField(TEXT("terrainCollisionHits"), Terrain.CollisionHits);
        Report->SetNumberField(TEXT("terrainMetricUvSeams"), Terrain.DetailUvSeams);
        Report->SetNumberField(TEXT("terrainSurfaceUvSeams"), Terrain.SurfaceUvSeams);
        Report->SetNumberField(TEXT("terrainSoilVertices"), Terrain.SoilVertices);
        Report->SetNumberField(TEXT("terrainRockVertices"), Terrain.RockVertices);
        Report->SetNumberField(TEXT("terrainTransitionVertices"), Terrain.TransitionVertices);
        Report->SetNumberField(TEXT("terrainDetailFadeVertices"), Terrain.DetailFadeVertices);
        Report->SetBoolField(TEXT("terrainDetailAssetsStaged"), Source->GroundNormal && Source->GroundRoughness
            && Source->GroundColorVariation && Source->RockNormal && Source->RockRoughness && Source->RockColorVariation);
        Report->SetBoolField(TEXT("terrainMaterialSplitVerified"), Source->VerifyTerrainMaterials());
        const bool bFootprintFinish = Source->VerifyFootprintFinish();
        Report->SetBoolField(TEXT("footprintFinishVerified"), bFootprintFinish);
        bPassed = bPassed && bFootprintFinish;
        Report->SetBoolField(TEXT("propFinishesVerified"), Source->VerifyPropFinishes());
        Report->SetNumberField(TEXT("terrainMaxCollisionErrorCm"), Terrain.MaxCollisionError);
        Report->SetNumberField(TEXT("roadOverlayTriangles"), RoadTriangles);
        Report->SetNumberField(TEXT("roadJoinTriangles"), Source->RoadJoinTriangleCount());
        Report->SetNumberField(TEXT("footprintOverlayTriangles"), FootprintTriangles);
        Report->SetNumberField(TEXT("filledFootprints"), Source->FilledFootprints());
        Report->SetNumberField(TEXT("footprintFillTriangles"), Source->FootprintFillTriangles());
        Report->SetNumberField(TEXT("overlayMaxGapErrorCm"), Source->OverlayMaxGapError());
        Report->SetNumberField(TEXT("overlaySectors"), Source->PopulatedOverlaySectors());
        Report->SetNumberField(TEXT("largestOverlaySectorTriangles"), Source->LargestOverlaySectorTriangles());
        Report->SetNumberField(TEXT("blockerTriangles"), Source->FootprintBlockerTriangles());
        Report->SetNumberField(TEXT("blockerBaseGapErrorCm"), Source->BlockerBaseGapError());
        Report->SetNumberField(TEXT("blockerCollisionProbes"), Source->FootprintCollisionProbeCount());
        Report->SetNumberField(TEXT("blockerCollisionProbesPassed"), Source->VerifyFootprintCollision(Pawn));
        const auto Blockers = Source->VerifyFootprintSectors();
        Report->SetNumberField(TEXT("blockerSectors"), Blockers.Sectors);
        Report->SetNumberField(TEXT("blockerSectorTriangles"), Blockers.Triangles);
        Report->SetNumberField(TEXT("blockerLargestSector"), Blockers.LargestSector);
        Report->SetNumberField(TEXT("blockerSeams"), Blockers.Seams);
        Report->SetNumberField(TEXT("blockerSeamsPassed"), Blockers.SeamsPassed);
        if (bPassed && Backdrop.Triangles > 0 && FootprintTriangles > 0)
        {
            const FTransform Original = DiagnosticCapture->GetRelativeTransform();
            DiagnosticCapture->bCaptureEveryFrame = false;
            const FVector Street = Source->Station(2) - Source->Station(0);
            DiagnosticCapture->SetWorldLocationAndRotation(Source->Station(1) + FVector(0., 0., 9800.),
                FRotator(-70., Street.Rotation().Yaw, 0.));
            DiagnosticCapture->CaptureScene();
            bPassed = ReadFrame(TEXT("aden-sourced-street")) && bPassed;
            DiagnosticCapture->SetWorldLocationAndRotation(Source->Station(0) + FVector(0., 0., 185.),
                FRotator(-61., Street.Rotation().Yaw, 0.));
            DiagnosticCapture->CaptureScene();
            bPassed = ReadFrame(TEXT("aden-ground-detail")) && bPassed;
            DiagnosticCapture->SetWorldLocationAndRotation(Road.Shoulder.ImpactPoint - Road.Across * 132. + FVector(0., 0., 180.),
                FRotator(-54., Road.Across.Rotation().Yaw, 0.));
            DiagnosticCapture->CaptureScene();
            bPassed = ReadFrame(TEXT("aden-road-shoulder")) && bPassed;
            const auto& ActiveLeg = Source->CampaignLeg(Progress);
            const FVector StationFront = (ActiveLeg.Last() - ActiveLeg[ActiveLeg.Num() - 2]).GetSafeNormal2D();
            const FVector StationFace = AtlasState->Objective + FVector(0., 0., -9.);
            const FVector StationEye = StationFace - StationFront * 88. + FVector(0., 0., 14.);
            DiagnosticCapture->SetWorldLocationAndRotation(StationEye, (StationFace - StationEye).Rotation());
            DiagnosticCapture->CaptureScene();
            bPassed = ReadFrame(TEXT("aden-prop-finish")) && bPassed;
            if (Terrain.bHasRockSample)
            {
                DiagnosticCapture->SetWorldLocationAndRotation(Terrain.RockSample + FVector(0., 0., 350.),
                    FRotator(-86., 0., 0.));
                DiagnosticCapture->CaptureScene();
                bPassed = ReadFrame(TEXT("aden-rock-detail")) && bPassed;
            }
            else bPassed = false;
            DiagnosticCapture->SetWorldLocationAndRotation(Source->Station(0) + FVector(0., 0., 72000.),
                FRotator(-14., 180., 0.));
            DiagnosticCapture->CaptureScene();
            bPassed = ReadFrame(TEXT("aden-regional-terrain")) && bPassed;
            const auto Local = VPAdenAtlas::Local;
            DiagnosticCapture->SetWorldLocationAndRotation(FVector(Local.West + 30000.,
                (Local.North + Local.South) * .5, 101000.), FRotator(-28., 168., 0.));
            DiagnosticCapture->CaptureScene();
            bPassed = ReadFrame(TEXT("aden-regional-seam")) && bPassed;
            DiagnosticCapture->SetRelativeTransform(Original);
            DiagnosticCapture->bCaptureEveryFrame = true;
        }
        else
            bPassed = false;
        Desktop->CycleAdenAtlas();
        bPassed = bPassed && Desktop->GetAdenAtlasPage() == 1 && ReadFrame(TEXT("aden-field-map"));
        const FVector Foot = Pawn->GetActorLocation();
        using VPAdenAtlas::Playable;
        TOptional<VPAdenAtlas::FPoint> ContourFocus;
        bool bMajorLevels = true;
        const int32 MajorLines = Source->VisitAtlasContours(Playable, [&](const VPAdenContours::FLine& Line)
        {
            bMajorLevels &= Line.HeightCm % VPAdenContours::MajorIntervalCm == 0;
            if (!ContourFocus.IsSet())
                ContourFocus.Emplace(VPAdenAtlas::FPoint{(Line.A.X + Line.B.X) * .5, (Line.A.Y + Line.B.Y) * .5});
        });
        int32 DetailLines = 0, WestProbes = 0, EastProbes = 0;
        double HeightError = 0.;
        bool bClippedContours = true;
        constexpr double StripWidth = Playable.Width() / 4.;
        for (int32 Strip = 0; Strip < 4; ++Strip)
        {
            const VPAdenAtlas::FExtent Bounds{Playable.West + Strip * StripWidth, Playable.North,
                Playable.West + (Strip + 1) * StripWidth, Playable.South};
            constexpr double ClipEpsilon = .00001;
            const VPAdenAtlas::FExtent ClipBounds{Bounds.West - ClipEpsilon, Bounds.North - ClipEpsilon,
                Bounds.East + ClipEpsilon, Bounds.South + ClipEpsilon};
            DetailLines += Source->VisitAtlasContours(Bounds, [&](const VPAdenContours::FLine& Line)
            {
                bClippedContours &= ClipBounds.Contains(Line.A) && ClipBounds.Contains(Line.B);
                const VPAdenAtlas::FPoint Point{(Line.A.X + Line.B.X) * .5, (Line.A.Y + Line.B.Y) * .5};
                int32& Probes = Point.X < VPAdenAtlas::West.East ? WestProbes : EastProbes;
                if (Probes >= 8) return;
                FVector Ground;
                if (!Source->TraceAtlasGround(Point, Ground))
                {
                    bClippedContours = false;
                    return;
                }
                HeightError = FMath::Max(HeightError, FMath::Abs(Ground.Z - Line.HeightCm));
                ++Probes;
            });
        }
        const bool bContourGeometry = bMajorLevels && bClippedContours && MajorLines > 0 && DetailLines > MajorLines
            && WestProbes == 8 && EastProbes == 8 && HeightError <= 1.;
        const int32 DefaultZoom = Desktop->AdenAtlasZoom;
        Desktop->ToggleAdenAtlasContours();
        bool bContourFrame = false;
        if (bContourGeometry && ContourFocus.IsSet() && Desktop->AreAdenContoursVisible())
        {
            Desktop->AdenAtlasCentre.Emplace(ContourFocus->X, ContourFocus->Y);
            Desktop->AdenAtlasZoom = 4;
            bContourFrame = ReadFrame(TEXT("aden-field-contours"));
        }
        Desktop->ToggleAdenAtlasContours();
        Desktop->AdenAtlasZoom = DefaultZoom;
        Desktop->RecenterAdenAtlas();
        Report->SetBoolField(TEXT("atlasContoursVerified"), bContourGeometry && bContourFrame && !Desktop->AreAdenContoursVisible());
        Report->SetNumberField(TEXT("atlasContourMajorSegments"), MajorLines);
        Report->SetNumberField(TEXT("atlasContourDetailSegments"), DetailLines);
        Report->SetNumberField(TEXT("atlasContourWestProbes"), WestProbes);
        Report->SetNumberField(TEXT("atlasContourEastProbes"), EastProbes);
        Report->SetNumberField(TEXT("atlasContourMaxHeightErrorCm"), HeightError);
        bPassed = bPassed && bContourGeometry && bContourFrame && !Desktop->AreAdenContoursVisible();
        const auto BeforePan = Desktop->AdenFieldCrop(*AtlasState, Foot);
        const double Direction = VPAdenAtlas::Centre(BeforePan).X > VPAdenAtlas::Centre(VPAdenAtlas::Playable).X ? -1. : 1.;
        Desktop->PanAdenAtlas(Direction, 0.);
        const auto AfterPan = Desktop->AdenFieldCrop(*AtlasState, Foot);
        const bool bPan = (AfterPan.West - BeforePan.West) * Direction > 0.
            && AfterPan.Width() == BeforePan.Width() && Pawn->GetActorLocation().Equals(Foot);
        bPassed = bPassed && bPan && ReadFrame(TEXT("aden-field-pan"));
        Desktop->RecenterAdenAtlas();
        const auto Recentered = Desktop->AdenFieldCrop(*AtlasState, Foot);
        const bool bRecentered = Recentered.West == BeforePan.West && Recentered.North == BeforePan.North;
        Report->SetBoolField(TEXT("fieldPanRecenterVerified"), bPan && bRecentered);
        bPassed = bPassed && bRecentered;
        constexpr int32 Width = 1440, Height = 900;
        const FIntPoint Viewport(Width, Height);
        const auto Screen = VPAdenAtlas::ScreenMap(Recentered, Width, Height);
        const auto Grip = VPAdenAtlas::Centre(Screen.Map);
        const FVector2D DragStart(Grip.X, Grip.Y);
        const FVector2D DragEnd(Grip.X - Direction * Screen.Map.Width() / 8., Grip.Y);
        const auto PinBeforeDrag = Desktop->GetAdenPin();
        const bool bDrag = Desktop->DragAdenAtlasAtPixel(DragStart, Viewport, true)
            && Desktop->DragAdenAtlasAtPixel(DragEnd, Viewport, false);
        const auto AfterDrag = Desktop->AdenFieldCrop(*AtlasState, Foot);
        const bool bDragMoved = bDrag && AfterDrag.Width() == Recentered.Width()
            && FMath::IsNearlyEqual(AfterDrag.West - Recentered.West, Direction * Recentered.Width() / 8., .01)
            && Desktop->GetAdenPin() == PinBeforeDrag && Pawn->GetActorLocation().Equals(Foot);
        const bool bResizeEndsDrag = !Desktop->DragAdenAtlasAtPixel(DragEnd, {Width + 1, Height}, false)
            && !Desktop->DragAdenAtlasAtPixel(DragEnd, Viewport, false);
        const bool bMarginIgnored = !Desktop->DragAdenAtlasAtPixel({-1., -1.}, Viewport, true);
        Desktop->RecenterAdenAtlas();
        const bool bDragVerified = bDragMoved && bResizeEndsDrag && bMarginIgnored
            && Desktop->AdenFieldCrop(*AtlasState, Foot) == Recentered;
        Report->SetBoolField(TEXT("fieldPointerPanVerified"), bDragVerified);
        bPassed = bPassed && bDragVerified;
        Desktop->PlaceAdenPin();
        const auto Pin = Desktop->GetAdenPin();
        const auto PinCentre = VPAdenAtlas::Centre(Recentered);
        const bool bPinned = Pin.IsSet() && FMath::IsNearlyEqual(Pin.GetValue().X, PinCentre.X, .01)
            && FMath::IsNearlyEqual(Pin.GetValue().Y, PinCentre.Y, .01);
        bPassed = bPassed && bPinned && ReadFrame(TEXT("aden-field-pin"));
        const FVector2D Click(Screen.Map.West + Screen.Map.Width() * .68, Screen.Map.North + Screen.Map.Height() * .32);
        const bool bClicked = Desktop->PlaceAdenPinAtPixel(Click, Width, Height);
        const auto ClickPin = Desktop->GetAdenPin();
        const bool bExactClick = bClicked && ClickPin.IsSet()
            && FMath::IsNearlyEqual(ClickPin->X, Recentered.West + Recentered.Width() * .68, .01)
            && FMath::IsNearlyEqual(ClickPin->Y, Recentered.North + Recentered.Height() * .32, .01);
        const bool bOutsideIgnored = !Desktop->PlaceAdenPinAtPixel({-1., -1.}, Width, Height)
            && Desktop->GetAdenPin() == ClickPin;
        Report->SetBoolField(TEXT("fieldPointerPinVerified"), bExactClick && bOutsideIgnored);
        bPassed = bPassed && bExactClick && bOutsideIgnored;
        VPAdenAtlas::FPoint PointerWorld;
        FVector PointerGround;
        FHitResult PointerSurface;
        FVPAdenGroundReading Reading;
        const bool bGroundReading = VPAdenAtlas::PointAtPixel(Screen, Recentered, {Click.X, Click.Y}, PointerWorld)
            && Source->ReadAtlasGround(PointerWorld, Reading)
            && Source->TraceAtlasGround(PointerWorld, PointerGround, &PointerSurface)
            && ClickPin.IsSet() && FMath::IsNearlyEqual(Reading.ElevationMetres * 100., ClickPin->Z, .01)
            && FMath::IsNearlyEqual(FMath::Cos(FMath::DegreesToRadians(Reading.SlopeDegrees)), PointerSurface.ImpactNormal.Z, .0001)
            && !Source->ReadAtlasGround({Playable.West - 1., Playable.North - 1.}, Reading);
        Report->SetBoolField(TEXT("atlasGroundReadingVerified"), bGroundReading);
        bPassed = bPassed && bGroundReading;
        Desktop->CycleAdenPin();
        Desktop->PlaceAdenPin();
        Desktop->CycleAdenPin();
        const FVector2D ThirdClick(Screen.Map.West + Screen.Map.Width() * .22, Screen.Map.North + Screen.Map.Height() * .76);
        const bool bThirdPlaced = Desktop->PlaceAdenPinAtPixel(ThirdClick, Width, Height);
        const auto ThirdPin = Desktop->GetAdenPin();
        Desktop->LoadAdenPins();
        const bool bPinsReloaded = bThirdPlaced && ThirdPin.IsSet() && Desktop->GetSelectedAdenPin() == 2
            && Desktop->GetAdenPinAt(0) == ClickPin && Desktop->GetAdenPinAt(1) == Pin && Desktop->GetAdenPinAt(2) == ThirdPin;
        Desktop->ClearAdenPin();
        Desktop->LoadAdenPins();
        const bool bOnlySelectedCleared = !Desktop->GetAdenPinAt(2).IsSet()
            && Desktop->GetAdenPinAt(0) == ClickPin && Desktop->GetAdenPinAt(1) == Pin;
        const FString Latest = FString(UVPAdenMapBookmarks::DiagnosticSlot)
            + (Desktop->AdenPinGeneration % 2 == 0 ? TEXT("-a") : TEXT("-b"));
        auto* Mismatched = NewObject<UVPAdenMapBookmarks>();
        Mismatched->Generation = Desktop->AdenPinGeneration;
        Mismatched->SourceRevision = TEXT("different-map-source");
        const bool bDamaged = UGameplayStatics::SaveGameToSlot(Mismatched, Latest, 0);
        Desktop->LoadAdenPins();
        const bool bBackupRestored = bDamaged && Desktop->GetSelectedAdenPin() == 2 && Desktop->GetAdenPin() == ThirdPin;
        Desktop->ClearAdenPin();
        Desktop->CycleAdenPin();
        Report->SetBoolField(TEXT("persistentFieldPinsVerified"), bPinsReloaded && bOnlySelectedCleared && bBackupRestored);
        bPassed = bPassed && bPinsReloaded && bOnlySelectedCleared && bBackupRestored && Desktop->GetSelectedAdenPin() == 0;
        Desktop->ClearAdenPin();
        const bool bPinCleared = !Desktop->GetAdenPin().IsSet();
        Report->SetBoolField(TEXT("fieldPinVerified"), bPinned && bPinCleared);
        bPassed = bPassed && bPinCleared;
        Desktop->CycleAdenAtlas();
        bPassed = bPassed && Desktop->GetAdenAtlasPage() == 2 && ReadFrame(TEXT("aden-regional-map"));
        Desktop->CycleAdenAtlas();
        bPassed = bPassed && Desktop->GetAdenAtlasPage() == 0 && VerifyWestTerrain(Desktop, Pawn);
        const bool bFamilies = bPassed && VerifyCampaign(Desktop, Pawn, Families, true, RadioOnce);
        const bool bClinic = bFamilies && VerifyCampaign(Desktop, Pawn, Clinic, false, Runners);
        Report->SetBoolField(TEXT("familiesCrossingRadioEnding"), bFamilies);
        Report->SetBoolField(TEXT("clinicBackStreetRunnersEnding"), bClinic);
        const bool bSave = bClinic && VerifySavedCampaign(Pawn);
        Report->SetBoolField(TEXT("legacyAndBackupVerified"), bSave);
        bPassed = bClinic && bSave;
    }
    FinishDiagnostic(bPassed);
#endif
}

bool AVPAdenStoryGameMode::CaptureFrame(AVPPlayerController* Desktop, const TCHAR* Name)
{
#if !UE_BUILD_SHIPPING
    const auto Frame = VPReadVisualSmokeFrame(Desktop, DiagnosticCapture, Name);
    if (!Frame) return false;
    DiagnosticReport->SetObjectField(Name, Frame);
    return true;
#else
    return false;
#endif
}

bool AVPAdenStoryGameMode::VerifyAtlasRoute(AVPPlayerController* Desktop, const AVPCharacter* Pawn, const TCHAR* FrameName)
{
#if !UE_BUILD_SHIPPING
    using namespace VPAdenAtlas;
    const auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
    if (!View || !View->HasAtlasRoute() || Desktop->GetAdenAtlasPage() != 0) return false;
    Desktop->CycleAdenAtlas();
    const int32 ZoomBefore = Desktop->GetAdenAtlasZoom();
    for (int32 Zoom = ZoomBefore; Zoom < MaxZoomLevel; ++Zoom) Desktop->ZoomAdenAtlasIn();
    const FVector Player = Pawn->GetActorLocation();
    Desktop->ToggleAdenAtlasRouteOverview();
    const auto Crop = View->AtlasCrop(Player, MaxZoomLevel, Desktop->IsAdenAtlasRouteOverview());
    bool bPassed = Desktop->IsAdenAtlasRouteOverview() && Crop.Contains({Player.X, Player.Y})
        && Crop.Contains({View->Objective.X, View->Objective.Y});
    for (const FVector& Point : View->ActiveLeg) bPassed &= Crop.Contains({Point.X, Point.Y});
    bPassed = bPassed && CaptureFrame(Desktop, FrameName);
    Desktop->ToggleAdenAtlasRouteOverview();
    for (int32 Zoom = MaxZoomLevel; Zoom > ZoomBefore; --Zoom) Desktop->ZoomAdenAtlasOut();
    Desktop->CycleAdenAtlas();
    Desktop->CycleAdenAtlas();
    return bPassed && Desktop->GetAdenAtlasPage() == 0 && Desktop->GetAdenAtlasZoom() == ZoomBefore;
#else
    return false;
#endif
}

bool AVPAdenStoryGameMode::VerifyEscort(AVPCharacter* Pawn, const TArray<FVector>& Leg, double Now)
{
#if !UE_BUILD_SHIPPING
    using namespace VPAdenCampaign;
    EnsureEscort(Pawn);
    if (!Escort || Escort->bAtGoal) return false;
    if (Progress.Beat == LeadMara)
    {
        // A fast player can get more than 15 m ahead. The escort must wait.
        const FVector Initial = Escort->GetActorLocation();
        if (!SweepDiagnosticLeg(Pawn, Leg[0], Leg.Last()) || !Escort->IsWaitingForAdenLeader()) return false;
        Escort->Tick(.05f);
        if (!Escort->GetActorLocation().Equals(Initial, .01)) return false;
        const FTransform Place = RecoveryTransform(Progress);
        if (!Pawn->TeleportTo(Place.GetLocation(), Place.Rotator())) return false;
        DiagnosticReport->SetBoolField(TEXT("escortLeashVerified"), true);
    }
    for (int32 I = 1; I < Leg.Num(); ++I)
    {
        FVector From = Leg[I - 1];
        const FVector To = Leg[I];
        const int32 Chunks = FMath::Max(1, FMath::CeilToInt(float(FVector::Dist2D(From, To) / 600.)));
        for (int32 Part = 1; Part <= Chunks; ++Part)
        {
            const FVector Target = FMath::Lerp(Leg[I - 1], To, double(Part) / Chunks);
            if (!SweepDiagnosticLeg(Pawn, From, Target)) return false;
            From = Target;
            for (int32 TickIndex = 0; TickIndex < 66; ++TickIndex)
            {
                if (!Escort->bAtGoal) Escort->Tick(.05f);
                if (FinalNeighbor && !FinalNeighbor->bAtGoal) FinalNeighbor->Tick(.05f);
                if (Escort->bAtGoal && (!FinalNeighbor || FinalNeighbor->bAtGoal)) break;
            }
        }
    }
    if (!Escort->bAtGoal) return false;
    if (Progress.Beat == LeadFinal)
    {
        if (!FinalNeighbor || !FinalNeighbor->bAtGoal) return false;
        DiagnosticReport->SetBoolField(TEXT("finalPairVerified"), true);
    }
    UpdateBeat(Pawn, Now);
    return true;
#else
    return false;
#endif
}

bool AVPAdenStoryGameMode::VerifyEncounter(AVPPlayerController* Desktop, AVPCharacter* Pawn,
    const TArray<FVector>& Leg, double Now)
{
#if !UE_BUILD_SHIPPING
    using namespace VPAdenCampaign;
    auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
    if (!View) return false;
    const int32 Expected = EncounterSize(Progress);
    const FVector Start = Leg[Leg.Num() - 2];
    const FVector Near = Leg.Last() - (Leg.Last() - Start).GetSafeNormal2D() * 1400.;
    const auto Approach = [&]()
    {
        for (int32 I = 1; I < Leg.Num() - 1; ++I)
            if (!SweepDiagnosticLeg(Pawn, Leg[I - 1], Leg[I])) return false;
        return SweepDiagnosticLeg(Pawn, Start, Near);
    };
    PrepareEncounter(Pawn, Now);
    const bool bExpectedAKM = Progress.Beat == Pickup && Progress.Route == Clinic;
    if (StandingContacts() != Expected || !CanFireInEncounter(Pawn) || !Approach()
        || Pawn->GetWeaponModel() != (bExpectedAKM ? EVPWeaponModel::AKM : EVPWeaponModel::M4A1) || Pawn->Charges != 18
        || Pawn->MagazineRounds != (bExpectedAKM ? 9 : 12)) return false;
    if (Progress.Beat == Pickup)
    {
        if (bExpectedAKM && !DiagnosticReport->HasField(TEXT("campaignAKMVerified")))
        {
            if (!ReturnToCheckpoint(Pawn) || !Contacts.IsEmpty()) return false;
            PrepareEncounter(Pawn, Now);
            if (Pawn->GetWeaponModel() != EVPWeaponModel::AKM || Pawn->MagazineRounds != 9 || StandingContacts() != Expected || !Approach())
                return false;
            Pawn->UpdateWeaponView(0.f);
            if (!Pawn->HasWeaponView()) return false;
            Pawn->RequestReload();
            if (!Pawn->bReloading || !FMath::IsNearlyEqual(double(Pawn->ReloadSecondsRemaining()),
                VPWeaponRules::AKM.PartialReloadSeconds, .01)) return false;
            Pawn->ResetEncounterWeapon(18, 9);
        }
        DiagnosticReport->SetBoolField(bExpectedAKM ? TEXT("campaignAKMVerified")
            : TEXT("campaignM4A1Verified"), true);
    }

    if (!DiagnosticReport->HasField(TEXT("campaignLiveShotVerified")))
    {
        if (UpdateEncounter(Pawn, View, Now) || !View->bContactAiming
            || UpdateEncounter(Pawn, View, Now + 1.8) || Pawn->Health != 100.f - ContactDamage) return false;
        if (!ReturnToCheckpoint(Pawn) || !Contacts.IsEmpty()) return false;
        PrepareEncounter(Pawn, Now);
        if (Pawn->Health != 100.f || StandingContacts() != Expected || !Approach()) return false;
        Pawn->UpdateWeaponView(0.f);
        if (!Pawn->HasWeaponView()) return false;
        DiagnosticReport->SetBoolField(TEXT("campaignContactRetryVerified"), true);
        DiagnosticReport->SetBoolField(TEXT("firstPersonWeaponRigVerified"), true);

        const int32 Total = Pawn->Charges;
        const int32 Loaded = Pawn->MagazineRounds;
        const auto ReloadMatches = [&]()
        {
            const double Duration = VPWeaponRules::ReloadDuration(Pawn->GetWeaponProfile(), Pawn->MagazineRounds);
            Pawn->RequestReload();
            return Pawn->bReloading && FMath::IsNearlyEqual(double(Pawn->ReloadSecondsRemaining()), Duration, .01);
        };
        if (!ReloadMatches()) return false;
        Pawn->ResetEncounterWeapon(Total, 0);
        if (!ReloadMatches()) return false;
        Pawn->ResetEncounterWeapon(Total, Loaded);
        DiagnosticReport->SetBoolField(TEXT("partialAndEmptyReloadVerified"), true);

        auto* Contact = Contacts[0].Get();
        const FVector Target = Contact->GetActorLocation() + FVector(0., 0., 20.);
        const FVector Eye = Pawn->BodyCamera->GetComponentLocation();
        const FRotator Facing = (Target - Eye).Rotation();
        Pawn->EndSight();
        Desktop->SetControlRotation(Facing);
        Pawn->UpdateWeaponView(.1f);
        Pawn->UpdateWeaponView(.1f);
        Desktop->SetControlRotation(Facing + FRotator(0., 12., 0.));
        Pawn->UpdateWeaponView(.05f);
        const bool bTurnLag = Pawn->WeaponViewMotion.YawLag < -.5;
        Desktop->SetControlRotation(Facing);
        Pawn->BeginSight();
        Pawn->UpdateWeaponView(.1f);
        Pawn->UpdateWeaponView(.1f);
        const bool bSightRaised = FMath::IsNearlyEqual(Pawn->BodyCamera->FieldOfView, VPWeaponView::SightFov);
        const bool bSightSteady = FMath::IsNearlyZero(Pawn->WeaponViewRoot->GetRelativeRotation().Yaw);
        DiagnosticReport->SetBoolField(TEXT("firstPersonWeaponMotionVerified"), bTurnLag && bSightSteady);
        if (!bTurnLag || !bSightSteady) return false;
        auto* ClearanceFixture = NewObject<UBoxComponent>(Source.Get());
        Source->AddInstanceComponent(ClearanceFixture);
        ClearanceFixture->SetupAttachment(Source->GetRootComponent());
        ClearanceFixture->SetMobility(EComponentMobility::Movable);
        ClearanceFixture->SetBoxExtent(FVector(12., 12., 12.));
        ClearanceFixture->SetCollisionProfileName(TEXT("BlockAll"));
        ClearanceFixture->RegisterComponent();
        ClearanceFixture->SetWorldLocation(Eye + Facing.Vector() * 21.);
        Pawn->UpdateWeaponView(.1f);
        Pawn->UpdateWeaponView(.1f);
        const bool bRigLowered = Pawn->ObstructionBlend > .85
            && FMath::IsNearlyEqual(Pawn->BodyCamera->FieldOfView, VPWeaponView::HipFov);
        ClearanceFixture->DestroyComponent();
        Pawn->UpdateWeaponView(.1f);
        Pawn->UpdateWeaponView(.1f);
        const bool bClearanceRestored = Pawn->ObstructionBlend < .05
            && FMath::IsNearlyEqual(Pawn->BodyCamera->FieldOfView, VPWeaponView::SightFov);
        DiagnosticReport->SetBoolField(TEXT("weaponPhysicalClearanceVerified"), bRigLowered && bClearanceRestored);
        if (!bRigLowered || !bClearanceRestored) return false;
        Pawn->EndSight();
        Pawn->UpdateWeaponView(.1f);
        Pawn->UpdateWeaponView(.1f);
        const bool bSightRestored = FMath::IsNearlyEqual(Pawn->BodyCamera->FieldOfView, VPWeaponView::HipFov);
        DiagnosticReport->SetBoolField(TEXT("firstPersonSightVerified"), bSightRaised && bSightRestored);
        if (!bSightRaised || !bSightRestored) return false;

        auto* Movement = Pawn->GetCharacterMovement();
        const FVector SavedVelocity = Movement->Velocity;
        const EMovementMode SavedMode = Movement->MovementMode;
        const uint8 SavedCustomMode = Movement->CustomMovementMode;
        Movement->SetMovementMode(MOVE_Walking);
        Movement->Velocity = FVector::ZeroVector;
        Pawn->WeaponViewTranslationLag = {};
        Pawn->UpdateWeaponView(.05f);
        const double RestX = Pawn->WeaponViewRoot->GetRelativeLocation().X;
        Movement->Velocity = FRotator(0., Facing.Yaw, 0.).Vector() * 150.;
        Pawn->UpdateWeaponView(.05f);
        const double StartX = Pawn->WeaponViewRoot->GetRelativeLocation().X;
        Movement->Velocity = FVector::ZeroVector;
        Pawn->UpdateWeaponView(.05f);
        const double StopX = Pawn->WeaponViewRoot->GetRelativeLocation().X;
        Movement->SetMovementMode(SavedMode, SavedCustomMode);
        Movement->Velocity = SavedVelocity;
        Pawn->WeaponViewTranslationLag = {};
        const bool bInertiaVerified = StartX < RestX - .8 && StopX > RestX + .3;
        DiagnosticReport->SetBoolField(TEXT("firstPersonTranslationLagVerified"), bInertiaVerified);
        DiagnosticReport->SetNumberField(TEXT("firstPersonStartOffsetCm"), StartX - RestX);
        DiagnosticReport->SetNumberField(TEXT("firstPersonStopOffsetCm"), StopX - RestX);
        if (!bInertiaVerified) return false;

        Pawn->PresentedWeapon.Reset();
        Pawn->UpdateWeaponView(0.f);
        const double EquipStartZ = Pawn->WeaponViewRoot->GetRelativeLocation().Z;
        const bool bEquipStarted = Pawn->EquipProgress == 0.;
        Pawn->UpdateWeaponView(.1f);
        Pawn->UpdateWeaponView(.1f);
        const bool bEquipVerified = bEquipStarted && Pawn->EquipProgress == 1.
            && Pawn->WeaponViewRoot->GetRelativeLocation().Z > EquipStartZ + 8.;
        DiagnosticReport->SetBoolField(TEXT("firstPersonEquipVerified"), bEquipVerified);
        if (!bEquipVerified) return false;
        const FTransform Camera = DiagnosticCapture->GetRelativeTransform();
        DiagnosticCapture->SetWorldLocationAndRotation(Eye, Facing);
        DiagnosticCapture->CaptureScene();
        const bool bCaptured = CaptureFrame(Desktop, TEXT("aden-campaign-contact"));
        DiagnosticCapture->SetRelativeTransform(Camera);
        if (!bCaptured) return false;
        Pawn->RequestPrimaryAction();
        float CueOpacity = 0.f;
        if (Pawn->MagazineRounds != Loaded - 1 || Pawn->WeaponHeatRatio() < Pawn->GetWeaponProfile().HeatPerShot * .99f
            || Pawn->GetShotCue(CueOpacity) != EVPShotCue::Target || CueOpacity <= 0.f
            || Pawn->IsWeaponCooling() || !Contact->IsStanding()
            || UGameplayStatics::ApplyDamage(Contact, 45.f, Desktop, Pawn, nullptr) != 45.f
            || Contact->IsStanding()) return false;
        DiagnosticCapture->SetWorldLocationAndRotation(Eye, Facing);
        DiagnosticCapture->CaptureScene();
        const bool bShotCaptured = CaptureFrame(Desktop, TEXT("aden-campaign-shot-feedback"));
        DiagnosticCapture->SetRelativeTransform(Camera);
        if (!bShotCaptured) return false;
        DiagnosticReport->SetBoolField(TEXT("weaponShotHeatVerified"), true);
        DiagnosticReport->SetBoolField(TEXT("acceptedShotFeedbackVerified"), true);
        DiagnosticReport->SetBoolField(TEXT("campaignLiveShotVerified"), true);
    }

    for (const auto& Contact : Contacts)
        if (Contact->IsStanding()) UGameplayStatics::ApplyDamage(Contact.Get(), 90.f, Desktop, Pawn, nullptr);
    if (CanFireInEncounter(Pawn) || UpdateEncounter(Pawn, View, Now)
        || !bEncounterResolvedCall || Dialogue != EncounterClearedCall(Progress)) return false;
    const double ClearCallAt = DialogueStarted;
    if (UpdateEncounter(Pawn, View, Now) || DialogueStarted != ClearCallAt
        || !SweepDiagnosticLeg(Pawn, Near, Leg.Last())) return false;
    DiagnosticReport->SetBoolField(TEXT("encounterResolutionCallVerified"), true);
    if (Progress.Beat == SecureLane)
        DiagnosticReport->SetNumberField(Progress.Relay == RadioOnce ? TEXT("radioRelayContacts") : TEXT("runnerRelayContacts"),
            Expected);
    Pawn->RequestInteraction();
    return true;
#else
    return false;
#endif
}

bool AVPAdenStoryGameMode::VerifyCampaign(AVPPlayerController* Desktop, AVPCharacter* Pawn,
    int32 Route, bool bOnTime, int32 Relay)
{
#if !UE_BUILD_SHIPPING
    using namespace VPAdenCampaign;
    ApplyCheckpoint({});
    const FTransform Place = RecoveryTransform(Progress);
    if (!Pawn->TeleportTo(Place.GetLocation(), Place.Rotator())) return false;
    Desktop->SetControlRotation(Place.Rotator());
    Pawn->RequestInteraction();
    if (Progress.Beat != Radio) return false;
    int32 CompletedChapters = 0;
    int32 CompletedHandoffs = 0;
    int32 CompletedEscorts = 0;
    int32 CompletedEncounters = 0;
    for (int32 Beat = Radio; Beat < Complete; ++Beat)
    {
        if (Progress.Beat != Beat) return false;
        const auto& Leg = Source->CampaignLeg(Progress);
        const auto Action = Mode(Beat);
        const double Now = GetWorld()->GetTimeSeconds();
        const bool bCapture = Route == Families;
        if (Action == EMode::Escort)
        {
            if (Beat == LeadMara && bCapture)
            {
                EnsureEscort(Pawn);
                if (!Escort || !CaptureFrame(Desktop, TEXT("aden-campaign-escort"))) return false;
            }
            if (!VerifyEscort(Pawn, Leg, Now)) return false;
            ++CompletedEscorts;
        }
        else
        {
            if (Action == EMode::Handoff)
            {
                UpdateBeat(Pawn, Now);
                if (Progress.Beat != Beat || Escort || FinalNeighbor) return false;
            }
            if (Beat == OpenShelter && !VerifyAtlasRoute(Desktop, Pawn, bOnTime
                ? TEXT("aden-campaign-crossing-route") : TEXT("aden-campaign-back-street-route"))) return false;
            if (Beat == Pickup && Route == Clinic)
            {
                Desktop->CycleAdenAtlas();
                const int32 ZoomBefore = Desktop->GetAdenAtlasZoom();
                for (int32 Zoom = ZoomBefore; Zoom < VPAdenAtlas::MaxZoomLevel; ++Zoom) Desktop->ZoomAdenAtlasIn();
                const FVector Position = Pawn->GetActorLocation();
                const auto View = VPAdenAtlas::Crop(VPAdenAtlas::Playable, {Position.X, Position.Y}, Desktop->GetAdenAtlasZoom());
                int32 Roads = 0, Footprints = 0, Total = 0;
                bool bClipped = true;
                const int32 Candidates = Source->VisitAtlasLines(View, [&](const FVPAdenAtlasLine& Line)
                {
                    for (const auto Point : {Line.A, Line.B})
                    {
                        const auto UV = View.Normalized(Point);
                        bClipped &= UV.X >= -1.e-9 && UV.X <= 1. + 1.e-9 && UV.Y >= -1.e-9 && UV.Y <= 1. + 1.e-9;
                    }
                    if (Line.IsRoad()) ++Roads;
                    else ++Footprints;
                });
                Source->VisitAtlasLines(VPAdenAtlas::Local, [&](const FVPAdenAtlasLine&) { ++Total; });
                DiagnosticReport->SetNumberField(TEXT("atlasSourceLines"), Total);
                DiagnosticReport->SetNumberField(TEXT("atlasDetailCandidates"), Candidates);
                DiagnosticReport->SetNumberField(TEXT("atlasDetailRoadLines"), Roads);
                DiagnosticReport->SetNumberField(TEXT("atlasDetailFootprintLines"), Footprints);
                DiagnosticReport->SetBoolField(TEXT("atlasDetailClipped"), bClipped);
                if (!CaptureFrame(Desktop, TEXT("aden-zoomed-field-map"))) return false;
                for (int32 Zoom = VPAdenAtlas::MaxZoomLevel; Zoom > ZoomBefore; --Zoom) Desktop->ZoomAdenAtlasOut();
                Desktop->CycleAdenAtlas();
                Desktop->CycleAdenAtlas();
            }
            if (Action != EMode::Encounter)
            {
                for (int32 I = 1; I < Leg.Num(); ++I)
                    if (!SweepDiagnosticLeg(Pawn, Leg[I - 1], Leg[I])) return false;
            }

            if (Action == EMode::Encounter)
            {
                if (!VerifyEncounter(Desktop, Pawn, Leg, Now)) return false;
                ++CompletedEncounters;
            }
            else if (Action == EMode::Handoff)
            {
                Pawn->RequestInteraction();
                if (Progress.Beat != Beat) return false;
                const FRotator Facing = Desktop->GetControlRotation();
                Desktop->SetControlRotation(Facing + FRotator(0., 180., 0.));
                UpdateBeat(Pawn, Now);
                Desktop->SetControlRotation(Facing);
                ++CompletedHandoffs;
            }
            else if (Action == EMode::Decide)
            {
                const bool bFirst = Beat == Junction ? Route == Families : Relay == RadioOnce;
                const auto Pick = bFirst ? EInput::OptionOne : EInput::OptionTwo;
                TryInteraction(Pawn, Pick);
                if (Progress.Beat != Beat || bChoosing) return false;
                Pawn->RequestInteraction();
                if (!bChoosing) return false;
                if (bCapture && Beat == Junction && !CaptureFrame(Desktop, TEXT("aden-campaign-choice"))) return false;
                if (bCapture)
                {
                    const auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
                    const auto Before = CaptureCheckpoint();
                    Desktop->CycleAdenAtlas();
                    VPAdenCampaign::FProgress First, Second;
                    if (!View || !Desktop->PreviewAdenRoute(EInput::OptionOne)
                        || !Desktop->GetAdenRoutePreview(*View, First)
                        || !(CaptureCheckpoint() == Before)) return false;
                    if (Beat == Junction && !CaptureFrame(Desktop, TEXT("aden-route-preview-first"))) return false;
                    if (!Desktop->PreviewAdenRoute(EInput::OptionTwo)
                        || !Desktop->GetAdenRoutePreview(*View, Second) || !(CaptureCheckpoint() == Before)) return false;
                    const FVector FirstEnd = Source->CampaignLeg(First).Last(), SecondEnd = Source->CampaignLeg(Second).Last();
                    const auto Crop = Desktop->AdenFieldCrop(*View, Pawn->GetActorLocation());
                    if (FirstEnd.Equals(SecondEnd) || !Crop.Contains({SecondEnd.X, SecondEnd.Y})) return false;
                    if (Beat == Junction)
                    {
                        const auto& RouteLeg = Source->CampaignLeg(Second);
                        const auto AtStart = VPAdenDispatch::Guide(RouteLeg, RouteLeg[0]);
                        const auto AtEnd = VPAdenDispatch::Guide(RouteLeg, RouteLeg.Last());
                        const auto Away = VPAdenDispatch::Guide(RouteLeg, RouteLeg[0] + FVector(0., 60000., 0.));
                        if (AtStart.NeedsRejoin() || AtStart.RemainingCm <= 0. || AtEnd.RemainingCm > 1.e-3
                            || !Away.NeedsRejoin()) return false;
                        DiagnosticReport->SetBoolField(TEXT("fieldRouteDistanceVerified"), true);
                    }
                    if (Beat == Junction && !CaptureFrame(Desktop, TEXT("aden-route-preview-second"))) return false;
                    Desktop->CycleAdenAtlas();
                    Desktop->CycleAdenAtlas();
                    const auto Saved = ReadCheckpoint();
                    if (Desktop->GetAdenAtlasPage() != 0 || Desktop->GetAdenRoutePreview(*View, First)
                        || !Saved.IsSet() || !(Saved.GetValue() == Before) || !bChoosing) return false;
                    DiagnosticReport->SetBoolField(Beat == Junction
                        ? TEXT("routeChoicePreviewVerified") : TEXT("relayChoicePreviewVerified"), true);
                }
                TryInteraction(Pawn, Pick);
            }
            else if (Action == EMode::Operate)
            {
                if (Beat == Barrier)
                {
                    const FRotator Facing = Desktop->GetControlRotation();
                    auto Lead = Progress;
                    Lead.Beat = LeadMara;
                    const auto& LeadLeg = Source->CampaignLeg(Lead);
                    if (!Source->VerifyRescueBarrierClearance(LeadLeg[0], LeadLeg[1])) return false;
                    DiagnosticReport->SetBoolField(TEXT("rescueBarrierClearanceVerified"), true);
                    if (!Source->IsRescueBarrierBlocking(0)) return false;
                    Pawn->RequestInteraction();
                    if (OperationStarted < 0.) return false;
                    Desktop->SetControlRotation(Facing + FRotator(0., 180., 0.));
                    UpdateBeat(Pawn, OperationStarted + .3);
                    if (OperationStarted >= 0. || Progress.Beat != Beat || !Source->IsRescueBarrierBlocking(0)) return false;
                    Desktop->SetControlRotation(Facing);
                    DiagnosticReport->SetBoolField(TEXT("operationAbortVerified"), true);
                }
                Pawn->RequestInteraction();
                if (OperationStarted < 0.) return false;
                UpdateBeat(Pawn, OperationStarted + OperationSeconds(Beat) * .5);
                if (Progress.Beat != Beat) return false;
                if (bCapture && Beat == Barrier && !CaptureFrame(Desktop, TEXT("aden-campaign-shutter"))) return false;
                UpdateBeat(Pawn, OperationStarted + OperationSeconds(Beat) + .1);
                if (Beat == Barrier && Source->IsRescueBarrierBlocking(0)) return false;
            }
            else
            {
                if (Beat == ReachSignal)
                {
                    if (CaptureCheckpoint().WindowMs <= 0) return false;
                    if (bOnTime)
                    {
                        if (!CaptureFrame(Desktop, TEXT("aden-campaign-signal"))) return false;
                    }
                    else
                    {
                        UpdateBeat(Pawn, WindowEndsAt - 7.);
                        if (!bSignalFading || Dialogue != SignalWarning()) return false;
                        DiagnosticReport->SetBoolField(TEXT("campaignSignalWarningVerified"), true);
                        UpdateBeat(Pawn, WindowEndsAt + .1);
                        if (CaptureCheckpoint().WindowMs != 0) return false;
                        const auto Expired = ReadCheckpoint();
                        if (!Expired.IsSet() || Expired.GetValue().WindowMs != 0) return false;
                    }
                }
                Pawn->RequestInteraction();
            }
        }
        const auto Saved = ReadCheckpoint();
        if (Progress.Beat != Beat + 1 || !Saved.IsSet() || !(Saved.GetValue().Progress == Progress))
        {
            const auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
            UE_LOG(LogVPAdenStory, Error,
                TEXT("Campaign diagnostic did not complete beat %d: now %d, operation %.2fs, obstructed %d, saved %d"),
                Beat, Progress.Beat, OperationProgress, View && View->bOperationObstructed ? 1 : 0,
                Saved.IsSet() ? Saved.GetValue().Progress.Beat : INDEX_NONE);
            return false;
        }
        if (Beat == OpenRelay)
        {
            const int32 Slot = RescueBarrierSlot(Beat);
            if (!Source->GetRescueBarrier(Slot) || Source->IsRescueBarrierBlocking(Slot))
            {
                UE_LOG(LogVPAdenStory, Error, TEXT("Relay shutter is still blocking after checkpoint at beat %d"), Progress.Beat);
                return false;
            }
            const bool bRadio = Relay == RadioOnce;
            DiagnosticReport->SetBoolField(bRadio ? TEXT("radioRelayShutterVerified") : TEXT("runnerCourtyardShutterVerified"), true);
            UE_LOG(LogVPAdenStory, Display, TEXT("ADEN_RELAY_SHUTTER_PASSED: route=%s checkpoint=%d"),
                bRadio ? TEXT("radio") : TEXT("runners"), Saved.GetValue().Progress.Beat);
        }
        if (const auto Card = ChapterTransition(Beat, Progress.Beat); Card != EChapterCard::None)
        {
            const auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
            if (!View || View->ChapterCard != Card || View->ChapterCardBeat != Progress.Beat) return false;
            ++CompletedChapters;
        }
    }
    const FProgress End{Complete, Route, bOnTime ? Crossing : BackStreet, Relay};
    DiagnosticReport->SetNumberField(TEXT("campaignChapters"), CompletedChapters);
    DiagnosticReport->SetNumberField(TEXT("campaignHandoffs"), CompletedHandoffs);
    DiagnosticReport->SetNumberField(TEXT("campaignEscorts"), CompletedEscorts);
    DiagnosticReport->SetNumberField(TEXT("campaignEncounters"), CompletedEncounters);
    const TCHAR* Name = bOnTime ? TEXT("aden-campaign-ending-crossing") : TEXT("aden-campaign-ending-back-street");
    if (!(Progress == End) || CompletedChapters != 12 || CompletedHandoffs != 3 || CompletedEscorts != 4
        || CompletedEncounters != 3) return false;
    if (DialogueUntil > DialogueStarted + 3.)
    {
        UpdateBeat(Pawn, DialogueUntil - .1);
        if (bMovingLinePlayed) return false;
    }
    UpdateBeat(Pawn, FMath::Max(DialogueUntil, DialogueStarted + 7.) + .1);
    DiagnosticReport->SetBoolField(TEXT("subtitleWindowPreserved"), bMovingLinePlayed);
    if (bOnTime)
    {
        auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
        if (!View || View->RecentCalls.Num() != AVPAdenStoryState::RecentCallLimit
            || View->RecentCalls.Last() != Dialogue) return false;
        const int32 Count = View->RecentCalls.Num();
        View->RememberCall(Dialogue);
        if (View->RecentCalls.Num() != Count) return false;
        Desktop->ToggleAdenJournal();
        const bool bJournal = Desktop->IsAdenJournalOpen() && CaptureFrame(Desktop, TEXT("aden-campaign-journal"));
        Desktop->ToggleAdenJournal();
        if (!bJournal || Desktop->IsAdenJournalOpen()) return false;
        DiagnosticReport->SetBoolField(TEXT("callJournalVerified"), true);
    }
    return Dialogue == Scene(End).Moving && CaptureFrame(Desktop, Name);
#else
    return false;
#endif
}

bool AVPAdenStoryGameMode::VerifySavedCampaign(AVPCharacter* Pawn)
{
#if !UE_BUILD_SHIPPING
    using namespace VPAdenCampaign;
    if (!IsAdenDiagnostic()) return false;
    const auto Ending = ReadCheckpoint();
    if (!Ending.IsSet() || Ending.GetValue().Progress.Beat != Complete) return false;
    const FString Slot = AdenSlot(), Backup = Slot + TEXT("-backup");
    auto* Legacy = NewObject<UVPAdenStoryCheckpoint>();
    Legacy->Version = 7;
    Legacy->Revision = Source->Revision();
    Legacy->Confirmed = VPAdenMission::Complete;
    Legacy->Notes = VPAdenMission::ReturnDebrief;
    Legacy->DispatchPhase = VPAdenDispatch::Complete;
    Legacy->DispatchRoute = VPAdenDispatch::Witness;
    Legacy->DispatchDisposition = VPAdenDispatch::PublicUpdate;
    Legacy->DispatchFollowup = VPAdenDispatch::FollowupComplete;
    Legacy->DispatchReceipt = VPAdenDispatch::ReceiptComplete;
    Legacy->DispatchReply = VPAdenDispatch::ReplyComplete;
    if (!UGameplayStatics::SaveGameToSlot(Legacy, Slot, 0) || !ReturnToCheckpoint(Pawn)
        || !(Progress == FProgress{LastStop, Families, BackStreet, NoRelay})) return false;
    const auto* View = GetWorld()->GetGameState<AVPAdenStoryState>();
    if (!View || View->RecentCalls.Num() != 1 || View->RecentCalls[0] != Dialogue
        || View->ChapterCard != EChapterCard::Resumed || View->ChapterCardBeat != Progress.Beat) return false;
    DiagnosticReport->SetBoolField(TEXT("chapterCardsVerified"), true);
    DiagnosticReport->SetBoolField(TEXT("callJournalRecoveryVerified"), true);
    if (!PersistStoryCheckpoint() || !WriteCheckpointSlot(Backup, Ending.GetValue())) return false;
    const TArray<uint8> Damaged{0, 0, 0, 0, 0, 0, 0, 0};
    if (!UGameplayStatics::SaveDataToSlot(Damaged, Slot, 0) || !ReturnToCheckpoint(Pawn)
        || !(Progress == Ending.GetValue().Progress)) return false;
    const FTransform Before = Pawn->GetActorTransform();
    if (!UGameplayStatics::SaveDataToSlot(Damaged, Backup, 0) || ReturnToCheckpoint(Pawn)
        || !Pawn->GetActorTransform().Equals(Before) || !(Progress == Ending.GetValue().Progress)) return false;
    auto Prior = Ending.GetValue();
    Prior.Progress.Beat = FinalCall;
    if (!WriteCheckpointSlot(Slot, Ending.GetValue()) || !WriteCheckpointSlot(Backup, Prior)
        || !PersistStoryCheckpoint()) return false;
    const auto Preserved = ReadCheckpointSlot(Backup);
    if (!Preserved.IsSet() || !(Preserved.GetValue() == Prior)) return false;

    const FCheckpoint Expired{{ReachSignal, Families, NoPassage, NoRelay}, 0};
    if (!WriteCheckpointSlot(Slot, {Expired.Progress, SignalWindowMs})) return false;
    ApplyCheckpoint(Expired);
    if (!PersistStoryCheckpoint() || !UGameplayStatics::SaveDataToSlot(Damaged, Slot, 0)
        || !ReturnToCheckpoint(Pawn) || !(CaptureCheckpoint() == Expired)) return false;
    // Also cover an interrupted write that leaves the previous primary readable.
    if (!WriteCheckpointSlot(Slot, {Expired.Progress, SignalWindowMs})
        || !ReturnToCheckpoint(Pawn) || !(CaptureCheckpoint() == Expired)) return false;
    DiagnosticReport->SetBoolField(TEXT("duplicateSaveBackupVerified"), true);
    DiagnosticReport->SetBoolField(TEXT("expiredSignalBackupVerified"), true);

    return WriteCheckpointSlot(Slot, Ending.GetValue()) && ReturnToCheckpoint(Pawn)
        && Progress == Ending.GetValue().Progress;
#else
    return false;
#endif
}

void AVPAdenStoryGameMode::FinishDiagnostic(bool bPassed)
{
#if !UE_BUILD_SHIPPING
    auto* Desktop = Cast<AVPPlayerController>(GetWorld()->GetFirstPlayerController());
    DiagnosticReport->SetBoolField(TEXT("allChaptersVerified"), bPassed);
    bPassed = VPWriteVisualSmokeReport(DiagnosticReport.ToSharedRef()) && bPassed;
    if (bPassed)
    {
        UE_LOG(LogVPAdenStory, Display, TEXT("ADEN_NATIVE_SMOKE_PASSED: 12 chapters, paired endings, contacts, escorts, atlas and checkpoint recovery"));
    }
    else
    {
        UE_LOG(LogVPAdenStory, Error, TEXT("ADEN_NATIVE_SMOKE_FAILED at campaign beat %d"), Progress.Beat);
    }
    if (Desktop)
        UKismetSystemLibrary::QuitGame(this, Desktop, EQuitPreference::Quit, false);
    else
        FPlatformMisc::RequestExit(false);
#endif
}
