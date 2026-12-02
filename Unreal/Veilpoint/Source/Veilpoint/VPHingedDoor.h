#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "VPHingedDoor.generated.h"

class UBoxComponent;
class UMaterialInterface;
class UPhysicalMaterial;
class UPhysicsConstraintComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS(Blueprintable)
class VEILPOINT_API AVPHingedDoor : public AActor
{
    GENERATED_BODY()

public:
    AVPHingedDoor();
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;

    // Call after a visibility trace has selected the leaf as the contact.
    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Door")
    bool PushFrom(const FVector& Origin);

    UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category="Door")
    bool ResetToClosed();

    bool IsReady() const;
    bool CanPushFrom(const FVector& Origin) const;
    bool OwnsLeaf(const UPrimitiveComponent* Component) const;
    FVector HandlePoint() const;
    double SwingDegrees() const;
    double PivotErrorCm() const;
    double SwingSpeedDegrees() const;
    float BodyMassKg() const;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Door")
    TObjectPtr<UBoxComponent> Leaf;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Geometry", meta=(ClampMin="90", ClampMax="240", Units="cm"))
    float WidthCm = 140.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Geometry", meta=(ClampMin="160", ClampMax="320", Units="cm"))
    float HeightCm = 208.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Geometry", meta=(ClampMin="6", ClampMax="20", Units="cm"))
    float ThicknessCm = 12.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Physics", meta=(ClampMin="5", ClampMax="500", Units="kg"))
    float MassKg = 24.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Physics", meta=(ClampMin="10", ClampMax="120", Units="deg"))
    float SwingLimitDegrees = 96.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Physics", meta=(ClampMin="0", ClampMax="10"))
    float HingeDamping = .85f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Physics", meta=(ClampMin="100", ClampMax="4200"))
    float PushImpulse = 2600.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Physics")
    bool bUseCloser = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Physics", meta=(ClampMin="0.1", ClampMax="20", EditCondition="bUseCloser"))
    float CloserStrength = 9.5f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Physics", meta=(ClampMin="0", ClampMax="20", EditCondition="bUseCloser"))
    float CloserDamping = 2.35f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Physics", meta=(ClampMin="0", ClampMax="8", Units="s", EditCondition="bUseCloser"))
    float CloserDelaySeconds = 2.4f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Finish")
    TObjectPtr<UMaterialInterface> PanelMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Finish")
    TObjectPtr<UMaterialInterface> HardwareMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Door|Finish")
    TObjectPtr<UPhysicalMaterial> ContactMaterial;

    static constexpr double ReachCm = 240.;

private:
    UStaticMeshComponent* CreateDetail(FName Name, UStaticMesh* Mesh);
    FVector ResolvePushDirection(const FVector& Origin) const;
    void UpdateGeometry();
    void ConnectHinge();
    void SetCloserActive(bool bActive);
    void ResumeCloser();
    void KeepCloserMoving();

    UPROPERTY(VisibleAnywhere, Category="Door")
    TObjectPtr<UPhysicsConstraintComponent> Hinge;

    UPROPERTY(VisibleAnywhere, Category="Door")
    TObjectPtr<UStaticMeshComponent> Skin;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> EdgeRails;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Ribs;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Handles;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Knuckles;

    FTransform ClosedTransform;
    FVector PivotLocal = FVector::ZeroVector;
    FTimerHandle CloserDelayTimer;
    FTimerHandle CloserWakeTimer;
    double CloserWakeUntil = 0.;
    double LastPushAt = -1.;
    bool bReady = false;
};
