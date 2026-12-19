#pragma once

#include "CoreMinimal.h"

namespace RogueClimbHang
{
	// Lowest common translation of two shoulders, constrained by each wrist's reach and a clearance plane.
	bool LowestInTwoBallsAndHalfSpace(const FVector& C1, double L1, const FVector& C2, double L2, const FVector& N,
		double W, const FVector& Down, FVector& OutT);
}
