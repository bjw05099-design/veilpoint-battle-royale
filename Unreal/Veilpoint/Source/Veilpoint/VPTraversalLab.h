#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "VPHUD.h"
#include "VPPlayerController.h"
#include "VPTraversalLab.generated.h"

class AVPCharacter;
class AVPCargoPlatform;
class AVPPhysicsProp;
class AStaticMeshActor;
class USceneCaptureComponent2D;

UCLASS()
class VEILPOINT_API AVPTraversalLabController : public AVPPlayerController
{
    GENERATED_BODY()
public:
    virtual void Tick(float DeltaSeconds) override;
    bool PushPracticeProp();
    bool GoToCourse(FName Tag);
    bool CanPushPracticeProp() const;
    FString DescribePracticeProp() const;
    bool IsEquipmentReview() const;
    const FString& GetEquipmentReviewStatus() const { return EquipmentReviewStatus; }
    double GetPracticeTravelCm() const { return PracticeTravelCm; }
    double GetPracticeMassKg() const { return PracticeMassKg; }
    double GetPracticePeakSpeed() const { return PracticePeakSpeed; }
    bool IsPracticeRunning() const { return PracticeUntil >= 0.; }

private:
    virtual void SetupInputComponent() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    void ResetCourse();
    void SelectNextReviewStation();
    void ResetReviewStation();
    void SwitchReviewModel();
    void CaptureReviewFrame();
    void FinishReviewCapture();
    AVPPhysicsProp* FindPracticeProp() const;
    void OnPracticePush() { PushPracticeProp(); }
    TWeakObjectPtr<AVPPhysicsProp> PracticeProp;
    FVector PracticeStart = FVector::ZeroVector;
    double PracticeUntil = -1.;
    double PracticeTravelCm = 0.;
    double PracticeMassKg = 0.;
    double PracticePeakSpeed = 0.;
    int32 ReviewStation = INDEX_NONE;
    double ReviewReadyAt = 0.;
    FString EquipmentReviewStatus;
    struct FPendingReviewCapture
    {
        FString Screenshot;
        TSharedPtr<class FJsonObject> Receipt;
        FVector CameraPosition;
        FRotator CameraRotation;
    };
    TOptional<FPendingReviewCapture> PendingReviewCapture;
};

UCLASS()
class VEILPOINT_API AVPTraversalLabHUD : public AVPHUD
{
    GENERATED_BODY()
    virtual void DrawHUD() override;
};

UCLASS()
class VEILPOINT_API AVPTraversalLabMode : public AGameModeBase
{
    GENERATED_BODY()
public:
    AVPTraversalLabMode();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

private:
    enum class EProof : uint8 { Prepare, Stance, Stairs, Ramp, Jump, Board, Ride, Block, Resume, Practice, LowClearance, Stand };
    bool StartRoute(AVPCharacter& Pawn, FName Start, FName End);
    bool PlacePawn(AVPCharacter& Pawn, const FVector& Floor, const FRotator& Heading) const;
    void FinishDiagnostic(AVPTraversalLabController& Desktop, bool bPassed);

    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> DiagnosticCapture;
    TWeakObjectPtr<AVPCargoPlatform> Carrier;
    TWeakObjectPtr<AStaticMeshActor> Obstacle;
    EProof Stage = EProof::Prepare;
    FVector RouteStart = FVector::ZeroVector;
    FVector RouteEnd = FVector::ZeroVector;
    FVector RideAnchor = FVector::ZeroVector;
    FVector BoardPosition = FVector::ZeroVector;
    FVector BlockPosition = FVector::ZeroVector;
    uint32 FirstStep = 0;
    double StartedAt = 0.;
    double BlockedAt = -1.;
    double StairsRise = 0.;
    double PeakStairView = 0.;
    double RampRise = 0.;
    double JumpStartZ = 0.;
    double JumpApexCm = 0.;
    double LandingDipCm = 0.;
    double JumpLandedAt = -1.;
    uint32 JumpStepCount = 0;
    double CrouchEntryPopCm = 0.;
    double CrouchExitPopCm = 0.;
    bool bFirstPersonAnchorVerified = false;
    double RideDistance = 0.;
    double RiderDrift = 0.;
    double ResumeDistance = 0.;
    int32 PracticeIndex = 0;
    bool bPracticeStarted = false;
    double PracticeTravel[3] = {};
    double PracticeSpeed[3] = {};
    int32 VerifiedCourseStarts = 0;
    double ClearAttemptAt = -1.;
    double CrouchCameraZ = 0.;
    bool bStandBlockedUnderRoof = false;
};
