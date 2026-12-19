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
#include "RogueClimbMode.h"
#include "RogueSharedGameplayTags.h"
#include "StaticMeshCompiler.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueClimbSuspendedIdleTest, "ActionRoguelike.Climb.SuspendedIdle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRogueClimbSuspendedIdleTest::RunTest(const FString& Parameters)
{
	UClass* RigClass = LoadClass<UControlRig>(nullptr,
		TEXT("/Game/ActionRougelike/Animation/Climb/SKM_Manny_Climb_CtrlRig.SKM_Manny_Climb_CtrlRig_C"));
	UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr,
		TEXT("/Game/ActionRougelike/Animation/Climb/Climb_Hanging_Idle2.Climb_Hanging_Idle2"));
	if (!TestNotNull(TEXT("Climb rig"), RigClass) || !TestNotNull(TEXT("Hanging clip"), Clip))
	{
		return false;
	}

	UControlRig* Rig = NewObject<UControlRig>(GetTransientPackage(), RigClass);
	Rig->Initialize();
	Rig->Evaluate_AnyThread();
	URigHierarchy* Bones = Rig->GetHierarchy();
	const FReferenceSkeleton& Skeleton = Clip->GetSkeleton()->GetReferenceSkeleton();
	auto SetPose = [&](double Time)
	{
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
	};
	auto Location = [Bones](FName Name, ERigElementType Type = ERigElementType::Bone)
	{
		return Bones->GetGlobalTransform(FRigElementKey(Name, Type)).GetLocation();
	};
	auto Pin = [Rig](FName Name) -> FClimbLimbPin*
	{
		FStructProperty* Property = FindFProperty<FStructProperty>(Rig->GetClass(), Name);
		return Property && Property->Struct == FClimbLimbPin::StaticStruct()
			? Property->ContainerPtrToValuePtr<FClimbLimbPin>(Rig) : nullptr;
	};
	FClimbLimbPin* L = Pin(TEXT("LeftHandPin"));
	FClimbLimbPin* R = Pin(TEXT("RightHandPin"));
	if (!TestNotNull(TEXT("Left hand input"), L) || !TestNotNull(TEXT("Right hand input"), R))
	{
		return false;
	}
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

	// Reach sideways, forward and backward after the facing snap. Repeat the exact same
	// clip sample so a free wrist influencing the pelvis cannot hide in the idle breathing.
	const FVector Forward = FVector::UpVector;
	const FVector BodyRight = (Up ^ Forward).GetSafeNormal();
	L->LocalHangForward = R->LocalHangForward = Forward;
	L->LocalLocation = Grip - BodyRight * 24;
	const FVector RStart = Grip + BodyRight * 24;
	const FVector Bias = Up * 5 - BodyRight * 3;
	FVector RestHip, PreparedHip;
	double MaxPalmError = 0.0;
	for (const FVector& Direction : { BodyRight, Forward, -Forward })
	{
		for (int32 Frame = -1; Frame <= 20; ++Frame)
		{
			const double T = FMath::Max(0.0, Frame / 20.0);
			const FVector Arc = Direction * (22.0 * FMath::SmoothStep(0.0, 1.0, T)) - Up * (28.0 * T * (1.0 - T));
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
				TestTrue(TEXT("Shoulders face along transported W with the new hand order"), (NewRight | BodyRight) > 0.98);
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
		}
	}
	if (!TestEqual(TEXT("Wall, roof, curved approach and loop"), SurfaceCount, 4))
	{
		return false;
	}

	const FVector Start = Entry + FVector(0, -669, 699);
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
	for (int32 Step = 0; Step <= 60; ++Step)
	{
		const FQuat Bend(FVector::ForwardVector, FMath::DegreesToRadians(1.5 * Step));
		const FVector N = Bend.RotateVector(-FVector::RightVector);
		if (!CheckSurface(Entry + FVector(0, 0, 250) - N * 450, N, Bend.RotateVector(FVector::UpVector)))
		{
			return false;
		}
	}
	for (int32 Travel = 15; Travel <= 330; Travel += 15)
	{
		if (!CheckSurface(Entry + FVector(0, -Travel, 700), FVector::DownVector, -FVector::RightVector))
		{
			return false;
		}
	}
	TestTrue(TEXT("Flat ceiling reached from the curved entry"), Mover->IsClimbingCeiling());

	// At this end of the curve the transported heading is -Y. A suspended D reaches +X.
	// Run the real climb mode for the pulls, including wall contact regulation and the swept move.
	UBaseMovementMode* Mode = NewObject<URogueClimbMode>(Mover);
	Mover->MovementModes.Add(URogueClimbMode::ModeName, Mode);
	Mover->RefreshSharedSettings();
	Mode->OnRegistered(URogueClimbMode::ModeName);
	Mover->CacheOwnerCharacter = Body;
	Mover->ClimbQueryParams.AddIgnoredActor(Body);
	Mover->CacheWalkingCapsuleSize();
	Capsule->SetCapsuleSize(20.f, 50.f);
	Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Mover->bClimbPinsArmed = true;
	Mover->LimbPinSurfaceOffset = 5.f;
	Mover->ClimbCapsuleRadius = 20.f;
	Mover->ClimbCapsuleHalfHeight = 50.f;
	Mover->ClimbWallStandoff = 38.f;
	const FVector Roof = Entry + FVector(0, -330, 700);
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
	const FVector Right = FVector::ForwardVector;
	const FVector LeftHold = Roof + FVector(-24, -65, 0);
	const FVector RightHold = Roof + FVector(24, -65, 0);
	// A braced climb can enter with one hand a stride ahead. Keep the same width and
	// centre as the flat-roof reference so the following travel checks also exercise recovery.
	const FVector Forward = -FVector::RightVector;
	Hold(Mover->RightHandPin, LeftHold - Forward * 16);
	Hold(Mover->LeftHandPin, RightHold + Forward * 16);
	using EPhase = URogueCharacterMoverComponent::EHangPhase;
	double MaxPlantSlide = 0.0;
	auto Tick = [&](FVector Stick)
	{
		Input.SetMoveInput(EMoveInputType::DirectionalIntent, Mover->ResolveClimbMoveInput(Stick));
		Mover->LastPreSimTimeMs += 1000.0 / 60.0;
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
			auto& Sync = Params.StartState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
			Sync.SetTransforms_WorldSpace(Capsule->GetComponentLocation(), Capsule->GetComponentRotation(),
				Capsule->GetComponentVelocity(), FVector::ZeroVector, nullptr);
			FMoverTickEndData End;
			Mode->GenerateMove(Params.StartState, Params.TimeStep, Params.ProposedMove);
			Mode->SimulationTick(Params, End);
		}
		Mover->HandlePostFinalize(FMoverSyncState(), FMoverAuxStateContext());
		for (const auto* Pin : { &Mover->LeftHandPin, &Mover->RightHandPin })
		{
			if (Mover->bHangFacingForward && Pin->bPinned)
			{
				const FVector WorldPalm = Body->GetMesh()->GetComponentTransform().TransformPosition(Pin->LocalLocation);
				MaxPlantSlide = FMath::Max(MaxPlantSlide, FVector::Dist(WorldPalm, Pin->Location + Pin->Normal * 5));
			}
		}
	};
	auto& L = Mover->LeftHandPin;
	auto& R = Mover->RightHandPin;
	bool bSupportedAtRest = true;
	int32 IdleReleases = 0;
	for (int32 Frame = 0; Frame < 120; ++Frame)
	{
		const bool bPlanted = L.bPinned && R.bPinned;
		Tick(FVector::ZeroVector);
		IdleReleases += bPlanted && (!L.bPinned || !R.bPinned);
		bSupportedAtRest &= (L.bPinned || R.bPinned) && Capsule->GetComponentLocation().Equals(Origin, 0.01);
	}
	AddInfo(FString::Printf(TEXT("Entry stagger 32 cm, idle stagger %.3f cm, %d single-hand releases"),
		FMath::Abs((R.DisplayedWorld - L.DisplayedWorld) | Forward), IdleReleases));
	TestTrue(TEXT("Idle realigns staggered wall grips one at a time without capsule travel"),
		bSupportedAtRest && IdleReleases == 2 && L.bPinned && R.bPinned
		&& L.Location.Equals(LeftHold, 0.05) && R.Location.Equals(RightHold, 0.05)
		&& FMath::Abs((R.DisplayedWorld - L.DisplayedWorld) | Forward) < 0.05);
	TestTrue(TEXT("Suspension keeps the transported heading"), Mover->bHangFacingForward
		&& Mover->ClimbUp.Equals(Forward, 0.01) && !L.LocalHangForward.IsZero());

	IConsoleVariable* Only = IConsoleManager::Get().FindConsoleVariable(TEXT("game.climbing.HangReachOnly"));
	const bool bSaved = Only->GetBool();
	Only->SetWithCurrentPriority(true);
	const FVector D = FVector::RightVector;
	double Peak = 0.0;
	int32 Releases = 0;
	bool bSupported = true;
	for (int32 Frame = 0; Frame < 100; ++Frame)
	{
		const bool bHeld = R.bPinned;
		Tick(D);
		Releases += bHeld && !R.bPinned;
		Peak = FMath::Max(Peak, Roof.Z - R.DisplayedWorld.Z - Mover->LimbPinSurfaceOffset);
		bSupported &= L.bPinned && L.DisplayedWorld.Equals(LeftHold + FVector::DownVector * 5, 0.01);
	}
	TestTrue(TEXT("One reach and return on a held key, seven cm arc and no capsule or support drift"),
		Releases == 2 && FMath::IsNearlyEqual(Peak, 7.0, 0.2) && bSupported && R.bPinned
		&& R.Location.Equals(RightHold, 0.01) && Capsule->GetComponentLocation().Equals(Origin, 0.01));
	Only->SetWithCurrentPriority(false);
	Tick(FVector::ZeroVector);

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
		bOrder &= (Phase != EPhase::Reach || (!R.bPinned && L.bPinned))
			&& (Phase != EPhase::Follow || (R.bPinned && !L.bPinned))
			&& (Mover->GetHangMoveDelta().IsZero() || (Phase == EPhase::Pull && L.bPinned && R.bPinned));
		bStaysHanging &= Mover->bDeadHangSuspended && Mover->IsLowerBodyHanging() && Mover->GetClimbMoveSpeedFraction() == 0.f
			&& (L.bPinned || R.bPinned) && L.Weight == 1.f && R.Weight == 1.f && L.HangAlpha > 0.95f;
	}
	TestTrue(TEXT("D repeats right then left and completes its second pull after release"), Leads == 2 && Follows == 2 && bOrder && bStaysHanging);
	TestTrue(TEXT("Capsule and both palms translate exactly two steps"), L.bPinned && R.bPinned
		&& Capsule->GetComponentLocation().Equals(Origin + Right * 44, 0.05)
		&& L.Location.Equals(LeftHold + Right * 44, 0.05) && R.Location.Equals(RightHold + Right * 44, 0.05));

	for (int32 Frame = 0; Frame < 65; ++Frame)
	{
		Tick(Frame < 12 ? -D : FVector::ZeroVector);
		if (Frame == 10)
		{
			TestTrue(TEXT("A leads with the left hand"), !L.bPinned && R.bPinned);
		}
	}
	TestTrue(TEXT("One mirrored step"), Capsule->GetComponentLocation().Equals(Origin + Right * 22, 0.05));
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
		&& Capsule->GetComponentLocation().Equals(Origin + Right * 22, 0.05));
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
	for (const FVector& Stick : { W, W, -W, -W, W + D, -W - D })
	{
		bool bReached = false;
		for (int32 Frame = 0; Frame < 65; ++Frame)
		{
			Tick(Frame < 12 ? Stick : FVector::ZeroVector);
			bReached |= Mover->HangStep.Phase == EPhase::Reach && (L.bPinned != R.bPinned);
			bKeptFacing &= Mover->bHangFacingForward && Mover->IsHangControllingMove() && Mover->IsLowerBodyHanging()
				&& L.HangAlpha >= 0.95f && (R.Location - L.Location | Right) > 0.0
				&& Body->GetMesh()->GetComponentTransform().TransformVectorNoScale(L.LocalHangForward).Equals(Forward, 0.01);
		}
		Expected += (Forward * Stick.X + Right * Stick.Y).GetSafeNormal() * 22;
		TestTrue(FString::Printf(TEXT("Hanging stride %s moves both hands and the capsule"), *Stick.ToCompactString()),
			bReached && L.bPinned && R.bPinned && Capsule->GetComponentLocation().Equals(Expected, 0.05)
			&& L.Location.Equals(LeftHold + Expected - Origin, 0.05) && R.Location.Equals(RightHold + Expected - Origin, 0.05));
	}
	AddInfo(FString::Printf(TEXT("Travel stagger after repeated W/S and diagonals %.3f cm"),
		FMath::Abs((R.DisplayedWorld - L.DisplayedWorld) | Forward)));
	TestTrue(TEXT("Repeated W, S and diagonals never undo the facing snap"), bKeptFacing);
	TestTrue(TEXT("Longitudinal pulls also keep the planted palms still"), MaxPlantSlide < 0.01);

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

	// Back over the rounded entry with S until the wall takes over. At every exchange both
	// hands must be on the radius of the fixture, including steps that straddle the flat seam.
	const FVector BendCenter = Entry + FVector(0, 0, 250);
	Capsule->SetWorldLocation(Origin - Forward * 300);
	Hold(L, LeftHold - Forward * 300);
	Hold(R, RightHold - Forward * 300);
	bool bFollowedCurve = true;
	auto OnRoof = [&](const FClimbLimbPin& Pin)
	{
		if (!Pin.bPinned) { return true; }
		const FVector P = Pin.Location - BendCenter;
		return FMath::Abs(FVector2D(FMath::Max(0.0, P.Y), P.Z).Size() - 450.0) < 1.0;
	};
	for (int32 Frame = 0; Frame < 1200 && Mover->IsClimbingCeiling(); ++Frame)
	{
		Tick(-W);
		if (Mover->IsClimbingCeiling())
		{
			bFollowedCurve &= Mover->bHangFacingForward && (L.bPinned || R.bPinned) && OnRoof(L) && OnRoof(R);
		}
	}
	AddInfo(FString::Printf(TEXT("S exit at %s, surface normal %s"), *(Capsule->GetComponentLocation() - BendCenter).ToCompactString(),
		*Mover->ClimbFrameNormal.ToCompactString()));
	TestTrue(TEXT("S follows the underside to a braced wall, and restores grip order once"),
		bFollowedCurve && !Mover->IsClimbingCeiling() && Mover->CanClimbNow() && !Mover->IsHangControllingMove()
		&& !Mover->bHangFacingForward && L.Location.X > R.Location.X && Mover->HangStep.Phase == EPhase::Idle);

	// Resume W from the braced side of the threshold. Seed staggered wall contacts
	// and run the actual suspended moves from the curve onto the flat ceiling without a stop.
	const FQuat WallBend(Right, FMath::DegreesToRadians(69.0));
	const FVector N = WallBend.RotateVector(-FVector::RightVector);
	const FVector Up = WallBend.RotateVector(FVector::UpVector);
	Capsule->SetWorldLocationAndRotation(BendCenter - N * (450.0 - Mover->GetClimbStandoff()),
		FRotationMatrix::MakeFromZX(Up, -N).ToQuat());
	const FVector LeftN = FQuat(Right, 49.0 / 450.0).RotateVector(N);
	const FVector RightN = FQuat(Right, 81.0 / 450.0).RotateVector(N);
	Hold(L, BendCenter - LeftN * 450.0 + Right * 24);
	Hold(R, BendCenter - RightN * 450.0 - Right * 24);
	L.Normal = L.LastPinNormal = LeftN;
	R.Normal = R.LastPinNormal = RightN;
	double CurveStagger = -1.0;
	int32 Turns = 0;
	for (int32 Frame = 0; Frame < 850 && Capsule->GetComponentLocation().Y > Entry.Y - 40; ++Frame)
	{
		const bool bWasFacing = Mover->bHangFacingForward;
		Tick(W);
		Turns += bWasFacing != Mover->bHangFacingForward;
		if (Mover->bHangFacingForward)
		{
			bFollowedCurve &= Mover->IsLowerBodyHanging() && OnRoof(L) && OnRoof(R);
			if (Mover->HangStep.Phase == EPhase::Settle)
			{
				CurveStagger = FMath::Max(CurveStagger, FMath::Abs((R.DisplayedWorld - L.DisplayedWorld) | Mover->ClimbUp));
			}
		}
	}
	AddInfo(FString::Printf(TEXT("Maximum settled stagger across the curved entry %.3f cm"), CurveStagger));
	TestTrue(TEXT("Held W realigns the wall grips before crossing the curve"), CurveStagger >= 0.0 && CurveStagger < 1.5);
	AddInfo(FString::Printf(TEXT("Held W entered at %s, facing changes %d"),
		*(Capsule->GetComponentLocation() - BendCenter).ToCompactString(), Turns));
	TestTrue(TEXT("Held W enters hanging travel, crosses the curved seam and faces forward exactly once"),
		Turns == 1 && Mover->bHangFacingForward && bFollowedCurve && Capsule->GetComponentLocation().Y <= Entry.Y - 40);

	// Finish the exchange and detach before starting the independent loop case.
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		Tick(FVector::ZeroVector);
	}
	Mover->RemoveGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	Mover->RefreshHangTraverse(Cmd);
	Mover->AddGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	Mover->bClimbOnCeiling = false;

	// Hold W all the way across the actual Loop fixture, where both the palms and the
	// capsule change slope every step. The only grip swaps are entry and wall hand-back.
	FHitResult Top;
	if (TestTrue(TEXT("Inside of the loop"), World->LineTraceSingleByChannel(Top, LoopCenter,
		LoopCenter + FVector::UpVector * 900, CLIMB_CHANNEL, Mover->ClimbQueryParams)))
	{
		const double Radius = Top.Distance;
		const FQuat StartBend(Right, FMath::DegreesToRadians(64.0));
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
		const FVector HandN = FQuat(Right, 65.0 / Radius).RotateVector(LoopNormal);
		Hold(L, LoopCenter - HandN * Radius + Right * 24);
		Hold(R, LoopCenter - HandN * Radius - Right * 24);
		L.Normal = L.LastPinNormal = R.Normal = R.LastPinNormal = HandN;
		int32 Swaps = 0;
		bool bStayedSuspended = true;
		for (int32 Frame = 0; Frame < 2500; ++Frame)
		{
			const bool bWasFacing = Mover->bHangFacingForward;
			Tick(W);
			Swaps += bWasFacing != Mover->bHangFacingForward;
			if (!Mover->IsClimbingCeiling())
			{
				break;
			}
			bStayedSuspended &= Mover->IsHangControllingMove() && (L.bPinned || R.bPinned)
				&& Mover->IsLowerBodyHanging() && (!bWasFacing || Mover->bHangFacingForward);
		}
		AddInfo(FString::Printf(TEXT("Loop exit %s, heading %s, %d grip swaps"),
			*(Capsule->GetComponentLocation() - LoopCenter).ToCompactString(), *Mover->ClimbUp.ToCompactString(), Swaps));
		TestTrue(TEXT("Held W crosses the loop and hands back only on the far wall"),
			Swaps == 2 && bStayedSuspended && !Mover->IsHangControllingMove() && Mover->CanClimbNow()
			&& Capsule->GetComponentLocation().Y < LoopCenter.Y - Radius * 0.45 && !Mover->bHangFacingForward);
	}
	Only->SetWithCurrentPriority(bSaved);
	Mode->OnUnregistered();
	return true;
}
#endif
