#include "RogueHangSwing.h"

#include "RogueClimbHang.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueHangSwing)

namespace RogueHangSwing
{
	// Centimeters, kilograms and seconds. The equivalent masses include the limbs.
	constexpr double Step = 1.0 / 240.0;
	constexpr double ChestMass = 31.0, HipMass = 42.0, Total = ChestMass + HipMass;
	constexpr double Inertia = 16500.0;
	constexpr double Gravity = 980.0, ArmSpring = 17600.0;

	// Signed change in relaxed arm length, measured from this rig's two-hand rest.
	// A small pull unloads the free hand. The reach pose shares the lateral distance between arms.
	double ArmLength(const FRogueHangDrive& Drive, bool bLead, double Rest, double Catch)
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

	void Integrate(FRogueHangSwing& S, const FRogueHangFrame& Frame, const FVector* Wrist, const FVector* Speed,
		const FRogueHangDrive& Drive)
	{
		const FVector Down = -Frame.Up;
		const double Progress = Drive.Progress;
		double Brace = 1.0;
		switch (Drive.Phase)
		{
		case ERogueHangPhase::Pull: Brace -= 0.9 * Progress; break;
		case ERogueHangPhase::Follow: Brace = 0.1; break;
		case ERogueHangPhase::Settle: Brace = 0.1 + 0.9 * Progress; break;
		default: break;
		}
		const double PhaseDamping = (0.4 + 0.6 * Brace)
			* (Drive.Phase == ERogueHangPhase::Settle ? 1.0 + 0.58 * Progress : 1.0);
		const double SwingDamping = (0.71 + 0.75 * Drive.BodySwingDamping) * PhaseDamping;
		const double SpineDamping = (0.71 + 0.75 * Drive.SpineStiffness) * PhaseDamping;
		const double VerticalDamping = (0.71 + 0.75 * 0.30) * PhaseDamping;
		// Start braking the hips as the trailing hand closes, before two-hand support returns.
		const double Brake = Drive.Phase == ERogueHangPhase::Follow ? Progress :
			(Drive.Phase == ERogueHangPhase::Settle ? 1.0 - Progress : 0.0);
		const FVector Carry = Drive.Supports(0) && Drive.Supports(1)
			? (Speed[0] + Speed[1]) * 0.5 : Speed[Drive.Supports(0) ? 0 : 1];
		const FVector Relative = S.ChestVelocity - Carry;
		const FVector PrevHipVelocity = S.HipVelocity;
		FVector Force = ChestMass * (Down * (Gravity - 1.1 * (Relative | Down))
			- FVector::VectorPlaneProject(Relative, Down) * (5.5 * SwingDamping));
		FVector Torque = -10000.0 * ((900.0 + 660.0 * Drive.TorsoAngularStiffness * (0.5 + Brace)) * S.ChestAngle
			+ (42.0 + 57.0 * Drive.TorsoAngularStiffness) * S.Spin);
		// Keep the damping ratio stable as the arm spring changes stiffness.
		const double ArmDamping = 680.0 * FMath::Sqrt(Drive.ArmStiffness);
		const FQuat Rotation = FQuat::MakeFromRotationVector(S.ChestAngle);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (!Drive.Supports(Side))
			{
				continue;
			}
			const auto& Arm = Frame.Arms[Side];
			const FVector Lever = Rotation.RotateVector(Arm.ShoulderOffset);
			const FVector Delta = Wrist[Side] - S.Chest - Lever;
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
			const double Preload = Total * Gravity * 0.5 / (Stiffness * FMath::Max(0.5, RestDelta.GetSafeNormal() | Frame.Up));
			// The forward catch starts under full load. An unloaded spring would let
			// the chest drop until the elbow hit its hard limit.
			const bool bTransfer = Drive.bForwardTransfer && Drive.Phase == ERogueHangPhase::Pull;
			const double Catch = bTransfer ? S.CatchLength - 2.0 * Preload : S.CatchLength;
			const double Length = ArmLength(Drive, bLead, RestDelta.Size() - Preload, Catch);
			const double Closing = (S.ChestVelocity + (S.Spin ^ Lever) - Speed[Side]) | N;
			const FVector Pull = N * FMath::Clamp(Stiffness * (Delta.Size() - Length) - ArmDamping * Closing, 0.0, 210000.0);
			Force += Pull;
			// Brace against support-side roll as the free shoulder extends for the catch.
			const double Counter = Drive.Phase == ERogueHangPhase::Reach ? Progress : (bTransfer ? 1.0 - Progress : 0.0);
			Torque += (Lever ^ Pull) * (1.0 - Counter);
		}

