#pragma once

#include "GameFramework/GameModeBase.h"
#include "VPHUD.h"
#include "VPPhysicsProp.h"
#include "VPPlayerController.h"
#include "VPFractureLab.generated.h"

class AVPBreakablePanel;
class FPhysScene_Chaos;
class FJsonObject;
class USceneCaptureComponent2D;

UCLASS()
class VEILPOINT_API AVPPanelDropWeight : public AVPPhysicsProp
{
    GENERATED_BODY()

public:
    virtual void BeginPlay() override;
    bool Release();
};

UCLASS()
class VEILPOINT_API AVPFractureLabController : public AVPPlayerController
{
    GENERATED_BODY()

public:
    bool SelectBench(int32 Bench);
    bool ReleaseWeight();
    bool CanReleaseWeight() const;
    int32 GetSelectedBench() const { return SelectedBench; }
    const AVPBreakablePanel* GetSelectedPanel() const { return SelectedPanel.Get(); }

private:
    virtual void SetupInputComponent() override;
    virtual void OnPossess(APawn* InPawn) override;
    bool AimAtRelease() const;
    void OnRelease() { ReleaseWeight(); }
    void ResetLab();

    int32 SelectedBench = 0;
    TWeakObjectPtr<AVPBreakablePanel> SelectedPanel;
    TWeakObjectPtr<AVPPanelDropWeight> SelectedWeight;
};

UCLASS()
class VEILPOINT_API AVPFractureLabHUD : public AVPHUD
{
    GENERATED_BODY()
    virtual bool DrawModeHUD() override;
};

UCLASS()
class VEILPOINT_API AVPFractureLabMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AVPFractureLabMode();
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaSeconds) override;

private:
    enum class ETrial : uint8 { LowReady, LowReleased, HighReady, HighReleased };

    void FinishTrial(AVPFractureLabController& Desktop, const TCHAR* Failure);
    bool ReadFrame(AVPFractureLabController& Desktop, const TCHAR* Label);
    void LimitPhysicsStep(FPhysScene_Chaos* Scene, float DeltaSeconds);

    UPROPERTY(Transient)
    TObjectPtr<USceneCaptureComponent2D> Capture;

    TSharedPtr<FJsonObject> Report;
    ETrial Trial = ETrial::LowReady;
    double StageTime = 0.;
    double Elapsed = 0.;
    int32 Frames = 0;
    double MaxShardSpeed = 0.;
    double QuietSeconds = 0.;
    bool bCapture = false;
    bool bMotionCaptured = false;
};
