#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "VPHUD.h"
#include "VPPlayerController.h"
#include "VPHingeLab.generated.h"

class AVPHingedDoor;
class FJsonObject;
class USceneCaptureComponent2D;

UCLASS()
class VEILPOINT_API AVPHingeLabController : public AVPPlayerController
{
    GENERATED_BODY()

public:
    bool GoToBay(int32 Index);
    AVPHingedDoor* FindDoorInReach() const;
    bool PushDoor();
    void ResetDoors();
    FString DescribeDoor(const AVPHingedDoor* AimedDoor) const;

private:
    virtual void SetupInputComponent() override;
    void OnPushDoor() { PushDoor(); }
    TWeakObjectPtr<AVPHingedDoor> SelectedDoor;
};

UCLASS()
class VEILPOINT_API AVPHingeLabHUD : public AVPHUD
{
    GENERATED_BODY()

    virtual void DrawHUD() override;
};

UCLASS()
class VEILPOINT_API AVPHingeLabMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AVPHingeLabMode();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

private:
    struct FDoorTrial
    {
        TWeakObjectPtr<AVPHingedDoor> Door;
        FVector ClosedCentre = FVector::ZeroVector;
        double PeakAngle = 0.;
        double PeakSpeed = 0.;
        double PivotError = 0.;
        bool bClosedBlocksCapsule = false;
    };

    UFUNCTION()
    void OnBumperContact(UPrimitiveComponent* HitComponent, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
        FVector NormalImpulse, const FHitResult& Hit);

    bool PrepareTrial(AVPHingeLabController& Desktop);
    void CollectTrial(AVPHingeLabController& Desktop);
    void Finish(AVPHingeLabController& Desktop, const FString& Failure);

    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> Capture;
    TSharedPtr<FJsonObject> OpenFrame;
    FDoorTrial Trials[4];
    double StartedAt = 0.;
    double PushTime = 0.;
    double CloserRestAngle = 0.;
    double CloserClearanceAngle = 0.;
    double ObservedTickSeconds = 0.;
    int32 ObservedTicks = 0;
    int32 Bay = 0;
    bool bPushed = false;
    bool bPassedOpenDoor = false;
    bool bPassedCloserBeforeReturn = false;
    bool bHitBumper = false;
    bool bRejectedFarPush = false;
    bool bRejectedRepeatPush = false;
    bool bRejectedOccupiedReset = false;
    bool bResetVerified = false;
    bool bOppositeSwing = false;
};
