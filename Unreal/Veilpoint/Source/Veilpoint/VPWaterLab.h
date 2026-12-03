#pragma once

#include "GameFramework/GameModeBase.h"
#include "VPHUD.h"
#include "VPPlayerController.h"
#include "VPWaterLab.generated.h"

class AVPFloatingProp;
class FJsonObject;
class FJsonValue;
class USceneCaptureComponent2D;

UCLASS()
class VEILPOINT_API AVPWaterLabController : public AVPPlayerController
{
    GENERATED_BODY()

public:
    const AVPFloatingProp* GetSelectedFloat() const { return SelectedFloat.Get(); }
    int32 GetSelectedTank() const { return SelectedTank; }
    bool SelectTank(int32 Index);
    bool NudgeFloat();
    bool ToggleCurrent();
    AVPFloatingProp* FindFloatInView(FHitResult& Hit) const;

private:
    virtual void SetupInputComponent() override;
    virtual void OnPossess(APawn* InPawn) override;
    void OnNudge() { NudgeFloat(); }
    void OnToggleCurrent() { ToggleCurrent(); }
    void ResetLab();

    TWeakObjectPtr<AVPFloatingProp> SelectedFloat;
    int32 SelectedTank = 0;
};

UCLASS()
class VEILPOINT_API AVPWaterLabHUD : public AVPHUD
{
    GENERATED_BODY()
    virtual void DrawHUD() override;
};

UCLASS()
class VEILPOINT_API AVPWaterLabMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AVPWaterLabMode();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

private:
    enum class ETrial : uint8 { Settle, Nudge, Drift, Stop };

    UFUNCTION()
    void ObserveBumper(UPrimitiveComponent* Component, AActor* Other, UPrimitiveComponent* OtherComponent,
        FVector NormalImpulse, const FHitResult& Hit);
    void FinishTrial(AVPWaterLabController& Desktop, const TCHAR* Failure);

    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> Capture;
    TSharedPtr<FJsonObject> Report;
    TArray<TSharedPtr<FJsonValue>> CurrentMotion;
    TWeakObjectPtr<AVPFloatingProp> TestFloat;
    ETrial Trial = ETrial::Settle;
    FVector TrialStart = FVector::ZeroVector;
    double TrialElapsed = 0.;
    double DiagnosticSeconds = 0.;
    double NudgePeakSpeed = 0.;
    double NextMotionSample = 0.;
    int32 DiagnosticFrames = 0;
    bool bBumperContact = false;
    bool bUseCapture = false;
    bool bNudged = false;
};
