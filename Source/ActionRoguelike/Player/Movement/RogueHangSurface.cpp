#include "RogueHangSupport.h"

namespace RogueHangSwing
{
	// Interpolate the two sampled tangent planes, measuring their motion at the SAME
	// point. Sliding the sample along a stationary plane must produce zero speed.
	FSurfaceStep::FSurfaceStep(const FRogueHangPhysicsState& S, const FSupportStep& Sample, double Alpha, double FrameDt)
	{
		const auto& Old = S.PreviousDrive.Wall;
		const auto& Now = Sample.Drive.Wall;
		auto Build = [&](FPlane& Out, const FRogueHangContact& A, const FRogueHangContact& B, const FVector& Center)
		{
			if (!B.bConstrain)
			{
				return;
			}
			const double End = (B.Point - Center) | B.Normal;
			const double Carry = Sample.SupportVelocity() | B.Normal;
			const bool bContinuous = A.bConstrain && (A.Normal | B.Normal) > 0.5;
			const double Start = bContinuous ? ((A.Point - Center) | A.Normal) : End - Carry * FrameDt;
			Out.Normal = bContinuous ? FMath::Lerp(A.Normal, B.Normal, Alpha).GetSafeNormal() : B.Normal;
			Out.Speed = (End - Start) / FrameDt;
			Out.Boundary = (Center | Out.Normal) + FMath::Lerp(Start, End, Alpha) + B.Radius;
		};
		Build(Chest, Old.ChestContact, Now.ChestContact, S.Chest);
		Build(Abdomen, Old.AbdomenContact, Now.AbdomenContact, (S.Chest + S.Hip) * 0.5);
		Build(Hip, Old.HipContact, Now.HipContact, S.Hip);
	}

	// No restitution. Soften the last few cm, then discard only inward motion relative
	// to the skin. The abdomen is the midpoint of the spine, not another mass.
	void FSurfaceStep::Solve(FRogueHangPhysicsState& S, double Dt, bool bApplySpring) const
	{
		auto Project = [&](const FPlane& Plane, FVector& Position, FVector& Velocity)
		{
			const FVector& N = Plane.Normal;
			const double Gap = (Position | N) - Plane.Boundary;
			constexpr double Cushion = 3.0;
			if (Gap >= Cushion || N.IsZero())
			{
				return;
			}
			const double NormalSpeed = (Velocity | N) - Plane.Speed;
			if (Gap <= MinWallGap)
			{
				Position += N * (MinWallGap - Gap);
				Velocity -= N * FMath::Min(0.0, NormalSpeed);
			}
			else if (bApplySpring && NormalSpeed < 0.0)
			{
				constexpr double Frequency = 30.0;
				const double Compression = Cushion - Gap;
				const double ForcePerMass = Frequency * (Frequency * Compression - 2.0 * NormalSpeed);
				Velocity += N * FMath::Min(-NormalSpeed, ForcePerMass * Dt);
			}
		};
		Project(Chest, S.Chest, S.ChestVelocity);
		Project(Hip, S.Hip, S.HipVelocity);
		if (!Abdomen.Normal.IsZero())
		{
			const FVector P = (S.Chest + S.Hip) * 0.5;
			const FVector V = (S.ChestVelocity + S.HipVelocity) * 0.5;
			FVector Corrected = P, Speed = V;
			Project(Abdomen, Corrected, Speed);
			S.Chest += Corrected - P;
			S.Hip += Corrected - P;
			S.ChestVelocity += Speed - V;
			S.HipVelocity += Speed - V;
		}
	}
}
