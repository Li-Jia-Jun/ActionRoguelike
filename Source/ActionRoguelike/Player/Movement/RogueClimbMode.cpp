// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueClimbMode.h"

#include "RogueCharacterMoverComponent.h"
#include "RogueSharedGameplayTags.h"
#include "Components/CapsuleComponent.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "MoveLibrary/AirMovementUtils.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/MovementRecord.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueClimbMode)

const FName URogueClimbMode::ModeName = FName(TEXT("Climbing"));

URogueClimbMode::URogueClimbMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Reuse the common legacy settings for turning rate, verticality, etc. (climb speed/accel are our own props).
	SharedSettingsClasses.Add(UCommonLegacyMovementSettings::StaticClass());

	// Mode tag (child of Mover.Climb - see URogueCharacterMoverComponent::IsInClimbState / IsClimbing).
	GameplayTags.AddTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
}

void URogueClimbMode::GenerateMove_Implementation(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	// Maps input to wall-space movement. Keep vertical up. Keep surface contact.
	
	const URogueCharacterMoverComponent* MoverComp = Cast<URogueCharacterMoverComponent>(GetMoverComponent());
	const FCharacterDefaultInputs* CharacterInputs = StartState.InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	const FMoverDefaultSyncState* StartingSyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	check(StartingSyncState);

	const float DeltaSeconds = TimeStep.StepMs * 0.001f;
	const FVector WallNormal = MoverComp->GetClimbDominantSurfaceNormal();
	const auto& Braced = MoverComp->Profile().BracedClimbing;

	// Directional move
	FVector WallMoveDir = FVector::ZeroVector;
	{
		// No surface to climb: propose a stop. SimulationTick will queue the exit to Falling.
		if (WallNormal.IsNearlyZero())
		{
			OutProposedMove.LinearVelocity = FVector::ZeroVector;
			OutProposedMove.AngularVelocityDegrees = FVector::ZeroVector;
			return;
		}

		// Wall-plane basis: WallUp = the climber's own up on the wall (gravity's, unless a moving skin rolled the climber -
		// GetClimbWallUp); WallRight completes it. The stick's X is up the wall in the climber's frame.
		const FVector WallUp = MoverComp->GetClimbWallUp(WallNormal);
		const FVector WallRight = FVector::CrossProduct(WallNormal, WallUp).GetSafeNormal();

		// Input intent: X = up/down the wall, Y = right/left along it. Moved along the SURFACE where the body is heading
		// (GetClimbMoveBasis: the frame's basis turned onto the surface a little ahead in the stick's direction), so a move round
		// a curve follows the curve; the plane's basis without a frame.
		const FVector StickIntent = CharacterInputs && !MoverComp->IsHangControllingMove() ? CharacterInputs->GetMoveInput() : FVector::ZeroVector;
		FVector MoveUp = WallUp;
		FVector MoveRight = WallRight;
		MoverComp->GetClimbMoveBasis(FVector2D(StickIntent.X, StickIntent.Y), MoveUp, MoveRight);
		WallMoveDir = (MoveUp * StickIntent.X) + (MoveRight * StickIntent.Y);
		if (WallMoveDir.SizeSquared() > 1.0f)
		{
			WallMoveDir = WallMoveDir.GetSafeNormal();
		}

		// Single handhold (hand row below the move threshold): cling in place - no along-wall locomotion. The character
		// can still hold on (into-wall bias below keeps contact) and jump off; they just can't shuffle to a new spot.
		// The same when the STRIDE CHECK blocks this direction (no hold at the destination, the capsule doesn't fit there, it
		// overhangs too far): the body holds still, as at a release - it never falls - while the stick still reaches the corner
		// turn and the mantle (they read the input, not this). And through the grab's ENTRY: the body BRACES - it closes on the
		// wall and settles into the brace pose before it climbs (IsClimbEntryActive, until the limb IK arms).
		if (!MoverComp->CanMoveWhileClimbing() || MoverComp->IsClimbMoveBlocked() || MoverComp->IsClimbEntryActive())
		{
			WallMoveDir = FVector::ZeroVector;
		}
	}
	
	// Rotational move
	FRotator FaceWallOrientation = FRotator::ZeroRotator;
	{
		// Face into the wall.
		// ApplyGravityToOrientationIntent() ensures orientation is vertical up.
		FaceWallOrientation = (-WallNormal).ToOrientationRotator();
		FaceWallOrientation = UMovementUtils::ApplyGravityToOrientationIntent(FaceWallOrientation, MoverComp->GetWorldToGravityTransform(), CommonLegacySettings->bShouldRemainVertical);
	}
	
	// The velocity carried in, split on the wall. The ALONG-WALL part is the solver's (it eases, brakes, follows the stick). The
	// INTO-WALL part is never the solver's - the contact below sets it fresh every tick (the entry's approach, else the
	// standoff), so it can't linger and brake slowly (the jump's speed toward the wall slammed the body in), nor leak into the
	// direction the clip's speed then scales.
	const FVector PriorVelocity = StartingSyncState->GetVelocity_WorldSpace();
	const float PriorIntoWall = -FVector::DotProduct(PriorVelocity, WallNormal); // > 0 = toward the wall
	// A turn can interrupt an ongoing stride on a moving surface or as the climb leaves a ceiling.
	// Stop existing travel too. The surface carry, turn about the hips and standoff still run.
	FVector PriorAlongWall = MoverComp->IsClimbWaitingForTurn() ? FVector::ZeroVector : FVector::VectorPlaneProject(PriorVelocity, WallNormal);
	const bool bEntryApproach = MoverComp->IsClimbEntryApproaching();
	if (bEntryApproach)
	{
		// The grab: the jump's rise / fall / sideways speed is cut to the climb's own max - the brace brakes the rest.
		PriorAlongWall = PriorAlongWall.GetClampedToMaxSize(Braced.ClimbMaxSpeed);
	}

	// Compose final move (via free move solver)
	FFreeMoveParams MoveParams;
	MoveParams.MoveInputType = EMoveInputType::DirectionalIntent;
	MoveParams.MoveInput = WallMoveDir;
	MoveParams.OrientationIntent = FaceWallOrientation;
	MoveParams.PriorVelocity = PriorAlongWall;
	MoveParams.PriorOrientation = StartingSyncState->GetOrientation_WorldSpace();
	MoveParams.TurningRate = CommonLegacySettings->TurningRate;
	MoveParams.TurningBoost = CommonLegacySettings->TurningBoost;
	MoveParams.MaxSpeed = Braced.ClimbMaxSpeed;
	MoveParams.Acceleration = Braced.ClimbAcceleration;
	MoveParams.Deceleration = Braced.ClimbDeceleration;
	MoveParams.DeltaSeconds = DeltaSeconds;
	MoveParams.WorldToGravityQuat = MoverComp->GetWorldToGravityTransform();
	MoveParams.bUseAccelerationForVelocityMove = CommonLegacySettings->bUseAccelerationForVelocityMove;

	OutProposedMove = UAirMovementUtils::ComputeControlledFreeMove(MoveParams);

	// Along-wall SPEED comes from the anim: the body advances by the ClimbDistance curve's per-tick change (its slope IS the
	// surge; the input magnitude is already in the anim playrate, so there's no reference speed), keeping the solver's
	// DIRECTION. ClimbMaxSpeed only caps a spiking blended curve. Invalid when the push is idle (or a clip lacks the curve):
	// the solver's own velocity then stands - with no input it decelerates the body to a stop; a curveless clip moving under
	// input runs at plain solver speed (push x ClimbMaxSpeed), a visible tell that the curve is missing.
	float DistanceSpeed = 0.0f;
	if (MoverComp->IsHangControllingMove())
	{
		// The hands drive a single swept pull. Leave wall contact regulation below and capsule orientation intact.
		OutProposedMove.LinearVelocity = DeltaSeconds > UE_SMALL_NUMBER ? MoverComp->GetHangMoveDelta() / DeltaSeconds : FVector::ZeroVector;
		OutProposedMove.DirectionIntent = FVector::ZeroVector;
	}
	else if (MoverComp->GetClimbAlongWallSpeed(DistanceSpeed))
	{
		OutProposedMove.LinearVelocity = OutProposedMove.LinearVelocity.GetSafeNormal() * FMath::Min(DistanceSpeed, Braced.ClimbMaxSpeed);
	}

	// Keep wall contact by REGULATING the standoff, not bulldozing. Pull toward the wall when farther than the target
	// standoff and ease to a stop as we arrive (and nudge back out if we've sunk past it). A constant press had nothing
	// to brace against on a hang - where the body hangs over a void and only the hands are on wall - so it crept the
	// capsule INTO the surface (pushing the detection rays inside it -> rows miss -> gradual fall) and slid the body
	// down. Measuring to the dominant PLANE (infinite) keeps it valid even when the wall only exists up at the hands.
	// NOT surged (contact shouldn't pulse with the anim cadence). The standoff is the component's (GetClimbStandoff): the one
	// distance every climb system places the body at - not the capsule radius, which shrinks while climbing - plus the step
	// clearance (GetClimbBodyStandoff): over a step the map climbs over, the body is held out far enough to clear it, moving out
	// (and back in) at ClimbIntoWallSpeed like any standoff change.
	{
		const float Standoff = MoverComp->GetClimbBodyStandoff();

		const FVector PlaneLoc = MoverComp->GetClimbDominantSurfaceLocation();
		const FVector CapsuleLoc = StartingSyncState->GetLocation_WorldSpace();
		const float Gap = FVector::DotProduct(CapsuleLoc - PlaneLoc, WallNormal); // perpendicular standoff (>0 = in front of the wall)
		const float StandoffError = Gap - Standoff;                              // >0 too far (pull in), <0 too close (push out)
		float CorrectionSpeed = (DeltaSeconds > 0.0f)
			? FMath::Clamp(StandoffError / DeltaSeconds, -Braced.ClimbIntoWallSpeed, Braced.ClimbIntoWallSpeed)
			: 0.0f;
		if (bEntryApproach && StandoffError > 0.0f && DeltaSeconds > 0.0f)
		{
			// THE GRAB'S APPROACH: the jump's own speed toward the wall carries on - at least ClimbEntryMinApproachSpeed (a slow,
			// sideways or backing-off grab is pushed in), at most ClimbEntryMaxApproachSpeed (0 = no cap) - and lands exactly on
			// the standoff (never past it). The standoff controller takes over once the component sees it arrive.
			float MinApproach = 0.0f;
			float MaxApproach = 0.0f;
			MoverComp->GetClimbEntryApproachSpeeds(MinApproach, MaxApproach);
			float Approach = FMath::Max(PriorIntoWall, MinApproach);
			if (MaxApproach > 0.0f)
			{
				Approach = FMath::Min(Approach, MaxApproach);
			}
			CorrectionSpeed = FMath::Min(Approach, StandoffError / DeltaSeconds);
		}
		OutProposedMove.LinearVelocity += -WallNormal * CorrectionSpeed;
	}
}

