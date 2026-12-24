#pragma once

#include "CoreMinimal.h"

// Keep the world-space samples machine readable without rounding away sub-centimeter motion.
namespace RogueHangTrace
{
	inline FString Vec(const FVector& V)
	{
		return FString::Printf(TEXT("%.5f,%.5f,%.5f"), V.X, V.Y, V.Z);
	}

	inline FString Quat(const FQuat& Q)
	{
		return FString::Printf(TEXT("%.8f,%.8f,%.8f,%.8f"), Q.X, Q.Y, Q.Z, Q.W);
	}
}
