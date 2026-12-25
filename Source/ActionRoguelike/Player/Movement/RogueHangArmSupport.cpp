#include "RogueHangSupport.h"

namespace RogueHangSwing
{
	// Signed change in relaxed arm length, measured from this rig's two-hand rest.
	// A small pull unloads the free hand. The reach pose shares the lateral distance between arms.
	static double ArmLength(const FRogueHangPhysicsModelDrive& Drive, bool bLead, double Rest, double Catch)
	{
		const double T = Drive.Progress;
		// Scale active shortening only. Preserve the slack of an unloaded arm, the
		// actual length at contact, and the two-hand equilibrium under gravity.
		const double Prepare = Rest - 4.0 * Drive.ArmContraction;
		const double Reach = Rest - 5.6 * Drive.ArmContraction;
		const double Extended = Rest - 2.0 * Drive.ArmContraction;
		const double Pull = Rest - 4.4 * Drive.ArmContraction;
		const double Follow = Rest - 3.8 * Drive.ArmContraction;
		switch (Drive.Phase)
		{
		case ERogueHangPhase::Prepare:
			return FMath::Lerp(Rest, bLead ? Rest + 5.5 : Prepare, T);
		case ERogueHangPhase::Reach:
			// Keep the old arm loaded until the forward catch. Opening it during the
			// approach gives the chest a downward velocity just as support changes.
			return (Drive.bForwardTransfer || T < 0.5) ? FMath::Lerp(Prepare, Reach, FMath::SmoothStep(0.0, 0.5, T))
				: FMath::Lerp(Reach, Extended, FMath::SmoothStep(0.5, 1.0, T));
		case ERogueHangPhase::Pull:
			return bLead ? FMath::Lerp(Catch, Pull, T) : FMath::Lerp(Extended, Rest + 6.0, T);
		case ERogueHangPhase::Follow:
			return FMath::Lerp(Pull, Follow, T);
		case ERogueHangPhase::Settle:
			return FMath::Lerp(bLead ? Follow : Catch, Rest, FMath::Min(1.0, T * 1.6));
		default:
			return Rest;
		}
	}

	FSupportForces FArmSupport::ComputeForces(const FRogueHangPhysicsState& S, const FSupportStep& Sample)
	{
		const auto& Drive = Sample.Drive;
		const auto& Frame = Sample.Frame;
		const double Progress = Drive.Progress;
		FSupportForces Result;
		// Each supporting arm pulls at its shoulder, so it can both move and rotate the chest.
		// Scale damping with the square root of stiffness to keep the damping ratio stable.
		const double Damping = Sample.ArmSpringDamping();
		const FQuat Rotation = FQuat::MakeFromRotationVector(S.ChestAngle);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (!Drive.Supports(Side))
			{
				continue;
			}
			const auto& Arm = Frame.Arms[Side];
			const FVector Lever = Rotation.RotateVector(Arm.ShoulderOffset);
			const FVector Delta = Sample.StartWrist(Side) - S.Chest - Lever;
			const FVector N = Delta.GetSafeNormal();
			const FVector RestDelta = Arm.RestWrist - Frame.RestChest - Arm.ShoulderOffset;
			const bool bLead = (Side == 1) == Drive.bRightLeads;
			// Brace the supporting arm during preparation and ease it off during the transfer.
			double Support = 0.0;
			if (!bLead)
			{
				switch (Drive.Phase)
				{
				case ERogueHangPhase::Prepare: Support = Progress; break;
				case ERogueHangPhase::Reach: Support = 1.0; break;
				case ERogueHangPhase::Pull: Support = 1.0 - Progress; break;
				default: break;
				}
			}
			const double Stiffness = ArmSpring * Drive.ArmStiffness * (1.0 + 0.15 * Support);
			// Preload the spring with half the weight at rest, allowing for the arm's inclination.
			const double Preload = Drive.TotalMass() * Gravity * 0.5 / (Stiffness * FMath::Max(0.5, RestDelta.GetSafeNormal() | Frame.Up));
			// The forward catch starts under full load. An unloaded spring would let
			// the chest drop until the elbow hit its hard limit.
			const bool bTransfer = Drive.bForwardTransfer && Drive.Phase == ERogueHangPhase::Pull;
			const double Catch = bTransfer ? S.CatchLength - 2.0 * Preload : S.CatchLength;
			const double Length = ArmLength(Drive, bLead, RestDelta.Size() - Preload, Catch);
			const double Closing = (S.ChestVelocity + (S.Spin ^ Lever) - Sample.Speed[Side]) | N;
			const FVector Pull = N * FMath::Clamp(Stiffness * (Delta.Size() - Length) - Damping * Closing, 0.0, MaxArmPull);
			Result.Force += Pull;
			// Brace against support-side roll as the free shoulder extends for the catch.
			const double Counter = Drive.Phase == ERogueHangPhase::Reach ? Progress : (bTransfer ? 1.0 - Progress : 0.0);
			Result.Torque += (Lever ^ Pull) * (1.0 - Counter);
		}
		return Result;
	}

	// A full-length arm can still swing tangentially. Remove only the outward component
	// of the shoulder's relative velocity and share the correction with chest rotation.
	void FArmSupport::SolveConstraint(FRogueHangPhysicsState& S, const FSupportStep& Sample)
	{
		const double ChestMass = Sample.Drive.ChestMass;
		const double Inertia = Sample.Drive.ChestInertia();
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (!Sample.Drive.Supports(Side))
			{
				continue;
			}
			const auto& Arm = Sample.Frame.Arms[Side];
			const FVector Lever = FQuat::MakeFromRotationVector(S.ChestAngle).RotateVector(Arm.ShoulderOffset);
			const FVector Offset = S.Chest + Lever - Sample.Wrist[Side];
			const double Excess = Offset.Size() - Arm.Span;
			if (Excess < -0.01)
			{
				continue;
			}
			const FVector N = Offset.GetSafeNormal();
			const FVector Moment = Lever ^ N;
			const double Mass = 1.0 / (1.0 / ChestMass + Moment.SizeSquared() / Inertia);
			const double Correction = Mass * FMath::Max(0.0, Excess);
			const double Impulse = Mass * FMath::Max(0.0, ((S.ChestVelocity - Sample.Speed[Side]) | N) + (Moment | S.Spin));
			S.Chest -= N * (Correction / ChestMass);
			S.ChestAngle -= Moment * (Correction / Inertia);
			S.ChestVelocity -= N * (Impulse / ChestMass);
			S.Spin -= Moment * (Impulse / Inertia);
		}
	}
}
