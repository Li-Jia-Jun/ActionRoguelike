// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueMantleDownMode.h"

#include "RogueSharedGameplayTags.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/MovementRecord.h"
#include "Components/PrimitiveComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueMantleDownMode)

const FName URogueMantleDownMode::ModeName = FName(TEXT("MantlingDown"));

URogueMantleDownMode::URogueMantleDownMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Mode tag (child of Mover.Climb - see URogueCharacterMoverComponent::IsInClimbState / IsMantlingDown).
	GameplayTags.AddTag(RogueSharedGameplayTags::Mover_Climb_MantleDown);
}

void URogueMantleDownMode::GenerateMove_Implementation(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	// Motion is supplied by the OverrideAll anim-root-motion layered move, so this mode proposes nothing. While that
	// layered move is active this is skipped entirely; on the single post-montage frame the completion transition
	// (URogueMantleDownTransition) intercepts before SimulationTick, so the zero is never executed.
	OutProposedMove.LinearVelocity = FVector::ZeroVector;
	OutProposedMove.AngularVelocityDegrees = FVector::ZeroVector;
}

void URogueMantleDownMode::SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	// Follow the warped feet over the lip while the capsule tilts into the hanging pose.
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

	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	OutputSyncState.MoveDirectionIntent = (ProposedMove.bHasDirIntent ? ProposedMove.DirectionIntent : FVector::ZeroVector);

	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;
	const FQuat StartingOrient = StartingSyncState->GetOrientation_WorldSpace().Quaternion();
	// Motion Warping supplies the complete capsule delta, including the rotation about the mesh root.
	const FQuat TargetOrientQuat = UMovementUtils::ApplyAngularVelocityToQuat(StartingOrient, ProposedMove.AngularVelocityDegrees, DeltaSeconds);
	const FVector MoveDelta = ProposedMove.LinearVelocity * DeltaSeconds;
	const bool bIsOrientationChanging = !StartingOrient.Equals(TargetOrientQuat);

	FHitResult Hit(1.0f);
	FMovementRecord MoveRecord;
	MoveRecord.SetDeltaSeconds(DeltaSeconds);
	if (!MoveDelta.IsNearlyZero() || bIsOrientationChanging)
	{
		// Unswept, so the warped root motion drives freely over the edge and down onto the face without snagging the lip (the hang
		// spot was capsule-fit-tested by the probe on entry). The capsule keeps its collision (it isn't switched off for the
		// traversal): it stays in its triggers and can be hit; only its own move isn't blocked.
		UMovementUtils::TrySafeMoveUpdatedComponent(Params.MovingComps, MoveDelta, TargetOrientQuat, /*bSweep*/ false, Hit, ETeleportType::None, MoveRecord);
	}

	if (Hit.IsValidBlockingHit())
	{
		FMoverOnImpactParams ImpactParams(URogueMantleDownMode::ModeName, Hit, MoveDelta);
		MoverComp->HandleImpact(ImpactParams);
		UMovementUtils::TryMoveToSlideAlongSurface(FMovingComponentSet(MoverComp), MoveDelta, 1.0f - Hit.Time, TargetOrientQuat, Hit.Normal, Hit, true, MoveRecord);
	}

	CaptureFinalState(UpdatedComponent, MoveRecord, ProposedMove.AngularVelocityDegrees, OutputSyncState);
}

void URogueMantleDownMode::CaptureFinalState(USceneComponent* UpdatedComponent, const FMovementRecord& Record, const FVector& AngularVelocityDegrees, FMoverDefaultSyncState& OutputSyncState) const
{
	const FVector FinalLocation = UpdatedComponent->GetComponentLocation();
	const FVector FinalVelocity = Record.GetRelevantVelocity();

	OutputSyncState.SetTransforms_WorldSpace(FinalLocation, UpdatedComponent->GetComponentRotation(), FinalVelocity, AngularVelocityDegrees, nullptr /*no movement base*/);

	UpdatedComponent->ComponentVelocity = FinalVelocity;
}
