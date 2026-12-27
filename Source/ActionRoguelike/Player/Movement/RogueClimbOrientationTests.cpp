#include "RogueClimbOrientation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "MoverDataModelTypes.h"
#include "RogueCharacterMoverComponent.h"
#include "RogueSharedGameplayTags.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueClimbOrientationTest, "ActionRoguelike.Climb.Orientation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRogueClimbOrientationTest::RunTest(const FString& Parameters)
{
	using namespace RogueClimbOrientation;
	// A semicircular tunnel. A held forward push must pass through the apex without flipping.
	FVector N = FVector::ForwardVector;
	FVector Head = FVector::UpVector;
	bool bCeiling = false;
	for (int32 Angle = 1; Angle <= 180; ++Angle)
	{
		const FQuat Bend(FVector::RightVector, FMath::DegreesToRadians(double(Angle)));
		const FVector NextN = Bend.RotateVector(FVector::ForwardVector);
		Head = TransportUp(Head, N, NextN);
		N = NextN;
		bCeiling = IsCeiling(N.Z, bCeiling, 30, 5);
		TestTrue(TEXT("Heading follows the bend"), Head.Equals(Bend.RotateVector(FVector::UpVector), 1.e-6));
		if (Angle != 60 && Angle != 125)
		{
			TestEqual(TEXT("Ceiling band and exit hysteresis"), bCeiling, Angle > 60 && Angle < 125);
		}
	}
	TestFalse(TEXT("Floor is never a ceiling"), IsCeiling(1.0, true, 30, 5));
	TestEqual(TEXT("45 degrees goes straight into locomotion"), TurnStepDegrees(45, 45, 60), 0.f);
	for (int32 Initial = -180; Initial <= 180; ++Initial)
	{
		float Roll = Initial;
		for (int32 Step = 0; Step < 3 && FMath::Abs(Roll) > 45; ++Step)
		{
			const float Turn = TurnStepDegrees(Roll, 45, 60);
			TestTrue(TEXT("Bounded correction toward upright"), FMath::Abs(Turn) <= 60 && Roll * Turn < 0);
			Roll += Turn;
		}
		TestTrue(TEXT("Ready to move within three steps"), FMath::Abs(Roll) <= 45);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRogueClimbCeilingTest, "ActionRoguelike.Climb.CeilingAndTurn",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRogueClimbCeilingTest::RunTest(const FString& Parameters)
{
	FTestWorldWrapper Scene;
	if (!Scene.CreateTestWorld(EWorldType::GamePreview))
	{
		Scene.ForwardErrorMessages(this);
		return false;
	}
	UWorld* World = Scene.GetTestWorld();
	AActor* Roof = World->SpawnActor<AActor>();
	UBoxComponent* Surface = NewObject<UBoxComponent>(Roof);
	Roof->SetRootComponent(Surface);
	Surface->InitBoxExtent(FVector(500, 500, 10));
	Surface->SetWorldLocation(FVector(0, 0, 10));
	Surface->SetCollisionResponseToAllChannels(ECR_Block);
	Surface->RegisterComponent();

	AActor* Body = World->SpawnActor<AActor>();
	UCapsuleComponent* Capsule = NewObject<UCapsuleComponent>(Body);
	Body->SetRootComponent(Capsule);
	Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Capsule->RegisterComponent();
	URogueCharacterMoverComponent* M = NewObject<URogueCharacterMoverComponent>(Body);
	URogueClimbProfile* TestProfile = NewObject<URogueClimbProfile>(M);
	M->ClimbProfile = TestProfile;
	M->SetUpdatedComponent(Capsule);
	M->SetUpDirectionOverride(true, FVector::UpVector);
	M->AddGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	TestProfile->BracedClimbing.ClimbIdleClip = NewObject<UAnimSequence>();
	M->bClimbFrameValid = M->bClimbUpValid = true;
	M->ClimbFrameNormal = FVector::DownVector;
	M->ClimbUp = FVector::ForwardVector;
	M->LastPreSimDeltaSeconds = 1.f / 60.f;
	Capsule->SetWorldLocationAndRotation(FVector::DownVector * M->GetClimbStandoff(),
		FRotationMatrix::MakeFromZX(M->ClimbUp, -M->ClimbFrameNormal).ToQuat());

	FMoverInputCmdContext Cmd;
	auto Push = [&](FVector Stick)
	{
		auto& Input = Cmd.InputCollection.FindOrAddMutableDataByType<FCharacterDefaultInputs>();
		Input.SetMoveInput(EMoveInputType::DirectionalIntent, M->ResolveClimbMoveInput(Stick));
	};
	Push(FVector::ForwardVector);
	TestFalse(TEXT("No direct ceiling grab"), M->IsClimbableLean(FVector::DownVector));
	M->RefreshClimbSurface(FMoverTimeStep(), Cmd);
	M->RefreshClimbUp(Cmd);
	TestTrue(TEXT("Ceiling supports the hand row and movement"), M->CanClimbNow() && M->CanMoveWhileClimbing());
	TestTrue(TEXT("No traversal or correction on the ceiling"), M->IsClimbingCeiling() && !M->IsClimbUpUpright());
	TestTrue(TEXT("Stride capsule fits under the roof"), M->ValidateClimbStride(FVector::ForwardVector, nullptr, 0, NAME_None)
		&& M->ClimbStrideCheckDebug.bHasPose);

	// Continuous input can enter a hang once both hands have holds.
	const FTransform SurfacePose = Capsule->GetComponentTransform();
	USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(Body);
	M->bClimbPinsArmed = true;
	M->LeftHandPin.bPinned = true;
	M->LeftHandPin.Weight = 1.f;
	TestProfile->FootIK.FootProbeReach = 120.f;
	Push(FVector::ZeroVector);
	M->RefreshHangTraverse(Cmd);
	M->RefreshFootProbes();
	TestFalse(TEXT("No ceiling release on one grip"), M->IsHangControllingMove());
	M->RightHandPin.bPinned = true;
	M->RightHandPin.Weight = 1.f;
	Push(FVector::ForwardVector);
	M->RefreshHangTraverse(Cmd);
	M->RefreshFootProbes();
	TestTrue(TEXT("Held W enters suspension with two grips"), M->IsHangControllingMove() && M->IsLowerBodyHanging());
	Push(FVector::ZeroVector);
	M->RefreshHangTraverse(Cmd);
	M->RefreshFootProbes();
	TestTrue(TEXT("Idle releases both feet"), M->IsHangControllingMove() && M->IsLowerBodyHanging()
		&& M->IsLeftFootHanging() && M->IsRightFootHanging());
	TestTrue(TEXT("Continuous entry owns the suspension clock"),
		M->HangTransfer.Kind == URogueCharacterMoverComponent::EHangTransfer::SmoothEntry);
	for (int32 Frame = 2; Frame <= 60; ++Frame)
	{
		Push(FVector::ZeroVector);
		M->LastPreSimTimeMs += 1000. / 60.;
		M->RefreshHangTraverse(Cmd);
		M->RefreshFootProbes();
		M->RefreshDeadHang(Mesh);
		if (Frame == 24)
		{
			TestTrue(TEXT("Halfway through smooth entry at 0.4 seconds"),
				FMath::IsNearlyEqual(M->DeadHangAlpha, 0.5f, 0.01f) && M->ResolveClimbMoveInput(FVector::ForwardVector).IsZero());
		}
	}
	TestTrue(TEXT("Smooth entry finishes without rearming the idle delay"), !M->HangTransfer.Active() && M->DeadHangAlpha > 0.99f);
	TestTrue(TEXT("Suspension owns the body solve without a second mesh shift"),
		M->bDeadHangSuspended && M->DeadHangAlpha > 0.f && M->DeadHangDropWorld.IsZero()
		&& Capsule->GetComponentTransform().Equals(SurfacePose));
	Push(FVector::ForwardVector);
	M->RefreshHangTraverse(Cmd);
	M->RefreshFootProbes();
	TestTrue(TEXT("W keeps the feet released"), M->IsLowerBodyHanging());
	M->bClimbOnCeiling = false;
	M->RefreshHangTraverse(Cmd);
	M->RefreshFootProbes();
	TestFalse(TEXT("Exiting the ceiling permits foot contact again"), M->IsLowerBodyHanging());
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		M->RefreshDeadHang(Mesh);
	}
	TestFalse(TEXT("No suspension after ceiling exit"), M->bDeadHangSuspended);

	// Rotate gravity relative to the same holds to model a head-first exit. Exercise the real sequencer and capsule.
	M->SetUpDirectionOverride(true, -FVector::ForwardVector);
	M->ClimbReferenceUp = -FVector::ForwardVector;
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		M->GetLimbPin(Limb).bPinned = true;
	}
	auto Tick = [&](const FVector& Stick)
	{
		Push(Stick);
		M->LastPreSimTimeMs += 1000.0 / 60.0;
		M->RefreshClimbTurnInPlace(Cmd);
		M->bCanMoveOnWall = true; // four available holds
		M->RefreshClimbUp(Cmd);
		if (M->IsClimbWaitingForTurn())
		{
			M->RefreshClimbLimbSequencer(FTransform::Identity, M->ClimbFrameNormal, FVector::ZeroVector);
			// Stand in for the animation's grip targets with short arcs.
			for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
			{
				FClimbLimbPin& Pin = M->GetLimbPin(Limb);
				if (Pin.bRegripSwing)
				{
					Pin.bPinned = true;
					FVector Normal;
					M->EvaluateRegripSwing(Pin, FVector(10, 0, 0), Normal);
				}
			}
		}
	};
	Tick(FVector::ForwardVector);
	TestTrue(TEXT("Held input starts a turn before travel"), M->IsClimbTurningInPlace() && !M->CanMoveWhileClimbing());
	for (int32 Frame = 0; Frame < 240 && !M->CanMoveWhileClimbing(); ++Frame)
	{
		TestEqual(TEXT("No locomotion playrate during turn"), M->GetClimbMoveSpeedFraction(), 0.f);
		Tick(FVector::ForwardVector);
	}
	TestTrue(TEXT("Hands off to moving settle inside the gate"), M->CanMoveWhileClimbing()
		&& FMath::Abs(M->GetClimbUpRollDegrees()) <= 45 && FMath::Abs(M->GetClimbUpRollDegrees()) > 20);
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		Tick(FVector::ForwardVector);
	}
	TestTrue(TEXT("Held W follows the climber up the exit wall"), M->IsClimbUpUpright()
		&& M->ResolveClimbMoveInput(FVector::ForwardVector).Equals(FVector::ForwardVector)
		&& M->GetClimbWallUp(M->ClimbFrameNormal).Equals(M->GetUpDirection(), 1.e-3));
	Push(FVector::ZeroVector);
	TestTrue(TEXT("S descends after the turn"), M->ResolveClimbMoveInput(-FVector::ForwardVector).Equals(-FVector::ForwardVector));
	M->ClimbUp = FVector::RightVector;
	for (int32 Frame = 0; Frame < 60; ++Frame)
	{
		Tick(FVector::ZeroVector);
	}
	TestTrue(TEXT("Idle holds a 90 degree roll"), !M->IsClimbTurningInPlace() && M->ClimbUp.Equals(FVector::RightVector));
	Tick(FVector::ForwardVector);
	TestTrue(TEXT("Next press turns"), M->IsClimbTurningInPlace());
	Tick(FVector::ZeroVector);
	TestFalse(TEXT("Release before first lift cancels the turn"), M->IsClimbTurningInPlace());
	return true;
}

#endif
