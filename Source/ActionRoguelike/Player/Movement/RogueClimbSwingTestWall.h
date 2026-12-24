#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMeshActor.h"
#include "RogueClimbSwingTestWall.generated.h"

/** A manually triggered, repeatable ride for the fourth station in TestClimbAngles. */
UCLASS()
class ACTIONROGUELIKE_API ARogueClimbSwingTestWall : public AStaticMeshActor
{
	GENERATED_BODY()

public:
	ARogueClimbSwingTestWall();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	int32 GetActiveCase() const { return ActiveCase; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Swing Test")
	TObjectPtr<UStaticMeshComponent> CurvedEntry;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Swing Test")
	TObjectPtr<UStaticMeshComponent> Ceiling;

	// Playback rates preserve the path, including the original acceleration and braking profiles.
	// 1x travels 12 m sideways with a 600 cm/s peak.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "1 Side Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float SideSpeedScale = 1.f;

	// 1x travels 12 m away with a 600 cm/s peak.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "2 Away Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float AwaySpeedScale = 1.f;

	// 1x travels 36 m with a 900 cm/s peak.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "3 Cruise Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float CruiseSpeedScale = 1.f;

	// 1x yaws 90 degrees in 1.1 seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "4 Yaw Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float YawSpeedScale = 1.f;

	// 1x rolls 45 degrees in 0.7 seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "5 Roll Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float RollSpeedScale = 1.f;

private:
	// Local rigid motion from the starting pose, in centimeters and seconds.
	FTransform MotionAt(double Time, double& OutDuration) const;
	void ResetStation();

	FTransform Origin = FTransform::Identity;
	FVector HalfSize = FVector::ZeroVector;
	double Elapsed = 0.0;
	int32 ActiveCase = 0;
	bool bAtDestination = false;
};
