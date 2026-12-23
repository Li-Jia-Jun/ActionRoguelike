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

	// Displacement relative to the station's origin. The return trip stays below both thresholds.
	static FVector OffsetAt(int32 Case, double Time);

private:
	FVector Origin = FVector::ZeroVector;
	double Elapsed = 0.0;
	int32 ActiveCase = 0;
};
