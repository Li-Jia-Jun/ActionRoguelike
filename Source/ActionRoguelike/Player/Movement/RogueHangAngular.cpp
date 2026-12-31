#include "RogueHangSupport.h"

namespace RogueHangSwing
{
	// A cone lives in the parent segment's frame. Swing the character's forward
	// axis with that segment so a sideways swing never becomes a forward bend.
	struct FBend
	{
		FVector Direction;
		FVector Axis = FVector::ZeroVector;
		double Limit = 0.0;
		double Angle = 0.0;
		double Soft = 0.0;

		FBend(const FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame, const FRogueHangCone& Cone,
			const FVector& Parent, const FVector& Child, double AxialTwist = 0.)
			: Direction(Child)
		{
			const double Cos = Parent | Child;
			if (Cos >= 1.0 - UE_SMALL_NUMBER || Parent.IsZero() || Child.IsZero())
			{
				return;
			}
			const FQuat Tilt = Frame.Drive.Wall.IsCatch() ? S.WallTilt(Frame, -Parent) : FQuat::FindBetweenNormals(-Frame.Up, Parent);
			const FVector Forward = FQuat(-Parent, AxialTwist).RotateVector(Tilt.RotateVector(Frame.Forward));
			const FVector Tangent = (Child - Parent * Cos).GetSafeNormal(UE_SMALL_NUMBER, Forward);
			Angle = FMath::Acos(Cos);
			Limit = Cone.Angle(Forward | Tangent);
			Soft = Limit * Cone.SoftLimitStart;
			if (Angle > Soft)
			{
				Axis = Parent ^ Tangent;
				if (Angle > Limit)
				{
					Direction = Parent * FMath::Cos(Limit) + Tangent * FMath::Sin(Limit);
				}
			}
		}

		// Slow just the relative angular speed that drives the joint farther out.
		// The compliant part runs once per substep, the hard stop has no rebound.
		double Brake(double Outward, double Dt) const
		{
			if (Outward <= 0.0 || Angle <= Soft)
			{
				return 0.0;
			}
			if (Angle >= Limit)
			{
				return Outward;
			}
			const double Depth = (Angle - Soft) / (Limit - Soft);
			constexpr double Frequency = 22.0;
			return FMath::Min(Outward, Dt * Depth * Frequency * (2.0 * Outward + Frequency * (Angle - Soft)));
		}
	};

	void LimitShoulder(FRogueHangPhysicsState& S, const FSupportStep& Sample, bool bApplySpring)
	{
		// The rod always attaches at the shoulder midpoint. Its pivot moves
		// to the loaded grip. Arm springs instead attach to each shoulder.
		const auto& Frame = Sample.Frame;
		const int32 First = Sample.Drive.Wall.IsCatch() || Sample.Drive.Supports(0) ? 0 : 1;
		const int32 Last = Sample.Drive.Wall.IsCatch() || Sample.Drive.Supports(1) ? 1 : 0;
		const FVector Offset = (Frame.Arms[First].ShoulderOffset + Frame.Arms[Last].ShoulderOffset) * 0.5;
		const FVector ToPivot = Sample.Pivot() - S.Chest;
		const FQuat Rotation = FRodSupport::ShoulderRotation(S, Frame, ToPivot, Sample.Drive.Wall.SupportWeight());
		const FVector Lever = Rotation.RotateVector(Offset);
		const FVector Rod = Lever - ToPivot;
		const FVector Spine = S.Hip - S.Chest;
		const FBend Bend(S, Frame, Sample.Drive.Wall.Limits.Shoulder, Rod.GetSafeNormal(), Spine.GetSafeNormal());
		if (Bend.Axis.IsZero())
		{
			return;
		}
		const FVector Spin = FRodSupport::ShoulderSpin(S, ToPivot, Sample);
		const FVector RodVelocity = S.ChestVelocity + (Spin ^ Lever) - Sample.SupportVelocity();
		const FVector ParentRate = (Rod ^ RodVelocity) / FMath::Max(1.0, Rod.SizeSquared());
		const FVector ChildRate = (Spine ^ (S.HipVelocity - S.ChestVelocity)) / FMath::Max(1.0, Spine.SizeSquared());
		const double Brake = Bend.Brake((ChildRate - ParentRate) | Bend.Axis, bApplySpring ? Sample.Dt : 0.0);
		const FVector Limited = Bend.Direction * Frame.SpineLength;
		S.Hip = S.Chest + Limited;
		S.HipVelocity = S.ChestVelocity + ((ChildRate - Bend.Axis * Brake) ^ Limited);
	}

	void LimitLegs(FRogueHangPhysicsState& S, const FSupportStep& Sample)
	{
		// The thighs are visual. Restrict their shared offset without pushing back
		// on the hip or replacing either leg's authored local pose.
		const FVector Spine = S.Hip - S.Chest;
		const FVector Down = -Sample.Frame.Up;
		const FVector Legs = FQuat::MakeFromRotationVector(S.LegLean).RotateVector(Down);
		const FBend Bend(S, Sample.Frame, Sample.Drive.Wall.Limits.Pelvis, Spine.GetSafeNormal(), Legs, S.PelvisTwist);
		if (!Bend.Axis.IsZero())
		{
			const FVector SpineRate = (Spine ^ (S.HipVelocity - S.ChestVelocity)) / FMath::Max(1.0, Spine.SizeSquared());
			S.LegRate -= Bend.Axis * Bend.Brake((S.LegRate - SpineRate) | Bend.Axis, Sample.Dt);
			if (Bend.Angle > Bend.Limit)
			{
				S.LegLean = FQuat::FindBetweenNormals(Down, Bend.Direction).ToRotationVector();
			}
		}
	}
}
