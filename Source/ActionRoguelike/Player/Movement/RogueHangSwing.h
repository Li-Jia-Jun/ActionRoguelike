#pragma once

#include "CoreMinimal.h"
#include "RogueHangSwing.generated.h"

UENUM(BlueprintType)
enum class ERogueHangPhase : uint8
{
	Idle, Prepare, Reach, Pull, Follow, Settle,
	TurnReach, TurnTransfer, TurnFollow, TurnSeat
};

/** Gaze relative to the hanging character. Angles are in degrees. */
USTRUCT(BlueprintType)
struct FClimbHangLookSettings
{
	GENERATED_BODY()

	// How far above horizontal to look while hanging, including at rest.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Head Look", meta = (ForceUnits = "deg", ClampMin = "0", ClampMax = "40"))
	float UpwardPitch = 20.f;

	// Maximum angle to either side of the shoulders. Also limits turn lead.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Head Look", meta = (ForceUnits = "deg", ClampMin = "0", ClampMax = "90"))
	float MaxYaw = 70.f;

	// How far the head looks ahead of the shoulders during a turn in place.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Head Look", meta = (ForceUnits = "deg", ClampMin = "0", ClampMax = "90"))
	float TurnLead = 25.f;

	// Response time for looking sideways and returning to center. Zero snaps to the target.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Head Look", meta = (ForceUnits = "s", ClampMin = "0", UIMax = "1"))
	float SmoothingTime = 0.14f;
};

/** One snapshot per animation update. A traveling hand still has full IK weight. */
USTRUCT(BlueprintType)
struct FRogueHangDrive
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bEnabled = false;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	ERogueHangPhase Phase = ERogueHangPhase::Idle;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float Progress = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bRightLeads = false;

	// On a forward step the rear hand lets go as soon as the front hand lands.
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	bool bForwardTransfer = false;

	// World-space displacement of the planned lead grip from its starting hold.
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FVector ReachDelta = FVector::ZeroVector;

	// Signed yaw relative to the hanging body's current facing. Positive looks right.
	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float LookYawDegrees = 0.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	FClimbHangLookSettings HeadLook;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float BodySwingDamping = 0.3f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float TorsoAngularStiffness = 0.3f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float SpineStiffness = 0.3f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float ArmStiffness = 1.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	float ArmContraction = 1.f;

	UPROPERTY(BlueprintReadOnly, Category="Climbing")
	int32 Nudge = 0;

	bool IsReaching() const
	{
		return Phase == ERogueHangPhase::Reach || Phase == ERogueHangPhase::TurnReach
			|| Phase == ERogueHangPhase::TurnFollow || Phase == ERogueHangPhase::TurnSeat;
	}

	bool IsFollowing() const
	{
		return Phase == ERogueHangPhase::Follow || (bForwardTransfer && Phase == ERogueHangPhase::Pull);
	}

	bool Supports(int32 Side) const
	{
		const bool bLead = (Side == 1) == bRightLeads;
		if (IsReaching()) { return !bLead; }
		return bLead || !IsFollowing();
	}
};

/** World-space centimeters. Both sets of wrists are derived from the same rigid palm offsets.
 *  The reference pair moves together, while the actual wrists can be mid-arc. */
struct FRogueHangFrame
{
	FRogueHangDrive Drive;
	FVector Up;
	FVector RestChest;
	double SpineLength;
	struct FArm
	{
		FVector ShoulderOffset;
		FVector Wrist;
		FVector RestWrist;
		double Span;
	};
	FArm Arms[2];
};

/** Per rig instance. Never carry these positions with the capsule or feed back the final IK pose. */
USTRUCT()
struct FRogueHangSwing
{
	GENERATED_BODY()

	UPROPERTY()
	bool bActive = false;
	UPROPERTY()
	FVector Chest = FVector::ZeroVector;
	UPROPERTY()
	FVector Hip = FVector::ZeroVector;
	UPROPERTY()
	FVector ChestVelocity = FVector::ZeroVector;
	UPROPERTY()
	FVector HipVelocity = FVector::ZeroVector;
	UPROPERTY()
	FVector ChestAngle = FVector::ZeroVector;
	UPROPERTY()
	FVector Spin = FVector::ZeroVector;
	UPROPERTY()
	FVector LegLean = FVector::ZeroVector;
	UPROPERTY()
	FVector LegRate = FVector::ZeroVector;
	UPROPERTY()
	FVector PreviousLeft = FVector::ZeroVector;
	UPROPERTY()
	FVector PreviousRight = FVector::ZeroVector;
	UPROPERTY()
	FRogueHangDrive PreviousDrive;
	UPROPERTY()
	double CatchLength = 0;
	UPROPERTY()
	double Remainder = 0;

	void Advance(const FRogueHangFrame& Frame, double DeltaTime);
	void GetReachPose(const FRogueHangFrame& Frame, int32 Lead, const FVector& LandingWrist, double Progress,
		FVector& OutChest, FVector& OutHip) const;
	double LiftForWrist(const FRogueHangFrame::FArm& Arm, const FVector& Wrist, const FVector& Up) const;
};
