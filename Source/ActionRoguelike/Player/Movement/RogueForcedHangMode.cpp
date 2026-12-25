#include "RogueForcedHangMode.h"

#include "RogueCharacterMoverComponent.h"
#include "RogueSharedGameplayTags.h"
#include "MoverDataModelTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueForcedHangMode)

const FName URogueForcedHangMode::ModeName(TEXT("ForcedHang"));

URogueForcedHangMode::URogueForcedHangMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GameplayTags.RemoveTag(RogueSharedGameplayTags::Mover_Climb_Sustained);
	GameplayTags.AddTag(RogueSharedGameplayTags::Mover_Climb_ForcedHang);
}

void URogueForcedHangMode::GenerateMove_Implementation(const FMoverTickStartData& StartState,
	const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	// Carry has already moved the capsule. Neither residual stride velocity nor
	// the simulated pelvis can move it along the surface during the catch.
	const auto* Mover = CastChecked<URogueCharacterMoverComponent>(GetMoverComponent());
	if (!Mover->ShouldAlignToClimbSurface())
	{
		// The upright-capsule profile steers yaw in the free-move solver. Keep
		// its angular result, then replace any residual travel with contact only.
		Super::GenerateMove_Implementation(StartState, TimeStep, OutProposedMove);
	}
	else
	{
		OutProposedMove.AngularVelocityDegrees = FVector::ZeroVector;
	}
	const auto* Sync = StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	check(Sync);
	OutProposedMove.LinearVelocity = SurfaceContactVelocity(*Mover, *Sync, TimeStep.StepMs * 0.001f);
	OutProposedMove.DirectionIntent = FVector::ZeroVector;
}
