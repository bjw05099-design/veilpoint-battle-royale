#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "VPHUD.h"
#include "VPPlayerController.h"
#include "VPRollingLab.generated.h"

class AVPRollingCart;
class USceneCaptureComponent2D;

UCLASS()
class VEILPOINT_API AVPRollingLabController : public AVPPlayerController
{
    GENERATED_BODY()

public:
    bool GoToLane(int32 Index);
    bool PushCart();
    bool ToggleCartBrake();
    AVPRollingCart* FindAimedCart() const;
    const AVPRollingCart* GetSurveyedCart() const;

private:
    virtual void SetupInputComponent() override;
    void OnPush() { PushCart(); }
    void OnBrake() { ToggleCartBrake(); }
    void ResetCourse();
    TWeakObjectPtr<AVPRollingCart> SelectedCart;
};

UCLASS()
class VEILPOINT_API AVPRollingLabHUD : public AVPHUD
{
    GENERATED_BODY()
    virtual void DrawHUD() override;
};

UCLASS()
class VEILPOINT_API AVPRollingLabMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AVPRollingLabMode();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

private:
    struct FRun
    {
        FVector Start = FVector::ZeroVector;
        FVector BrakeStart = FVector::ZeroVector;
        double TravelAfterBrake = 0.;
        double PeakSpeed = 0.;
        double FinalSpeed = 0.;
        double AxleError = 0.;
        double PeakRise = 0.;
        double RollingRatio = 0.;
        bool bRejectedBrakedPush = false;
    };

    void Finish(AVPRollingLabController& Desktop, const FString& Failure);

    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> Capture;
    TWeakObjectPtr<AVPRollingCart> ActiveCart;
    FRun Runs[4];
    double StartedAt = 0.;
    double PhaseAt = 0.;
    double NextGradePushAt = 0.;
    double ObservedSeconds = 0.;
    int32 ObservedTicks = 0;
    int32 Phase = 0;
    bool bPushed = false;
    bool bSecondaryAction = false;
};
