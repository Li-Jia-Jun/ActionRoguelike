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

private:
	// Local rigid motion from the starting pose, in centimeters and seconds.
	FTransform MotionAt(double Time, double& OutDuration) const;
	void ResetStation();

	FTransform Origin = FTransform::Identity;
	FVector HalfSize = FVector::ZeroVector;
	double Elapsed = 0.0;
	int32 ActiveCase = 0;
};
