#pragma once

#include "RogueHangSwing.h"

namespace RogueHangSwing
{
	// Kilograms, centimeters and seconds. The current drive supplies the two effective masses.
	constexpr double Gravity = 980.0, ArmSpring = 17600.0;
	constexpr double ArmDamping = 680.0, MaxArmPull = 210000.0;
	constexpr double MinWallGap = -1.0; // Allow one centimeter of visual overlap.

	// Wrist positions are at the end of this substep. Evaluate forces at the start and
	// project constraints at the end, using the same moving anchors for both.
	struct FSupportStep
	{
		const FRogueHangPhysicsModelFrame& Frame;
		const FRogueHangPhysicsModelDrive& Drive;
		const FVector* Wrist;
		const FVector* Speed;
		double Dt;
		// Current contraction of the rod spring, independent of reach and catch length.
		double RodPull = 0.;
		double TurnDelta = 0.;

		FVector Pivot() const
		{
			return Drive.AtSupport(Wrist) + (Drive.Wall.IsCatch()
				? Drive.Wall.Turn.SupportOffset(Drive.Wall.GripNormal) : FVector::ZeroVector);
		}

		FVector StartWrist(int32 Side) const { return Wrist[Side] - Speed[Side] * Dt; }
		FVector SupportVelocity() const { return Drive.AtSupport(Speed); }
		double ArmSpringDamping() const { return ArmDamping * FMath::Sqrt(Drive.ArmStiffness) * Drive.ArmDampingScale; }
		double RodSpringDamping() const { return 2.0 * ArmSpringDamping(); }
	};

	struct FSupportForces
	{
		FVector Force = FVector::ZeroVector;
		FVector Torque = FVector::ZeroVector;
	};

	void LimitShoulder(FRogueHangPhysicsState& S, const FSupportStep& Sample, bool bApplySpring);
	void LimitLegs(FRogueHangPhysicsState& S, const FSupportStep& Sample);

	// One sample per body sphere, frozen for the five constraint iterations.
	struct FSurfaceStep
	{
		struct FPlane
		{
			FVector Normal = FVector::ZeroVector;
			double Boundary = 0.0;
			double Speed = 0.0;
		};
		FPlane Chest, Abdomen, Hip;
		FSurfaceStep(const FRogueHangPhysicsState& S, const FSupportStep& Sample, double Alpha, double FrameDt);
		void Solve(FRogueHangPhysicsState& S, double Dt, bool bApplySpring) const;
	};

	// One spring and one reach limit per loaded arm during ceiling locomotion.
	struct FArmSupport
	{
		static FSupportForces ComputeForces(const FRogueHangPhysicsState& S, const FSupportStep& Sample);
		static void SolveConstraint(FRogueHangPhysicsState& S, const FSupportStep& Sample);
	};

	// Two secured grips on a moving wall support a single spring at the shoulder midpoint.
	struct FRodSupport
	{
		static FQuat ShoulderRotation(const FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame,
			const FVector& ToPivot, double Weight);
		static FVector ShoulderSpin(const FRogueHangPhysicsState& S, const FVector& ToPivot, const FSupportStep& Sample);
		static FVector RodVector(const FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame);
		static void BeginCatch(FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame);
		static FSupportForces ComputeForces(const FRogueHangPhysicsState& S, const FSupportStep& Sample);
		static void SolveConstraint(FRogueHangPhysicsState& S, const FSupportStep& Sample);
	};

	// Wrist-to-shoulder vectors in a common space. Their mean is the virtual rod.
	// Both the simulation and the displayed pose use this same reach envelope.
	struct FRodReach
	{
		FVector Arm[2];
		double Span[2];

		FVector Rod() const { return (Arm[0] + Arm[1]) * 0.5; }
		FVector Correction() const;
		FVector PoseCorrection(const FRogueHangWallDrive& Wall, const FVector& Chest, const FVector& Hip) const;
	};
}
