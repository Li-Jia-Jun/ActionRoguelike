#include "RogueCharacterMoverComponent.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ControlRig.h"
#include "GameFramework/Character.h"
#include "Engine/Level.h"
#include "MoverDataModelTypes.h"
#include "MoverTypes.h"
#include "RogueGameTypes.h"
#include "RogueHangTraverseMode.h"
#include "RogueSharedGameplayTags.h"
#include "StaticMeshCompiler.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueHangSwingTest, "ActionRoguelike.Climb.HangSwing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRogueHangSwingTest::RunTest(const FString& Parameters)
{
	FRogueHangPhysicsModelFrame Rest;
	Rest.Up = FVector::UpVector;
	Rest.RestChest = FVector(0, 0, -69);
	Rest.SpineLength = 41;
	Rest.Drive.bEnabled = true;
	Rest.Drive.bRightLeads = true;
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const double Sign = Side ? 1 : -1;
		auto& Arm = Rest.Arms[Side];
		Arm.ShoulderOffset = FVector(0, Sign * 19, 7.5);
		Arm.Wrist = Arm.RestWrist = FVector(0, Sign * 24, 0);
		Arm.Span = (Arm.Wrist - Rest.RestChest - Arm.ShoulderOffset).Size();
	}

	// The unplanted IK trajectory must never apply a force to the simulated shoulder.
	FRogueHangPhysicsState Still;
	Still.Advance(Rest, 0);
	FRogueHangPhysicsState Reaching = Still;
	FRogueHangPhysicsModelFrame Frame = Rest;
	Frame.Drive.Phase = ERogueHangPhase::Reach;
	for (int32 Tick = 1; Tick <= 18; ++Tick)
	{
		Frame.Drive.Progress = Tick / 18.f;
		Frame.Arms[1].Wrist = Rest.Arms[1].Wrist;
		Still.Advance(Frame, 1.0 / 60);
		Frame.Arms[1].Wrist += FVector(17, 22, -7) * Frame.Drive.Progress;
		Reaching.Advance(Frame, 1.0 / 60);
	}
	TestTrue(TEXT("Free wrist contributes no force or torque"), Still.Chest.Equals(Reaching.Chest, 0.001)
		&& Still.Spin.Equals(Reaching.Spin, 0.001) && Still.Hip.Equals(Reaching.Hip, 0.001));

	// Compare the same short motion with one tuning change at a time, before the rig's reach correction.
	auto Probe = [&](FRogueHangPhysicsModelDrive Drive)
	{
		FRogueHangPhysicsState Sim;
		Sim.Advance(Rest, 0);
		FRogueHangPhysicsModelFrame Sample = Rest;
		Sample.Drive = Drive;
		for (int32 Tick = 0; Tick < 8; ++Tick)
		{
			Sim.Advance(Sample, 1.0 / 60);
		}
		return Sim;
	};
	FRogueHangPhysicsModelDrive Nudge = Rest.Drive;
	Nudge.Nudge = 1;
	const FRogueHangPhysicsState Loose = Probe(Nudge);
	Nudge.BodySwingDamping = 1.f;
	TestTrue(TEXT("Body damping reduces horizontal travel after a nudge"), Probe(Nudge).Chest.Y < Loose.Chest.Y);
	Nudge.BodySwingDamping = Rest.Drive.BodySwingDamping;
	Nudge.SpineStiffness = 1.f;
	const FRogueHangPhysicsState Stiff = Probe(Nudge);
	TestTrue(TEXT("A stiffer spine reduces hip lag"), Stiff.Chest.Y - Stiff.Hip.Y < Loose.Chest.Y - Loose.Hip.Y);

	FRogueHangPhysicsModelDrive Reach = Rest.Drive;
	Reach.Phase = ERogueHangPhase::Reach;
	Reach.Progress = 1.f;
	const FRogueHangPhysicsState Loaded = Probe(Reach);
	FRogueHangPhysicsModelDrive Tuned = Reach;
	Tuned.ArmContraction = 0.f;
	TestTrue(TEXT("Arm contraction drives the voluntary pull-up"), Loaded.Chest.Z > Probe(Tuned).Chest.Z + 1);
	Tuned = Reach;
	Tuned.TorsoAngularStiffness = 1.f;
	TestTrue(TEXT("Angular stiffness resists shoulder roll"), Probe(Tuned).ChestAngle.Size() < Loaded.ChestAngle.Size());
	Tuned = Reach;
	Tuned.ArmStiffness = 0.25f;
	TestTrue(TEXT("A softer supporting arm takes longer to lift the chest"), Probe(Tuned).Chest.Z < Loaded.Chest.Z);
	Tuned = Rest.Drive;
	Tuned.ArmStiffness = 0.25f;
	TestTrue(TEXT("Arm stiffness preserves the two-hand rest height"), Probe(Tuned).Chest.Equals(Rest.RestChest, 0.01));

	// A steady translation of the holds must carry the body once, even at a different render rate.
	auto TestRide = [&](int32 Rate, const FVector& Speed, int32 Seconds)
	{
		double MaxTravelError = 0;
		FRogueHangPhysicsState Sim;
		Sim.Advance(Rest, 0);
		for (int32 Tick = 1; Tick <= Rate * Seconds; ++Tick)
		{
			const FVector Travel = Speed * (double(Tick) / Rate);
			Frame = Rest;
			Frame.RestChest += Travel;
			for (auto& Arm : Frame.Arms)
			{
				Arm.Wrist += Travel;
				Arm.RestWrist += Travel;
			}
			const FVector PreviousHip = Sim.Hip;
			Sim.Advance(Frame, 1.0 / Rate);
			// Let the initial swing decay before measuring frame-to-frame travel.
			if (Tick > 4 * Rate)
			{
				MaxTravelError = FMath::Max(MaxTravelError, (Sim.Hip - PreviousHip - Speed / Rate).Size());
			}
		}
		AddInfo(FString::Printf(TEXT("Steady hip travel at %d Hz, max error %.5f cm per frame, hip offset %.3f cm, velocity error %.3f cm/s"),
			Rate, MaxTravelError, (Sim.Hip - Frame.RestChest + Frame.Up * Frame.SpineLength).Size(), (Sim.HipVelocity - Speed).Size()));
		TestTrue(FString::Printf(TEXT("Steady hip travel at %d Hz"), Rate), MaxTravelError < 0.05);
		TestTrue(FString::Printf(TEXT("Steady anchors carry once and the hip settles at %d Hz"), Rate),
			Sim.Chest.Equals(Frame.RestChest, 0.75) && Sim.HipVelocity.Equals(Speed, 1.0)
			&& Sim.Hip.Equals(Frame.RestChest - Frame.Up * Frame.SpineLength, 0.75));
		Sim.Advance(Rest, 1.0 / Rate);
		TestTrue(TEXT("Teleport reseeds the pose without a kick"), Sim.Chest.Equals(Rest.RestChest) && Sim.HipVelocity.IsZero());
		Frame = Rest;
		Frame.Drive.Nudge = 1;
		Sim.Advance(Frame, 1.0 / Rate);
		Frame.Drive.Phase = ERogueHangPhase::Prepare;
		Sim.Advance(Frame, 1.0 / Rate);
		TestTrue(TEXT("Beginning the next stride preserves incoming swing"), Sim.ChestVelocity.Y > 1.0);
		Sim.Advance(Frame, 0.3);
		TestTrue(TEXT("Skipping a long gap clears stale motion"), Sim.ChestVelocity.IsZero() && Sim.LegRate.IsZero());
	};
	for (int32 Rate : { 30, 60, 120, 144 })
	{
		TestRide(Rate, FVector(60, -40, 0), 5);
	}
	// The 6 m/s sideways ride exposes uneven travel at 90 Hz. Allow the stronger launch another second to settle.
	TestRide(90, FVector(0, 600, 0), 6);

	// A fast pivot can carry both hands farther than 55 cm on a long frame.
	// Replay a steady ride across a 60 -> 30 Hz change with the rig one tick behind.
	Frame = Rest;
	auto& Wall = Frame.Drive.Wall;
	Wall.bForced = true;
	// Match the rest pose's wrist separation to avoid an unrelated vertical
	// correction from closing the hands during this velocity check.
	Wall.GripHalfSpacing = FVector::Dist(Frame.Arms[1].Wrist, Frame.Arms[0].Wrist) * 0.5;
	const FVector RideSpeed(0, 2400, 0);
	Wall.TravelSeconds = 1.f / 60.f;
	Wall.LeftTravel = Wall.RightTravel = RideSpeed * Wall.TravelSeconds;
	FRogueHangPhysicsState Riding;
	Riding.Advance(Frame, 0.0);
	Riding.ChestVelocity = Riding.HipVelocity = RideSpeed;
	auto Carry = [&](FVector Delta)
	{
		Wall.LeftTravel = Wall.RightTravel = Delta;
		Frame.RestChest += Delta;
		for (auto& Arm : Frame.Arms)
		{
			Arm.Wrist += Delta;
			Arm.RestWrist += Delta;
		}
		Riding.Advance(Frame, 1.0 / 60);
	};
	Wall.TravelSeconds = 1.f / 30.f;
	Carry(RideSpeed * Wall.TravelSeconds);
	TestTrue(FString::Printf(TEXT("Fast grip travel preserves hip velocity (got %s)"), *Riding.HipVelocity.ToString()),
		Riding.HipVelocity.Equals(RideSpeed, 1.0));
	Carry(FVector(500, 0, 0));
	TestTrue(TEXT("An abrupt base teleport still clears momentum"), Riding.HipVelocity.IsZero() && Riding.Chest.Equals(Frame.RestChest));

	// Pass slightly off the inverted pole. A shortest arc from gravity alone
	// would twist around the rod even though its direction barely changes.
	for (int32 Degrees = 0; Degrees <= 200; ++Degrees)
	{
		const FVector Axis = (Frame.Up.RotateAngleAxis(Degrees, Frame.Forward) + Frame.Forward * 0.01).GetSafeNormal();
		const FQuat Next = Riding.WallTilt(Frame, Axis);
		if (Next.AngularDistance(Riding.RodTilt) > FMath::DegreesToRadians(1.1) || !Next.RotateVector(Frame.Up).Equals(Axis, 0.001))
		{
			AddError(FString::Printf(TEXT("Discontinuous rod orientation at %d degrees"), Degrees));
			break;
		}
		Riding.RodTilt = Next;
	}

	// An upright, back-facing climber retains twist until a deliberate effort.
	// Play one exchange at different rates, including a non-divisor of 240 Hz.
	for (int32 Rate : { 30, 90, 144 })
	{
		const double Dt = 1. / Rate;
		Frame = Rest;
		Wall.bForced = true;
		Wall.GripNormal = -Frame.Forward;
		Wall.GripHalfSpacing = 6.;
		FRogueHangPhysicsState Turn;
		Turn.Advance(Frame, 0.);
		Turn.RodTilt = FQuat(Frame.Up, UE_PI);
		for (int32 I = 0; I < Rate; ++I)
		{
			Turn.Advance(Frame, Dt);
		}
		TestTrue(TEXT("Settling preserves a free half-turn"), (Turn.RodTilt.RotateVector(Frame.Forward) | Wall.GripNormal) > 0.999);
		const FVector Before = Turn.Chest;
		double Out = 0., Lift = 0.;
		auto& Action = Wall.Turn;
		Action.Duration = 1.;
		Action.PushSpeed = 45.;
		Action.PullDistance = 12.;
		Action.StiffnessScale = 1.4;
		Action.Radians = UE_PI;
		Action.EndHalf = (Frame.Up ^ Frame.Forward) * Wall.GripHalfSpacing;
		Action.StartHalf = -Action.EndHalf;
		Action.Beside = Frame.Up * 7.;
		Action.Lift = FVector2D(8., 5.);
		double PeakLag = 0.;
		bool bLeftReleased = false, bRightReleased = false, bSupported = true;
		for (int32 I = 1; I <= 2 * Rate; ++I)
		{
			Action.Elapsed = I * Dt;
			Turn.Advance(Frame, Dt);
			Out = FMath::Max(Out, (Turn.Chest - Before) | Wall.GripNormal);
			Lift = FMath::Max(Lift, (Turn.Chest - Before) | Frame.Up);
			PeakLag = FMath::Max(PeakLag, FMath::Abs(Turn.PelvisTwist));
			bLeftReleased |= !Action.Supports(0);
			bRightReleased |= !Action.Supports(1);
			bSupported &= (Action.Supports(0) || Action.RightLoad() == 1.) && (Action.Supports(1) || Action.RightLoad() == 0.);
			if (I == Rate / 3)
			{
				auto Interrupted = Turn;
				auto Free = Frame;
				Free.Drive.Wall.Turn = {};
				Interrupted.Advance(Free, Dt);
				TestTrue(TEXT("Interrupted twist coasts"), Interrupted.TwistRate > 0. && Interrupted.TwistRate < Turn.TwistRate);
			}
		}
		TestTrue(TEXT("Lead and follow each have an unloaded arc"), bLeftReleased && bRightReleased && bSupported);
		TestTrue(TEXT("Pelvis lags, stays bounded and settles"), PeakLag > 0.15 && PeakLag < 0.62 && FMath::Abs(Turn.PelvisTwist) < 0.005);
		TestTrue(FString::Printf(TEXT("Turn faces the wall at %d Hz"), Rate), (Turn.RodTilt.RotateVector(Frame.Forward) | Frame.Forward) > 0.98);
		TestTrue(FString::Printf(TEXT("Push and pull at %d Hz (%.1f, %.1f cm)"), Rate, Out, Lift), Out > 1. && Lift > 0.5);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueClimbSuspendedIdleTest, "ActionRoguelike.Climb.SuspendedIdle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

namespace
{
struct FHangTestRig
{
	UControlRig* Rig = nullptr;
	UAnimSequence* Clip = nullptr;
	URigHierarchy* Bones = nullptr;
	FClimbLimbPin* Left = nullptr;
	FClimbLimbPin* Right = nullptr;

	bool Init(FAutomationTestBase& Test)
	{
		UClass* RigClass = LoadClass<UControlRig>(nullptr,
			TEXT("/Game/ActionRougelike/Animation/Climb/SKM_Manny_Climb_CtrlRig.SKM_Manny_Climb_CtrlRig_C"));
		Clip = LoadObject<UAnimSequence>(nullptr,
			TEXT("/Game/ActionRougelike/Animation/Climb/Climb_Hanging_Idle2.Climb_Hanging_Idle2"));
		if (!Test.TestNotNull(TEXT("Climb rig"), RigClass) || !Test.TestNotNull(TEXT("Hanging clip"), Clip))
		{
			return false;
		}
		Rig = NewObject<UControlRig>(GetTransientPackage(), RigClass);
		Rig->Initialize();
		Rig->Evaluate_AnyThread();
		Bones = Rig->GetHierarchy();
		auto Pin = [this](FName Name) -> FClimbLimbPin*
		{
			FStructProperty* Property = FindFProperty<FStructProperty>(Rig->GetClass(), Name);
			return Property && Property->Struct == FClimbLimbPin::StaticStruct()
				? Property->ContainerPtrToValuePtr<FClimbLimbPin>(Rig) : nullptr;
		};
		Left = Pin(TEXT("LeftHandPin"));
		Right = Pin(TEXT("RightHandPin"));
		return Test.TestNotNull(TEXT("Left hand input"), Left) && Test.TestNotNull(TEXT("Right hand input"), Right);
	}

	void SetPose(double Time)
	{
		const FReferenceSkeleton& Skeleton = Clip->GetSkeleton()->GetReferenceSkeleton();
		const FAnimExtractContext Context(Time);
		for (int32 Index = 0; Index < Skeleton.GetRawBoneNum(); ++Index)
		{
			const FRigElementKey Key(Skeleton.GetBoneName(Index), ERigElementType::Bone);
			if (Bones->GetIndex(Key) != INDEX_NONE)
			{
				FTransform Transform;
				Clip->GetBoneTransform(Transform, FSkeletonPoseBoneIndex(Index), Context, false);
				// Apply the clip's rotations to the rig's bone lengths. The root and pelvis keep authored translations.
				if (Index > 1)
				{
					Transform.SetTranslation(Bones->GetInitialLocalTransform(Key).GetTranslation());
				}
				Bones->SetLocalTransform(Key, Transform, /*bInitial*/ false, /*bAffectChildren*/ true);
			}
		}
	}
	FVector Location(FName Name, ERigElementType Type = ERigElementType::Bone) const
	{
		return Bones->GetGlobalTransform(FRigElementKey(Name, Type)).GetLocation();
	}
};
}

bool FRogueClimbSuspendedIdleTest::RunTest(const FString& Parameters)
{
	FHangTestRig Pose;
	if (!Pose.Init(*this))
	{
		return false;
	}
	UControlRig* Rig = Pose.Rig;
	UAnimSequence* Clip = Pose.Clip;
	FClimbLimbPin* L = Pose.Left;
	FClimbLimbPin* R = Pose.Right;
	auto SetPose = [&](double Time) { Pose.SetPose(Time); };
	auto Location = [&](FName Name, ERigElementType Type = ERigElementType::Bone) { return Pose.Location(Name, Type); };
	SetPose(0.0);
	const FVector OriginalRoot = Location(TEXT("root"));
	const FVector Rest = Location(TEXT("pelvis"));
	const FVector Across = (Location(TEXT("upperarm_r")) - Location(TEXT("upperarm_l"))).GetSafeNormal();
	const FVector Up = (Across ^ FVector::UpVector).GetSafeNormal();
	// Rig space for a flat roof. The mover still has its long axis along the surface.
	const FVector Grip = Rest + Up * 40.0 + FVector::UpVector * 65.0;
	L->LocalGravityUp = R->LocalGravityUp = Up;
	L->Weight = R->Weight = 1.0f;
	L->LocalLocation = Grip - Across * 24;
	R->LocalLocation = Grip + Across * 24;
	Rig->Evaluate_AnyThread();
	TestTrue(TEXT("Zero alpha leaves the braced pelvis alone"), Location(TEXT("pelvis")).Equals(Rest, 0.01));

	L->HangAlpha = R->HangAlpha = 1.0f;
	FVector First;
	for (int32 Frame = 0; Frame < 5; ++Frame)
	{
		if (Frame == 2)
		{
			R->LocalLocation += FVector::UpVector * 15 - Up * 8;
		}
		SetPose(Frame < 3 ? 0.0 : Clip->GetPlayLength() * (Frame - 2) / 3);
		Rig->Evaluate_AnyThread();
		const FVector Hip = Location(TEXT("pelvis"));
		const FVector Neck = (Location(TEXT("upperarm_l")) + Location(TEXT("upperarm_r"))) * 0.5;
		const FVector Feet = (Location(TEXT("foot_l")) + Location(TEXT("foot_r"))) * 0.5;
		const double LeftError = FVector::Dist(Location(TEXT("LeftPalm_CR"), ERigElementType::Null), L->LocalLocation);
		const double RightError = FVector::Dist(Location(TEXT("RightPalm_CR"), ERigElementType::Null), R->LocalLocation);
		AddInfo(FString::Printf(TEXT("Frame %d palm errors %.3f / %.3f cm, grip to hip %.1f cm, hip to feet %.1f cm"),
			Frame, LeftError, RightError, (Grip - Hip) | Up, (Hip - Feet) | Up));
		TestTrue(TEXT("Both palms stay on their holds"), LeftError < 0.5 && RightError < 0.5);
		TestTrue(TEXT("Spine aligned with gravity"), ((Neck - Hip).GetSafeNormal() | Up) > 0.99);
		TestTrue(TEXT("Hips and legs below the holds"), ((Grip - Hip) | Up) > 85 && ((Hip - Feet) | Up) > 55);
		TestTrue(TEXT("Root unchanged"), Location(TEXT("root")).Equals(OriginalRoot, 0.01));
		if (Frame == 0)
		{
			First = Hip;
		}
		if (Frame == 1)
		{
			TestTrue(TEXT("Repeating a pose produces no drift"), Hip.Equals(First, 0.01));
		}
	}

	// Reach sideways, forward and backward with the original shoulder order. Repeat the same
	// clip sample so a free wrist influencing the pelvis cannot hide in the idle breathing.
	const FVector Forward = -FVector::UpVector;
	const FVector BodyRight = (Up ^ Forward).GetSafeNormal();
	L->LocalHangForward = R->LocalHangForward = Forward;
	L->LocalLocation = Grip - BodyRight * 24;
	const FVector RStart = Grip + BodyRight * 24;
	R->LocalLocation = RStart;
	bool bNoTurn = true;
	for (int32 Frame = 0; Frame <= 20; ++Frame)
	{
		L->HangAlpha = R->HangAlpha = Frame / 20.0f;
		SetPose(0.0);
		Rig->Evaluate_AnyThread();
		const FVector ShoulderLine = (Location(TEXT("upperarm_r")) - Location(TEXT("upperarm_l"))).GetSafeNormal();
		bNoTurn &= (ShoulderLine | Across) > 0.95;
	}
	TestTrue(TEXT("Entering suspension preserves the wall's shoulder direction through the whole blend"), bNoTurn);
	const FVector Bias = Up * 5 - BodyRight * 3;
	FVector RestHip, PreparedHip;
	double MaxPalmError = 0.0;
	for (const FVector& Direction : { BodyRight, Forward, -Forward })
	{
		for (int32 Frame = -1; Frame <= 20; ++Frame)
		{
			const double T = FMath::Max(0.0, Frame / 20.0);
			const FVector Arc = Direction * (33.0 * FMath::SmoothStep(0.0, 1.0, T)) - Up * (28.0 * T * (1.0 - T));
			R->LocalLocation = RStart + Arc;
			L->LocalHangOffset = Frame < 0 ? FVector::ZeroVector : Bias;
			R->LocalHangOffset = L->LocalHangOffset - Arc;
			SetPose(0.0);
			Rig->Evaluate_AnyThread();
			const FVector Hip = Location(TEXT("pelvis"));
			MaxPalmError = FMath::Max3(MaxPalmError,
				FVector::Dist(Location(TEXT("LeftPalm_CR"), ERigElementType::Null), L->LocalLocation),
				FVector::Dist(Location(TEXT("RightPalm_CR"), ERigElementType::Null), R->LocalLocation));
			if (Frame < 0)
			{
				RestHip = Hip;
				const FVector NewRight = (Location(TEXT("upperarm_r")) - Location(TEXT("upperarm_l"))).GetSafeNormal();
				TestTrue(TEXT("Shoulders stay aligned to the original hand order"), (NewRight | BodyRight) > 0.98);
			}
			else if (Frame == 0)
			{
				PreparedHip = Hip;
				TestTrue(TEXT("Load left and lift before reaching right"), (Hip - RestHip).Equals(Bias, 0.05));
			}
			else
			{
				TestTrue(TEXT("Free wrist cannot drag the hips across the ceiling"),
					FVector::VectorPlaneProject(Hip - PreparedHip, Up).Size() < 0.05);
			}
		}
	}
	AddInfo(FString::Printf(TEXT("Maximum palm error through the hanging reach %.3f cm"), MaxPalmError));
	TestTrue(TEXT("Both palms track the rig inputs throughout the reach"), MaxPalmError < 0.5);

	// Exercise the saved rig graph and persistent work data, not just the C++ solver.
	// Keep the clip sample identical so that only the pendulum can cause secondary motion.
	auto& Drive = L->HangDrive;
	Drive.bEnabled = true;
	Drive.bRightLeads = true;
	L->LocalHangOffset = R->LocalHangOffset = FVector::ZeroVector;
	R->LocalLocation = RStart;
	MaxPalmError = 0;
	double ClipTime = 0;
	auto EvaluateSwing = [&]()
	{
		SetPose(ClipTime);
		Rig->SetDeltaTime(1.f / 60.f);
		Rig->Evaluate_AnyThread();
		MaxPalmError = FMath::Max3(MaxPalmError,
			FVector::Dist(Location(TEXT("LeftPalm_CR"), ERigElementType::Null), L->LocalLocation),
			FVector::Dist(Location(TEXT("RightPalm_CR"), ERigElementType::Null), R->LocalLocation));
		return Location(TEXT("pelvis"));
	};
	auto Chest = [&]() { return (Location(TEXT("upperarm_l")) + Location(TEXT("upperarm_r"))) * 0.5; };
	const FVector StartHip = EvaluateSwing();
	const FVector StartChest = Chest();
	const FVector StartHead = Location(TEXT("head"));
	Drive.Nudge = 1;
	double Lag = 0, LegLag = 0;
	const FVector StartLeg = Location(TEXT("foot_l")) - StartHip;
	for (int32 Tick = 0; Tick < 240; ++Tick)
	{
		const FVector Hip = EvaluateSwing();
		Lag = FMath::Max(Lag, ((Chest() - StartChest) - (Hip - StartHip)) | BodyRight);
		LegLag = FMath::Max(LegLag, (StartLeg - (Location(TEXT("foot_l")) - Hip)) | BodyRight);
	}
	AddInfo(FString::Printf(TEXT("Fixed grips: chest lead %.2f cm, leg lag %.2f cm, settled hip error %.2f cm"),
		Lag, LegLag, FVector::Dist(StartHip, Location(TEXT("pelvis")))));
	TestTrue(TEXT("A single nudge leads with the chest and trails with the legs"), Lag > 1 && LegLag > 1);
	TestTrue(TEXT("Residual momentum decays at rest"), Location(TEXT("pelvis")).Equals(StartHip, 1.5));

	double MaxFrameMotion = 0;
	struct FReachRise
	{
		double Midpoint = 0;
		double Peak = 0;
		double PeakChest = 0;
		double PeakHip = 0;
		double PeakHead = 0;
		double PeakShoulderChange = 0;
	};
	auto Stride = [&](const FVector& Direction, bool bContinuous, const FClimbHangSettings& Settings = FClimbHangSettings(),
		const FClimbBodySwingSettings& Swing = FClimbBodySwingSettings())
	{
		const FVector Step = Direction * Settings.StepDistance(Direction | Forward);
		Drive.BodySwingDamping = Swing.BodySwingDamping;
		Drive.TorsoAngularStiffness = Swing.TorsoAngularStiffness;
		Drive.SpineStiffness = Swing.SpineStiffness;
		Drive.ArmStiffness = Swing.ArmStiffness;
		Drive.ArmContraction = Swing.ArmContraction;
		Drive.ReachDelta = Step;
		Drive.bForwardTransfer = Direction == Forward;
		Drive.bRightLeads = (Direction | BodyRight) > 0.1 || Direction == Forward;
		FClimbLimbPin& Lead = Drive.bRightLeads ? *R : *L;
		FClimbLimbPin& Follow = Drive.bRightLeads ? *L : *R;
		const FVector A = Lead.LocalLocation, B = Follow.LocalLocation;
		const FVector Before = Location(TEXT("pelvis")), Above = Chest();
		const FName TrailShoulder = Drive.bRightLeads ? TEXT("upperarm_l") : TEXT("upperarm_r");
		FVector LastShoulder = Location(TrailShoulder), LastMotion = FVector::ZeroVector;
		double ReachSway = 0, PullLag = 0, PeakRoll = 0;
		FReachRise Rise;
		auto Phase = [&](ERogueHangPhase PhaseId, float Seconds)
		{
			Drive.Phase = PhaseId;
			const int32 Ticks = FMath::RoundToInt(Seconds * 60);
			for (int32 Tick = 1; Tick <= Ticks; ++Tick)
			{
				const double T = double(Tick) / Ticks;
				Drive.Progress = FMath::SmoothStep(0.0, 1.0, T);
				const FVector Travel = Step * (PhaseId == ERogueHangPhase::Pull ? Drive.Progress :
					(PhaseId >= ERogueHangPhase::Follow ? 1.0 : 0.0));
				// The flat-roof Bézier has vertical handles and an eased time parameter.
				double U = Drive.Progress;
				if (Drive.bForwardTransfer && Drive.IsFollowing())
				{
					const double Time = PhaseId == ERogueHangPhase::Pull ? T * Settings.PullTime : Settings.PullTime + T * Settings.FollowTime;
					U = FMath::SmoothStep(0.0, 1.0, Time / (Settings.PullTime + Settings.FollowTime));
				}
				const FVector AcrossStep = Step * FMath::SmoothStep(0.0, 1.0, U);
				if (PhaseId == ERogueHangPhase::Reach)
				{
					Lead.LocalLocation = A + AcrossStep - Up * (4.0 * Settings.ReachLift * U * (1 - U));
				}
				if (Drive.IsFollowing())
				{
					Follow.LocalLocation = B + AcrossStep - Up * (4.0 * Settings.FollowLift * U * (1 - U));
				}
				Lead.LocalHangOffset = A + Travel - Lead.LocalLocation;
				Follow.LocalHangOffset = B + Travel - Follow.LocalLocation;
				if (bContinuous)
				{
					ClipTime = FMath::Fmod(ClipTime + 1.0 / 60, double(Clip->GetPlayLength()));
				}
				const FVector LastHip = Location(TEXT("pelvis"));
				const FVector Hip = EvaluateSwing();
				const FVector Shoulder = Location(TrailShoulder);
				const FVector Motion = Shoulder - LastShoulder;
				if (PhaseId == ERogueHangPhase::Follow || PhaseId == ERogueHangPhase::Settle)
				{
					Rise.PeakShoulderChange = FMath::Max(Rise.PeakShoulderChange, (Motion - LastMotion).Size());
				}
				LastShoulder = Shoulder;
				LastMotion = Motion;
				MaxFrameMotion = FMath::Max(MaxFrameMotion, FVector::Dist(LastHip, Hip));
				// Keep the original idle height as the datum even across consecutive steps.
				Rise.PeakChest = FMath::Max(Rise.PeakChest, (Chest() - StartChest) | Up);
				Rise.PeakHip = FMath::Max(Rise.PeakHip, (Hip - StartHip) | Up);
				Rise.PeakHead = FMath::Max(Rise.PeakHead, (Location(TEXT("head")) - StartHead) | Up);
				if (PhaseId == ERogueHangPhase::Reach)
				{
					ReachSway = FMath::Max(ReachSway, FVector::VectorPlaneProject(Hip - Before, Up).Size());
					const double Height = (Chest() - Above) | Up;
					Rise.Peak = FMath::Max(Rise.Peak, Height);
					if (Tick == Ticks / 2)
					{
						Rise.Midpoint = Height;
					}
				}
				if (PhaseId == ERogueHangPhase::Pull || PhaseId == ERogueHangPhase::Follow)
				{
					PullLag = FMath::Max(PullLag, ((Chest() - Above) - (Hip - Before)) | Direction);
					PeakRoll = FMath::Max(PeakRoll, FMath::Abs((Location(TEXT("upperarm_r")) - Location(TEXT("upperarm_l"))) | Up));
				}
			}
		};
		Phase(ERogueHangPhase::Prepare, Settings.PrepareTime);
		Phase(ERogueHangPhase::Reach, Settings.ReachTime);
		Phase(ERogueHangPhase::Pull, Settings.PullTime);
		Phase(ERogueHangPhase::Follow, Settings.FollowTime);
		Phase(ERogueHangPhase::Settle, Settings.SettleTime);
		if (bContinuous)
		{
			return Rise;
		}
		Drive.Phase = ERogueHangPhase::Idle;
		for (int32 Tick = 0; Tick < 240; ++Tick)
		{
			EvaluateSwing();
		}
		AddInfo(FString::Printf(TEXT("Swing %s: reach sway %.2f, pull lag %.2f, shoulder height split %.2f, travel error %.2f cm"),
			*Direction.ToCompactString(), ReachSway, PullLag, PeakRoll, FVector::Dist(Location(TEXT("pelvis")), Before + Step)));
		TestTrue(TEXT("Weight transfer leads with the chest and tilts the shoulders"), ReachSway < 10 && PullLag > 2 && PeakRoll > 0.5);
		TestTrue(TEXT("One stride settles exactly one step away"), Location(TEXT("pelvis")).Equals(Before + Step, 1));
		return Rise;
	};
	for (const FVector& Direction : { BodyRight, Forward, -Forward, -BodyRight })
	{
		Stride(Direction, false);
	}
	// Feed the moving clip through immediate repeats, a reversal and a diagonal without idling.
	const FVector Diagonal = (Forward + BodyRight).GetSafeNormal();
	for (const FVector& Direction : { BodyRight, BodyRight, -BodyRight, Diagonal, -Diagonal })
	{
		Stride(Direction, true);
	}
	AddInfo(FString::Printf(TEXT("Peak hip movement over a 60 Hz frame %.2f cm"), MaxFrameMotion));
	TestTrue(TEXT("Consecutive exchanges keep a continuous hip pose"), MaxFrameMotion < 3.0);

	auto ResetHang = [&]()
	{
		ClipTime = 0;
		Drive = FRogueHangPhysicsModelDrive();
		L->LocalLocation = Grip - BodyRight * 24;
		R->LocalLocation = RStart;
		L->LocalHangOffset = R->LocalHangOffset = FVector::ZeroVector;
		EvaluateSwing();
		Drive.bEnabled = true;
		EvaluateSwing();
	};
	// Compare long lateral reaches from identical grips and idle poses, including the final IK limits.
	auto LateralReach = [&](const FClimbHangSettings& Settings, const FClimbBodySwingSettings& Swing)
	{
		ResetHang();
		const FReachRise Rise = Stride(BodyRight, false, Settings, Swing);
		AddInfo(FString::Printf(TEXT("%.0f cm stride, damping %.2f, contraction %.2f, chest rise midpoint %.2f cm, peak %.2f cm"),
			Settings.ReachDistance, Swing.BodySwingDamping, Swing.ArmContraction, Rise.Midpoint, Rise.Peak));
		return Rise;
	};
	FClimbHangSettings Tuning;
	FClimbBodySwingSettings SwingTuning;
	Tuning.ReachDistance = 40;
	const FReachRise Base = LateralReach(Tuning, SwingTuning);
	SwingTuning.BodySwingDamping = 0.5f;
	const FReachRise Damped = LateralReach(Tuning, SwingTuning);
	SwingTuning.ArmContraction = 0.7f;
	const FReachRise Reduced = LateralReach(Tuning, SwingTuning);
	Tuning.ReachDistance = 36;
	const FReachRise Shorter = LateralReach(Tuning, SwingTuning);
	TestTrue(TEXT("Damping alone barely changes mid-reach height"), FMath::Abs(Damped.Midpoint - Base.Midpoint) < 0.5);
	TestTrue(TEXT("Lower contraction reduces mid-reach lift"), Reduced.Midpoint < Damped.Midpoint);
	TestTrue(TEXT("Shorter reaches need less lift at full extension"), Shorter.Peak < Reduced.Peak);
	TestTrue(TEXT("A wide stride shares the reach across both arms"), Base.Peak < 8);

	// A long one-hand support used to let the chest fall away from the target, lifting the head 23 cm.
	FClimbHangSettings SlowStep;
	FClimbBodySwingSettings SlowSwing;
	SlowStep.ReachDistance = 33;
	SlowStep.PrepareTime = 0.2f;
	SlowStep.ReachTime = SlowStep.FollowTime = 0.4f;
	SlowStep.ReachLift = 8;
	SlowStep.FollowLift = 5;
	SlowSwing.BodySwingDamping = 0.4f;
	SlowSwing.TorsoAngularStiffness = 0.6f;
	SlowSwing.SpineStiffness = 0.5f;
	const FReachRise Slow = LateralReach(SlowStep, SlowSwing);
	AddInfo(FString::Printf(TEXT("Slow lateral peak chest %.2f hip %.2f head %.2f"), Slow.PeakChest, Slow.PeakHip, Slow.PeakHead));
	TestTrue(TEXT("Long support keeps the head and torso low through the entire exchange"),
		Slow.Peak < 6 && Slow.PeakChest < 7 && Slow.PeakHead < 7 && Slow.PeakHip < 9);
	for (const FVector& Direction : { BodyRight, BodyRight, -BodyRight, Forward, -Forward })
	{
		const FReachRise Repeat = Stride(Direction, true, SlowStep, SlowSwing);
		AddInfo(FString::Printf(TEXT("Repeated slow stride %s peak chest %.2f hip %.2f head %.2f"),
			*Direction.ToCompactString(), Repeat.PeakChest, Repeat.PeakHip, Repeat.PeakHead));
		TestTrue(TEXT("The animated clip stays low across repeated steps and reversals"),
			Repeat.PeakHead < 8 && Repeat.PeakChest < 8 && Repeat.PeakHip < 10);
	}
	// A stiff torso used to jump upward as the trailing arm straightened just before contact.
	// Check the change in displacement over consecutive 60 Hz frames, including the catch.
	SlowStep.FollowTime = 0.3f;
	SlowStep.FollowLift = 6;
	SlowSwing.BodySwingDamping = 0.6f;
	SlowSwing.TorsoAngularStiffness = 0.8f;
	SlowSwing.SpineStiffness = 0.7f;
	SlowSwing.ArmStiffness = 1.2f;
	for (float Distance : { 30.f, 38.f })
	{
		ResetHang();
		SlowStep.ForwardReachDistance = Distance;
		double PeakChange = 0;
		for (int32 Index = 0; Index < 5; ++Index)
		{
			PeakChange = FMath::Max(PeakChange, Stride(Forward, true, SlowStep, SlowSwing).PeakShoulderChange);
		}
		AddInfo(FString::Printf(TEXT("%.0f cm forward, peak trailing shoulder change %.3f cm/frame^2"), Distance, PeakChange));
		TestTrue(TEXT("The trailing shoulder eases into the forward catch"), PeakChange < 0.65);
	}
	AddInfo(FString::Printf(TEXT("Maximum swinging palm error %.3f cm"), MaxPalmError));
	TestTrue(TEXT("Swing preserves palm contacts and the navigation root"), MaxPalmError < 0.5 && Location(TEXT("root")).Equals(OriginalRoot, 0.01));

	// At a quarter turn on a moving wall, gravity can point along the raw
	// clip's shoulders. A valid heading still defines the whole hanging frame.
	ClipTime = 0.0;
	Drive = FRogueHangPhysicsModelDrive();
	Drive.bEnabled = Drive.Wall.bForced = true;
	const FVector WallFacing = FVector::VectorPlaneProject(Forward, Across).GetSafeNormal();
	const FVector Pivot = Rest + Across * 80.0;
	L->LocalGravityUp = R->LocalGravityUp = Across;
	L->LocalHangForward = R->LocalHangForward = WallFacing;
	L->LocalLocation = Pivot - (Across ^ WallFacing) * 12.0;
	R->LocalLocation = Pivot + (Across ^ WallFacing) * 12.0;
	L->LocalHangOffset = R->LocalHangOffset = FVector::ZeroVector;
	L->HangAlpha = R->HangAlpha = 1.f;
	const FVector WallHip = EvaluateSwing();
	TestTrue(TEXT("A vertical shoulder line still evaluates the suspended pose"), ((Pivot - WallHip) | Across) > 90.);

	// The pendulum has carried the holds past a half turn. The secured pair is
	// reversed in body space, while the rig receives one common contact center.
	const FVector WallRight = (Across ^ WallFacing).GetSafeNormal();
	Drive.bHasGripFrame = true;
	Drive.GripToWorld = FTransform::Identity;
	Drive.Wall.GripBlend = 1.;
	Drive.Wall.GripHalfSpacing = 4.;
	Drive.Wall.GripPalmInwardDegrees = 65.f;
	L->LocalLocation = R->LocalLocation = Pivot;
	L->LocalHangOffset = WallRight * 12.;
	R->LocalHangOffset = -L->LocalHangOffset;
	for (const FVector& Normal : { -WallFacing, WallFacing })
	{
		Drive.Wall.GripNormal = Normal;
		EvaluateSwing();
		const FVector ShoulderRight = (Location(TEXT("upperarm_r")) - Location(TEXT("upperarm_l"))).GetSafeNormal();
		const FVector Left = Location(TEXT("LeftPalm_CR"), ERigElementType::Null);
		const FVector Right = Location(TEXT("RightPalm_CR"), ERigElementType::Null);
		const FVector Split = FVector::VectorPlaneProject(Right - Left, Normal);
		TestTrue(TEXT("Palm targets follow the shoulders with either face against the wall"), (Split | ShoulderRight) > 7.);
		TestTrue(TEXT("Turning the palms keeps the wrists in order"),
			((Location(TEXT("hand_r")) - Location(TEXT("hand_l"))) | ShoulderRight) > 0.);
		TestTrue(TEXT("End-on shoulders bring the pair together"), Drive.Wall.GripHalfOffset(Normal).IsNearlyZero());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueClimbSharpCaseTest, "ActionRoguelike.Climb.SharpCeilingFixture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRogueClimbSharpCaseTest::RunTest(const FString& Parameters)
{
	// Exercise the saved assets and transforms in an isolated physics scene without changing the open editor map.
	UWorld* Map = LoadObject<UWorld>(nullptr, TEXT("/Game/ActionRougelike/Maps/TestClimbAngles.TestClimbAngles"));
	FTestWorldWrapper Scene;
	if (!TestNotNull(TEXT("Climb angle map"), Map) || !Scene.CreateTestWorld(EWorldType::GamePreview))
	{
		return false;
	}
	UWorld* World = Scene.GetTestWorld();
	FVector Entry = FVector::ZeroVector;
	FVector LoopCenter = FVector::ZeroVector;
	double WallY = 0.0;
	double CeilingZ = 0.0;
	int32 SurfaceCount = 0;
	for (AActor* Actor : Map->PersistentLevel->Actors)
	{
		if (Actor && (Actor->GetActorLabel() == TEXT("Sharp wall") || Actor->GetActorLabel() == TEXT("Sharp ceiling")
			|| Actor->GetActorLabel() == TEXT("Curved ceiling entry") || Actor->GetActorLabel() == TEXT("Inside Loop")))
		{
			const UStaticMeshComponent* Source = Actor->FindComponentByClass<UStaticMeshComponent>();
			if (!TestNotNull(TEXT("Surface"), Source))
			{
				return false;
			}
			// The level asset loads asynchronously. Register the test copy with its cooked triangles ready.
			UStaticMesh* Asset = Source->GetStaticMesh();
			if (!TestNotNull(TEXT("Climbable mesh"), Asset))
			{
				return false;
			}
			FStaticMeshCompilingManager::Get().FinishCompilation({ Asset });
			AActor* Copy = World->SpawnActor<AActor>();
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Copy);
			Copy->SetRootComponent(Mesh);
			Mesh->SetStaticMesh(Asset);
			Mesh->SetWorldTransform(Source->GetComponentTransform());
			Mesh->SetCollisionProfileName(Source->GetCollisionProfileName());
			Mesh->RegisterComponent();
			++SurfaceCount;
			if (Actor->GetActorLabel() == TEXT("Curved ceiling entry"))
			{
				Entry = Mesh->GetComponentLocation();
			}
			else if (Actor->GetActorLabel() == TEXT("Inside Loop"))
			{
				LoopCenter = Mesh->Bounds.Origin;
			}
			else if (Actor->GetActorLabel() == TEXT("Sharp wall"))
			{
				WallY = Mesh->Bounds.GetBox().Max.Y;
			}
			else if (Actor->GetActorLabel() == TEXT("Sharp ceiling"))
			{
				CeilingZ = Mesh->Bounds.GetBox().Min.Z;
			}
		}
	}
	if (!TestEqual(TEXT("Wall, roof, curved approach and loop"), SurfaceCount, 4))
	{
		return false;
	}

	// Measure one cm off each inside face even if the length of the roof changes.
	const FVector Start(Entry.X, WallY + 1.0, CeilingZ - 1.0);
	for (FVector Direction : { -FVector::RightVector, FVector::UpVector })
	{
		FHitResult Hit;
		TestTrue(TEXT("Climbable faces meet within one cm of the inside corner"),
			World->LineTraceSingleByChannel(Hit, Start, Start + Direction * 20, CLIMB_CHANNEL)
			&& Hit.ImpactNormal.Equals(-Direction, 0.001) && FMath::IsNearlyEqual(Hit.Distance, 1.f, 0.05f));
	}

	// Walk the capsule up the right wall, around the fillet and onto the flat section. Reuse the prior
	// frame between samples so a gap or a reversed normal breaks the same hand row the player needs.
	ACharacter* Body = World->SpawnActor<ACharacter>();
	UCapsuleComponent* Capsule = Body->GetCapsuleComponent();
	Capsule->InitCapsuleSize(34.f, 88.f);
	Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	URogueCharacterMoverComponent* Mover = NewObject<URogueCharacterMoverComponent>(Body);
	URogueClimbProfile* TestProfile = NewObject<URogueClimbProfile>(Mover);
	Mover->ClimbProfile = TestProfile;
	Mover->SetUpdatedComponent(Capsule);
	Mover->SetUpDirectionOverride(true, FVector::UpVector);
	Mover->LastPreSimDeltaSeconds = 1.f / 60.f;
	FMoverTimeStep TimeStep;
	TimeStep.BaseSimTimeMs = 0.0; // The default -1 precedes the initial grab cooldown.
	FMoverInputCmdContext Cmd;
	auto& Input = Cmd.InputCollection.FindOrAddMutableDataByType<FCharacterDefaultInputs>();

	// Entry input is world-space. Jump into the inside of the right wall 130 cm above the deck.
	Capsule->SetWorldLocationAndRotation(Entry + FVector(0, 450 - Capsule->GetScaledCapsuleRadius(), 130),
		FVector::RightVector.Rotation());
	Mover->AddGameplayTag(Mover_IsInAir);
	Input.SetMoveInput(EMoveInputType::DirectionalIntent, FVector::RightVector);
	Mover->RefreshClimbSurface(TimeStep, Cmd);
	TestTrue(TEXT("Right wall accepts an airborne grab"), Mover->CanClimbNow());

	Mover->RemoveGameplayTag(Mover_IsInAir);
	Mover->AddGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	Input.SetMoveInput(EMoveInputType::DirectionalIntent, FVector::ForwardVector);
	auto CheckSurface = [&](const FVector& Surface, const FVector& Normal, const FVector& Heading)
	{
		Capsule->SetWorldLocationAndRotation(Surface + Normal * Mover->GetClimbStandoff(),
			FRotationMatrix::MakeFromZX(Heading, -Normal).ToQuat());
		Mover->RefreshClimbSurface(TimeStep, Cmd);
		Mover->RefreshClimbUp(Cmd);
		const bool bValid = Mover->ValidateClimbStride(FVector::ForwardVector, nullptr, 0, NAME_None);
		const auto& Stride = Mover->ClimbStrideCheckDebug;
		return TestTrue(FString::Printf(TEXT("Forward stride at %s (move %d, facing %.2f, pose %d, fit %d)"),
			*Surface.ToCompactString(), Mover->CanMoveWhileClimbing(), Mover->ClimbUp | Heading, Stride.bHasPose, Stride.bFits),
			Mover->CanMoveWhileClimbing() && (Mover->ClimbUp | Heading) > 0.98 && bValid && Stride.bHasPose);
	};
	for (int32 Z = 130; Z < 250; Z += 15)
	{
		if (!CheckSurface(Entry + FVector(0, 450, Z), -FVector::RightVector, FVector::UpVector))
		{
			return false;
		}
	}
	// The forward column must obey the live map's turn limit even beyond the
	// idle grid. Probe the same stretch of the curve with both limits.
	const FVector CurveStart = Entry + FVector(0, 450, 250);
	if (!CheckSurface(CurveStart, -FVector::RightVector, FVector::UpVector))
	{
		return false;
	}
	auto BendBlocked = [&]()
	{
		return Mover->IsHangApproachBlocked(CurveStart, FVector::UpVector, CurveStart + FVector::UpVector * 55., FVector::DownVector);
	};
	TestFalse(TEXT("The approach march follows a traversable bend"), BendBlocked());
	{
		TGuardValue<float> StrictTurn(TestProfile->SurfaceMap.ClimbSurfaceMapMaxTurnPerCell, 0.1f);
		TestTrue(TEXT("The same bend stops a march with a tighter cell turn limit"), BendBlocked());
	}
	for (int32 Step = 1; Step <= 60; ++Step)
	{
		const FQuat Bend(FVector::ForwardVector, FMath::DegreesToRadians(1.5 * Step));
		const FVector N = Bend.RotateVector(-FVector::RightVector);
		if (!CheckSurface(Entry + FVector(0, 0, 250) - N * 450, N, Bend.RotateVector(FVector::UpVector)))
		{
			return false;
		}
	}
	// The curve and sharp wall share a roof. Keep the flat run clear of the
	// wall even at the tip of the capsule one predicted stride ahead.
	const double Clearance = Capsule->GetScaledCapsuleHalfHeight() + TestProfile->BracedClimbing.ClimbStrideFallbackDistance;
	const double FlatTravel = FMath::Min(330., Entry.Y - WallY - Clearance);
	const int32 Steps = FMath::CeilToInt(FlatTravel / 15.);
	for (int32 Step = 1; Step <= Steps; ++Step)
	{
		const double Travel = FlatTravel * Step / Steps;
		if (!CheckSurface(Entry + FVector(0, -Travel, 700), FVector::DownVector, -FVector::RightVector))
		{
			return false;
		}
	}
	TestTrue(TEXT("Flat ceiling reached from the curved entry"), Mover->IsClimbingCeiling());

	// At this end of the curve the transported heading is -Y. A suspended D reaches +X.
	// Run the suspended movement mode for the pulls, including wall contact regulation and the swept move.
	UBaseMovementMode* Mode = NewObject<URogueHangTraverseMode>(Mover);
	Mover->MovementModes.Add(URogueHangTraverseMode::ModeName, Mode);
	Mover->RefreshSharedSettings();
	Mode->OnRegistered(URogueHangTraverseMode::ModeName);
	Mover->CacheOwnerCharacter = Body;
	Mover->ClimbQueryParams.AddIgnoredActor(Body);
	Mover->CacheWalkingCapsuleSize();
	Capsule->SetCapsuleSize(20.f, 50.f);
	Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Mover->bClimbPinsArmed = true;
	TestProfile->LimbIK.LimbPinSurfaceOffset = 5.f;
	TestProfile->Capsule.ClimbCapsuleRadius = 20.f;
	TestProfile->Capsule.ClimbCapsuleHalfHeight = 50.f;
	TestProfile->Capsule.ClimbWallStandoff = 38.f;
	const FVector Roof = Entry + FVector(0, -FlatTravel, 700);
	const FVector Origin = Roof + FVector::DownVector * Mover->GetClimbStandoff();
	Capsule->SetWorldLocation(Origin);
	auto Hold = [](FClimbLimbPin& Pin, FVector Spot)
	{
		// A synthetic hold is a new contact. As on a real landing, discard the previous
		// target's smoothing history instead of interpolating across test setups.
		Pin = FClimbLimbPin();
		Pin.bPinned = Pin.bHasLastPin = true;
		Pin.Weight = 1.f;
		Pin.Location = Pin.LastPinLocation = Spot;
		Pin.Normal = Pin.LastPinNormal = FVector::DownVector;
	};
	const FVector BendAxis = FVector::ForwardVector;
	const FVector Right = -BendAxis; // the right hand on the approach wall stays on the same side
	const FVector LeftHold = Roof + FVector(24, -65, 0);
	const FVector RightHold = Roof + FVector(-24, -65, 0);
	// A braced climb can enter with one hand a stride ahead. Keep the same width and
	// centre as the flat-roof reference so the following travel checks also exercise recovery.
	const FVector Forward = -FVector::RightVector;
	Hold(Mover->LeftHandPin, LeftHold - Forward * 16);
	Hold(Mover->RightHandPin, RightHold + Forward * 16);
	using EPhase = URogueCharacterMoverComponent::EHangPhase;
	double MaxPlantSlide = 0.0;
	bool bSupportMatches = true;
	auto Tick = [&](FVector Stick)
	{
		Input.SetMoveInput(EMoveInputType::DirectionalIntent, Mover->ResolveClimbMoveInput(Stick));
		Mover->LastPreSimTimeMs += 1000.0 / 60.0;
		Mover->FinishHangRebase();
		Mover->RefreshClimbSurface(TimeStep, Cmd);
		Mover->RefreshClimbUp(Cmd);
		Mover->RefreshHangTraverse(Cmd);
		Mover->RefreshClimbStrideCheck(Cmd);
		Mover->RefreshFootProbes();
		Mover->RefreshLimbPins();
		if (Mover->IsHangControllingMove())
		{
			FSimulationTickParams Params;
			Params.MovingComps = FMovingComponentSet(Capsule);
			Params.TimeStep.StepMs = 1000.f / 60.f;
			Params.TimeStep.BaseSimTimeMs = Mover->LastPreSimTimeMs;
			Params.StartState.InputCmd = Cmd;
			Params.StartState.SyncState.MovementMode = URogueHangTraverseMode::ModeName;
			auto& Sync = Params.StartState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
			Sync.SetTransforms_WorldSpace(Capsule->GetComponentLocation(), Capsule->GetComponentRotation(),
				Capsule->GetComponentVelocity(), FVector::ZeroVector, nullptr);
			FMoverTickEndData End;
			Mode->GenerateMove(Params.StartState, Params.TimeStep, Params.ProposedMove);
			Mode->SimulationTick(Params, End);
		}
		Mover->HandlePostFinalize(FMoverSyncState(), FMoverAuxStateContext());
		const FRogueHangPhysicsModelDrive& Drive = Mover->LeftHandPin.HangDrive;
		if (Mover->IsHangControllingMove() && !Drive.bTransferring)
		{
			bSupportMatches &= Drive.bEnabled && Drive.Phase == Mover->HangStep.Phase
				&& Drive.Supports(0) == Mover->LeftHandPin.bPinned && Drive.Supports(1) == Mover->RightHandPin.bPinned;
		}
		for (const auto* Pin : { &Mover->LeftHandPin, &Mover->RightHandPin })
		{
			if (Mover->IsHangControllingMove() && Pin->bPinned)
			{
				const FVector WorldPalm = Body->GetMesh()->GetComponentTransform().TransformPosition(Pin->LocalLocation);
				MaxPlantSlide = FMath::Max(MaxPlantSlide, FVector::Dist(WorldPalm, Pin->Location + Pin->Normal * 5));
			}
		}
	};
	auto& L = Mover->LeftHandPin;
	auto& R = Mover->RightHandPin;
	auto KeepsWallFacing = [&]()
	{
		return L.Location.X > R.Location.X && Body->GetMesh()->GetComponentTransform()
			.TransformVectorNoScale(L.LocalHangForward).Equals(-Forward, 0.01);
	};
	bool bSupportedAtRest = true;
	int32 IdleReleases = 0;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		const bool bPlanted = L.bPinned && R.bPinned;
		Tick(FVector::ZeroVector);
		if (Frame == 24)
		{
			TestTrue(TEXT("An unpinned leg eases from its braced pose without planting"),
				FMath::IsNearlyEqual(Mover->LeftFootPin.HangAlpha, 0.5f, 0.01f) && Mover->LeftFootPin.Weight == 0.f);
		}
		IdleReleases += bPlanted && (!L.bPinned || !R.bPinned);
		bSupportedAtRest &= (L.bPinned || R.bPinned) && Capsule->GetComponentLocation().Equals(Origin, 0.01)
			&& KeepsWallFacing();
	}
	AddInfo(FString::Printf(TEXT("Entry stagger 32 cm, idle stagger %.3f cm, %d single-hand releases"),
		FMath::Abs((R.DisplayedWorld - L.DisplayedWorld) | Forward), IdleReleases));
	TestTrue(TEXT("Idle realigns staggered wall grips one at a time without capsule travel"),
		bSupportedAtRest && IdleReleases == 2 && L.bPinned && R.bPinned
		&& L.Location.Equals(LeftHold, 0.05) && R.Location.Equals(RightHold, 0.05)
		&& FMath::Abs((R.DisplayedWorld - L.DisplayedWorld) | Forward) < 0.05);
	TestTrue(TEXT("Suspension keeps the entry wall facing opposite surface up"),
		Mover->ClimbUp.Equals(Forward, 0.01) && KeepsWallFacing());

	const FVector D = FVector::RightVector;
	double Peak = 0.0;
	bool bOrder = true;
	bool bStaysHanging = true;
	int32 Leads = 0;
	int32 Follows = 0;
	for (int32 Frame = 0; Frame < 135; ++Frame)
	{
		const EPhase Before = Mover->HangStep.Phase;
		Tick(Frame < 65 ? D : FVector::ZeroVector); // release during the second reach
		const EPhase Phase = Mover->HangStep.Phase;
		Leads += Phase == EPhase::Reach && Before != Phase;
		Follows += Phase == EPhase::Follow && Before != Phase;
		if (Phase == EPhase::Reach)
		{
			Peak = FMath::Max(Peak, Roof.Z - R.DisplayedWorld.Z - TestProfile->LimbIK.LimbPinSurfaceOffset);
		}
		bOrder &= (Phase != EPhase::Reach || (!R.bPinned && L.bPinned))
			&& (Phase != EPhase::Follow || (R.bPinned && !L.bPinned))
			&& (Mover->GetHangMoveDelta().IsZero() || (Phase == EPhase::Pull && L.bPinned && R.bPinned));
		bStaysHanging &= Mover->bDeadHangSuspended && Mover->IsLowerBodyHanging() && Mover->GetClimbMoveSpeedFraction() == 0.f
			&& (L.bPinned || R.bPinned) && L.Weight == 1.f && R.Weight == 1.f && L.HangAlpha > 0.95f;
	}
	TestTrue(TEXT("The leading hand clears the ceiling by seven cm"), FMath::IsNearlyEqual(Peak, 7.0, 0.2));
	TestTrue(TEXT("D repeats right then left and completes its second pull after release"), Leads == 2 && Follows == 2 && bOrder && bStaysHanging);
	TestTrue(TEXT("Capsule and both palms translate exactly two steps"), L.bPinned && R.bPinned
		&& Capsule->GetComponentLocation().Equals(Origin + Right * 66, 0.05)
		&& L.Location.Equals(LeftHold + Right * 66, 0.05) && R.Location.Equals(RightHold + Right * 66, 0.05));

	for (int32 Frame = 0; Frame < 65; ++Frame)
	{
		Tick(Frame < 12 ? -D : FVector::ZeroVector);
		if (Frame == 10)
		{
			TestTrue(TEXT("A leads with the left hand"), !L.bPinned && R.bPinned);
		}
	}
	TestTrue(TEXT("One mirrored step"), Capsule->GetComponentLocation().Equals(Origin + Right * 33, 0.05));
	// Reverse midway through the lead. Finish D, then take a full A step from two grips.
	for (int32 Frame = 0; Frame < 125; ++Frame)
	{
		Tick(Frame < 13 ? D : Frame < 70 ? -D : FVector::ZeroVector);
		if (Frame == 20)
		{
			TestTrue(TEXT("Reversing waits for a two-hand rest"), !R.bPinned && L.bPinned);
		}
	}
	TestTrue(TEXT("Reverse returns to the same position with both hands planted"), L.bPinned && R.bPinned
		&& Capsule->GetComponentLocation().Equals(Origin + Right * 33, 0.05));
	AddInfo(FString::Printf(TEXT("Maximum post-move plant slide %.3f cm"), MaxPlantSlide));
	TestTrue(TEXT("Movement cannot carry a planted hand away"), MaxPlantSlide < 0.01);

	const FVector Center = Capsule->GetComponentLocation();
	AActor* Obstacle = World->SpawnActor<AActor>();
	UBoxComponent* Block = NewObject<UBoxComponent>(Obstacle);
	Obstacle->SetRootComponent(Block);
	Block->InitBoxExtent(FVector(2, 8, 8));
	Block->SetWorldLocation(Center + Right * 34);
	Block->SetCollisionResponseToAllChannels(ECR_Block);
	Block->RegisterComponent();
	Tick(D);
	TestTrue(TEXT("Blocked capsule rejects the step before lift-off"), Mover->HangStep.Phase == EPhase::Idle && L.bPinned && R.bPinned);
	Block->SetCollisionResponseToChannel(CLIMB_CHANNEL, ECR_Ignore);
	Tick(D);
	TestTrue(TEXT("A prop blocking only the capsule also prevents lift-off"),
		Mover->CanMoveWhileClimbing() && Mover->HangStep.Phase == EPhase::Idle && L.bPinned && R.bPinned);
	Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Tick(FVector::ZeroVector);
	const FVector W = FVector::ForwardVector;
	// Introduce a fresh offset just as input arrives. Both palms should finish the
	// first stride on the same row, with the same net travel as an aligned pair.
	Hold(L, LeftHold + Center - Origin + Forward * 5);
	Hold(R, RightHold + Center - Origin - Forward * 5);
	FVector Expected = Center;
	bool bKeptFacing = true;
	for (const FVector& Stick : { W, W, W + D, -W - D })
	{
		bool bReached = false;
		for (int32 Frame = 0; Frame < 65; ++Frame)
		{
			Tick(Frame < 12 ? Stick : FVector::ZeroVector);
			bReached |= Mover->HangStep.Phase == EPhase::Reach && (L.bPinned != R.bPinned);
			if (Frame == 20)
			{
				const double ExpectedYaw = FMath::RadiansToDegrees(FMath::Atan2(Stick.Y, Stick.X));
				TestTrue(TEXT("Gaze keeps the planned heading after input release"),
					FMath::IsNearlyEqual(double(L.HangDrive.LookYawDegrees), ExpectedYaw, 0.5));
			}
			bKeptFacing &= Mover->IsHangControllingMove() && Mover->IsLowerBodyHanging()
				&& L.HangAlpha >= 0.95f && KeepsWallFacing();
		}
		const double Distance = Stick == W ? 30.0 : 31.5; // diagonals halfway between 30 forward and 33 sideways
		Expected += (-Forward * Stick.X + Right * Stick.Y).GetSafeNormal() * Distance;
		TestTrue(FString::Printf(TEXT("Hanging stride %s moves both hands and the capsule"), *Stick.ToCompactString()),
			bReached && L.bPinned && R.bPinned && Capsule->GetComponentLocation().Equals(Expected, 0.05)
			&& L.Location.Equals(LeftHold + Expected - Origin, 0.05) && R.Location.Equals(RightHold + Expected - Origin, 0.05));
	}
	AddInfo(FString::Printf(TEXT("Travel stagger after repeated W and diagonals %.3f cm"),
		FMath::Abs((R.DisplayedWorld - L.DisplayedWorld) | Forward)));
	TestTrue(TEXT("Repeated W and diagonals preserve the wall facing"), bKeptFacing);
	TestTrue(TEXT("Longitudinal pulls also keep the planted palms still"), MaxPlantSlide < 0.01);

	// An extended S press performs just one half-turn. Check the animated heading
	// separately from the capsule and the surface frame, which must not turn.
	const FVector OldLeft = L.Location, OldRight = R.Location;
	// Obstruct both candidates for the transfer grip without moving either original hold.
	Block->SetBoxExtent(FVector(7, 7, 3));
	Block->SetWorldLocation(OldLeft + (Right - Forward) * 5.5 + FVector::DownVector * 8);
	Block->SetCollisionResponseToChannel(CLIMB_CHANNEL, ECR_Block);
	Block->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Tick(-W);
	TestTrue(TEXT("An obstructed handoff leaves both original holds in place"),
		Mover->IsHangControllingMove() && !Mover->HangStep.Turn.Active() && !Mover->bHangTurnQueued && L.bPinned && R.bPinned
		&& L.Location.Equals(OldLeft, 0.05) && R.Location.Equals(OldRight, 0.05));
	Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Tick(FVector::ZeroVector);
	const FTransform BeforeTurn = Capsule->GetComponentTransform();
	// Feed the mover's turn into the saved Control Rig, including both real hand arcs.
	// The fixture's bare character lacks Manny's mesh rotation. Recreate that basis once.
	FHangTestRig Pose;
	if (!Pose.Init(*this))
	{
		return false;
	}
	Pose.SetPose(0);
	const FVector RigRight = (Pose.Location(TEXT("upperarm_r")) - Pose.Location(TEXT("upperarm_l"))).GetSafeNormal();
	const FQuat ToRig = FRotationMatrix::MakeFromZY(FVector::UpVector, RigRight).ToQuat()
		* FRotationMatrix::MakeFromZY(Forward, Right).ToQuat().Inverse();
	const FVector RigUp = ToRig.RotateVector(FVector::UpVector);
	const FVector RigOrigin = Pose.Location(TEXT("pelvis")) + RigUp * 40 + FVector::UpVector * 65;
	const FVector PalmCenter = (OldLeft + OldRight) * 0.5 + FVector::DownVector * TestProfile->LimbIK.LimbPinSurfaceOffset;
	// The copied pins use Manny's basis. Supply its matching mesh transform so
	// world-space drive inputs (including ReachDelta) stay in the fixture world.
	const FTransform RigToWorld(ToRig.Inverse(), PalmCenter - ToRig.UnrotateVector(RigOrigin));
	auto EvaluateTurn = [&](double Time)
	{
		const FTransform Mesh = Body->GetMesh()->GetComponentTransform();
		auto CopyPin = [&](const FClimbLimbPin& From, FClimbLimbPin& To)
		{
			To = From;
			To.LocalLocation = RigToWorld.InverseTransformPosition(Mesh.TransformPosition(From.LocalLocation));
			To.LocalNormal = ToRig.RotateVector(Mesh.TransformVectorNoScale(From.LocalNormal));
			To.LocalGravityUp = RigUp;
			To.LocalHangForward = ToRig.RotateVector(Mesh.TransformVectorNoScale(From.LocalHangForward));
			To.LocalHangOffset = ToRig.RotateVector(Mesh.TransformVector(From.LocalHangOffset));
			To.HangDrive.GripToWorld = RigToWorld;
		};
		CopyPin(L, *Pose.Left);
		CopyPin(R, *Pose.Right);
		Pose.SetPose(FMath::Fmod(Time, double(Pose.Clip->GetPlayLength())));
		Pose.Rig->SetDeltaTime(1.f / 60.f);
		Pose.Rig->Evaluate_AnyThread();
	};
	EvaluateTurn(0);
	// Recover the face direction from the final head bone, independent of its local axes.
	const FRigElementKey HeadKey(TEXT("head"), ERigElementType::Bone);
	auto Reference = [&](FName Name)
	{
		return Pose.Bones->GetInitialGlobalTransform(FRigElementKey(Name, ERigElementType::Bone)).GetLocation();
	};
	const FVector RestForward = ((Reference(TEXT("upperarm_r")) - Reference(TEXT("upperarm_l"))) ^ FVector::UpVector).GetSafeNormal();
	const FVector FaceAxis = Pose.Bones->GetInitialGlobalTransform(HeadKey).InverseTransformVectorNoScale(RestForward);
	auto HeadYaw = [&]()
	{
		const FVector Gaze = Pose.Bones->GetGlobalTransform(HeadKey).TransformVectorNoScale(FaceAxis);
		const FVector Ahead = Pose.Left->LocalHangForward;
		return FMath::RadiansToDegrees(FMath::Atan2(Gaze | (RigUp ^ Ahead), Gaze | Ahead));
	};
	double TurnLead = 0, IdleDrift = 0;
	double MaxPelvisLag = 0., FinalPelvisLag = 0.;
	const FVector InitialHead = Pose.Location(TEXT("head"));
	FVector PrevHip = Pose.Location(TEXT("pelvis"));
	double MaxHipStep = 0, MaxHeadRise = 0, MaxPalmError = 0, MinAlignment = 1;
	auto Facing = [&]() { return Body->GetMesh()->GetComponentTransform().TransformVectorNoScale(L.LocalHangForward); };
	FVector LastFacing = Facing();
	double MinGap = TNumericLimits<double>::Max();
	bool bTurnStable = true, bPassedLeft = false, bRightFirst = false, bLeftSecond = false;
	int32 Turns = 0;
	for (int32 Frame = 0; Frame < 160; ++Frame)
	{
		const bool bWasTurning = Mover->HangStep.Turn.Active();
		Tick(-W);
		Turns += !bWasTurning && Mover->HangStep.Turn.Active();
		EvaluateTurn((Frame + 1) / 60.0);
		if (Frame == 8)
		{
			TurnLead = HeadYaw();
		}
		if (Frame >= 100)
		{
			IdleDrift = FMath::Max(IdleDrift, FMath::Abs(HeadYaw()));
		}
		const FVector Hip = Pose.Location(TEXT("pelvis"));
		const FVector Shoulders = (Pose.Location(TEXT("upperarm_r")) - Pose.Location(TEXT("upperarm_l"))).GetSafeNormal();
		MinAlignment = FMath::Min(MinAlignment, Shoulders | (RigUp ^ Pose.Left->LocalHangForward));
		const FVector Hips = (Pose.Location(TEXT("thigh_r")) - Pose.Location(TEXT("thigh_l"))).GetSafeNormal();
		FinalPelvisLag = FMath::RadiansToDegrees(FMath::Atan2(RigUp | (Shoulders ^ Hips), Shoulders | Hips));
		MaxPelvisLag = FMath::Max(MaxPelvisLag, FinalPelvisLag);
		MaxHipStep = FMath::Max(MaxHipStep, FVector::Dist(PrevHip, Hip));
		PrevHip = Hip;
		MaxHeadRise = FMath::Max(MaxHeadRise, (Pose.Location(TEXT("head")) - InitialHead) | RigUp);
		MaxPalmError = FMath::Max3(MaxPalmError,
			FVector::Dist(Pose.Location(TEXT("LeftPalm_CR"), ERigElementType::Null), Pose.Left->LocalLocation),
			FVector::Dist(Pose.Location(TEXT("RightPalm_CR"), ERigElementType::Null), Pose.Right->LocalLocation));
		bRightFirst |= L.bPinned && !R.bPinned && L.Location.Equals(OldLeft, 0.05);
		bLeftSecond |= bRightFirst && !L.bPinned && R.bPinned;
		bPassedLeft |= Facing().Equals(-Right, 0.01);
		MinGap = FMath::Min(MinGap, FVector::Dist(L.DisplayedWorld, R.DisplayedWorld));
		bTurnStable &= (L.bPinned || R.bPinned) && (LastFacing | Facing()) > 0.98
			&& Mover->GetHangMoveDelta().IsZero() && Capsule->GetComponentTransform().Equals(BeforeTurn, 0.01)
			&& Mover->ClimbUp.Equals(Forward, 0.01);
		LastFacing = Facing();
	}
	AddInfo(FString::Printf(TEXT("Held S turns %d, closest palms %.2f cm, facing %s"), Turns, MinGap, *Facing().ToCompactString()));
	AddInfo(FString::Printf(TEXT("Turn rig: shoulder alignment %.3f, hip step %.2f, head rise %.2f, palm error %.3f cm"),
		MinAlignment, MaxHipStep, MaxHeadRise, MaxPalmError));
	TestTrue(TEXT("The rig turns continuously below the roof with both palms tracking"),
		MinAlignment > 0.95 && MaxHipStep < 3 && MaxHeadRise < 8 && MaxPalmError < 0.5);
	AddInfo(FString::Printf(TEXT("Ceiling turn pelvis lag %.2f deg peak, %.2f deg settled"), MaxPelvisLag, FinalPelvisLag));
	TestTrue(TEXT("The pelvis follows the leftward turn and realigns"), MaxPelvisLag > 8. && FMath::Abs(FinalPelvisLag) < 5.);
	AddInfo(FString::Printf(TEXT("Turn lead %.2f degrees, idle gaze drift %.2f degrees"), TurnLead, IdleDrift));
	TestTrue(TEXT("The head leads left, then faces forward through the idle clip"), TurnLead < -5 && IdleDrift < 1);
	TestTrue(TEXT("Held S turns once to the left with continuous support and no capsule travel"),
		Turns == 1 && bTurnStable && bPassedLeft && bRightFirst && bLeftSecond && MinGap > 8);
	TestTrue(TEXT("The turn exchanges the exact holds and ends facing the opposite way"),
		Mover->HangStep.Phase == EPhase::Idle && Facing().Equals(Forward, 0.01) && L.bPinned && R.bPinned
		&& L.Location.Equals(OldRight, 0.05) && R.Location.Equals(OldLeft, 0.05));
	int32 GazeFrame = 160;
	for (const FVector& Stick : { D, -D, W })
	{
		for (int32 Frame = 0; Frame < 65; ++Frame)
		{
			Tick(Frame < 12 ? Stick : FVector::ZeroVector);
			EvaluateTurn(++GazeFrame / 60.0);
			if (Frame == 28)
			{
				const double Yaw = HeadYaw();
				AddInfo(FString::Printf(TEXT("After turn, input %s head yaw %.2f degrees"), *Stick.ToCompactString(), Yaw));
				TestTrue(TEXT("The head follows the stride through the pull after turning"),
					FMath::IsNearlyEqual(Yaw, 70.0 * Stick.Y, 5.0));
			}
			if (Frame == 10)
			{
				TestTrue(TEXT("Leading hand follows the new facing"), Stick == -D ? !L.bPinned && R.bPinned : L.bPinned && !R.bPinned);
			}
		}
		Expected += Forward * Stick.X * 30 - Right * Stick.Y * 33;
		TestTrue(TEXT("D, A and W travel relative to the turned shoulders"),
			Capsule->GetComponentLocation().Equals(Expected, 0.05) && Facing().Equals(Forward, 0.01));
	}
	// A tap during a stride waits until both hands arrive. A second turn restores the original order.
	TestProfile->Ceiling.HangClimb.HeadLook.TurnLead = 12.f;
	TestProfile->Ceiling.HangClimb.HeadLook.SmoothingTime = 0.f;
	bool bCheckedTurnLead = false;
	for (int32 Frame = 0; Frame < 145; ++Frame)
	{
		Tick(Frame < 10 ? W : Frame == 12 ? -W : FVector::ZeroVector);
		EvaluateTurn(++GazeFrame / 60.0);
		if (Mover->HangStep.Turn.Active())
		{
			bTurnStable &= Capsule->GetComponentLocation().Equals(Center, 0.05);
			if (!bCheckedTurnLead)
			{
				TestTrue(TEXT("Zero smoothing applies the custom turn lead immediately"), FMath::IsNearlyEqual(HeadYaw(), -12.0, 0.1));
				bCheckedTurnLead = true;
			}
		}
	}
	TestProfile->Ceiling.HangClimb.HeadLook = FClimbHangLookSettings();
	TestTrue(TEXT("A queued S finishes the forward step before turning back"),
		bCheckedTurnLead && bTurnStable && KeepsWallFacing() && L.bPinned && R.bPinned && Capsule->GetComponentLocation().Equals(Center, 0.05)
		&& L.Location.Equals(LeftHold + Center - Origin, 0.05) && R.Location.Equals(RightHold + Center - Origin, 0.05));

	// A W tap during the exchange must survive until the new facing is committed.
	TestProfile->Ceiling.HangClimb.ForwardReachDistance = 26.f;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (int32 Frame = 0; Frame < 145; ++Frame)
		{
			Tick(Frame == 0 ? -W : Frame == 20 ? W : FVector::ZeroVector);
		}
		const FVector Destination = Pass == 0 ? Center + Forward * 26 : Center;
		TestTrue(TEXT("W during a turn takes exactly one step in the new direction"),
			L.bPinned && R.bPinned && Mover->HangStep.Phase == EPhase::Idle
			&& Capsule->GetComponentLocation().Equals(Destination, 0.05) && Mover->bHangFacingReversed == (Pass == 0));
	}

	// A short input during the idle correction must produce exactly one step.
	Hold(L, LeftHold + Center - Origin + Forward * 18);
	Hold(R, RightHold + Center - Origin - Forward * 18);
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		Tick(Frame == 8 ? -D : FVector::ZeroVector);
	}
	TestTrue(TEXT("Tap during realignment is preserved and moves exactly one step"),
		L.bPinned && R.bPinned && L.Location.Equals(LeftHold, 0.05) && R.Location.Equals(RightHold, 0.05)
		&& Capsule->GetComponentLocation().Equals(Origin, 0.05) && Mover->HangStep.Phase == EPhase::Idle);
	AddInfo(FString::Printf(TEXT("Maximum post-move plant slide including realignment %.3f cm"), MaxPlantSlide));
	TestTrue(TEXT("Corrective reaches keep support planted"), MaxPlantSlide < 0.01);

	// A Blueprint edit during the reach takes effect on the next step, keeping this
	// arc, the support transfer and the swept pull on the same settings.
	TestProfile->Ceiling.HangClimb.ReachDistance = 24.f;
	TestProfile->Ceiling.HangClimb.ReachTime = 0.4f;
	TestProfile->Ceiling.HangClimb.ReachLift = 10.f;
	TestProfile->BodySwing.BodySwingDamping = 0.65f;
	TestProfile->BodySwing.TorsoAngularStiffness = 0.2f;
	TestProfile->BodySwing.SpineStiffness = 0.8f;
	TestProfile->BodySwing.ArmStiffness = 1.15f;
	TestProfile->BodySwing.ArmContraction = 0.7f;
	TestProfile->Ceiling.HangClimb.HeadLook.MaxYaw = 35.f;
	TestProfile->Ceiling.HangClimb.HeadLook.UpwardPitch = 12.f;
	TestProfile->Ceiling.HangClimb.HeadLook.SmoothingTime = 0.f;
	TestProfile->Ceiling.HangClimb.SettleTime = 0.1f;
	Peak = 0;
	int32 ReachTicks = 0, SettleTicks = 0;
	bool bKeptTuning = true;
	for (int32 Frame = 0; Frame < 80; ++Frame)
	{
		Tick(Frame < 10 ? D : FVector::ZeroVector);
		EvaluateTurn(++GazeFrame / 60.0);
		if (Mover->HangStep.Phase == EPhase::Reach)
		{
			++ReachTicks;
			const FVector Look = Pose.Bones->GetGlobalTransform(HeadKey).TransformVectorNoScale(FaceAxis);
			const double Pitch = FMath::RadiansToDegrees(FMath::Asin(Look | RigUp));
			bKeptTuning &= FMath::IsNearlyEqual(HeadYaw(), 35.0, 0.1) && FMath::IsNearlyEqual(Pitch, 12.0, 0.1);
			Peak = FMath::Max(Peak, Roof.Z - R.DisplayedWorld.Z - TestProfile->LimbIK.LimbPinSurfaceOffset);
			bKeptTuning &= FMath::IsNearlyEqual(L.HangDrive.BodySwingDamping, 0.65f)
				&& FMath::IsNearlyEqual(L.HangDrive.TorsoAngularStiffness, 0.2f)
				&& FMath::IsNearlyEqual(L.HangDrive.SpineStiffness, 0.8f)
				&& FMath::IsNearlyEqual(L.HangDrive.ArmStiffness, 1.15f)
				&& FMath::IsNearlyEqual(L.HangDrive.ArmContraction, 0.7f);
			if (ReachTicks == 1)
			{
				AddInfo(FString::Printf(TEXT("Custom head look: yaw %.2f, pitch %.2f degrees"), HeadYaw(), Pitch));
				bKeptTuning &= L.HangDrive.ReachDelta.Equals(Right * 24, 0.05);
				TestProfile->Ceiling.HangClimb = FClimbHangSettings();
				TestProfile->BodySwing = FClimbBodySwingSettings();
			}
		}
		SettleTicks += Mover->HangStep.Phase == EPhase::Settle;
	}
	TestTrue(TEXT("Custom tuning controls both grips, the body, the hand arc and the phase clocks"),
		bKeptTuning && ReachTicks == 24 && SettleTicks == 6 && FMath::IsNearlyEqual(Peak, 10.0, 0.2)
		&& Capsule->GetComponentLocation().Equals(Origin + Right * 24, 0.05)
		&& L.Location.Equals(LeftHold + Right * 24, 0.05) && R.Location.Equals(RightHold + Right * 24, 0.05));

	// Move the two-grip rest close to the edge of the saved 660 cm roof. The new leading
	// hand would be over empty space while the capsule itself still fits.
	Capsule->SetWorldLocation(Origin + Right * 295);
	Hold(L, LeftHold + Right * 295);
	Hold(R, RightHold + Right * 295);
	for (int32 Frame = 0; Frame < 90; ++Frame)
	{
		Tick(FVector::ZeroVector);
	}
	Tick(D);
	TestTrue(TEXT("A missing lead grip holds both hands at the roof edge"),
		Mover->IsHangControllingMove() && Mover->CanMoveWhileClimbing() && Mover->HangStep.Phase == EPhase::Idle && L.bPinned && R.bPinned);

	// Face the entry wall and press W until the wall takes over. At every exchange both
	// hands must be on the radius of the fixture, including steps that straddle the flat seam.
	const FVector BendCenter = Entry + FVector(0, 0, 250);
	const FVector ToSeam = -Forward * (FlatTravel - 30.);
	Capsule->SetWorldLocation(Origin + ToSeam);
	Hold(L, LeftHold + ToSeam);
	Hold(R, RightHold + ToSeam);
	bool bFollowedCurve = true;
	auto OnRoof = [&](const FClimbLimbPin& Pin)
	{
		if (!Pin.bPinned) { return true; }
		const FVector P = Pin.Location - BendCenter;
		return FMath::Abs(FVector2D(FMath::Max(0.0, P.Y), P.Z).Size() - 450.0) < 1.0;
	};
	for (int32 Frame = 0; Frame < 1200 && Mover->IsClimbingCeiling(); ++Frame)
	{
		Tick(W);
		if (Mover->IsClimbingCeiling())
		{
			bFollowedCurve &= KeepsWallFacing() && (L.bPinned || R.bPinned) && OnRoof(L) && OnRoof(R);
		}
	}
	auto FinishRecovery = [&]()
	{
		TestTrue(TEXT("The curve hands off through upright recovery"),
			Mover->HangTransfer.Kind == URogueCharacterMoverComponent::EHangTransfer::SmoothExit);
		for (int32 Frame = 0; Frame < 90 && Mover->HangTransfer.Active(); ++Frame)
		{
			Tick(W);
		}
		TestTrue(TEXT("Wall up is upright before locomotion resumes"), Mover->ClimbUp.Z > 0. && !Mover->HangTransfer.Active());
		TestTrue(TEXT("Held W cannot reverse this transfer"), Mover->ResolveClimbMoveInput(W).IsZero());
		Mover->ResolveClimbMoveInput(FVector::ZeroVector);
	};
	FinishRecovery();
	AddInfo(FString::Printf(TEXT("W exit at %s, surface normal %s"), *(Capsule->GetComponentLocation() - BendCenter).ToCompactString(),
		*Mover->ClimbFrameNormal.ToCompactString()));
	TestTrue(TEXT("W follows facing back to the braced wall without swapping grips"),
		bFollowedCurve && !Mover->IsClimbingCeiling() && Mover->CanClimbNow() && !Mover->IsHangControllingMove()
		&& L.Location.X > R.Location.X && Mover->HangStep.Phase == EPhase::Idle);

	// Turn on the curve after realigning staggered wall grips. Hold W during the
	// exchange and continue onto the flat ceiling once the two-hand turn completes.
	const FQuat WallBend(BendAxis, FMath::DegreesToRadians(69.0));
	const FVector N = WallBend.RotateVector(-FVector::RightVector);
	const FVector Up = WallBend.RotateVector(FVector::UpVector);
	Mover->ClimbFrameLocation = BendCenter - N * 450.0;
	Mover->ClimbFrameNormal = N;
	Mover->ClimbUp = Up;
	Capsule->SetWorldLocationAndRotation(BendCenter - N * (450.0 - Mover->GetClimbStandoff()),
		FRotationMatrix::MakeFromZX(Up, -N).ToQuat());
	const FVector LeftN = FQuat(BendAxis, 49.0 / 450.0).RotateVector(N);
	const FVector RightN = FQuat(BendAxis, 81.0 / 450.0).RotateVector(N);
	Hold(L, BendCenter - LeftN * 450.0 - Right * 24);
	Hold(R, BendCenter - RightN * 450.0 + Right * 24);
	L.Normal = L.LastPinNormal = LeftN;
	R.Normal = R.LastPinNormal = RightN;
	auto FinishEntry = [&]()
	{
		// The fixture just teleported to a new surface with fresh grips.
		Mover->bClimbMapHeld = Mover->bDeadHangSuspended = false;
		Mover->DeadHangAlpha = 0.f;
		Tick(FVector::ZeroVector);
		TestTrue(TEXT("The bend keeps the continuous frame"),
			Mover->HangTransfer.Kind == URogueCharacterMoverComponent::EHangTransfer::SmoothEntry);
		for (int32 Frame = 0; Frame < 90 && Mover->HangTransfer.Active(); ++Frame)
		{
			Tick(FVector::ZeroVector);
		}
		TestTrue(TEXT("Ready for a fresh turn input"), !Mover->HangTransfer.Active() && Mover->DeadHangAlpha > 0.99f);
	};
	FinishEntry();
	double CurveStagger = -1.0;
	bool bTurnStarted = false;
	for (int32 Frame = 0; Frame < 850 && Capsule->GetComponentLocation().Y > Entry.Y - 40; ++Frame)
	{
		Tick(bTurnStarted ? W : -W);
		bTurnStarted |= Mover->HangStep.Turn.Active();
		if (Mover->IsHangControllingMove())
		{
			bFollowedCurve &= Mover->IsLowerBodyHanging() && OnRoof(L) && OnRoof(R);
			if (Mover->HangStep.Phase == EPhase::Settle)
			{
				CurveStagger = FMath::Max(CurveStagger, FMath::Abs((R.DisplayedWorld - L.DisplayedWorld) | Mover->ClimbUp));
			}
		}
	}
	AddInfo(FString::Printf(TEXT("Maximum settled stagger across the curved entry %.3f cm"), CurveStagger));
	TestTrue(TEXT("Turn realigns the wall grips before crossing the curve"), CurveStagger >= 0.0 && CurveStagger < 1.5);
	TestTrue(TEXT("W after turning crosses the curved seam with swapped grips"),
		bTurnStarted && Mover->bHangFacingReversed && Facing().Equals(Forward, 0.01) && L.Location.X < R.Location.X
		&& Mover->IsHangControllingMove() && bFollowedCurve && Capsule->GetComponentLocation().Y <= Entry.Y - 40);

	// Finish the exchange and detach before starting the independent loop case.
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		Tick(FVector::ZeroVector);
	}
	Mover->RemoveGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	Mover->RefreshHangTraverse(Cmd);
	Mover->AddGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	Mover->bClimbOnCeiling = false;

	// A fresh suspension gets a fresh S press. Turn once and follow the loop with W.
	FHitResult Top;
	if (TestTrue(TEXT("Inside of the loop"), World->LineTraceSingleByChannel(Top, LoopCenter,
		LoopCenter + FVector::UpVector * 900, CLIMB_CHANNEL, Mover->ClimbQueryParams)))
	{
		const double Radius = Top.Distance;
		const FQuat StartBend(BendAxis, FMath::DegreesToRadians(64.0));
		const FVector LoopNormal = StartBend.RotateVector(-FVector::RightVector);
		const FVector LoopHeading = StartBend.RotateVector(FVector::UpVector);
		Mover->ClimbFrameLocation = LoopCenter - LoopNormal * Radius;
		Mover->ClimbFrameNormal = LoopNormal;
		Mover->ClimbUp = LoopHeading;
		Mover->DeadHangAlpha = 0.f;
		Mover->bDeadHangSuspended = false;
		Mover->DeadHangArmSimTimeMs = Mover->LastPreSimTimeMs;
		Capsule->SetWorldLocationAndRotation(LoopCenter - LoopNormal * (Radius - Mover->GetClimbStandoff()),
			FRotationMatrix::MakeFromZX(LoopHeading, -LoopNormal).ToQuat());
		const FVector HandN = FQuat(BendAxis, 65.0 / Radius).RotateVector(LoopNormal);
		Hold(L, LoopCenter - HandN * Radius - Right * 24);
		Hold(R, LoopCenter - HandN * Radius + Right * 24);
		L.Normal = L.LastPinNormal = R.Normal = R.LastPinNormal = HandN;
		FinishEntry();
		bool bStayedSuspended = true;
		bTurnStarted = false;
		for (int32 Frame = 0; Frame < 2500; ++Frame)
		{
			Tick(bTurnStarted ? W : -W);
			bTurnStarted |= Mover->HangStep.Turn.Active();
			if (!Mover->IsClimbingCeiling())
			{
				break;
			}
			bStayedSuspended &= Mover->IsHangControllingMove() && (L.bPinned || R.bPinned)
				&& Mover->IsLowerBodyHanging();
		}
		FinishRecovery();
		AddInfo(FString::Printf(TEXT("Loop exit %s, heading %s"),
			*(Capsule->GetComponentLocation() - LoopCenter).ToCompactString(), *Mover->ClimbUp.ToCompactString()));
		TestTrue(TEXT("S then W hands the new grip order to an upright climb on the far wall"),
			bTurnStarted && bStayedSuspended && L.Location.X < R.Location.X && !Mover->bHangFacingReversed
			&& Mover->ClimbUp.Z > 0 && !Mover->IsHangControllingMove() && Mover->CanClimbNow()
			&& Capsule->GetComponentLocation().Y < LoopCenter.Y - Radius * 0.45);
	}
	// Approach the square crease on its wall. No curved entry or simulated jump
	// straight to the roof. Exercise the mixed-contact interval in both directions.
	Mover->bClimbMapHeld = Mover->bClimbOnCeiling = Mover->bHangFacingReversed = false;
	Mover->bHangControlsMove = Mover->bDeadHangSuspended = false;
	Mover->DeadHangAlpha = 0.f;
	// Use the real braced pose on this section. The bare ACharacter above has no
	// foot sockets, so its next ordinary idle tick cannot confirm either foothold.
	USkeletalMesh* Manny = LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple.SKM_Manny_Simple"));
	const auto* DefaultProfile = LoadObject<URogueClimbProfile>(nullptr,
		TEXT("/Game/ActionRougelike/Player/DA_Climb_Default.DA_Climb_Default"));
	if (!TestNotNull(TEXT("Manny"), Manny) || !TestNotNull(TEXT("Player climb profile"), DefaultProfile))
	{
		Mode->OnUnregistered();
		return false;
	}
	TestProfile->BracedClimbing.ClimbIdleClip = DefaultProfile->BracedClimbing.ClimbIdleClip;
	Body->GetMesh()->SetSkeletalMeshAsset(Manny);
	Body->GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -88.), FRotator(0, -90, 0));
	Mover->SetPrimaryVisualComponent(Body->GetMesh());
	Mover->SetBaseVisualComponentTransform(Body->GetMesh()->GetRelativeTransform());
	const FVector Junction(Entry.X, WallY, CeilingZ);
	double HandHeight, FootHeight;
	Mover->GetClimbSeedRowHeights(HandHeight, FootHeight);
	const FVector Brace = Junction - FVector::UpVector * (HandHeight + 55.);
	Mover->ClimbUp = FVector::UpVector;
	Mover->ClimbFrameLocation = Brace;
	Mover->ClimbFrameNormal = FVector::RightVector;
	Capsule->SetWorldLocationAndRotation(Brace + FVector::RightVector * Mover->GetClimbStandoff(), (-FVector::RightVector).Rotation());
	for (int32 Side = 0; Side < 2; ++Side)
	{
		auto& Foot = Mover->GetLimbPin(Side);
		auto& Palm = Mover->GetLimbPin(Side + 2);
		const FVector Offset = FVector::ForwardVector * (Side ? 21. : -21.);
		// The left hand trails too far to use it as the origin of the reach check.
		Hold(Palm, Brace + Offset + FVector::UpVector * (HandHeight - (Side ? 0. : 30.)));
		Hold(Foot, Brace + Offset + FVector::UpVector * FootHeight);
		Palm.Normal = Palm.LastPinNormal = Foot.Normal = Foot.LastPinNormal = FVector::RightVector;
	}
	// Extend the look past the first hand's takeoff without moving the reach clock.
	TestProfile->Ceiling.SurfaceTransfer.LookUpTime = 0.6f;
	TestProfile->Ceiling.SurfaceTransfer.LookUpPitch = 32.f;
	TestProfile->Ceiling.HangClimb.HeadLook.UpwardPitch = 16.f;
	for (bool bEnter : { true, false })
	{
		bool bSawBridge = false, bSawLeft = false, bSawRight = false, bSupport = true;
		for (int32 Frame = 0; Frame < 120; ++Frame)
		{
			Tick(W);
			if (Frame == 0)
			{
				using ETransfer = URogueCharacterMoverComponent::EHangTransfer;
				TestTrue(TEXT("Sharp junction selected on approach despite staggered palms"),
					Mover->HangTransfer.Kind == (bEnter ? ETransfer::SharpEntry : ETransfer::SharpExit));
			}
			const auto& Drive = L.HangDrive;
			if (bEnter && Frame == 18)
			{
				TestTrue(TEXT("First hand reaches while the gaze is halfway up"),
					L.bPinned != R.bPinned && FMath::IsNearlyEqual(Drive.TransferLook, 0.5f, 0.001f)
					&& FMath::IsNearlyEqual(Drive.HeadLook.UpwardPitch, 24.f, 0.01f));
			}
			if (Frame == 36)
			{
				TestTrue(TEXT("Only sharp entry uses the configured look-up pitch"),
					FMath::IsNearlyEqual(Drive.HeadLook.UpwardPitch, bEnter ? 32.f : 16.f, 0.01f));
			}
			bSawBridge |= Mover->HangTransfer.Active() && Mover->LeftFootPin.bPinned && Mover->RightFootPin.bPinned
				&& L.bPinned && R.bPinned && L.Normal.Z < -0.99 && R.Normal.Z < -0.99;
			bSawLeft |= !L.bPinned && R.bPinned;
			bSawRight |= !R.bPinned && L.bPinned;
			bSupport &= Mover->CanClimbNow() && (L.bPinned || R.bPinned);
		}
		AddInfo(FString::Printf(TEXT("Sharp %s end %s L %s R %s"), bEnter ? TEXT("entry") : TEXT("exit"),
			*(Capsule->GetComponentLocation() - Junction).ToCompactString(),
			*(L.Location - Junction).ToCompactString(), *(R.Location - Junction).ToCompactString()));
		TestTrue(TEXT("Both feet on wall and both hands overhead"), bSawBridge);
		TestTrue(TEXT("One palm moves at a time"), bSawLeft && bSawRight && bSupport);
		TestTrue(TEXT("Transfer finishes on the destination face"), Mover->IsClimbingCeiling() == bEnter && !Mover->HangTransfer.Active());
		TestEqual(bEnter ? TEXT("Both feet release on the roof") : TEXT("Wall footholds persist after recovery"), Mover->IsLowerBodyHanging(), bEnter);
		TestTrue(TEXT("Held W stops on destination"), Mover->ResolveClimbMoveInput(W).IsZero());
		if (bEnter)
		{
			TestTrue(FString::Printf(TEXT("Roof grips and facing %s"), *Facing().ToCompactString()),
				FMath::IsNearlyEqual(L.Location.Y - WallY, 20., 0.5) && Facing().Y < -0.99);
			TestTrue(TEXT("A small change still counts as the held direction"),
				Mover->ResolveClimbMoveInput(FVector(0.95, 0.3, 0.)).IsZero());
			TestTrue(TEXT("Rotating the stick past the original sector resumes input"),
				!Mover->ResolveClimbMoveInput(FVector(0.8, 0.6, 0.)).IsZero());
		}
		else
		{
			TestTrue(TEXT("Recovered with feet below hands"), Mover->LeftFootPin.Location.Z < L.Location.Z && Mover->ClimbUp.Z > 0.99);
		}
		Mover->ResolveClimbMoveInput(FVector::ZeroVector);
	}
	TestTrue(TEXT("The rig receives the planted supports throughout travel"), bSupportMatches);
	Mode->OnUnregistered();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueClimbLegBlendTest, "ActionRoguelike.Climb.PerLegHang",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRogueClimbLegBlendTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Scene;
	if (!Scene.CreateTestWorld(EWorldType::GamePreview))
	{
		Scene.ForwardErrorMessages(this);
		return false;
	}
	const auto* DefaultProfile = LoadObject<URogueClimbProfile>(nullptr,
		TEXT("/Game/ActionRougelike/Player/DA_Climb_Default.DA_Climb_Default"));
	if (!TestNotNull(TEXT("Player climb profile"), DefaultProfile))
	{
		return false;
	}
	ACharacter* Body = Scene.GetTestWorld()->SpawnActor<ACharacter>();
	auto* Mover = NewObject<URogueCharacterMoverComponent>(Body);
	auto* TestProfile = NewObject<URogueClimbProfile>(Mover);
	Mover->ClimbProfile = TestProfile;
	Mover->SetUpdatedComponent(Body->GetCapsuleComponent());
	Mover->SetUpDirectionOverride(true, FVector::UpVector);
	Mover->AddGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	Mover->ClimbDominantSurfaceNormalCache = -FVector::ForwardVector;
	Mover->bClimbPinsArmed = Mover->bCanMoveOnWall = true;
	Mover->LastPreSimDeltaSeconds = 1.f / 60.f;

	// Hold a moving clip at its first frame. Drop one planted
	// foot, then give it purchase again while its stance curve is still high.
	TestProfile->BracedClimbing.DirectionClips = DefaultProfile->BracedClimbing.DirectionClips;
	TestProfile->FootIK.LegHangBlendTime = 6.f * Mover->LastPreSimDeltaSeconds;
	Mover->BracedPlayback.ToClip = TestProfile->BracedClimbing.DirectionClips.Up;
	Mover->BracedIntent = FVector2D(1, 0);
	Mover->ClimbSurfaceWarpWeight = 0.8f;
	Mover->LeftFootProbe.bHanging = Mover->RightFootProbe.bHanging = false;
	for (int32 Frame = 0; Frame < 15; ++Frame)
	{
		Mover->RefreshLimbPins();
	}
	const bool bLeft = Mover->LeftFootPin.Weight >= Mover->RightFootPin.Weight;
	auto& Probe = bLeft ? Mover->LeftFootProbe : Mover->RightFootProbe;
	const auto& Foot = bLeft ? Mover->LeftFootPin : Mover->RightFootPin;
	const auto& Other = bLeft ? Mover->RightFootPin : Mover->LeftFootPin;
	const float Stance = Foot.Weight;
	const float OtherStance = Other.Weight;
	TestTrue(TEXT("A moving clip has a loaded foot"), Mover->LastDominantClimbClip.IsValid() && Stance > 0.5f);
	for (int32 Frame = 1; Frame <= 12; ++Frame)
	{
		Probe.bHanging = Frame <= 6;
		Mover->RefreshLimbPins();
		const float BraceAlpha = FMath::Abs(Frame - 6) / 6.f;
		TestTrue(FString::Printf(TEXT("Independent foot blend, frame %d"), Frame),
			FMath::IsNearlyEqual(Foot.Weight, Stance * BraceAlpha, 0.001f)
			&& FMath::IsNearlyEqual(Foot.WarpWeight, 0.8f * BraceAlpha, 0.001f)
			&& FMath::IsNearlyEqual(Foot.LegHangPoseWeight, 0.7f * (1.f - BraceAlpha), 0.001f)
			&& FMath::IsNearlyEqual(Other.Weight, OtherStance) && Other.LegHangPoseWeight == 0.f);
	}
	return true;
}
#endif
