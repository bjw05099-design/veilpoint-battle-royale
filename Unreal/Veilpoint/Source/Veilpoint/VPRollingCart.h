#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VPRollingCart.generated.h"

class UBoxComponent;
class UMaterialInterface;
class UPhysicalMaterial;
class UPhysicsConstraintComponent;
class UStaticMesh;
class UStaticMeshComponent;

UCLASS(Blueprintable)
class VEILPOINT_API AVPRollingCart : public AActor
{
    GENERATED_BODY()

public:
    AVPRollingCart();
    virtual void OnConstruction(const FTransform& Transform) override;
    virtual void BeginPlay() override;

    bool PushFrom(const FVector& Origin);
    bool ToggleBrake();
    bool ResetToStart();
    bool OwnsChassis(const UPrimitiveComponent* Component) const;
    bool IsReady() const;
    bool IsBraked() const { return bBraked; }
    float ChassisMassKg() const;
    double SpeedCmPerSecond() const;
    double MeanWheelGroundSpeedCmPerSecond() const;
    double MaxAxleErrorCm() const;
    FVector HandlePoint() const;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cart|Physics", meta=(ClampMin="12", ClampMax="200", Units="kg"))
    float MassKg = 25.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cart|Physics", meta=(ClampMin="0.01", ClampMax="1.0"))
    float RollingDamping = .08f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cart|Finish")
    TObjectPtr<UMaterialInterface> DeckMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cart|Finish")
    TObjectPtr<UMaterialInterface> FrameMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cart|Finish")
    TObjectPtr<UMaterialInterface> RubberMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cart|Finish")
    TObjectPtr<UMaterialInterface> HubMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Cart|Physics")
    TObjectPtr<UPhysicalMaterial> TyreContact;

    static constexpr double ReachCm = 220.;
    static constexpr double TyreRadiusCm = 10.;

private:
    UStaticMeshComponent* CreateDetail(FName Name, USceneComponent& Parent, UStaticMesh* Mesh);
    void UpdateGeometry();
    void ConnectAxles();
    void SetBrake(bool bActive);

    UPROPERTY(VisibleAnywhere, Category="Cart")
    TObjectPtr<UBoxComponent> Chassis;

    UPROPERTY(VisibleAnywhere, Category="Cart")
    TObjectPtr<UBoxComponent> Handle;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Details;

    UPROPERTY(VisibleAnywhere, Category="Cart")
    TArray<TObjectPtr<UStaticMeshComponent>> Tyres;

    UPROPERTY()
    TArray<TObjectPtr<UStaticMeshComponent>> Hubs;

    UPROPERTY()
    TArray<TObjectPtr<UPhysicsConstraintComponent>> Axles;

    FTransform StartTransform;
    FTransform TyreStarts[4];
    double LastPushAt = -1.;
    bool bBraked = false;
};
