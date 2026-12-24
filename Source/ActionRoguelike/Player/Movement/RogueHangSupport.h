#pragma once

#include "RogueHangSwing.h"

namespace RogueHangSwing
{
	// Kilograms, centimeters and seconds. The equivalent masses include the limbs.
	constexpr double ChestMass = 31.0, HipMass = 42.0, Total = ChestMass + HipMass;
	constexpr double Inertia = 16500.0;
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

		FVector StartWrist(int32 Side) const { return Wrist[Side] - Speed[Side] * Dt; }
		FVector SupportVelocity() const
		{
			return Drive.Supports(0) && Drive.Supports(1)
				? (Speed[0] + Speed[1]) * 0.5 : Speed[Drive.Supports(0) ? 0 : 1];
		}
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