		// A damped bend resists the hips lagging the chest. Its equal and opposite forces
		// cannot create travel. All sideways drive comes from the loaded shoulders.
		const FVector Axis = (S.Hip - S.Chest).GetSafeNormal();
		const FVector Bend = FVector::VectorPlaneProject(Down * ((40.0 + 200.0 * Drive.SpineStiffness * Brace) * Frame.SpineLength)
			- (S.HipVelocity - S.ChestVelocity) * (27.0 + 106.0 * SpineDamping), Axis);
		const FVector HipRelative = S.HipVelocity - Carry;
		const FVector HipVertical = Down * (HipRelative | Down);
		const FVector HipDrag = HipRelative * (0.18 + 1.8 * Brake)
			+ 1.28 * ((HipRelative - HipVertical) * SwingDamping + HipVertical * VerticalDamping);
		S.ChestVelocity += (Force - Bend) * (Step / ChestMass);
		S.HipVelocity += (Down * Gravity + Bend / HipMass - HipDrag) * Step;
		S.Spin += Torque * (Step / Inertia);
		S.Chest += S.ChestVelocity * Step;
		S.Hip += S.HipVelocity * Step;
		S.ChestAngle = (S.ChestAngle + S.Spin * Step).GetClampedToMaxSize(0.44);

		// Alternate the fixed spine length and unilateral arm limits. Remove only separating
		// speed at a taut arm. Converting the position correction to a velocity would kick
		// the torso when a grip lands beyond the current reach.
		for (int32 Iteration = 0; Iteration < 5; ++Iteration)
		{
			const FVector Spine = S.Hip - S.Chest;
			const FVector Along = Spine.GetSafeNormal();
			const FVector Error = Spine - Along * Frame.SpineLength;
			const FVector Drift = Along * ((S.HipVelocity - S.ChestVelocity) | Along);
			S.Chest += Error * (HipMass / Total);
			S.Hip -= Error * (ChestMass / Total);
			S.ChestVelocity += Drift * (HipMass / Total);
			S.HipVelocity -= Drift * (ChestMass / Total);
			for (int32 Side = 0; Side < 2; ++Side)
			{
				if (!Drive.Supports(Side))
				{
					continue;
				}
				const auto& Arm = Frame.Arms[Side];
				const FVector Lever = FQuat::MakeFromRotationVector(S.ChestAngle).RotateVector(Arm.ShoulderOffset);
				const FVector Offset = S.Chest + Lever - Wrist[Side];
				const double Excess = Offset.Size() - Arm.Span;
				if (Excess < -0.01)
				{
					continue;
				}
				const FVector N = Offset.GetSafeNormal();
				const FVector Moment = Lever ^ N;
				const double Mass = 1.0 / (1.0 / ChestMass + Moment.SizeSquared() / Inertia);
				const double Correction = Mass * FMath::Max(0.0, Excess);
				const double Impulse = Mass * FMath::Max(0.0, ((S.ChestVelocity - Speed[Side]) | N) + (Moment | S.Spin));
				S.Chest -= N * (Correction / ChestMass);
				S.ChestAngle -= Moment * (Correction / Inertia);
				S.ChestVelocity -= N * (Impulse / ChestMass);
				S.Spin -= Moment * (Impulse / Inertia);
			}
		}
		// Legs trail the pelvis without applying a second force to the body.
		S.LegRate -= (15.7 * S.LegLean + 4.4 * S.LegRate) * Step
			+ (Down ^ (S.HipVelocity - PrevHipVelocity).GetClampedToMaxSize(25.0)) * 0.0115;
		S.LegLean = (S.LegLean + S.LegRate * Step).GetClampedToMaxSize(0.65);
	}
}

void FRogueHangSwing::GetReachPose(const FRogueHangFrame& Frame, int32 Lead, const FVector& LandingWrist, double Progress,
	FVector& OutChest, FVector& OutHip) const
{
	// Plan the shoulder position at contact. A purely vertical correction would turn
	// a wide step into a deep pull-up.
	const auto& Moving = Frame.Arms[Lead];
	const auto& Planted = Frame.Arms[1 - Lead];
	const FQuat Rotation = FQuat::MakeFromRotationVector(ChestAngle);
	const FVector A = LandingWrist - Chest - Rotation.RotateVector(Moving.ShoulderOffset);
	const FVector B = Planted.Wrist - Chest - Rotation.RotateVector(Planted.ShoulderOffset);
	const FVector Down = -Frame.Up;
	FVector Catch;
	if (Frame.Drive.bForwardTransfer)
	{
		// Aim along the horizontal line between the two shoulder targets. Seeking the
		// lowest two-arm pose here would slide the chest back and forth as it rolls.
		// Stay near the rear hold for short steps. Allow about 2 cm more rise than
		// a centred catch for longer steps, leaving a little bend in the new arm.
		const FVector Back = FVector::VectorPlaneProject(B - A, Frame.Up);
		constexpr double ExtraRiseCm = 2.0;
		const double Radius = FMath::Sqrt(0.25 * Back.SizeSquared() + 2.0 * Moving.Span * ExtraRiseCm);
		const FVector Target = FVector::VectorPlaneProject(A, Frame.Up) + (Back * 0.8).GetClampedToMaxSize(Radius);
		const double Lift = FMath::Max(LiftForWrist(Moving, LandingWrist - Target, Frame.Up),
			LiftForWrist(Planted, Planted.Wrist - Target, Frame.Up));
		const double ElbowSlackCm = FMath::Min(Frame.Drive.ArmContraction, 1.f);
		Catch = Target + Frame.Up * (Lift + ElbowSlackCm);
	}
	else if (!RogueClimbHang::LowestInTwoBallsAndHalfSpace(A, Moving.Span, B, Planted.Span, Down,
		FMath::Max(A | Down, B | Down), Down, Catch))
	{
		OutChest = Chest;
		OutHip = Hip;
		return;
	}
	// Preserve any active pull above the minimum height. Let the pelvis trail most of the
	// horizontal transfer, keeping the spine at its simulated length.
	const FVector Across = FVector::VectorPlaneProject(Catch, Frame.Up) * Progress;
	const FVector Axis = (Hip - Chest - Across * 0.65).GetSafeNormal();
	OutChest = Chest + Across + Frame.Up * (FMath::Max(0.0, Catch | Frame.Up) * Progress);
	OutHip = OutChest + Axis * Frame.SpineLength;
}

