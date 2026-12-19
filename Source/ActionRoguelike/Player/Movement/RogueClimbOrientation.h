#pragma once

#include "CoreMinimal.h"

namespace RogueClimbOrientation
{
	// The underside only. Keep the band a little wider when leaving it on a curved or moving surface.
	inline bool IsCeiling(double UpDot, bool bWasCeiling, double SlopeDegrees, double HysteresisDegrees)
	{
		const double Limit = FMath::Min(89.0, SlopeDegrees + (bWasCeiling ? HysteresisDegrees : 0.0));
		return UpDot <= -FMath::Cos(FMath::DegreesToRadians(Limit));
	}

	// Carry the head direction over a bend by the same shortest rotation as FClimbSurfaceMap::TangentsAt.
	// Projecting gravity instead would reverse the heading as the normal passes through straight down.
	inline FVector TransportUp(const FVector& Up, const FVector& FromNormal, const FVector& ToNormal)
	{
		return FQuat::FindBetweenNormals(FromNormal, ToNormal).RotateVector(Up);
	}

	// Use the fewest steps that get inside the move gate. Aim a little inside it if the last step has room.
	inline float TurnStepDegrees(float Roll, float MoveLimit, float MaxStep)
	{
		const float Excess = FMath::Abs(Roll) - MoveLimit;
		if (Excess <= 0.0f)
		{
			return 0.0f;
		}
		const int32 Steps = FMath::CeilToInt(Excess / MaxStep);
		const float Correction = Excess + FMath::Min(10.0f, MoveLimit);
		return -FMath::Sign(Roll) * FMath::Min(MaxStep, Correction / Steps);
	}
}
