#include "RogueHangSupport.h"

namespace RogueHangSwing
{
	static FVector ShoulderMidpoint(const FRogueHangPhysicsModelFrame& Frame)
	{
		return (Frame.Arms[0].ShoulderOffset + Frame.Arms[1].ShoulderOffset) * 0.5;
	}

	static FVector RestRod(const FRogueHangPhysicsModelFrame& Frame)
	{
		// A narrower pair needs more sideways reach even when hanging straight down.
		const auto& L = Frame.Arms[0];
		const auto& R = Frame.Arms[1];
		const FVector Rest = Frame.RestChest + ShoulderMidpoint(Frame) - (L.RestWrist + R.RestWrist) * 0.5;
		const FVector Bar = (R.ShoulderOffset - L.ShoulderOffset) * 0.5;
		const FVector Half = Bar - Frame.Drive.Wall.GripHalfOffset(Bar.GetSafeNormal());
		const FRodReach Reach = { { Rest - Half, Rest + Half }, { L.Span, R.Span } };
		return Rest + Reach.Correction();
	}

	// Tilt the chest-to-shoulders offset toward the pivot. This places the shoulder
	// line perpendicular to the rod, even beyond the free chest spring's roll limit.
	// The free spring stays available throughout a ceiling handover.
	FQuat FRodSupport::ShoulderRotation(const FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame,
		const FVector& ToPivot, double Weight)
	{
		if (Weight <= 0.0 || ToPivot.IsNearlyZero())
		{
			return FQuat::MakeFromRotationVector(S.ChestAngle);
		}
		const FVector Reference = ShoulderMidpoint(Frame).GetSafeNormal(UE_SMALL_NUMBER, Frame.Up);
		const FQuat Tilt = Frame.Drive.Wall.IsCatch()
			? S.WallTilt(Frame, ToPivot.GetSafeNormal()) * FQuat::FindBetweenNormals(Reference, Frame.Up)
			: FQuat::FindBetweenNormals(Reference, ToPivot.GetSafeNormal());
		return Weight >= 1.0 ? Tilt : FQuat::Slerp(FQuat::MakeFromRotationVector(S.ChestAngle), Tilt, Weight);
	}

	// The rod can pivot and twist. Include both contributions when calculating
	// shoulder and sliding grip velocities for the two reach limits.
	FVector FRodSupport::ShoulderSpin(const FRogueHangPhysicsState& S, const FVector& ToPivot, const FSupportStep& Sample)
	{
		if (Sample.Drive.Wall.SupportWeight() <= 0.0)
		{
			return S.Spin;
		}
		FVector Rate = (ToPivot ^ (Sample.SupportVelocity() - S.ChestVelocity)) / FMath::Max(1.0, ToPivot.SizeSquared());
		if (Sample.Drive.Wall.IsCatch())
		{
			Rate += ToPivot.GetSafeNormal() * S.TwistRate;
		}
		return FMath::Lerp(S.Spin, Rate, Sample.Drive.Wall.SupportWeight());
	}

	FVector FRodSupport::RodVector(const FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame)
	{
		const FVector ToPivot = (Frame.Arms[0].Wrist + Frame.Arms[1].Wrist) * 0.5 - S.Chest;
		return ShoulderRotation(S, Frame, ToPivot, Frame.Drive.Wall.SupportWeight()).RotateVector(ShoulderMidpoint(Frame)) - ToPivot;
	}

	// Measure the braced length against the pre-carry grips. The first physics step
	// sees the wall's real motion without an impulse from changing the rest pose.
	void FRodSupport::BeginCatch(FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame)
	{
		const FVector ToPivot = (S.PreviousLeft + S.PreviousRight) * 0.5 - S.Chest;
		const FVector Lever = ShoulderRotation(S, Frame, ToPivot, Frame.Drive.Wall.SupportWeight()).RotateVector(ShoulderMidpoint(Frame));
		S.RodCatchOffset = (Lever - ToPivot).Size() - RestRod(Frame).Size();
	}

