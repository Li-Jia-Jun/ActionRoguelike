#include "RigUnit_RogueClimbSuspendedIdle.h"

#include "RogueClimbHang.h"
#include "RogueHangSupport.h"
#include "RogueHangTrace.h"
#include "Units/RigUnitContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_RogueClimbSuspendedIdle)

namespace
{
	// The palm null is inside the hand. Seat the nearest edge of the rotated hand
	// on the requested contact plane even when the climber faces away from it.
	FVector PoseGrip(const URigHierarchy& Rig, int32 Wrist, int32 Side, const FVector& Up, const FVector& Facing,
		const FVector& Normal, double Blend, const FVector& PalmOffset, FQuat& WristRotation)
	{
		auto Bone = [&Rig](FName Name) { return Rig.GetIndex(FRigElementKey(Name, ERigElementType::Bone)); };
		const int32 Middle = Bone(Side == 0 ? TEXT("middle_01_l") : TEXT("middle_01_r"));
		const int32 Index = Bone(Side == 0 ? TEXT("index_01_l") : TEXT("index_01_r"));
		const int32 Pinky = Bone(Side == 0 ? TEXT("pinky_01_l") : TEXT("pinky_01_r"));
		if (Middle == INDEX_NONE || Index == INDEX_NONE || Pinky == INDEX_NONE)
		{
			return FVector::ZeroVector;
		}

		// Recover the mirrored hand axes from the reference skeleton. Finger animation
		// and the incoming wrist twist must not feed back into the target orientation.
		const FTransform Ref = Rig.GetInitialGlobalTransform(Wrist);
		auto FromWrist = [&](int32 Knuckle) { return Rig.GetInitialGlobalTransform(Knuckle).GetLocation() - Ref.GetLocation(); };
		const FVector Fingers = FromWrist(Middle);
		const FVector First = FromWrist(Index);
		const FVector Last = FromWrist(Pinky);
		const FVector Palm = (Fingers ^ (First - Last)) * (Side == 0 ? -1. : 1.);
		if (Palm.IsNearlyZero())
		{
			return FVector::ZeroVector;
		}
		const FQuat Basis = FRotationMatrix::MakeFromZX(Fingers, Palm).ToQuat();
		const FQuat Turn = FRotationMatrix::MakeFromZX(Up, Facing).ToQuat() * Basis.Inverse();
		const FQuat Goal = Turn * Ref.GetRotation();

		// Approximate Manny's hand with a 3 cm wrist and 2 cm knuckles. Measure at
		// full grip, then fade the offset once with the same weight as the spacing.
		const FVector IntoHand = Turn.UnrotateVector(Normal);
		const double Nearest = FMath::Min3(First | IntoHand, Fingers | IntoHand, Last | IntoHand);
		const double WristClearance = FMath::Max(3., 2. - Nearest);
		const FVector PosedOffset = Goal.RotateVector(WristRotation.UnrotateVector(PalmOffset));
		WristRotation = FQuat::Slerp(WristRotation, Goal, Blend).GetNormalized();
		return Normal * ((WristClearance + (PosedOffset | Normal)) * Blend);
	}
}

