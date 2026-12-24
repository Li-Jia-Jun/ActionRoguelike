#include "RogueHangSupport.h"

namespace RogueHangSwing
{
	static FVector ShoulderMidpoint(const FRogueHangPhysicsModelFrame& Frame)
	{
		return (Frame.Arms[0].ShoulderOffset + Frame.Arms[1].ShoulderOffset) * 0.5;
	}

	static FVector RestRod(const FRogueHangPhysicsModelFrame& Frame)
	{
		return Frame.RestChest + ShoulderMidpoint(Frame) - (Frame.Arms[0].RestWrist + Frame.Arms[1].RestWrist) * 0.5;
	}

	FVector FRodSupport::RodVector(const FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame)
	{
		const FVector Lever = FQuat::MakeFromRotationVector(S.ChestAngle).RotateVector(ShoulderMidpoint(Frame));
		return S.Chest + Lever - (Frame.Arms[0].Wrist + Frame.Arms[1].Wrist) * 0.5;
	}

	// Measure the braced length against the pre-carry grips. The first physics step
	// sees the wall's real motion without an impulse from changing the rest pose.
	void FRodSupport::BeginCatch(FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame)
	{
		const FVector Pivot = (S.PreviousLeft + S.PreviousRight) * 0.5;
		const FVector Lever = FQuat::MakeFromRotationVector(S.ChestAngle).RotateVector(ShoulderMidpoint(Frame));
		S.RodCatchOffset = (S.Chest + Lever - Pivot).Size() - RestRod(Frame).Size();
	}

	// The midpoint spring replaces the combined arm pull. Keep the torque due
	// to unequal loads at the two shoulders and apply the new load at their center.
	FSupportForces FRodSupport::ComputeForces(const FRogueHangPhysicsState& S, const FSupportStep& Sample)
	{
		const FVector Lever = FQuat::MakeFromRotationVector(S.ChestAngle).RotateVector(ShoulderMidpoint(Sample.Frame));
		const FVector Pivot = (Sample.StartWrist(0) + Sample.StartWrist(1)) * 0.5;
		const FVector Rod = S.Chest + Lever - Pivot;
		const FVector Axis = Rod.GetSafeNormal();
		const FVector Velocity = S.ChestVelocity + (S.Spin ^ Lever) - Sample.SupportVelocity();
		const FVector Rest = RestRod(Sample.Frame);
		const double Length = Rest.Size() + S.RodCatchOffset;

		// Two springs in parallel. Preload once for the full weight at the rest inclination.
		const double Stiffness = 2.0 * ArmSpring * Sample.Drive.ArmStiffness;
		const double Damping = 2.0 * ArmDamping * FMath::Sqrt(Sample.Drive.ArmStiffness);
		const double Load = Total * Gravity / FMath::Max(0.5, -(Rest.GetSafeNormal() | Sample.Frame.Up));
		const double Tension = Load + Stiffness * (Rod.Size() - Length) + Damping * (Velocity | Axis);
		const FVector Pull = -Axis * FMath::Clamp(Tension, 0.0, 2.0 * MaxArmPull);

		const FSupportForces Arms = FArmSupport::ComputeForces(S, Sample);
		const FVector DifferentialTorque = Arms.Torque - (Lever ^ Arms.Force);
		const FVector Torque = DifferentialTorque + (Lever ^ Pull);
		// One load and one reach constraint per substep. A ceiling catch keeps
		// integrating the same masses as their support changes in either direction.
		const double Weight = Sample.Drive.Wall.bForced ? 1.0 : Sample.Drive.Wall.RodWeight;
		return { FMath::Lerp(Arms.Force, Pull, Weight), FMath::Lerp(Arms.Torque, Torque, Weight) };
	}

	// Retract along the current swing direction. The limiting wrist may be moving
	// differently from the midpoint, and chest rotation changes the available radius.
	// At full reach, remove only enough radial speed to stop that arm from extending.
	void FRodSupport::SolveConstraint(FRogueHangPhysicsState& S, const FSupportStep& Sample)
	{
		const FQuat Rotation = FQuat::MakeFromRotationVector(S.ChestAngle);
		FVector Lever[2];
		FRodReach Reach;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const auto& Arm = Sample.Frame.Arms[Side];
			Lever[Side] = Rotation.RotateVector(Arm.ShoulderOffset);
			Reach.Arm[Side] = S.Chest + Lever[Side] - Sample.Wrist[Side];
			Reach.Span[Side] = Arm.Span;
		}