void URogueClimbMode::SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	UMoverComponent* MoverComp = GetMoverComponent();
	const FMoverTickStartData& StartState = Params.StartState;
	USceneComponent* UpdatedComponent = Params.MovingComps.UpdatedComponent.Get();
	const FProposedMove& ProposedMove = Params.ProposedMove;

	if (!UpdatedComponent)
	{
		return;
	}

	const FMoverDefaultSyncState* StartingSyncState = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	check(StartingSyncState);

	// Record direction move intent before move
	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	OutputSyncState.MoveDirectionIntent = (ProposedMove.bHasDirIntent ? ProposedMove.DirectionIntent : FVector::ZeroVector);
	
	// Perform actual move
	{
		const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;
		const FRotator StartingOrient = StartingSyncState->GetOrientation_WorldSpace();
		const FRotator TargetOrient = UMovementUtils::ApplyAngularVelocityToRotator(StartingOrient, ProposedMove.AngularVelocityDegrees, DeltaSeconds);
		bool bIsOrientationChanging = !StartingOrient.Equals(TargetOrient);

		FQuat TargetOrientQuat = TargetOrient.Quaternion();

		const URogueCharacterMoverComponent* RogueMoverComp = Cast<URogueCharacterMoverComponent>(MoverComp);
		const FVector WallNormal = RogueMoverComp ? RogueMoverComp->GetClimbDominantSurfaceNormal() : FVector::ZeroVector;

		if (RogueMoverComp && RogueMoverComp->ShouldAlignToClimbSurface() && !WallNormal.IsNearlyZero())
		{
			// Lie against the wall: up-axis follows the wall's up-slope, forward faces into the wall. WallNormal is
			// the climb frame (RefreshClimbFrame: lightly smoothed, ClimbFrameNormalSmoothingSpeed), so this eases as the surface
			// changes. Vertical wall -> WallUp == world up. Up is the climber's own (GetClimbWallUp): rolled with a moving skin,
			// so the body keeps the roll its holds have instead of being turned back upright under them.
			const FVector WallUp = RogueMoverComp->GetClimbWallUp(WallNormal);
			TargetOrientQuat = FRotationMatrix::MakeFromZX(WallUp, -WallNormal).ToQuat();
			bIsOrientationChanging = bIsOrientationChanging || !StartingOrient.Quaternion().Equals(TargetOrientQuat, KINDA_SMALL_NUMBER);
		}
		else if (CommonLegacySettings->bShouldRemainVertical)
		{
			// Correct intent orient so it stays vertical up (z-up)
			TargetOrientQuat = FRotationMatrix::MakeFromZX(MoverComp->GetUpDirection(), TargetOrientQuat.GetForwardVector()).ToQuat();
		}
	
		FHitResult Hit(1.0f);
		FMovementRecord MoveRecord;
		MoveRecord.SetDeltaSeconds(DeltaSeconds);
		FVector MoveDelta = ProposedMove.LinearVelocity * DeltaSeconds;
		if (!MoveDelta.IsNearlyZero() || bIsOrientationChanging)
		{
			UMovementUtils::TrySafeMoveUpdatedComponent(Params.MovingComps, MoveDelta, TargetOrientQuat, true, Hit, ETeleportType::None, MoveRecord);
		}
		
		// On contact with the wall, slide the remaining move along it (this is what keeps us tracking the surface).
		if (Hit.IsValidBlockingHit())
		{
			FMoverOnImpactParams ImpactParams(URogueClimbMode::ModeName, Hit, MoveDelta);
			MoverComp->HandleImpact(ImpactParams);
			UMovementUtils::TryMoveToSlideAlongSurface(FMovingComponentSet(MoverComp), MoveDelta, 1.0f - Hit.Time, TargetOrientQuat, Hit.Normal, Hit, true, MoveRecord);
		}

		CaptureFinalState(UpdatedComponent, MoveRecord, *StartingSyncState, ProposedMove.AngularVelocityDegrees, OutputSyncState);
	}
}

void URogueClimbMode::CaptureFinalState(USceneComponent* UpdatedComponent, const FMovementRecord& Record, const FMoverDefaultSyncState& StartSyncState, const FVector& AngularVelocityDegrees, FMoverDefaultSyncState& OutputSyncState) const
{
	const FVector FinalLocation = UpdatedComponent->GetComponentLocation();
	const FVector FinalVelocity = Record.GetRelevantVelocity();

	OutputSyncState.SetTransforms_WorldSpace(FinalLocation, UpdatedComponent->GetComponentRotation(), FinalVelocity, AngularVelocityDegrees, nullptr /*no movement base*/);

	UpdatedComponent->ComponentVelocity = FinalVelocity;
}

void URogueClimbMode::OnRegistered(const FName InModeName)
{
	Super::OnRegistered(InModeName);

	CommonLegacySettings = GetMoverComponent()->FindSharedSettings<UCommonLegacyMovementSettings>();
	ensureMsgf(CommonLegacySettings, TEXT("Failed to find CommonLegacyMovementSettings on %s. Climb mode may not function."), *GetPathNameSafe(this));
}

void URogueClimbMode::OnUnregistered()
{
	CommonLegacySettings = nullptr;

	Super::OnUnregistered();
}
