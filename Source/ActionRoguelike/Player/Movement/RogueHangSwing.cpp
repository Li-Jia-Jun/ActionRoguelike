#include "RogueHangSwing.h"

#include "RogueClimbHang.h"
#include "RogueHangTrace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueHangSwing)

namespace RogueHangSwing
{
	// Centimeters, kilograms and seconds. The equivalent masses include the limbs.
	// Match the rig's float delta so a nominal 60 Hz frame takes four substeps.
	constexpr float MaxStep = 1.0f / 240.0f;
	constexpr double ChestMass = 31.0, HipMass = 42.0, Total = ChestMass + HipMass;
	constexpr double Inertia = 16500.0;
	constexpr double Gravity = 980.0, ArmSpring = 17600.0;

	// Chest velocity damping rates (1/s). Body Swing Damping scales only the horizontal rate.
	constexpr double ChestVerticalDampingRate = 1.1;
	constexpr double ChestHorizontalDampingRate = 5.5;

	// Torso spring (N m/rad) and damping (N m s/rad). The gains scale the profile setting.
	constexpr double BaseAngularStiffness = 900.0;
	constexpr double AngularStiffnessGain = 660.0;
	constexpr double UnbracedStiffnessScale = 0.5;
	constexpr double BaseAngularDamping = 42.0;
	constexpr double AngularDampingGain = 57.0;

	// Torque has two powers of length. The solver uses kg cm^2/s^2 to match Inertia.
	constexpr double CentimetersPerMeter = 100.0;
	constexpr double NewtonMetersToSolverTorque = CentimetersPerMeter * CentimetersPerMeter;

	// Signed change in relaxed arm length, measured from this rig's two-hand rest.
	// A small pull unloads the free hand. The reach pose shares the lateral distance between arms.
	double ArmLength(const FRogueHangPhysicsModelDrive& Drive, bool bLead, double Rest, double Catch)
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

	// Simulate one substep. Apply forces and torques, move the chest and hip,
	// enforce spine and arm lengths, then let the thighs follow the hip.
	void Integrate(FRogueHangPhysicsState& S, const FRogueHangPhysicsModelFrame& Frame, const FVector* Wrist, const FVector* Speed,
		const FRogueHangPhysicsModelDrive& Drive, double Step)
	{
		// Brace during the reach, relax through the pull and follow, then damp the remaining swing.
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

		// Damp motion relative to the loaded grips so a moving ceiling can carry the body.
		const FVector SupportVelocity = Drive.Supports(0) && Drive.Supports(1)
			? (Speed[0] + Speed[1]) * 0.5 : Speed[Drive.Supports(0) ? 0 : 1];
		const FVector RelativeChestVelocity = S.ChestVelocity - SupportVelocity;
		const double DownSpeed = FVector::DotProduct(RelativeChestVelocity, Down);
		const FVector HorizontalVelocity = FVector::VectorPlaneProject(RelativeChestVelocity, Down);
		const double DownAcceleration = Gravity - ChestVerticalDampingRate * DownSpeed;
		const FVector HorizontalAcceleration = -HorizontalVelocity * (ChestHorizontalDampingRate * SwingDamping);
		FVector Force = ChestMass * (Down * DownAcceleration + HorizontalAcceleration);

		// The spring restores the neutral chest orientation. Damping opposes rotation.
		const double AngularStiffness = BaseAngularStiffness
			+ AngularStiffnessGain * Drive.TorsoAngularStiffness * (UnbracedStiffnessScale + Brace);
		const double AngularDamping = BaseAngularDamping + AngularDampingGain * Drive.TorsoAngularStiffness;
		const FVector SpringTorque = -AngularStiffness * S.ChestAngle;
		const FVector DampingTorque = -AngularDamping * S.Spin;
		FVector Torque = NewtonMetersToSolverTorque * (SpringTorque + DampingTorque);

		// Each supporting arm pulls at its shoulder, so it can both move and rotate the chest.
		// Scale damping with the square root of stiffness to keep the damping ratio stable.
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
			// Evaluate the spring at the same instant as the chest. The reach constraint
			// below uses the end wrist after the chest has also advanced.
			const FVector StartWrist = Wrist[Side] - Speed[Side] * Step;
			const FVector Delta = StartWrist - S.Chest - Lever;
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

		// The spine resists hip lag with equal and opposite forces on the chest and hip.
		const FVector Axis = (S.Hip - S.Chest).GetSafeNormal();
		const FVector Bend = FVector::VectorPlaneProject(Down * ((40.0 + 200.0 * Drive.SpineStiffness * Brace) * Frame.SpineLength)
			- (S.HipVelocity - S.ChestVelocity) * (27.0 + 106.0 * SpineDamping), Axis);
		const FVector PrevHipVelocity = S.HipVelocity;
		const FVector HipRelative = S.HipVelocity - SupportVelocity;
		const FVector HipVertical = Down * (HipRelative | Down);
		const FVector HipDrag = HipRelative * (0.18 + 1.8 * Brake)
			+ 1.28 * ((HipRelative - HipVertical) * SwingDamping + HipVertical * VerticalDamping);

		// Update velocities first, then use them to advance positions and chest rotation.
		S.ChestVelocity += (Force - Bend) * (Step / ChestMass);
		S.HipVelocity += (Down * Gravity + Bend / HipMass - HipDrag) * Step;
		S.Spin += Torque * (Step / Inertia);
		S.Chest += S.ChestVelocity * Step;
		S.Hip += S.HipVelocity * Step;
		S.ChestAngle = (S.ChestAngle + S.Spin * Step).GetClampedToMaxSize(0.44);

		// Correcting the spine can stretch an arm and vice versa, so alternate the two checks.
		// At full reach, stop further extension without turning the correction into a kick.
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

		// Hip acceleration drives a visual spring shared by both thighs. It exerts no force on the hip.
		S.LegRate -= (15.7 * S.LegLean + 4.4 * S.LegRate) * Step
			+ (Down ^ (S.HipVelocity - PrevHipVelocity).GetClampedToMaxSize(25.0)) * 0.0115;
		S.LegLean = (S.LegLean + S.LegRate * Step).GetClampedToMaxSize(0.65);
	}
}

