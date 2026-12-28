#include "RogueHangTraverseMode.h"
#include "RogueCharacterMoverComponent.h"
#include "MoverDataModelTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueHangTraverseMode)

const FName URogueHangTraverseMode::ModeName(TEXT("HangTraverse"));

void URogueHangTraverseMode::GenerateMove_Implementation(const FMoverTickStartData& StartState,
	const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	const auto* Mover = CastChecked<URogueCharacterMoverComponent>(GetMoverComponent());
	if (!Mover->ShouldAlignToClimbSurface())
	{
		// Keep the upright capsule profile's yaw steering.
		Super::GenerateMove_Implementation(StartState, TimeStep, OutProposedMove);
	}
	else
	{
		OutProposedMove.AngularVelocityDegrees = FVector::ZeroVector;
	}
	const auto* Sync = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	check(Sync);
	const float Dt = TimeStep.StepMs * 0.001f;
	OutProposedMove.DirectionIntent = FVector::ZeroVector;
	// PlaceHangFrame already fit the capsule on the new face in pre-sim.
	// The incoming sync position still measures the gap from the previous face.
	OutProposedMove.LinearVelocity = Mover->IsHangRebasing() ? FVector::ZeroVector : SurfaceContactVelocity(*Mover, *Sync, Dt);
	if (Dt > UE_SMALL_NUMBER)
	{
		OutProposedMove.LinearVelocity += Mover->GetHangMoveDelta() / Dt;
	}
}
