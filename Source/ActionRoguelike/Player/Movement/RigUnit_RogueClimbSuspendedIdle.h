#pragma once

#include "Units/Highlevel/RigUnit_HighlevelBase.h"
#include "RogueHangSwing.h"
#include "RigUnit_RogueClimbSuspendedIdle.generated.h"

/** Manny's suspended pose, at rest and during a hand exchange. Runs after chest and pelvis offsets, before the limb warps and final hand IK.
 *  Palm targets are in rig global space. A forced catch resolves the final pair after the shoulders swing. */
USTRUCT(meta = (DisplayName = "Climb Suspended Idle", Category = "Hierarchy", Keywords = "Climb,Hang,Ceiling", NodeColor = "0 1 1"))
struct FRigUnit_RogueClimbSuspendedIdle : public FRigUnit_HighlevelBaseMutable
{
	GENERATED_BODY()

	RIGVM_METHOD()
	virtual void Execute() override;

	UPROPERTY(meta = (Input))
	FVector LeftPalm = FVector::ZeroVector;

	UPROPERTY(meta = (Input))
	FVector RightPalm = FVector::ZeroVector;

	UPROPERTY(meta = (Input))
	FVector GravityUp = FVector::UpVector;

	// Forward preserves the wall's shoulder order. Offsets describe the support pose independently of hand IK.
	UPROPERTY(meta = (Input))
	FVector HangForward = FVector::ZeroVector;

	UPROPERTY(meta = (Input))
	FVector LeftHangOffset = FVector::ZeroVector;

	UPROPERTY(meta = (Input))
	FVector RightHangOffset = FVector::ZeroVector;

	UPROPERTY(meta = (Input))
	FRogueHangPhysicsModelDrive HangDrive;

	UPROPERTY(meta = (Input, ClampMin = "0", ClampMax = "1"))
	float Weight = 0.0f;

	UPROPERTY(meta = (Input, ClampMin = "0", ClampMax = "30", Units = "Degrees"))
	float ClavicleLift = 22.0f;

	UPROPERTY(meta = (Input, ClampMin = "0", ClampMax = "90", Units = "Degrees"))
	float WristTilt = 70.0f;

	// Fallback pitch when previewing the pose without a Mover hang drive.
	UPROPERTY(meta = (Input, ClampMin = "0", ClampMax = "40", Units = "Degrees"))
	float HeadLift = 20.0f;

	UPROPERTY(meta = (Input, ClampMin = "90", ClampMax = "179", Units = "Degrees"))
	float ElbowAngle = 164.0f;

	// Feed the downstream arm effectors even on frames without suspension.
	UPROPERTY(meta = (Output))
	FVector LeftGripTarget = FVector::ZeroVector;

	UPROPERTY(meta = (Output))
	FVector RightGripTarget = FVector::ZeroVector;

	UPROPERTY()
	FRogueHangPhysicsState Swing;

	// Local-space offsets from the last live knee clearance solve.
	UPROPERTY()
	FQuat LeftKneeClearance = FQuat::Identity;

	UPROPERTY()
	FQuat RightKneeClearance = FQuat::Identity;

	// Settled leg rotations relative to their parents, carried through the slot handoff.
	UPROPERTY()
	TArray<FQuat> GroundLegPose;

	UPROPERTY()
	float LookYaw = 0.f;

	UPROPERTY()
	float LookYawRate = 0.f;
};
