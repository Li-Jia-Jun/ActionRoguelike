#include "RogueHangSwing.h"

#include "RogueClimbHang.h"
#include "RogueHangSupport.h"
#include "RogueHangTrace.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueHangSwing)

namespace RogueHangSwing
{
	// Match the rig's float delta so a nominal 60 Hz frame takes four substeps.
	constexpr float MaxStep = 1.0f / 240.0f;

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

	// Keep the chest and pelvis the same distance apart without adding net momentum.
	static void SolveSpineConstraint(FRogueHangPhysicsState& S, double SpineLength)
	{
		const FVector Spine = S.Hip - S.Chest;
		const FVector Along = Spine.GetSafeNormal();
		const FVector Error = Spine - Along * SpineLength;
		const FVector Drift = Along * ((S.HipVelocity - S.ChestVelocity) | Along);
		S.Chest += Error * (HipMass / Total);
		S.Hip -= Error * (ChestMass / Total);
		S.ChestVelocity += Drift * (HipMass / Total);
		S.HipVelocity -= Drift * (ChestMass / Total);
	}

	static void UpdateLegSwing(FRogueHangPhysicsState& S, const FVector& PrevHipVelocity, const FVector& Down, double Step)
	{
		// Hip acceleration drives a visual spring shared by both thighs. It exerts no force on the hip.
		S.LegRate -= (15.7 * S.LegLean + 4.4 * S.LegRate) * Step
			+ (Down ^ (S.HipVelocity - PrevHipVelocity).GetClampedToMaxSize(25.0)) * 0.0115;
		S.LegLean += S.LegRate * Step;
	}

	// The support model supplies the load and the reach constraint. Both act on the
	// same two masses, with one integration per substep and the same spine solve.
	template <typename TSupport>
	static void Integrate(FRogueHangPhysicsState& S, const FSupportStep& Sample, const FSurfaceStep& Surface)
	{
		const auto& Drive = Sample.Drive;
		const auto& Frame = Sample.Frame;
		const double Step = Sample.Dt;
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
		const FVector SupportVelocity = Sample.SupportVelocity();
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

		const FSupportForces Support = TSupport::ComputeForces(S, Sample);
		Force += Support.Force;
		Torque += Support.Torque;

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
			SolveSpineConstraint(S, Frame.SpineLength);
			LimitShoulder(S, Sample, Iteration == 0);
			Surface.Solve(S, Step, Iteration == 0);
			TSupport::SolveConstraint(S, Sample);
		}
		UpdateLegSwing(S, PrevHipVelocity, Down, Step);
		LimitLegs(S, Sample);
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
		if (!Plane.bConstrain)
		{
			Spring = FVector2D::ZeroVector;
			return;
		}
		const double Gap = ((Position - Plane.Point) | Plane.Normal) - Plane.Radius;
		const double Target = FMath::Max(0.0, 2.5 - Gap);
		const double Minimum = FMath::Max(0.0, RogueHangSwing::MinWallGap - Gap);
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

	// When the wall sweeps through both masses it can collapse the visible
	// spine and fold the arms past their IK limits. Let the lost length hang
	// down the wall instead of amplifying tiny sideways motion by normalizing
	// a nearly zero vector. Only the display moves, never the two masses.
	const FVector ChestPush = PoseChest - Chest;
	if (!ChestPush.IsNearlyZero() || !PoseHip.Equals(Hip))
	{
		const auto& Wall = Frame.Drive.Wall;
		const FVector DownChest = FVector::VectorPlaneProject(-Frame.Up, Wall.ChestContact.Normal).GetSafeNormal();
		const FVector DownHip = FVector::VectorPlaneProject(-Frame.Up, Wall.HipContact.Normal).GetSafeNormal();
		const FVector Spine = PoseHip - PoseChest;
		const FVector Rod = RogueHangSwing::FRodSupport::RodVector(*this, Frame);
		// The elbows can absorb most of the shortening. Keep a quarter as torso
		// drop to avoid folding an elbow completely when the wall passes the pivot.
		const double RodDrop = 0.25 * FMath::Max(0.0, Rod.Size() - (Rod + ChestPush).Size());
		const double SpineSlack = FMath::Max(0.0, Frame.SpineLength - Spine.Size());
		PoseChest += DownChest * RodDrop;
		PoseHip += DownHip * (RodDrop + SpineSlack);
	}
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
				TEXT("wristL=%s wristR=%s restChest=%s simChest=%s simHip=%s simChestV=%s simHipV=%s momentum=%s angle=%s spin=%s spinMomentum=%s ")
				TEXT("rodWeight=%.4f chestPlane=%d abdomenPlane=%d hipPlane=%d"),
				Wall.TraceId, Event, DeltaTime, Steps, Step, *Vec(Current[0]), *Vec(Current[1]), *Vec(Frame.RestChest),
				*Vec(Chest), *Vec(Hip), *Vec(ChestVelocity), *Vec(HipVelocity), *Vec(ChestVelocity * ChestMass + HipVelocity * HipMass),
				*Vec(ChestAngle), *Vec(Spin), *Vec(Spin * Inertia), Wall.bForced ? 1.f : Wall.RodWeight,
				Wall.ChestContact.bConstrain, Wall.AbdomenContact.bConstrain, Wall.HipContact.bConstrain);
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
		// No previous map was published while braced. Use the grip carry to
		// estimate plane motion on this first substep.
		PreviousDrive.Wall.ChestContact.bConstrain = false;
		PreviousDrive.Wall.AbdomenContact.bConstrain = false;
		PreviousDrive.Wall.HipContact.bConstrain = false;
		FRodSupport::BeginCatch(*this, Frame);
	}
	const bool bCeilingEntry = bActive && Wall.bCeilingCatch && !PreviousDrive.Wall.bCeilingCatch;
	if (bCeilingEntry)
	{
		// Reconstruct the two secured grips before this carry. A hand returning
		// from an interrupted arc must not launch the body or run the landing lift.
		PreviousLeft = Current[0] - Wall.LeftTravel;
		PreviousRight = Current[1] - Wall.RightTravel;
		PreviousDrive.Phase = ERogueHangPhase::Idle;
		PreviousDrive.bForwardTransfer = false;
		FRodSupport::BeginCatch(*this, Frame);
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
		Sample.Wall.RodWeight = FMath::Lerp(PreviousDrive.Wall.RodWeight, Wall.RodWeight, T);
		const FSupportStep SupportStep{ Frame, Sample, Wrist, Speed, Step };
		const FSurfaceStep Surface(*this, SupportStep, T, DeltaTime);
		if (Wall.bForced || Wall.bCeilingCatch)
		{
			Integrate<FRodSupport>(*this, SupportStep, Surface);
			RodCatchOffset *= FMath::Exp(-Step / 0.075);
		}
		else
		{
			Integrate<FArmSupport>(*this, SupportStep, Surface);
		}
	}

	// Keep the rig inputs for the next velocity estimate and support change.
	PreviousLeft = Current[0];
	PreviousRight = Current[1];
	PreviousDrive = Drive;
	Trace(Wall.bStarting || bCeilingEntry ? TEXT("catch") : TEXT("step"));
}
