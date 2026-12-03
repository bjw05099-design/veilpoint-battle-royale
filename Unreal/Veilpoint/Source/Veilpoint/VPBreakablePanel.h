#pragma once

#include "CoreMinimal.h"
#include "VPPhysicsProp.h"
#include "VPBreakablePanel.generated.h"

class UBoxComponent;
class UStaticMesh;

USTRUCT(BlueprintType)
struct FVPPanelPiece
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Panel")
    TObjectPtr<UStaticMesh> Mesh;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Panel", meta=(Units="cm"))
    FVector2D CentreCm = FVector2D::ZeroVector;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Panel", meta=(ClampMin="0.1", Units="kg"))
    float MassKg = 1.f;
};

USTRUCT()
struct FVPPanelShardSetup
{
    GENERATED_BODY()

    UPROPERTY()
    TObjectPtr<UStaticMesh> Mesh;

    UPROPERTY()
    TObjectPtr<UPhysicalMaterial> Surface;

    UPROPERTY()
    float MassKg = 1.f;
};

UCLASS()
class VEILPOINT_API AVPPanelShard : public AVPPhysicsProp
{
    GENERATED_BODY()

public:
    AVPPanelShard();
    virtual void BeginPlay() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    void SetShardSetup(const FVPPanelPiece& Piece, UPhysicalMaterial* Surface);

private:
    UPROPERTY(Replicated)
    FVPPanelShardSetup Setup;
};

// The authored pane lies in local XY with its thickness along Z. The pane and
// its initial collision use the same metric extents.
UCLASS(Blueprintable)
class VEILPOINT_API AVPBreakablePanel : public AActor
{
    GENERATED_BODY()

public:
    AVPBreakablePanel();
    virtual void BeginPlay() override;
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    bool IsBroken() const { return bBroken; }
    double GetPeakNormalImpulseNs() const { return PeakNormalImpulseNs; }

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Panel")
    TObjectPtr<UBoxComponent> IntactCollision;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Panel")
    TObjectPtr<UStaticMeshComponent> IntactSurface;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Panel", meta=(ClampMin="0.1", Units="cm"))
    FVector HalfSizeCm = FVector(60., 40., .6);

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Panel", meta=(ClampMin="0.1"))
    float BreakImpulseNewtonSeconds = 20.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Panel")
    TObjectPtr<UPhysicalMaterial> FragmentSurface;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Panel")
    TArray<FVPPanelPiece> Pieces;

private:
    UFUNCTION()
    void OnPanelHit(UPrimitiveComponent* HitComponent, AActor* Other, UPrimitiveComponent* OtherComponent,
        FVector NormalImpulse, const FHitResult& Hit);

    UFUNCTION()
    void ApplyBrokenState();

    void Fracture(const FVector& Contact, const FVector& Direction, double NormalImpulse);

    UPROPERTY(ReplicatedUsing=ApplyBrokenState)
    bool bBroken = false;

    bool bFractureQueued = false;
    double PeakNormalImpulseNs = 0.;
};