void FRogueHangPhysicsState::GetReachPose(const FRogueHangPhysicsModelFrame& Frame, int32 Lead, const FVector& LandingWrist, double Progress,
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

double FRogueHangPhysicsState::LiftForWrist(const FRogueHangPhysicsModelFrame::FArm& Arm, const FVector& Wrist, const FVector& Up) const
{
	const FVector Lever = FQuat::MakeFromRotationVector(ChestAngle).RotateVector(Arm.ShoulderOffset);
	const FVector Delta = Wrist - Chest - Lever;
	const double Remaining = FMath::Square(Arm.Span) - FVector::VectorPlaneProject(Delta, Up).SizeSquared();
	return Remaining > 0.0 ? FMath::Max(0.0, (Delta | Up) - FMath::Sqrt(Remaining)) : 0.0;
}

void FRogueHangPhysicsState::ApplyWallClearance(const FRogueHangPhysicsModelFrame& Frame, double DeltaTime,
	FVector& PoseChest, FVector& PoseHip)
{
	// Each pair stores normal displacement and its rate. Keep the small compliance
	// spring separate from the penetration limit so a fast retreat cannot launch the body.
	auto Correct = [DeltaTime](const FRogueHangContact& Plane, FVector2D& Spring, FVector& Position)
	{
		const double Gap = ((Position - Plane.Point) | Plane.Normal) - Plane.Radius;
		const double Target = FMath::Max(0.0, 2.5 - Gap);
		const double Minimum = FMath::Max(0.0, -1.0 - Gap);
		if (DeltaTime > 0.0)
		{
			FMath::CriticallyDampedSmoothing(Spring.X, Spring.Y, Target, 0.0, DeltaTime, 0.075);
		}
		// Limit a leftover offset as the wall recedes. It must never become an outward kick.
		Spring.X = FMath::Clamp(Spring.X, 0.0, Target + 2.5);
		if (Spring.X >= Target && Spring.Y > 0.0)
		{
			Spring.Y = 0.0;
		}
		Position += Plane.Normal * FMath::Max(Spring.X, Minimum);
	};
	Correct(Frame.Drive.Wall.ChestContact, ChestClearance, PoseChest);
	Correct(Frame.Drive.Wall.HipContact, HipClearance, PoseHip);
}

// Advance the persistent swing state by one rig evaluation. Handle new grips once,
// then sample the moving supports through the end of this rig evaluation.
void FRogueHangPhysicsState::Advance(const FRogueHangPhysicsModelFrame& Frame, double DeltaTime)
{
	using namespace RogueHangSwing;
	const FRogueHangPhysicsModelDrive& Drive = Frame.Drive;
	const FVector Current[] = { Frame.Arms[0].Wrist, Frame.Arms[1].Wrist };
	const auto& Wall = Drive.Wall;
	// Log the integrated state before wall clearance or IK can change the visible pose.
	int32 Steps = 0;
	double Step = 0.0;
	auto Trace = [&](const TCHAR* Event)
	{
		if (Wall.TraceId)
		{
			using namespace RogueHangTrace;
			// Keep the zero remainder for the trace analyzer's comparison with older captures.
			UE_LOG(LogTemp, Log, TEXT("[HangSim] id=%u event=%s rigDt=%.7f steps=%d stepDt=%.9f remainder=0 ")
				TEXT("wristL=%s wristR=%s restChest=%s simChest=%s simHip=%s simChestV=%s simHipV=%s momentum=%s angle=%s spin=%s spinMomentum=%s"),
				Wall.TraceId, Event, DeltaTime, Steps, Step, *Vec(Current[0]), *Vec(Current[1]), *Vec(Frame.RestChest),
				*Vec(Chest), *Vec(Hip), *Vec(ChestVelocity), *Vec(HipVelocity), *Vec(ChestVelocity * ChestMass + HipVelocity * HipMass),
				*Vec(ChestAngle), *Vec(Spin), *Vec(Spin * Inertia));
		}
	};
	if (Wall.bForced && Wall.bStarting && (!bActive || !PreviousDrive.Wall.bForced)
		&& DeltaTime > UE_SMALL_NUMBER && DeltaTime <= 0.1)
	{
		// The braced pose is from before the carry. Rewind just the wrist targets
		// by their respective anchor motions so the very first substep sees the jolt.
		*this = FRogueHangPhysicsState();
		bActive = true;
		Chest = Wall.Chest;
		Hip = Wall.Hip;
		ChestVelocity = Wall.ChestVelocity;
		HipVelocity = Wall.HipVelocity;
		PreviousLeft = Current[0] - Wall.LeftTravel;
		PreviousRight = Current[1] - Wall.RightTravel;
		PreviousDrive = Drive;
	}
	const FVector Old[] = { PreviousLeft, PreviousRight };

	// Start at rest on entry or after a discontinuity that would produce a false grip velocity.
	if (!bActive || DeltaTime > 0.1 || FVector::Dist(Old[0], Current[0]) > 55.0 || FVector::Dist(Old[1], Current[1]) > 55.0)
	{
		*this = FRogueHangPhysicsState();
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
		Trace(TEXT("reset"));
		return;
	}
	if (!FMath::IsFinite(DeltaTime) || DeltaTime <= UE_SMALL_NUMBER)
	{
		Trace(TEXT("paused"));
		return;
	}

	// Apply a requested test nudge once, even if this evaluation runs several physics steps.
	if (Drive.Nudge && PreviousDrive.Nudge != Drive.Nudge)
	{
		ChestVelocity += (Frame.Arms[1].ShoulderOffset - Frame.Arms[0].ShoulderOffset).GetSafeNormal()
			* (Drive.Nudge > 0 ? 172.0 : -172.0);
	}

	// Estimate grip velocities and capture each newly loaded arm's length at contact.
	FVector Speed[2];
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const bool bLanding = Drive.Supports(Side) && !PreviousDrive.Supports(Side);
		// Discard the free hand's approach speed on landing.
		Speed[Side] = bLanding ? FVector::ZeroVector : (Current[Side] - Old[Side]) / DeltaTime;
		if (bLanding)
		{
			if (PreviousDrive.IsReaching())
			{
				// Adopt the displayed pose once, without turning the reach into an impulse.
				GetReachPose(Frame, Side, Current[Side], 1.0, Chest, Hip);
			}
			const FVector Lever = FQuat::MakeFromRotationVector(ChestAngle).RotateVector(Frame.Arms[Side].ShoulderOffset);
			// Keep the lift needed to reach the new grip so the hips don't drop on contact.
			const FVector Lift = Frame.Up * LiftForWrist(Frame.Arms[Side], Current[Side], Frame.Up);
			Chest += Lift;
			Hip += Lift;
			CatchLength = FMath::Min(Frame.Arms[Side].Span, FVector::Dist(Chest + Lever, Current[Side]));
		}
	}

	// Split the full interval evenly so the last substep lands on the current wrists.
	Steps = FMath::CeilToInt32(DeltaTime / MaxStep);
	Step = DeltaTime / Steps;
	for (int32 Index = 1; Index <= Steps; ++Index)
	{
		const double T = static_cast<double>(Index) / Steps;
		// Interpolate existing supports and phase progress. A new grip starts at its landing point.
		FVector Wrist[2];
		for (int32 Side = 0; Side < 2; ++Side)
		{
			Wrist[Side] = PreviousDrive.Supports(Side) ? FMath::Lerp(Old[Side], Current[Side], T) : Current[Side];
		}
		FRogueHangPhysicsModelDrive Sample = Drive;
		Sample.Progress = FMath::Lerp(PreviousDrive.Phase == Drive.Phase ? PreviousDrive.Progress : 0.f, Drive.Progress, T);
		Integrate(*this, Frame, Wrist, Speed, Sample, Step);
	}

	// Keep the rig inputs for the next velocity estimate and support change.
	PreviousLeft = Current[0];
	PreviousRight = Current[1];
	PreviousDrive = Drive;
	Trace(Wall.bStarting ? TEXT("catch") : TEXT("step"));
}