		const FVector Delta = Reach.Correction();
		S.Chest += Delta;
		const FVector Axis = (Reach.Rod() + Delta).GetSafeNormal();
		double Outward = 0.0;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FVector Arm = Reach.Arm[Side] + Delta;
			if (Arm.SizeSquared() < FMath::Square(Reach.Span[Side] - 0.01))
			{
				continue;
			}
			const FVector Relative = S.ChestVelocity + (S.Spin ^ Lever[Side]) - Sample.Speed[Side];
			const double Along = Arm | Axis;
			// At a grazing intersection a purely radial correction becomes
			// ill-conditioned. Bound its leverage for unusually wide catches.
			if (Along > 0.0)
			{
				Outward = FMath::Max(Outward, (Arm | Relative) / FMath::Max(Along, 0.25 * Reach.Span[Side]));
			}
		}
		S.ChestVelocity -= Axis * Outward;
	}

	static FVector ProjectArms(const FRodReach& Reach, FVector Delta)
	{
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FVector Offset = Reach.Arm[Side] + Delta;
			Delta += Offset.GetClampedToMaxSize(Reach.Span[Side]) - Offset;
		}
		return Delta;
	}

	// Along the current swing ray each wrist-to-shoulder vector is Axis * length
	// plus a fixed lateral offset. Intersect that ray with both reach spheres.
	FVector FRodReach::Correction() const
	{
		if (Arm[0].SizeSquared() <= FMath::Square(Span[0]) && Arm[1].SizeSquared() <= FMath::Square(Span[1]))
		{
			return FVector::ZeroVector;
		}

		const FVector Mid = Rod();
		const double Length = Mid.Size();
		const FVector Axis = Mid.GetSafeNormal();
		const FVector Half = (Arm[1] - Arm[0]) * 0.5;
		const double Along = Half | Axis;
		const double AcrossSq = Half.SizeSquared() - Along * Along;
		if (Half.SizeSquared() <= FMath::Square(FMath::Min(Span[0], Span[1])))
		{
			const double Left = FMath::Sqrt(FMath::Max(0.0, FMath::Square(Span[0]) - AcrossSq)) + Along;
			const double Right = FMath::Sqrt(FMath::Max(0.0, FMath::Square(Span[1]) - AcrossSq)) - Along;
			return Axis * (FMath::Min(Left, Right) - Length);
		}

		// An exceptionally wide catch can put the pivot outside one sphere. The
		// current ray may miss their intersection, so project locally instead.
		FVector Delta = FVector::ZeroVector;
		for (int32 Pass = 0; Pass < 8; ++Pass)
		{
			Delta = ProjectArms(*this, Delta);
		}
		return Delta;
	}

	// Shortening toward the grips can move the displayed torso back through the wall.
	// In that case project onto the local wall and reach limits, staying near the swing
	// instead of switching to the bottom of the reach spheres. Never feed this into physics.
	FVector FRodReach::PoseCorrection(const FRogueHangWallDrive& Wall, const FVector& Chest, const FVector& Hip) const
	{
		FVector Delta = Correction();
		if (Delta.IsZero())
		{
			return Delta;
		}

		auto KeepClear = [](const FRogueHangContact& Plane, const FVector& Position, FVector& Offset)
		{
			const double Gap = ((Position + Offset - Plane.Point) | Plane.Normal) - Plane.Radius;
			if (Plane.bConstrain && Gap < MinWallGap)
			{
				Offset += Plane.Normal * (MinWallGap - Gap);
			}
		};
		for (int32 Pass = 0; Pass < 8; ++Pass)
		{
			const FVector Start = Delta;
			KeepClear(Wall.ChestContact, Chest, Delta);
			KeepClear(Wall.AbdomenContact, (Chest + Hip) * 0.5, Delta);
			KeepClear(Wall.HipContact, Hip, Delta);
			if (Delta.Equals(Start, 0.001))
			{
				break;
			}
			Delta = ProjectArms(*this, Delta);
		}
		return Delta;
	}
}