	// At full weight the spring pulls through the chest center. The shoulders
	// follow its axis kinematically, so there is no differential arm torque.
	FSupportForces FRodSupport::ComputeForces(const FRogueHangPhysicsState& S, const FSupportStep& Sample)
	{
		const double Weight = Sample.Drive.Wall.SupportWeight();
		const FVector ToPivot = Sample.Pivot() - Sample.SupportVelocity() * Sample.Dt - S.Chest;
		const FVector Lever = ShoulderRotation(S, Sample.Frame, ToPivot, Weight).RotateVector(ShoulderMidpoint(Sample.Frame));
		const FVector Rod = Lever - ToPivot;
		const FVector Axis = Rod.GetSafeNormal();
		const FVector Velocity = S.ChestVelocity + (ShoulderSpin(S, ToPivot, Sample) ^ Lever) - Sample.SupportVelocity();
		const FVector Rest = RestRod(Sample.Frame);
		const double Length = FMath::Max(0., Rest.Size() + S.RodCatchOffset - Sample.RodPull);

		// Two springs in parallel. Preload once for the full weight at the rest inclination.
		const double Stiffness = 2.0 * ArmSpring * Sample.Drive.ArmStiffness;
		const double Damping = Sample.RodSpringDamping();
		const double Load = Sample.Drive.TotalMass() * Gravity / FMath::Max(0.5, -(Rest.GetSafeNormal() | Sample.Frame.Up));
		const double Tension = Load + Stiffness * (Rod.Size() - Length) + Damping * (Velocity | Axis);
		const FVector Pull = -Axis * FMath::Clamp(Tension, 0.0, 2.0 * MaxArmPull);

		if (Weight >= 1.0)
		{
			return { Pull, FVector::ZeroVector };
		}
		const FSupportForces Arms = FArmSupport::ComputeForces(S, Sample);
		return { FMath::Lerp(Arms.Force, Pull, Weight), Arms.Torque * (1.0 - Weight) };
	}

	// Retract along the current swing direction. The limiting wrist may be moving
	// differently from the midpoint, and chest rotation changes the available radius.
	// At full reach, remove only enough radial speed to stop that arm from extending.
	void FRodSupport::SolveConstraint(FRogueHangPhysicsState& S, const FSupportStep& Sample)
	{
		const auto& Wall = Sample.Drive.Wall;
		const double Weight = Wall.SupportWeight();
		const FVector ToPivot = Sample.Pivot() - S.Chest;
		const FVector Mid = (Sample.Wrist[0] + Sample.Wrist[1]) * 0.5;
		const FQuat Rotation = ShoulderRotation(S, Sample.Frame, ToPivot, Weight);
		const FVector Spin = ShoulderSpin(S, ToPivot, Sample);
		// Under rod support the compact pair follows the shoulders. Only their rotation
		// contributes relative speed. Closing the hands and posing the wrists add no impulse.
		const FVector Bar = Sample.Frame.Arms[1].ShoulderOffset - Sample.Frame.Arms[0].ShoulderOffset;
		const FVector Right = Rotation.RotateVector(Bar.GetSafeNormal());
		const FVector Half = FMath::Lerp((Sample.Wrist[1] - Sample.Wrist[0]) * 0.5, Wall.GripHalfOffset(Right), Weight);
		const FVector HalfSpeed = FMath::Lerp((Sample.Speed[1] - Sample.Speed[0]) * 0.5, Wall.GripHalfOffset(Spin ^ Right), Weight);
		FVector Lever[2];
		FRodReach Reach;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const auto& Arm = Sample.Frame.Arms[Side];
			Lever[Side] = Rotation.RotateVector(Arm.ShoulderOffset);
			Reach.Arm[Side] = S.Chest + Lever[Side] - Mid - Wall.Turn.HandOffset(Side, Wall.GripNormal, Half);
			Reach.Span[Side] = Arm.Span;
		}

		// The reaching arm cannot shorten the rod or transmit a landing impulse.
		const int32 Free = !Wall.Turn.Supports(0) ? 0 : !Wall.Turn.Supports(1) ? 1 : INDEX_NONE;
		if (Free != INDEX_NONE)
		{
			Reach.Arm[Free] = Reach.Arm[1 - Free];
			Reach.Span[Free] = Reach.Span[1 - Free];
		}
		const FVector Delta = Reach.Correction();
		S.Chest += Delta;
		const FVector Axis = (Reach.Rod() + Delta).GetSafeNormal();
		double Outward = 0.0;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (Side == Free) { continue; }
			const FVector Arm = Reach.Arm[Side] + Delta;
			if (Arm.SizeSquared() < FMath::Square(Reach.Span[Side] - 0.01))
			{
				continue;
			}
			const FVector GripSpeed = Sample.SupportVelocity() + (Wall.Turn.Active() ? FVector::ZeroVector : Side == 0 ? -HalfSpeed : HalfSpeed);
			const FVector Relative = S.ChestVelocity + (Spin ^ Lever[Side]) - GripSpeed;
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