FRigUnit_RogueClimbSuspendedIdle_Execute()
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_RIGUNIT()
	LeftGripTarget = LeftPalm;
	RightGripTarget = RightPalm;
	URigHierarchy* Rig = ExecuteContext.Hierarchy;
	const double Alpha = FMath::Clamp<double>(Weight, 0.0, 1.0);
	const FVector Up = GravityUp.GetSafeNormal();
	const bool bWallHang = HangDrive.bEnabled && HangDrive.Wall.bForced;
	const bool bCatch = HangDrive.bEnabled && HangDrive.Wall.IsCatch();
	if (!bCatch || !HangDrive.Wall.bGroundHold)
	{
		GroundLegPose.Reset();
	}
	if (!bWallHang)
	{
		LeftKneeClearance = RightKneeClearance = FQuat::Identity;
	}
	// Keep the outgoing swing's pose briefly while the first foot reaches.
	// Never start a new swing or advance the masses during a four-contact transfer.
	const double Carry = HangDrive.bTransferring ? FMath::SmoothStep(0.75, 1., Alpha) : 1.;
	const bool bSimulate = HangDrive.bEnabled && (HangDrive.bTransferring
		? Swing.bActive && Carry > 0. : bWallHang || Alpha >= 0.95);
	if (!bSimulate || HangForward.IsNearlyZero())
	{
		Swing.bActive = false;
	}
	if (!Rig || (Alpha <= UE_SMALL_NUMBER && !HangDrive.bTransferring) || Up.IsZero())
	{
		LookYaw = LookYawRate = 0.f;
		return;
	}

	// Use the same wrist-to-palm nulls as the rig's effector calculation. Read everything from the incoming
	// pose, never the component's previously evaluated bones. Only write the body once a solution exists.
	auto Bone = [Rig](FName Name) { return Rig->GetIndex(FRigElementKey(Name, ERigElementType::Bone)); };
	struct FArm
	{
		int32 Clavicle;
		int32 Shoulder;
		int32 Elbow;
		int32 Wrist;
		int32 Palm;
	};
	const int32 Pelvis = Bone(TEXT("pelvis"));
	const FArm Arms[] = {
		{ Bone(TEXT("clavicle_l")), Bone(TEXT("upperarm_l")), Bone(TEXT("lowerarm_l")), Bone(TEXT("hand_l")),
			Rig->GetIndex(FRigElementKey(TEXT("LeftPalm_CR"), ERigElementType::Null)) },
		{ Bone(TEXT("clavicle_r")), Bone(TEXT("upperarm_r")), Bone(TEXT("lowerarm_r")), Bone(TEXT("hand_r")),
			Rig->GetIndex(FRigElementKey(TEXT("RightPalm_CR"), ERigElementType::Null)) }
	};
	for (const FArm& Arm : Arms)
	{
		if (Pelvis == INDEX_NONE || Arm.Clavicle == INDEX_NONE || Arm.Shoulder == INDEX_NONE
			|| Arm.Elbow == INDEX_NONE || Arm.Wrist == INDEX_NONE || Arm.Palm == INDEX_NONE)
		{
			return;
		}
	}

	auto Location = [Rig](int32 Index) { return Rig->GetGlobalTransform(Index).GetLocation(); };
	FTransform Body = Rig->GetGlobalTransform(Pelvis);
	const FVector Pivot = Body.GetLocation();
	const FVector Shoulders[] = { Location(Arms[0].Shoulder), Location(Arms[1].Shoulder) };
	const FVector Torso = ((Shoulders[0] + Shoulders[1]) * 0.5 - Pivot).GetSafeNormal();
	const FVector Right = (Shoulders[1] - Shoulders[0]).GetSafeNormal();
	// On a rolling wall the incoming shoulder line can pass straight through
	// gravity. Only the fallback frame needs it to define a horizontal axis.
	const FVector Heading = FVector::VectorPlaneProject(HangForward, Up).GetSafeNormal();
	if (Torso.IsZero() || Right.IsZero() || FMath::Abs(Right | Torso) > 0.99
		|| (Heading.IsZero() && FMath::Abs(Right | Up) > 0.99))
	{
		return;
	}

	// Blend directly into suspension with the same shoulder order throughout the bend.
	const FQuat From = FRotationMatrix::MakeFromZY(Torso, Right).ToQuat();
	const FQuat To = Heading.IsZero() ? FRotationMatrix::MakeFromZY(Up, Right).ToQuat()
		: FRotationMatrix::MakeFromZX(Up, Heading).ToQuat();
	const FQuat Tilt = FQuat::Slerp(FQuat::Identity, To * From.Inverse(), Alpha);
	const FVector Targets[] = { LeftPalm, RightPalm };
	FVector RaisedShoulders[2];
	FVector ShoulderToWristGoal[2];
	FVector PalmOffset[2];
	double Spans[2];
	FQuat Shrug[2];
	FQuat WristRotation[2];
	const double CosElbow = FMath::Cos(FMath::DegreesToRadians(FMath::Clamp<double>(ElbowAngle, 90.0, 179.0)));
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FArm& Arm = Arms[Side];
		const FVector Clavicle = Location(Arm.Clavicle);
		const FVector Outward = Tilt.RotateVector(Shoulders[Side] - Clavicle);
		const FVector Axis = FVector::CrossProduct(Outward, Up).GetSafeNormal();
		Shrug[Side] = Axis.IsZero() ? FQuat::Identity
			: FQuat(Axis, FMath::DegreesToRadians(FMath::Clamp<double>(ClavicleLift, 0.0, 30.0)) * Alpha);
		const FVector Shoulder = Pivot + Tilt.RotateVector(Clavicle - Pivot) + Shrug[Side].RotateVector(Outward);
		RaisedShoulders[Side] = Shoulder;

		// Each wrist tips as its own palm changes face, even while the feet are braced.
		const double GripAlpha = HangDrive.bTransferring ? HangDrive.OverheadPalms[Side] : Alpha;
		const FQuat HandTilt = bWallHang ? FQuat::Identity
			: FQuat(Tilt.RotateVector(Right), -FMath::DegreesToRadians(FMath::Clamp<double>(WristTilt, 0.0, 90.0)) * GripAlpha) * Tilt;
		const FTransform Wrist = Rig->GetGlobalTransform(Arm.Wrist);
		WristRotation[Side] = (HandTilt * Wrist.GetRotation()).GetNormalized();
		PalmOffset[Side] = HandTilt.RotateVector(Location(Arm.Palm) - Wrist.GetLocation());
		const FVector WristGoal = Targets[Side] - PalmOffset[Side];
		const FVector Elbow = Location(Arm.Elbow);
		const double A = FVector::Dist(Shoulders[Side], Elbow);
		const double B = FVector::Dist(Elbow, Wrist.GetLocation());
		if (A <= UE_KINDA_SMALL_NUMBER || B <= UE_KINDA_SMALL_NUMBER)
		{
			return;
		}
		Spans[Side] = FMath::Sqrt(A * A + B * B - 2.0 * A * B * CosElbow);
		ShoulderToWristGoal[Side] = WristGoal - Shoulder;
	}

	const bool bBetweenSteps = Swing.bActive && Swing.PreviousDrive.Phase == ERogueHangPhase::Settle
		&& HangDrive.Phase == ERogueHangPhase::Idle;
	auto AimHead = [&](const FQuat& AimFrame, const FQuat& NeckBase)
	{
		// Ease in the body's frame so reversing a stride never sends the gaze around
		// the back of the head. Keep looking through the idle tick between two steps.
		const float Dt = ExecuteContext.GetDeltaTime<float>();
		const FClimbHangLookSettings& Look = HangDrive.HeadLook;
		const float MaxYaw = FMath::Clamp(Look.MaxYaw, 0.f, 90.f);
		const float Aim = FMath::Clamp(HangDrive.LookYawDegrees, -MaxYaw, MaxYaw);
		if (Dt > 0.1f || !HangDrive.bEnabled || Look.SmoothingTime <= UE_SMALL_NUMBER)
		{
			LookYaw = HangDrive.bEnabled ? Aim : 0.f;
			LookYawRate = 0.f;
		}
		else if (Dt > 0.f && !bBetweenSteps)
		{
			FMath::CriticallyDampedSmoothing(LookYaw, LookYawRate, Aim, 0.f, Dt, Look.SmoothingTime);
		}
		// Use Manny's reference shoulder line to recover each bone's neutral axes.
		// An additive neck rotation would leave the idle clip's head turns intact.
		const FVector RefRight = Rig->GetInitialGlobalTransform(Arms[1].Shoulder).GetLocation()
			- Rig->GetInitialGlobalTransform(Arms[0].Shoulder).GetLocation();
		const FQuat RefInverse = FRotationMatrix::MakeFromZY(FVector::UpVector, RefRight).ToQuat().Inverse();
		const float Pitch = HangDrive.bEnabled ? Look.UpwardPitch : HeadLift;
		const FQuat Gaze = AimFrame * FRotator(FMath::Clamp(Pitch, 0.f, 40.f), LookYaw, 0.f).Quaternion();
		auto AimBone = [&](FName Name, double Fraction)
		{
			const int32 Index = Bone(Name);
			if (Index == INDEX_NONE)
			{
				return;
			}
			FTransform Pose = Rig->GetGlobalTransform(Index);
			const FQuat Neutral = RefInverse * Rig->GetInitialGlobalTransform(Index).GetRotation();
			const FQuat Desired = FQuat::Slerp(NeckBase, Gaze, Fraction) * Neutral;
			Pose.SetRotation(FQuat::Slerp(Pose.GetRotation(), Desired, FMath::Max<double>(Alpha, HangDrive.TransferLook)).GetNormalized());
			Rig->SetGlobalTransform(Index, Pose, true);
		};
		AimBone(TEXT("neck_01"), 0.30);
		AimBone(TEXT("neck_02"), 0.65);
		AimBone(TEXT("head"), 1.0);
	};

	// Each shoulder-to-wrist vector centers a sphere of valid body shifts with radius Spans[Side].
	// The offsets recover the resting grips during a reach. Only the pull moves this reference pair.
	const FVector Down = -Up;
	FVector Shift;
	auto Solve = [&](const FVector& L, const FVector& R)
	{
		return RogueClimbHang::LowestInTwoBallsAndHalfSpace(L, Spans[0], R, Spans[1], Down,
			FMath::Max(L | Down, R | Down), Down, Shift);
	};
	if (!Solve(ShoulderToWristGoal[0] + LeftHangOffset, ShoulderToWristGoal[1] + RightHangOffset))
	{
		if (HangDrive.Wall.TraceId)
		{
			UE_LOG(LogTemp, Log, TEXT("[HangRig] id=%u evalFrame=%llu solve=noRest"), HangDrive.Wall.TraceId, GFrameCounter);
		}
		Swing.bActive = false;
		// Staggered wall grips can briefly have no shared hanging position.
		// Keep looking up from the incoming torso while the feet still support it.
		if (HangDrive.bTransferring && HangDrive.TransferLook > 0.f)
		{
			AimHead(From, From);
		}
		return;
	}
	const int32 Spine = Bone(TEXT("spine_05"));
	const bool bSwing = bSimulate && !Heading.IsZero() && Spine != INDEX_NONE;
	// A planted pair can retract along the swing ray even before the force model
	// changes. Never replace the entire side swing with the lowest two-arm pose.
	const bool bRadialReach = bSwing && (bWallHang || HangDrive.Phase == ERogueHangPhase::Idle);
	FQuat SpineTilt = FQuat::Identity;
	FQuat ChestTilt = FQuat::Identity;
	FQuat LegTilt = FQuat::Identity;
	FVector SwingUp = FVector::ZeroVector;
	FVector ChestPush = FVector::ZeroVector;
	FVector HipPush = FVector::ZeroVector;
	FQuat WallHeadTilt = FQuat::Identity;
	FVector BeforeReach = Shift;
	// The worker can run before or after the mesh's next carry. Mixing that
	// transform with older local pins creates a false stop followed by a double step.
	const FTransform& World = HangDrive.bHasGripFrame ? HangDrive.GripToWorld : ExecuteContext.GetToWorldSpaceTransform();
	if (bSwing)
	{
		// Place a rigid shoulder frame on the same two-arm solution as idle. The reference
		// travels with the capsule pull, but only the attached wrists can accelerate the masses.
		const FVector ShoulderMidpoint = (RaisedShoulders[0] + RaisedShoulders[1]) * 0.5;
		// The shrug can put one shoulder slightly higher. Build the rod's reference
		// from the actual shoulder line so swinging that reference keeps the bar square.
		const double RodWeight = HangDrive.Wall.SupportWeight();
		const FVector ShoulderRight = (RaisedShoulders[1] - RaisedShoulders[0]).GetSafeNormal();
		const FVector ShoulderUp = FVector::VectorPlaneProject(Up, ShoulderRight).GetSafeNormal(UE_SMALL_NUMBER, Up);
		const FVector Chest = ShoulderMidpoint - FMath::Lerp(Up, ShoulderUp, RodWeight).GetSafeNormal() * 7.5;
		const FVector Offsets[] = { LeftHangOffset, RightHangOffset };
		FRogueHangPhysicsModelFrame Frame;
		Frame.Drive = HangDrive;
		Frame.Up = World.TransformVectorNoScale(Up);
		Frame.Forward = World.TransformVectorNoScale(Heading);
		Frame.RestChest = World.TransformPosition(Chest + Shift);
		Frame.SpineLength = World.TransformVector(Chest - Pivot).Size();
		for (int32 Side = 0; Side < 2; ++Side)
		{
			auto& Arm = Frame.Arms[Side];
			Arm.ShoulderOffset = World.TransformVector(RaisedShoulders[Side] - Chest);
			Arm.Wrist = World.TransformPosition(RaisedShoulders[Side] + ShoulderToWristGoal[Side]);
			Arm.RestWrist = Arm.Wrist + World.TransformVector(Offsets[Side]);
			if (bWallHang || HangDrive.Wall.bCeilingCatch)
			{
				// The catch blends both palms visually. Only motion of the secured holds drives the swing.
				Arm.Wrist = Arm.RestWrist;
			}
			Arm.Span = Spans[Side] * World.GetScale3D().GetAbsMax();
		}
		if (!HangDrive.bTransferring)
		{
			Swing.Advance(Frame, ExecuteContext.GetDeltaTime<float>());
		}
		LegTilt = FQuat::MakeFromRotationVector(World.InverseTransformVectorNoScale(Swing.LegLean));
		if (bCatch)
		{
			// The spring supplies direction. Take twist from the same frame as
			// the pelvis so an inverted leg cannot spin around its own axis.
			const FVector LegUp = World.TransformVectorNoScale(LegTilt.RotateVector(Up));
			const FQuat Transported = World.GetRotation().Inverse() * Swing.WallTilt(Frame, LegUp) * World.GetRotation();
			LegTilt = FQuat::Slerp(LegTilt, Transported, RodWeight);
		}
		FVector PoseChest = Swing.Chest, PoseHip = Swing.Hip;
		if (HangDrive.bTransferring)
		{
			PoseChest = FMath::Lerp(Frame.RestChest, PoseChest, Carry);
			PoseHip = FMath::Lerp(Frame.RestChest - Frame.Up * Frame.SpineLength, PoseHip, Carry);
			LegTilt = FQuat::Slerp(FQuat::Identity, LegTilt, Carry);
		}
		else if (bWallHang)
		{
			Swing.ApplyWallClearance(Frame, ExecuteContext.GetDeltaTime<float>(), PoseChest, PoseHip);
			if (HangDrive.Wall.TraceId)
			{
				ChestPush = PoseChest - Swing.Chest;
				HipPush = PoseHip - Swing.Hip;
			}
		}
		else if (HangDrive.IsReaching())
		{
			// Plan against the final grip. The traveling wrist contributes no support or force.
			const int32 Lead = HangDrive.bRightLeads ? 1 : 0;
			Swing.GetReachPose(Frame, Lead, Frame.Arms[Lead].RestWrist + HangDrive.ReachDelta, HangDrive.Progress, PoseChest, PoseHip);
		}
		else if (HangDrive.Phase == ERogueHangPhase::Follow)
		{
			// The pull has finished, so the trailing wrist's rest target is now its landing.
			// Ease into the required height before the returning hand reaches its span limit.
			const auto& Trail = Frame.Arms[HangDrive.bRightLeads ? 0 : 1];
			const FVector Lift = Frame.Up * (Swing.LiftForWrist(Trail, Trail.RestWrist, Frame.Up) * HangDrive.Progress);
			PoseChest += Lift;
			PoseHip += Lift;
		}
		const FVector SpineUp = (PoseChest - PoseHip).GetSafeNormal();
		SpineTilt = FQuat::FindBetweenNormals(Up, World.InverseTransformVectorNoScale(SpineUp));
		if (bCatch)
		{
			const FQuat Transported = World.GetRotation().Inverse() * Swing.WallTilt(Frame, SpineUp) * World.GetRotation();
			SpineTilt = FQuat::Slerp(SpineTilt, Transported, RodWeight);
		}
		// Twist around each tilted segment's own axis. CounterRotate below keeps the
		// shoulders on the driven heading and lets the thighs follow the pelvis.
		const FQuat Lag(Up, Swing.PelvisTwist * Carry);
		SpineTilt = SpineTilt * Lag;
		LegTilt = LegTilt * Lag;

		// The lower spine pivots at the pelvis. Counter-rotate at the clavicles' parent so
		// the shoulder bar follows the simulated chest independently of the hip lag.
		const FVector Joint = Pivot + Tilt.RotateVector(Location(Spine) - Pivot);
		const FVector JointDelta = SpineTilt.RotateVector(Joint - Pivot) - (Joint - Pivot);
		auto RotationDelta = [&](const FVector& Point)
		{
			return JointDelta + ChestTilt.RotateVector(Point - Joint) - (Point - Joint);
		};

		// Aim at the visible wrist midpoint. Rotating a palm around a fixed contact
		// can move its wrist several centimeters, especially in a sideways swing.
		auto AlignShoulders = [&](const FVector& WristMid)
		{
			const FVector ToPivot = WristMid - PoseChest;
			const FQuat WorldTilt = RogueHangSwing::FRodSupport::ShoulderRotation(Swing, Frame, ToPivot, RodWeight);
			ChestTilt = FQuat::Slerp(FQuat::Identity, World.GetRotation().Inverse() * WorldTilt * World.GetRotation(), Carry);
			if (RodWeight > 0.0)
			{
				SwingUp = ShoulderMidpoint + RotationDelta(ShoulderMidpoint) - Pivot;
			}
		};
		const auto& Wall = HangDrive.Wall;
		auto VisiblePivot = [&]()
		{
			const FVector L = RaisedShoulders[0] + ShoulderToWristGoal[0];
			const FVector R = RaisedShoulders[1] + ShoulderToWristGoal[1];
			return World.TransformPosition(FMath::Lerp(L, R, bCatch ? Wall.Turn.RightLoad() : 0.5));
		};
		if (bCatch && Wall.GripBlend > 0.)
		{
			// Keep left and right in the transported shoulder frame, even with the
			// climber's back to the wall. Only the contact positions need the plane.
			AlignShoulders((Frame.Arms[0].Wrist + Frame.Arms[1].Wrist) * 0.5 + Wall.Turn.SupportOffset(Wall.GripNormal));
			const FVector GripRight = ChestTilt.RotateVector(ShoulderRight);
			const FVector GripUp = ChestTilt.RotateVector(ShoulderUp);
			const FVector GripForward = GripRight ^ GripUp;
			const FVector Normal = World.InverseTransformVectorNoScale(Wall.GripNormal);
			const FVector Half = World.InverseTransformVector(Wall.GripHalfOffset(World.TransformVectorNoScale(GripRight))) * Wall.GripBlend;
			double SinIn, CosIn;
			FMath::SinCos(&SinIn, &CosIn, FMath::DegreesToRadians(double(Wall.GripPalmInwardDegrees)));
			for (int32 Side = 0; Side < 2; ++Side)
			{
				const double Sign = Side == 0 ? -1. : 1.;
				const FVector Facing = GripForward * CosIn - GripRight * (Sign * SinIn);
				const FQuat Before = WristRotation[Side];
				const FVector Contact = World.InverseTransformVector(Wall.Turn.HandOffset(Side, Wall.GripNormal, World.TransformVector(Half)));
				const FVector Offset = Contact + PoseGrip(*Rig, Arms[Side].Wrist, Side, GripUp, Facing,
					Normal, Wall.GripBlend, PalmOffset[Side], WristRotation[Side]);
				FVector& Target = Side == 0 ? LeftGripTarget : RightGripTarget;
				Target += Offset;
				const FVector Posed = WristRotation[Side].RotateVector(Before.UnrotateVector(PalmOffset[Side]));
				ShoulderToWristGoal[Side] += Offset + PalmOffset[Side] - Posed;
			}
		}
		// During a staged recovery the actual palm targets come from Mover. Keep each
		// wrist in its carried catch orientation until its own arc turns it onto the wall.
		for (int32 Side = 0; Side < 2; ++Side)
		{
			if (Wall.RecoveryHold[Side] > 0.)
			{
				const FQuat Held = Side == 0 ? Wall.LeftRecoveryWrist : Wall.RightRecoveryWrist;
				const FQuat Before = WristRotation[Side];
				WristRotation[Side] = FQuat::Slerp(Before, Held, Wall.RecoveryHold[Side]).GetNormalized();
				ShoulderToWristGoal[Side] += PalmOffset[Side] - WristRotation[Side].RotateVector(Before.UnrotateVector(PalmOffset[Side]));
			}
		}
		AlignShoulders(VisiblePivot());
		if (bCatch)
		{
			const FVector HeadUp = World.TransformVectorNoScale(SwingUp.GetSafeNormal());
			WallHeadTilt = World.GetRotation().Inverse() * Swing.WallTilt(Frame, HeadUp) * World.GetRotation();
		}
		Shift += World.InverseTransformVector(PoseChest - Frame.RestChest) - RotationDelta(Chest);
		BeforeReach = Shift;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			ShoulderToWristGoal[Side] -= RotationDelta(RaisedShoulders[Side]);
			Shrug[Side] = ChestTilt * Shrug[Side] * ChestTilt.Inverse();
		}
		if (bRadialReach)
		{
			// Use the visible wrists here, including the catch blend and palm rotation.
			// The support model uses the secured holds independently of these offsets.
			RogueHangSwing::FRodReach Reach = {
				{ World.TransformVector(Shift - ShoulderToWristGoal[0]), World.TransformVector(Shift - ShoulderToWristGoal[1]) },
				{ Frame.Arms[0].Span, Frame.Arms[1].Span }
			};
			// A free wrist can bend its arc to fit the arm. It must never pull the torso.
			for (int32 Side = 0; Side < 2; ++Side)
			{
				if (Wall.Turn.Supports(Side)) { continue; }
				const FVector Excess = Reach.Arm[Side] - Reach.Arm[Side].GetClampedToMaxSize(Reach.Span[Side]);
				(Side == 0 ? LeftGripTarget : RightGripTarget) += World.InverseTransformVector(Excess);
				Reach.Arm[Side] = Reach.Arm[1 - Side];
				Reach.Span[Side] = Reach.Span[1 - Side];
			}
			Shift += World.InverseTransformVector(Reach.PoseCorrection(HangDrive.Wall, PoseChest, PoseHip));
		}
	}
	const TCHAR* Solution = bRadialReach ? TEXT("rod") : TEXT("direct");
	const TCHAR* Limit = nullptr;
	if (!bRadialReach && (bSwing || !LeftHangOffset.IsZero() || !RightHangOffset.IsZero()))
	{
		// An extended free hand can require a little more lift. Keep the weight over the support
		// and raise just enough for both arm spans. Fall back to the joint solve for a wide split.
		double Drop = Shift | Down;
		const double Clearance = FMath::Max(ShoulderToWristGoal[0] | Down, ShoulderToWristGoal[1] | Down);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const double AcrossSq = FVector::VectorPlaneProject(Shift - ShoulderToWristGoal[Side], Down).SizeSquared();
			const double Remaining = FMath::Square(Spans[Side]) - AcrossSq;
			if (Remaining < 0.0)
			{
				Limit = Side == 0 ? TEXT("leftWidth") : TEXT("rightWidth");
				Drop = Clearance - 1.0;
				break;
			}
			Drop = FMath::Min(Drop, (ShoulderToWristGoal[Side] | Down) + FMath::Sqrt(Remaining));
		}
		if (Drop >= Clearance)
		{
			Shift += Down * (Drop - (Shift | Down));
		}
		else if (!Solve(ShoulderToWristGoal[0], ShoulderToWristGoal[1]))
		{
			if (HangDrive.Wall.TraceId)
			{
				UE_LOG(LogTemp, Log, TEXT("[HangRig] id=%u evalFrame=%llu solve=noReach"), HangDrive.Wall.TraceId, GFrameCounter);
			}
			return;
		}
		else
		{
			Solution = TEXT("fallback");
			if (!Limit)
			{
				Limit = TEXT("height");
			}
		}
	}

	if (bWallHang)
	{
		// Simulate at full weight immediately. Only the displayed pose blends in and out.
		SpineTilt = FQuat::Slerp(FQuat::Identity, SpineTilt, Alpha);
		ChestTilt = FQuat::Slerp(FQuat::Identity, ChestTilt, Alpha);
		LegTilt = FQuat::Slerp(FQuat::Identity, LegTilt, Alpha);
	}
	Body.SetRotation((SpineTilt * Tilt * Body.GetRotation()).GetNormalized());
	Body.AddToTranslation(Shift * Alpha);
	if (HangDrive.Wall.TraceId)
	{
		using namespace RogueHangTrace;
		UE_LOG(LogTemp, Log, TEXT("[HangRig] id=%u evalFrame=%llu solve=%s limit=%s rigAlpha=%.5f mesh=%s meshQ=%s chestPush=%s hipPush=%s ")
			TEXT("beforeReach=%s reachCorrection=%s rigHip=%s rigHipCS=%s shoulderUp=%.5f"),
			HangDrive.Wall.TraceId, GFrameCounter, Solution, Limit ? Limit : TEXT("none"), Alpha,
			*Vec(World.GetLocation()), *Quat(World.GetRotation()),
			*Vec(ChestPush), *Vec(HipPush), *Vec(World.TransformPosition(Pivot + BeforeReach * Alpha)),
			*Vec(World.TransformVector((Shift - BeforeReach) * Alpha)), *Vec(World.TransformPosition(Body.GetLocation())),
			*Vec(Body.GetLocation() * World.GetScale3D()), Right | Up);
	}
	Rig->SetGlobalTransform(Pelvis, Body, true);
	if (bSwing)
	{
		auto CounterRotate = [&](int32 Index, const FQuat& Desired)
		{
			if (Index != INDEX_NONE)
			{
				FTransform Pose = Rig->GetGlobalTransform(Index);
				Pose.SetRotation((Desired * SpineTilt.Inverse() * Pose.GetRotation()).GetNormalized());
				Rig->SetGlobalTransform(Index, Pose, true);
			}
		};
		CounterRotate(Spine, ChestTilt);
		CounterRotate(Bone(TEXT("thigh_l")), LegTilt);
		CounterRotate(Bone(TEXT("thigh_r")), LegTilt);
		// Once supported, retain the settled bend under the slot. Changing the
		// capsule frame can otherwise replace the knees with the braced pose
		// on the first frame of the get-up, while the hanging layer is visible.
		if (HangDrive.Wall.bGroundHold)
		{
			const int32 Legs[] = { Bone(TEXT("thigh_l")), Bone(TEXT("calf_l")), Bone(TEXT("foot_l")),
				Bone(TEXT("thigh_r")), Bone(TEXT("calf_r")), Bone(TEXT("foot_r")) };
			const bool bCapture = GroundLegPose.IsEmpty();
			for (int32 Index = 0; Index < UE_ARRAY_COUNT(Legs); ++Index)
			{
				const int32 Key = Legs[Index];
				if (Key == INDEX_NONE) { GroundLegPose.Reset(); break; }
				FTransform Local = Rig->GetLocalTransform(Key);
				if (bCapture)
				{
					GroundLegPose.Add(Local.GetRotation());
				}
				else
				{
					Local.SetRotation(GroundLegPose[Index]);
					Rig->SetLocalTransform(Key, Local);
				}
			}
		}
		if (bWallHang || HangDrive.Wall.bGroundSupport)
		{
			// The hanging clip bends the knees forward. Rotate a thigh away from the
			// pelvis plane only as far as necessary, keeping the authored knee bend.
			const auto& Plane = HangDrive.Wall.HipContact;
			auto ClearLeg = [&](int32 Thigh, int32 Calf, FName Foot, FName Ball, FQuat& LastOffset, double Hold)
			{
				if (Thigh == INDEX_NONE || Calf == INDEX_NONE)
				{
					return;
				}
				FTransform Leg = Rig->GetGlobalTransform(Thigh);
				// Near a ledge the pelvis sample can change between solid and empty
				// during pickup. Fade the existing thigh turn into the leg's own arc.
				if (Hold >= 0.)
				{
					Leg.SetRotation((Leg.GetRotation() * FQuat::Slerp(FQuat::Identity, LastOffset, Hold)).GetNormalized());
					Rig->SetGlobalTransform(Thigh, Leg, true);
					return;
				}
				LastOffset = FQuat::Identity;
				if (!Plane.bConstrain)
				{
					return;
				}
				const FVector Origin = World.TransformPosition(Leg.GetLocation());
				// Reuse the pelvis plane. Carry the whole leg through each small
				// correction so the knee keeps its authored bend on a back landing.
				FQuat Correction = FQuat::Identity;
				auto ClearPoint = [&](int32 Index, double Radius)
				{
					if (Index == INDEX_NONE) { return; }
					const FVector Local = Correction.RotateVector(Location(Index) - Leg.GetLocation());
					const FVector Segment = World.TransformVector(Local);
					const double Minimum = Radius - ((Origin - Plane.Point) | Plane.Normal);
					if ((Segment | Plane.Normal) >= Minimum) { return; }
					const FVector Tangent = FVector::VectorPlaneProject(Segment, Plane.Normal).GetSafeNormal();
					const double Across = FMath::Sqrt(FMath::Max(0.0, Segment.SizeSquared() - Minimum * Minimum));
					const FVector Target = Plane.Normal * Minimum + Tangent * Across;
					Correction = FQuat::FindBetweenVectors(Local, World.InverseTransformVector(Target)) * Correction;
				};
				ClearPoint(Calf, 8.);
				if (HangDrive.Wall.bGroundSupport)
				{
					ClearPoint(Bone(Foot), 10.);
					ClearPoint(Bone(Ball), 3.);
				}
				if (Correction.IsIdentity()) { return; }
				const FQuat Before = Leg.GetRotation();
				Leg.SetRotation((FQuat::Slerp(FQuat::Identity, Correction, FMath::Min(1.0, Alpha * 3.0)) * Before).GetNormalized());
				LastOffset = (Before.Inverse() * Leg.GetRotation()).GetNormalized();
				Rig->SetGlobalTransform(Thigh, Leg, true);
			};
			ClearLeg(Bone(TEXT("thigh_l")), Bone(TEXT("calf_l")), TEXT("foot_l"), TEXT("ball_l"), LeftKneeClearance, HangDrive.Wall.RecoveryLegHold.X);
			ClearLeg(Bone(TEXT("thigh_r")), Bone(TEXT("calf_r")), TEXT("foot_r"), TEXT("ball_r"), RightKneeClearance, HangDrive.Wall.RecoveryLegHold.Y);
		}
	}
	FQuat LookFrame = Tilt * From;
	FQuat NeckFrame = ChestTilt * LookFrame;
	if (!SwingUp.IsNearlyZero())
	{
		// Carry the whole neck with the torso. Only the local look offsets are
		// distributed across the bones. AimBone already blends wall entry and recovery.
		const FQuat SwingFrame = (bCatch ? WallHeadTilt : FQuat::FindBetweenNormals(Up, SwingUp.GetSafeNormal())) * To;
		const double Follow = bWallHang ? 1.0 : HangDrive.Wall.RodWeight;
		LookFrame = FQuat::Slerp(LookFrame, SwingFrame, Follow);
		NeckFrame = FQuat::Slerp(NeckFrame, SwingFrame, Follow);
	}
	AimHead(LookFrame, NeckFrame);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FArm& Arm = Arms[Side];
		FTransform Clavicle = Rig->GetGlobalTransform(Arm.Clavicle);
		Clavicle.SetRotation((Shrug[Side] * Clavicle.GetRotation()).GetNormalized());
		Rig->SetGlobalTransform(Arm.Clavicle, Clavicle, true);
		// Keep the shrug out of the hand orientation. The final IK uses the same wrist-to-palm vector as our solve.
		FTransform Wrist = Rig->GetGlobalTransform(Arm.Wrist);
		Wrist.SetRotation(WristRotation[Side]);
		Rig->SetGlobalTransform(Arm.Wrist, Wrist, true);
	}
}
