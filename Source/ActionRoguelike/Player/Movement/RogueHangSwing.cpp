#include "RogueHangSwing.h"

#include "RogueClimbHang.h"
#include "RogueHangSupport.h"
#include "RogueHangTrace.h"
#include "Engine/Engine.h"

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
	constexpr double TwistDamping = 9.0; // per second

	// Integral of a unit-area sin² pulse. Taking the difference at the two ends
	// delivers the same impulse even if a frame straddles the start or end.
	static double PulseArea(double T)
	{
		if (T <= 0. || T >= 1.)
		{
			return FMath::Clamp(T, 0., 1.);
		}
		return T - FMath::Sin(2. * UE_PI * T) / (2. * UE_PI);
	}

	// The hand exchange prescribes only the twist. Lift and push still act on
	// the live pendulum, so they can be interrupted without teleporting either mass.
	static double ApplyPull(FRogueHangPhysicsState& S, FSupportStep& Step)
	{
		const auto& Turn = Step.Drive.Wall.Turn;
		const double Pull = Turn.PullWeight();
		Step.RodPull = Turn.PullDistance * Pull;
		const FVector RodUp = (Step.Pivot() - S.Chest).GetSafeNormal();
		const FVector Out = FVector::VectorPlaneProject(Step.Drive.Wall.GripNormal, RodUp);
		const double Width = Turn.Duration * 0.26;
		const double T = (Turn.Elapsed - Turn.Duration * 0.18) / Width;
		const double Impulse = PulseArea(T) - PulseArea(T - Step.Dt / Width);
		S.ChestVelocity += Out * (Turn.PushSpeed * Impulse * Step.Drive.TotalMass() / Step.Drive.ChestMass);
		return FMath::Lerp(1., Turn.StiffnessScale, Pull);
	}

	// A damped torsional spring. PelvisRate is the lower body's own angular
	// velocity, PelvisTwist its signed angle relative to the turning shoulders.
	static void FollowShoulders(FRogueHangPhysicsState& S, double Delta, double Dt)
	{
		constexpr double Frequency = 17.; // radians/s
		constexpr double DampingRatio = 0.78;
		constexpr double Limit = 35. * UE_PI / 180.;
		S.PelvisRate -= Dt * (Frequency * Frequency * S.PelvisTwist + 2. * DampingRatio * Frequency * S.PelvisRate);
		S.PelvisTwist = FMath::Clamp(S.PelvisTwist + S.PelvisRate * Dt - Delta, -Limit, Limit);
	}

	// Torque has two powers of length. The solver uses kg cm^2/s^2 to match Inertia.
	constexpr double CentimetersPerMeter = 100.0;
	constexpr double NewtonMetersToSolverTorque = CentimetersPerMeter * CentimetersPerMeter;

	// Velocity along the body's arc about the loaded grip(s). The arm springs
	// already handle motion toward or away from the pivot.
	static FVector SwingVelocity(const FVector& Radius, const FVector& RelativeVelocity)
	{
		const FVector Axis = Radius.GetSafeNormal();
		return Axis.IsZero() ? FVector::ZeroVector : FVector::VectorPlaneProject(RelativeVelocity, Axis);
	}

	struct FSwingDrag
	{
		FVector Acceleration;
		double SwingSpeed;
		double Rate;
	};

	// Add a smooth, bounded damping rate during fast swings. Even at the maximum
	// setting (60/s) this term removes at most 25% of tangential speed per substep.
	static FSwingDrag HighSpeedDrag(const FVector& Radius, const FVector& RelativeVelocity, const FRogueHangPhysicsModelDrive& Drive)
	{
		const double Threshold = Drive.SwingSpeedDampingThreshold;
		// The readout still needs the swing speed below the threshold or with damping disabled.
		if (!Drive.DampingDebugId && (Drive.HighSpeedDampingStrength <= 0.f || RelativeVelocity.SizeSquared() <= Threshold * Threshold))
		{
			return { FVector::ZeroVector, 0.0, 0.0 };
		}
		const FVector Tangent = SwingVelocity(Radius, RelativeVelocity);
		const double Speed = Tangent.Size();
		const double Rate = Drive.HighSpeedDampingStrength * FMath::SmoothStep(Threshold, 2.0 * Threshold, Speed);
		return { Tangent * Rate, Speed, Rate };
	}

	// Display the speeds and coefficients used together in the last force evaluation.
	// The final constrained pose can already have a different velocity.
	static void ShowDamping(const FSupportStep& Sample, double ChestSpeed, const FSwingDrag& Chest, double HipSpeed, const FSwingDrag& Hip)
	{
		const auto& Drive = Sample.Drive;
		const double RodWeight = Drive.Wall.SupportWeight();
		FString Text = FString::Printf(TEXT("Hang    Extra damping %.0f-%.0f cm/s    Max %.1f/s\n")
			TEXT("Chest    %.0f cm/s relative    %.0f cm/s swing    %.1f/s extra\n")
			TEXT("Pelvis   %.0f cm/s relative    %.0f cm/s swing    %.1f/s extra\nSpring damping"),
			Drive.SwingSpeedDampingThreshold, Drive.SwingSpeedDampingThreshold * 2.0, Drive.HighSpeedDampingStrength,
			ChestSpeed, Chest.SwingSpeed, Chest.Rate, HipSpeed, Hip.SwingSpeed, Hip.Rate);
		if (RodWeight < 1.0)
		{
			Text += FString::Printf(TEXT("    %.0f kg/s per arm"), Sample.ArmSpringDamping());
		}
		if (RodWeight > 0.0)
		{
			Text += FString::Printf(TEXT("    %.0f kg/s rod (%.0f%%)"), Sample.RodSpringDamping(), RodWeight * 100.0);
		}
		const FColor Color = Chest.Rate > 0.0 || Hip.Rate > 0.0 ? FColor::Orange : FColor::Cyan;
		// The engine synchronizes keyed screen messages from parallel animation workers.
		GEngine->AddOnScreenDebugMessage(static_cast<uint64>(Drive.DampingDebugId), 0.1f, Color, Text);
	}

	// Keep the chest and pelvis the same distance apart without adding net momentum.
	static void SolveSpineConstraint(FRogueHangPhysicsState& S, double SpineLength, const FRogueHangPhysicsModelDrive& Drive)
	{
		const double ChestMass = Drive.ChestMass, HipMass = Drive.HipMass, Total = Drive.TotalMass();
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
		const double ChestMass = Drive.ChestMass, HipMass = Drive.HipMass, Inertia = Drive.ChestInertia();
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
		const FVector Pivot = Sample.Pivot() - SupportVelocity * Step;
		const FVector RelativeChestVelocity = S.ChestVelocity - SupportVelocity;
		const double DownSpeed = FVector::DotProduct(RelativeChestVelocity, Down);
		const FVector HorizontalVelocity = FVector::VectorPlaneProject(RelativeChestVelocity, Down);
		const double DownAcceleration = Gravity - ChestVerticalDampingRate * DownSpeed;
		const FVector HorizontalAcceleration = -HorizontalVelocity * (ChestHorizontalDampingRate * SwingDamping);
		const FSwingDrag ChestDrag = HighSpeedDrag(S.Chest - Pivot, RelativeChestVelocity, Drive);
		FVector Force = ChestMass * (Down * DownAcceleration + HorizontalAcceleration - ChestDrag.Acceleration);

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
		const FSwingDrag HipSwingDrag = HighSpeedDrag(S.Hip - Pivot, HipRelative, Drive);
		const FVector HipDrag = HipRelative * (0.18 + 1.8 * Brake)
			+ 1.28 * ((HipRelative - HipVertical) * SwingDamping + HipVertical * VerticalDamping)
			+ HipSwingDrag.Acceleration;
		if (Drive.DampingDebugId && GEngine)
		{
			ShowDamping(Sample, RelativeChestVelocity.Size(), ChestDrag, HipRelative.Size(), HipSwingDrag);
		}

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
			SolveSpineConstraint(S, Frame.SpineLength, Drive);
			LimitShoulder(S, Sample, Iteration == 0);
			Surface.Solve(S, Step, Iteration == 0);
			TSupport::SolveConstraint(S, Sample);
		}
		double Delta = Sample.TurnDelta;
		if (Drive.Wall.IsCatch())
		{
			const FVector RodUp = (Sample.Pivot() - S.Chest).GetSafeNormal(UE_SMALL_NUMBER, Frame.Up);
			S.RodTilt = S.WallTilt(Frame, RodUp);
			if (!Drive.Wall.Turn.Active() && S.TwistRate != 0.)
			{
				// A new jolt can interrupt a turn. Coast from the last actual rate.
				const double Rate = S.TwistRate * FMath::Exp(-TwistDamping * Step);
				Delta = (S.TwistRate - Rate) / TwistDamping;
				S.TwistRate = FMath::Abs(Rate) < 1.e-5 ? 0. : Rate;
			}
			S.RodTilt = (FQuat(RodUp, Delta) * S.RodTilt).GetNormalized();
		}
		FollowShoulders(S, Delta, Step);
		UpdateLegSwing(S, PrevHipVelocity, Down, Step);
		LimitLegs(S, Sample);
	}
}

