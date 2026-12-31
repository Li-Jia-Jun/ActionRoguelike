#pragma once

#include "CoreMinimal.h"
#include "RogueClimbHangReorientation.generated.h"

UENUM(BlueprintType)
enum class ERogueHangPhase : uint8
{
	Idle, Prepare, Reach, Pull, Follow, Settle,
	TurnReach, TurnTransfer, TurnFollow, TurnSeat
};

/** One signed, continuous turn. The owner supplies the grips and decides when to return control. */
USTRUCT()
struct FRogueHangReorientation
{
	GENERATED_BODY()

	// One clock for the two reaching hands, the support exchange and the shoulders.
	static constexpr double CeilingSeconds = 1.10;
	static double PhaseStart(ERogueHangPhase Phase);
	double Progress(ERogueHangPhase Phase) const;
	ERogueHangPhase Phase() const;
	bool Active() const { return Duration > 0.; }
	bool ExchangesHands() const { return FMath::Abs(Radians) > UE_PI * 0.25; }
	int32 Lead() const { return Radians < 0. ? 1 : 0; }
	double Yaw(bool bWideGrips) const;
	double LoweringEnd() const { return Duration * 1.2; }
	double PullWeight() const;
	double RightLoad() const;
	bool Supports(int32 Side) const;

	// Catches keep their two ride anchors. Offsets are relative to the compact grip center.
	FVector HandOffset(int32 Side, const FVector& Normal, const FVector& LiveHalf) const;
	FVector SupportOffset(const FVector& Normal) const;

	UPROPERTY()
	double Elapsed = 0.;
	UPROPERTY()
	double Duration = 0.;
	UPROPERTY()
	double Radians = 0.;
	UPROPERTY()
	double PushSpeed = 0.;
	UPROPERTY()
	double PullDistance = 0.;
	UPROPERTY()
	double StiffnessScale = 1.;
	UPROPERTY()
	FVector StartHalf = FVector::ZeroVector;
	UPROPERTY()
	FVector EndHalf = FVector::ZeroVector;
	UPROPERTY()
	FVector Beside = FVector::ZeroVector;
	UPROPERTY()
	FVector2D Lift = FVector2D::ZeroVector;
};
