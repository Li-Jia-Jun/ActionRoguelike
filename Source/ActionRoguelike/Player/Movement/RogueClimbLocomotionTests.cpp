#include "RogueCharacterMoverComponent.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Algo/Find.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "MoverDataModelTypes.h"
#include "MoverTypes.h"
#include "RogueSharedGameplayTags.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueMantleStanceTest, "ActionRoguelike.Climb.MantleStance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRogueMantleStanceTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Scene;
	if (!Scene.CreateTestWorld(EWorldType::GamePreview))
	{
		Scene.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = Scene.GetTestWorld();
	// Separate actors meet at x=10. The lip is at x=0 and the landing is 55 cm inland.
	auto MakeBlock = [World](double X, double HalfWidth)
	{
		AActor* Owner = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Owner);
		Owner->SetRootComponent(Box);
		Box->InitBoxExtent(FVector(HalfWidth, 150, 150));
		Box->SetWorldLocation(FVector(X, 0, -150));
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->RegisterComponent();
		return Box;
	};
	UBoxComponent* Wall = MakeBlock(5, 5);
	UBoxComponent* Floor = MakeBlock(110, 100);
	AActor* Body = World->SpawnActor<AActor>();
	UCapsuleComponent* Capsule = NewObject<UCapsuleComponent>(Body);
	Body->SetRootComponent(Capsule);
	Capsule->InitCapsuleSize(34, 88);
	Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Capsule->SetWorldLocation(FVector(-40, 0, 88 - 195));
	Capsule->RegisterComponent();
	URogueCharacterMoverComponent* Mover = NewObject<URogueCharacterMoverComponent>(Body);
	URogueClimbProfile* Settings = NewObject<URogueClimbProfile>(Mover);
	Mover->ClimbProfile = Settings;
	Mover->SetUpdatedComponent(Capsule);
	Mover->SetUpDirectionOverride(true, FVector::UpVector);
	Mover->ClimbDominantSurfaceNormalCache = -FVector::ForwardVector;
	auto& Up = Settings->MantleUp;
	auto& Down = Settings->MantleDown;
	Up.MantleMontage = NewObject<UAnimMontage>();
	Up.MantleCrouchMontage = NewObject<UAnimMontage>();
	Down.MantleDownMontage = NewObject<UAnimMontage>();
	Down.MantleDownCrouchMontage = NewObject<UAnimMontage>();
	const FName Tag = URogueCharacterMoverComponent::CrouchSurfaceTag;
	Wall->GetOwner()->Tags.Add(Tag);
	Mover->RefreshMantleProbe();
	TestTrue(TEXT("Reachable wall lip"), Mover->IsMantleLedgeAvailable() && Mover->MantleLipHit.GetComponent() == Wall);
	TestTrue(TEXT("Wall tag alone leaves the finish standing"), Mover->GetMantleMontage() == Up.MantleMontage);
	Wall->GetOwner()->Tags.Remove(Tag);
	Floor->ComponentTags.Add(Tag);
	Mover->RefreshMantleProbe();
	TestTrue(TEXT("Target component selects a crouched finish"), Mover->GetMantleMontage() == Up.MantleCrouchMontage);
	Floor->ComponentTags.Remove(Tag);
	Floor->GetOwner()->Tags.Add(Tag);
	Mover->RefreshMantleProbe();
	TestTrue(TEXT("Target actor selects a crouched finish"), Mover->GetMantleMontage() == Up.MantleCrouchMontage);
	Up.MantleCrouchMontage = nullptr;
	TestTrue(TEXT("Missing finish falls back"), Mover->GetMantleMontage() == Up.MantleMontage);
	TestTrue(TEXT("Standing start"), Mover->GetMantleDownMontage() == Down.MantleDownMontage);
	Mover->AddGameplayTag(Mover_IsCrouching);
	TestTrue(TEXT("Mover crouch selects a low start"), Mover->GetMantleDownMontage() == Down.MantleDownCrouchMontage);
	Down.MantleDownCrouchMontage = nullptr;
	TestTrue(TEXT("Missing start falls back"), Mover->GetMantleDownMontage() == Down.MantleDownMontage);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueClimbDirectionTest, "ActionRoguelike.Climb.BracedDirections",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRogueClimbDirectionTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Scene;
	if (!Scene.CreateTestWorld(EWorldType::GamePreview))
	{
		Scene.ForwardErrorMessages(this);
		return false;
	}
	const auto* Profile = LoadObject<URogueClimbProfile>(nullptr,
		TEXT("/Game/ActionRougelike/Player/DA_Climb_Default.DA_Climb_Default"));
	if (!TestNotNull(TEXT("Player climb profile"), Profile))
	{
		return false;
	}
	auto* Body = Scene.GetTestWorld()->SpawnActor<ACharacter>();
	auto* Mover = NewObject<URogueCharacterMoverComponent>(Body);
	auto* Settings = NewObject<URogueClimbProfile>(Mover);
	Mover->ClimbProfile = Settings;
	Settings->BracedClimbing = Profile->BracedClimbing;
	Settings->BracedClimbing.ClimbDirectionSettleSeconds = 0.f;
	Settings->BracedClimbing.ClimbPlayRate = 1.f;
	Settings->BracedClimbing.DirectionBlendMode = EClimbDirectionBlendMode::Crossfade;
	Settings->BracedClimbing.DirectionBlendTime = 0.16f;
	Settings->BracedClimbing.bCommitClimbStrikes = true;
	Mover->SetUpdatedComponent(Body->GetCapsuleComponent());
	Mover->SetUpDirectionOverride(true, FVector::UpVector);
	Mover->AddGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	Mover->ClimbDominantSurfaceNormalCache = -FVector::ForwardVector;
	Mover->bClimbPinsArmed = Mover->bCanMoveOnWall = true;

	const auto& Clips = Settings->BracedClimbing.DirectionClips;
	auto StartAt = [&](const FVector& Stick, UAnimSequence* Clip, float Time)
	{
		Mover->BracedPlayback = {};
		Mover->BracedIKAlpha = 1.f;
		Mover->BracedPlayback.ToClip = Clip;
		Mover->BracedPlayback.ToTime = Time;
		Mover->BracedIntent = FVector2D(Stick.X, Stick.Y);
		Mover->ClimbLastMoveInput = Stick;
		Mover->ClimbPendingDirection = INDEX_NONE;
		Mover->bClimbStrikeCommitting = false;
		Mover->bBracedRestartPending = false;
		Mover->bClimbStrideCheckValid = false;
	};
	constexpr float Dt = 1.f / 60.f;
	auto Tick = [&](const FVector& Raw)
	{
		FMoverInputCmdContext Cmd;
		auto& Input = Cmd.InputCollection.FindOrAddMutableDataByType<FCharacterDefaultInputs>();
		Input.SetMoveInput(EMoveInputType::DirectionalIntent, Mover->ResolveClimbMoveInput(Raw));
		Mover->RefreshClimbStrideCheck(Cmd);
		Mover->RefreshBracedClimb(Cmd, Dt);
	};

	// Check both strike orders against the shipped clips. Start just before each
	// pull ends to exercise overshoot, including the wrap to frame zero.
	const FName Names[] = { TEXT("BigReach"), TEXT("BigPull"), TEXT("SmallReach"), TEXT("SmallPull") };
	TSet<UAnimSequence*> Unique;
	float UpPull = 0.f;
	for (int32 Direction = 0; Direction < 8; ++Direction)
	{
		auto* Clip = Clips.Get(Direction);
		if (!TestNotNull(TEXT("Direction has a sequence"), Clip))
		{
			return false;
		}
		Unique.Add(Clip);
		const FString Label = Clip->GetName();
		TestTrue(Label + TEXT(" has travel"), Clip->HasCurveData(Settings->BracedClimbing.ClimbDistanceCurveName, false));
		TArray<const FAnimNotifyEvent*> Phases;
		for (const auto& Event : Clip->Notifies)
		{
			if (Algo::Find(Names, Event.NotifyName))
			{
				Phases.Add(&Event);
			}
		}
		if (!TestEqual(Label + TEXT(" phase count"), Phases.Num(), 4))
		{
			return false;
		}
		Phases.Sort([](const FAnimNotifyEvent& A, const FAnimNotifyEvent& B) { return A.GetTime() < B.GetTime(); });
		const bool bDown = Direction >= 3 && Direction <= 5;
		const FVector Stick = FVector::ForwardVector.RotateAngleAxis(45.f * Direction, FVector::UpVector);
		TestEqual(Label + TEXT(" first reach at zero"), Phases[0]->GetTime(), 0.f);
		for (int32 Index = 0; Index < 4; ++Index)
		{
			TestEqual(Label + TEXT(" phase order"), Phases[Index]->NotifyName, Names[(Index + (bDown ? 2 : 0)) % 4]);
			const bool bPull = Index % 2 == 1;
			const float End = Index == 3 ? Clip->GetPlayLength() : Phases[Index + 1]->GetTime();
			const float Time = bPull ? End - 0.004f : FMath::Lerp(Phases[Index]->GetTime(), End, 0.9f);
			StartAt(Stick, Clip, Time);
			Tick(FVector::ZeroVector);
			TestEqual(Label + TEXT(" only pulls commit"), Mover->IsClimbStrikeCommitting(), bPull);
			TestEqual(Label + TEXT(" stops at reach"), Mover->BracedPlayback.ToTime, bPull ? Phases[(Index + 1) % 4]->GetTime() : Time);
			if (bPull)
			{
				Tick(FVector::ZeroVector);
			}
			FVector2D Travel;
			TestTrue(Label + TEXT(" no residual travel"), Mover->GetClimbMoveIntent().IsZero()
				&& Mover->GetBracedTravelVelocity(Travel) && Travel.IsZero());

			Tick(Stick);
			TestEqual(Label + TEXT(" re-press probes from zero"), Mover->ClimbStridePrevPhaseTime, 0.f);
			TestEqual(Label + TEXT(" re-press advances from zero"), Mover->BracedPlayback.ToTime, Dt);
			Tick(Stick);
			TestEqual(Label + TEXT(" holding the key advances normally"), Mover->BracedPlayback.ToTime, 2.f * Dt);
		}
		// Re-press before the first pull finishes. The pull must reach its end
		// before the new playhead starts, even without a single idle frame.
		StartAt(Stick, Clip, Phases[2]->GetTime() - 1.5f * Dt);
		Tick(FVector::ZeroVector);
		Tick(Stick);
		TestEqual(Label + TEXT(" re-press finishes the pull"), Mover->BracedPlayback.ToTime, Phases[2]->GetTime());
		Tick(Stick);
		TestEqual(Label + TEXT(" buffered restart advances from zero"), Mover->BracedPlayback.ToTime, Dt);
		TestTrue(Label + TEXT(" blends out the finished pull"), Mover->BracedPlayback.FromClip == Clip
			&& Mover->BracedPlayback.Alpha < 1.f);
		Tick(Stick);
		TestEqual(Label + TEXT(" consumes restart once"), Mover->BracedPlayback.ToTime, 2.f * Dt);

		StartAt(Stick, Clip, Clip->GetPlayLength() - 0.5f * Dt);
		Tick(Stick);
		TestEqual(Label + TEXT(" held input carries overshoot around the loop"), Mover->BracedPlayback.ToTime, 0.5f * Dt, 0.0001f);
		if (Direction == 0)
		{
			UpPull = Phases[2]->GetTime() - 0.02f;
		}
	}
	TestEqual(TEXT("Eight distinct directions"), Unique.Num(), 8);

	const FVector Up = FVector::ForwardVector, Right = FVector::RightVector;
	StartAt(Up, Clips.Up, UpPull);
	Tick(Right);
	TestTrue(TEXT("A turn waits through the pull"), Mover->BracedPlayback.ToClip == Clips.Up);
	Tick(Up);
	TestEqual(TEXT("Returning to the old input cancels the turn"), Mover->ClimbPendingDirection, INDEX_NONE);
	StartAt(Up, Clips.Up, UpPull);
	Tick(-Up);
	Tick(Right);
	Tick(Right);
	const auto& Pose = Mover->BracedPlayback;
	TestTrue(TEXT("Latest request blends directly from Up to Right at the reach"),
		Pose.FromClip == Clips.Up && Pose.ToClip == Clips.Right && Pose.Alpha > 0.f && Pose.Alpha < 1.f);
	TestEqual(TEXT("Buffered turn enters at zero"), Pose.ToTime, Dt);
	TestEqual(TEXT("Target starts at the pose alpha"), Mover->BracedTargetBlendStep, Pose.Alpha);
	const float FirstAlpha = Pose.Alpha;
	Tick(-Right);
	TestEqual(TEXT("Incremental target follow tracks pose alpha"),
		FirstAlpha + (1.f - FirstAlpha) * Mover->BracedTargetBlendStep, Pose.Alpha, 0.0001f);
	TestTrue(TEXT("A third clip cannot interrupt the blend"), Pose.FromClip == Clips.Up && Pose.ToClip == Clips.Right);
	Tick(FVector::ZeroVector);
	TestTrue(TEXT("Releasing in the new reach cancels queued input immediately"),
		Mover->GetClimbMoveIntent().IsZero() && Mover->ClimbPendingDirection == INDEX_NONE);

	// Redirect late in both reaches. Only the outgoing clip keeps its time.
	for (int32 From = 0; From < 8; ++From)
	{
		auto* Clip = Clips.Get(From);
		for (const auto& Event : Clip->Notifies)
		{
			if (Event.NotifyName != TEXT("BigReach") && Event.NotifyName != TEXT("SmallReach"))
			{
				continue;
			}
			const FName Pull = Event.NotifyName == TEXT("BigReach") ? TEXT("BigPull") : TEXT("SmallPull");
			const auto* End = Clip->Notifies.FindByPredicate([&](const auto& Marker) { return Marker.NotifyName == Pull; });
			if (!TestNotNull(TEXT("Matching pull"), End))
			{
				return false;
			}
			for (int32 To = 0; To < 8; ++To)
			{
				if (From == To)
				{
					continue;
				}
				StartAt(Up.RotateAngleAxis(45.f * From, FVector::UpVector), Clip, FMath::Lerp(Event.GetTime(), End->GetTime(), 0.9f));
				Tick(Up.RotateAngleAxis(45.f * To, FVector::UpVector));
				TestTrue(FString::Printf(TEXT("%d -> %d during %s"), From, To, *Event.NotifyName.ToString()),
					Pose.FromClip == Clip && Pose.ToClip == Clips.Get(To) && !Mover->IsBracedPull()
					&& Mover->ClimbStridePrevPhaseTime == 0.f && FMath::IsNearlyEqual(Pose.ToTime, Dt));
			}
		}
	}

	// Inertial requests can interrupt each other. The graph owns the outgoing
	// pose, while only the incoming clip contributes movement in the new direction.
	Settings->BracedClimbing.DirectionBlendMode = EClimbDirectionBlendMode::Inertialization;
	Settings->BracedClimbing.InertializationTime = 0.18f;
	Settings->BracedClimbing.InertialIKBlendTime = 0.15f;
	StartAt(Up, Clips.Up, UpPull);
	Tick(Right);
	TestTrue(TEXT("Inertialization waits for a loaded pull"), Pose.ToClip == Clips.Up && !Pose.bAlternatePose);
	Tick(Right);
	Tick(Right);
	TestTrue(TEXT("The new sequence is the only pose source"), !Pose.FromClip && Pose.ToClip == Clips.Right
		&& Pose.Alpha == 1.f && Pose.ToTime == Dt && Pose.bAlternatePose);
	TestEqual(TEXT("Independent pose blend duration"), Pose.InertializationTime, 0.18f);
	const float IKAlpha = FMath::SmoothStep(0.f, 0.15f, Dt);
	TestEqual(TEXT("Independent target blend step"), Mover->BracedTargetBlendStep, IKAlpha);
	FVector2D Velocity;
	TestTrue(TEXT("No travel from Up survives the turn"), Mover->GetBracedTravelVelocity(Velocity)
		&& FMath::IsNearlyZero(Velocity.X) && Velocity.Y > 0.);
	Tick(Right);
	TestTrue(TEXT("Holding input issues no further request"), Pose.bAlternatePose && Pose.ToTime == 2.f * Dt);
	Tick(-Right);
	TestTrue(TEXT("A second reach can interrupt the first blend"), !Pose.bAlternatePose
		&& Pose.ToClip == Clips.Left && Pose.ToTime == Dt && Mover->BracedIKAlpha == IKAlpha);
	StartAt(Up, Clips.Up, UpPull);
	Tick(FVector::ZeroVector);
	Tick(Up);
	Tick(Up);
	TestTrue(TEXT("A same-sequence restart also requests inertialization"), Pose.bAlternatePose
		&& Pose.ToClip == Clips.Up && Pose.ToTime == Dt && !Pose.FromClip);
	Settings->BracedClimbing.DirectionBlendMode = EClimbDirectionBlendMode::Crossfade;
	Tick(Right);
	TestTrue(TEXT("Selecting crossfade restores the two clocks"), !Pose.bAlternatePose
		&& Pose.InertializationTime == 0.f && Pose.FromClip == Clips.Up && Pose.Alpha < 1.f);
	return true;
}
#endif
