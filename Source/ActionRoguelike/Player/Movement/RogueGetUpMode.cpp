// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueGetUpMode.h"

#include "RogueCharacterMoverComponent.h"
#include "RogueSharedGameplayTags.h"
#include "MoverComponent.h"
#include "MoverDataModelTypes.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoveLibrary/MovementRecord.h"
#include "Components/PrimitiveComponent.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RogueGetUpMode)

const FName URogueGetUpMode::ModeName = FName(TEXT("GettingUp"));

URogueGetUpMode::URogueGetUpMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SharedSettingsClasses.Add(UCommonLegacyMovementSettings::StaticClass());

	// Mode tag (child of Mover.Climb - see URogueCharacterMoverComponent::IsInClimbState / IsGettingUp).
	GameplayTags.AddTag(RogueSharedGameplayTags::Mover_Climb_GetUp);
}

void URogueGetUpMode::GenerateMove_Implementation(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, FProposedMove& OutProposedMove) const
{
	// The motion is the OverrideAll anim-root-motion layered move's (as in the mantle): nothing proposed here.
	OutProposedMove.LinearVelocity = FVector::ZeroVector;
	OutProposedMove.AngularVelocityDegrees = FVector::ZeroVector;
}

void URogueGetUpMode::SimulationTick_Implementation(const FSimulationTickParams& Params, FMoverTickEndData& OutputState)
{
	URogueCharacterMoverComponent* MoverComp = Cast<URogueCharacterMoverComponent>(GetMoverComponent());
	USceneComponent* UpdatedComponent = Params.MovingComps.UpdatedComponent.Get();
	if (!MoverComp || !UpdatedComponent)
	{
		return;
	}

	const FMoverDefaultSyncState* StartingSyncState = Params.StartState.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	check(StartingSyncState);
	FMoverDefaultSyncState& OutputSyncState = OutputState.SyncState.SyncStateCollection.FindOrAddMutableDataByType<FMoverDefaultSyncState>();
	const FProposedMove& ProposedMove = Params.ProposedMove;
	OutputSyncState.MoveDirectionIntent = ProposedMove.bHasDirIntent ? ProposedMove.DirectionIntent : FVector::ZeroVector;
	const float DeltaSeconds = Params.TimeStep.StepMs * 0.001f;

	// THE FIRST TICK: the capsule onto the ground, where BeginGetUp placed the get-up (the clip's first frame lies on the body). Its
	// collision is off (Activate), so it's put there, not swept. Everything after reads the component, not the sync state, which
	// still holds the climb's pose on this tick.
	FTransform Start;
	if (MoverComp->ConsumeGetUpStart(Start))
	{
		UpdatedComponent->SetWorldLocationAndRotation(Start.GetLocation(), Start.GetRotation(), /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
	}

	// The clip's root motion, all of it: its move and its turn - a clip that lies down by its root stands the capsule up this way.
	const FQuat StartingQuat = UpdatedComponent->GetComponentQuat();
	const FQuat TargetQuat = UMovementUtils::ApplyAngularVelocityToQuat(StartingQuat, ProposedMove.AngularVelocityDegrees, DeltaSeconds);
	FHitResult Hit(1.0f);
	FMovementRecord MoveRecord;
	MoveRecord.SetDeltaSeconds(DeltaSeconds);
	const FVector MoveDelta = ProposedMove.LinearVelocity * DeltaSeconds;
	if (!MoveDelta.IsNearlyZero() || !StartingQuat.Equals(TargetQuat))
	{
		UMovementUtils::TrySafeMoveUpdatedComponent(Params.MovingComps, MoveDelta, TargetQuat, true, Hit, ETeleportType::None, MoveRecord);
	}

	// Then the clip's flat floor follows the real surface under its root (its height every tick, its tilt until the body stands), and
	// once the body stands on its floor, the floor's slope eases out to world-vertical (about the feet).
	MoverComp->FollowGetUpSurface(DeltaSeconds);
	MoverComp->StraightenGetUp(DeltaSeconds);

	const FVector FinalVelocity = MoveRecord.GetRelevantVelocity();
	OutputSyncState.SetTransforms_WorldSpace(UpdatedComponent->GetComponentLocation(), UpdatedComponent->GetComponentRotation(), FinalVelocity,
		ProposedMove.AngularVelocityDegrees, nullptr /*no movement base*/);
	UpdatedComponent->ComponentVelocity = FinalVelocity;
}

void URogueGetUpMode::Activate()
{
	Super::Activate();

	if (const UMoverComponent* MoverComp = GetMoverComponent())
	{
		if (UPrimitiveComponent* Capsule = Cast<UPrimitiveComponent>(MoverComp->GetUpdatedComponent()))
		{
			PrevCollisionEnabled = Capsule->GetCollisionEnabled();
			Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
	}
}

void URogueGetUpMode::Deactivate()
{
	if (URogueCharacterMoverComponent* RogueMoverComp = Cast<URogueCharacterMoverComponent>(GetMoverComponent()))
	{
		RogueMoverComp->EndGetUp();
	}

	if (const UMoverComponent* MoverComp = GetMoverComponent())
	{
		if (UPrimitiveComponent* Capsule = Cast<UPrimitiveComponent>(MoverComp->GetUpdatedComponent()))
		{
			Capsule->SetCollisionEnabled(PrevCollisionEnabled);
		}
	}

	Super::Deactivate();
}

void URogueGetUpMode::OnRegistered(const FName InModeName)
{
	Super::OnRegistered(InModeName);

	CommonLegacySettings = GetMoverComponent()->FindSharedSettings<UCommonLegacyMovementSettings>();
	ensureMsgf(CommonLegacySettings, TEXT("Failed to find CommonLegacyMovementSettings on %s. Get-up mode may not function."), *GetPathNameSafe(this));
}

void URogueGetUpMode::OnUnregistered()
{
	CommonLegacySettings = nullptr;

	Super::OnUnregistered();
}