// The rod moves a small angle per substep, even when it goes through world
// down. Aim from that frame instead of rebuilding twist from gravity.
FQuat FRogueHangPhysicsState::WallTilt(const FRogueHangPhysicsModelFrame& Frame, const FVector& Axis) const
{
	const FVector PreviousUp = RodTilt.RotateVector(Frame.Up);
	return (FQuat::FindBetweenNormals(PreviousUp, Axis) * RodTilt).GetNormalized();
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
	FVector Speed[2] = { FVector::ZeroVector, FVector::ZeroVector };
	const auto& Wall = Drive.Wall;
	// A rig can evaluate the previous Mover sample. Divide its displacement
	// by the matching sample duration, especially when the frame rate varies.
	if ((Wall.bForced || Wall.bCeilingCatch) && Wall.TravelSeconds > UE_SMALL_NUMBER
		&& DeltaTime > UE_SMALL_NUMBER && DeltaTime <= 0.1)
	{
		DeltaTime = Wall.TravelSeconds;
	}
	// Log the integrated state before wall clearance or IK can change the visible pose.
	int32 Steps = 0;
	double Step = 0.0;
	auto Trace = [&](const TCHAR* Event)
	{
		if (Wall.TraceId)
		{
			using namespace RogueHangTrace;
			const FVector Pivot = Drive.AtSupport(Current);
			const FVector SupportVelocity = Drive.AtSupport(Speed);
			const FVector ChestRelative = ChestVelocity - SupportVelocity;
			const FVector HipRelative = HipVelocity - SupportVelocity;
			// Keep the zero remainder for the trace analyzer's comparison with older captures.
			UE_LOG(LogTemp, Log, TEXT("[HangSim] id=%u event=%s rigDt=%.7f steps=%d stepDt=%.9f remainder=0 ")
				TEXT("wristL=%s wristR=%s restChest=%s simChest=%s simHip=%s simChestV=%s simHipV=%s momentum=%s angle=%s spin=%s spinMomentum=%s ")
				TEXT("rodWeight=%.4f chestPlane=%d abdomenPlane=%d hipPlane=%d ")
				TEXT("supportV=%s chestRelV=%s hipRelV=%s chestSwingSpeed=%.3f hipSwingSpeed=%.3f twistDegPerSec=%.3f pelvisTwistDeg=%.3f"),
				Wall.TraceId, Event, DeltaTime, Steps, Step, *Vec(Current[0]), *Vec(Current[1]), *Vec(Frame.RestChest),
				*Vec(Chest), *Vec(Hip), *Vec(ChestVelocity), *Vec(HipVelocity), *Vec(ChestVelocity * Drive.ChestMass + HipVelocity * Drive.HipMass),
				*Vec(ChestAngle), *Vec(Spin), *Vec(Spin * Drive.ChestInertia()), Wall.SupportWeight(),
				Wall.ChestContact.bConstrain, Wall.AbdomenContact.bConstrain, Wall.HipContact.bConstrain,
				*Vec(SupportVelocity), *Vec(ChestRelative), *Vec(HipRelative),
				SwingVelocity(Chest - Pivot, ChestRelative).Size(), SwingVelocity(Hip - Pivot, HipRelative).Size(),
				FMath::RadiansToDegrees(TwistRate), FMath::RadiansToDegrees(PelvisTwist));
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
	const bool bCeilingEntry = bActive && Wall.bCeilingCatch && !PreviousDrive.Wall.bCeilingCatch && !PreviousDrive.Wall.bForced;
	if (bCeilingEntry)
	{
		// Reconstruct the two secured grips before this carry. A hand returning
		// from an interrupted arc must not launch the body or run the landing lift.
		PreviousLeft = Current[0] - Wall.LeftTravel;
		PreviousRight = Current[1] - Wall.RightTravel;
		PreviousDrive.Wall.GripNormal = Wall.GripNormal;
		PreviousDrive.Phase = ERogueHangPhase::Idle;
		PreviousDrive.bForwardTransfer = false;
		FRodSupport::BeginCatch(*this, Frame);
	}
	// RodTilt is relative to the published heading. Rebase when a moving roof
	// becomes a wall (or vice versa) without rotating the displayed body with it.
	if (Wall.IsCatch() && !PreviousForward.IsZero())
	{
		if (bCeilingEntry) { RodTilt = FQuat::Identity; }
		const double Rebase = FMath::Atan2(Frame.Up | (Frame.Forward ^ PreviousForward), Frame.Forward | PreviousForward);
		RodTilt = (RodTilt * FQuat(Frame.Up, Rebase)).GetNormalized();
	}
	const FVector Old[] = { PreviousLeft, PreviousRight };

	// The floor now carries the climber. Continuing to integrate gravity here
	// can roll a settled ceiling catch over the wrists during a long wait.
	// Keep the rod relative to the moving grip pair, retaining ride velocity
	// for a second jolt. The normal swing resumes as soon as support is lost.
	if (Wall.bGroundHold && bActive && DeltaTime > UE_SMALL_NUMBER)
	{
		// Use the actual surface motion. Both the mesh and the calculated
		// wrists change frame when the get-up clip takes over.
		const FVector LastPivot = (Old[0] + Old[1]) * 0.5;
		const FVector Pivot = LastPivot + (Wall.LeftTravel + Wall.RightTravel) * 0.5;
		const FQuat Turn = Wall.GroundTurn;
		auto Carry = [&](FVector& Point, FVector& Velocity)
		{
			const FVector Next = Pivot + Turn.RotateVector(Point - LastPivot);
			Velocity = (Next - Point) / DeltaTime;
			Point = Next;
		};
		Carry(Chest, ChestVelocity);
		Carry(Hip, HipVelocity);
		RodTilt = (Turn * RodTilt).GetNormalized();
		const FVector LegUp = Turn.RotateVector(FQuat::MakeFromRotationVector(LegLean).RotateVector(Frame.Up));
		LegLean = FQuat::FindBetweenNormals(Frame.Up, LegUp).ToRotationVector();
		Spin = LegRate = FVector::ZeroVector;
		TwistRate = PelvisRate = 0.;
		PreviousLeft = Current[0];
		PreviousRight = Current[1];
		PreviousDrive = Drive;
		PreviousForward = Frame.Forward;
		Trace(TEXT("ground"));
		return;
	}

	// Fast rotation can carry a grip farther than the teleport threshold in
	// a single frame. Trust large steps only when both the anchor motion and
	// the preceding ride velocity explain them. Actual jumps still reseed.
	auto GripJumped = [&](int32 Side)
	{
		constexpr double MaxJump = 55.0;
		const FVector Delta = Current[Side] - Old[Side];
		if (Delta.SizeSquared() <= MaxJump * MaxJump)
		{
			return false;
		}
		const auto& Previous = PreviousDrive.Wall;
		if (!(Wall.bForced || Wall.bCeilingCatch) || Previous.TravelSeconds <= UE_SMALL_NUMBER)
		{
			return true;
		}
		const FVector Travel = Side ? Wall.RightTravel : Wall.LeftTravel;
		const FVector Last = Side ? Previous.RightTravel : Previous.LeftTravel;
		return FVector::Dist(Delta, Travel) > MaxJump
			|| FVector::Dist(Delta, Last * (DeltaTime / Previous.TravelSeconds)) > MaxJump;
	};
	if (!bActive || DeltaTime > 0.1 || GripJumped(0) || GripJumped(1))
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
		PreviousForward = Frame.Forward;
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
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const bool bLanding = !Wall.IsCatch() && Drive.Supports(Side) && !PreviousDrive.Supports(Side);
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
	const double StartTime = PreviousDrive.Wall.Turn.Active() ? PreviousDrive.Wall.Turn.Elapsed : 0.;
	double LastYaw = PreviousDrive.Wall.Turn.Active() ? PreviousDrive.Wall.Turn.Yaw(!PreviousDrive.Wall.IsCatch()) : 0.;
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
		Sample.DampingDebugId = Index == Steps ? Drive.DampingDebugId : 0;
		Sample.Progress = FMath::Lerp(PreviousDrive.Phase == Drive.Phase ? PreviousDrive.Progress : 0.f, Drive.Progress, T);
		Sample.Wall.RodWeight = FMath::Lerp(PreviousDrive.Wall.RodWeight, Wall.RodWeight, T);
		if (Wall.RodWeight != PreviousDrive.Wall.RodWeight && !Wall.bForced)
		{
			// The two frame endpoints already contain the blended tuning. Interpolate
			// between them with the same substep clock as the support transfer.
			Sample.ChestMass = FMath::Lerp(PreviousDrive.ChestMass, Drive.ChestMass, T);
			Sample.HipMass = FMath::Lerp(PreviousDrive.HipMass, Drive.HipMass, T);
			Sample.BodySwingDamping = FMath::Lerp(PreviousDrive.BodySwingDamping, Drive.BodySwingDamping, T);
			Sample.SwingSpeedDampingThreshold = FMath::Lerp(PreviousDrive.SwingSpeedDampingThreshold, Drive.SwingSpeedDampingThreshold, T);
			Sample.HighSpeedDampingStrength = FMath::Lerp(PreviousDrive.HighSpeedDampingStrength, Drive.HighSpeedDampingStrength, T);
			Sample.TorsoAngularStiffness = FMath::Lerp(PreviousDrive.TorsoAngularStiffness, Drive.TorsoAngularStiffness, T);
			Sample.SpineStiffness = FMath::Lerp(PreviousDrive.SpineStiffness, Drive.SpineStiffness, T);
			Sample.ArmStiffness = FMath::Lerp(PreviousDrive.ArmStiffness, Drive.ArmStiffness, T);
			Sample.ArmDampingScale = FMath::Lerp(PreviousDrive.ArmDampingScale, Drive.ArmDampingScale, T);
			Sample.ArmContraction = FMath::Lerp(PreviousDrive.ArmContraction, Drive.ArmContraction, T);
		}
		Sample.Wall.GripNormal = FMath::Lerp(PreviousDrive.Wall.GripNormal, Wall.GripNormal, T).GetSafeNormal(UE_SMALL_NUMBER, Wall.GripNormal);
		FSupportStep SupportStep{ Frame, Sample, Wrist, Speed, Step };
		if (Wall.Turn.Active())
		{
			auto& Turn = Sample.Wall.Turn;
			Turn.Elapsed = FMath::Lerp(StartTime, Wall.Turn.Elapsed, T);
			const double Yaw = Turn.Yaw(!Wall.IsCatch());
			SupportStep.TurnDelta = Yaw - LastYaw;
			LastYaw = Yaw;
			if (Wall.IsCatch())
			{
				TwistRate = SupportStep.TurnDelta / Step;
				Sample.ArmStiffness *= ApplyPull(*this, SupportStep);
			}
		}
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
	PreviousForward = Frame.Forward;
	Trace(Wall.bStarting || bCeilingEntry ? TEXT("catch") : TEXT("step"));
}