double FRogueHangSwing::LiftForWrist(const FRogueHangFrame::FArm& Arm, const FVector& Wrist, const FVector& Up) const
{
	const FVector Lever = FQuat::MakeFromRotationVector(ChestAngle).RotateVector(Arm.ShoulderOffset);
	const FVector Delta = Wrist - Chest - Lever;
	const double Remaining = FMath::Square(Arm.Span) - FVector::VectorPlaneProject(Delta, Up).SizeSquared();
	return Remaining > 0.0 ? FMath::Max(0.0, (Delta | Up) - FMath::Sqrt(Remaining)) : 0.0;
}

void FRogueHangSwing::Advance(const FRogueHangFrame& Frame, double DeltaTime)
{
	using namespace RogueHangSwing;
	const FRogueHangDrive& Drive = Frame.Drive;
	const FVector Old[] = { PreviousLeft, PreviousRight };
	const FVector Current[] = { Frame.Arms[0].Wrist, Frame.Arms[1].Wrist };
	if (!bActive || DeltaTime > 0.1 || FVector::Dist(Old[0], Current[0]) > 55.0 || FVector::Dist(Old[1], Current[1]) > 55.0)
	{
		*this = FRogueHangSwing();
		bActive = true;
		Chest = Frame.RestChest;
		Hip = Chest - Frame.Up * Frame.SpineLength;
		// The rig may resume after a hitch partway through a catch, with no prior flight sample.
		const bool bCatchingLead = Drive.Phase != ERogueHangPhase::Settle;
		const auto& CatchArm = Frame.Arms[bCatchingLead == Drive.bRightLeads ? 1 : 0];
		CatchLength = FMath::Min(CatchArm.Span, FVector::Dist(Chest + CatchArm.ShoulderOffset, CatchArm.Wrist));
		PreviousDrive = Drive;
		PreviousLeft = Current[0];
		PreviousRight = Current[1];
		return;
	}
	if (DeltaTime <= UE_SMALL_NUMBER)
	{
		return;
	}
	if (Drive.Nudge && PreviousDrive.Nudge != Drive.Nudge)
	{
		ChestVelocity += (Frame.Arms[1].ShoulderOffset - Frame.Arms[0].ShoulderOffset).GetSafeNormal()
			* (Drive.Nudge > 0 ? 172.0 : -172.0);
	}
	FVector Speed[2];
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const bool bLanding = Drive.Supports(Side) && !PreviousDrive.Supports(Side);
		// The speed of the arriving palm is not the speed of the surface under it.
		Speed[Side] = bLanding ? FVector::ZeroVector : (Current[Side] - Old[Side]) / DeltaTime;
		if (bLanding)
		{
			if (PreviousDrive.IsReaching())
			{
				// Adopt the displayed pose once, without turning the reach into an impulse.
				GetReachPose(Frame, Side, Current[Side], 1.0, Chest, Hip);
			}
			const FVector Lever = FQuat::MakeFromRotationVector(ChestAngle).RotateVector(Frame.Arms[Side].ShoulderOffset);
			// The free wrist could already require a vertical reach correction in the displayed
			// pose. On contact retain that lift, otherwise the new constraint rolls the chest
			// to fit and the hips drop by the whole correction in one frame. Preserve momentum.
			const FVector Lift = Frame.Up * LiftForWrist(Frame.Arms[Side], Current[Side], Frame.Up);
			Chest += Lift;
			Hip += Lift;
			CatchLength = FMath::Min(Frame.Arms[Side].Span, FVector::Dist(Chest + Lever, Current[Side]));
		}
	}
	Remainder += DeltaTime;
	while (Remainder >= Step)
	{
		Remainder -= Step;
		const double T = 1.0 - Remainder / DeltaTime;
		FVector Wrist[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Wrist[Side] = PreviousDrive.Supports(Side) ? FMath::Lerp(Old[Side], Current[Side], T) : Current[Side];
		}
		FRogueHangDrive Sample = Drive;
		Sample.Progress = FMath::Lerp(PreviousDrive.Phase == Drive.Phase ? PreviousDrive.Progress : 0.f, Drive.Progress, T);
		Integrate(*this, Frame, Wrist, Speed, Sample);
	}
	PreviousLeft = Current[0];
	PreviousRight = Current[1];
	PreviousDrive = Drive;
}
