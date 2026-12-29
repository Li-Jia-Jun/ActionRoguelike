// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueCharacterMoverComponent.h"

#include "RogueClimbMode.h"
#include "RogueHangTraverseMode.h"
#include "RogueClimbOrientation.h"
#include "RogueClimbHang.h"
#include "RogueClimbTransition.h"
#include "RogueForcedHangMode.h"
#include "RogueForcedHangTransition.h"
#include "RogueHangTraverseTransition.h"
#include "RogueMantleMode.h"
#include "RogueMantleTransition.h"
#include "RogueMantleDownMode.h"
#include "RogueMantleDownTransition.h"
#include "RogueCornerTurnMode.h"
#include "RogueCornerTurnTransition.h"
#include "RogueGetUpMode.h"
#include "RogueGetUpTransition.h"
#include "RogueSharedGameplayTags.h"
#include "RogueClimbRollingBall.h"
#include "RogueClimbDebug.h"
#include "RogueSurfaceQuery.h"
#include "RogueGameTypes.h"
#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "AI/Giant/RogueClimbSurfaceSubsystem.h"
#include "ActionSystem/RogueActionSystemComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Engine/OverlapResult.h"
#include "DefaultMovementSet/Settings/CommonLegacyMovementSettings.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Player/Movement/RogueClimbContactMetaData.h"
#include "MotionWarpingComponent.h"
#include "MoveLibrary/MovementUtils.h"
#include "MoverDataModelTypes.h"
#include "MoverTypes.h"
#include "Backends/MoverStandaloneLiaison.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "DefaultMovementSet/InstantMovementEffects/BasicInstantMovementEffects.h"
#include "CollisionShape.h"
#include "CollisionQueryParams.h"
#include "DrawDebugHelpers.h"
#if ENABLE_DRAW_DEBUG
#include "Debug/DebugDrawService.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#endif
#include "Engine/World.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptActor.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Curves/CurveFloat.h"

// THE CLIMB'S DEBUG SWITCHES (RogueClimbDebug.h): one per feature, all off by default, under one master.
TAutoConsoleVariable<bool> CVarClimbingDebugDrawing(TEXT("game.climbing.DebugDraw"), true,
	TEXT("THE MASTER over every climb debug switch (game.climbing.DebugClimbMove, DebugCornerTurn, DebugMantle, DebugGetUp, ")
	TEXT("DebugSurfaceMap, DebugLeash, DebugShake, DebugRollingBall, DebugClimbRide, DebugClimbFloor, DebugClimbSurface): 1 leaves ")
	TEXT("each to its own switch (all off by default); 0 turns every one off, draws and logs. It never turns one on. ")
	TEXT("(0 = all off, 1 = each its own)"),
	ECVF_Cheat);

TAutoConsoleVariable<bool> CVarClimbingDebugClimbMove(TEXT("game.climbing.DebugClimbMove"), false,
	TEXT("Draw and log the sustained climb and its limbs: the grab (entry), the climb surface's verdicts, the capsule's size, the ")
	TEXT("stride check, the move input, the dead hang, the hand and foot probes, the limb pins, the reach leash (its drag log: ")
	TEXT("DebugLeash), the idle retreat's plan, the re-grip swing and the weight shift. (0 = off, 1 = on; under game.climbing.DebugDraw)"),
	ECVF_Cheat);

TAutoConsoleVariable<bool> CVarClimbingDebugCornerTurn(TEXT("game.climbing.DebugCornerTurn"), false,
	TEXT("Draw and log the corner turn: the corner probes and their verdicts (offered, blocked), the turn's Mid and End targets ")
	TEXT("with their unwarped ghosts, the End search at the corner rest, the predicted holds and the contact frame. ")
	TEXT("(0 = off, 1 = on; under game.climbing.DebugDraw)"),
	ECVF_Cheat);

TAutoConsoleVariable<bool> CVarClimbingDebugMantle(TEXT("game.climbing.DebugMantle"), false,
	TEXT("Draw and log the mantle probes: up (the lip march, the landing and its fit) and down (the edge, the hang spot). ")
	TEXT("(0 = off, 1 = on; under game.climbing.DebugDraw)"),
	ECVF_Cheat);

TAutoConsoleVariable<bool> CVarClimbingDebugGetUp(TEXT("game.climbing.DebugGetUp"), false,
	TEXT("Draw and log the get-up: lying on the ground (its slope), the get-up's start, its surface follow and its summary. ")
	TEXT("(0 = off, 1 = on; under game.climbing.DebugDraw)"),
	ECVF_Cheat);

TAutoConsoleVariable<bool> CVarClimbingDebugLeash(TEXT("game.climbing.DebugLeash"), false,
	TEXT("Log every reach-leash drag: which way it went (along the clip's line, or to the nearest spot in reach), on the map or ")
	TEXT("the plane, why, the limit (leash angle or the hold's plant distance), and how much of the drag was vertical. (0 = off, 1 = enabled)"),
	ECVF_Cheat);

TAutoConsoleVariable<bool> CVarClimbingDebugSurfaceMap(TEXT("game.climbing.DebugSurfaceMap"), false,
	TEXT("Draw the climb surface map: the surface it found (teal points + wireframe + normals), the gap between the flat wall the ")
	TEXT("clips are authored on and the real surface (orange = surface behind it, a flat-wall pose floats there; blue = in front, ")
	TEXT("it would sink in), empty cells (red), and a gap readout. (0 = off, 1 = enabled)"),
	ECVF_Cheat);

TAutoConsoleVariable<bool> CVarClimbingDebugShake(TEXT("game.climbing.DebugShake"), false,
	TEXT("Log the climbing body's motion every tick, in the climb frame: its move into the wall / right / up, its turn, how far ")
	TEXT("the climb frame turned and moved, the distance error against the standoff, the clip's speed, the stick, the stride ")
	TEXT("check and the seed column - to find what jitters. One line per tick: capture a few seconds. (0 = off, 1 = enabled)"),
	ECVF_Cheat);

// The surface map's debug draws sit this far (cm) off the surface: each cell along its own normal, the flat-wall draws (empty cells,
// the outline) along the plane normal. A line between two cells is a chord, so on a convex curve or over a bump it passes inside
// the wall; the lift keeps it visible. Draw only - the map itself is unchanged.
static constexpr double ClimbSurfaceMapDrawLift = 2.0;

TAutoConsoleVariable<bool> CVarClimbingDebugRollingBall(TEXT("game.climbing.DebugRollingBall"), false,
	TEXT("Draw the rolling balls the corner probe reads (both sides, every climbing tick) and every 2 s log their cost next to the ")
	TEXT("surface map's build, plus each side's bends. Draws: cyan = the ball's centre path and the balls after long steps, blue = ")
	TEXT("balls after short steps (refined near a bend), purple = contacts, orange = a concave bend, magenta = a convex bend. ")
	TEXT("(0 = off, 1 = on)"),
	ECVF_Cheat);

TAutoConsoleVariable<bool> CVarClimbingDebugRide(TEXT("game.climbing.DebugClimbRide"), false,
	TEXT("Draw the skin points the climb rides: the body's (magenta, with a line to the capsule and the skin's speed there) and each ")
	TEXT("held limb's (magenta on a skin, grey on static ground). (0 = off, 1 = on)"),
	ECVF_Cheat);

DECLARE_CYCLE_STAT(TEXT("Climb: ride the skin (carry + anchors)"), STAT_ClimbRideSkin, STATGROUP_RogueClimbSurface);


URogueCharacterMoverComponent::URogueCharacterMoverComponent()
{
	// Modes/transitions are intentionally NOT registered here - see InitializeComponent().
}

void URogueCharacterMoverComponent::SetClimbProfileOverride(URogueClimbProfile* Override)
{
	if (ClimbProfileOverride == Override)
	{
		return;
	}

	ClimbProfileOverride = Override;

	// A new profile can change sampling, reach bones and blend space even on the same mesh.
	// Keep active pins and the current hand exchange intact.
	bClimbMapHeld = false;
	bClimbStrideCheckValid = false;
	LimbReachLengthCacheMesh.Reset();
	ClimbBSTriangulationCache = INDEX_NONE;
	ClimbBlendInputTriangulationCache = INDEX_NONE;
}

void URogueCharacterMoverComponent::InitializeComponent()
{
	// Register our custom modes/transitions HERE, not in the constructor. MovementModes/Transitions are Instanced,
	// EditAnywhere arrays that a Blueprint snapshots on save; constructor/CDO additions made AFTER that snapshot never
	// merge into the BP (that's why adding the mantle in the ctor silently didn't appear on the player BP). Adding at
	// InitializeComponent - before Super builds the state machine from these arrays (MoverComponent.cpp registers them
	// there) - makes C++ authoritative regardless of what any BP serialized, so a new mode never needs a BP reset.

	// Modes are keyed by name; add only if absent so any per-instance tuning on an existing mode instance is preserved.
	if (!MovementModes.Contains(URogueClimbMode::ModeName))
	{
		MovementModes.Add(URogueClimbMode::ModeName, NewObject<URogueClimbMode>(this));
	}
	if (!MovementModes.Contains(URogueHangTraverseMode::ModeName))
	{
		MovementModes.Add(URogueHangTraverseMode::ModeName, NewObject<URogueHangTraverseMode>(this));
	}
	if (!MovementModes.Contains(URogueForcedHangMode::ModeName))
	{
		MovementModes.Add(URogueForcedHangMode::ModeName, NewObject<URogueForcedHangMode>(this));
	}
	if (!MovementModes.Contains(URogueMantleMode::ModeName))
	{
		MovementModes.Add(URogueMantleMode::ModeName, NewObject<URogueMantleMode>(this));
	}
	if (!MovementModes.Contains(URogueMantleDownMode::ModeName))
	{
		MovementModes.Add(URogueMantleDownMode::ModeName, NewObject<URogueMantleDownMode>(this));
	}
	if (!MovementModes.Contains(URogueCornerTurnMode::ModeName))
	{
		MovementModes.Add(URogueCornerTurnMode::ModeName, NewObject<URogueCornerTurnMode>(this));
	}
	if (!MovementModes.Contains(URogueGetUpMode::ModeName))
	{
		MovementModes.Add(URogueGetUpMode::ModeName, NewObject<URogueGetUpMode>(this));
	}

	// Global transitions are evaluated in array order (first match wins), so the mantle must come before the climb
	// transition (it wins over climb's exit-to-Falling at the lip). Drop any stale copies a BP may have snapshotted,
	// then insert ours at the front in priority order. (Mantle-down starts from Walking + a button, disjoint from the
	// others by start mode, so its order among them is not load-bearing; kept at the front for consistency.) The corner
	// turn sits after the mantle (an up-diagonal at a top corner prefers the mantle) and before climb (it must win over
	// climb's exit-to-Falling when the grid starts failing at the corner). The get-up comes first of all: lying on the ground, any
	// input gets up - ahead of the mantle and the corner turn (a stick starts those too) and of the climb's jump-off.
	Transitions.RemoveAll([](const TObjectPtr<UBaseMovementModeTransition>& Transition)
	{
		return Transition && (Transition->IsA<URogueMantleTransition>() || Transition->IsA<URogueMantleDownTransition>()
			|| Transition->IsA<URogueCornerTurnTransition>() || Transition->IsA<URogueClimbTransition>() || Transition->IsA<URogueGetUpTransition>()
			|| Transition->IsA<URogueForcedHangTransition>() || Transition->IsA<URogueHangTraverseTransition>());
	});
	Transitions.Insert(NewObject<URogueGetUpTransition>(this), 0);
	Transitions.Insert(NewObject<URogueMantleDownTransition>(this), 1);
	Transitions.Insert(NewObject<URogueMantleTransition>(this), 2);
	Transitions.Insert(NewObject<URogueCornerTurnTransition>(this), 3);
	Transitions.Insert(NewObject<URogueClimbTransition>(this), 4);
	// A jump or loss of the surface wins over a catch or a return to climbing.
	Transitions.Insert(NewObject<URogueForcedHangTransition>(this), 5);
	Transitions.Insert(NewObject<URogueHangTraverseTransition>(this), 6);

	Super::InitializeComponent();
}

void URogueCharacterMoverComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
#if ENABLE_DRAW_DEBUG
	if (MantleLabelHandle.IsValid())
	{
		UDebugDrawService::Unregister(MantleLabelHandle);
		MantleLabelHandle.Reset();
	}
#endif
	Super::EndPlay(EndPlayReason);
}

void URogueCharacterMoverComponent::BeginPlay()
{
	Super::BeginPlay();

	CacheOwnerCharacter = Cast<ACharacter>(GetOwner());

	ClimbQueryParams.AddIgnoredActor(CacheOwnerCharacter);

	// The capsule's authored size, before any climb shrinks it.
	CacheWalkingCapsuleSize();

	// Cache the owner's warping component (added on the pawn). UMoverComponent auto-wires its adapter to this.
	if (AActor* Owner = GetOwner())
	{
		MotionWarpingComp = Owner->FindComponentByClass<UMotionWarpingComponent>();

		// Listen for the montage event that starts the mantle-up upright blend.
		if (URogueActionSystemComponent* ActionSystem = Owner->FindComponentByClass<URogueActionSystemComponent>())
		{
			ActionSystem->GameplayEventReceivedDelegate.AddDynamic(this, &URogueCharacterMoverComponent::OnMantleUprightBlendEvent);
		}
	}

	OnPreSimulationTick.AddDynamic(this, &URogueCharacterMoverComponent::HandlePreSimulationTick);
	OnPostMovement.AddDynamic(this, &URogueCharacterMoverComponent::HandleHangRelease);
	OnPostFinalize.AddDynamic(this, &URogueCharacterMoverComponent::HandlePostFinalize);
	OnMovementModeChanged.AddDynamic(this, &URogueCharacterMoverComponent::HandleMovementModeChanged);

	// The camera boom the root ease offsets (ApplyClimbVisualEase), with its authored place.
	if (AActor* Owner = GetOwner())
	{
		if (USpringArmComponent* Boom = Owner->FindComponentByClass<USpringArmComponent>())
		{
			ClimbCameraBoom = Boom;
			ClimbCameraBoomBaseLocation = Boom->GetRelativeLocation();
		}
	}
}

// Mode queries go through the active mode's gameplay tags (Mover's own IsOnGround/IsAirborne pattern), not mode names:
// one mechanism for C++, the AnimBP (HasGameplayTag nodes), and future climb modes. The tag check reads the same sync-state
// buffer as GetMovementModeName(), so there's no tick of disagreement between the two.

bool URogueCharacterMoverComponent::IsInClimbState() const
{
	// Non-exact: the PARENT matches any child, i.e. any climb-family mode.
	return HasGameplayTag(RogueSharedGameplayTags::Mover_Climb, false);
}

bool URogueCharacterMoverComponent::IsClimbing() const
{
	return HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained, true) || IsForcedHanging();
}

bool URogueCharacterMoverComponent::IsForcedHanging() const
{
	return HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_ForcedHang, true);
}

bool URogueCharacterMoverComponent::IsMantling() const
{
	return HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_MantleUp, true);
}

bool URogueCharacterMoverComponent::IsMantlingDown() const
{
	return HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_MantleDown, true);
}

bool URogueCharacterMoverComponent::IsCornerTurning() const
{
	return HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_CornerTurn, true);
}

bool URogueCharacterMoverComponent::ShouldUseCornerPose() const
{
	// The held playhead is ready when recovery validates R1. Keep the same base pose
	// through the tick that ends the catch, before Mover hands the turn its input back.
	return (IsCornerTurning() && !HasForcedHangCatch())
		|| (IsForcedHanging() && (ForcedHang.Destination == EHangReturn::Corner || ForcedHang.bReturningToCorner));
}

namespace RogueClimbHeading
{
	// An axis of the stick's heading LEADS when the heading's part along it is at least sin 22.5 deg: the four straight
	// directions lead on one axis, the four diagonals on both (the map's reach, the corner ball's side).
	constexpr double LeadPart = 0.38268343236509;
}

namespace
{
	// Straight reach of a limb chain in the reference pose: the bone segments from the tip up to (not past) the root, plus
	// a socket's offset when the tip is a socket. 0 if either is missing or the root isn't an ancestor of the tip.
	float ComputeLimbChainLength(const USkeletalMesh& Asset, FName RootBone, FName TipName)
	{
		const FReferenceSkeleton& RefSkeleton = Asset.GetRefSkeleton();
		float Length = 0.0f;
		FName TipBone = TipName;
		if (const USkeletalMeshSocket* Socket = Asset.FindSocket(TipName))
		{
			Length += static_cast<float>(Socket->RelativeLocation.Size());
			TipBone = Socket->BoneName;
		}
		const int32 RootIndex = RefSkeleton.FindBoneIndex(RootBone);
		int32 BoneIndex = RefSkeleton.FindBoneIndex(TipBone);
		if (RootIndex == INDEX_NONE)
		{
			return 0.0f;
		}
		while (BoneIndex != RootIndex)
		{
			if (BoneIndex == INDEX_NONE)
			{
				return 0.0f;
			}
			Length += static_cast<float>(RefSkeleton.GetRefBonePose()[BoneIndex].GetTranslation().Size());
			BoneIndex = RefSkeleton.GetParentIndex(BoneIndex);
		}
		return Length;
	}

	// The contact point (a socket, or a bone tip such as the ball) as (the bone it hangs off, offset in that bone's space).
	void ComputeLimbContact(const USkeletalMesh& Asset, FName TipName, FName& OutBone, FVector& OutOffset)
	{
		OutBone = NAME_None;
		OutOffset = FVector::ZeroVector;
		if (const USkeletalMeshSocket* Socket = Asset.FindSocket(TipName))
		{
			OutBone = Socket->BoneName;
			OutOffset = Socket->RelativeLocation;
			return;
		}
		const FReferenceSkeleton& RefSkeleton = Asset.GetRefSkeleton();
		const int32 TipIndex = RefSkeleton.FindBoneIndex(TipName);
		if (TipIndex == INDEX_NONE)
		{
			return;
		}
		const int32 ParentIndex = RefSkeleton.GetParentIndex(TipIndex);
		if (ParentIndex == INDEX_NONE)
		{
			OutBone = TipName;
			return;
		}
		OutBone = RefSkeleton.GetBoneName(ParentIndex);
		OutOffset = RefSkeleton.GetRefBonePose()[TipIndex].GetTranslation();
	}

	// The two IK bones of a limb, from its root (shoulder / hip) toward its reach tip (a socket or a bone): walking the tip's
	// path up to the root, the bone just below the root is the mid joint (elbow / knee) and the one below that the end (hand /
	// foot). Upper = root -> mid, lower = mid -> end (reference pose). Both 0 when the path can't be found.
	void ComputeLimbSegmentLengths(const USkeletalMesh& Asset, FName RootBone, FName TipName, float& OutUpper, float& OutLower)
	{
		OutUpper = 0.0f;
		OutLower = 0.0f;
		const FReferenceSkeleton& RefSkeleton = Asset.GetRefSkeleton();
		FName TipBone = TipName;
		if (const USkeletalMeshSocket* Socket = Asset.FindSocket(TipName))
		{
			TipBone = Socket->BoneName;
		}
		const int32 RootIndex = RefSkeleton.FindBoneIndex(RootBone);
		int32 Index = RefSkeleton.FindBoneIndex(TipBone);
		if (RootIndex == INDEX_NONE || Index == INDEX_NONE)
		{
			return;
		}
		TArray<int32, TInlineAllocator<8>> Path; // tip ... mid (root excluded)
		while (Index != INDEX_NONE && Index != RootIndex)
		{
			Path.Add(Index);
			Index = RefSkeleton.GetParentIndex(Index);
		}
		if (Index != RootIndex || Path.Num() < 2)
		{
			return;
		}
		const int32 Mid = Path.Last();
		const int32 End = Path[Path.Num() - 2];
		OutUpper = static_cast<float>(RefSkeleton.GetRefBonePose()[Mid].GetTranslation().Size());
		OutLower = static_cast<float>(RefSkeleton.GetRefBonePose()[End].GetTranslation().Size());
	}

	// Map a round (unit-circle) stick direction onto the unit square so full diagonals reach the blendspace
	// corners. Preserves push magnitude: the L-infinity norm (max component) of the result equals the input
	// length, so a half-pushed diagonal lands halfway out and nothing overshoots the axis range.
	FVector2D CircleToSquare(const FVector2D& In)
	{
		const float Len = In.Size();
		if (Len <= KINDA_SMALL_NUMBER)
		{
			return FVector2D::ZeroVector;
		}
		const FVector2D Dir = In / Len;                                          // unit direction on the circle
		const float MaxComp = FMath::Max(FMath::Abs(Dir.X), FMath::Abs(Dir.Y));  // > 0 for a unit vector
		return (Dir / MaxComp) * Len;                                            // push out to the square, keep length
	}

	// Round (pre-square) climb move intent in wall-relative axes (X = up/down the wall, Y = right/left), magnitude
	// 0..1. Shared by GetClimbMoveIntent (square-mapped for the blendspace AXES) and GetClimbMoveSpeedFraction
	// (its round magnitude for the PLAYRATE). Returns zero when there is no dominant surface.
	FVector2D ComputeRoundClimbWallIntent(const URogueCharacterMoverComponent& Comp)
	{
		const FVector WallNormal = Comp.GetClimbDominantSurfaceNormal();
		if (Comp.IsClimbWaitingForTurn() || Comp.IsHangControllingMove() || WallNormal.IsNearlyZero())
		{
			return FVector2D::ZeroVector;
		}

		// Same wall basis the climb mode moved along, so the blendspace axes match the actual movement: the surface's basis where
		// the body was heading (GetClimbMoveBasis) - reading the move back in the plane's axes would shrink it by the cosine of
		// the turn between them - else the plane's.
		FVector WallUp;
		FVector WallRight;
		if (!Comp.GetLastClimbMoveBasis(WallUp, WallRight))
		{
			WallUp = Comp.GetClimbWallUp(WallNormal); // the climber's own up, as the climb mode moved along
			WallRight = FVector::CrossProduct(WallNormal, WallUp).GetSafeNormal();
		}

		const FVector Intent = Comp.GetMovementIntent(); // world-space, magnitude 0-1
		return FVector2D(FVector::DotProduct(Intent, WallUp), FVector::DotProduct(Intent, WallRight));
	}

	// A clip's curve at a time (seconds) - the non-deprecated extract-context read.
	float EvaluateClipCurve(const UAnimSequence& Clip, FName CurveName, double Time)
	{
		const FAnimExtractContext Context(Time);
		return Clip.EvaluateCurveData(CurveName, Context);
	}

	// Signed angle (deg) that turns A onto B in the intent plane, and a 2D rotation by an angle - the same handedness.
	double SignedAngleDegrees(const FVector2D& A, const FVector2D& B)
	{
		return FMath::RadiansToDegrees(FMath::Atan2(A.X * B.Y - A.Y * B.X, FVector2D::DotProduct(A, B)));
	}

	// Which of the 8 climb directions (45 degrees each, 0 = up, counting toward right) a stick input points along (X = up the
	// wall, Y = right) - the nearest one, so each covers +-22.5 degrees around its axis or diagonal.
	int32 ClimbDirection8(const FVector& Input)
	{
		const double Degrees = FMath::RadiansToDegrees(FMath::Atan2(Input.Y, Input.X));
		return ((FMath::RoundToInt(Degrees / 45.0) % 8) + 8) % 8;
	}

	FVector2D Rotate2D(const FVector2D& V, double Degrees)
	{
		double Sin = 0.0;
		double Cos = 1.0;
		FMath::SinCos(&Sin, &Cos, FMath::DegreesToRadians(Degrees));
		return FVector2D(V.X * Cos - V.Y * Sin, V.X * Sin + V.Y * Cos);
	}
}

FVector2D URogueCharacterMoverComponent::GetClimbMoveIntent() const
{
	// The intent is a round (unit-circle) direction, but the blendspace is a square whose diagonal clips sit at
	// the corners. Remap so full diagonals reach the corners; without this they cap at 0.707 and never fully play.
	return CircleToSquare(ComputeRoundClimbWallIntent(*this));
}

float URogueCharacterMoverComponent::GetClimbMoveSpeedFraction() const
{
	// Locked to a single handhold (can cling but not traverse): report zero push so the anim holds. The climb mode
	// already zeros the along-wall velocity, so a non-zero fraction here would just skate the playrate against a body
	// that isn't moving. It also collapses the hang idle<->move blend to the (dead-hang) idle - the relaxed pose you
	// want when pinned - matching the body's held position.
	// The same while the stride check holds the climb (IsClimbMoveBlocked): the body holds still, so the anim does too. And
	// through the grab's ENTRY (IsClimbEntryActive): the climb braces - its brace (idle) pose - until the limb IK arms.
	if (!bCanMoveOnWall || bClimbMoveBlocked || IsClimbEntryActive())
	{
		return 0.0f;
	}

	// Round (pre-square) push amount, direction-independent: 1 at any full push, matching the body's constant
	// climb speed. Drives the blendspace PLAYRATE (Step A). Deliberately NOT |GetClimbMoveIntent()|, whose square
	// mapping reaches sqrt(2) on diagonals and would make diagonal climbing play too fast (foot skate).
	return FMath::Min(1.0f, ComputeRoundClimbWallIntent(*this).Size());
}

void URogueCharacterMoverComponent::RefreshClimbBlendInput()
{
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	const float Dt = LastPreSimDeltaSeconds;

	// Off the climb: ease to the centre (idle) like a release, keeping the last direction. The blendspace has no smoothing of
	// its own any more, so snapping here jumped the climb pose to idle while it was still crossfading out under a mantle.
	if (!IsClimbing())
	{
		bClimbBlendReversing = false;
		ClimbBlendPush = (BracedClimbingSettings.ClimbIdleBlendSpeed > 0.0f && Dt > 0.0f) ? FMath::FInterpTo(ClimbBlendPush, 0.0f, Dt, BracedClimbingSettings.ClimbIdleBlendSpeed) : 0.0f;
		if (ClimbBlendPush <= 0.01f)
		{
			ClimbBlendPush = 0.0f;
		}
		ClimbBlendInput = CircleToSquare(ClimbBlendDir * ClimbBlendPush);
		return;
	}

	constexpr float RestPush = 0.05f; // this close to the centre, the direction can change without turning through anything

	// The target in POLAR terms: a direction (round, unit) and a push (0..1). No real push = no direction to head for.
	const FVector2D Round = ComputeRoundClimbWallIntent(*this);
	const float TargetPush = FMath::Min(1.0f, static_cast<float>(Round.Size()));
	const bool bHasDirection = TargetPush > Profile().FootIK.FootPlantIdleInputDeadzone;

	if (bHasDirection)
	{
		const FVector2D TargetDir = Round.GetSafeNormal();
		if (ClimbBlendPush <= RestPush)
		{
			// At (or back at) the centre: take the new direction straight away - nothing to turn through.
			ClimbBlendDir = TargetDir;
			bClimbBlendReversing = false;
		}
		else
		{
			const double Turn = SignedAngleDegrees(ClimbBlendDir, TargetDir);
			if (FMath::Abs(Turn) > BracedClimbingSettings.ClimbStopAndGoAngle)
			{
				bClimbBlendReversing = true; // too big to turn: go through the centre instead
			}
			if (!bClimbBlendReversing)
			{
				// Turn the shorter way, at most ClimbDirectionBlendSpeed: the input walks the edge of the square, crossfading
				// neighbouring clips one after another.
				const double MaxStep = (BracedClimbingSettings.ClimbDirectionBlendSpeed > 0.0f && Dt > 0.0f) ? BracedClimbingSettings.ClimbDirectionBlendSpeed * Dt : 360.0;
				ClimbBlendDir = Rotate2D(ClimbBlendDir, FMath::Clamp(Turn, -MaxStep, MaxStep)).GetSafeNormal();
			}
		}
	}

	// The push: toward the stick's - or to the centre while released or while a reversal passes through it.
	const float PushTarget = (bHasDirection && !bClimbBlendReversing) ? TargetPush : 0.0f;
	ClimbBlendPush = (BracedClimbingSettings.ClimbIdleBlendSpeed > 0.0f && Dt > 0.0f)
		? FMath::FInterpTo(ClimbBlendPush, PushTarget, Dt, BracedClimbingSettings.ClimbIdleBlendSpeed)
		: PushTarget;
	if (bClimbBlendReversing && ClimbBlendPush <= RestPush)
	{
		bClimbBlendReversing = false; // reached the centre: the next tick takes the new direction and grows again
	}

	ClimbBlendInput = CircleToSquare(ClimbBlendDir * ClimbBlendPush);
}

bool URogueCharacterMoverComponent::GetClimbMovePhase(float& OutPhase01) const
{
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	OutPhase01 = 0.0f;
	float Raw = 0.0f;
	if (!GetStanceCurveValue(BracedClimbingSettings.ClimbPhaseCurveName, Raw))
	{
		return false;
	}
	float Presence = 0.0f;
	if (GetStanceCurveValue(BracedClimbingSettings.ClimbMoveWeightCurveName, Presence) && Presence > 0.02f)
	{
		// Blended ClimbPhase = presence x the move phase, as long as nothing but the move clips carries ClimbPhase - so it can
		// never exceed the presence. If it does, the idle clip still has ClimbPhase: use the raw value and say so (once).
		if (Raw <= Presence + 0.02f)
		{
			Raw /= Presence;
		}
		else if (!bWarnedClimbPhaseOnIdle)
		{
			bWarnedClimbPhaseOnIdle = true;
			UE_LOG(LogTemp, Warning, TEXT("[ClimbSpeed] '%s' reads above '%s' - the idle clip still carries '%s'. Remove it there (the move phase is diluted otherwise)."),
				*BracedClimbingSettings.ClimbPhaseCurveName.ToString(), *BracedClimbingSettings.ClimbMoveWeightCurveName.ToString(), *BracedClimbingSettings.ClimbPhaseCurveName.ToString());
		}
	}
	OutPhase01 = FMath::Clamp(Raw, 0.0f, 1.0f);
	return true;
}

void URogueCharacterMoverComponent::HandlePreSimulationTick(const FMoverTimeStep& TimeStep, const FMoverInputCmdContext& InputCmd)
{
	// Sim time + step duration: the per-foot hang-flip debounce uses the time, the idle pin-weight ramp uses the step
	// (clamped so a first tick / resim jump can't produce a huge dt).
	{
		const double NowMs = TimeStep.BaseSimTimeMs;
		LastPreSimDeltaSeconds = (LastPreSimTimeMs > 0.0 && NowMs > LastPreSimTimeMs)
			? FMath::Min(static_cast<float>((NowMs - LastPreSimTimeMs) / 1000.0), 0.1f) : 0.0f;
		LastPreSimTimeMs = NowMs;
	}
	CarryClimbWithSkin();                    // a moving skin under the climb: ride it first, before anything reads the capsule
	FinishHangRebase();
	RefreshClimbTurnInPlace(InputCmd);       // advance a re-grip already in flight before measuring the new surface
	RefreshClimbCapsuleSize();               // use the capsule for the upcoming move, including a mantle landing
	RefreshClimbSurface(TimeStep, InputCmd); // the surface map -> the climb frame -> grab / stay / move (the hands decide)
	RefreshGetUpGround();                    // lying on walkable ground (the climb's frame, a corner turn's rest): no moves, input gets up
	RefreshClimbEntry();                     // the grab's approach + brace: arrived, pose ready -> the limb IK arms
	RefreshClimbUp(InputCmd);                // use this tick's frame to decide ceiling, turn, or moving settle
	RefreshHangTraverse(InputCmd);           // resolve forced catches before ceiling travel and foot probes
	RefreshClimbStrideCheck(InputCmd);       // the stride the stick asks for, checked at its destination once per strike
	RefreshClimbBlendInput();    // the blendspace input, eased in polar terms (GetClimbBlendInput)
	RefreshClimbDistanceSpeed(); // along-wall speed from the clips' ClimbDistance (speed blending)
	RefreshFootProbes(); // per-foot foothold probes + the both-feet gross-hang flag (self-gates on IsClimbing)
	RefreshLimbPins();     // per-limb world-locked plant/grip pins for the Control Rig (predictive climb, reactive corner)
	RefreshCornerProbes(InputCmd); // inner/outer corner detection on the side the stick heads + Mid (self-gates on IsClimbing)
	if (RogueClimbDebug::IsOn(CVarClimbingDebugShake))
	{
		LogClimbShake(InputCmd); // the body's per-tick motion in the climb frame (game.climbing.DebugShake)
	}
	else
	{
		bShakeLastValid = false;
	}

	// The up-mantle probe matters while climbing (feeds the climb->mantle top-out); the mantle-down probe matters while
	// grounded (feeds the walk->mantle-down transition). They're mutually exclusive by state, so only one runs per tick.
	if (IsClimbing())
	{
		RefreshMantleProbe();
		bMantleDownAvailable = false;
	}
	else if (IsOnGround())
	{
		RefreshMantleDownProbe();
		bMantleLedgeAvailable = false;
		MantleProbeLastVerdict = 0;
		MantleProbePendingVerdict = 0;
	}
	else
	{
		bMantleLedgeAvailable = false;
		MantleProbeLastVerdict = 0;
		MantleProbePendingVerdict = 0;
		bMantleDownAvailable = false;
	}

	RefreshClimbSkinAnchors(); // the skin points next tick's carry rides, read in the pose this tick's climb just read
}

bool URogueCharacterMoverComponent::IsSurfaceClimbable(float SteepnessDotProduct) const
{
	// The MANTLE probes' strict face rule. SteepnessDotProduct = dot(surfaceNormal, up): ~0 for a vertical wall, ~+1 for a
	// floor, ~-1 for a ceiling. A face when (1) it leans no more than MaxWallTiltFromVerticalDegrees from vertical either way,
	// tested as |dot| = sin(tilt-from-vertical) <= sin(MaxWallTiltFromVerticalDegrees) - AND (2) it is NOT a walkable top
	// (steeper than MantleMaxWalkableSlopeDegrees): the explicit walk/wall gate, in case the tilt limit is (mis)set above the walkable slope.
	return FMath::Abs(SteepnessDotProduct) <= GetMaxWallTiltDot() && SteepnessDotProduct < GetMantleWalkableDot();
}

bool URogueCharacterMoverComponent::IsClimbableLean(const FVector& Normal, bool bSustained) const
{
	// The BODY's lean, judged once (the grab's frame, a corner turn's new face): no walkable slab - and no steeper an overhang than
	// MaxWallTiltFromVerticalDegrees. The climb itself holds a frame that turns walkable when there's a get-up (it lies there,
	// RefreshGetUpGround); without one it hands off to walking. dot(n, up) = sin of the lean from
	// vertical, + facing up (a slab), - facing down (an overhang).
	const double UpDot = FVector::DotProduct(Normal.GetSafeNormal(), GetUpDirection());
	return UpDot < GetMantleWalkableDot() && ((bSustained && CanClimbCeilings()) || UpDot >= -GetMaxWallTiltDot());
}

bool URogueCharacterMoverComponent::IsTouchableSurface(const FVector& Normal) const
{
	// Hands can reach the ceiling before the body. Keep the old cutoff for grabs and corner probes.
	const double UpDot = FVector::DotProduct(Normal.GetSafeNormal(), GetUpDirection());
	return UpDot >= -FMath::Sin(FMath::DegreesToRadians(Profile().Detection.ClimbSurfaceCeilingDegrees)) || (CanClimbCeilings() && IsClimbing());
}

void URogueCharacterMoverComponent::LogClimbShake(const FMoverInputCmdContext& InputCmd)
{
	const USceneComponent* Updated = GetUpdatedComponent();
	if (!Updated || !IsClimbing() || !bClimbFrameValid)
	{
		bShakeLastValid = false;
		return;
	}
	const FVector Location = Updated->GetComponentLocation();
	const FQuat Rotation = Updated->GetComponentQuat();
	const FVector N = ClimbFrameNormal.GetSafeNormal();
	const FVector Up = GetClimbWallUp(N); // the climber's own frame on the wall
	const FVector Right = FVector::CrossProduct(N, Up).GetSafeNormal();

	if (bShakeLastValid)
	{
		// The last sim tick's move and turn, in this tick's climb frame: in = toward the wall.
		const FVector Delta = Location - ShakeLastLocation;
		FVector Axis = FVector::UpVector;
		float Angle = 0.0f;
		(Rotation * ShakeLastRotation.Inverse()).GetNormalized().ToAxisAndAngle(Axis, Angle);
		const FVector Turn = Axis * FMath::RadiansToDegrees(Angle);
		const double FrameTurn = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(N, ShakeLastFrameNormal), -1.0, 1.0)));
		const double PointMoved = FVector::Dist(ClimbFrameLocation, ShakeLastFramePoint);
		const double Gap = FVector::DotProduct(Location - ClimbFrameLocation, N) - GetClimbBodyStandoff();
		float Along = 0.0f;
		const bool bAlong = GetClimbAlongWallSpeed(Along);
		const FCharacterDefaultInputs* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
		const FVector Stick = Inputs ? Inputs->GetMoveInput() : FVector::ZeroVector;
		float Phase = 0.0f;
		GetClimbMovePhase(Phase);
		const int32 SeedColumn = (ClimbSurfaceMap.bValid && ClimbSurfaceMap.StartCell != INDEX_NONE && ClimbSurfaceMap.Columns > 0)
			? ClimbSurfaceMap.StartCell % ClimbSurfaceMap.Columns : -1;
		UE_LOG(LogTemp, Log, TEXT("[ClimbShake] dt %.3f | move in %+.2f right %+.2f up %+.2f cm | turn yaw %+.2f pitch %+.2f roll %+.2f deg | frame turn %.2f deg, point %.2f cm%s | gap %+.2f cm | along %s | stick %+.2f %+.2f | blocked %d | phase %.3f | seed col %d"),
			LastPreSimDeltaSeconds,
			-FVector::DotProduct(Delta, N), FVector::DotProduct(Delta, Right), FVector::DotProduct(Delta, Up),
			FVector::DotProduct(Turn, Up), FVector::DotProduct(Turn, Right), FVector::DotProduct(Turn, N),
			FrameTurn, PointMoved, bClimbFramePointUnderBody ? TEXT("") : TEXT(" (strip)"),
			Gap, bAlong ? *FString::Printf(TEXT("%.0f cm/s"), Along) : TEXT("-"),
			Stick.X, Stick.Y, bClimbMoveBlocked ? 1 : 0, Phase, SeedColumn);
	}
	ShakeLastLocation = Location;
	ShakeLastRotation = Rotation;
	ShakeLastFrameNormal = N;
	ShakeLastFramePoint = ClimbFrameLocation;
	bShakeLastValid = true;
}

void URogueCharacterMoverComponent::CacheWalkingCapsuleSize()
{
	if (bWalkingCapsuleCached)
	{
		return;
	}
	if (const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(GetUpdatedComponent()))
	{
		WalkingCapsuleRadius = Capsule->GetUnscaledCapsuleRadius();
		WalkingCapsuleHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
		bWalkingCapsuleCached = true;
	}
}

void URogueCharacterMoverComponent::GetWalkingCapsuleSize(float& OutRadius, float& OutHalfHeight) const
{
	OutRadius = 34.0f;
	OutHalfHeight = 88.0f;
	if (const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(GetUpdatedComponent()))
	{
		const float Scale = Capsule->GetShapeScale();
		OutRadius = (bWalkingCapsuleCached ? WalkingCapsuleRadius : Capsule->GetUnscaledCapsuleRadius()) * Scale;
		OutHalfHeight = (bWalkingCapsuleCached ? WalkingCapsuleHalfHeight : Capsule->GetUnscaledCapsuleHalfHeight()) * Scale;
	}
}

void URogueCharacterMoverComponent::GetClimbCapsuleSize(float& OutRadius, float& OutHalfHeight) const
{
	const auto& CapsuleSettings = Profile().Capsule;
	float WalkRadius = 0.0f;
	float WalkHalfHeight = 0.0f;
	GetWalkingCapsuleSize(WalkRadius, WalkHalfHeight);
	OutRadius = (CapsuleSettings.ClimbCapsuleRadius > 0.0f) ? FMath::Min(CapsuleSettings.ClimbCapsuleRadius, WalkRadius) : WalkRadius;
	const float HalfHeight = (CapsuleSettings.ClimbCapsuleHalfHeight > 0.0f) ? FMath::Min(CapsuleSettings.ClimbCapsuleHalfHeight, WalkHalfHeight) : WalkHalfHeight;
	OutHalfHeight = FMath::Max(HalfHeight, OutRadius);
}

float URogueCharacterMoverComponent::GetClimbStandoff() const
{
	const auto& CapsuleSettings = Profile().Capsule;
	if (CapsuleSettings.ClimbWallStandoff > 0.0f)
	{
		return CapsuleSettings.ClimbWallStandoff;
	}
	float WalkRadius = 0.0f;
	float WalkHalfHeight = 0.0f;
	GetWalkingCapsuleSize(WalkRadius, WalkHalfHeight);
	return WalkRadius;
}

void URogueCharacterMoverComponent::RefreshClimbCapsuleSize()
{
	UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(GetUpdatedComponent());
	UWorld* World = GetWorld();
	if (!Capsule || !World)
	{
		return;
	}
	CacheWalkingCapsuleSize();
	if (!bWalkingCapsuleCached)
	{
		return;
	}

	// Last pre-sim's offset change has landed: the teleport in that sim tick, the mesh's offset at the frame's end - or now, if
	// another sim tick runs before the frame ends (the mesh must hang where the capsule's offset says from here on).
	if (bClimbCapsuleShiftPending)
	{
		bClimbCapsuleShiftPending = false;
		ClimbCapsuleShift = PendingClimbCapsuleShift;
		ApplyClimbVisualEase(); // the mesh on its new base (with the root ease over it), the camera boom too
	}

	// Match the mantle-up and get-up transitions' start-state check. Walking needs its full capsule for
	// the first floor test when correcting residual tilt. Keep the fit checks below.
	const bool bLanding = (IsMantling() || IsGettingUp()) && !GetSyncState().LayeredMoves.HasMove<FLayeredMove_AnimRootMotion>();
	const float Scale = FMath::Max(Capsule->GetShapeScale(), UE_KINDA_SMALL_NUMBER);
	float ClimbRadius = 0.0f;
	float ClimbHalfHeight = 0.0f;
	GetClimbCapsuleSize(ClimbRadius, ClimbHalfHeight);
	const bool bClimbSize = IsInClimbState() && !bLanding;
	const float WantedRadius = bClimbSize ? ClimbRadius / Scale : WalkingCapsuleRadius; // unscaled
	const float WantedHalfHeight = FMath::Max(bClimbSize ? ClimbHalfHeight / Scale : WalkingCapsuleHalfHeight, WantedRadius);
	const float WantedShift = bClimbSize ? GetClimbCapsuleOffset() : 0.0f; // scaled
	const float CurrentRadius = Capsule->GetUnscaledCapsuleRadius();
	const float CurrentHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
	const bool bSameShift = FMath::IsNearlyEqual(ClimbCapsuleShift, WantedShift, 0.01f);
	if (bSameShift && FMath::IsNearlyEqual(CurrentRadius, WantedRadius, 0.01f) && FMath::IsNearlyEqual(CurrentHalfHeight, WantedHalfHeight, 0.01f))
	{
		bClimbCapsuleRestoreBlocked = false;
		return;
	}
	const bool bGrows = WantedRadius > CurrentRadius + 0.01f || WantedHalfHeight > CurrentHalfHeight + 0.01f;
	if (!bGrows && bSameShift)
	{
		// SHRINKING in place never collides. Round the centre: the body and the mesh stay put, both ends come in.
		Capsule->SetCapsuleSize(WantedRadius, WantedHalfHeight, /*bUpdateOverlaps*/ false);
		return;
	}

	// MOVING (the offset changes) or GROWING - only where the new capsule fits. Where the MESH STAYS PUT first: the walking
	// body's centre (the capsule centre less the offset it carries), then the wanted offset up the capsule's axis. Entering,
	// that always fits (the offset is clamped inside the walking capsule's span); if it somehow doesn't, the capsule shrinks
	// in place now and takes the offset once it fits.
	// Leaving, the walking capsule is longer and wider than the climb one, so where the mesh stands it can overlap what the
	// climb capsule cleared: a floor the legs dipped into (the torso capsule leaves them to the IK), a slab's foot, a mantle's
	// landing a hair low. It's then moved out by the SMALLEST push that frees it - never farther than the walking capsule
	// reaches past the climb one - and the root ease hides the move (the mesh and the camera catch up over
	// ClimbVisualEaseHalfLife). It's tested upright when the move it's about to take stands it upright (letting go of a slab
	// or an overhang). Only where even that fails (boxed in) does it keep the climb size, and grow once the body has moved clear.
	const FVector Center = Capsule->GetComponentLocation();
	const FQuat Rotation = Capsule->GetComponentQuat();
	const FVector Up = Capsule->GetUpVector();
	FQuat TestRotation = Rotation;
	if (!bClimbSize)
	{
		const UCommonLegacyMovementSettings* Legacy = FindSharedSettings<UCommonLegacyMovementSettings>();
		if (Legacy && Legacy->bShouldRemainVertical)
		{
			const FVector UpDir = GetUpDirection();
			FVector Forward = FVector::VectorPlaneProject(Capsule->GetForwardVector(), UpDir).GetSafeNormal();
			if (Forward.IsZero())
			{
				Forward = FVector::VectorPlaneProject(Up, UpDir).GetSafeNormal(); // lying face down: the head's way is forward
			}
			if (!Forward.IsZero())
			{
				TestRotation = FRotationMatrix::MakeFromZX(UpDir, Forward).ToQuat();
			}
		}
	}
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(WantedRadius * Scale, WantedHalfHeight * Scale);
	const FCollisionResponseParams Responses(Capsule->GetCollisionResponseToChannels());
	// What the capsule's moves ignore too: in a climb mode, the climbable creatures' bodies and floor tiles.
	const FCollisionQueryParams CapsuleParams = MakeCapsuleQueryParams();
	auto Fits = [&](const FVector& At)
	{
		return !World->OverlapBlockingTestByChannel(At, TestRotation, Capsule->GetCollisionObjectType(), Shape, CapsuleParams, Responses);
	};
	const FVector MeshStill = Center + Up * (WantedShift - ClimbCapsuleShift);
	auto Apply = [&](const FVector& At)
	{
		const bool bMoves = !At.Equals(Center, 0.01);
		const bool bTurns = !TestRotation.Equals(Rotation, 1.e-4); // stood upright now, as tested (not by the next move, tilted)
		Capsule->SetCapsuleSize(WantedRadius, WantedHalfHeight, /*bUpdateOverlaps*/ !bMoves && !bTurns);
		if (bMoves || bTurns)
		{
			// Moved through the simulation (a teleport effect, at the start of this sim tick), not the component alone - the
			// sync state would put it straight back.
			TSharedPtr<FTeleportEffect> Teleport = MakeShared<FTeleportEffect>();
			Teleport->TargetLocation = At;
			if (bTurns)
			{
				Teleport->bUseActorRotation = false;
				Teleport->TargetRotation = TestRotation.Rotator();
			}
			QueueInstantMovementEffect(Teleport);
		}
		if (!bSameShift)
		{
			// The mesh hangs the offset's change lower on the capsule - Mover's visual-component offset (its stance modifier's
			// way), which it re-applies every frame. In the capsule's local space: along its Z, unscaled.
			const float ScaleZ = FMath::Max(FMath::Abs(static_cast<float>(Capsule->GetComponentScale().Z)), UE_KINDA_SMALL_NUMBER);
			FTransform Base = GetBaseVisualComponentTransform();
			Base.AddToTranslation(FVector(0.0, 0.0, -(WantedShift - ClimbCapsuleShift) / ScaleZ));
			SetBaseVisualComponentTransform(Base);
			PendingClimbCapsuleShift = WantedShift;
			bClimbCapsuleShiftPending = true;
		}
		// What the visual offset doesn't take back - a push-out, a turn upright - the root ease hides from the mesh (the turn
		// pivots on the capsule's centre, the push in the new rotation); the camera also hides the offset's share unless it
		// keeps the walking height (then the boom takes the offset back itself).
		const FVector PushOut = At - MeshStill;
		const FVector BoomLocal = ClimbCameraBoomBaseLocation;
		const FVector CameraJump = (Profile().Capsule.bClimbCameraKeepsWalkingHeight ? PushOut : (At - Center))
			+ (TestRotation.RotateVector(BoomLocal) - Rotation.RotateVector(BoomLocal));
		if (!PushOut.IsNearlyZero(0.01) || bTurns || !CameraJump.IsNearlyZero(0.01))
		{
			const FTransform TurnBack(TestRotation.Inverse() * Rotation);
			const FTransform PushBack(TestRotation.UnrotateVector(-PushOut) / Capsule->GetComponentScale()); // the capsule's local units
			AddClimbVisualEase(TurnBack * PushBack, -CameraJump);
		}
	};

	bool bDone = false;
	if (Fits(MeshStill))
	{
		Apply(MeshStill);
		bDone = true;
	}
	else if (!bClimbSize)
	{
		// How far the walking capsule reaches past the climb one: as far as anything the climb capsule cleared can be in its way.
		const double Reach = FMath::Max(static_cast<double>(WantedHalfHeight - CurrentHalfHeight) * Scale + FMath::Abs(static_cast<double>(ClimbCapsuleShift)),
			static_cast<double>(WantedRadius - CurrentRadius) * Scale) + 2.0;
		FVector PushedOut = MeshStill;
		if (FindCapsulePushOut(MeshStill, TestRotation, Shape, Reach, PushedOut))
		{
			Apply(PushedOut);
			bDone = true;
			if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
			{
				const FVector Push = PushedOut - MeshStill;
				UE_LOG(LogTemp, Log, TEXT("[ClimbCapsule] out of the climb: the walking capsule overlapped where the mesh stands - pushed out %.1f cm (up %+.1f), eased"),
					Push.Size(), FVector::DotProduct(Push, GetUpDirection()));
			}
		}
	}
	else if (!bGrows)
	{
		Capsule->SetCapsuleSize(WantedRadius, WantedHalfHeight, /*bUpdateOverlaps*/ false); // shrinking never collides
	}
	if (bDone)
	{
		bClimbCapsuleRestoreBlocked = false;
	}
	else if (!bClimbCapsuleRestoreBlocked)
	{
		bClimbCapsuleRestoreBlocked = true;
		if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
		{
			UE_LOG(LogTemp, Log, TEXT("%s"), bClimbSize
				? TEXT("[ClimbCapsule] in the climb, but the capsule doesn't fit at its vertical offset here yet - shrunk in place, offset once it fits")
				: TEXT("[ClimbCapsule] out of the climb, but the walking capsule doesn't fit here (where the mesh stands, nor pushed out) - keeping the climb size until it does"));
		}
	}
}

bool URogueCharacterMoverComponent::FindCapsulePushOut(const FVector& Start, const FQuat& Rotation, const FCollisionShape& Shape, double MaxDistance, FVector& OutLocation) const
{
	const UWorld* World = GetWorld();
	const UPrimitiveComponent* Updated = Cast<UPrimitiveComponent>(GetUpdatedComponent());
	if (!World || !Updated)
	{
		return false;
	}
	const ECollisionChannel Channel = Updated->GetCollisionObjectType();
	const FCollisionResponseParams Responses(Updated->GetCollisionResponseToChannels());
	const FCollisionQueryParams CapsuleParams = MakeCapsuleQueryParams();
	FVector At = Start;
	for (int32 Round = 0; Round < 4; ++Round)
	{
		TArray<FOverlapResult> Overlaps;
		World->OverlapMultiByChannel(Overlaps, At, Rotation, Channel, Shape, CapsuleParams, Responses);
		bool bBlocked = false;
		FVector Push = FVector::ZeroVector;
		double Deepest = 0.0;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			UPrimitiveComponent* Primitive = Overlap.GetComponent();
			if (!Overlap.bBlockingHit || !Primitive)
			{
				continue;
			}
			bBlocked = true;
			FMTDResult Penetration;
			if (Primitive->ComputePenetration(Penetration, Shape, At, Rotation) && Penetration.Distance > Deepest)
			{
				Deepest = Penetration.Distance;
				Push = Penetration.Direction * (Penetration.Distance + 0.5); // half a cm of skin: clear, not touching
			}
		}
		if (!bBlocked)
		{
			OutLocation = At;
			return true;
		}
		if (Push.IsZero())
		{
			return false; // overlapping something with no way out reported
		}
		At += Push;
		if (FVector::DistSquared(At, Start) > FMath::Square(MaxDistance))
		{
			return false;
		}
	}
	if (!World->OverlapBlockingTestByChannel(At, Rotation, Channel, Shape, CapsuleParams, Responses))
	{
		OutLocation = At;
		return true;
	}
	return false;
}

FCollisionQueryParams URogueCharacterMoverComponent::MakeCapsuleQueryParams() const
{
	FCollisionQueryParams Params = ClimbQueryParams;
	if (const UPrimitiveComponent* Capsule = Cast<UPrimitiveComponent>(GetUpdatedComponent()))
	{
		Params.AddIgnoredActors(Capsule->GetMoveIgnoreActors());
		Params.AddIgnoredComponents(Capsule->GetMoveIgnoreComponents());
	}
	return Params;
}

void URogueCharacterMoverComponent::HandleMovementModeChanged(const FName& PreviousMovementModeName, const FName& NewMovementModeName)
{
	// The new mode's own tags: the sync state (IsInClimbState) only carries the switch once this sim tick ends, and the new
	// mode moves the capsule before that.
	const UBaseMovementMode* NewMode = FindMovementModeByName(NewMovementModeName);
	UpdateClimbCreatureIgnore(NewMode && NewMode->HasGameplayTag(RogueSharedGameplayTags::Mover_Climb, /*bExactMatch*/ false));

	// The surface modes share the climber's up. Out of them (a traversal builds its own poses - the mantle's
	// gravity-upright, the corner turn's along its corner line -, the air and the ground stand upright) it's gravity's again, and
	// the next climb starts from gravity's (RefreshClimbUp), or from the capsule a corner turn hands back (HandCornerTurnRideToClimb).
	auto UsesClimbFrame = [](const UBaseMovementMode* Mode)
	{
		return Mode && (Mode->HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_Sustained, true)
			|| Mode->HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_ForcedHang, true));
	};
	if (!UsesClimbFrame(NewMode))
	{
		HangTransfer = {};
		HangConsumedInput = FVector::ZeroVector;
		bClimbUpValid = false;
		bClimbOnCeiling = false;
		bClimbWaitingForTurn = false;
		ClimbUpRollDegrees = 0.0f;
		ClimbUpGravityRollDegrees = 0.0f;
		ClimbReferenceUp = GetUpDirection();
		bClimbUpOnMoverFrame = false;
		ClimbMoverFrameSwitchSinceMs = -1.0;
	}

	// Letting go of a moving skin into the air keeps the skin's velocity (CheckForExternalMovement adds it next sim tick: the air
	// mode's first move this tick already started from the climb's velocity).
	const UBaseMovementMode* PreviousMode = FindMovementModeByName(PreviousMovementModeName);
	if (UsesClimbFrame(PreviousMode) && NewMode && NewMode->HasGameplayTag(Mover_IsInAir, /*bExactMatch*/ true))
	{
		if (Profile().Anchoring.bClimbLetGoKeepsSkinVelocity && !ClimbCarryVelocity.IsNearlyZero())
		{
			PendingClimbExitVelocity = ClimbCarryVelocity;
		}
		// The capsule still follows the roof. Read the exact heading published to the rig,
		// including a partial hand swap, before Falling moves the mesh with the capsule.
		if (IsHangControllingMove() && bDeadHangSuspended && CacheOwnerCharacter && CacheOwnerCharacter->GetMesh())
		{
			const FTransform& Mesh = CacheOwnerCharacter->GetMesh()->GetComponentTransform();
			PendingHangExitFacing = Mesh.TransformVectorNoScale(LeftHandPin.LocalHangForward);
		}
	}
}

void URogueCharacterMoverComponent::HandleHangRelease(const FMoverTimeStep& TimeStep, FMoverSyncState& SyncState,
	FMoverAuxStateContext& AuxState)
{
	if (PendingHangExitFacing.IsZero())
	{
		return;
	}
	const FVector Facing = PendingHangExitFacing;
	PendingHangExitFacing = FVector::ZeroVector;
	USceneComponent* Updated = GetUpdatedComponent();
	FMoverDefaultSyncState* Sync = SyncState.SyncStateCollection.FindMutableDataByType<FMoverDefaultSyncState>();
	if (!Updated || !Sync)
	{
		return;
	}

	// Falling has already swept the upright capsule. Yaw is free about its axis.
	// Commit it to both the component and Mover so the next move starts in the same facing.
	const FQuat Upright = FRotationMatrix::MakeFromZX(GetUpDirection(), Facing).ToQuat();
	Updated->SetWorldRotation(Upright);
	Sync->SetTransforms_WorldSpace(Sync->GetLocation_WorldSpace(), Upright.Rotator(), Sync->GetVelocity_WorldSpace(),
		FVector::ZeroVector, Sync->GetMovementBase(), Sync->GetMovementBaseBoneName());

	// The mesh now owns that rotation. Don't apply last frame's mesh-local hang pose again.
	for (FClimbLimbPin* Hand : { &LeftHandPin, &RightHandPin })
	{
		Hand->HangAlpha = 0.f;
		Hand->LocalHangForward = FVector::ZeroVector;
		Hand->HangDrive.bEnabled = false;
	}
}

void URogueCharacterMoverComponent::UpdateClimbCreatureIgnore(bool bInClimbMode)
{
	UPrimitiveComponent* Capsule = Cast<UPrimitiveComponent>(GetUpdatedComponent());
	if (!Capsule)
	{
		return;
	}

	// Let go of the last set (out of the climb; or from one climb mode to another, which also picks up a creature spawned since).
	for (const TWeakObjectPtr<AActor>& Creature : ClimbIgnoredCreatures)
	{
		if (AActor* Actor = Creature.Get())
		{
			Capsule->IgnoreActorWhenMoving(Actor, false);
		}
	}
	ClimbIgnoredCreatures.Reset();
	if (!bInClimbMode)
	{
		return;
	}

	// The whole creature: its physics bodies and its floor tiles (its own capsule already ignores Pawn). The climb queries
	// don't go through these lists (ClimbQueryParams), so its climb surface still answers them.
	const UWorld* World = GetWorld();
	const URogueClimbSurfaceSubsystem* Subsystem = World ? World->GetSubsystem<URogueClimbSurfaceSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}
	for (const TWeakObjectPtr<URogueClimbSurfaceComponent>& Surface : Subsystem->GetSurfaces())
	{
		AActor* Creature = Surface.IsValid() ? Surface->GetOwner() : nullptr;
		// Only what this added: something else may have the capsule ignore the creature for its own reasons.
		if (Creature && Creature != GetOwner() && !Capsule->GetMoveIgnoreActors().Contains(Creature))
		{
			Capsule->IgnoreActorWhenMoving(Creature, true);
			ClimbIgnoredCreatures.Add(Creature);
		}
	}
}

namespace RogueClimbRide
{
	// A single rigid teleport can carry a body on one mesh and grips on an attached mesh.
	static bool RidesTeleportedBase(const FRogueRideAnchor& Anchor, const USceneComponent* Base)
	{
		const USceneComponent* Part = Base ? Anchor.Component.Get() : nullptr;
		return Part && (Part == Base || Part->IsAttachedTo(Base));
	}

	// A cached world point rides the motion; a zero point is an unset cache and stays unset.
	static void MovePoint(const FRogueRideMotion& Motion, FVector& Point)
	{
		if (!Point.IsZero())
		{
			Point = Motion.MovePoint(Point);
		}
	}

	// A direction or an offset turns with it.
	static void TurnVector(const FRogueRideMotion& Motion, FVector& Vector)
	{
		Vector = Motion.MoveVector(Vector);
	}

	// Resting map tolerances for the capsule, climber's up and rigid contacts.
	// Animated contacts use the profile's Animated Mesh tolerances.
	constexpr double MapHoldMaxDrift = 2.0;
	constexpr double MapHoldMaxTurnDegrees = 3.0;
	// The reason a moving climb builds its map every tick (not logged: it's the usual case).
	const TCHAR* const MapRebuildMoving = TEXT("moving");
}

void URogueCharacterMoverComponent::TeleportWithClimbBase(const USceneComponent* Base)
{
	if ((IsClimbing() || IsCornerTurning() || IsMantling() || IsMantlingDown() || IsGettingUp())
		&& RogueClimbRide::RidesTeleportedBase(ClimbBodyAnchor.Ride, Base))
	{
		CarryClimbWithSkin(Base);
	}
}

void URogueCharacterMoverComponent::CarryClimbWithSkin(const USceneComponent* TeleportedBase)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbRideSkin);
	using namespace RogueClimbRide;
	const bool bTeleport = TeleportedBase != nullptr;

	bClimbCarriedThisTick = false;
	ClimbCarryRotation = FQuat::Identity;

	// Only corner strikes interpolate between anchors. A mantle rides the lip,
	// a get-up rides the ground and a regular climb rides the body contact.
	USceneComponent* Updated = GetUpdatedComponent();
	ClimbRideSpinSpeed = 0.0f;
	if (Updated && (IsCornerTurning() || (IsForcedHanging() && (ForcedHang.bCornerRest || ForcedHang.bReturningToCorner))))
	{
		CarryCornerTurnWithSkin(TeleportedBase);
		return;
	}
	const bool bMantleDown = IsMantlingDown();
	const bool bMantleUp = IsMantling();
	const bool bMantle = bMantleDown || bMantleUp;
	const bool bGetUp = IsGettingUp();
	const bool bTraversal = bMantle || bGetUp;
	if (!Updated || (!IsClimbing() && !bTraversal))
	{
		ResetClimbSkinAnchors();
		return;
	}

	// Only the sustained climb sweeps. Traversals must leave the support available as a walking floor.
	if (!bTraversal)
	{
		UpdateClimbRideIgnore(Cast<UPrimitiveComponent>(ClimbBodyAnchor.Ride.Component.Get()));
	}
	FRogueRideMotion Body;
	const TCHAR* Contact = bGetUp ? TEXT("get-up ground") : bMantle ? TEXT("mantle lip") : TEXT("the body");
	const bool bBodyRides = bTeleport ? ClimbBodyAnchor.Ride.Advance(Body)
		: AdvanceRideAnchor(ClimbBodyAnchor.Ride, Body, Contact);
	ClimbCarryVelocity = FVector::ZeroVector;

	// A rigid mover's spin about the climb frame's normal (deg/s), for the climber's up (RefreshClimbUp: the mover's frame on a
	// fast spin). The normal is last tick's - the frame is carried below.
	if (!bTraversal && !bTeleport && bBodyRides && ClimbBodyAnchor.Ride.IsMover() && LastPreSimDeltaSeconds > 0.0f)
	{
		const FVector SpinAxis = ClimbFrameNormal.GetSafeNormal();
		if (!SpinAxis.IsZero())
		{
			ClimbRideSpinSpeed = static_cast<float>(FMath::Abs(FMath::RadiansToDegrees(Body.Rotation.GetTwistAngle(SpinAxis))) / LastPreSimDeltaSeconds);
		}
	}

	// A coordinated teleport resets the swing history and contributes no spin or launch velocity.
	if (!bGetUp)
	{
		SampleClimbRide(bBodyRides && !bTeleport ? &Body : nullptr);
	}
	CarryClimbLimbsWithSkin(bBodyRides ? &Body : nullptr, TeleportedBase);

	if (!bBodyRides || Body.IsIdentity())
	{
		return;
	}

	// Match each mode's sweep policy. CheckForExternalMovement hands the carried pose to Mover before
	// the layered move extracts root motion against this frame's warp targets.
	const FVector OldLocation = Updated->GetComponentLocation();
	const bool bStraightening = (bMantleUp && ShouldMantleBlendUpright())
		|| (bGetUp && Profile().GetUp.GetUpUprightBlendSpeed > 0.f && IsGetUpStanding());
	const FRogueRideMotion CapsuleMotion = bStraightening ? GetStandingCapsuleMotion(Body) : Body;
	const FVector Delta = CapsuleMotion.MovePoint(OldLocation) - OldLocation;
	const FQuat NewRotation = CapsuleMotion.MoveRotation(Updated->GetComponentQuat());
	FHitResult Hit(1.0f);
	UMovementUtils::TrySafeMoveUpdatedComponentNoMovementRecord(FMovingComponentSet(this), Delta, NewRotation, /*bSweep*/ !bTeleport && !bTraversal, Hit,
		bTeleport ? ETeleportType::TeleportPhysics : ETeleportType::None);
	if (bMantle)
	{
		CarryMantleTargets(Body, bMantleDown);
	}
	else if (bGetUp)
	{
		// The clip's floor and the capsule must turn together, including during the upright blend.
		TurnVector(CapsuleMotion, GetUpFloorNormal);
	}
	bClimbCarriedThisTick = true;
	ClimbCarryRotation = CapsuleMotion.Rotation;
	if (!bTeleport && LastPreSimDeltaSeconds > 0.0f)
	{
		ClimbCarryVelocity = (Updated->GetComponentLocation() - OldLocation) / LastPreSimDeltaSeconds;
	}

	// THE MAP HELD AT REST rides with the body, with where it was built (RefreshClimbSurface): it's read before it would be built
	// again, so it must be where the skin is now.
	if (bClimbMapHeld)
	{
		ClimbSurfaceMap.ApplyRigidMotion(Body.From, Body.To, Body.Rotation, GetUpDirection());
		MovePoint(Body, ClimbMapBuildCenter);
		TurnVector(Body, ClimbMapBuildUp);
	}
	if (ForcedHang.ContactMap.bValid && ClimbBodyAnchor.Ride.IsMover())
	{
		ForcedHang.ContactMap.ApplyRigidMotion(Body.From, Body.To, Body.Rotation, GetUpDirection());
	}

	// THE CLIMB'S CACHES kept in world space from tick to tick, moved with the body: anything read before it is rebuilt this tick
	// (the frame seeds the surface map and is smoothed from last tick's), or eased toward a new value (the weight shift), or
	// compared with where the body is now (the stride check's distance, the shake log). Rebuilt each tick, so not carried: the
	// surface map while moving (held at rest: above), the rolling balls, the foot probes, the corner and mantle probes.
	CarryHangTransfer(Body);
	MovePoint(Body, ClimbFrameLocation);
	TurnVector(Body, ClimbFrameNormal);
	MovePoint(Body, ClimbDominantSurfaceLocationCache);
	TurnVector(Body, ClimbDominantSurfaceNormalCache);
	TurnVector(Body, ClimbMoveBasisUp);
	TurnVector(Body, ClimbMoveBasisRight);
	// The climber's own up turns with the skin too: a skin that rolls under the climber rolls the body with its holds, instead of
	// the climb turning the body back upright under them (RefreshClimbUp).
	if (bClimbUpValid)
	{
		TurnVector(Body, ClimbUp);
	}
	// On a fast spin the reference up is the mover's own: it turns with it too.
	if (bClimbUpOnMoverFrame)
	{
		TurnVector(Body, ClimbReferenceUp);
	}
	MovePoint(Body, ClimbStrideCheckLocation);
	MovePoint(Body, ClimbStrideCheckDebug.CapsuleCenter);
	ClimbStrideCheckDebug.CapsuleRotation = Body.MoveRotation(ClimbStrideCheckDebug.CapsuleRotation);
	for (TPair<FVector, bool>& Hold : ClimbStrideCheckDebug.Holds)
	{
		MovePoint(Body, Hold.Key);
	}
	MovePoint(Body, LimbIKLastWallPoint);
	TurnVector(Body, LimbIKLastWallNormal);
	// The body's offsets (the weight shift and the dead hang, world-space): they turn with the body.
	TurnVector(Body, BodyShiftWorld);
	TurnVector(Body, BodyShiftRate);
	TurnVector(Body, DeadHangOffsetWorld);
	TurnVector(Body, DeadHangDropWorld);
	TurnVector(Body, LastPublishedBodyShiftWorld);
	TurnVector(Body, ClimbCameraEase);
	// The shake log then measures the climb's own motion, relative to the skin.
	if (bShakeLastValid)
	{
		MovePoint(Body, ShakeLastLocation);
		ShakeLastRotation = Body.MoveRotation(ShakeLastRotation);
		TurnVector(Body, ShakeLastFrameNormal);
		MovePoint(Body, ShakeLastFramePoint);
	}
}

void URogueCharacterMoverComponent::CarryClimbLimbsWithSkin(const FRogueRideMotion* Body, const USceneComponent* TeleportedBase)
{
	using namespace RogueClimbRide;

	// THE LIMBS: each by its own hold's motion, so a hand on the forearm and a foot on the thigh follow their own parts while the
	// elbow bends. A hold on static ground stays where it is; one not anchored (its trace missed) rides with the body.
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		FClimbRideAnchor& Anchor = ClimbLimbAnchors[Limb];
		FRogueRideMotion Motion;
		bool bMoves = false;
		if (Anchor.Ride.IsSet())
		{
			static const TCHAR* LimbNames[RogueClimbLimb::Count] = { TEXT("LF's hold"), TEXT("RF's hold"), TEXT("LH's hold"), TEXT("RH's hold") };
			bMoves = RidesTeleportedBase(Anchor.Ride, TeleportedBase)
				? Anchor.Ride.Advance(Motion) : AdvanceRideAnchor(Anchor.Ride, Motion, LimbNames[Limb]);
		}
		else if (!Anchor.bStatic && Body)
		{
			Motion = *Body;
			bMoves = true;
		}

		// THE HELD MAP's drift at this hold: the map rides the body, the hold its own skin - their difference is the skin there
		// moving away from the map (a stretch, a bend), summed since the map was built (GetClimbMapRebuildReason).
		FClimbLimbPin& Pin = GetLimbPin(Limb);
		if (bClimbMapHeld && Pin.bPinned)
		{
			const FVector ByHold = bMoves ? Motion.MovePoint(Pin.Location) : Pin.Location;
			const FVector ByBody = Body ? Body->MovePoint(Pin.Location) : Pin.Location;
			ClimbMapLimbDrift[Limb] += ByHold - ByBody;
			const FQuat HoldTurn = bMoves ? Motion.Rotation : FQuat::Identity;
			const FQuat BodyTurn = Body ? Body->Rotation : FQuat::Identity;
			ClimbMapLimbTurn[Limb] = (BodyTurn.Inverse() * HoldTurn * ClimbMapLimbTurn[Limb]).GetNormalized();
		}
		if (!bMoves || Motion.IsIdentity())
		{
			continue;
		}

		if (Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand)
		{
			auto& Wall = ForcedHang.Wall;
			FVector& Travel = Limb == RogueClimbLimb::LeftHand ? Wall.LeftTravel : Wall.RightTravel;
			Travel = Motion.MovePoint(Pin.DisplayedWorld) - Pin.DisplayedWorld;
		}
		MovePoint(Motion, Pin.Location);
		TurnVector(Motion, Pin.Normal);
		MovePoint(Motion, Pin.LastPinLocation);
		TurnVector(Motion, Pin.LastPinNormal);
		if (HangStep.Phase != EHangPhase::Idle && (Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand))
		{
			FHangReach& Reach = Limb == RogueClimbLimb::LeftHand ? HangStep.Left : HangStep.Right;
			TurnVector(Motion, Reach.Delta);
			TurnVector(Motion, Reach.FromNormal);
			TurnVector(Motion, Reach.ToNormal);
		}
		// A re-grip swing's start: the grip it left, beside the one it's going to.
		MovePoint(Motion, Pin.RegripSwingFrom);
		TurnVector(Motion, Pin.RegripSwingFromNormal);
		TurnVector(Motion, Pin.RegripSwingPeelDir);
		if (Pin.bApproaching)
		{
			// An approaching target rides the body: the IK follow already carries it with the mesh (LimbFollowMeshXform -> this
			// tick's mesh, the carry included). Its last shown point goes with the body too.
			if (Body)
			{
				MovePoint(*Body, Pin.DisplayedWorld);
			}
		}
		else
		{
			// Held (or fading out of its hold): what the rig is shown stays on the hold.
			MovePoint(Motion, Pin.FollowWorld);
			MovePoint(Motion, Pin.DisplayedWorld);
		}
		MovePoint(Motion, Anchor.AnchoredAt);
	}
}

FVector URogueCharacterMoverComponent::GetClimbWallUp(const FVector& Normal) const
{
	// The climber's own up flattened onto the face; in a corner turn, the turn's own up (carried with the crease, so a mover that
	// rolled the corner rolled it too); gravity's if there's neither (off the climb) or it lies along the normal; a tangent fallback on a horizontal face.
	const FVector N = Normal.GetSafeNormal();
	if (bClimbUpValid)
	{
		const FVector Up = FVector::VectorPlaneProject(ClimbUp, N).GetSafeNormal();
		if (!Up.IsZero())
		{
			return Up;
		}
	}
	if (IsCornerTurning())
	{
		const FVector Up = FVector::VectorPlaneProject(CornerTurn.TurnUp, N).GetSafeNormal();
		if (!Up.IsZero())
		{
			return Up;
		}
	}
	const FVector Gravity = GetUpDirection();
	const FVector Up = FVector::VectorPlaneProject(Gravity, N).GetSafeNormal();
	if (!Up.IsZero())
	{
		return Up;
	}
	// A predicted destination can already be flat while the current face is still vertical.
	if (bClimbUpValid && bClimbFrameValid)
	{
		return RogueClimbOrientation::TransportUp(ClimbUp, ClimbFrameNormal, N);
	}
	FVector Tangent, Other;
	N.FindBestAxisVectors(Tangent, Other);
	return Tangent;
}

void URogueCharacterMoverComponent::RefreshClimbUp(const FMoverInputCmdContext& InputCmd)
{
	const auto& OrientationSettings = Profile().Orientation;
	const auto& CeilingSettings = Profile().Ceiling;
	bClimbWaitingForTurn = false;
	if (!IsClimbing())
	{
		bClimbUpValid = false;
		bClimbOnCeiling = false;
		ClimbUpRollDegrees = 0.0f;
		ClimbUpGravityRollDegrees = 0.0f;
		bClimbUpOnMoverFrame = false;
		ClimbMoverFrameSwitchSinceMs = -1.0;
		return;
	}
	const FVector Gravity = GetUpDirection();
	// The climb starts from gravity's up (the grab, a traversal's hand-back are upright), and so does its reference. With the body
	// kept world-vertical (bAlignToClimbSurface off) there's no roll to show: gravity's every tick, as before the climber had its own.
	if (!bClimbUpValid || !Profile().Detection.bAlignToClimbSurface)
	{
		if (!bClimbUpValid)
		{
			ClimbReferenceUp = Gravity;
			bClimbUpOnMoverFrame = false;
			ClimbMoverFrameSwitchSinceMs = -1.0;
		}
		ClimbUp = Gravity;
		bClimbUpValid = true;
	}

	// THE REFERENCE UP the climber settles toward, and the turn in place turns to: gravity's - or, on a rigid mover spinning about the
	// climb frame's normal faster than the settle could turn back (ClimbRideSpinSpeed past ClimbUpSettleSpeed) for
	// ClimbUpMoverFrameTime, the mover's own: the climber's up as the spin is taken up (nothing to turn), carried with the mover since
	// (CarryClimbWithSkin). The climber then rides the spin as its world. Below that speed for as long, gravity's again, eased back in
	// at the settle speed. Only a rigid mover spins this way: on a creature the reference stays gravity's, as before.
	const bool bFastSpin = OrientationSettings.ClimbUpSettleSpeed > 0.0f && ClimbRideSpinSpeed > OrientationSettings.ClimbUpSettleSpeed;
	if (bFastSpin != bClimbUpOnMoverFrame)
	{
		if (ClimbMoverFrameSwitchSinceMs < 0.0)
		{
			ClimbMoverFrameSwitchSinceMs = LastPreSimTimeMs;
		}
		if (LastPreSimTimeMs - ClimbMoverFrameSwitchSinceMs >= Profile().RigidMover.ClimbUpMoverFrameTime * 1000.0)
		{
			bClimbUpOnMoverFrame = bFastSpin;
			ClimbMoverFrameSwitchSinceMs = -1.0;
			if (bClimbUpOnMoverFrame)
			{
				ClimbReferenceUp = ClimbUp;
			}
			if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
			{
				UE_LOG(LogTemp, Log, TEXT("[ClimbRide] the climber's up: %s (the mover spins %.0f deg/s, the settle turns %.0f)"),
					bClimbUpOnMoverFrame ? TEXT("the mover's frame - it rides the spin as its world") : TEXT("gravity's again, eased back in"),
					ClimbRideSpinSpeed, OrientationSettings.ClimbUpSettleSpeed);
			}
		}
	}
	else
	{
		ClimbMoverFrameSwitchSinceMs = -1.0;
	}
	if (!bClimbUpOnMoverFrame)
	{
		const FVector From = ClimbReferenceUp.GetSafeNormal();
		const double Gap = From.IsZero() ? 0.0 : FMath::Acos(FMath::Clamp(FVector::DotProduct(From, Gravity), -1.0, 1.0));
		const double MaxStep = FMath::DegreesToRadians(static_cast<double>(OrientationSettings.ClimbUpSettleSpeed)) * LastPreSimDeltaSeconds;
		ClimbReferenceUp = (Gap > MaxStep && MaxStep > 0.0)
			? FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(From, Gravity), MaxStep / Gap).RotateVector(From)
			: Gravity;
	}

	if (!bClimbFrameValid)
	{
		bClimbOnCeiling = false;
		ClimbUpRollDegrees = 0.0f;
		ClimbUpGravityRollDegrees = 0.0f;
		return;
	}

	// Use the averaged body frame, never an individual triangle under a hand.
	const FVector N = ClimbFrameNormal.GetSafeNormal();
	const double UpDot = FVector::DotProduct(N, Gravity);
	// Finish an exchange spanning the exit before returning grips and input to the wall.
	// A lost surface or an off-climb transition still cancels it immediately.
	if (HasForcedHangCatch() || HangTransfer.Active())
	{
		// The ride can cross both slope thresholds in one swing. Choose support only once settled.
		ClimbUp = GetClimbWallUp(N);
		return;
	}
	const bool bFinishingStep = bClimbOnCeiling && HangStep.Phase != EHangPhase::Idle && UpDot < 0.0;
	bClimbOnCeiling = CanClimbCeilings() && (bFinishingStep || RogueClimbOrientation::IsCeiling(UpDot, bClimbOnCeiling,
		CeilingSettings.ClimbCeilingSlopeDegrees, CeilingSettings.ClimbCeilingHysteresisDegrees));
	ClimbUp = GetClimbWallUp(N);
	// Keep the old grip order long enough to plan an upright recovery. Do not start
	// a lizard turn against the hanging legs on the tick we cross the threshold.
	if (!bClimbOnCeiling && bHangControlsMove && bDeadHangSuspended && UpDot < 0.0)
	{
		return;
	}
	if (!bClimbOnCeiling && bHangFacingReversed)
	{
		// The braced pose takes over the new hand order. Keep the map and capsule in
		// their original frame until this handoff, even across repeated ceiling turns.
		ClimbUp = -ClimbUp;
		bHangFacingReversed = false;
		bClimbMapHeld = false;
		ClimbSurfaceMap.Rebase(ClimbSurfaceMap.Origin, N, ClimbUp);
	}

	if (bClimbOnCeiling || UpDot >= GetMantleWalkableDot())
	{
		// No reliable uphill direction near horizontal. Walkable ground has its own get-up rule.
		if (ClimbTurnInPlace.bActive)
		{
			ResetIdleRetreat();
		}
		ClimbUpRollDegrees = 0.0f;
		ClimbUpGravityRollDegrees = 0.0f;
		return;
	}

	const FVector GravityOnWall = FVector::VectorPlaneProject(Gravity, N).GetSafeNormal();
	FVector ReferenceOnWall = FVector::VectorPlaneProject(ClimbReferenceUp, N).GetSafeNormal();
	if (ReferenceOnWall.IsZero())
	{
		ReferenceOnWall = GravityOnWall;
	}
	// Signed about the normal: + = the head turned toward the climber's right (clockwise, seen from behind the climber):
	// FQuat(N, +a) swings an up toward N x Up, the climber's right.
	auto RollFrom = [&N](const FVector& From, const FVector& To)
	{
		return FMath::Atan2(FVector::DotProduct(FVector::CrossProduct(From, To), N), FVector::DotProduct(From, To));
	};
	double Roll = RollFrom(ReferenceOnWall, ClimbUp);
	ClimbUpRollDegrees = static_cast<float>(FMath::RadiansToDegrees(Roll));
	const bool bPushing = !GetClimbStickHeading(InputCmd).IsZero() && !bClimbStrikeCommitting;

	// A turn owns the capsule and the idle pins. Decide before the stride check, blend input or move can consume the push.
	const bool bNeedsTurn = bPushing && bCanMoveOnWall && ShouldBeginClimbTurnInPlace(ClimbUpRollDegrees);
	bClimbWaitingForTurn = ClimbTurnInPlace.bActive || bNeedsTurn;
	if (bClimbWaitingForTurn)
	{
		bCanMoveOnWall = false;
	}

	const bool bSettling = !bClimbWaitingForTurn && bPushing && OrientationSettings.ClimbUpSettleSpeed > 0.0f && !FMath::IsNearlyZero(Roll);
	if (bSettling)
	{
		const double Step = FMath::Min(FMath::Abs(Roll), FMath::DegreesToRadians(static_cast<double>(OrientationSettings.ClimbUpSettleSpeed)) * LastPreSimDeltaSeconds);
		const double Turn = -FMath::Sign(Roll) * Step;
		ClimbUp = FQuat(N, Turn).RotateVector(ClimbUp);
		Roll += Turn;
		ClimbUpRollDegrees = static_cast<float>(FMath::RadiansToDegrees(Roll));
		ClimbSurfaceMap.Rebase(ClimbSurfaceMap.Origin, N, ClimbUp);
	}
	ClimbUpGravityRollDegrees = static_cast<float>(FMath::RadiansToDegrees(RollFrom(GravityOnWall, ClimbUp)));

#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide) && World && (FMath::Abs(ClimbUpRollDegrees) > 0.5f || FMath::Abs(ClimbUpGravityRollDegrees) > 0.5f))
	{
		// From the frame's point: MAGENTA = the climber's up, GREY = gravity's up on the wall, CYAN = the mover's up while the climber
		// rides a fast spin as its world; the roll from the reference.
		const FVector From = ClimbFrameLocation + N * 4.0;
		DrawDebugDirectionalArrow(World, From, From + ClimbUp * 45.0, 6.0f, FColor::Magenta, false, -1.0f, 0, 1.5f);
		DrawDebugDirectionalArrow(World, From, From + GravityOnWall * 45.0, 6.0f, FColor::Silver, false, -1.0f, 0, 1.0f);
		if (bClimbUpOnMoverFrame)
		{
			DrawDebugDirectionalArrow(World, From, From + ReferenceOnWall * 45.0, 6.0f, FColor::Cyan, false, -1.0f, 0, 1.0f);
		}
		DrawDebugString(World, From + ClimbUp * 50.0, FString::Printf(TEXT("climber's up: roll %+.0f deg from %s%s%s"), ClimbUpRollDegrees,
			bClimbUpOnMoverFrame ? TEXT("the mover's up") : TEXT("gravity's"),
			bSettling ? TEXT(", settling") : ClimbTurnInPlace.bActive ? TEXT(", turning in place") : TEXT(""),
			IsClimbUpUpright() ? TEXT("") : TEXT(" (no corner turn / mantle up)")),
			nullptr, FColor::Magenta, 0.0f, false, 1.0f);
	}
#endif
}

void URogueCharacterMoverComponent::RefreshClimbSkinAnchors()
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbRideSkin);

	const USceneComponent* Updated = GetUpdatedComponent();
	if (Updated && (IsCornerTurning() || ForcedHang.bCornerRest || ForcedHang.bReturningToCorner))
	{
		// The turn's spots stay on the skin points they were taken at (AnchorCornerTurn); its limbs anchor at each new hold, as here.
		RefreshClimbLimbAnchors();
		DrawCornerTurnRide();
		return;
	}
	if (!Updated || (!IsClimbing() && !HasForcedHangCatch()))
	{
		return; // Mantles keep the lip. Get-up maintains its own floor contact in FollowGetUpSurface.
	}

	// THE BODY: the skin at the climb frame's point (the surface under the body; the strip's, the hands' and feet's, where there's
	// none), re-picked every tick. The motion is one point's between two reads, so moving on to the next point costs nothing.
	// A miss keeps the last point (still the skin, near the body); static ground rides nothing.
	if (bClimbFrameValid)
	{
		FRogueRideAnchor Point;
		bool bStatic = false;
		if (AnchorClimbPoint(ClimbFrameLocation, ClimbFrameNormal, Profile().Anchoring.ClimbBodyAnchorReach, Point, bStatic))
		{
			ClimbBodyAnchor.Ride = Point;
			ClimbBodyAnchor.bStatic = false;
		}
		else if (bStatic)
		{
			ClimbBodyAnchor = FClimbRideAnchor();
			ClimbBodyAnchor.bStatic = true;
		}
	}
	EnsureClimbTicksAfter(ClimbBodyAnchor.Ride);

	RefreshClimbLimbAnchors();

#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide) && World)
	{
		// MAGENTA = a point of a skin the climb rides (the body's: bigger, a line to the capsule, the skin's speed at the capsule
		// from this tick's carry); GREY = a hold on static ground.
		const FVector Center = Updated->GetComponentLocation();
		if (ClimbBodyAnchor.Ride.IsSet())
		{
			const FVector At = ClimbBodyAnchor.Ride.Frame.GetLocation();
			DrawDebugSphere(World, At, 5.0f, 8, FColor::Magenta, false, -1.0f, 0, 1.0f);
			DrawDebugLine(World, At, Center, FColor::Magenta, false, -1.0f, 0, 0.5f);
			DrawDebugString(World, At + ClimbFrameNormal * 12.0f, FString::Printf(TEXT("riding %s: %.0f cm/s%s"),
				*ClimbBodyAnchor.Ride.Describe(), ClimbCarryVelocity.Size(),
				ClimbBodyAnchor.Ride.IsMover() ? *FString::Printf(TEXT(", spin %.0f deg/s%s"), ClimbRideSpinSpeed, bClimbUpOnMoverFrame ? TEXT(" (its frame)") : TEXT("")) : TEXT("")),
				nullptr, FColor::Magenta, -1.0f, false, 1.0f);
		}
		else
		{
			DrawDebugString(World, Center, ClimbBodyAnchor.bStatic ? TEXT("climb ride: static ground") : TEXT("climb ride: no skin found"),
				nullptr, FColor::Silver, -1.0f, false, 1.0f);
		}
		for (const FClimbRideAnchor& Anchor : ClimbLimbAnchors)
		{
			if (Anchor.Ride.IsSet())
			{
				DrawDebugSphere(World, Anchor.Ride.Frame.GetLocation(), 3.0f, 6, FColor::Magenta, false, -1.0f, 0, 0.75f);
			}
			else if (Anchor.bStatic)
			{
				DrawDebugSphere(World, Anchor.AnchoredAt, 3.0f, 6, FColor::Silver, false, -1.0f, 0, 0.75f);
			}
		}
	}
#endif
}

void URogueCharacterMoverComponent::RefreshClimbLimbAnchors()
{
	// THE LIMBS: a limb rides its hold, anchored once when it takes a new one (a lock, a re-grip, the reach leash dragging it, the
	// dead hang's return): its last pin isn't the point carried since.
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		const FClimbLimbPin& Pin = GetLimbPin(Limb);
		FClimbRideAnchor& Anchor = ClimbLimbAnchors[Limb];
		if (!Pin.bHasLastPin)
		{
			Anchor = FClimbRideAnchor();
			continue;
		}
		if (Anchor.bTried && Anchor.AnchoredAt.Equals(Pin.LastPinLocation, 0.5))
		{
			continue;
		}
		Anchor = FClimbRideAnchor();
		Anchor.bTried = true;
		Anchor.AnchoredAt = Pin.LastPinLocation;
		// A new hold is placed on the map as it is now (the resolvers read it): it hasn't moved away from it yet.
		ClimbMapLimbDrift[Limb] = FVector::ZeroVector;
		ClimbMapLimbTurn[Limb] = FQuat::Identity;
		AnchorClimbPoint(Pin.LastPinLocation, Pin.LastPinNormal, Profile().Anchoring.ClimbLimbAnchorReach, Anchor.Ride, Anchor.bStatic);
		EnsureClimbTicksAfter(Anchor.Ride);
	}
}

void URogueCharacterMoverComponent::ResetClimbSkinAnchors()
{
	ForcedHang = {};
	ClimbBodyAnchor = FClimbRideAnchor();
	for (FClimbRideAnchor& Anchor : ClimbLimbAnchors)
	{
		Anchor = FClimbRideAnchor();
	}
	for (FClimbRideAnchor& Anchor : CornerTurnAnchors)
	{
		Anchor = FClimbRideAnchor();
	}
	ClimbCarryVelocity = FVector::ZeroVector;
	UpdateClimbRideIgnore(nullptr);
}

void URogueCharacterMoverComponent::UpdateClimbRideIgnore(UPrimitiveComponent* Ridden)
{
	UPrimitiveComponent* Capsule = Cast<UPrimitiveComponent>(GetUpdatedComponent());
	UPrimitiveComponent* Current = ClimbIgnoredRideComponent.Get();
	if (!Capsule || Current == Ridden)
	{
		return;
	}
	if (Current)
	{
		Capsule->IgnoreComponentWhenMoving(Current, false);
	}
	ClimbIgnoredRideComponent = Ridden;
	if (Ridden)
	{
		Capsule->IgnoreComponentWhenMoving(Ridden, true);
	}
}

bool URogueCharacterMoverComponent::AdvanceRideAnchor(FRogueRideAnchor& Anchor, FRogueRideMotion& OutMotion, const TCHAR* What)
{
	const auto& AnchoringSettings = Profile().Anchoring;
	if (!Anchor.IsSet() || !Anchor.Advance(OutMotion))
	{
		return false;
	}

	// THE TELEPORT GUARD: faster than any ride over this tick = a jump (a teleport, a snapped rotation), not a move.
	const float Dt = LastPreSimDeltaSeconds;
	if (Dt > 0.0f)
	{
		const double Moved = FVector::Dist(OutMotion.From, OutMotion.To);
		const double Turned = FMath::RadiansToDegrees(OutMotion.Rotation.GetAngle());
		if (Moved > static_cast<double>(AnchoringSettings.RideMaxSpeed) * Dt || Turned > static_cast<double>(AnchoringSettings.RideMaxTurnSpeed) * Dt)
		{
			if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
			{
				const USceneComponent* Ridden = Anchor.GetRiddenComponent();
				UE_LOG(LogTemp, Log, TEXT("[ClimbRide] %s: %s jumped %.0f cm / %.0f deg in %.3f s (past RideMaxSpeed / RideMaxTurnSpeed) - let go of it"),
					What, *GetNameSafe(Ridden ? Ridden->GetOwner() : nullptr), Moved, Turned, Dt);
			}
			Anchor.Reset();
			OutMotion = FRogueRideMotion();
			return false;
		}
	}
	return true;
}

bool URogueCharacterMoverComponent::AnchorClimbPoint(const FVector& Point, const FVector& Normal, double Reach,
	FRogueRideAnchor& OutAnchor, bool& bOutStatic) const
{
	OutAnchor.Reset();
	bOutStatic = false;
	const UWorld* World = GetWorld();
	const FVector Along = Normal.GetSafeNormal();
	if (!World || Along.IsZero() || Reach <= 0.0)
	{
		return false;
	}
	// The climb's own query (the physics world on the Climb channel and the creatures' skins, nearest wins), so the point rides
	// whatever the climb itself is on: a creature's skin, a rigid mover (FRogueRideAnchor::SetFromHit), or nothing (static).
	FHitResult Hit;
	if (!RogueSurfaceQuery::LineTraceSingle(World, Hit, Point + Along * Reach, Point - Along * Reach, CLIMB_CHANNEL, ClimbQueryParams))
	{
		return false;
	}
	if (OutAnchor.SetFromHit(Hit))
	{
		return true;
	}
	bOutStatic = true;
	return false;
}

void URogueCharacterMoverComponent::EnsureClimbTicksAfter(const FRogueRideAnchor& Anchor)
{
	// A skin: its climb surface (it ticks after its animated mesh). A rigid mover: whatever may set its transform - every ticking
	// component of its actor (a rotating or interp movement component, a timeline; its mesh doesn't tick, so waiting on it would do
	// nothing), its actor's own Tick (a Blueprint that turns itself), and its level's level Blueprint Tick (a level that turns it).
	// A Level Sequence, or another actor's Tick, can't be waited on this way: ridden a frame late.
	if (URogueClimbSurfaceComponent* Skin = Anchor.Surface.Get())
	{
		AddClimbTickPrerequisite(Skin);
	}
	else if (const USceneComponent* Mover = Anchor.Component.Get())
	{
		if (AActor* MoverActor = Mover->GetOwner())
		{
			TInlineComponentArray<UActorComponent*> Components(MoverActor);
			for (UActorComponent* Candidate : Components)
			{
				if (Candidate && Candidate != this && Candidate->PrimaryComponentTick.bCanEverTick)
				{
					AddClimbTickPrerequisite(Candidate);
				}
			}
			AddClimbTickPrerequisite(MoverActor);
			if (ULevel* Level = MoverActor->GetLevel())
			{
				AddClimbTickPrerequisite(Level->GetLevelScriptActor());
			}
		}
	}
}

void URogueCharacterMoverComponent::AddClimbTickPrerequisite(AActor* Actor)
{
	if (!Actor || Actor == GetOwner() || !Actor->PrimaryActorTick.bCanEverTick
		|| ClimbTickPrerequisiteActors.ContainsByPredicate([Actor](const TWeakObjectPtr<AActor>& Known) { return Known.Get() == Actor; }))
	{
		return;
	}
	ClimbTickPrerequisiteActors.Add(Actor);

	// An actor's own tick isn't a component's, so it goes straight onto the backend's SimulateMovement tick function. Nothing ridden
	// waits on the climber, so it makes no cycle.
	UMoverStandaloneLiaisonComponent* Liaison = Cast<UMoverStandaloneLiaisonComponent>(BackendLiaisonComp.GetObject());
	if (FTickFunction* SimulateMovement = Liaison ? Liaison->FindTickFunction(EMoverTickPhase::SimulateMovement) : nullptr)
	{
		SimulateMovement->AddPrerequisite(Actor, Actor->PrimaryActorTick);
	}
	else if (!bWarnedNoStandaloneLiaison)
	{
		bWarnedNoStandaloneLiaison = true;
		UE_LOG(LogTemp, Warning, TEXT("[ClimbRide] %s: no Mover Standalone backend - the climb can't be made to tick after %s, so it may ride a frame late."),
			*GetNameSafe(GetOwner()), *GetNameSafe(Actor));
	}
}

void URogueCharacterMoverComponent::AddClimbTickPrerequisite(UActorComponent* Component)
{
	if (!Component || ClimbTickPrerequisites.ContainsByPredicate([Component](const TWeakObjectPtr<UActorComponent>& Known)
		{
			return Known.Get() == Component;
		}))
	{
		return;
	}
	ClimbTickPrerequisites.Add(Component);

	// The SimulateMovement tick runs the pre-sim tick (the carry, then the probes) and the modes. Without this it may run before the
	// ridden thing moves this frame: the carry would read last frame's pose and the body trail it by a frame. A prerequisite added
	// now holds from the next frame. What's ridden never waits on the climber, so it makes no cycle.
	if (UMoverStandaloneLiaisonComponent* Liaison = Cast<UMoverStandaloneLiaisonComponent>(BackendLiaisonComp.GetObject()))
	{
		Liaison->AddTickDependency(Component, EMoverTickDependencyOrder::Before, EMoverTickPhase::SimulateMovement);
	}
	else if (!bWarnedNoStandaloneLiaison)
	{
		bWarnedNoStandaloneLiaison = true;
		UE_LOG(LogTemp, Warning, TEXT("[ClimbRide] %s: no Mover Standalone backend - the climb can't be made to tick after %s, so it may ride a frame late."),
			*GetNameSafe(GetOwner()), *GetNameSafe(Component->GetOwner()));
	}
}

void URogueCharacterMoverComponent::CheckForExternalMovement(const FMoverTickStartData& SimStartingData)
{
	const bool bCarried = bClimbCarriedThisTick;
	const FVector ExitVelocity = PendingClimbExitVelocity;
	bClimbCarriedThisTick = false;
	PendingClimbExitVelocity = FVector::ZeroVector;

	const FMoverDefaultSyncState* Start = SimStartingData.SyncState.SyncStateCollection.FindDataByType<FMoverDefaultSyncState>();
	const USceneComponent* Updated = GetUpdatedComponent();
	if ((bCarried || !ExitVelocity.IsZero()) && Start && Updated && !Start->GetMovementBase())
	{
		// As Mover's own bAcceptExternalMovement does (the starting state is what the modes read): the sim starts where the carry
		// put the capsule, with the climb's own velocity (relative to the skin) turned with it. A let-go adds the skin's velocity.
		FMoverDefaultSyncState* MutableStart = const_cast<FMoverDefaultSyncState*>(Start);
		FVector Location = MutableStart->GetLocation_WorldSpace();
		FRotator Rotation = MutableStart->GetOrientation_WorldSpace();
		FVector Velocity = MutableStart->GetVelocity_WorldSpace();
		if (bCarried)
		{
			Location = Updated->GetComponentLocation();
			Rotation = Updated->GetComponentRotation();
			Velocity = ClimbCarryRotation.RotateVector(Velocity);
		}
		MutableStart->SetTransforms_WorldSpace(Location, Rotation, Velocity + ExitVelocity, MutableStart->GetAngularVelocityDegrees_WorldSpace());
		if (bCarried)
		{
			return; // our own move, not an external one: nothing to warn about
		}
	}
	Super::CheckForExternalMovement(SimStartingData);
}

void URogueCharacterMoverComponent::AddClimbVisualEase(const FTransform& MeshLocal, const FVector& CameraWorld)
{
	if (Profile().Capsule.ClimbVisualEaseHalfLife <= 0.0f)
	{
		return; // off: the mesh and the camera jump with the capsule
	}
	// After what's still easing: the new jump is on top of it (a mesh relative transform M becomes M x MeshLocal).
	ClimbMeshEase = ClimbMeshEase * MeshLocal;
	ClimbMeshEase.NormalizeRotation();
	ClimbCameraEase += CameraWorld;
}

void URogueCharacterMoverComponent::FinishHangRebase()
{
	if (HangVisualBeforeRebase.IsSet())
	{
		// SampleClimbRide has read the previous world pose. New probes use the new capsule frame.
		HangVisualBeforeRebase.Reset();
		ApplyClimbVisualEase();
	}
}

void URogueCharacterMoverComponent::ApplyClimbVisualEase()
{
	if (USceneComponent* Visual = GetPrimaryVisualComponent())
	{
		const FTransform Base = GetBaseVisualComponentTransform();
		const FTransform Wanted = ClimbMeshEase.Equals(FTransform::Identity, 1.e-4) ? Base : Base * ClimbMeshEase;
		if (!Visual->GetRelativeTransform().Equals(Wanted, 1.e-4))
		{
			Visual->SetRelativeTransform(Wanted);
		}
	}
	USceneComponent* Boom = ClimbCameraBoom.Get();
	if (!Boom)
	{
		return;
	}
	const USceneComponent* Parent = Boom->GetAttachParent();
	FVector Offset = FVector::ZeroVector; // in the boom's parent's space
	const float Shift = bClimbCapsuleShiftPending ? PendingClimbCapsuleShift : ClimbCapsuleShift; // what the capsule carries now
	if (Profile().Capsule.bClimbCameraKeepsWalkingHeight && Parent && Parent == GetUpdatedComponent() && !FMath::IsNearlyZero(Shift))
	{
		const float ScaleZ = FMath::Max(FMath::Abs(static_cast<float>(Parent->GetComponentScale().Z)), UE_KINDA_SMALL_NUMBER);
		Offset.Z -= Shift / ScaleZ; // the walking body's centre, as if the capsule carried no offset
	}
	if (Parent && !ClimbCameraEase.IsNearlyZero(0.01))
	{
		Offset += Parent->GetComponentTransform().InverseTransformVector(ClimbCameraEase);
	}
	if (!Offset.IsNearlyZero(0.001))
	{
		Boom->SetRelativeLocation(ClimbCameraBoomBaseLocation + Offset);
		bClimbCameraBoomOffset = true;
	}
	else if (bClimbCameraBoomOffset)
	{
		Boom->SetRelativeLocation(ClimbCameraBoomBaseLocation);
		bClimbCameraBoomOffset = false;
	}
}

void URogueCharacterMoverComponent::HandlePostFinalize(const FMoverSyncState& SyncState, const FMoverAuxStateContext& AuxState)
{
	const auto& CapsuleSettings = Profile().Capsule;
	const UWorld* World = GetWorld();
	const USceneComponent* Updated = GetUpdatedComponent();
	if (!World || !Updated)
	{
		return;
	}

	// Ease out what's left (exponential decay by half-life: Holden's "spring-roll-call" damper, as the AnimBP's inertialization).
	const double Now = World->GetTimeSeconds();
	const double Dt = (ClimbVisualEaseLastTime >= 0.0) ? FMath::Clamp(Now - ClimbVisualEaseLastTime, 0.0, 0.1) : 0.0;
	ClimbVisualEaseLastTime = Now;
	if (CapsuleSettings.ClimbVisualEaseHalfLife <= 0.0f)
	{
		ClimbMeshEase = FTransform::Identity;
		ClimbCameraEase = FVector::ZeroVector;
	}
	else if (Dt > 0.0)
	{
		const double Keep = FMath::Pow(0.5, Dt / CapsuleSettings.ClimbVisualEaseHalfLife);
		ClimbMeshEase.SetTranslation(ClimbMeshEase.GetTranslation() * Keep);
		ClimbMeshEase.SetRotation(FQuat::Slerp(FQuat::Identity, ClimbMeshEase.GetRotation(), Keep).GetNormalized());
		ClimbCameraEase *= Keep;
	}
	if (ClimbMeshEase.GetTranslation().SizeSquared() < 1.e-4 && ClimbMeshEase.GetRotation().AngularDistance(FQuat::Identity) < 1.e-3)
	{
		ClimbMeshEase = FTransform::Identity;
	}
	if (ClimbCameraEase.SizeSquared() < 1.e-4)
	{
		ClimbCameraEase = FVector::ZeroVector;
	}
	// A traversal's motion warping reads the mesh's relative transform (the Mover warp adapter): nothing of the ease under it.
	if (IsMantling() || IsMantlingDown() || IsCornerTurning())
	{
		ClimbMeshEase = FTransform::Identity;
	}
	// The get-up's own: the mesh held where the climb had it, eased into its place with the montage's blend weight, not the half-life.
	else if (IsGettingUp())
	{
		ClimbMeshEase = GetGetUpMeshEase();
	}

	// THE ORIENTATION SNAP: on the grab the climb mode turns the capsule onto the wall's frame in one tick (up to the lean
	// limit on a slab or an overhang, the yaw the grab's facing tolerance allows); letting go, the air / walking mode stands
	// it upright in one tick. The mesh keeps its world rotation round the capsule's centre and eases into the new one; the
	// camera boom's origin keeps its world spot. Only these two switches: the climb turns smoothly otherwise, and the
	// traversals (mantle, corner turn) blend their own rotation.
	const FQuat Rotation = Updated->GetComponentQuat();
	const bool bSustained = IsClimbing();
	const bool bInClimb = IsInClimbState();
	if (bClimbEaseHasLast)
	{
		const bool bGrab = bSustained && !bClimbEaseLastInClimbState;
		const bool bLetGo = bClimbEaseLastSustained && !bInClimb;
		if ((bGrab || bLetGo) && !Rotation.Equals(ClimbEaseLastCapsuleQuat, 1.e-4))
		{
			// Suspension was already upright in world space. Restoring the roof-aligned
			// capsule rotation here would undo the hand swap on the mesh for a few frames.
			const FQuat TurnBack = bLetGo && bClimbEaseLastSuspended ? FQuat::Identity : Rotation.Inverse() * ClimbEaseLastCapsuleQuat;
			// The boom's origin before the ease: its authored place, at the walking body's centre if it keeps that height.
			FVector BoomLocal = ClimbCameraBoomBaseLocation;
			if (CapsuleSettings.bClimbCameraKeepsWalkingHeight)
			{
				BoomLocal.Z -= bClimbCapsuleShiftPending ? PendingClimbCapsuleShift : ClimbCapsuleShift;
			}
			AddClimbVisualEase(FTransform(TurnBack), ClimbEaseLastCapsuleQuat.RotateVector(BoomLocal) - Rotation.RotateVector(BoomLocal));
		}
	}
	ClimbEaseLastCapsuleQuat = Rotation;
	bClimbEaseLastSustained = bSustained;
	bClimbEaseLastSuspended = bSustained && IsHangControllingMove() && bDeadHangSuspended;
	bClimbEaseLastInClimbState = bInClimb;
	bClimbEaseHasLast = true;

	ApplyClimbVisualEase();
	// Hand targets were evaluated before the swept pull. Re-express them in the final mesh frame
	// or even a firmly planted palm will skate by one tick's capsule travel during the pull.
	if (bSustained && IsHangControllingMove() && CacheOwnerCharacter && CacheOwnerCharacter->GetMesh())
	{
		PublishHangPose(CacheOwnerCharacter->GetMesh()->GetComponentTransform());
		if (HangVisualBeforeRebase.IsSet())
		{
			// This tick's rig is already evaluating the previous drive. Keep its mesh in
			// that frame for display, with the new drive published for the next evaluation.
			CacheOwnerCharacter->GetMesh()->SetWorldTransform(HangVisualBeforeRebase.GetValue());
		}
	}
}

float URogueCharacterMoverComponent::GetClimbCapsuleOffset() const
{
	float WalkRadius = 0.0f;
	float WalkHalfHeight = 0.0f;
	GetWalkingCapsuleSize(WalkRadius, WalkHalfHeight);
	float ClimbRadius = 0.0f;
	float ClimbHalfHeight = 0.0f;
	GetClimbCapsuleSize(ClimbRadius, ClimbHalfHeight);
	// Inside the walking capsule's span, the climb capsule (no wider) lies inside the walking one: taking it never collides.
	const float Room = FMath::Max(WalkHalfHeight - ClimbHalfHeight, 0.0f);
	return FMath::Clamp(Profile().Capsule.ClimbCapsuleVerticalOffset, -Room, Room);
}

bool URogueCharacterMoverComponent::DoesClimbCapsuleFit(const FVector& Center, const FVector& FaceNormal) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	float CapR = 0.0f;
	float CapHH = 0.0f;
	GetClimbCapsuleSize(CapR, CapHH);
	// Facing into the face, up along the climber's own up there - the climb's own orientation rule (the climb mode's).
	const FVector N = FaceNormal.GetSafeNormal();
	const FVector FaceUp = GetClimbWallUp(N);
	const FQuat Rotation = FRotationMatrix::MakeFromZX(FaceUp, -N).ToQuat();
	// Shrunk by the shared skin: resting one radius off a face, or a hair's penetration the move resolves, still fits.
	const float Skin = FMath::Max(Profile().Capsule.ClimbFitSkin, 0.0f);
	const float Radius = FMath::Max(CapR - Skin, 1.0f);
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius, FMath::Max(CapHH - Skin, Radius));
	return !RogueSurfaceQuery::OverlapAnyTest(World, Center, Rotation, CLIMB_CHANNEL, Shape, ClimbQueryParams);
}

FVector URogueCharacterMoverComponent::GetClimbSampleUpBias(const FVector& PlaneNormal) const
{
	// Project world-up onto the wall plane so the climb sampling shift follows the wall's up-slope. On a vertical
	// wall this equals world up; on a back-tilted wall it gains the forward component that keeps the sweep/grid on
	// the receding surface (a pure world-up shift would miss it and drop the climb). The climber's own up (GetClimbWallUp), so the
	// shift stays toward the head when a moving skin rolled the climber.
	return GetClimbWallUp(PlaneNormal) * Profile().Detection.OnClimbAdditionalOffset;
}

void URogueCharacterMoverComponent::RefreshClimbDistanceSpeed()
{
	const auto& FootIKSettings = Profile().FootIK;
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	// Only the sustained climb consumes this; reset otherwise so the next climb seeds cleanly.
	if (!IsClimbing())
	{
		bClimbDistanceSpeedValid = false;
		bHasClimbDistancePrev = false;
		bHasClimbMovePhasePrev = false;
		ClimbDistanceStride = 0.0f;
		ClimbAlongWallSpeedThisTick = 0.0f;
		return;
	}

	// The input gate (both paths): the clips drive the body only while the player commands a stride (or a struck strike is
	// finishing - the commit latch keeps the push up). Idle -> invalid, so the climb mode's solver brakes the body to a stop.
	const bool bCommanding = GetClimbMoveSpeedFraction() > FootIKSettings.FootPlantIdleInputDeadzone;

	// SPEED BLENDING - the move clips carry ClimbMoveWeight. The pose blends the clips, so the body blends their SPEEDS: each
	// clip's own ClimbDistance advance between last tick's and this tick's move phase, weighted as the pose weights it:
	//     advance = presence x sum( w_i x (D_i(p x L_i) - D_i(p_prev x L_i)) ) / sum(w_i)        (move clips only)
	// presence = the blended ClimbMoveWeight = how much of the pose is move clips (the centre idle and the idle state carry
	// none); w_i = the blendspace's weights for the input it's fed (GetClimbBlendInput - stateless with its own smoothing off);
	// p = the clean move phase (all samples share one normalized time). Root-motion style: a weight changing never adds or
	// removes distance - differencing the BLENDED curve did (d(wD)/dt = wD' + Dw': a re-press surged, a turn hitched).
	float Presence = 0.0f;
	if (BracedClimbingSettings.ClimbBlendSpace && GetStanceCurveValue(BracedClimbingSettings.ClimbMoveWeightCurveName, Presence))
	{
		bHasClimbDistancePrev = false; // the legacy read isn't in use
		float Phase = 0.0f;
		if (Presence <= 0.02f || !GetClimbMovePhase(Phase))
		{
			// No move clip in the pose (the idle state) - nothing moves the body; re-seed when the move pose returns.
			bHasClimbMovePhasePrev = false;
			ClimbAlongWallSpeedThisTick = 0.0f;
			bClimbDistanceSpeedValid = false;
			return;
		}
		if (!bHasClimbMovePhasePrev)
		{
			ClimbMovePhasePrev = Phase;
			bHasClimbMovePhasePrev = true;
			ClimbAlongWallSpeedThisTick = 0.0f;
			bClimbDistanceSpeedValid = bCommanding;
			return;
		}

		// The phase step: forward, or across the loop seam (a drop of more than half a cycle in one tick). A small backward
		// step (blend noise) is no advance.
		const float From = ClimbMovePhasePrev;
		float To = Phase;
		ClimbMovePhasePrev = Phase;
		bool bWrapped = false;
		if (To < From)
		{
			if (From - To > 0.5f)
			{
				bWrapped = true;
			}
			else
			{
				To = From;
			}
		}

		double AdvanceSum = 0.0;
		double WeightSum = 0.0;
		TArray<FBlendSampleData> Samples;
		if (BracedClimbingSettings.ClimbBlendSpace->GetSamplesFromBlendInput(FVector(ClimbBlendInput.Y, ClimbBlendInput.X, 0.0), Samples,
			ClimbBlendInputTriangulationCache, /*bCombineAnimations*/ true))
		{
			for (const FBlendSampleData& Sample : Samples)
			{
				const UAnimSequence* Clip = Sample.Animation;
				const double Weight = Sample.GetClampedWeight();
				if (!Clip || Weight <= UE_KINDA_SMALL_NUMBER || !Clip->HasCurveData(BracedClimbingSettings.ClimbDistanceCurveName, /*bForceUseRawData*/ false))
				{
					continue; // the centre idle (no ClimbDistance) moves nothing
				}
				const double Length = Clip->GetPlayLength();
				auto D = [&](double Time) { return static_cast<double>(EvaluateClipCurve(*Clip, BracedClimbingSettings.ClimbDistanceCurveName, Time)); };
				const double Advance = bWrapped
					? (D(Length) - D(From * Length)) + (D(To * Length) - D(0.0))
					: D(To * Length) - D(From * Length);
				AdvanceSum += Weight * FMath::Max(0.0, Advance);
				WeightSum += Weight;
			}
		}
		const double Advance = (WeightSum > UE_KINDA_SMALL_NUMBER) ? Presence * AdvanceSum / WeightSum : 0.0;

		ClimbAlongWallSpeedThisTick = (bCommanding && LastPreSimDeltaSeconds > 0.0f)
			? static_cast<float>(Advance / LastPreSimDeltaSeconds) : 0.0f;
		bClimbDistanceSpeedValid = bCommanding;
		return;
	}
	bHasClimbMovePhasePrev = false;

	// LEGACY (no ClimbMoveWeight on the clips): the blended ClimbDistance (cumulative along-wall travel) at the current anim
	// position, differenced across ticks. Absent -> invalid (solver speed).
	float DistNow = 0.0f;
	if (!GetStanceCurveValue(BracedClimbingSettings.ClimbDistanceCurveName, DistNow))
	{
		bClimbDistanceSpeedValid = false;
		bHasClimbDistancePrev = false;
		return;
	}

	if (!bHasClimbDistancePrev)
	{
		// First climbing tick (or just-authored): seed, no movement attributed this tick.
		ClimbDistancePrev = DistNow;
		ClimbDistanceStride = DistNow;
		ClimbAlongWallSpeedThisTick = 0.0f;
		bHasClimbDistancePrev = true;
		bClimbDistanceSpeedValid = true;
		return;
	}

	// Update the running loop stride first (running max of the curve) so the wrap test below has the true stride.
	ClimbDistanceStride = FMath::Max(ClimbDistanceStride, DistNow);

	// Per-tick advance along the wall. Two kinds of decrease can happen and they are NOT the same:
	//   1. A real LOOP-SEAM wrap: the curve jumps ~a full stride down in ONE tick (stride -> 0). True advance = delta + stride.
	//   2. A GRADUAL decrease from BLENDING: when the move clip crossfades out to idle (or across diagonal clips at different
	//      phases), the blended ClimbDistance eases DOWN over the fade. The old "any negative = wrap" rule turned each small
	//      dip into a near-full-stride phantom advance EVERY tick of the blend-out -> the body shot forward a long way after
	//      release (not a few-dt creep - strides' worth). So only compensate a LARGE drop as a wrap; a gradual dip = no advance.
	float DeltaDist = DistNow - ClimbDistancePrev;
	if (DeltaDist < -0.5f * ClimbDistanceStride)
	{
		DeltaDist += ClimbDistanceStride; // genuine seam wrap
	}
	DeltaDist = FMath::Max(0.0f, DeltaDist); // a blend-induced dip (or noise) contributes no forward travel

	ClimbDistancePrev = DistNow; // track every tick (even when gated below) so resuming from idle doesn't spike the delta

	// Gate on LIVE INPUT. Even with the wrap fix, the curve keeps GENUINELY advancing while the move clip plays out its
	// blend after the key is released - driving the body from it then glides it forward with no input. Let the curve drive
	// the body only while the player is actively commanding a stride; when idle, report invalid so the climb mode's solver
	// deceleration brakes the body to a stop (the release feel from before the distance swap). Same idle threshold the limb
	// IK uses, so the body stops exactly as the limbs go idle.
	if (GetClimbMoveSpeedFraction() <= FootIKSettings.FootPlantIdleInputDeadzone)
	{
		ClimbAlongWallSpeedThisTick = 0.0f;
		bClimbDistanceSpeedValid = false;
		return;
	}

	ClimbAlongWallSpeedThisTick = (LastPreSimDeltaSeconds > 0.0f) ? FMath::Max(0.0f, DeltaDist) / LastPreSimDeltaSeconds : 0.0f;
	bClimbDistanceSpeedValid = true;
}

FVector URogueCharacterMoverComponent::ResolveClimbMoveInput(const FVector& RawInput)
{
	// A held W changes meaning between the two faces. Require a release or a
	// direction change before accepting it again, including a press during the transfer.
	if (HangTransfer.Active() || !HangConsumedInput.IsZero())
	{
		const FVector Push = RawInput.Size() > Profile().FootIK.FootPlantIdleInputDeadzone
			? RawInput.GetSafeNormal() : FVector::ZeroVector;
		if (HangTransfer.Active() || (Push | HangConsumedInput) > 0.92)
		{
			// Once control returns, compare with the direction at release. Updating
			// it every tick would swallow a gradual rotation of an analog stick.
			if (HangTransfer.Active())
			{
				HangConsumedInput = Push;
			}
			ClimbLastMoveInput = FVector::ZeroVector;
			bClimbStrikeCommitting = false;
			ClimbPendingDirection = INDEX_NONE;
			return FVector::ZeroVector;
		}
		HangConsumedInput = FVector::ZeroVector;
	}
	if (ForcedHang.bWaitForGroundRelease)
	{
		ForcedHang.bWaitForGroundRelease = bLyingOnGround && !RawInput.IsNearlyZero();
		if (ForcedHang.bWaitForGroundRelease)
		{
			return FVector::ZeroVector;
		}
	}
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	// The suspended sequencer finishes its own step. Clear the clip's strike latch on entry so
	// a release cannot replay a stale direction after a hang, a corner turn or a re-entry.
	if (!IsClimbing() || IsHangControllingMove())
	{
		ClimbLastMoveInput = FVector::ZeroVector;
		bClimbStrikeCommitting = false;
		ClimbPendingDirection = INDEX_NONE;
		// Keep the suspended ceiling's heading available for surface-map coverage.
		// A forced catch still prevents the hand sequencer from taking a step.
		return ForcedHang.Wall.bForced ? FVector::ZeroVector : RawInput;
	}

	const bool bDebugLog = RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove);
	const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

	// Commanding a stride: pass it through and remember it - unless it turns to ANOTHER of the 8 directions, which only counts
	// once held ClimbDirectionSettleSeconds; until then the last settled input goes on. Releasing two keys on different frames
	// (up-right -> up -> nothing) is the case: the one-or-two-frame "up" would switch the limbs' destination clip and be
	// replayed by the strike commit. A press from idle (nothing settled) and staying in the same direction pass at once.
	if (FVector2D(RawInput.X, RawInput.Y).Size() > Profile().FootIK.FootPlantIdleInputDeadzone)
	{
		bClimbStrikeCommitting = false;
		const int32 Direction = ClimbDirection8(RawInput);
		const bool bHasSettled = !ClimbLastMoveInput.IsNearlyZero();
		if (!bHasSettled || Direction == ClimbDirection8(ClimbLastMoveInput) || BracedClimbingSettings.ClimbDirectionSettleSeconds <= 0.0f)
		{
			if (ClimbPendingDirection != INDEX_NONE && bDebugLog)
			{
				UE_LOG(LogTemp, Log, TEXT("[ClimbInput] ignored a %.0f ms turn to direction %d (back to the settled one)"),
					(Now - ClimbPendingDirectionSinceSeconds) * 1000.0, ClimbPendingDirection);
			}
			ClimbPendingDirection = INDEX_NONE;
			ClimbLastMoveInput = RawInput;
			return RawInput;
		}

		if (Direction != ClimbPendingDirection)
		{
			ClimbPendingDirection = Direction;
			ClimbPendingDirectionSinceSeconds = Now;
		}
		if (Now - ClimbPendingDirectionSinceSeconds >= BracedClimbingSettings.ClimbDirectionSettleSeconds)
		{
			ClimbPendingDirection = INDEX_NONE;
			ClimbLastMoveInput = RawInput;
			return RawInput;
		}
		return ClimbLastMoveInput; // still settling: the last settled input goes on
	}

	// Released: a turn still settling never happened (that was the blip of keys coming up on different frames).
	if (ClimbPendingDirection != INDEX_NONE)
	{
		if (bDebugLog)
		{
			UE_LOG(LogTemp, Log, TEXT("[ClimbInput] ignored a %.0f ms turn to direction %d before the release"),
				(Now - ClimbPendingDirectionSinceSeconds) * 1000.0, ClimbPendingDirection);
		}
		ClimbPendingDirection = INDEX_NONE;
	}

	// While the strike in progress is past its commit marker, keep feeding the last settled stride - the clip, the body
	// (ClimbDistance) and the limb IK all carry on exactly as if the stick were still held - until the clip crosses that
	// strike's end marker. Then drop the latch for good (until the next press), so an idle phase can't re-trigger a commit.
	// The first evaluation after a release logs its decision (debug cvar), so marker placement can be checked per release.
	const bool bWasCommitting = bClimbStrikeCommitting;
	bClimbStrikeCommitting = BracedClimbingSettings.bCommitClimbStrikes && !bClimbWaitingForTurn && !ClimbLastMoveInput.IsNearlyZero()
		&& IsPastClimbStrikeCommit(/*bLogDecision*/ bDebugLog && !bWasCommitting);
	if (!bClimbStrikeCommitting)
	{
		ClimbLastMoveInput = FVector::ZeroVector;
	}

	if (bWasCommitting && !bClimbStrikeCommitting && bDebugLog)
	{
		UE_LOG(LogTemp, Log, TEXT("[ClimbStrike] reached the strike end - releasing to idle"));
	}

	return bClimbStrikeCommitting ? ClimbLastMoveInput : RawInput;
}

bool URogueCharacterMoverComponent::IsPastClimbStrikeCommit(bool bLogDecision)
{
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	// Where the dominant clip is: its live (blended) ClimbPhase. While committing there is no crossfade, so it's exact.
	float DominantWeight = 0.0f;
	const UAnimSequence* Clip = GetDominantClimbClip(DominantWeight);
	float Phase01 = 0.0f;
	if (!Clip || !GetClimbMovePhase(Phase01))
	{
		if (bLogDecision)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ClimbStrike] released - no dominant climb clip or no '%s' curve, can't commit"), *BracedClimbingSettings.ClimbPhaseCurveName.ToString());
		}
		return false;
	}
	const float PhaseTime = Phase01 * Clip->GetPlayLength();

	// The most recent strike marker at/before the playhead decides: a commit marker = the strike in progress is committed,
	// an end marker = it isn't (still reaching, or already finished). The clip loops, so before its first marker the most
	// recent one is the previous lap's LAST marker. Markers may be authored as SYNC markers (which also phase-align the
	// blendspace's samples) or as plain NOTIFIES of the same names - both are read.
	bool bHasRecent = false, bRecentIsCommit = false;
	float RecentTime = -1.0f;
	bool bHasAny = false, bLastIsCommit = false, bHasEnd = false;
	float LastTime = -1.0f;
	auto Consider = [&](FName Name, float Time)
	{
		const bool bCommit = Name == BracedClimbingSettings.ClimbStrikeCommitMarkerName;
		if (!bCommit && Name != BracedClimbingSettings.ClimbStrikeEndMarkerName)
		{
			return;
		}
		bHasEnd |= !bCommit;
		if (Time <= PhaseTime && Time > RecentTime)
		{
			bHasRecent = true;
			RecentTime = Time;
			bRecentIsCommit = bCommit;
		}
		if (Time > LastTime)
		{
			bHasAny = true;
			LastTime = Time;
			bLastIsCommit = bCommit;
		}
	};
	for (const FAnimSyncMarker& Marker : Clip->AuthoredSyncMarkers)
	{
		Consider(Marker.MarkerName, Marker.Time);
	}
	for (const FAnimNotifyEvent& Notify : Clip->Notifies)
	{
		Consider(Notify.NotifyName, Notify.GetTriggerTime());
	}
	// A commit with NO end marker anywhere in the clip would read as committed forever (the latch never lets go and the climb
	// runs on by itself) - an authoring slip, so it never commits instead.
	const bool bCommitted = bHasEnd && (bHasRecent ? bRecentIsCommit : (bHasAny && bLastIsCommit));

	if (bLogDecision)
	{
		if (!bHasAny)
		{
			// Normal for an untagged clip - only the authored Commit->End segments auto-forward.
			UE_LOG(LogTemp, Log, TEXT("[ClimbStrike] released on '%s' at %.2fs - no strike markers, going idle"),
				*Clip->GetName(), PhaseTime);
		}
		else if (!bHasEnd)
		{
			UE_LOG(LogTemp, Warning, TEXT("[ClimbStrike] '%s' has '%s' but no '%s' marker - ignoring its commits (they'd never end)"),
				*Clip->GetName(), *BracedClimbingSettings.ClimbStrikeCommitMarkerName.ToString(), *BracedClimbingSettings.ClimbStrikeEndMarkerName.ToString());
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("[ClimbStrike] released on '%s' at %.2fs - %s"), *Clip->GetName(), PhaseTime,
				bCommitted ? TEXT("past the commit marker, finishing the strike") : TEXT("before the commit marker, going idle"));
		}
	}
	return bCommitted;
}

void URogueCharacterMoverComponent::RefreshFootProbes()
{
	const auto& FootIKSettings = Profile().FootIK;
	// Corner turn (a climb -> climb traversal): FREEZE the per-foot results and the gross hang as they were when the turn
	// began, so IsLowerBodyHanging() / the foot flags stay true to the climb through the turn instead of reading "braced".
	// The probes can't run meaningfully mid-turn anyway (they sweep toward one plane while the body straddles two, from
	// foot bones the clip is swinging); they resume on the first Climbing tick after the hand-off.
	// A mantle up freezes them the same way, so the climb pose crossfading out under the montage keeps its legs as they were
	// (a hanging leg doesn't swing back in during the blend-in); the walk that follows clears them.
	if (IsCornerTurning() || IsMantling() || IsGettingUp() || (IsMantlingDown() && HasForcedHangCatch()))
	{
		return;
	}

	// Carry each foot's previous result across the reset: the hanging bool feeds the release hysteresis in ProbeFoot, and
	// the full previous result lets the hang-flip debounce (below) restore it when a flip is suppressed.
	const FClimbFootProbeResult PrevLeftFootProbe = LeftFootProbe;
	const FClimbFootProbeResult PrevRightFootProbe = RightFootProbe;
	const bool bLeftWasHanging = PrevLeftFootProbe.bHanging;
	const bool bRightWasHanging = PrevRightFootProbe.bHanging;

	// Reset each tick; only meaningful while climbing against a known plane (the probe sweeps toward it).
	LeftFootProbe = FClimbFootProbeResult();
	RightFootProbe = FClimbFootProbeResult();

	if (!IsClimbing() || ClimbDominantSurfaceNormalCache.IsNearlyZero())
	{
		bLowerBodyHanging = false;
		return;
	}

	// At idle the probe starts where the idle clip puts the foot, not at the animated foot (GetFootProbeOrigin). That is what
	// keeps the idle decision stable: the animated foot's pose depends on the very decision it drives (the AnimBP's leg-hang
	// layers), and on climb entry it is still mid-blend toward the brace pose. The old idle latch (a hanging foot may not
	// re-plant at idle) papered over that loop, but it also froze an entry miss into a dead hang. Moving keeps the live foot.
	const bool bIdle = GetClimbMoveSpeedFraction() <= FootIKSettings.FootPlantIdleInputDeadzone;
	// Reuse the braced probes once the ride is quiet and the pelvis has swung back.
	if (HangTransfer.Active())
	{
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const auto& Grip = HangTransfer.Wall[Side];
			auto& Foot = Side == 0 ? LeftFootProbe : RightFootProbe;
			Foot.bHasTarget = Grip.bFound && HangTransfer.Feet[Side] > 0.f;
			Foot.bHanging = !Foot.bHasTarget;
			Foot.TargetLocation = Grip.Location;
			Foot.TargetNormal = Grip.Normal;
		}
		bLowerBodyHanging = LeftFootProbe.bHanging && RightFootProbe.bHanging;
		LeftFootHangUnlockSimTimeMs = RightFootHangUnlockSimTimeMs = LastPreSimTimeMs;
		return;
	}
	if (bHangControlsMove || (ForcedHang.Wall.bForced && ForcedHang.Destination == EHangReturn::None))
	{
		LeftFootProbe.bHanging = RightFootProbe.bHanging = bLowerBodyHanging = true;
		// Recheck both feet immediately on exit, using the braced probe origins.
		LeftFootHangUnlockSimTimeMs = RightFootHangUnlockSimTimeMs = LastPreSimTimeMs;
		return;
	}
	if (ForcedHang.Destination == EHangReturn::Corner)
	{
		// The two feet may lie on opposite faces. Use the turn's rest plants instead of a flat wall probe.
		LeftFootProbe.bHanging = ForcedHang.bCornerFootHanging[RogueClimbLimb::LeftFoot];
		RightFootProbe.bHanging = ForcedHang.bCornerFootHanging[RogueClimbLimb::RightFoot];
		bLowerBodyHanging = LeftFootProbe.bHanging && RightFootProbe.bHanging;
		UpdateForcedHangRecovery(bLeftWasHanging, bRightWasHanging);
		return;
	}
	const bool bProbeBrace = bIdle || bDeadHangSuspended;
	LeftFootProbe = ProbeFoot(GetFootProbeOrigin(RogueClimbLimb::LeftFoot, bProbeBrace), bLeftWasHanging);
	RightFootProbe = ProbeFoot(GetFootProbeOrigin(RogueClimbLimb::RightFoot, bProbeBrace), bRightWasHanging);
	if (ForcedHang.Wall.bForced)
	{
		// A single foothold is enough for the normal per-foot brace. Keep the hands
		// planted until the suspension blend has finished.
		bLowerBodyHanging = LeftFootProbe.bHanging && RightFootProbe.bHanging;
		UpdateForcedHangRecovery(bLeftWasHanging, bRightWasHanging);
		LeftFootHangUnlockSimTimeMs = RightFootHangUnlockSimTimeMs = LastPreSimTimeMs;
		return;
	}

	// Temporal debounce (FootHangCooldownSeconds): once a foot's plant<->hang state flips, hold it for the cooldown before
	// it may flip again, so the state can't switch too frequently at a ledge edge. Restore the WHOLE previous result (not
	// just the bool) when suppressed, so bHanging and the foothold target stay consistent - the pin layer then reads one
	// stable decision. (A time rule, separate from the idle probe origin above.)
	if (FootIKSettings.FootHangCooldownSeconds > 0.0f)
	{
		if (LeftFootProbe.bHanging != bLeftWasHanging)
		{
			if (LastPreSimTimeMs < LeftFootHangUnlockSimTimeMs) { LeftFootProbe = PrevLeftFootProbe; }
			else { LeftFootHangUnlockSimTimeMs = LastPreSimTimeMs + FootIKSettings.FootHangCooldownSeconds * 1000.0; }
		}
		if (RightFootProbe.bHanging != bRightWasHanging)
		{
			if (LastPreSimTimeMs < RightFootHangUnlockSimTimeMs) { RightFootProbe = PrevRightFootProbe; }
			else { RightFootHangUnlockSimTimeMs = LastPreSimTimeMs + FootIKSettings.FootHangCooldownSeconds * 1000.0; }
		}
	}

	// Gross lower-body hang (drives the dead-hang UPPER body) only when BOTH feet lack a foothold. A single foot over a
	// void stays braced and is resolved per-foot (tuck / IK) - this is the OR->both flip enabled by the per-foot probes.
	bLowerBodyHanging = bCanClimb && LeftFootProbe.bHanging && RightFootProbe.bHanging;
}

bool URogueCharacterMoverComponent::IsFootHanging(int32 Limb) const
{
	switch (Limb)
	{
	case RogueClimbLimb::LeftFoot:  return LeftFootProbe.bHanging;
	case RogueClimbLimb::RightFoot: return RightFootProbe.bHanging;
	default:                        return false;
	}
}

FVector URogueCharacterMoverComponent::GetFootProbeOrigin(int32 Limb, bool bIdle) const
{
	const auto& LimbSetupSettings = Profile().LimbSetup;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	if (!Mesh)
	{
		const USceneComponent* Updated = GetUpdatedComponent();
		return Updated ? Updated->GetComponentLocation() : FVector::ZeroVector;
	}

	const bool bLeft = (Limb == RogueClimbLimb::LeftFoot);
	if (bIdle)
	{
		// The idle clip's baked landing for this foot (component space, at the contact bone the baker sampled), placed by the
		// mesh's CURRENT transform - recomputed every tick, nothing cached in world space, so it rides the capsule (and any
		// base it stands on). The idle clip holds each foot for the whole loop: one plant, its first.
		const FRogueClimbLimbContact* Contact = GetLimbContact(Profile().BracedClimbing.ClimbIdleClip, bLeft ? LimbSetupSettings.LeftFootStanceCurveName : LimbSetupSettings.RightFootStanceCurveName);
		if (Contact && Contact->Plants.Num() > 0)
		{
			return Mesh->GetComponentTransform().TransformPosition(Contact->Plants[0].Landing.GetLocation());
		}
	}
	return Mesh->GetSocketLocation(bLeft ? LimbSetupSettings.LeftFootSocketName : LimbSetupSettings.RightFootSocketName);
}

FClimbFootProbeResult URogueCharacterMoverComponent::ProbeFoot(const FVector& FootLoc, bool bWasHanging) const
{
	const auto& FootIKSettings = Profile().FootIK;
	// Dynamic per-foot probe: sphere-sweep from the foot (GetFootProbeOrigin: the animated foot while moving, the idle clip's
	// foot at idle) toward the dominant climb plane to find a reachable climbable foothold. Independent of the grid's leg
	// rows (the grid only supplies the plane). Following the live foot while moving lets the plant/hang decision - and
	// later the IK snap - happen during motion.
	FClimbFootProbeResult Result;
	Result.bHanging = true;   // assume no foothold until one is found within reach

	if (!GetWorld())
	{
		return Result;
	}

	const FVector WallNormal = ClimbDominantSurfaceNormalCache; // points out of the wall

	// Release hysteresis: a foot that was already PLANTED searches wider (radius + reach) so a clearly-gone foothold is
	// needed to switch to hanging; a hanging foot uses the base extents to acquire. Stops the flicker at ledge edges.
	const float Hysteresis = bWasHanging ? 0.0f : FootIKSettings.FootProbeReleaseHysteresis;
	const float Radius = FootIKSettings.FootProbeRadius + Hysteresis;
	const float Reach = FootIKSettings.FootProbeReach + Hysteresis;

	// Start OFF the wall (in free space in front of the face) and sweep back toward it, so the search always begins
	// outside the surface no matter how the foot is posed. Reachable = a climbable hit within Reach.
	const FVector Origin = FootLoc + WallNormal * FootIKSettings.FootProbeBackoff;
	const FVector End = Origin - WallNormal * (FootIKSettings.FootProbeBackoff + Reach);

	const FCollisionShape Sphere = FCollisionShape::MakeSphere(Radius);
	FHitResult Hit;
	const bool bHit = RogueSurfaceQuery::SweepSingle(GetWorld(), Hit, Origin, End, FQuat::Identity, CLIMB_CHANNEL, Sphere, ClimbQueryParams);

	if (bHit && !Hit.bStartPenetrating)
	{
		// A foothold: a touchable surface roughly on the same face as the climb frame (rejects a
		// perpendicular inner-corner wall that happens to be within reach, and a floor below).
		const bool bSameFace = FVector::DotProduct(Hit.ImpactNormal, WallNormal) > 0.3f;
		if (bSameFace && IsTouchableSurface(Hit.ImpactNormal))
		{
			Result.bHanging = false;
			Result.bHasTarget = true;
			Result.TargetLocation = Hit.ImpactPoint;
			Result.TargetNormal = Hit.ImpactNormal;
		}
	}

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
	{
		const FColor C = Result.bHanging ? FColor::Red : FColor::Green;
		const FVector Marker = Result.bHasTarget ? Result.TargetLocation : End;
		DrawDebugLine(GetWorld(), Origin, Marker, C, false, -1.0f, 0, 0.5f);
		DrawDebugSphere(GetWorld(), Marker, Radius, 12, C, false, -1.0f, 0, 0.5f);
	}
#endif

	return Result;
}

FClimbHandGrip URogueCharacterMoverComponent::ProbeContactToward(const FVector& FromLoc, const FVector& Normal,
	const FVector& PlanePoint, float Radius, float Reach, float Backoff) const
{
	// Default (no hit) to FromLoc projected onto the (Normal, PlanePoint) plane rather than a zero vector, so Location is
	// always a sensible nearby point - a consumer that blends on bFound never sees a world-origin target mid-blend.
	FClimbHandGrip Grip;
	Grip.Location = FromLoc - Normal * FVector::DotProduct(FromLoc - PlanePoint, Normal);
	Grip.Normal = Normal;
	if (!GetWorld())
	{
		return Grip;
	}

	// Start OFF the face and sweep toward it (origin in free space). A climbable, same-face hit within reach = contact.
	const FVector Origin = FromLoc + Normal * Backoff;
	const FVector End = Origin - Normal * (Backoff + Reach);

	const FCollisionShape Sphere = FCollisionShape::MakeSphere(Radius);
	FHitResult Hit;
	if (RogueSurfaceQuery::SweepSingle(GetWorld(), Hit, Origin, End, FQuat::Identity, CLIMB_CHANNEL, Sphere, ClimbQueryParams)
		&& !Hit.bStartPenetrating)
	{
		const bool bSameFace = FVector::DotProduct(Hit.ImpactNormal, Normal) > 0.3f;
		if (bSameFace && IsTouchableSurface(Hit.ImpactNormal))
		{
			Grip.bFound = true;
			// Raw surface hit; the pin's LimbPinSurfaceOffset (the "lip" standoff) is applied once at consume (RefreshLimbPins).
			Grip.Location = Hit.ImpactPoint;
			Grip.Normal = Hit.ImpactNormal;
		}
	}

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
	{
		const FColor C = Grip.bFound ? FColor::Magenta : FColor::Silver;
		const FVector Marker = Grip.bFound ? Grip.Location : End;
		DrawDebugLine(GetWorld(), Origin, Marker, C, false, -1.0f, 0, 0.5f);
		DrawDebugSphere(GetWorld(), Marker, Radius, 12, C, false, -1.0f, 0, 0.5f);
	}
#endif

	return Grip;
}

bool URogueCharacterMoverComponent::GetStanceCurveValue(FName CurveName, float& OutValue) const
{
	OutValue = 0.0f;
	if (CurveName.IsNone())
	{
		return false;
	}
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	const UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return false;
	}
	// False when the curve isn't in the current pose -> the caller leaves that limb's pin dormant (per-limb opt-in).
	return AnimInstance->GetCurveValue(CurveName, OutValue);
}

void URogueCharacterMoverComponent::BeginStanceBlend(float Rate)
{
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		ClimbStanceFrom[Limb] = GetLimbPin(Limb).Weight;
	}
	ClimbStanceBlendRate = FMath::Max(0.f, Rate);
	ClimbStanceBlend = ClimbStanceBlendRate > 0.f ? 0.f : 1.f;
}

void URogueCharacterMoverComponent::AdvanceStanceBlend()
{
	ClimbStanceBlend = FMath::Min(1.f, ClimbStanceBlend + LastPreSimDeltaSeconds * ClimbStanceBlendRate);
}

float URogueCharacterMoverComponent::StanceWeight(int32 Limb, float CurveValue) const
{
	return ClimbStanceBlend >= 1.f ? CurveValue
		: FMath::Lerp(ClimbStanceFrom[Limb], CurveValue, FMath::SmoothStep(0.f, 1.f, ClimbStanceBlend));
}

void URogueCharacterMoverComponent::RefreshLimbPins()
{
	const auto& LimbSetup = Profile().LimbSetup;
	const auto& Feet = Profile().FootIK;
	const auto& Hands = Profile().HandIK;
	const USceneComponent* Updated = GetUpdatedComponent();
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	FClimbLimbPin* AllPins[] = { &LeftFootPin, &RightFootPin, &LeftHandPin, &RightHandPin };

	// Pins run in BOTH the sustained climb and the corner turn. Climb uses the dominant plane; the corner uses its two
	// cached faces. Anything else (falling, mantles) releases.
	bool bClimb = (IsClimbing() || HasForcedHangCatch()) && !ClimbDominantSurfaceNormalCache.IsNearlyZero() && Updated;
	const bool bCorner = ShouldUseCornerPose() && Updated
		&& !CornerTurn.OldWallNormal.IsNearlyZero() && !CornerTurn.NewWallNormal.IsNearlyZero();

	// PINS ARM WITH THE ENTRY (RefreshClimbEntry): grabbing on from the air, the pins wait until the body has reached the wall
	// and the brace pose is ready - a hold taken out of reach would be re-gripped from a point the body leaves behind (the
	// hands swung behind the back). Until then the clip's own pose plays. Armed once, they stay on for the climb; a hand-off
	// (a corner turn, the mantle down) arms at once; the corner turn's reactive pins never wait.
	if (bClimb && !bClimbPinsArmed)
	{
		bClimb = false;
	}
	if (bCorner)
	{
		bClimbPinsArmed = true; // the turn hands back at the wall
	}

	const bool bBraced = bClimb && !bCorner && !IsHangControllingMove();
	if (!bClimb && !bCorner)
	{
		if (!IsClimbing())
		{
			bClimbPinsArmed = false; // off the climb: the next one arms again at the wall
		}
		// Not in a pin state (falling, mantles): let every pin go. Keep each Location FROZEN at its last pin (never zero it)
		// so a Control Rig effector still blending out isn't dragged toward origin; re-entry acquires a fresh pin on the next
		// stance. Into a mantle up the weight FADES with the montage's blend-in (GetClimbExitFadeSpeed), so each limb lets go
		// of its hold as the montage takes over - dropping it at once popped the limbs to the climb clip's FK pose (reaching
		// over the edge) before the montage was in. Any other exit drops it at once: the body is leaving the wall.
		const float ExitFadeSpeed = GetClimbExitFadeSpeed();
		const float Dt = LastPreSimDeltaSeconds;
		for (FClimbLimbPin* Pin : AllPins)
		{
			Pin->bPinned = false;
			Pin->bApproaching = false;
			Pin->bClipSwitchRegripped = false;
			Pin->Weight = (ExitFadeSpeed > 0.0f && Dt > 0.0f) ? FMath::FInterpTo(Pin->Weight, 0.0f, Dt, ExitFadeSpeed) : 0.0f;
			if (Pin->Weight <= 0.01f)
			{
				Pin->Weight = 0.0f;
			}
		}
		ResetIdleRetreat();
		LastDominantClimbClip.Reset();
	}
	else if (HangTransfer.Active())
	{
		ApplyHangTransferPins();
		LastDominantClimbClip.Reset();
	}
	else if (bCorner)
	{
		// Corner turn. PREDICTED for every limb the corner clip has baked holds for (URogueClimbContactMetaData, and the contact
		// frame set up as the turn began - SetupCornerTurnContactFrame): each plant's hold is mapped from the clip's own corner
		// onto the real crease and traced onto its face, then approached, locked and released like the climb's
		// (ResolveCornerPinPredicted). REACTIVE otherwise (an unbaked clip or limb): probe BOTH faces from the live limb and pin
		// to the nearest valid hit; the stance curves authored on the corner clip gate pin/release; weight = that curve.
		const FVector N1 = CornerTurn.OldWallNormal;
		const FVector P1 = CornerTurn.OldWallLocation;
		const FVector N2 = CornerTurn.NewWallNormal;
		const FVector P2 = CornerTurn.NewWallLocation;
		const FVector Center = Updated->GetComponentLocation();

		// Corner pins are world-fixed targets - nothing rides with the body here. Clear a flag left over from the climb, or the
		// IK follow would carry that limb's target with the body and the reach leash would skip it.
		for (FClimbLimbPin* Pin : AllPins)
		{
			Pin->bApproaching = false;
		}

		auto ProbeCorner = [this, N1, P1, N2, P2](const FVector& FromLoc, float Radius, float Reach, float Backoff) -> FClimbHandGrip
		{
			const FClimbHandGrip G1 = ProbeContactToward(FromLoc, N1, P1, Radius, Reach, Backoff);
			const FClimbHandGrip G2 = ProbeContactToward(FromLoc, N2, P2, Radius, Reach, Backoff);
			if (G1.bFound && G2.bFound)
			{
				return FVector::DistSquared(G1.Location, FromLoc) <= FVector::DistSquared(G2.Location, FromLoc) ? G1 : G2;
			}
			return G2.bFound ? G2 : G1; // one found -> it; neither -> G1's default projection (a void target for the fallback)
		};

		// Reach leash first: a held pin the turn is carrying the body away from is dragged along its face, within reach.
		LeashLimbTargetsWithinReach(Mesh, /*bPredictive*/ false);

		// THE CORNER REST IS THE TURN'S IDLE (RogueCharacterMoverComponent_ClimbLimbSequencer.cpp): held there, the limbs re-grip to
		// their rest holds one support at a time, and a limb the leash drags joins the re-grip queue - stepped before the resolvers, so
		// a limb released this tick re-locks on its rest hold in the same tick. While a strike plays: the plan is dropped and the timer
		// re-armed (a turn that settles with no input commits to idle only IdleRetreatDelaySeconds after it ends).
		RefreshCornerRestSequencer();

		struct FCornerLimb
		{
			FClimbLimbPin* Pin;
			FName StanceCurve;
			FName Socket;
			float ProbeRadius;
			float ProbeReach;
			float ProbeBackoff;
			bool bIsArm;
		};
		const FCornerLimb Limbs[RogueClimbLimb::Count] = {
			{ &LeftFootPin,  LimbSetup.LeftFootStanceCurveName,  LimbSetup.LeftFootSocketName,  Feet.FootProbeRadius, Feet.FootProbeReach, Feet.FootProbeBackoff, false },
			{ &RightFootPin, LimbSetup.RightFootStanceCurveName, LimbSetup.RightFootSocketName, Feet.FootProbeRadius, Feet.FootProbeReach, Feet.FootProbeBackoff, false },
			{ &LeftHandPin,  LimbSetup.LeftHandStanceCurveName,  LimbSetup.LeftHandSocketName,  Hands.HandProbeRadius, Hands.HandProbeReach, Hands.HandProbeBackoff, true },
			{ &RightHandPin, LimbSetup.RightHandStanceCurveName, LimbSetup.RightHandSocketName, Hands.HandProbeRadius, Hands.HandProbeReach, Hands.HandProbeBackoff, true },
		};
		AdvanceStanceBlend();
		for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
		{
			const FCornerLimb& CornerLimb = Limbs[Limb];
			if (ForcedHang.bCornerRest && CornerLimb.bIsArm)
			{
				continue; // keep the catch locked until the mid-pose owns the pins
			}
			// Sample the turn's playhead directly so scrubbing either way and holding
			// the rest give the same alpha. The lock threshold only controls the hold.
			FClimbLimbPin& Pin = *CornerLimb.Pin;
			const UAnimSequence* Clip = CornerTurn.Animation;
			const float W = Clip ? FMath::Clamp(EvaluateClipCurve(*Clip, CornerLimb.StanceCurve, CornerTurn.Playhead), 0.f, 1.f) : 0.f;
			bool bHasTarget = false;
			if (W <= KINDA_SMALL_NUMBER)
			{
				Pin.bPinned = false; // leave the target frozen for a release at clip entry
			}
			else if (const auto* Contact = CornerTurn.bContactFrameValid ? GetLimbContact(Clip, CornerLimb.StanceCurve) : nullptr;
				Contact && !Contact->Plants.IsEmpty())
			{
				bHasTarget = ResolveCornerPinPredicted(Pin, Limb, W, *Contact, CornerLimb.bIsArm);
			}
			else
			{
				const FVector FromLoc = Mesh ? Mesh->GetSocketLocation(CornerLimb.Socket) : Center;
				const FClimbHandGrip Grip = ProbeCorner(FromLoc, CornerLimb.ProbeRadius, CornerLimb.ProbeReach, CornerLimb.ProbeBackoff);
				bHasTarget = ResolveCornerPinReactive(Pin, W, Grip, CornerLimb.bIsArm);
			}

			// Recovery owns foot pickup until the corner rest has fully returned.
			if (!CornerLimb.bIsArm && ForcedHang.IsWallRecovery())
			{
				Pin.Weight = bHasTarget ? ForcedHang.Feet[Limb].BlendWeight(W) : 0.f;
			}
			else
			{
				Pin.Weight = StanceWeight(Limb, bHasTarget ? W : 0.f);
			}
		}

		LastDominantClimbClip.Reset();
	}
	else
	{
		const FVector WallNormal = ClimbDominantSurfaceNormalCache;
		const FVector PlanePoint = ClimbDominantSurfaceLocationCache;
		const FTransform MeshXform = Mesh ? Mesh->GetComponentTransform() : FTransform::Identity;

		// Idle = no climb push (at/below the deadzone). Moving: drop any idle-retreat plan (limbs it hasn't released yet keep
		// their grips - a seamless resume) and keep the committed-idle timer armed, so it counts from the last moving tick.
		const bool bIdle = GetClimbMoveSpeedFraction() <= Feet.FootPlantIdleInputDeadzone;
		if (!bIdle)
		{
			ResetIdleRetreat();
		}
		if (bIdle != bLimbPinsWasIdle)
		{
			// Idle<->move edge: every limb gets a fresh clip-switch re-grip in the new regime.
			for (FClimbLimbPin* Pin : AllPins)
			{
				Pin->bClipSwitchRegripped = false;
			}
			bLimbPinsWasIdle = bIdle;
		}

		// PREDICTIVE: aim each limb at its BAKED landing for the current stance (resolved against the live mesh root and traced
		// to the surface), re-resolved through the approach then locked at contact. The destination (dominant) clip is the top
		// BS sample while MOVING, and the authored idle cling clip while IDLE (so the limbs settle to its baked grips). With no
		// idle clip assigned, ResolveLimbPinPredictive just HOLDS the last pins at idle instead.
		float DominantWeight = 0.0f;
		const UAnimSequence* DominantClip = bIdle ? Profile().BracedClimbing.ClimbIdleClip.Get() : GetDominantClimbClip(DominantWeight);

		// Work in stance space until both feet have resolved. Feeding the previous
		// frame's faded IK into a clip switch or idle interpolation compounds the fade.
		if (bBraced)
		{
			LeftFootPin.Weight = FootStanceWeight[RogueClimbLimb::LeftFoot];
			RightFootPin.Weight = FootStanceWeight[RogueClimbLimb::RightFoot];
		}

		// Blend from a snapshot only when entering a braced clip. A moving-to-moving
		// change gets the pose's crossfade time. From idle, use one IK follow interval.
		// Once the blend finishes, the curve owns the full weight through release.
		if (!bIdle && DominantClip && !IsHangControllingMove())
		{
			if (LastDominantClimbClip.Get() != DominantClip)
			{
				float Rate = Profile().LimbIK.LimbIKFollowSpeed;
				if (LastDominantClimbClip.IsValid())
				{
					const float Duration = GetClimbClipSwitchBlendTime();
					Rate = Duration > KINDA_SMALL_NUMBER ? 1.f / Duration : 0.f;
				}
				BeginStanceBlend(Rate);
			}
			AdvanceStanceBlend();
		}

		// Only a direction change needs the target follow window and a possible re-grip.
		if (!bIdle && DominantClip && LastDominantClimbClip.IsValid() && LastDominantClimbClip.Get() != DominantClip)
		{
			ClimbClipSwitchMs = LastPreSimTimeMs;
			if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
			{
				UE_LOG(LogTemp, Log, TEXT("[ClimbIK] blendspace clip switch: %s -> %s (limbs blend over %.2fs, from the blendspace)"),
					*LastDominantClimbClip->GetName(), *DominantClip->GetName(), GetClimbClipSwitchBlendTime());
			}
			// Locked limbs the new clip also plants elsewhere re-grip onto its holds now (before the resolvers re-lock them).
			RegripLockedLimbsOnClipSwitch(DominantClip, MeshXform, WallNormal, PlanePoint);
		}
		LastDominantClimbClip = bIdle ? nullptr : DominantClip;

		// REACH LEASH (moving and idle alike): no pinned or fading target is left past its leash angle's span (LimbLeashMaxMidAngle) on its limb's reach -
		// it's dragged back along the wall by just the excess, so a direction change, the blend or the idle clip reclaiming the
		// torso drags a limb instead of stretching it straight. Before the idle block (at rest, a limb it dragged re-grips at
		// the sequencer's next step) and before the resolvers (a limb it can't keep on its face re-grips onto this tick's plant).
		LeashLimbTargetsWithinReach(Mesh, /*bPredictive*/ true);

		// THE LIMB SEQUENCER (RogueCharacterMoverComponent_ClimbLimbSequencer.cpp), at idle: the staged retreat to the idle pose, or
		// the turn in place - stepped BEFORE the resolvers, so a limb released this tick re-locks at its new grip in the same tick.
		if (bIdle)
		{
			RefreshClimbLimbSequencer(MeshXform, WallNormal, PlanePoint);
		}

		// Plants resolve against the live mesh - or, through a turn-in-place step, against the mesh as the step's turn will leave it,
		// so a limb re-gripping now lands on its hold in the turned frame (GetClimbTurnInPlaceTargetMeshXform).
		const FTransform PlantXform = GetClimbTurnInPlaceTargetMeshXform(MeshXform);
		ResolveLimbPinPredictive(LeftFootPin, RogueClimbLimb::LeftFoot, LimbSetup.LeftFootStanceCurveName,  DominantClip, PlantXform, WallNormal, PlanePoint,
			Feet.FootProbeRadius, Feet.FootProbeReach, Feet.FootProbeBackoff, bIdle);
		ResolveLimbPinPredictive(RightFootPin, RogueClimbLimb::RightFoot, LimbSetup.RightFootStanceCurveName, DominantClip, PlantXform, WallNormal, PlanePoint,
			Feet.FootProbeRadius, Feet.FootProbeReach, Feet.FootProbeBackoff, bIdle);
		// An unloaded hand still has full IK. The normal dead-hang resolver would put it back on its old hold.
		if (HangStep.Phase == EHangPhase::Idle)
		{
			ResolveLimbPinPredictive(LeftHandPin, RogueClimbLimb::LeftHand, LimbSetup.LeftHandStanceCurveName,  DominantClip, PlantXform, WallNormal, PlanePoint,
				Hands.HandProbeRadius, Hands.HandProbeReach, Hands.HandProbeBackoff, bIdle);
			ResolveLimbPinPredictive(RightHandPin, RogueClimbLimb::RightHand, LimbSetup.RightHandStanceCurveName, DominantClip, PlantXform, WallNormal, PlanePoint,
				Hands.HandProbeRadius, Hands.HandProbeReach, Hands.HandProbeBackoff, bIdle);
		}
	}

	// Publish all three leg weights together. Forced hangs, ceiling transfers and
	// corners have their own pin timing, so only ordinary climbing gates the stance.
	for (int32 Limb : { RogueClimbLimb::LeftFoot, RogueClimbLimb::RightFoot })
	{
		FClimbLimbPin* Pin = AllPins[Limb];
		const bool bHanging = IsFootHanging(Limb);
		if (HangTransfer.Active())
		{
			Pin->HangAlpha = 1.f - HangTransfer.Feet[Limb];
		}
		else if (!ForcedHang.Wall.bForced)
		{
			const float Target = bHanging ? 1.f : 0.f;
			Pin->HangAlpha = Feet.LegHangBlendTime > 0.f
				? FMath::FInterpConstantTo(Pin->HangAlpha, Target, LastPreSimDeltaSeconds, 1.f / Feet.LegHangBlendTime)
				: Target;
		}
		else if (ForcedHang.IsWallRecovery() && !bHanging)
		{
			const auto& Foot = ForcedHang.Feet[Limb];
			Pin->HangAlpha = Foot.StartHangAlpha * (1.f - Foot.Progress);
		}
		else
		{
			Pin->HangAlpha = (Feet.FootHangBlendSpeed > 0.0f && LastPreSimDeltaSeconds > 0.0f)
				? FMath::FInterpTo(Pin->HangAlpha, 1.f, LastPreSimDeltaSeconds, Feet.FootHangBlendSpeed)
				: 1.f;
		}
		const float BraceAlpha = 1.f - Pin->HangAlpha;
		Pin->LegHangPoseWeight = 0.7f * Pin->HangAlpha;
		Pin->WarpWeight = ClimbSurfaceWarpWeight * BraceAlpha;
		FootStanceWeight[Limb] = Pin->Weight;
		if (bBraced)
		{
			Pin->Weight = FootStanceWeight[Limb] * BraceAlpha;
		}
	}

	// Convert each world pin into the MESH COMPONENT's space for the Control Rig (its effectors are component-space;
	// feeding a world position flings the rig). Done every tick in both paths, so a held pin stays world-fixed while its
	// component-space value tracks the moving mesh, and a pin blending out still resolves to its frozen world spot.
	if (Mesh)
	{
		const FTransform MeshXform = Mesh->GetComponentTransform();
		const float Dt = LastPreSimDeltaSeconds;
		const float FollowSpeed = GetLimbIKFollowSpeed();
		auto& Wall = ForcedHang.Wall;
		const bool bCatching = HasForcedHangCatch();
		FVector Inset = FVector::ZeroVector;
		if (bCatching)
		{
			// Keep both surface anchors intact. A zero-width catch must still be able to
			// recover the original pair, including the hand order after a ceiling turn.
			const FVector Across = RightHandPin.Location - LeftHandPin.Location
				+ (RightHandPin.Normal - LeftHandPin.Normal) * Profile().LimbIK.LimbPinSurfaceOffset;
			const FVector Right = Across.GetSafeNormal(UE_SMALL_NUMBER, GetHangRight());
			Wall.RodHalfGrip = Right * (0.5 * FMath::Max(0.f, Profile().ForcedHang.GripSpacing));
			const double Close = ForcedHang.IsWallRecovery() ? 1.0 - ForcedHang.RecoveryProgress : Wall.SupportWeight();
			Inset = (Across * 0.5 - Wall.RodHalfGrip) * Close;
		}
		for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
		{
			FClimbLimbPin* Pin = AllPins[Limb];

			// Raw Control Rig target in WORLD: the on-surface pin pushed out by the "lip" standoff. Applied here, ONCE, from
			// the raw pin so it can't accumulate on a held pin (world Location stays on the surface, the CR target sits proud).
			const FVector RawWorld = Pin->Location + Pin->Normal * Profile().LimbIK.LimbPinSurfaceOffset;

			FVector SmoothWorld;
			FVector SmoothNormal = Pin->Normal;
			if (HangTransfer.Active())
			{
				// The transfer has already sampled its arc and interpolated the surface normal.
				SmoothWorld = RawWorld;
			}
			else if (bCatching && (Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand))
			{
				// The swing follows the anchors. Ease the visible hands to the narrower grip.
				const float Alpha = FMath::SmoothStep(0.f, 1.f, ForcedHang.RestGripProgress);
				const FVector Grip = RawWorld + (Limb == RogueClimbLimb::LeftHand ? Inset : -Inset);
				SmoothWorld = FMath::Lerp(Pin->RegripSwingFrom, Grip, Alpha);
			}
			else if (Pin->bRegripSwing && (Profile().Regrip.bRegripArc || HangStep.Phase != EHangPhase::Idle) && Pin->Weight > KINDA_SMALL_NUMBER)
			{
				// A re-grip SWING: the lift-travel-place arc IS the motion (smooth by construction), so it replaces the follow,
				// which would lag behind it and flatten it. The follow is parked on the arc point below, so it takes over
				// seamlessly when the swing lands (the arc ends exactly on the target).
				SmoothWorld = EvaluateRegripSwing(*Pin, RawWorld, SmoothNormal);
			}
			else
			{
				// IK FOLLOW (LimbIKFollowSpeed): the shown target chases the raw one, so an acquire or a relocation (a direction
				// change, a corner face switch, a re-grip with the arc off) eases over instead of popping. No lag where nothing
				// jumped: a HELD target is world-fixed, and an APPROACHING target rides with the body - so the followed point is
				// first carried along by the body's motion since last tick, then chases. A limb that wasn't shown last tick
				// (weight 0) starts AT its target: it never eases in from a stale point (e.g. the hold it left a swing ago).
				const bool bSnap = !Pin->bFollowValid || FollowSpeed <= 0.0f || Dt <= 0.0f;
				if (bSnap)
				{
					SmoothWorld = RawWorld;
				}
				else
				{
					FVector From = Pin->FollowWorld;
					if (Pin->bApproaching && bHasLimbFollowMeshXform)
					{
						From = MeshXform.TransformPosition(LimbFollowMeshXform.InverseTransformPosition(From));
					}
					SmoothWorld = FMath::VInterpTo(From, RawWorld, Dt, FollowSpeed);
				}

				// A re-gripping limb (arc off) has ARRIVED once its followed target reaches its new grip (or there was nothing to
				// ease) - the idle-retreat sequencer waits on this before starting its next step.
				if (Pin->bRegripSwing
					&& (bSnap || FVector::DistSquared(SmoothWorld, RawWorld) <= FMath::Square(Profile().Regrip.RegripArrivalTolerance)))
				{
					Pin->bRegripSwing = false;
				}
			}
			Pin->FollowWorld = SmoothWorld;
			Pin->bFollowValid = Pin->Weight > KINDA_SMALL_NUMBER;

			// Reach cap: never hand the rig a point the limb can't reach (bCapLimbReach). Visual only - the spring above and the
			// pin keep the real target, so the cap fades out by itself as the target comes back in reach. Only for a limb the IK
			// actually drives (Weight > 0): a frozen pin off the climb (walking, falling, mantles) or a limb the clip is swinging
			// isn't shown, and capping it would only draw a stale target.
			// (Not for a hand the dead hang holds: its drop keeps the arm within the leash limit already - and the cap's soft start
			// can sit below that limit, which would pull the hand off its hold.)
			const FVector ShownWorld = (Pin->Weight > KINDA_SMALL_NUMBER && !HangTransfer.Active() && !IsDeadHangHoldingHand(Limb))
				? CapToLimbReach(Mesh, Limb, SmoothWorld) : SmoothWorld;
			Pin->DisplayedWorld = ShownWorld;

#if ENABLE_DRAW_DEBUG
			// WHITE = what the rig is actually given (after the spring, a swing and the reach cap), sized by the IK weight, with
			// a line to the pin while they differ. The cyan/green sphere is the LOGICAL pin: the limb trails it while the weight
			// fades in, the spring eases, a swing is in flight, or the cap holds it short.
			if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld() && Pin->Weight > KINDA_SMALL_NUMBER)
			{
				DrawDebugSphere(GetWorld(), ShownWorld, 1.5f + 3.5f * Pin->Weight, 6, FColor::White, false, -1.0f, 0, 0.5f);
				if (FVector::DistSquared(ShownWorld, RawWorld) > 1.0f)
				{
					DrawDebugLine(GetWorld(), ShownWorld, RawWorld, FColor::White, false, -1.0f, 0, 0.5f);
				}
			}
#endif
			Pin->LocalLocation = MeshXform.InverseTransformPosition(ShownWorld);
			Pin->LocalNormal = MeshXform.InverseTransformVectorNoScale(SmoothNormal);

			// The reach the Climb Surface Warp node must respect: the leash limit (in component space, like the rig) and the
			// point it's measured to.
			const float MeshScale = static_cast<float>(Mesh->GetComponentScale().X);
			Pin->Reach.Limit = (MeshScale > KINDA_SMALL_NUMBER) ? GetLimbLeashLimit(Mesh, Limb) / MeshScale : 0.0f;
			GetLimbContact(Mesh, Limb, Pin->Reach.ContactBone, Pin->Reach.ContactOffset);
		}
		LimbFollowMeshXform = MeshXform;
		bHasLimbFollowMeshXform = true;
	}

	// After the pins (a re-grip swing that landed this tick has re-loaded its limb): the dead hang's drop, then the body's
	// weight shift (which publishes both in ClimbBodyShift).
	RefreshDeadHang(Mesh);
	// Suspended poses own body rotation. Zero on drop in the same tick that the pins go away.
	const float Suspension = bDeadHangSuspended && Mesh && bClimb ? DeadHangAlpha : 0.0f;
	const FVector LocalUp = Suspension > 0.f
		? Mesh->GetComponentTransform().InverseTransformVectorNoScale(GetUpDirection()) : FVector::UpVector;
	for (FClimbLimbPin* Hand : { &LeftHandPin, &RightHandPin })
	{
		Hand->LocalGravityUp = LocalUp;
		Hand->HangAlpha = Suspension;
		Hand->WarpWeight = HangTransfer.Active() ? 0.f : ClimbSurfaceWarpWeight * (1.0f - Suspension);
	}
	PublishHangPose(Mesh ? Mesh->GetComponentTransform() : FTransform::Identity);
	RefreshClimbWeightShift(Mesh);
	RefreshLimbIKPlanes(Mesh);
}

void URogueCharacterMoverComponent::RefreshLimbIKPlanes(const USkeletalMeshComponent* Mesh)
{
	ClimbLimbIKPlanes.Reset();
	if (!Profile().LimbIK.bPublishLimbIKWallPlanes || !Mesh)
	{
		return;
	}

	// Mesh space, like the pins: the Control Rig works in component space.
	const FTransform MeshXform = Mesh->GetComponentTransform();
	auto AddPlane = [this, &MeshXform](const FVector& Point, const FVector& Normal)
	{
		if (Normal.IsNearlyZero())
		{
			return;
		}
		FRogueLimbIKPlane& Plane = ClimbLimbIKPlanes.AddDefaulted_GetRef();
		Plane.Point = MeshXform.InverseTransformPosition(Point);
		Plane.Normal = MeshXform.InverseTransformVectorNoScale(Normal.GetSafeNormal());
		Plane.Margin = Profile().LimbIK.LimbIKWallMargin;
	};

	if (HangTransfer.IsSharp())
	{
		AddPlane(HangTransfer.Crease, -HangTransfer.WallPose.GetRotation().GetForwardVector());
		AddPlane(HangTransfer.Crease, -HangTransfer.RoofPose.GetRotation().GetForwardVector());
	}
	else if (ShouldUseCornerPose())
	{
		// The inside of a corner needs both faces. No single plane describes the
		// free space around an outside corner, including during the return to R1.
		if (CornerTurn.Type == ERogueClimbCornerType::Inner)
		{
			AddPlane(CornerTurn.OldWallLocation, CornerTurn.OldWallNormal);
			AddPlane(CornerTurn.NewWallLocation, CornerTurn.NewWallNormal);
		}
	}
	else if (IsClimbing())
	{
		AddPlane(ClimbDominantSurfaceLocationCache, ClimbDominantSurfaceNormalCache);
		LimbIKLastWallPoint = ClimbDominantSurfaceLocationCache;
		LimbIKLastWallNormal = ClimbDominantSurfaceNormalCache;
	}
	else if (IsMantling() || IsGettingUp())
	{
		// The pins fade out on their last holds into a mantle up or a get-up (RefreshLimbPins): keep the wall they hold until they're gone.
		const bool bAnyPinShown = LeftFootPin.Weight > 0.0f || RightFootPin.Weight > 0.0f || LeftHandPin.Weight > 0.0f || RightHandPin.Weight > 0.0f;
		if (bAnyPinShown)
		{
			AddPlane(LimbIKLastWallPoint, LimbIKLastWallNormal);
		}
	}
}

void URogueCharacterMoverComponent::RefreshClimbSurface(const FMoverTimeStep& TimeStep, const FMoverInputCmdContext& InputCmd)
{
	const auto& DetectionSettings = Profile().Detection;
	const auto& EntrySettings = Profile().Entry;
	const auto& SurfaceMapSettings = Profile().SurfaceMap;
	const USceneComponent* Updated = GetUpdatedComponent();
	UWorld* World = GetWorld();
	const bool bClimbing = IsClimbing();
	bCanClimb = false;
	bCanMoveOnWall = false;
	bool bSeedRowsFromIdleClip = false;
	bool bBuiltMap = false;
	// Held only while climbing, and only a map built (or held) this tick: anything else builds afresh next time.
	if (ForcedHang.bCornerRest || ForcedHang.bReturningToCorner)
	{
		RefreshForcedCornerFrame();
		return;
	}
	const bool bMapWasHeld = bClimbMapHeld;
	bClimbMapHeld = false;

	if (Updated && World && bClimbing)
	{
		// --- CLIMBING. The build frame: last tick's climb frame (the capsule's orientation now); else the caches a hand-off
		// left (a grab hands over its entry frame, a corner turn snaps them onto the new face); else a hand-row probe along the
		// capsule's forward (the mantle down hands over facing the wall, with no frame).
		const FVector Center = Updated->GetComponentLocation();
		FVector N = FVector::ZeroVector;
		FVector PlanePoint = FVector::ZeroVector;
		if (bClimbFrameValid)
		{
			N = ClimbFrameNormal;
			PlanePoint = ClimbFrameLocation;
		}
		else if (!ClimbDominantSurfaceNormalCache.IsNearlyZero())
		{
			N = ClimbDominantSurfaceNormalCache.GetSafeNormal();
			PlanePoint = ClimbDominantSurfaceLocationCache;
		}
		else
		{
			FClimbSurfaceMap Probe;
			BuildClimbSurfaceMap(Probe, Center, -Updated->GetForwardVector(), Center, /*bHandRowOnly*/ true, 0.0, DetectionSettings.ClimbSampleReach);
			FVector HoldPoint = FVector::ZeroVector;
			FVector HoldNormal = FVector::ZeroVector;
			if (Probe.CountHandRowCells(DetectionSettings.ClimbHandWindowHalfWidth, &HoldPoint, &HoldNormal) > 0)
			{
				N = HoldNormal;
				PlanePoint = HoldPoint;
			}
		}

		// The full map, the frame from it, then the gates: the hands' holds decide (grab / move), the frame's lean decides
		// whether the body can stay at all (walkable = hand off to walking; too steep an overhang = fall).
		int32 Holds = 0;
		if (!N.IsNearlyZero())
		{
			// AT REST the map is HELD: built once, then moved with the body's skin (CarryClimbWithSkin) - a breathing skin traced
			// again every tick shifted the pose warp, and the legs shook with it. Built again when the stick moves, or once the
			// capsule, the climber's up or the skin under a held limb has moved 2 cm / 3 degrees away from it.
			const TCHAR* RebuildReason = bMapWasHeld ? GetClimbMapRebuildReason(InputCmd, Center) : RogueClimbRide::MapRebuildMoving;
			if (RebuildReason)
			{
				if (bMapWasHeld && RebuildReason != RogueClimbRide::MapRebuildMoving && RogueClimbDebug::IsOn(CVarClimbingDebugRide))
				{
					UE_LOG(LogTemp, Log, TEXT("[ClimbMap] built again at rest: %s"), RebuildReason);
				}

				// Its shape: reaching farther where the stick heads, the middle rows only round the body (MakeClimbMapShape).
				const FClimbMapShape Shape = MakeClimbMapShape(InputCmd, Center, N);
				const uint64 MapStartCycles = FPlatformTime::Cycles64();
				ClimbMapTraceCount = 0;
				BuildClimbSurfaceMap(ClimbSurfaceMap, Center, N, PlanePoint, /*bHandRowOnly*/ false, -1.0, -1.0, &bSeedRowsFromIdleClip, &Shape);
				LastClimbMapBuildMs = FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - MapStartCycles); // the ball's cost log
				LastClimbMapTraces = ClimbMapTraceCount;

				// What a hold next tick measures against.
				bClimbMapSeedRowsFromIdleClip = bSeedRowsFromIdleClip;
				ClimbMapBuildCenter = Center;
				ClimbMapBuildUp = GetClimbWallUp(N);
				for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
				{
					ClimbMapLimbDrift[Limb] = FVector::ZeroVector;
					ClimbMapLimbTurn[Limb] = FQuat::Identity;
				}
			}
			else
			{
				bSeedRowsFromIdleClip = bClimbMapSeedRowsFromIdleClip;
				LastClimbMapBuildMs = 0.0;
				LastClimbMapTraces = 0;
			}
			bClimbMapHeld = ClimbSurfaceMap.bValid;
			bBuiltMap = true;
			if (RefreshClimbFrame())
			{
				Holds = ClimbSurfaceMap.CountHandRowCells(DetectionSettings.ClimbHandWindowHalfWidth);
				// A frame that turned walkable: the body lies on the ground and the next input gets up (RefreshGetUpGround) - with a
				// get-up clip; without one, the climb hands off to walking.
				const bool bLying = Profile().GetUp.GetUpMontage && FVector::DotProduct(ClimbFrameNormal, GetUpDirection()) >= GetMantleWalkableDot();
				bCanClimb = Holds >= DetectionSettings.ClimbHandRowMinCells && (IsClimbableLean(ClimbFrameNormal, /*bSustained*/ true) || bLying);
				bCanMoveOnWall = bCanClimb && Holds >= FMath::Max(DetectionSettings.ClimbHandRowMinCellsToMove, DetectionSettings.ClimbHandRowMinCells);
			}
		}
		if (!bCanClimb && RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
		{
			const double UpDot = bClimbFrameValid ? FVector::DotProduct(ClimbFrameNormal, GetUpDirection()) : 0.0;
			UE_LOG(LogTemp, Log, TEXT("[ClimbSurface] the climb can't hold: %s"),
				!bClimbFrameValid ? TEXT("no wall at the hand row (no frame)")
				: (Holds < DetectionSettings.ClimbHandRowMinCells) ? TEXT("the hand row lost its holds")
				: (UpDot >= GetMantleWalkableDot()) ? TEXT("the frame turned walkable - handing off to walking")
				: TEXT("the frame overhangs past MaxWallTiltFromVerticalDegrees"));
		}
	}
	else if (Updated && World && !IsInClimbState())
	{
		// --- OFF THE WALL: no frame, no caches - unless the entry probe grabs and hands its frame to the climb.
		bClimbFrameValid = false;
		bClimbMoveBasisValid = false;
		ClimbStepClearance = 0.0f;
		ClimbDominantSurfaceNormalCache = FVector::ZeroVector;
		ClimbDominantSurfaceLocationCache = FVector::ZeroVector;

		const bool bAirborneOk = !RequiresAirborneToGrab() || IsAirborne();
		const FVector Up = GetUpDirection();
		const FVector FlatForward = FVector::VectorPlaneProject(Updated->GetForwardVector(), Up).GetSafeNormal();
		if (bAirborneOk && !IsClimbReentryOnCooldown(TimeStep.BaseSimTimeMs) && !FlatForward.IsZero())
		{
			// THE HANDS FIRST: the hand row only, level ahead of the capsule centre - the cheap grab probe (1-3 traces in open air,
			// ~13 facing a wall). It looks FAR (GetClimbEntryProbeReach): on a slab leaning back, the wall at the hands' height is
			// far ahead of an upright body even pressed against it. Finding the wall doesn't grab it - the trigger below waits for
			// the body.
			const FVector Center = Updated->GetComponentLocation();
			double ProbeHandHeight = 0.0;
			double ProbeFeetHeight = 0.0;
			GetClimbSeedRowHeights(ProbeHandHeight, ProbeFeetHeight);
			const double ProbeReach = GetClimbEntryProbeReach(ProbeHandHeight);
			BuildClimbSurfaceMap(ClimbSurfaceMap, Center, -FlatForward, Center, /*bHandRowOnly*/ true, 0.0, ProbeReach,
				&bSeedRowsFromIdleClip);
			bBuiltMap = true;
			FVector HoldPoint = FVector::ZeroVector;
			FVector HoldNormal = FVector::ZeroVector;
			const int32 Holds = ClimbSurfaceMap.CountHandRowCells(DetectionSettings.ClimbHandWindowHalfWidth, &HoldPoint, &HoldNormal);
#if ENABLE_DRAW_DEBUG
			if (ClimbSurfaceMap.StartCell == INDEX_NONE && RogueClimbDebug::IsOn(CVarClimbingDebugSurfaceMap))
			{
				// The probe found nothing (the map isn't drawn then): its body-column trace, so a miss is visible.
				const FVector ProbeStart = Center + Up * ProbeHandHeight;
				DrawDebugLine(World, ProbeStart, ProbeStart + FlatForward * ProbeReach, FColor(255, 140, 0), false, -1.0f, 0, 0.5f);
			}
#endif

			// The holds' wall faces the climber (horizontally, MinHorizontalDegreesToStartClimbing) and the stick pushes into it.
			bool bCandidate = false;
			if (Holds >= DetectionSettings.ClimbHandRowMinCells)
			{
				const FVector FlatNormal = FVector::VectorPlaneProject(HoldNormal, Up).GetSafeNormal();
				const bool bFacing = !FlatNormal.IsZero()
					&& FVector::DotProduct(FlatForward, -FlatNormal) >= FMath::Cos(FMath::DegreesToRadians(DetectionSettings.MinHorizontalDegreesToStartClimbing));
				const FCharacterDefaultInputs* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
				const FVector Intent = Inputs ? Inputs->GetMoveInput_WorldSpace().GetSafeNormal() : FVector::ZeroVector;
				bCandidate = bFacing && FVector::DotProduct(Intent, -HoldNormal) >= EntrySettings.ClimbEnterIntoWallDot;
			}

			// An ENTRY CANDIDATE: the full map in the holds' frame and the frame from it, which must lean climbably. Then THE
			// TRIGGER - the body has arrived: touching the frame's surface, or closing on it within the lead time. Then THE
			// PREDICTED CAPSULE must fit: the climb pose, where the grab will put the body.
			if (bCandidate)
			{
				BuildClimbSurfaceMap(ClimbSurfaceMap, Center, HoldNormal, HoldPoint, /*bHandRowOnly*/ false, -1.0, -1.0, &bSeedRowsFromIdleClip);
				if (RefreshClimbFrame() && IsClimbableLean(ClimbFrameNormal)
					&& ClimbSurfaceMap.CountHandRowCells(DetectionSettings.ClimbHandWindowHalfWidth) >= DetectionSettings.ClimbHandRowMinCells)
				{
					const FVector N = ClimbFrameNormal;
					FVector NearPoint = Center;
					const double Gap = ComputeClimbEntryGap(&NearPoint);
					const double Approach = FMath::Max(-FVector::DotProduct(GetVelocity(), N), 0.0); // toward the wall
					const double ArriveGap = FMath::Min(Approach * EntrySettings.ClimbEntryLeadTime, static_cast<double>(EntrySettings.ClimbEntryMaxGap));
					const double TriggerGap = FMath::Max(static_cast<double>(EntrySettings.ClimbEntryContactGap), ArriveGap);
					const bool bTriggered = Gap <= TriggerGap;

					// The climb pose: the climb capsule at the body's standoff off the surface under it (plus the step clearance if
					// a step sticks out round the grab), facing it, up its up-slope - at its vertical offset, which the climb
					// applies on the grab's first tick.
					float CapR = 0.0f;
					float CapHH = 0.0f;
					GetClimbCapsuleSize(CapR, CapHH);
					FVector FaceUp = FVector::VectorPlaneProject(Up, N).GetSafeNormal();
					if (FaceUp.IsZero())
					{
						FaceUp = Up;
					}
					const FVector Pose = Center - N * (FVector::DotProduct(Center - ClimbFrameLocation, N) - GetClimbBodyStandoff())
						+ FaceUp * (GetClimbCapsuleOffset() - ClimbCapsuleShift);
					bCanClimb = bTriggered && DoesClimbCapsuleFit(Pose, N);
#if ENABLE_DRAW_DEBUG
					if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
					{
						// The predicted capsule: gray = waiting for the body (fit not tested yet), green = the grab fires, red =
						// arrived but it doesn't fit. The gap: the capsule's nearest point to the frame's surface, labelled with
						// the gap the trigger fires at right now (the contact gap, or what the approach covers in the lead time).
						const FColor PoseColor = !bTriggered ? FColor(150, 150, 150) : (bCanClimb ? FColor::Green : FColor::Red);
						DrawDebugCapsule(World, Pose, CapHH, CapR, FRotationMatrix::MakeFromZX(FaceUp, -N).ToQuat(), PoseColor, false, -1.0f, 0, 0.8f);
						const FVector Foot = NearPoint - N * FVector::DotProduct(NearPoint - ClimbFrameLocation, N);
						DrawDebugLine(World, NearPoint, Foot, bTriggered ? FColor::Green : FColor::Yellow, false, -1.0f, 0, 1.0f);
						DrawDebugString(World, 0.5 * (NearPoint + Foot) + Up * 10.0f,
							FString::Printf(TEXT("gap %.0f / fires at %.0f"), Gap, TriggerGap), nullptr,
							bTriggered ? FColor::Green : FColor::Yellow, 0.0f, true);
					}
#endif
				}
				if (!bCanClimb)
				{
					// No grab: nothing to hand over.
					bClimbFrameValid = false;
					ClimbStepClearance = 0.0f;
					ClimbDominantSurfaceNormalCache = FVector::ZeroVector;
					ClimbDominantSurfaceLocationCache = FVector::ZeroVector;
				}
			}
		}
	}
	else
	{
		// --- A TRAVERSAL (mantle, corner turn): its own mode owns the pose; the last map stays while the warp fades. No frame
		// carries over - the next climb starts from the caches the hand-off leaves (a corner turn and the mantle down seed them
		// with the face they validated).
		bClimbFrameValid = false;
		bClimbMoveBasisValid = false;
		ClimbStepClearance = 0.0f;
		// The gate stays OPEN: a traversal only hands back to the climb onto a face it validated (the always-succeed contract),
		// and the climb's exit check may run on the hand-off tick itself - before the climb's own pass here can judge the face.
		// Read as "can't hold", it dropped the body the instant the mantle down handed over. (The entry branch of the climb
		// transition ignores it in a traversal; nothing else reads it then.)
		bCanClimb = true;
	}

	// The pose warp's strength: eased toward 1 while climbing on a map, toward 0 otherwise - off the wall the last map is kept
	// while it fades (world space, so it still describes that surface), then dropped.
	const bool bWarpOn = bClimbing && SurfaceMapSettings.bClimbSurfaceWarp && ClimbSurfaceMap.bValid && ClimbSurfaceMap.StartCell != INDEX_NONE;
	const float WarpTarget = bWarpOn ? 1.0f : 0.0f;
	ClimbSurfaceWarpWeight = (SurfaceMapSettings.ClimbSurfaceWarpBlendSpeed > 0.0f && LastPreSimDeltaSeconds > 0.0f)
		? FMath::FInterpTo(ClimbSurfaceWarpWeight, WarpTarget, LastPreSimDeltaSeconds, SurfaceMapSettings.ClimbSurfaceWarpBlendSpeed)
		: WarpTarget;
	if (!bClimbing && !bBuiltMap && ClimbSurfaceWarpWeight <= 0.01f)
	{
		ClimbSurfaceWarpWeight = 0.0f;
		ClimbSurfaceMap.bValid = false;
	}

	if (bBuiltMap && (bClimbing || ClimbSurfaceMap.StartCell != INDEX_NONE) && !HasForcedHangCatch())
	{
		DrawClimbSurfaceMapDebug(ClimbSurfaceMap, bSeedRowsFromIdleClip);
	}
}

double URogueCharacterMoverComponent::GetCornerArmReach() const
{
	const auto& CornerSettings = Profile().Corner;
	return FMath::Max(static_cast<double>(CornerSettings.CornerOuterArmDistance), static_cast<double>(GetClimbStandoff() + CornerSettings.CornerInnerArmDistance));
}

const TCHAR* URogueCharacterMoverComponent::GetClimbMapRebuildReason(const FMoverInputCmdContext& InputCmd, const FVector& Center) const
{
	using namespace RogueClimbRide;

	// Held only at rest: a moving climb needs its map where it's heading (its shape reaches that way), every tick.
	if (!GetClimbStickHeading(InputCmd).IsZero() || GetClimbMoveSpeedFraction() > Profile().FootIK.FootPlantIdleInputDeadzone)
	{
		return MapRebuildMoving;
	}
	if (!ClimbSurfaceMap.bValid || !bClimbFrameValid)
	{
		return TEXT("no map to hold");
	}

	// The capsule (the climb mode's standoff, the turn in place): the map's (s, t) count from where it was built.
	if (FVector::DistSquared(Center, ClimbMapBuildCenter) > FMath::Square(MapHoldMaxDrift))
	{
		return TEXT("the capsule moved");
	}
	const double MinTurnDot = FMath::Cos(FMath::DegreesToRadians(MapHoldMaxTurnDegrees));
	if (FVector::DotProduct(GetClimbWallUp(ClimbFrameNormal), ClimbMapBuildUp.GetSafeNormal()) < MinTurnDot)
	{
		return TEXT("the climber's up turned");
	}

	// The skin under a held limb moved away from the map (a stretch, a joint bending): the map no longer describes it there.
	const auto& AnimatedMesh = Profile().AnimatedMesh;
	static const TCHAR* const LimbReasons[RogueClimbLimb::Count] = {
		TEXT("the skin under LF moved away from it"), TEXT("the skin under RF moved away from it"),
		TEXT("the skin under LH moved away from it"), TEXT("the skin under RH moved away from it") };
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		if (!GetLimbPin(Limb).bPinned)
		{
			continue;
		}
		const bool bAnimated = ClimbLimbAnchors[Limb].Ride.IsSkin();
		const double MaxDrift = bAnimated ? AnimatedMesh.MaxHoldDrift : MapHoldMaxDrift;
		const double MaxTurn = bAnimated ? AnimatedMesh.MaxHoldTurnDegrees : MapHoldMaxTurnDegrees;
		if (ClimbMapLimbDrift[Limb].SizeSquared() > FMath::Square(MaxDrift)
			|| FMath::Abs(ClimbMapLimbTurn[Limb].W) < FMath::Cos(FMath::DegreesToRadians(MaxTurn) * 0.5))
		{
			return LimbReasons[Limb];
		}
	}
	return nullptr;
}

FVector2D URogueCharacterMoverComponent::GetClimbStickHeading(const FMoverInputCmdContext& InputCmd) const
{
	// None in the entry's brace (the stick is ignored there) or below the idle dead zone.
	if (IsClimbEntryActive() || ForcedHang.Wall.bForced)
	{
		return FVector2D::ZeroVector;
	}
	const FCharacterDefaultInputs* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	const FVector Stick = Inputs ? Inputs->GetMoveInput() : FVector::ZeroVector;
	// Map character input to (surface right, surface up) once for both map coverage and grip planning.
	// Hanging starts facing the approach wall. A half-turn reverses both character axes.
	FVector2D Heading(Stick.Y, bHangControlsMove ? -Stick.X : Stick.X);
	if (bHangControlsMove && bHangFacingReversed)
	{
		Heading = -Heading;
	}
	return Heading.Size() > Profile().FootIK.FootPlantIdleInputDeadzone ? Heading.GetSafeNormal() : FVector2D::ZeroVector;
}

URogueCharacterMoverComponent::FClimbMapShape URogueCharacterMoverComponent::MakeClimbMapShape(const FMoverInputCmdContext& InputCmd,
	const FVector& Center, const FVector& PlaneNormal) const
{
	const auto& SurfaceMapSettings = Profile().SurfaceMap;
	FClimbMapShape Shape; // the fixed, symmetric map, every row across the whole width (only with a degenerate grid)
	const double HalfWidth = FMath::Max(0.0f, SurfaceMapSettings.ClimbSurfaceMapHalfWidth);
	Shape.Left = HalfWidth;
	Shape.Right = HalfWidth;
	const double SpacingX = (2.0 * HalfWidth) / FMath::Max(SurfaceMapSettings.ClimbSurfaceMapColumns - 1, 1);
	const double SpacingY = (SurfaceMapSettings.ClimbSurfaceMapTop - SurfaceMapSettings.ClimbSurfaceMapBottom) / FMath::Max(SurfaceMapSettings.ClimbSurfaceMapRows - 1, 1);
	if (SpacingX <= UE_KINDA_SMALL_NUMBER || SpacingY <= UE_KINDA_SMALL_NUMBER)
	{
		return Shape;
	}

	// The HEADING in (s, t) = (right, up): the settled stick, as the stride check reads it right after this.
	const FVector2D Heading = GetClimbStickHeading(InputCmd);
	// THE LEAD: how far past the limbs' holds the map reaches toward the stick - the next strike's holds and the body there (the
	// stride check reads no farther ahead). The map is built round the body every tick, so it needn't see a whole stride ahead.
	const double Lead = FMath::Max(0.0f, SurfaceMapSettings.ClimbSurfaceMapMoveLead);
	// An axis LEADS when the push's part along it is at least sin 22.5 deg: the four straight directions lead on one axis, the
	// four diagonals on both.
	const double LeadPart = RogueClimbHeading::LeadPart;

	// THE LIMBS' HOLDS in the frame the map is built in (s across, t up, from the capsule centre): the outermost on each side,
	// the highest and the lowest. Where no limb holds yet (the grab), the idle clip's hand and feet rows stand in.
	const FVector N = PlaneNormal.GetSafeNormal();
	const FVector WallUp = GetClimbWallUp(N); // the climber's frame, as the map is built in
	const FVector Right = FVector::CrossProduct(N, WallUp).GetSafeNormal();
	double PinReach[2] = { 0.0, 0.0 }; // left, right
	double HandRowHeight = 0.0;
	double FeetRowHeight = 0.0;
	GetClimbSeedRowHeights(HandRowHeight, FeetRowHeight);
	double LimbTop = HandRowHeight;
	double LimbBottom = FeetRowHeight;
	if (!Right.IsZero())
	{
		for (const FClimbLimbPin* Pin : { &LeftFootPin, &RightFootPin, &LeftHandPin, &RightHandPin })
		{
			if (Pin->bPinned)
			{
				const FVector Offset = Pin->Location - Center;
				const double S = FVector::DotProduct(Offset, Right);
				double& Reach = PinReach[(S > 0.0) ? 1 : 0];
				Reach = FMath::Max(Reach, FMath::Abs(S));
				const double T = FVector::DotProduct(Offset, WallUp);
				LimbTop = FMath::Max(LimbTop, T);
				LimbBottom = FMath::Min(LimbBottom, T);
			}
		}
	}

	{
		// SIDEWAYS: each side reaches the corner arming, the hand window and the planted limbs (s in the frame the map is built
		// in), plus a cell - every corner the probe publishes each tick stays measured; the side the stick heads reaches the lead
		// past its outermost limb too. (The corner probe rolls its own ball from the map's seed: a blocked stride's corner search
		// needs no map out there.)
		const double HomeReach = FMath::Max(GetCornerArmReach(), static_cast<double>(Profile().Detection.ClimbHandWindowHalfWidth));
		for (int32 SideIndex = 0; SideIndex < 2; ++SideIndex)
		{
			const double Side = (SideIndex == 0) ? -1.0 : 1.0;
			const double Push = Heading.X * Side;
			double Reach = FMath::Max(HomeReach, PinReach[SideIndex]) + SpacingX;
			if (Push >= LeadPart)
			{
				Reach = FMath::Max(Reach, PinReach[SideIndex] + Push * Lead);
			}
			(SideIndex == 0 ? Shape.Left : Shape.Right) = Reach;
		}
	}

	{
		// UP / DOWN: the edge the stick heads moves out to the lead past the highest hold going up (the hands'), the lowest going
		// down (the feet's) - the next holds and the body there get the coverage the body has now. Rows only in the body band.
		const double MapTop = SurfaceMapSettings.ClimbSurfaceMapTop - ClimbCapsuleShift; // as BuildClimbSurfaceMap places them: from the capsule centre
		const double MapBottom = SurfaceMapSettings.ClimbSurfaceMapBottom - ClimbCapsuleShift;
		if (Heading.Y >= LeadPart)
		{
			Shape.ExtraAbove = FMath::Max(0.0, LimbTop + Heading.Y * Lead - MapTop);
		}
		else if (Heading.Y <= -LeadPart)
		{
			Shape.ExtraBelow = FMath::Max(0.0, MapBottom - (LimbBottom + Heading.Y * Lead));
		}
	}

	{
		// THE BODY BAND: the body's column to the lead along s, +- the strip's half width and the cell the shape normal reads on
		// either side. Straight up or down it's the body's own columns.
		const double LeadS = Heading.X * Lead;
		const double Margin = FMath::Max(0.0f, Profile().ClimbFrame.ClimbFrameStripHalfWidth) + SpacingX;
		Shape.BandMinS = FMath::Min(0.0, LeadS) - Margin;
		Shape.BandMaxS = FMath::Max(0.0, LeadS) + Margin;

		// A swinging hand can pass above the hand row and out of the narrow frame
		// strip. Sample the hand window between rows too, so warp doesn't snap the
		// wrist between the edges of two untraced cells on a continuous wall.
		if (!Heading.IsNearlyZero() && SurfaceMapSettings.bClimbSurfaceWarp && !IsHangControllingMove())
		{
			const double HandWidth = Profile().Detection.ClimbHandWindowHalfWidth;
			Shape.BandMinS = FMath::Min(Shape.BandMinS, -HandWidth);
			Shape.BandMaxS = FMath::Max(Shape.BandMaxS, HandWidth);
		}
	}
	return Shape;
}

void URogueCharacterMoverComponent::BuildClimbSurfaceMap(FClimbSurfaceMap& OutMap, const FVector& Center, const FVector& PlaneNormal,
	const FVector& PlanePoint, bool bHandRowOnly, double FrontReach, double BackReach, bool* bOutSeedRowsFromIdleClip,
	const FClimbMapShape* Shape) const
{
	const FVector N = PlaneNormal.GetSafeNormal();

	// Frame: the capsule centre projected onto the plane (the flat wall the clips are played against), with Up = the climber's up
	// flattened onto it (gravity's, unless a moving skin rolled the climber) - the same wall frame as the weight shift.
	const FVector Origin = Center - N * FVector::DotProduct(Center - PlanePoint, N);

	// MARCHED over the surface (FClimbSurfaceMap::BuildFromSeedRows). Line traces, not spheres: a sphere's first contact on a
	// curved surface is off its centre line, which is exactly the error this map exists to remove.
	// The rows' span is measured from the WALKING BODY's centre (ClimbCapsuleVerticalOffset taken out), so the map covers the
	// same stretch of the body whatever the capsule's offset - the frame's origin is still the capsule centre's.
	const double MapBottom = Profile().SurfaceMap.ClimbSurfaceMapBottom - ClimbCapsuleShift;
	const double MapTop = Profile().SurfaceMap.ClimbSurfaceMapTop - ClimbCapsuleShift;
	FClimbSurfaceMapBuildSettings Settings;
	Settings.Columns = Profile().SurfaceMap.ClimbSurfaceMapColumns;
	Settings.Rows = Profile().SurfaceMap.ClimbSurfaceMapRows;
	Settings.Min = FVector2D(-Profile().SurfaceMap.ClimbSurfaceMapHalfWidth, MapBottom);
	Settings.Max = FVector2D(Profile().SurfaceMap.ClimbSurfaceMapHalfWidth, MapTop);
	Settings.FrontReach = (FrontReach >= 0.0) ? FrontReach : Profile().SurfaceMap.ClimbSurfaceMapFrontReach;
	Settings.BackReach = (BackReach >= 0.0) ? BackReach : Profile().SurfaceMap.ClimbSurfaceMapBackReach;
	// The cell spacing - the same whatever the shape (the shape only adds or drops whole cells).
	const double SpacingX = (2.0 * Profile().SurfaceMap.ClimbSurfaceMapHalfWidth) / FMath::Max(Profile().SurfaceMap.ClimbSurfaceMapColumns - 1, 1);
	const double SpacingY = (Profile().SurfaceMap.ClimbSurfaceMapTop - Profile().SurfaceMap.ClimbSurfaceMapBottom) / FMath::Max(Profile().SurfaceMap.ClimbSurfaceMapRows - 1, 1);
	// The snap radius in cm: ClimbSurfaceMapSnapCells x the mean cell spacing (across and up).
	Settings.SnapRadius = Profile().SurfaceMap.ClimbSurfaceMapSnapCells * 0.5 * (FMath::Abs(SpacingX) + FMath::Abs(SpacingY));
	if (Shape && SpacingX > UE_KINDA_SMALL_NUMBER && SpacingY > UE_KINDA_SMALL_NUMBER)
	{
		// The climbing tick's shape: each reach rounded up to whole cells (at least one each side of the body's column, at most
		// four half-widths), the extra rows likewise - the body's column stays on s = 0 and the spacing stays put.
		auto Cells = [](double Reach, double Spacing, int32 MinCells, int32 MaxCells)
		{
			return FMath::Clamp(FMath::CeilToInt32(Reach / Spacing - 1.0e-3), MinCells, MaxCells);
		};
		const int32 MaxSideCells = FMath::Max(1, FMath::CeilToInt32(4.0 * Profile().SurfaceMap.ClimbSurfaceMapHalfWidth / SpacingX));
		const int32 MaxExtraRows = FMath::Max(0, Profile().SurfaceMap.ClimbSurfaceMapRows - 1);
		const int32 LeftCells = Cells(Shape->Left, SpacingX, 1, MaxSideCells);
		const int32 RightCells = Cells(Shape->Right, SpacingX, 1, MaxSideCells);
		const int32 RowsBelow = Cells(Shape->ExtraBelow, SpacingY, 0, MaxExtraRows);
		const int32 RowsAbove = Cells(Shape->ExtraAbove, SpacingY, 0, MaxExtraRows);
		Settings.Columns = LeftCells + RightCells + 1;
		Settings.Rows = FMath::Max(Profile().SurfaceMap.ClimbSurfaceMapRows, 2) + RowsBelow + RowsAbove;
		Settings.Min = FVector2D(-LeftCells * SpacingX, MapBottom - RowsBelow * SpacingY);
		Settings.Max = FVector2D(RightCells * SpacingX, MapTop + RowsAbove * SpacingY);
		Settings.BandMinS = Shape->BandMinS;
		Settings.BandMaxS = Shape->BandMaxS;
	}

	// TWO SEED ROWS: the hands (traced first; they own every cell they can reach), then the feet (fill what the hands can't
	// reach: past a ledge or a gap).
	FClimbSurfaceMapSeedRows Seeds;
	const bool bFromIdleClip = GetClimbSeedRowHeights(Seeds.HandHeight, Seeds.FeetHeight);
	Seeds.SideCells = Profile().SurfaceMap.ClimbSurfaceMapSeedSideCells;
	Seeds.LipSearch = Profile().Detection.ClimbHandRowLipSearch;
	Seeds.bHandRowOnly = bHandRowOnly;
	if (bOutSeedRowsFromIdleClip)
	{
		*bOutSeedRowsFromIdleClip = bFromIdleClip;
	}
	if (!bWarnedSeedRowOutsideMap && (Seeds.HandHeight > MapTop || Seeds.HandHeight < MapBottom
		|| Seeds.FeetHeight > MapTop || Seeds.FeetHeight < MapBottom))
	{
		bWarnedSeedRowOutsideMap = true;
		UE_LOG(LogTemp, Warning, TEXT("[ClimbMap] A seed row lies outside the surface map (hand row %.0f cm, feet row %.0f cm, map %.0f .. %.0f cm along the wall's up, from the walking body's centre): it is traced at the map's edge row instead. Widen ClimbSurfaceMapBottom / Top."),
			Seeds.HandHeight + ClimbCapsuleShift, Seeds.FeetHeight + ClimbCapsuleShift, Profile().SurfaceMap.ClimbSurfaceMapBottom, Profile().SurfaceMap.ClimbSurfaceMapTop);
	}

	TraceClimbSurfaceMap(OutMap, Origin, N, Settings, Seeds);
}

void URogueCharacterMoverComponent::TraceClimbSurfaceMap(FClimbSurfaceMap& OutMap, const FVector& Origin, const FVector& Normal,
	FClimbSurfaceMapBuildSettings Settings, const FClimbSurfaceMapSeedRows& Seeds) const
{
	const UWorld* World = GetWorld();
	if (!World || Normal.IsZero())
	{
		OutMap = FClimbSurfaceMap();
		return;
	}

	Settings.MaxTurnPerCellDegrees = Profile().SurfaceMap.ClimbSurfaceMapMaxTurnPerCell;
	Settings.StepMaxDepth = FMath::Max(0.0f, Profile().ClimbFrame.ClimbStepOverMaxDepth);
	// Gravity's up judges each hit's lean (UpDot); the map's frame is the climber's own up (GetClimbWallUp).
	const FVector Up = GetUpDirection();
	// The map only DESCRIBES: each hit records whether a hand or a foot may touch it (IsTouchableSurface) and its lean; a march
	// carries on over anything, stopping only on geometry.
	const bool bAllowOverhang = CanClimbCeilings() && IsClimbing();
	auto TraceWall = [this, World, &Up, bAllowOverhang](const FVector& Start, const FVector& End, FClimbSurfaceMapHit& OutHit)
	{
		++ClimbMapTraceCount; // the rolling ball's cost log compares against it (game.climbing.DebugRollingBall)
		FHitResult Hit;
		if (!RogueSurfaceQuery::LineTraceSingle(World, Hit, Start, End, CLIMB_CHANNEL, ClimbQueryParams) || Hit.bStartPenetrating)
		{
			return false; // nothing there (a hole, past an edge), or the trace began inside geometry
		}
		OutHit.Point = Hit.ImpactPoint;
		OutHit.Normal = Hit.ImpactNormal;
		OutHit.bTouchable = bAllowOverhang || IsTouchableSurface(Hit.ImpactNormal);
		OutHit.UpDot = static_cast<float>(FVector::DotProduct(Hit.ImpactNormal, Up));
		return true;
	};
	OutMap.BuildFromSeedRows(Origin, Normal, GetClimbWallUp(Normal), Settings, Seeds, TraceWall);
}

void URogueCharacterMoverComponent::DrawClimbRollingBallDebug(double BallMs, int32 Sweeps)
{
	// game.climbing.DebugRollingBall: this tick's balls (RefreshCornerProbes rolled each just as far as its corner reading
	// needed), drawn, and their cost logged every 2 s next to the surface map's build.
	UWorld* World = GetWorld();
	const FClimbSurfaceMap& Map = ClimbSurfaceMap;
	if (!World || !Map.bValid)
	{
		return;
	}
	const FClimbRollingBallRow (&Rows)[2] = ClimbBallRows; // [0] = left, [1] = right
	const double Radius = FMath::Max(Rows[0].GetRadius(), Rows[1].GetRadius());
	const double LongStep = FMath::Min(static_cast<double>(Profile().RollingBall.ClimbBallStep), 0.9 * Radius);
	const double ShortStep = FMath::Clamp(static_cast<double>(Profile().RollingBall.ClimbBallMinStep), 1.0, LongStep);

	// A step that turns at least this much is part of a bend; bends are runs of such steps turning the same way.
	static constexpr double BendStepDegrees = 8.0;
	// The net turn is also measured over every stretch a body width long (cm of the centre's path) - the corner's window.
	const double BodyWindow = Profile().Corner.CornerBodyWindow;

#if ENABLE_DRAW_DEBUG
	{
		const FColor PathColor(0, 220, 255);    // cyan: the ball's centre path, the balls after a long step
		const FColor ShortStepColor(40, 110, 255); // blue: the balls after a short step (refined near a bend)
		const FColor ContactColor(160, 120, 255); // purple: where it touches
		const FColor ConcaveColor(255, 140, 0);   // orange: a concave bend (an inner crease)
		const FColor ConvexColor(255, 60, 200);   // magenta: a convex bend (over an edge)
		for (const FClimbRollingBallRow& Row : Rows)
		{
			for (int32 Index = 0; Index < Row.Samples.Num(); ++Index)
			{
				const FClimbRollingBallSample& Sample = Row.Samples[Index];
				if (Index > 0)
				{
					DrawDebugLine(World, Row.Samples[Index - 1].Center, Sample.Center, PathColor, false, -1.0f, 0, 1.0f);
				}
				const bool bBend = FMath::Abs(Sample.StepTurn) >= BendStepDegrees;
				const FColor Color = !bBend ? ContactColor : (Sample.StepTurn > 0.0 ? ConcaveColor : ConvexColor);
				DrawDebugPoint(World, Sample.Contact, bBend ? 10.0f : 6.0f, Color, false, -1.0f, 0);
				DrawDebugLine(World, Sample.Contact, Sample.Center, Color, false, -1.0f, 0, 0.0f);
				// Every ball (the start once): the spacing shows the adaptive steps.
				if (Index > 0 || &Row == &Rows[0])
				{
					const bool bShortStep = Index > 0 && Sample.StepLength < LongStep - 0.01;
					const FVector Tangent = FVector::CrossProduct(Sample.BallNormal, Map.Up).GetSafeNormal();
					DrawDebugCircle(World, Sample.Center, static_cast<float>(Radius), 24, bShortStep ? ShortStepColor : PathColor,
						false, -1.0f, 0, 0.0f, Tangent, Sample.BallNormal, false);
				}
			}
		}
	}
#endif

	// The cost, accumulated and logged every 2 s of climbing (a gap of more than half a second starts a fresh window).
	const double NowMs = LastPreSimTimeMs;
	if (RollingBallTicks == 0 || NowMs - RollingBallLastRunMs > 500.0 || NowMs < RollingBallWindowStartMs)
	{
		RollingBallTicks = 0;
		RollingBallMapMsSum = RollingBallMapMsMax = 0.0;
		RollingBallMsSum = RollingBallMsMax = 0.0;
		RollingBallMapTracesSum = RollingBallSweepsSum = 0;
		RollingBallWindowStartMs = NowMs;
	}
	RollingBallLastRunMs = NowMs;
	++RollingBallTicks;
	RollingBallMapMsSum += LastClimbMapBuildMs;
	RollingBallMapMsMax = FMath::Max(RollingBallMapMsMax, LastClimbMapBuildMs);
	RollingBallMsSum += BallMs;
	RollingBallMsMax = FMath::Max(RollingBallMsMax, BallMs);
	RollingBallMapTracesSum += LastClimbMapTraces;
	RollingBallSweepsSum += Sweeps;
	if (NowMs - RollingBallWindowStartMs < 2000.0)
	{
		return;
	}

	// One side, from this tick: how far it rolled and why it stopped, its net turn, the largest net turn within a body width,
	// and its bends (runs of steps turning the same way, at the centre's path distance where each starts).
	auto DescribeRow = [BodyWindow](const FClimbRollingBallRow& Row)
	{
		if (Row.Samples.Num() == 0)
		{
			return FString(TEXT("not rolled this tick (the stick isn't heading this way, or no hand seed)"));
		}
		FString Bends;
		double RunTurn = 0.0;
		double RunStart = 0.0;
		int32 RunSteps = 0;
		auto Flush = [&Bends, &RunTurn, &RunStart, &RunSteps]()
		{
			if (RunSteps > 0 && FMath::Abs(RunTurn) >= 15.0)
			{
				Bends += FString::Printf(TEXT(" %s %+.0f deg at %.0f cm (%d step%s);"), RunTurn > 0.0 ? TEXT("concave") : TEXT("convex"),
					RunTurn, RunStart, RunSteps, RunSteps == 1 ? TEXT("") : TEXT("s"));
			}
			RunTurn = 0.0;
			RunSteps = 0;
		};
		for (int32 Index = 1; Index < Row.Samples.Num(); ++Index)
		{
			const double StepTurn = Row.Samples[Index].StepTurn;
			const bool bBend = FMath::Abs(StepTurn) >= BendStepDegrees;
			if (bBend && RunSteps > 0 && (StepTurn > 0.0) == (RunTurn > 0.0))
			{
				RunTurn += StepTurn;
				++RunSteps;
				continue;
			}
			Flush();
			if (bBend)
			{
				RunStart = Row.Samples[Index - 1].Distance;
				RunTurn = StepTurn;
				RunSteps = 1;
			}
		}
		Flush();

		double WindowTurn = 0.0;
		for (int32 First = 0; First < Row.Samples.Num(); ++First)
		{
			for (int32 Last = First + 1; Last < Row.Samples.Num() && Row.Samples[Last].Distance - Row.Samples[First].Distance <= BodyWindow; ++Last)
			{
				WindowTurn = FMath::Max(WindowTurn, FMath::Abs(Row.Samples[Last].Turn - Row.Samples[First].Turn));
			}
		}
		int32 RoughSteps = 0; // steps that turned past the smooth limit (each makes the next step short)
		for (int32 Index = 1; Index < Row.Samples.Num(); ++Index)
		{
			RoughSteps += Row.Samples[Index].bSmooth ? 0 : 1;
		}
		const FClimbRollingBallSample& End = Row.Samples.Last();
		return FString::Printf(TEXT("%.0f cm (%s), %d steps (%d not smooth), %d sweeps, net turn %+.0f deg, most within %.0f cm %.0f deg; bends:%s"),
			End.Distance, FClimbRollingBallRow::StopName(Row.Stop), Row.Samples.Num() - 1, RoughSteps, Row.Sweeps, End.Turn,
			BodyWindow, WindowTurn, Bends.IsEmpty() ? TEXT(" none") : *Bends);
	};

	const double Ticks = static_cast<double>(RollingBallTicks);
	// The map's shape this tick (MakeClimbMapShape): its grid, its reach either side and up / down, and how much the band skipped.
	int32 SkippedCells = 0;
	for (const FClimbSurfaceMapCell& Cell : Map.Cells)
	{
		SkippedCells += Cell.bSkipped ? 1 : 0;
	}
	UE_LOG(LogTemp, Log, TEXT("[RollingBall] %.1f s, %d ticks: surface map build %.3f ms avg, %.3f max (%.0f line traces) | rolling ball, both sides %.3f ms avg, %.3f max (%.0f sweeps) - radius %.0f, step %.0f (%.0f after a bend of %.0f deg+), %.0f / %.0f cm rolled left / right (as far as the corner reading needed)"),
		(NowMs - RollingBallWindowStartMs) / 1000.0, RollingBallTicks, RollingBallMapMsSum / Ticks, RollingBallMapMsMax,
		RollingBallMapTracesSum / Ticks, RollingBallMsSum / Ticks, RollingBallMsMax, RollingBallSweepsSum / Ticks,
		Radius, LongStep, ShortStep, Profile().RollingBall.ClimbBallSmoothDegrees, Rows[0].GetLength(), Rows[1].GetLength());
	UE_LOG(LogTemp, Log, TEXT("[RollingBall]   map (this tick): %d x %d cells, s %.0f .. %.0f, t %.0f .. %.0f cm; %d marched, %d skipped (band columns %d .. %d)"),
		Map.Columns, Map.Rows, Map.Min.X, Map.Max.X, Map.Min.Y, Map.Max.Y, Map.Cells.Num() - SkippedCells, SkippedCells,
		Map.BandFirstColumn, Map.BandLastColumn);
	UE_LOG(LogTemp, Log, TEXT("[RollingBall]   left: %s"), *DescribeRow(Rows[0]));
	UE_LOG(LogTemp, Log, TEXT("[RollingBall]   right: %s"), *DescribeRow(Rows[1]));
	RollingBallTicks = 0; // the next tick starts a fresh window
}

void URogueCharacterMoverComponent::DrawClimbSurfaceMapDebug(const FClimbSurfaceMap& Map, bool bSeedRowsFromIdleClip) const
{
#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	if (!World || !Map.bValid || !RogueClimbDebug::IsOn(CVarClimbingDebugSurfaceMap))
	{
		return;
	}
	const FColor SurfaceColor(0, 200, 170);    // teal: the surface found (marched from the hand seed)
	const FColor FeetSeedColor(170, 210, 60);  // olive: marched from the FEET seed - the hands couldn't reach it (past a ledge / gap)
	const FColor WalkableColor(120, 220, 255); // sky-blue dot: a walkable lean (no steeper than MantleMaxWalkableSlopeDegrees) - recorded, not a stop
	const FColor CeilingColor(255, 90, 200);   // pink dot: a ceiling (not touchable) - recorded, not a stop
	const FColor BehindColor(255, 140, 0);     // orange: the cell sits behind its flat-wall spot - a flat-wall pose floats here
	const FColor InFrontColor(60, 140, 255);   // blue: it sits in front - a flat-wall pose would sink in
	const FColor PlaneColor(150, 150, 150);
	const bool bContactMap = &Map == &ForcedHang.ContactMap;
	const bool bSeedRows = !bContactMap && Map.HandRow != INDEX_NONE;
	// Draw LIFTED off the surface (ClimbSurfaceMapDrawLift, 2 cm): a cell point sits exactly on the wall, and the
	// wireframe line between two cells is a chord that passes inside a convex curve (by spacing^2 / 8R) or through a bump
	// between them. Cells lift along their own normal; flat-wall draws along the plane normal. The gaps are measured unlifted.
	const double Lift = ClimbSurfaceMapDrawLift;
	const FVector PlaneLift = Map.Normal * Lift;
	auto LiftedCellPoint = [&Map, Lift](int32 Column, int32 Row)
	{
		const FClimbSurfaceMapCell& Cell = Map.Cell(Column, Row);
		return Cell.Point + Cell.Normal * Lift;
	};
	int32 NumValid = 0;
	double MinGap = TNumericLimits<double>::Max();
	double MaxGap = TNumericLimits<double>::Lowest();
	for (int32 Row = 0; Row < Map.Rows; ++Row)
	{
		for (int32 Column = 0; Column < Map.Columns; ++Column)
		{
			const FClimbSurfaceMapCell& Cell = Map.Cell(Column, Row);
			// The cell's FLAT-wall spot: where the clip's pose has a point with this (s, t) as its (u, v).
			const FVector OnPlane = Map.PlanePoint(Map.CellUV(Column, Row));
			if (!Cell.bValid)
			{
				// Red = a hole (marched, nothing there); small grey = skipped (outside the body band - unknown, not a hole).
				DrawDebugPoint(World, OnPlane + PlaneLift, Cell.bSkipped ? 3.0f : 6.0f, Cell.bSkipped ? FColor(110, 110, 110) : FColor::Red,
					false, -1.0f, 0);
				continue;
			}
			++NumValid;
			const double Gap = -Map.HeightAbovePlane(Cell.Point);  // > 0 = behind the flat wall
			MinGap = FMath::Min(MinGap, Gap);
			MaxGap = FMath::Max(MaxGap, Gap);
			const FVector Surface = LiftedCellPoint(Column, Row);
			const FColor CellColor = Cell.bFromFeetSeed ? FeetSeedColor : SurfaceColor;
			// The dot carries the cell's CLASS (the wireframe its seed): a walkable or a ceiling lean is recorded, not a stop.
			const FColor DotColor = (!Cell.bTouchable || Cell.UpDot <= -FMath::Cos(FMath::DegreesToRadians(Profile().Ceiling.ClimbCeilingSlopeDegrees))) ? CeilingColor : (Cell.UpDot >= GetMantleWalkableDot() ? WalkableColor : CellColor);
			DrawDebugPoint(World, Surface, 6.0f, DotColor, false, -1.0f, 0);
			DrawDebugLine(World, Surface, Surface + Cell.Normal * 6.0f, CellColor, false, -1.0f, 0, 0.5f);
			// Flat spot -> surface cell: how the warp moves the clip's pose here (round a curve it also slides sideways).
			if (FVector::DistSquared(OnPlane, Cell.Point) > 1.0)
			{
				DrawDebugLine(World, OnPlane + PlaneLift, Surface, Gap > 0.0 ? BehindColor : InFrontColor, false, -1.0f, 0, 1.0f);
			}
			// The seed rows' own segments are drawn thicker. A STEP between two cells (a riser the march stepped over, or a step
			// down it landed on: FClimbSurfaceMap::StepBetween) is amber, with its height at the middle.
			const bool bSeedRow = bSeedRows && (Row == Map.HandRow || Row == Map.FeetRow);
			auto DrawLink = [&](int32 OtherColumn, int32 OtherRow, float Thickness)
			{
				const FClimbSurfaceMapCell& Other = Map.Cell(OtherColumn, OtherRow);
				const FVector OtherSurface = LiftedCellPoint(OtherColumn, OtherRow);
				const double Step = FClimbSurfaceMap::StepBetween(Cell.Point, Cell.Normal, Other.Point, Other.Normal);
				if (FMath::Abs(Step) > 2.0)
				{
					const FColor StepColor(255, 190, 40);
					DrawDebugLine(World, Surface, OtherSurface, StepColor, false, -1.0f, 0, 2.0f);
					DrawDebugString(World, 0.5 * (Surface + OtherSurface), FString::Printf(TEXT("step %.0f"), FMath::Abs(Step)),
						nullptr, StepColor, -1.0f, false, 0.9f);
				}
				else
				{
					DrawDebugLine(World, Surface, OtherSurface, CellColor, false, -1.0f, 0, Thickness);
				}
			};
			if (Column + 1 < Map.Columns && Map.Cell(Column + 1, Row).bValid)
			{
				DrawLink(Column + 1, Row, bSeedRow ? 2.0f : 0.5f);
			}
			if (Row + 1 < Map.Rows && Map.Cell(Column, Row + 1).bValid)
			{
				DrawLink(Column, Row + 1, 0.5f);
			}
		}
	}

	// The seed rows: a label at each row's left end, and a white ring on each seed's cell (the feet seed's when it found wall).
	if (bSeedRows)
	{
		const TCHAR* Source = bSeedRowsFromIdleClip ? TEXT("idle clip") : TEXT("fallback height");
		const FVector HandLabel = Map.PlanePoint(Map.CellUV(0, Map.HandRow)) + PlaneLift
			- Map.Right * 15.0;
		const int32 Holds = Map.CountHandRowCells(Profile().Detection.ClimbHandWindowHalfWidth);
		const FString Lip = (Map.HandRowDrop > 0.5f) ? FString::Printf(TEXT(", on a lip %.0f cm below"), Map.HandRowDrop) : FString();
		DrawDebugString(World, HandLabel, FString::Printf(TEXT("hand row (%s%s): %d hold(s)"), Source, *Lip, Holds),
			nullptr, Holds >= Profile().Detection.ClimbHandRowMinCells ? FColor::White : FColor::Red, -1.0f, false, 1.0f);
		if (Map.FeetRow != INDEX_NONE)
		{
			const FVector FeetLabel = Map.PlanePoint(Map.CellUV(0, Map.FeetRow)) + PlaneLift
				- Map.Right * 15.0;
			const bool bFeetWall = Map.FeetSeedCell != INDEX_NONE;
			DrawDebugString(World, FeetLabel, FString::Printf(TEXT("feet row (%s): %s"), Source,
				bFeetWall ? TEXT("braced") : TEXT("hanging")), nullptr, bFeetWall ? FColor::White : FColor::Orange, -1.0f, false, 1.0f);
			if (Map.Cells.IsValidIndex(Map.FeetSeedCell))
			{
				const FClimbSurfaceMapCell& FeetSeed = Map.Cells[Map.FeetSeedCell];
				DrawDebugCircle(World, FeetSeed.Point + FeetSeed.Normal * (Lift + 0.5), 5.0f, 12, FColor::White, false, -1.0f, 0, 0.8f,
					Map.Right, FVector::CrossProduct(FeetSeed.Normal, Map.Right).GetSafeNormal(), false);
			}
		}
	}

	// The flat wall's outline (the grid's extent laid flat on the frame's plane) and a readout of the gap range.
	const FVector Corners[4] = {
		Map.PlanePoint(Map.Min) + PlaneLift,
		Map.PlanePoint(FVector2D(Map.Max.X, Map.Min.Y)) + PlaneLift,
		Map.PlanePoint(Map.Max) + PlaneLift,
		Map.PlanePoint(FVector2D(Map.Min.X, Map.Max.Y)) + PlaneLift };
	for (int32 Index = 0; Index < 4; ++Index)
	{
		DrawDebugLine(World, Corners[Index], Corners[(Index + 1) % 4], PlaneColor, false, -1.0f, 0, 0.5f);
	}
	// The start cell (the hand seed): a white ring (the march grew from here), just above its lifted point.
	if (Map.Cells.IsValidIndex(Map.StartCell))
	{
		const FClimbSurfaceMapCell& Start = Map.Cells[Map.StartCell];
		DrawDebugCircle(World, Start.Point + Start.Normal * (Lift + 0.5), 5.0f, 12, FColor::White, false, -1.0f, 0, 0.8f,
			Map.Right, FVector::CrossProduct(Start.Normal, Map.Right).GetSafeNormal(), false);
	}
	const FString Readout = NumValid > 0
		? FString::Printf(TEXT("%s %d/%d cells, gap to the flat wall %+.0f .. %+.0f cm"), bContactMap ? TEXT("forced hang") : TEXT("surface map"),
			NumValid, Map.Cells.Num(), MinGap, MaxGap)
		: FString::Printf(TEXT("surface map 0/%d cells - no hold at the hand row"), Map.Cells.Num());
	DrawDebugString(World, Corners[2] + Map.Normal * 10.0f, Readout, nullptr, FColor::White, -1.0f, false, 1.0f);
#endif
}

bool URogueCharacterMoverComponent::GetClimbSeedRowHeights(double& OutHandHeight, double& OutFeetHeight) const
{
	const auto& SurfaceMapSettings = Profile().SurfaceMap;
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	const auto& LimbSetupSettings = Profile().LimbSetup;
	// Where the idle clip holds: the average of its two baked hand holds / foot holds (each limb's first plant - the idle clip
	// holds every limb for the whole loop), placed by the mesh's CURRENT transform and measured from the capsule centre along
	// the CAPSULE's up - the body's own axis, so the heights hold for any pose (the capsule turned to a face is turned to its up).
	// Static data riding the capsule, not the live pose - which depends on the very decisions these rows drive.
	// The fallbacks are from the walking body's centre: less the capsule's offset, from the capsule centre (the baked heights
	// below are measured off the live mesh, so they already are).
	OutHandHeight = SurfaceMapSettings.ClimbHandRowFallbackHeight - ClimbCapsuleShift;
	OutFeetHeight = SurfaceMapSettings.ClimbFeetRowFallbackHeight - ClimbCapsuleShift;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	const USceneComponent* Updated = GetUpdatedComponent();
	if (!Mesh || !BracedClimbingSettings.ClimbIdleClip || !Updated)
	{
		return false;
	}
	const FVector Center = Updated->GetComponentLocation();
	const FVector BodyUp = Updated->GetUpVector();
	// The mantle can still be visually upright or outside the edge as the capsule
	// takes the catch pose. Seed the map from the secured pose throughout that blend.
	const FTransform MeshXform = HasForcedHangCatch() || HangTransfer.Active()
		? GetBaseVisualComponentTransform() * Updated->GetComponentTransform() : Mesh->GetComponentTransform();
	auto AverageHeight = [&](FName LimbA, FName LimbB, double& OutHeight)
	{
		const FRogueClimbLimbContact* A = GetLimbContact(BracedClimbingSettings.ClimbIdleClip, LimbA);
		const FRogueClimbLimbContact* B = GetLimbContact(BracedClimbingSettings.ClimbIdleClip, LimbB);
		if (!A || !B || A->Plants.Num() == 0 || B->Plants.Num() == 0)
		{
			return false;
		}
		const FVector Mid = 0.5 * (MeshXform.TransformPosition(A->Plants[0].Landing.GetLocation())
			+ MeshXform.TransformPosition(B->Plants[0].Landing.GetLocation()));
		OutHeight = FVector::DotProduct(Mid - Center, BodyUp);
		return true;
	};
	double HandHeight = 0.0;
	double FeetHeight = 0.0;
	if (!AverageHeight(LimbSetupSettings.LeftHandStanceCurveName, LimbSetupSettings.RightHandStanceCurveName, HandHeight)
		|| !AverageHeight(LimbSetupSettings.LeftFootStanceCurveName, LimbSetupSettings.RightFootStanceCurveName, FeetHeight))
	{
		return false; // keep both fallbacks: a half-baked idle clip shouldn't mix the two sources
	}
	OutHandHeight = HandHeight;
	OutFeetHeight = FeetHeight;
	return true;
}

bool URogueCharacterMoverComponent::SampleClimbStrip(const FVector2D& Offset, FVector& OutNormal, FVector& OutPoint, FVector2D& OutMeanUV) const
{
	const auto& ClimbFrameSettings = Profile().ClimbFrame;
	// THE STRIP: the body's column (+- ClimbFrameStripHalfWidth), from the feet row up to the hand row - the whole body, so the
	// capsule's tilt fits the hands and the feet - shifted by Offset in (s, t) (the stride check samples it at a destination).
	// A sample every half cell, weighted by its coverage: a hole (a gap at the waist, the void under a hang) carries no
	// weight, so in a hang the normal is the hands' alone. The bilinear samples ride the body, so the normal moves
	// continuously as it climbs.
	const FClimbSurfaceMap& Map = ClimbSurfaceMap;
	if (!Map.bValid || Map.StartCell == INDEX_NONE || Map.HandRow == INDEX_NONE)
	{
		return false;
	}
	const FVector2D Step = Map.Spacing();
	const double TopT = Map.CellUV(0, Map.HandRow).Y + Offset.Y;
	const double BottomT = ((Map.FeetRow != INDEX_NONE) ? Map.CellUV(0, Map.FeetRow).Y : Map.CellUV(0, Map.HandRow).Y) + Offset.Y;
	const int32 NumT = (TopT > BottomT) ? FMath::CeilToInt32((TopT - BottomT) / (0.5 * Step.Y)) + 1 : 1;
	const double HalfWidth = FMath::Max(0.0f, ClimbFrameSettings.ClimbFrameStripHalfWidth);
	const int32 NumSideSteps = (HalfWidth > 0.0) ? FMath::Max(1, FMath::CeilToInt32(HalfWidth / (0.5 * Step.X))) : 0;

#if ENABLE_DRAW_DEBUG
	// White dots = the strip's samples (bigger = more coverage) - for the body's own strip only.
	UWorld* World = GetWorld();
	const bool bDraw = Offset.IsNearlyZero() && World && RogueClimbDebug::IsOn(CVarClimbingDebugSurfaceMap);
	const double Lift = ClimbSurfaceMapDrawLift;
#endif
	FVector NormalSum = FVector::ZeroVector;
	FVector PointSum = FVector::ZeroVector;
	FVector2D UVSum = FVector2D::ZeroVector;
	double WeightSum = 0.0;
	for (int32 IndexT = 0; IndexT < NumT; ++IndexT)
	{
		const double T = (NumT > 1) ? FMath::Lerp(BottomT, TopT, static_cast<double>(IndexT) / (NumT - 1)) : TopT;
		for (int32 IndexS = -NumSideSteps; IndexS <= NumSideSteps; ++IndexS)
		{
			const double S = Offset.X + ((NumSideSteps > 0) ? HalfWidth * IndexS / NumSideSteps : 0.0);
			FVector Point;
			FVector SurfaceNormal;
			double Coverage = 0.0;
			if (Map.Sample(FVector2D(S, T), Point, SurfaceNormal, &Coverage) && Coverage > UE_KINDA_SMALL_NUMBER)
			{
				// The surface's shape, not the triangle under the sample (bClimbFrameShapeNormals): a faceted mesh's traced
				// normal steps at every edge.
				FVector ShapeNormal;
				const bool bShape = ClimbFrameSettings.bClimbFrameShapeNormals && Map.SampleShapeNormal(FVector2D(S, T), ShapeNormal);
				NormalSum += (bShape ? ShapeNormal : SurfaceNormal) * Coverage;
				PointSum += Point * Coverage;
				UVSum += FVector2D(S, T) * Coverage;
				WeightSum += Coverage;
#if ENABLE_DRAW_DEBUG
				if (bDraw)
				{
					DrawDebugPoint(World, Point + SurfaceNormal * Lift, static_cast<float>(2.0 + 3.0 * Coverage), FColor::White, false, -1.0f, 0);
				}
#endif
			}
		}
	}
	OutNormal = NormalSum.GetSafeNormal();
	if (WeightSum <= UE_KINDA_SMALL_NUMBER || OutNormal.IsZero())
	{
		return false;
	}
	OutPoint = PointSum / WeightSum;
	OutMeanUV = UVSum / WeightSum;
	return true;
}

double URogueCharacterMoverComponent::ComputeClimbStepClearance(const FVector2D& BodyUV, const FVector& PlanePoint, const FVector& PlaneNormal,
	FVector* OutWorstPoint) const
{
	const auto& ClimbFrameSettings = Profile().ClimbFrame;
	// THE STEP CLEARANCE: what sticks out of the map round the capsule, off the plane the body is held to. The climb capsule
	// lies along the surface's up, so its footprint on the map is a stadium: within its radius of its axis, which runs
	// (half-height - radius) each way of the body along t. Its wall side sits (standoff - radius) off the plane: a cell rising
	// past that, less the fit skin, pushes the body out by the excess. Outside the footprint a cell counts less with its
	// distance from it (a ClimbStepOverMaxDepth step counts nothing ClimbStepClearanceLead away), so the body moves out as a
	// step nears, not as it hits. Conservative: the whole footprint counts as the capsule's nearest side (a concave curve can
	// push it out a few cm early). The cells themselves, not bilinear samples: a step's top is exact at its cells.
	const FClimbSurfaceMap& Map = ClimbSurfaceMap;
	if (OutWorstPoint)
	{
		*OutWorstPoint = PlanePoint;
	}
	const FVector N = PlaneNormal.GetSafeNormal();
	if (!Map.bValid || Map.Cells.Num() != Map.Columns * Map.Rows || N.IsZero() || ClimbFrameSettings.ClimbStepOverMaxDepth <= 0.0f)
	{
		return 0.0;
	}
	float CapR = 0.0f;
	float CapHH = 0.0f;
	GetClimbCapsuleSize(CapR, CapHH);
	const double Radius = CapR;
	const double AxisHalf = FMath::Max(0.0, static_cast<double>(CapHH) - Radius);
	const double Lead = FMath::Max(0.0f, ClimbFrameSettings.ClimbStepClearanceLead);
	const double MaxDepth = ClimbFrameSettings.ClimbStepOverMaxDepth;
	// The gap the standoff leaves between the capsule's wall side and the plane, less the skin - never below 0, so a flat wall
	// (or one with a standoff no wider than the capsule) never pushes the body out.
	const double Gap = FMath::Max(0.0, static_cast<double>(GetClimbStandoff()) - Radius - Profile().Capsule.ClimbFitSkin);
	constexpr double MinFacingDot = 0.5; // a step's face faces the way the wall does (within 60 deg)

	double Worst = 0.0;
	for (int32 Row = 0; Row < Map.Rows; ++Row)
	{
		for (int32 Column = 0; Column < Map.Columns; ++Column)
		{
			const FClimbSurfaceMapCell& Cell = Map.Cell(Column, Row);
			if (!Cell.bValid || FVector::DotProduct(Cell.Normal, N) < MinFacingDot)
			{
				continue;
			}
			const FVector2D Delta = Map.CellUV(Column, Row) - BodyUV;
			const double AlongAxis = FMath::Max(0.0, FMath::Abs(Delta.Y) - AxisHalf);
			const double Outside = FMath::Max(0.0, FMath::Sqrt(FMath::Square(Delta.X) + FMath::Square(AlongAxis)) - Radius);
			if (Outside > 0.0 && (Lead <= UE_KINDA_SMALL_NUMBER || Outside >= Lead))
			{
				continue; // past the lead: even the deepest step climbed over counts nothing there
			}
			const double Discount = (Outside > 0.0) ? MaxDepth * Outside / Lead : 0.0;
			const double Push = FVector::DotProduct(Cell.Point - PlanePoint, N) - Discount - Gap;
			if (Push > Worst)
			{
				Worst = Push;
				if (OutWorstPoint)
				{
					*OutWorstPoint = Cell.Point;
				}
			}
		}
	}
	return FMath::Min(Worst, MaxDepth);
}

bool URogueCharacterMoverComponent::RefreshClimbFrame()
{
	const auto& ClimbFrameSettings = Profile().ClimbFrame;
	const USceneComponent* Updated = GetUpdatedComponent();
	const FClimbSurfaceMap& Map = ClimbSurfaceMap;
	const bool bHadFrame = bClimbFrameValid;
	bClimbFrameValid = false;
	bClimbFramePointUnderBody = false;
	FVector StripNormal;
	FVector StripPoint;
	FVector2D StripUV;
	if (!Updated || !SampleClimbStrip(FVector2D::ZeroVector, StripNormal, StripPoint, StripUV))
	{
		return false; // no surface along the body's strip (no hold at the hand row): no frame
	}
	const FVector Center = Updated->GetComponentLocation();

	// Light smoothing for faceted meshes (ClimbFrameNormalSmoothingSpeed): eased from last tick's frame, raw on the first tick.
	FVector FrameNormal = StripNormal;
	if (bHadFrame && ClimbFrameSettings.ClimbFrameNormalSmoothingSpeed > 0.0f && LastPreSimDeltaSeconds > 0.0f)
	{
		FrameNormal = FMath::VInterpTo(ClimbFrameNormal, StripNormal, LastPreSimDeltaSeconds, ClimbFrameSettings.ClimbFrameNormalSmoothingSpeed).GetSafeNormal();
		if (FrameNormal.IsZero())
		{
			FrameNormal = StripNormal;
		}
	}

	// THE POINT: the real surface under the body (the standoff's reference) - not an average of points, which sits inside a
	// curve and jumps in depth when a cell drops. Where there's no surface under the body (a hole at the waist, a hang), the
	// strip's covered surface instead: the hands and feet, or the hands alone. Blended on the coverage under the body, so the
	// standoff's target doesn't jump as the body crosses a wall's edge.
	// The move direction looks ahead from the same spot (GetClimbMoveBasis): the body's (s, t), or the strip's covered middle.
	FVector FramePoint = StripPoint;
	ClimbMoveReferenceUV = StripUV;
	FVector2D BodyUV;
	const bool bBodyOnMap = Map.Locate(Center, BodyUV);
	{
		FVector UnderPoint;
		FVector UnderNormal;
		double UnderCoverage = 0.0;
		if (bBodyOnMap && Map.Sample(BodyUV, UnderPoint, UnderNormal, &UnderCoverage))
		{
			const double UnderWeight = FMath::SmoothStep(0.25, 0.75, UnderCoverage);
			FramePoint = FMath::Lerp(FramePoint, UnderPoint, UnderWeight);
			ClimbMoveReferenceUV = FMath::Lerp(ClimbMoveReferenceUV, BodyUV, UnderWeight);
			bClimbFramePointUnderBody = UnderWeight >= 0.5;
		}
	}

	// THE STEP CLEARANCE (Option 2): a step sticking out round the body - one the map stepped over - holds it that much farther
	// out than the standoff (GetClimbBodyStandoff), eased in as the step nears. Off the plane the body is held to: over a step's
	// top the frame point is on it already, so only what still rises past it counts.
	ClimbStepClearance = bBodyOnMap ? static_cast<float>(ComputeClimbStepClearance(BodyUV, FramePoint, FrameNormal, &ClimbStepClearancePoint)) : 0.0f;

	// The carry already rotated both vectors. Only transport the remaining bend measured by the new strip.
	if (bHadFrame && bClimbUpValid && Profile().Detection.bAlignToClimbSurface)
	{
		ClimbUp = RogueClimbOrientation::TransportUp(ClimbUp, ClimbFrameNormal, FrameNormal);
	}
	ClimbFrameNormal = FrameNormal;
	ClimbFrameLocation = FramePoint;
	bClimbFrameValid = true;
	// Every climb consumer (the climb mode's standoff and tilt, the probes, the pins, the weight shift, ...) reads the caches.
	ClimbDominantSurfaceNormalCache = FrameNormal;
	ClimbDominantSurfaceLocationCache = FramePoint;
	// The map's flat frame becomes this frame: the plane the capsule turns to this tick, so the one the clip's pose is read in -
	// moved out by the step clearance, so the clip's wall (the standoff in front of the body) still lands on the surface.
	ClimbSurfaceMap.Rebase(Center - FrameNormal * (FVector::DotProduct(Center - FramePoint, FrameNormal) - ClimbStepClearance), FrameNormal,
		GetClimbWallUp(FrameNormal));

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugSurfaceMap) && GetWorld())
	{
		// The frame arrow from its point: white = the surface under the body, orange = the strip's surface (nothing under the
		// body), red = a lean the body can't climb at (walkable, or overhanging past MaxWallTiltFromVerticalDegrees). The label
		// gives the lean from vertical: + a slab (facing up), - an overhang (facing down).
		UWorld* World = GetWorld();
		const double Lift = ClimbSurfaceMapDrawLift;
		const bool bLeanOk = IsClimbableLean(FrameNormal, IsClimbing());
		const FColor FrameColor = !bLeanOk ? FColor::Red : (bClimbFramePointUnderBody ? FColor::White : FColor::Orange);
		const FVector ArrowStart = FramePoint + FrameNormal * Lift;
		DrawDebugSphere(World, ArrowStart, 3.0f, 8, FrameColor, false, -1.0f, 0, 0.8f);
		DrawDebugDirectionalArrow(World, ArrowStart, ArrowStart + FrameNormal * 40.0f, 8.0f, FrameColor, false, -1.0f, 0, 1.5f);
		const double LeanDegrees = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(FrameNormal, GetUpDirection()), -1.0, 1.0)));
		DrawDebugString(World, ArrowStart + FrameNormal * 42.0f, FString::Printf(TEXT("climb frame (%s), lean %+.0f deg"),
			bClimbFramePointUnderBody ? TEXT("surface under the body") : TEXT("strip, nothing under the body"), LeanDegrees),
			nullptr, FrameColor, -1.0f, false, 1.0f);
		if (ClimbStepClearance > 0.5f)
		{
			// The step clearance: yellow = from the frame point out by the clearance, and the cell that set it.
			const FVector ClearanceEnd = ArrowStart + FrameNormal * ClimbStepClearance;
			DrawDebugLine(World, ArrowStart, ClearanceEnd, FColor::Yellow, false, -1.0f, 0, 3.0f);
			DrawDebugSphere(World, ClimbStepClearancePoint + FrameNormal * Lift, 4.0f, 8, FColor::Yellow, false, -1.0f, 0, 1.0f);
			DrawDebugLine(World, ClimbStepClearancePoint + FrameNormal * Lift, ClearanceEnd, FColor::Yellow, false, -1.0f, 0, 0.5f);
			DrawDebugString(World, ClearanceEnd - FrameNormal * 6.0f, FString::Printf(TEXT("step clearance %.0f cm"), ClimbStepClearance),
				nullptr, FColor::Yellow, -1.0f, false, 1.0f);
		}
	}
#endif
	return true;
}

bool URogueCharacterMoverComponent::GetClimbMoveBasis(const FVector2D& StickUpRight, FVector& OutWallUp, FVector& OutWallRight) const
{
	const auto& ClimbFrameSettings = Profile().ClimbFrame;
	bClimbMoveBasisValid = false;
	const FClimbSurfaceMap& Map = ClimbSurfaceMap;
	if (!bClimbFrameValid || !Map.bValid || Map.StartCell == INDEX_NONE)
	{
		return false;
	}

	// Where the body is heading: from its spot on the map, ClimbMoveLookahead cm along the surface in the stick's direction
	// ((s, t) = (right, up)). No stick = the body's own spot.
	const FVector2D Heading = FVector2D(StickUpRight.Y, StickUpRight.X).GetSafeNormal();
	const FVector2D AheadUV = ClimbMoveReferenceUV + Heading * FMath::Max(0.0f, ClimbFrameSettings.ClimbMoveLookahead);

	// The surface's normal there, blended back to the frame's as the surface runs out (past the wall's edge, over a hole): the
	// map's flat frame IS the climb frame (RefreshClimbFrame rebased it), so no surface = exactly the plane's basis.
	FVector AheadPoint = Map.PlanePoint(AheadUV);
	FVector MoveNormal = Map.Normal;
	double Coverage = 0.0;
	FVector SurfaceNormal;
	if (Map.Sample(AheadUV, AheadPoint, SurfaceNormal, &Coverage))
	{
		// The surface's shape ahead, not the facet the point lands on (bClimbFrameShapeNormals) - else the direction kinks by a
		// facet's angle at every edge of a faceted mesh.
		FVector ShapeNormal;
		if (ClimbFrameSettings.bClimbFrameShapeNormals && Map.SampleShapeNormal(AheadUV, ShapeNormal))
		{
			SurfaceNormal = ShapeNormal;
		}
		MoveNormal = FMath::Lerp(Map.Normal, SurfaceNormal, FMath::Clamp(Coverage, 0.0, 1.0)).GetSafeNormal();
		if (MoveNormal.IsZero())
		{
			MoveNormal = Map.Normal;
		}
	}

	// The frame's up / right turned onto that tangent plane by the minimal rotation: round a vertical cylinder right wraps round
	// it and up stays up; up a bulge, up tips with the surface.
	FVector SurfaceRight;
	FVector SurfaceUp;
	Map.TangentsAt(MoveNormal, SurfaceRight, SurfaceUp);
	if (SurfaceRight.IsNearlyZero() || SurfaceUp.IsNearlyZero())
	{
		return false;
	}
	OutWallUp = SurfaceUp;
	OutWallRight = SurfaceRight;
	ClimbMoveBasisUp = SurfaceUp;
	ClimbMoveBasisRight = SurfaceRight;
	bClimbMoveBasisValid = true;

#if ENABLE_DRAW_DEBUG
	// Light yellow: where the move direction was read (a dot on the surface ahead) and the direction the body moves along, from
	// the frame's point (a lone dot = no stick).
	if (RogueClimbDebug::IsOn(CVarClimbingDebugSurfaceMap) && GetWorld())
	{
		const FColor MoveColor(255, 230, 120);
		const double Lift = ClimbSurfaceMapDrawLift;
		DrawDebugPoint(GetWorld(), AheadPoint + MoveNormal * Lift, 8.0f, MoveColor, false, -1.0f, 0);
		const FVector Move = SurfaceUp * StickUpRight.X + SurfaceRight * StickUpRight.Y;
		if (!Move.IsNearlyZero())
		{
			const FVector From = ClimbFrameLocation + ClimbFrameNormal * (Lift + 2.0);
			DrawDebugDirectionalArrow(GetWorld(), From, From + Move.GetClampedToMaxSize(1.0) * 35.0f, 6.0f, MoveColor, false, -1.0f, 0, 1.5f);
		}
	}
#endif
	return true;
}

bool URogueCharacterMoverComponent::GetLastClimbMoveBasis(FVector& OutWallUp, FVector& OutWallRight) const
{
	if (!bClimbMoveBasisValid)
	{
		return false;
	}
	OutWallUp = ClimbMoveBasisUp;
	OutWallRight = ClimbMoveBasisRight;
	return true;
}

double URogueCharacterMoverComponent::ComputeClimbEntryGap(FVector* OutNearPoint) const
{
	const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(GetUpdatedComponent());
	if (!Capsule || !bClimbFrameValid)
	{
		return TNumericLimits<double>::Max();
	}
	// The capsule as it is now (off the wall: the walking one, upright): the nearer end of its axis to the frame's plane.
	const FVector N = ClimbFrameNormal.GetSafeNormal();
	const double Radius = Capsule->GetScaledCapsuleRadius();
	const double HalfAxis = FMath::Max(static_cast<double>(Capsule->GetScaledCapsuleHalfHeight()) - Radius, 0.0);
	const FVector Center = Capsule->GetComponentLocation();
	const FVector Axis = Capsule->GetUpVector() * HalfAxis;
	const double TopDist = FVector::DotProduct(Center + Axis - ClimbFrameLocation, N);
	const double BottomDist = FVector::DotProduct(Center - Axis - ClimbFrameLocation, N);
	if (OutNearPoint)
	{
		*OutNearPoint = (TopDist < BottomDist) ? Center + Axis : Center - Axis;
	}
	return FMath::Min(TopDist, BottomDist) - Radius;
}

double URogueCharacterMoverComponent::GetClimbEntryProbeReach(double HandHeight) const
{
	const auto& EntrySettings = Profile().Entry;
	const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(GetUpdatedComponent());
	const double Radius = Capsule ? Capsule->GetScaledCapsuleRadius() : 34.0;
	const double HalfAxis = Capsule ? FMath::Max(static_cast<double>(Capsule->GetScaledCapsuleHalfHeight()) - Radius, 0.0) : 54.0;
	// The farthest gap the trigger fires at, plus a margin: the probe should see the wall a little before the body could grab it.
	const double Gap = FMath::Max(EntrySettings.ClimbEntryMaxGap, EntrySettings.ClimbEntryContactGap) + 10.0;
	// A slab leaning back by Tilt: an upright body meets it with the bottom of its axis; the wall at the hand row's height (that
	// far above the bottom) is Rise x tan(Tilt) farther on. Vertical: just gap + radius; an overhang leans in toward the hands.
	const double Tilt = FMath::DegreesToRadians(FMath::Clamp(static_cast<double>(Profile().Detection.MaxWallTiltFromVerticalDegrees), 0.0, 60.0));
	const double Rise = FMath::Max(HandHeight + HalfAxis, 0.0);
	return (Gap + Radius) / FMath::Cos(Tilt) + Rise * FMath::Tan(Tilt);
}

void URogueCharacterMoverComponent::BeginClimbEntry(double SimTimeMs)
{
	bClimbEntryActive = true;
	bClimbEntryArrived = false;
	ClimbEntryStartMs = SimTimeMs;
	bClimbPinsArmed = false;
}

void URogueCharacterMoverComponent::RefreshClimbEntry()
{
	const auto& EntrySettings = Profile().Entry;
	if (!IsClimbing())
	{
		if (!IsInClimbState())
		{
			bClimbEntryActive = false; // the grab didn't hold (or never started): nothing to finish
		}
		return;
	}
	if (!bClimbEntryActive)
	{
		bClimbPinsArmed = true; // a climb with no entry - a hand-off (corner turn, mantle down) - starts at the wall
		return;
	}
	const USceneComponent* Updated = GetUpdatedComponent();
	const double Elapsed = FMath::Max(0.0, (LastPreSimTimeMs - ClimbEntryStartMs) * 0.001);

	// ARRIVED: the capsule is at its standoff off the climb frame (the body's standoff: plus the step clearance, if any).
	double ToGo = 0.0;
	if (Updated && !ClimbDominantSurfaceNormalCache.IsNearlyZero())
	{
		const FVector N = ClimbDominantSurfaceNormalCache.GetSafeNormal();
		ToGo = FVector::DotProduct(Updated->GetComponentLocation() - ClimbDominantSurfaceLocationCache, N) - GetClimbBodyStandoff();
		bClimbEntryArrived |= ToGo <= EntrySettings.ClimbEntryArriveTolerance;
	}

	// THE POSE: the pose curve's value in the final pose - the climb branch's blend weight - when it's on the pose, else the delay.
	bool bPoseReady = Elapsed >= EntrySettings.ClimbEntryIKDelay;
	float PoseWeight = -1.0f;
	if (!EntrySettings.ClimbEntryPoseCurveName.IsNone() && GetStanceCurveValue(EntrySettings.ClimbEntryPoseCurveName, PoseWeight))
	{
		bPoseReady = PoseWeight >= EntrySettings.ClimbEntryIKPoseWeight;
	}
	else
	{
		PoseWeight = -1.0f;
	}

	// Both - or the safety timeout: the limb pins arm.
	const bool bTimedOut = Elapsed >= EntrySettings.ClimbEntryMaxDuration;
	if (!bClimbPinsArmed && ((bClimbEntryArrived && bPoseReady) || bTimedOut))
	{
		bClimbPinsArmed = true;
		bClimbEntryArrived = true;
		if (bTimedOut && RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
		{
			UE_LOG(LogTemp, Log, TEXT("[ClimbEntry] timed out after %.2f s (%.0f cm short of the standoff, pose %s) - the limb IK arms anyway"),
				Elapsed, FMath::Max(ToGo, 0.0), bPoseReady ? TEXT("ready") : TEXT("not ready"));
		}
	}
	// The entry - the brace - ends once the IK has armed AND the input dead zone has passed: the climb takes the stick from
	// the next tick (a key still held just starts the climb, easing in from the brace).
	if (bClimbPinsArmed && Elapsed >= EntrySettings.ClimbEntryInputDeadZone)
	{
		bClimbEntryActive = false;
	}

#if ENABLE_DRAW_DEBUG
	if (bClimbEntryActive && Updated && RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld())
	{
		const FString Pose = (PoseWeight >= 0.0f)
			? FString::Printf(TEXT("%s %.2f / %.2f"), *EntrySettings.ClimbEntryPoseCurveName.ToString(), PoseWeight, EntrySettings.ClimbEntryIKPoseWeight)
			: FString::Printf(TEXT("%.2f / %.2f s"), Elapsed, EntrySettings.ClimbEntryIKDelay);
		DrawDebugString(GetWorld(), Updated->GetComponentLocation() + GetUpDirection() * 100.0f,
			FString::Printf(TEXT("climb entry: %s | limb IK %s | stick in %.2f s"),
				bClimbEntryArrived ? TEXT("at the wall") : *FString::Printf(TEXT("%.0f cm to the wall"), FMath::Max(ToGo, 0.0)),
				bClimbPinsArmed ? TEXT("armed") : *FString::Printf(TEXT("waits: %s"), *Pose),
				FMath::Max(EntrySettings.ClimbEntryInputDeadZone - Elapsed, 0.0)),
			nullptr, FColor::Orange, 0.0f);
	}
#endif
}

void URogueCharacterMoverComponent::RefreshClimbStrideCheck(const FMoverInputCmdContext& InputCmd)
{
	const auto& LimbSetupSettings = Profile().LimbSetup;
	const auto& LimbIKSettings = Profile().LimbIK;
	// The stick as the climb mode reads it (X = up the wall, Y = right): the settled input, including a committed strike's.
	const FCharacterDefaultInputs* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	const FVector Stick = Inputs ? Inputs->GetMoveInput() : FVector::ZeroVector;
	ClimbStrideBlockedSide = 0.0f;
	if (IsHangControllingMove() || !IsClimbing() || !bCanMoveOnWall || IsClimbEntryActive() || FVector2D(Stick.X, Stick.Y).Size() <= Profile().FootIK.FootPlantIdleInputDeadzone)
	{
		// No stride asked for (or a cling / the grab's entry already holds the climb): nothing blocked, and the next press
		// checks afresh.
		bClimbMoveBlocked = false;
		bClimbStrideCheckValid = false;
		ClimbStrideCheckDebug.bHasPose = false;
		return;
	}

	// LATCHED PER HAND SWING: check again when a HAND LETS GO of its hold - its stance curve on the stride's clip (the source of
	// its IK weight) drops below PredictiveLockStanceValue between last tick's playhead and this one - since that's when it
	// matters whether the hold it swings to exists; also when the stick turns to another of the 8 directions, and from idle.
	// So a verdict can't flicker within a swing, and a blocked stride stops before the hand leaves (it settles back on its
	// hold). A clip without hand stance curves is checked again every ClimbStrideFallbackDistance the body moves.
	const int32 Direction = ClimbDirection8(Stick);
	float ClipWeight = 0.0f;
	const UAnimSequence* Clip = GetClimbClipForIntent(CircleToSquare(FVector2D(Stick.X, Stick.Y)), ClipWeight);
	// The playhead: the live move phase, else the LAST one - at idle the clip stands frozen where it stopped (its playrate went
	// to 0 with the push), and that's where it resumes. (Phase 0 there would re-check a blocked stride from another strike,
	// pass, take one strike and block again: a stutter.)
	float Phase01 = 0.0f;
	if (GetClimbMovePhase(Phase01))
	{
		ClimbStrideLastPhase = Phase01;
	}
	const float PhaseTime = Clip ? ClimbStrideLastPhase * Clip->GetPlayLength() : 0.0f;
	const float PrevPhaseTime = ClimbStridePrevPhaseTime;
	ClimbStridePrevPhaseTime = PhaseTime;
	// A hand lifting off: planted (at/above the lock) at last tick's playhead, below it now. Values at the two times, so a
	// lift-off across the loop seam counts too.
	FName LiftingHand = NAME_None;
	bool bHasStance = false;
	if (Clip)
	{
		for (const FName HandId : { LimbSetupSettings.LeftHandStanceCurveName, LimbSetupSettings.RightHandStanceCurveName })
		{
			if (!Clip->HasCurveData(HandId, /*bForceUseRawData*/ false))
			{
				continue;
			}
			bHasStance = true;
			const float Before = EvaluateClipCurve(*Clip, HandId, PrevPhaseTime);
			const float Now = EvaluateClipCurve(*Clip, HandId, PhaseTime);
			if (Before >= LimbIKSettings.PredictiveLockStanceValue && Now < LimbIKSettings.PredictiveLockStanceValue)
			{
				LiftingHand = HandId;
			}
		}
	}
	const FVector Location = GetUpdatedComponent() ? GetUpdatedComponent()->GetComponentLocation() : FVector::ZeroVector;
	const bool bMovedFar = !bHasStance
		&& FVector::DistSquared(Location, ClimbStrideCheckLocation) >= FMath::Square(static_cast<double>(Profile().BracedClimbing.ClimbStrideFallbackDistance));
	const bool bLiftOff = !LiftingHand.IsNone();
	if (!bClimbStrideCheckValid || Direction != ClimbStrideCheckDirection || Clip != ClimbStrideCheckClip.Get() || bLiftOff || bMovedFar)
	{
		const bool bWasBlocked = bClimbStrideCheckValid && bClimbMoveBlocked;
		// At a lift-off it's THAT hand's next hold (the one it swings to) and the body when it plants; otherwise (from idle, a
		// turn) either hand's next hold will do, and the body at the farther one.
		bClimbMoveBlocked = !ValidateClimbStride(Stick, Clip, PhaseTime, bLiftOff ? LiftingHand : NAME_None);
		bClimbStrideCheckValid = true;
		ClimbStrideCheckDirection = Direction;
		ClimbStrideCheckClip = Clip;
		ClimbStrideCheckLocation = Location;
		if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && bClimbMoveBlocked != bWasBlocked)
		{
			const FClimbStrideCheckDebug& Verdict = ClimbStrideCheckDebug;
			UE_LOG(LogTemp, Log, TEXT("[ClimbStride] direction %d%s %s%s%s%s%s%s"), Direction,
				bLiftOff ? *FString::Printf(TEXT(" (%s lifts off)"), *LiftingHand.ToString()) : TEXT(""),
				bClimbMoveBlocked ? TEXT("BLOCKED:") : TEXT("clear"),
				!Verdict.bHandsOk ? TEXT(" no hold to swing to") : TEXT(""),
				!Verdict.bFits ? TEXT(" the capsule doesn't fit") : TEXT(""),
				!Verdict.bLeanOk ? TEXT(" overhangs past MaxWallTiltFromVerticalDegrees") : TEXT(""),
				!Verdict.bTurnOk ? TEXT(" turns past ClimbStrideMaxTurnDegrees") : TEXT(""),
				(Verdict.StepClearance > 0.5) ? *FString::Printf(TEXT(" (over a step: the body %.0f cm farther out there)"), Verdict.StepClearance) : TEXT(""));
		}
	}

	// BLOCKED -> TURN: a blocked stride heading sideways (the corner turn's own side rule: past its threshold and dominant)
	// lets that side's corner probe reach to where the hand row ends (RefreshCornerProbes, CornerBlockedMaxReach) - so a
	// turnable corner the climb stopped short of is offered instead of stalling.
	if (bClimbMoveBlocked && FMath::Abs(Stick.Y) >= Profile().CornerTurn.CornerTurnIntentThreshold && FMath::Abs(Stick.Y) > FMath::Abs(Stick.X))
	{
		ClimbStrideBlockedSide = (Stick.Y > 0.0) ? 1.0f : -1.0f;
	}

#if ENABLE_DRAW_DEBUG
	// The stride's destination, every tick while the stick is held (game.climbing.DebugDraw): the capsule there (green = clear,
	// red = it doesn't fit, orange = it fits but the lean / turn / holds fail) and each hand's predicted hold (green = surface
	// there, red = none).
	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld() && ClimbStrideCheckDebug.bHasPose)
	{
		const FClimbStrideCheckDebug& Verdict = ClimbStrideCheckDebug;
		float CapR = 0.0f;
		float CapHH = 0.0f;
		GetClimbCapsuleSize(CapR, CapHH);
		const FColor GhostColor = !bClimbMoveBlocked ? FColor::Green : (!Verdict.bFits ? FColor::Red : FColor::Orange);
		DrawDebugCapsule(GetWorld(), Verdict.CapsuleCenter, CapHH, CapR, Verdict.CapsuleRotation, GhostColor, false, -1.0f, 0, 0.6f);
		if (Verdict.StepClearance > 0.5)
		{
			DrawDebugString(GetWorld(), Verdict.CapsuleCenter, FString::Printf(TEXT("+%.0f cm step clearance"), Verdict.StepClearance),
				nullptr, FColor::Yellow, -1.0f, false, 1.0f);
		}
		for (const TPair<FVector, bool>& Hold : Verdict.Holds)
		{
			DrawDebugSphere(GetWorld(), Hold.Key, 4.0f, 8, Hold.Value ? FColor::Green : FColor::Red, false, -1.0f, 0, 0.8f);
		}
	}
#endif
}

bool URogueCharacterMoverComponent::ValidateClimbStride(const FVector& StickUpRight, const UAnimSequence* Clip, float PhaseTime,
	FName LeadHand)
{
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	const auto& LimbSetupSettings = Profile().LimbSetup;
	FClimbStrideCheckDebug& Verdict = ClimbStrideCheckDebug;
	Verdict = FClimbStrideCheckDebug();
	const FClimbSurfaceMap& Map = ClimbSurfaceMap;
	const USceneComponent* Updated = GetUpdatedComponent();
	const FVector2D Heading = FVector2D(StickUpRight.Y, StickUpRight.X).GetSafeNormal(); // (s, t) = (right, up)
	if (!Updated || !bClimbFrameValid || !Map.bValid || Map.StartCell == INDEX_NONE || Heading.IsNearlyZero())
	{
		return true; // nothing to judge by: don't block
	}
	const FVector Up = GetUpDirection();
	// Read no farther ahead than the map's lead (ClimbSurfaceMapMoveLead): the hold a hand swings to, and the body there, at most
	// that far on. A longer stride is checked again as each hand lets go, the body closer by then.
	const double Lead = FMath::Max(0.0f, Profile().SurfaceMap.ClimbSurfaceMapMoveLead);

	// --- THE CLIP'S OWN ANSWER: the clip this stick plays (Clip, at PhaseTime), each hand's next hold in it, and how far the
	// body travels until that hand plants (its ClimbDistance advance from the playhead, round the loop). With a LeadHand (the
	// hand lifting off right now) only its hold counts, and the body is checked where it'll be when that hand plants.
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	const float Length = Clip ? Clip->GetPlayLength() : 0.0f;
	const bool bHasDistance = Clip && Length > 0.0f && Clip->HasCurveData(BracedClimbingSettings.ClimbDistanceCurveName, /*bForceUseRawData*/ false);
	auto Travel = [&](float From, float To) -> double
	{
		const double DFrom = EvaluateClipCurve(*Clip, BracedClimbingSettings.ClimbDistanceCurveName, From);
		const double DTo = EvaluateClipCurve(*Clip, BracedClimbingSettings.ClimbDistanceCurveName, To);
		if (To >= From)
		{
			return DTo - DFrom;
		}
		return (EvaluateClipCurve(*Clip, BracedClimbingSettings.ClimbDistanceCurveName, Length) - DFrom) + (DTo - EvaluateClipCurve(*Clip, BracedClimbingSettings.ClimbDistanceCurveName, 0.0));
	};

	double BodyTravel = 0.0;
	int32 HandsChecked = 0;
	int32 HandsOnSurface = 0;
	if (Clip && Mesh && Length > 0.0f)
	{
		const FTransform MeshXform = Mesh->GetComponentTransform();
		for (const FName HandId : { LimbSetupSettings.LeftHandStanceCurveName, LimbSetupSettings.RightHandStanceCurveName })
		{
			if (!LeadHand.IsNone() && HandId != LeadHand)
			{
				continue; // the other hand stays on its hold through this swing
			}
			const FRogueClimbLimbContact* Contact = GetLimbContact(Clip, HandId);
			if (!Contact || Contact->Plants.Num() == 0)
			{
				continue;
			}
			// The next plant: the first at or after the playhead, round the loop (a hand lifting off has just left its last one).
			const FRogueClimbLimbPlant* Next = nullptr;
			float BestDelta = TNumericLimits<float>::Max();
			for (const FRogueClimbLimbPlant& Plant : Contact->Plants)
			{
				float Delta = Plant.PlantTime - PhaseTime;
				if (Delta < 0.0f)
				{
					Delta += Length;
				}
				if (Delta < BestDelta)
				{
					BestDelta = Delta;
					Next = &Plant;
				}
			}
			if (!Next)
			{
				continue;
			}
			const double HandTravel = bHasDistance ? FMath::Max(0.0, Travel(PhaseTime, Next->PlantTime)) : static_cast<double>(BracedClimbingSettings.ClimbStrideFallbackDistance);
			BodyTravel = FMath::Max(BodyTravel, HandTravel);

			// Where it lands: the baked hold on the flat wall now (the in-place clip's landing on today's root), carried along by
			// the body's travel until it plants (at most the lead) - read on the map. Surface there (within half the snap radius,
			// where the warp is full) that a hand may touch = a hold.
			const FVector2D HoldUV = Map.ToUV(MeshXform.TransformPosition(Next->Landing.GetLocation())) + Heading * FMath::Min(HandTravel, Lead);
			FVector2D SurfaceUV = HoldUV;
			double SnapDistance = 0.0;
			bool bHold = Map.FindSurface(HoldUV, SurfaceUV, SnapDistance) && SnapDistance <= 0.5 * Map.SnapRadius;
			FVector HoldPoint = Map.PlanePoint(HoldUV);
			FVector HoldNormal = Map.Normal;
			if (Map.Sample(SurfaceUV, HoldPoint, HoldNormal))
			{
				bHold = bHold && IsTouchableSurface(HoldNormal);
			}
			// THE TOP EDGE: striding UP, a hold past where the wall ENDS (no surface there at all - not a ceiling) takes the edge
			// itself - the first holdable surface below it, down toward the hands. So the climb goes on up to a wall's top (as it
			// always did), where the mantle takes over, instead of stopping a stride short of the mantle's height band.
			if (!bHold && Heading.Y > 0.5 && Map.HandRow != INDEX_NONE && !Map.IsOnSurface(HoldUV))
			{
				const double HandT = Map.CellUV(0, Map.HandRow).Y;
				const double StepT = FMath::Max(0.5 * Map.Spacing().Y, 1.0);
				for (double T = HoldUV.Y; T >= HandT - UE_KINDA_SMALL_NUMBER; T -= StepT)
				{
					FVector EdgePoint;
					FVector EdgeNormal;
					double EdgeCoverage = 0.0;
					if (Map.Sample(FVector2D(HoldUV.X, T), EdgePoint, EdgeNormal, &EdgeCoverage) && EdgeCoverage >= 0.5)
					{
						bHold = IsTouchableSurface(EdgeNormal);
						HoldPoint = EdgePoint;
						break;
					}
				}
			}
			++HandsChecked;
			HandsOnSurface += bHold ? 1 : 0;
			Verdict.Holds.Emplace(HoldPoint, bHold);
		}
	}
	if (BodyTravel < 1.0)
	{
		BodyTravel = BracedClimbingSettings.ClimbStrideFallbackDistance; // the clip can't say (no holds / no ClimbDistance): a nominal stride
	}
	Verdict.BodyTravel = BodyTravel;
	// HANDS DECIDE: the lifting hand's next hold - or, from idle / a turn, at least one hand's - on the surface (no baked holds
	// to check = no verdict from them).
	Verdict.bHandsOk = HandsChecked == 0 || HandsOnSurface > 0;

	// --- THE BODY AT THE DESTINATION: the strip's frame there (shifted along the surface by the stride, at most the lead), its
	// point the surface under the destination body where there is some.
	const FVector2D Offset = Heading * FMath::Min(BodyTravel, Lead);
	if (!bWarnedStrideOutsideBand && Map.Columns > 1)
	{
		// The strip there (+- its half width and the shape normal's cell) should lie inside the map's body band, where the rows
		// between the rails are measured. A strip wider than the band's margin reaches past it - said once.
		const double Reach = FMath::Max(0.0f, Profile().ClimbFrame.ClimbFrameStripHalfWidth) + Map.Spacing().X;
		const double BandMin = Map.CellUV(Map.BandFirstColumn, 0).X;
		const double BandMax = Map.CellUV(Map.BandLastColumn, 0).X;
		if ((Map.BandFirstColumn > 0 && Offset.X - Reach < BandMin - 1.0) || (Map.BandLastColumn < Map.Columns - 1 && Offset.X + Reach > BandMax + 1.0))
		{
			bWarnedStrideOutsideBand = true;
			UE_LOG(LogTemp, Log, TEXT("[ClimbMap] the stride check's destination strip (s %.0f .. %.0f cm, %.0f cm on) reaches past the map's body band (s %.0f .. %.0f cm) - its rows there are extended from the rails, not measured (said once)."),
				Offset.X - Reach, Offset.X + Reach, Offset.Size(), BandMin, BandMax);
		}
	}
	FVector DestNormal;
	FVector DestPoint;
	FVector2D DestMeanUV;
	if (!SampleClimbStrip(Offset, DestNormal, DestPoint, DestMeanUV))
	{
		Verdict.bLeanOk = false; // no surface along the body's strip there at all
		return false;
	}
	{
		FVector UnderPoint;
		FVector UnderNormal;
		double UnderCoverage = 0.0;
		if (Map.Sample(ClimbMoveReferenceUV + Offset, UnderPoint, UnderNormal, &UnderCoverage))
		{
			DestPoint = FMath::Lerp(DestPoint, UnderPoint, FMath::SmoothStep(0.25, 0.75, UnderCoverage));
		}
	}

	// The OVERHANG limit (the body's lean there); a walkable destination is fine - arriving, the body lies there and the held stick
	// gets up (the get-up rule), or without a get-up clip the climb hands off to walking.
	Verdict.bLeanOk = CanClimbCeilings() || FVector::DotProduct(DestNormal, Up) >= -GetMaxWallTiltDot();
	// The per-stride TURN limit (off by default: the map's own turn limit already draws the climb / corner line).
	Verdict.bTurnOk = BracedClimbingSettings.ClimbStrideMaxTurnDegrees <= 0.0f
		|| FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(DestNormal, ClimbFrameNormal), -1.0, 1.0))) <= BracedClimbingSettings.ClimbStrideMaxTurnDegrees;

	// The CAPSULE there: the body's displacement along the frame, then to the standoff off the destination's surface, facing it
	// - plus the step clearance there (a step the map climbs over holds the body out there, as RefreshClimbFrame will). A step
	// too deep to climb over isn't on the map, so it gives no clearance: the capsule runs into it and the stride is blocked.
	const FVector Moved = Updated->GetComponentLocation() + Map.Right * Offset.X + Map.Up * Offset.Y;
	double DestClearance = 0.0;
	{
		FVector2D BodyUV;
		if (Map.Locate(Updated->GetComponentLocation(), BodyUV))
		{
			DestClearance = ComputeClimbStepClearance(BodyUV + Offset, DestPoint, DestNormal);
		}
	}
	Verdict.StepClearance = DestClearance;
	const FVector DestCenter = Moved - DestNormal * (FVector::DotProduct(Moved - DestPoint, DestNormal) - GetClimbStandoff() - DestClearance);
	Verdict.bFits = DoesClimbCapsuleFit(DestCenter, DestNormal);
	Verdict.bHasPose = true;
	Verdict.CapsuleCenter = DestCenter;
	Verdict.CapsuleRotation = FRotationMatrix::MakeFromZX(GetClimbWallUp(DestNormal), -DestNormal).ToQuat(); // as DoesClimbCapsuleFit
	return Verdict.bHandsOk && Verdict.bLeanOk && Verdict.bTurnOk && Verdict.bFits;
}

bool URogueCharacterMoverComponent::ResolveCornerPinReactive(FClimbLimbPin& Pin, float Stance,
	const FClimbHandGrip& Grip, bool bIsArm) const
{
#if ENABLE_DRAW_DEBUG
	const bool bWasPinned = Pin.bPinned;
#endif
	// A held pin stays on its face until the curve reaches zero, including on reverse playback.
	if (!Pin.bPinned)
	{
		if (Grip.bFound)
		{
			Pin.Location = Grip.Location;
			Pin.Normal = Grip.Normal;
		}
		else if (!bIsArm || !Pin.bHasLastPin || !FindHandFallbackGrip(Grip.Location, Pin.LastPinLocation,
			Grip.Normal, Pin.Location, Pin.Normal))
		{
			return false;
		}

		if (Stance > Profile().LimbIK.LimbStanceThreshold)
		{
			Pin.bPinned = true;
			Pin.LeashPlantDistance = -1.0f;
			if (Grip.bFound)
			{
				Pin.bHasLastPin = true;
				Pin.LastPinLocation = Grip.Location;
				Pin.LastPinNormal = Grip.Normal;
			}
		}
	}

#if ENABLE_DRAW_DEBUG
	if (Pin.bPinned && RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld())
	{
		const FColor PinColor = bWasPinned ? FColor::Green : FColor::Red;
		DrawDebugSphere(GetWorld(), Pin.Location, 6.0f, 10, PinColor, false, -1.0f, 0, 0.75f);
	}
#endif
	return true;
}

FRogueCornerTurnState::FPredictedHold URogueCharacterMoverComponent::PredictCornerHold(int32 Limb, const FRogueClimbLimbPlant& Plant, bool bIsArm,
	bool bReport) const
{
	const auto& HandIKSettings = Profile().HandIK;
	const auto& FootIKSettings = Profile().FootIK;
	FRogueCornerTurnState::FPredictedHold Hold;
	const FRogueCornerTurnState& State = CornerTurn;
	const FRogueCornerTurnState::FCornerFrame& ClipCorner = State.ClipFrame;
	const FRogueCornerTurnState::FCornerFrame& LiveCorner = State.LiveFrame;
	const UWorld* World = GetWorld();
	if (!World)
	{
		return Hold;
	}
	static const TCHAR* LimbNames[RogueClimbLimb::Count] = { TEXT("LF"), TEXT("RF"), TEXT("LH"), TEXT("RH") };
	const TCHAR* LimbName = (Limb >= 0 && Limb < RogueClimbLimb::Count) ? LimbNames[Limb] : TEXT("?");

	// WHERE THE CLIP HOLDS: its baked (root-relative) landing on the mesh, the mesh on the capsule, the capsule where the
	// UNWARPED clip has it at the plant time - played from the live start, so in the clip's own corner.
	const FTransform ClipCapsule = ComputeCornerClipCapsule(0, Plant.PlantTime);
	const FVector ClipHold = (State.MeshRelative * ClipCapsule).TransformPosition(Plant.Landing.GetLocation());

	// ITS FACE: the clip face it lies nearer - the FACE, a half-plane that ends at the corner line, not its whole plane: at an
	// outer corner a hold just round the edge sits behind the start face's plane and close to it, yet off that face (it was
	// pinned to the edge itself). Out on a face, the distance is its clearance; short of the line, it's the distance to the line.
	// ITS PLACE on that face, from the clip's corner line: along the face away from the line (u), along the line from the
	// middle pose's height (v), off the face (h).
	const FVector Rel = ClipHold - ClipCorner.Point;
	auto DistanceToFace = [&Rel, &ClipCorner](int32 F)
	{
		const double Along = FVector::DotProduct(Rel, ClipCorner.Away[F]);
		const double Off = FVector::DotProduct(Rel, ClipCorner.Normal[F]);
		return (Along >= 0.0) ? FMath::Abs(Off) : FMath::Sqrt(Along * Along + Off * Off);
	};
	const int32 Face = (DistanceToFace(0) <= DistanceToFace(1)) ? 0 : 1;
	const double U = FMath::Max(0.0, FVector::DotProduct(Rel, ClipCorner.Away[Face]));
	const double V = FVector::DotProduct(Rel, ClipCorner.Dir);
	const double H = FVector::DotProduct(Rel, ClipCorner.Normal[Face]);

	// REBUILT ON THE REAL CORNER: the same face, the same u and v from the real crease - a wider or narrower corner turns each
	// face about the line, and its holds turn with it - then traced into that face along its normal at the crease (on a
	// curved face the surface sits behind its tangent plane there by ~u^2 / 2R). Only a hit on THAT face counts: near a crease
	// the usual same-face test (dot > 0.3) passes either face.
	const FVector N = LiveCorner.Normal[Face];
	const FVector OtherN = LiveCorner.Normal[1 - Face];
	const FVector PlaneSpot = LiveCorner.Point + LiveCorner.Dir * V + LiveCorner.Away[Face] * U;
	Hold.Face = Face;
	Hold.PlaneSpot = PlaneSpot;
	Hold.Location = PlaneSpot;
	Hold.Normal = N;

	const float Backoff = bIsArm ? HandIKSettings.HandProbeBackoff : FootIKSettings.FootProbeBackoff;
	const float Reach = bIsArm ? HandIKSettings.HandProbeReach : FootIKSettings.FootProbeReach;
	const FVector TraceStart = PlaneSpot + N * (FMath::Max(H, 0.0) + Backoff);
	const FVector TraceEnd = PlaneSpot - N * Reach;
	FHitResult Hit;
	FString TraceResult = TEXT("nothing");
	if (RogueSurfaceQuery::LineTraceSingle(World, Hit, TraceStart, TraceEnd, CLIMB_CHANNEL, ClimbQueryParams))
	{
		const FVector HitNormal = Hit.ImpactNormal.GetSafeNormal();
		const double OwnDot = FVector::DotProduct(HitNormal, N);
		const double OtherDot = FVector::DotProduct(HitNormal, OtherN);
		if (Hit.bStartPenetrating)
		{
			TraceResult = TEXT("started inside geometry");
		}
		else if (IsTouchableSurface(HitNormal) && OwnDot > OtherDot)
		{
			Hold.bFound = true;
			Hold.Location = Hit.ImpactPoint;
			Hold.Normal = HitNormal;
			TraceResult = FString::Printf(TEXT("its face, %.0f cm in from the plane spot"), FVector::DotProduct(PlaneSpot - Hit.ImpactPoint, N));
		}
		else
		{
			TraceResult = FString::Printf(TEXT("REJECTED (n.own %.2f, n.other %.2f)"), OwnDot, OtherDot);
		}
	}
	if (bReport && RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn))
	{
		// Where the clip holds relative to its own corner, and where that lands on the real one.
		UE_LOG(LogTemp, Log, TEXT("[CornerTurn] %s plant %.2fs: clip hold off face1 %+.0f / face2 %+.0f cm -> face %d, u %.0f v %+.0f h %+.0f -> trace: %s"),
			LimbName, Plant.PlantTime, FVector::DotProduct(Rel, ClipCorner.Normal[0]), FVector::DotProduct(Rel, ClipCorner.Normal[1]),
			Face + 1, U, V, H, *TraceResult);
	}

#if ENABLE_DRAW_DEBUG
	if (bReport && RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn))
	{
		// Resolved once per plant, so kept 3 s: ORANGE = the clip's hold -> its spot on the real face's plane; the trace into
		// that face, MAGENTA = it found its face, SILVER = nothing of that face there.
		DrawDebugLine(World, ClipHold, PlaneSpot, FColor::Orange, false, 3.0f, 0, 0.5f);
		DrawDebugLine(World, TraceStart, Hold.bFound ? Hold.Location : TraceEnd, Hold.bFound ? FColor::Magenta : FColor::Silver, false, 3.0f, 0, 1.0f);
	}
#endif
	return Hold;
}

const FRogueClimbLimbPlant* URogueCharacterMoverComponent::FindCornerTurnPlant(const FRogueClimbLimbContact& Contact, double Playhead) const
{
	// At the corner rest every limb is planted, so it holds the last plant made by then (a frame's tolerance: a rest authored a frame
	// before a plant still counts it). The plant nearest in time could be the next strike's, if that comes sooner than this one began.
	constexpr double RestTolerance = 1.0e-3;
	constexpr double PlantTolerance = 1.0 / 30.0;
	if (FMath::Abs(Playhead - CornerTurn.RestTimes[1]) <= RestTolerance)
	{
		const FRogueClimbLimbPlant* Last = nullptr;
		for (const FRogueClimbLimbPlant& Plant : Contact.Plants)
		{
			if (Plant.PlantTime <= Playhead + PlantTolerance && (!Last || Plant.PlantTime > Last->PlantTime))
			{
				Last = &Plant;
			}
		}
		if (Last)
		{
			return Last;
		}
	}
	// Elsewhere the plant nearest the playhead in time - the clip doesn't loop (no wrap), and scrubbing back resolves to the earlier one.
	return Contact.FindNearestPlant(static_cast<float>(Playhead), /*Period*/ 0.0f);
}

bool URogueCharacterMoverComponent::ResolveCornerPinPredicted(FClimbLimbPin& Pin, int32 Limb, float Stance,
	const FRogueClimbLimbContact& Contact, bool bIsArm)
{
	const auto& LimbIKSettings = Profile().LimbIK;
	const double Playhead = CornerTurn.Playhead;

	// HOLD: world-locked until the stance ends - including a hold the climb handed over (the turn starts from the climb's grips:
	// they stay where they are until their stance lets go). The reach leash, run just before, keeps it in reach.
	if (!Pin.bPinned)
	{
		// The plant it holds at the playhead: at the corner rest the last one made by then, elsewhere the nearest (FindCornerTurnPlant).
		const FRogueClimbLimbPlant* Plant = FindCornerTurnPlant(Contact, Playhead);
		if (!Plant)
		{
			return false;
		}
		const int32 PlantIndex = static_cast<int32>(Plant - Contact.Plants.GetData());
		FRogueCornerTurnState::FPredictedHold& Hold = CornerTurn.Predicted[Limb];
		const bool bNewHold = Hold.Plant != PlantIndex;
		if (bNewHold || bClimbCarriedThisTick || Pin.bRegripSwing)
		{
			// Mapped and traced once per plant on a still corner: both corners are fixed, so its hold is a fixed world point. On a
			// moving skin (CarryCornerTurnWithSkin carried the corner this tick) it's mapped again every tick until it locks, so it's
			// traced onto its face where the face is now; once locked it rides its own hold. A limb the corner rest's sequencer just
			// released maps it again too: its last mapping is as old as its last lock.
			Hold = PredictCornerHold(Limb, *Plant, bIsArm, /*bReport*/ bNewHold);
			Hold.Plant = PlantIndex;
		}

		if (Hold.bFound)
		{
			// APPROACH (followed in world - the target doesn't ride with the body), then LOCK at full contact - only a hold the
			// limb can reach, as in the climb.
			Pin.Location = Hold.Location;
			Pin.Normal = Hold.Normal;
			bool bInReach = true;
			if (const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr)
			{
				const FName RootBone = GetLimbRootBoneName(Limb);
				const float LimbReach = GetLimbReachLength(Mesh, Limb);
				if (LimbReach > KINDA_SMALL_NUMBER && Mesh->GetBoneIndex(RootBone) != INDEX_NONE)
				{
					const FVector IKTarget = Pin.Location + Pin.Normal.GetSafeNormal() * LimbIKSettings.LimbPinSurfaceOffset;
					bInReach = FVector::DistSquared(Mesh->GetBoneLocation(RootBone), IKTarget) <= FMath::Square(LimbReach);
				}
			}
			if (Stance >= LimbIKSettings.PredictiveLockStanceValue && bInReach)
			{
				Pin.bPinned = true;
				Pin.LeashPlantDistance = -1.0f; // the leash measures the new hold's distance
				Pin.bHasLastPin = true;
				Pin.LastPinLocation = Pin.Location;
				Pin.LastPinNormal = Pin.Normal;
				if (RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn))
				{
					UE_LOG(LogTemp, Log, TEXT("[CornerTurn] limb %d locks on face %d at %.2fs"), Limb, Hold.Face + 1, Playhead);
				}
			}
		}
		else
		{
			if (bNewHold && RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn))
			{
				UE_LOG(LogTemp, Log, TEXT("[CornerTurn] limb %d: no hold on face %d at %.2fs - %s"), Limb, Hold.Face + 1, Playhead,
					(bIsArm && Pin.bHasLastPin) ? TEXT("back toward its last grip") : TEXT("unpinned"));
			}
			// Nothing of its face there (a void, a face too short): a hand searches back toward its last grip, like the climb's
			// arms over a void; a foot stays unpinned and hangs.
			FVector FallbackLocation;
			FVector FallbackNormal;
			if (bIsArm && Pin.bHasLastPin
				&& FindHandFallbackGrip(Hold.PlaneSpot, Pin.LastPinLocation, CornerTurn.LiveFrame.Normal[Hold.Face], FallbackLocation, FallbackNormal))
			{
				Pin.bPinned = true;
				Pin.Location = FallbackLocation;
				Pin.Normal = FallbackNormal;
				Pin.LeashPlantDistance = -1.0f;
			}
			else
			{
				return false;
			}
		}
	}

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn) && GetWorld())
	{
		// CYAN = approaching its predicted hold, GREEN = locked/held - as in the climb.
		DrawDebugSphere(GetWorld(), Pin.Location, 6.0f, 10, Pin.bPinned ? FColor::Green : FColor::Cyan, false, -1.0f, 0, 0.75f);
	}
#endif
	return true;
}

UAnimSequence* URogueCharacterMoverComponent::GetDominantClimbClip(float& OutWeight)
{
	return GetClimbClipForIntent(GetClimbMoveIntent(), OutWeight);
}

UAnimSequence* URogueCharacterMoverComponent::GetClimbClipForIntent(const FVector2D& Intent, float& OutWeight)
{
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	OutWeight = 0.0f;
	if (!BracedClimbingSettings.ClimbBlendSpace)
	{
		return nullptr;
	}

	// The component drives the blendspace input, so querying the BS asset with the same values reproduces its active samples
	// + weights (no AnimBP plumbing). Intent is SQUARE-mapped (GetClimbMoveIntent's shape). AXIS ORDER: the intent is (X =
	// up/down, Y = right/left), but the blendspace input is (horizontal, vertical) = (right/left, up/down) - so the components
	// SWAP: BlendInput.X = Intent.Y, BlendInput.Y = Intent.X. (Confirmed by the dominant-clip log: unswapped, climbing Up
	// picked the Right clip.)
	TArray<FBlendSampleData> Samples;
	if (!BracedClimbingSettings.ClimbBlendSpace->GetSamplesFromBlendInput(FVector(Intent.Y, Intent.X, 0.0), Samples, ClimbBSTriangulationCache, /*bCombineAnimations*/ true))
	{
		return nullptr;
	}

	UAnimSequence* Best = nullptr;
	for (const FBlendSampleData& Sample : Samples)
	{
		const float Weight = Sample.GetClampedWeight();
		if (Sample.Animation && Weight > OutWeight)
		{
			OutWeight = Weight;
			Best = Sample.Animation;
		}
	}

	return Best;
}

float URogueCharacterMoverComponent::GetClimbClipSwitchBlendTime() const
{
	const auto& BracedClimbingSettings = Profile().BracedClimbing;
	if (!Profile().LimbIK.bClipSwitchBlend || !BracedClimbingSettings.ClimbBlendSpace)
	{
		return 0.0f;
	}

	// Sample Smoothing ("Weight Speed") crossfades the sample weights directly - the clip-switch case. Linear: a weight goes
	// 0 -> 1 in 1 / speed. With "Smoothing" (ease in/out) the engine runs a critically damped spring with smoothing time
	// 1 / (e x speed) (UBlendSpace SmoothWeight / SmoothingTimeFromSpeed), which is ~95% there after 4.74 / (2 / smoothing
	// time) = ~0.87 / speed.
	const float WeightSpeed = BracedClimbingSettings.ClimbBlendSpace->TargetWeightInterpolationSpeedPerSec;
	if (WeightSpeed > KINDA_SMALL_NUMBER)
	{
		const float EaseInOut95 = 4.744f / (2.0f * UE_EULERS_NUMBER);
		return (BracedClimbingSettings.ClimbBlendSpace->bTargetWeightInterpolationEaseInOut ? EaseInOut95 : 1.0f) / WeightSpeed;
	}

	// Else the per-axis Input Interpolation smooths the input itself (the pose passes through the samples in between); each
	// Smoothing Type treats its time differently, but all settle in roughly that time.
	const float AxisTime = FMath::Max(BracedClimbingSettings.ClimbBlendSpace->InterpolationParam[0].InterpolationTime, BracedClimbingSettings.ClimbBlendSpace->InterpolationParam[1].InterpolationTime);
	if (AxisTime > KINDA_SMALL_NUMBER)
	{
		return AxisTime;
	}

	// Else the blendspace's own smoothing is off and the component eases its input (GetClimbBlendInput): turning between
	// neighbouring clips - 45 degrees apart on the edge of the input square - takes 45 / ClimbDirectionBlendSpeed. 0 = instant.
	return (BracedClimbingSettings.ClimbDirectionBlendSpeed > KINDA_SMALL_NUMBER) ? 45.0f / BracedClimbingSettings.ClimbDirectionBlendSpeed : 0.0f;
}

float URogueCharacterMoverComponent::GetClimbExitFadeSpeed() const
{
	// Only the hand-off into a mantle up or a get-up: its montage crossfades the climb pose out over its own Blend In (Montage_Play
	// uses the asset's), so the climb's IK and weight shift fade with it - FInterpTo's 3 time constants = ~95% in that time. With
	// an Inertialization blend-in the time is the inertialization's, which settles over about the same span.
	const UAnimMontage* Montage = IsMantling() ? Profile().MantleUp.MantleMontage.Get() : IsGettingUp() ? Profile().GetUp.GetUpMontage.Get() : nullptr;
	if (!Montage)
	{
		return 0.0f;
	}
	const float BlendInTime = Montage->GetBlendInArgs().BlendTime; // real seconds - the montage's play rate doesn't scale it
	return (BlendInTime > KINDA_SMALL_NUMBER) ? 3.0f / BlendInTime : 0.0f;
}

bool URogueCharacterMoverComponent::IsInClimbClipSwitchBlend() const
{
	const float ClipSwitchBlendTime = GetClimbClipSwitchBlendTime();
	return ClipSwitchBlendTime > 0.0f && (LastPreSimTimeMs - ClimbClipSwitchMs) < ClipSwitchBlendTime * 1000.0;
}

float URogueCharacterMoverComponent::GetLimbIKFollowSpeed() const
{
	// Inside a clip-switch window the target and weight follow over the pose's crossfade (~95% in it: FInterpTo's 3 time
	// constants), so the IK and the pose blend together.
	return IsInClimbClipSwitchBlend() ? 3.0f / GetClimbClipSwitchBlendTime() : Profile().LimbIK.LimbIKFollowSpeed;
}

const FRogueClimbLimbContact* URogueCharacterMoverComponent::GetLimbContact(const UAnimSequence* Clip, FName LimbId) const
{
	if (!Clip)
	{
		return nullptr;
	}

	const URogueClimbContactMetaData* ContactMeta = nullptr;
	for (const UAnimMetaData* Meta : Clip->GetMetaData())
	{
		if (const URogueClimbContactMetaData* C = Cast<URogueClimbContactMetaData>(Meta))
		{
			ContactMeta = C;
			break;
		}
	}
	return ContactMeta ? ContactMeta->FindContact(LimbId) : nullptr;
}

void URogueCharacterMoverComponent::ResolveLimbPinPredictive(FClimbLimbPin& Pin, int32 Limb, FName StanceCurveName,
	const UAnimSequence* DominantClip, const FTransform& MeshXform, const FVector& WallNormal, const FVector& PlanePoint,
	float ProbeRadius, float ProbeReach, float ProbeBackoff, bool bIdle) const
{
	const auto& FootIKSettings = Profile().FootIK;
	const auto& LimbIKSettings = Profile().LimbIK;
	// Release the logical lock immediately. During a normal drop the last target
	// fades with the leg, and a moving clip can still release it earlier in swing.
	const bool bHangingFoot = IsFootHanging(Limb);
	if (bHangingFoot)
	{
		Pin.bPinned = false;
		Pin.bApproaching = false;
		Pin.bRegripSwing = false;
		Pin.bClipSwitchRegripped = false;
		if (IsHangControllingMove())
		{
			Pin.Weight = (FootIKSettings.FootHangBlendSpeed > 0.0f && LastPreSimDeltaSeconds > 0.0f)
				? FMath::FInterpTo(Pin.Weight, 0.0f, LastPreSimDeltaSeconds, FootIKSettings.FootHangBlendSpeed)
				: 0.0f;
			return;
		}
		if (bIdle || !DominantClip)
		{
			return;
		}
	}

	// FULL HANG, no input (the dead hang's ground - bDeadHang): the hands HOLD. A gripping hand keeps its grip (no idle retreat
	// in a full hang); one caught mid-swing - unpinned, or approaching the plant it was reaching for - goes back to its LAST
	// GRIP, a hold it has really had (the idle clip's grip isn't guaranteed to be one: this isn't a retreat). Re-locked there at
	// once: the IK follow eases the target over and the weight eases in from where it is. Weight -> 1 either way, so the dead
	// hang (which waits for both hands holding at full weight) can engage.
	const bool bHand = Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand;
	if (Profile().DeadHang.bDeadHang && bIdle && bHand && (IsLowerBodyHanging() || HasForcedHangCatch()) && (Pin.bPinned || Pin.bHasLastPin))
	{
		if (!Pin.bPinned)
		{
			Pin.bPinned = true;
			Pin.bApproaching = false;
			Pin.bRegripSwing = false;
			Pin.Location = Pin.LastPinLocation;
			Pin.Normal = Pin.LastPinNormal;
			Pin.LeashPlantDistance = -1.0f; // the leash measures the hold again
			if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
			{
				UE_LOG(LogTemp, Log, TEXT("[ClimbDeadHang] %s was mid-swing - back to its last grip"),
					Limb == RogueClimbLimb::LeftHand ? TEXT("LH") : TEXT("RH"));
			}
		}
		const float HoldSpeed = GetLimbIKFollowSpeed();
		Pin.Weight = (HoldSpeed > 0.0f && LastPreSimDeltaSeconds > 0.0f)
			? FMath::FInterpTo(Pin.Weight, 1.0f, LastPreSimDeltaSeconds, HoldSpeed)
			: 1.0f;
#if ENABLE_DRAW_DEBUG
		// GREEN = held, as everywhere else in the climb.
		if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld())
		{
			DrawDebugSphere(GetWorld(), Pin.Location, 6.0f, 10, FColor::Green, false, -1.0f, 0, 0.75f);
		}
#endif
		return;
	}

	// Idle with NO idle clip assigned: HOLD the current pin state untouched (the simple behavior) - a planted limb stays
	// gripped where it last was while the body settles. With an idle clip assigned it is passed in as DominantClip, so we
	// fall through and resolve against IT: a limb that is unpinned (caught mid-swing, or released by the idle-retreat
	// sequencer) RE-APPROACHES its idle grip, eased by the spring; a still-gripping limb holds its move grip until released.
	if (bIdle && !DominantClip)
	{
		return;
	}

	// A new clip can start in swing. Apply the same crossfade to zero as to a
	// nonzero sample, leaving the target on the old hold while the weight fades.
	const float WeightDt = LastPreSimDeltaSeconds;
	const float WeightSpeed = GetLimbIKFollowSpeed();
	const bool bFollowStanceCurve = !bIdle && DominantClip && !IsHangControllingMove();
	auto Release = [&]()
	{
		Pin.bPinned = false;
		Pin.bApproaching = false;
		Pin.bClipSwitchRegripped = false; // the limb left its plant (swing): its next plant gets a fresh clip-switch re-grip
		Pin.Weight = bFollowStanceCurve ? StanceWeight(Limb, 0.f) : 0.f;
	};

	// The baked contacts for this limb on the dominant (destination) clip. No data (clip unbaked / limb not authored) ->
	// dormant no-op, so turning predictive on before a clip is baked just leaves that limb's IK off rather than misbehaving.
	const FRogueClimbLimbContact* Contact = GetLimbContact(DominantClip, StanceCurveName);
	const int32 NumPlants = (Contact && DominantClip) ? Contact->Plants.Num() : 0;
	if (NumPlants == 0)
	{
		Release();
		return;
	}

	// PHASE comes from the LIVE blended pose (the real playhead - the one signal that must reflect the blend). During a state
	// crossfade it is suppressed toward 0 (the incoming clip is at its start, the outgoing idle state carries no phase) - which
	// is exactly what we want below.
	float Phase01 = 0.0f;
	GetClimbMovePhase(Phase01); // the clean move phase (not diluted by the centre idle / the idle state)
	const float PhaseTime = Phase01 * static_cast<float>(DominantClip->GetPlayLength());

	// WEIGHT comes from the DOMINANT (destination) clip's OWN stance curve at that phase - NOT the blended pose. So a crossfade
	// from a planted idle cling (whose Stance_FootL ~ 1) can't drive this; W is the destination clip's authored value at where
	// the clip actually is (0 at its frame 0), so the foot rides the crossfade and only engages as the clip advances into a
	// plant. This is "transition-to decides": the regime is chosen by code (bIdle / mode), the weight by the destination clip's
	// own curve. An absent stance curve evaluates to 0 -> W 0 -> dormant below (the per-limb opt-in still holds).
	const float W = FMath::Clamp(EvaluateClipCurve(*DominantClip, StanceCurveName, PhaseTime), 0.f, 1.f);
	if (bHangingFoot)
	{
		// Never pick up a new plant against a missing foothold.
		Pin.Weight = FMath::Min(Pin.Weight, StanceWeight(Limb, W));
		return;
	}
	if (W <= (bFollowStanceCurve ? KINDA_SMALL_NUMBER : FootIKSettings.FootPlantIdleInputDeadzone))
	{
		// Swing / not yet planted per the destination clip: release and let the clip play.
		Release();
		return;
	}

	// The plant for this phase (big/small strike), picked by NEAREST-in-phase (circular) so a seam-wrapped hold resolves to
	// its own plant (the end-of-clip one), not the next interior plant. Robust to where in the cycle climb was entered.
	const FRogueClimbLimbPlant* Target = Contact->FindNearestPlant(PhaseTime, static_cast<float>(DominantClip->GetPlayLength()));
	if (!Target)
	{
		Release();
		return;
	}

	// HOLD: world-locked; Location stays frozen while the body climbs. The reach leash (before the resolvers) drags it along
	// the wall only if the body would leave it out of reach, and re-grips it on the arc - unpinned here, re-locked below this
	// same tick - if it can't keep it on its face.
	if (!Pin.bPinned)
	{
		Pin.PredictSelectedPlant = static_cast<int32>(Target - Contact->Plants.GetData());

		// APPROACH: resolve the baked (root-relative) landing against the LIVE mesh root, then trace onto the real surface.
		// Re-resolved each frame so the body's forward travel is folded in (no fall-short) - it converges to the true plant.
		const FClimbHandGrip PlantTarget = ResolvePlantTarget(*Target, Limb, MeshXform, WallNormal, PlanePoint, ProbeRadius, ProbeReach, ProbeBackoff);
		Pin.Location = PlantTarget.Location;
		Pin.Normal = PlantTarget.Normal;
		Pin.bApproaching = true;

		// Lock at full contact: freeze the world point so the planted limb holds while the body climbs past it - but only a hold
		// the limb can REACH. Grabbing on from a jump, the body is still out from the wall when the hands' stance says "planted"
		// (the idle clip's is 1 from its first frame): a hold locked then is out of reach, the leash can't drag it back (the
		// whole face is out of reach), and re-grips it from where the limb was - a point left behind as the body closes in,
		// which swung the hands behind the back. Unlocked, it keeps APPROACHING (re-aimed from the live body each tick, the reach
		// cap bending the arm toward it) and locks once the body brings it within reach.
		bool bInReach = true;
		if (const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr)
		{
			const FName RootBone = GetLimbRootBoneName(Limb);
			const float Reach = GetLimbReachLength(Mesh, Limb);
			if (Reach > KINDA_SMALL_NUMBER && Mesh->GetBoneIndex(RootBone) != INDEX_NONE)
			{
				const FVector IKTarget = Pin.Location + Pin.Normal.GetSafeNormal() * LimbIKSettings.LimbPinSurfaceOffset;
				bInReach = FVector::DistSquared(Mesh->GetBoneLocation(RootBone), IKTarget) <= FMath::Square(Reach);
			}
		}
		if (W >= LimbIKSettings.PredictiveLockStanceValue && bInReach)
		{
			Pin.bPinned = true;
			Pin.bApproaching = false;
			Pin.LeashPlantDistance = -1.0f; // the leash measures the new hold's distance
			Pin.bHasLastPin = true;
			Pin.LastPinLocation = Pin.Location;
			Pin.LastPinNormal = Pin.Normal;
		}
	}

	// The braced clip authors both ramps. Filtering its weight again leaves residual
	// IK that snaps off on the first swing frame. Target follow is independent.
	if (!bHand && ForcedHang.IsWallRecovery())
	{
		Pin.Weight = ForcedHang.Feet[Limb].BlendWeight(W);
	}
	else if (bFollowStanceCurve)
	{
		Pin.Weight = StanceWeight(Limb, W);
	}
	else
	{
		Pin.Weight = (WeightSpeed > 0.0f && WeightDt > 0.0f)
			? FMath::FInterpTo(Pin.Weight, W, WeightDt, WeightSpeed)
			: W;
	}

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld())
	{
		// CYAN = approaching (target re-resolving toward the plant); GREEN = locked/held.
		const FColor PinColor = Pin.bPinned ? FColor::Green : FColor::Cyan;
		DrawDebugSphere(GetWorld(), Pin.Location, 6.0f, 10, PinColor, false, -1.0f, 0, 0.75f);
	}
#endif
}

FClimbHandGrip URogueCharacterMoverComponent::ResolvePlantTarget(const FRogueClimbLimbPlant& Plant, int32 Limb, const FTransform& MeshXform,
	const FVector& WallNormal, const FVector& PlanePoint, float ProbeRadius, float ProbeReach, float ProbeBackoff) const
{
	// The baked hold sits where the clip had it on its FLAT wall. Through the surface map it moves onto the real surface
	// (its flat (u, v) as distances along the surface, the same clearance from it), kept within the leash limit (or the clip's own distance,
	// if farther) of the limb's root - so a pin lands where the warped swing arrives, and a wide reach on a convex wall lands
	// at the edge of reach, on the surface.
	// The confirming trace then runs along the LOCAL normal, so a curved surface doesn't shift the contact sideways.
	const FVector FlatAnchor = MeshXform.TransformPosition(Plant.Landing.GetLocation());
	FVector Anchor = FlatAnchor;
	FVector ProbeNormal = WallNormal;
	FVector ProbePlanePoint = PlanePoint;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	const FName RootBone = GetLimbRootBoneName(Limb);
	if (Profile().SurfaceMap.bPlacePinsThroughSurfaceMap && IsClimbing() && ClimbSurfaceMap.bValid && Mesh && Mesh->GetBoneIndex(RootBone) != INDEX_NONE)
	{
		const FVector Root = Mesh->GetBoneLocation(RootBone);
		// The reach rule only undoes distance the WARP added: a hold the clip itself placed past the leash limit keeps the
		// clip's distance (exactly as before the map existed - the leash deals with it once held), so on a flat wall, where
		// the warp adds nothing, no hold is ever pulled in.
		const double MaxReach = FMath::Max(static_cast<double>(GetLimbLeashRatioLimit(Mesh, Limb)), FVector::Dist(Root, FlatAnchor));
		FVector Warped;
		FQuat Rotation;
		if (MaxReach > KINDA_SMALL_NUMBER && ClimbSurfaceMap.WarpPointWithinReach(FlatAnchor, Root, MaxReach, Warped, Rotation))
		{
			Anchor = Warped;
			ProbeNormal = Rotation.RotateVector(ClimbSurfaceMap.Normal).GetSafeNormal();
			ProbePlanePoint = Warped;
		}
	}

	FClimbHandGrip Grip = ProbeContactToward(Anchor, ProbeNormal, ProbePlanePoint, ProbeRadius, ProbeReach, ProbeBackoff);
	if (!Grip.bFound)
	{
		// Miss (over a void): aim at the (warped) anchor itself.
		Grip.Location = Anchor;
		Grip.Normal = ProbeNormal;
	}

#if ENABLE_DRAW_DEBUG
	// PURPLE = the surface-map warp of this hold: the clip's flat-wall spot -> where it was moved before the trace.
	if (RogueClimbDebug::IsOn(CVarClimbingDebugSurfaceMap) && GetWorld() && !Anchor.Equals(FlatAnchor, 0.5))
	{
		DrawDebugLine(GetWorld(), FlatAnchor, Anchor, FColor(170, 80, 255), false, -1.0f, 0, 1.0f);
		DrawDebugPoint(GetWorld(), FlatAnchor, 5.0f, FColor(170, 80, 255), false, -1.0f, 0);
	}
#endif
	return Grip;
}

FClimbLimbPin& URogueCharacterMoverComponent::GetLimbPin(int32 Limb)
{
	switch (Limb)
	{
	case RogueClimbLimb::LeftFoot:  return LeftFootPin;
	case RogueClimbLimb::RightFoot: return RightFootPin;
	case RogueClimbLimb::LeftHand:  return LeftHandPin;
	default:                        return RightHandPin;
	}
}

const FClimbLimbPin& URogueCharacterMoverComponent::GetLimbPin(int32 Limb) const
{
	return const_cast<URogueCharacterMoverComponent*>(this)->GetLimbPin(Limb);
}

FName URogueCharacterMoverComponent::GetLimbStanceCurveName(int32 Limb) const
{
	const auto& LimbSetupSettings = Profile().LimbSetup;
	switch (Limb)
	{
	case RogueClimbLimb::LeftFoot:  return LimbSetupSettings.LeftFootStanceCurveName;
	case RogueClimbLimb::RightFoot: return LimbSetupSettings.RightFootStanceCurveName;
	case RogueClimbLimb::LeftHand:  return LimbSetupSettings.LeftHandStanceCurveName;
	default:                        return LimbSetupSettings.RightHandStanceCurveName;
	}
}

void URogueCharacterMoverComponent::LeashLimbTargetsWithinReach(const USkeletalMeshComponent* Mesh, bool bPredictive)
{
	const auto& FootIKSettings = Profile().FootIK;
	const auto& LimbIKSettings = Profile().LimbIK;
	const auto& HandIKSettings = Profile().HandIK;
	if (!Profile().Reach.bLimbReachLeash || !Mesh)
	{
		return;
	}

	// THE CLIP'S LINE: the climb push on the wall. It's the blendspace input, so it's the direction the playing (blended) clip
	// moves the body and strikes every limb along - a left clip: all left; a left-up clip: 45 degrees up. A held limb is
	// dragged along this line, not along the live body travel, which is near zero and noisy exactly when the clip's torso
	// motion is what pulls a limb out of reach. Zero at idle, and in a corner turn (its clip isn't the blendspace).
	FVector ClipLine = FVector::ZeroVector;
	if (bPredictive && GetClimbMoveSpeedFraction() > FootIKSettings.FootPlantIdleInputDeadzone)
	{
		const FVector WallNormal = GetClimbDominantSurfaceNormal().GetSafeNormal();
		if (!WallNormal.IsZero())
		{
			ClipLine = FVector::VectorPlaneProject(GetMovementIntent(), WallNormal).GetSafeNormal();
		}
	}

	// The surface map follows a curved face (the plane at a pin doesn't): only while climbing, on this tick's map.
	const bool bMapUsable = bPredictive && IsClimbing() && ClimbSurfaceMap.bValid;
	// The clip's line in the map's (s, t): the same everywhere on the map - its axes are the flat frame's, carried along the
	// surface - so a sideways line stays sideways round a cylinder.
	const FVector2D ClipLineUV(FVector::DotProduct(ClipLine, ClimbSurfaceMap.Right), FVector::DotProduct(ClipLine, ClimbSurfaceMap.Up));
	// A pin counts as ON the map when the map's surface there faces the same way (within ~35 degrees) and sits within a lip's
	// height of it - a pin on another face (an inner corner's second wall) is left to the plane.
	constexpr double MapMinNormalDot = 0.8;
	constexpr double MapMaxGap = 15.0;

	static const TCHAR* LimbNames[RogueClimbLimb::Count] = { TEXT("LF"), TEXT("RF"), TEXT("LH"), TEXT("RH") };
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		FClimbLimbPin& Pin = GetLimbPin(Limb);

		// HELD targets only: a pinned one, or one still fading out on its frozen grip (a clip switch eases a released limb's
		// weight out). Not one approaching a plant (the resolver re-resolves it from the live body every tick) or travelling a
		// re-grip arc (it lands on a fresh grip), not a hanging foot fading out (it holds nothing), and not a hand the dead hang
		// is holding (its drop already keeps the arm within this limit; re-checking against the sunk shoulder would creep the
		// hold down the wall). Once the feet take weight again, an interrupted stride can leave a grip
		// beyond the returning shoulder's reach. Let the leash slide it just far enough to stay on the wall.
		const bool bHangHand = IsDeadHangHoldingHand(Limb);
		if (!IsLimbHeldForLeash(Pin) || IsFootHanging(Limb) || (bHangHand && !ForcedHang.IsWallRecovery()))
		{
			continue;
		}
		const FName RootBone = GetLimbRootBoneName(Limb);
		const float Reach = GetLimbReachLength(Mesh, Limb);
		const FVector N = Pin.Normal.GetSafeNormal();
		if (Reach <= KINDA_SMALL_NUMBER || N.IsNearlyZero() || Mesh->GetBoneIndex(RootBone) == INDEX_NONE)
		{
			continue;
		}

		// Measured like the reach cap: the limb's root (shoulder / hip, last evaluated pose - so it includes the weight shift)
		// to the IK target (the pin pushed out by the lip standoff - what the rig aims the contact tip at).
		const FVector Root = Mesh->GetBoneLocation(RootBone);
		const FVector Target = Pin.Location + N * LimbIKSettings.LimbPinSurfaceOffset;
		const float Distance = static_cast<float>(FVector::Dist(Root, Target));

		// THIS HOLD's limit: the span at the leash angle - or, for a hold the clip itself placed farther (an overhead reach
		// planted at 99%), its distance when first held, up to the full reach. So the leash only undoes distance the body adds
		// AFTER the plant; it never drags a hold off the spot the clip put it.
		if (Pin.LeashPlantDistance < 0.0f)
		{
			Pin.LeashPlantDistance = Distance;
			Pin.bLeashDragged = false; // a new hold: not dragged yet
		}
		const float RatioLimit = GetLimbLeashRatioLimit(Mesh, Limb);
		const float Limit = GetLimbLeashLimit(Mesh, Limb);
		if (Distance <= Limit)
		{
			continue; // within reach - untouched
		}

		// WHERE TO DRAG IT, by just the excess - the first that works:
		//  a) ALONG THE CLIP'S LINE, whichever way is shorter: a sideways climb drags a held limb sideways (it keeps its height),
		//     a diagonal one along its 45 degrees.
		//  b) The NEAREST spot back in reach: idle (no clip line), or no move along the line gets it back.
		// On the SURFACE MAP when the pin is on it - a curve is followed: round a cylinder, sideways toward the body closes the
		// distance far faster than on the flat plane at the pin - else on that plane. Then re-trace onto the real surface there:
		// a bumpy face is followed, and past a wall's edge (or into a corner) there's no same-face surface, so a limb is never
		// dragged off it.
		bool bDragged = false;
		bool bHasDragTo = false;
		bool bAlongClip = false;
		bool bOnMap = false;
		FVector Surface = FVector::ZeroVector;  // the drag destination on the face (the lip standoff taken back off)
		FVector SurfaceNormal = N;              // the face's normal there - the re-trace runs along it

		FVector2D PinUV = FVector2D::ZeroVector;
		FVector MapBias = FVector::ZeroVector;
		// The pin is ON the real surface, so its (s, t) is found on the map (Locate), not by flattening it onto the plane - round
		// a curve the two differ.
		if (bMapUsable && ClimbSurfaceMap.Locate(Pin.Location, PinUV))
		{
			FVector MapTarget;
			FQuat MapRotation;
			if (ClimbSurfaceMap.WarpPointAt(PinUV, LimbIKSettings.LimbPinSurfaceOffset, MapTarget, MapRotation))
			{
				const FVector MapNormal = MapRotation.RotateVector(ClimbSurfaceMap.Normal);
				const FVector MapSurface = MapTarget - MapNormal * LimbIKSettings.LimbPinSurfaceOffset;
				bOnMap = FVector::DotProduct(MapNormal, N) > MapMinNormalDot
					&& FVector::DistSquared(MapSurface, Pin.Location) <= FMath::Square(MapMaxGap);
				MapBias = Target - MapTarget;
			}
		}
		if (bOnMap)
		{
			// The map's own error at the pin (a lip smaller than a cell) is carried along: the search measures the root against
			// the map's targets shifted by it - i.e. against the REAL target at the pin.
			const FVector MapRoot = Root - MapBias;
			FVector2D DragUV;
			if (!ClipLine.IsZero()
				&& ClimbSurfaceMap.FindAlongLineInReach(PinUV, ClipLineUV, LimbIKSettings.LimbPinSurfaceOffset, MapRoot, Limit, Reach, DragUV))
			{
				bHasDragTo = true;
				bAlongClip = true;
			}
			else if (ClimbSurfaceMap.FindNearestInReach(PinUV, LimbIKSettings.LimbPinSurfaceOffset, MapRoot, Limit, Reach, DragUV))
			{
				bHasDragTo = true;
			}
			FVector MapTarget;
			FQuat MapRotation;
			if (bHasDragTo && ClimbSurfaceMap.WarpPointAt(DragUV, LimbIKSettings.LimbPinSurfaceOffset, MapTarget, MapRotation))
			{
				SurfaceNormal = MapRotation.RotateVector(ClimbSurfaceMap.Normal).GetSafeNormal();
				Surface = MapTarget + MapBias - SurfaceNormal * LimbIKSettings.LimbPinSurfaceOffset;
			}
			else
			{
				bHasDragTo = false;
			}
		}
		else
		{
			// On the face's plane at the pin. a) the clip's line on that plane: |Target + D s - Root| = Limit -> s^2 + 2 B s + C = 0
			// (B = (Target - Root).D, C = the excess > 0, so both roots share a sign) - take the root nearer zero. b) the
			// reachable disc's nearest point: centred on the root's projection, radius sqrt(Limit^2 - H^2).
			const float H = static_cast<float>(FVector::DotProduct(Root - Target, N));
			const FVector D = FVector::VectorPlaneProject(ClipLine, N).GetSafeNormal();
			if (!D.IsZero())
			{
				const FVector RootToTarget = Target - Root;
				const double B = FVector::DotProduct(RootToTarget, D);
				const double C = RootToTarget.SizeSquared() - FMath::Square(static_cast<double>(Limit));
				const double Discriminant = B * B - C;
				if (Discriminant >= 0.0)
				{
					const double S = (B < 0.0) ? (-B - FMath::Sqrt(Discriminant)) : (-B + FMath::Sqrt(Discriminant));
					Surface = Target + D * S - N * LimbIKSettings.LimbPinSurfaceOffset;
					bHasDragTo = true;
					bAlongClip = true;
				}
			}
			if (!bHasDragTo && FMath::Abs(H) < Limit)
			{
				const FVector Centre = Root - N * H;
				const FVector FromCentre = Target - Centre;
				const float FromCentreLength = static_cast<float>(FromCentre.Size());
				const float Radius = FMath::Sqrt(FMath::Square(Limit) - FMath::Square(H));
				if (FromCentreLength > KINDA_SMALL_NUMBER)
				{
					Surface = Centre + FromCentre * (FMath::Min(Radius, FromCentreLength) / FromCentreLength) - N * LimbIKSettings.LimbPinSurfaceOffset;
					bHasDragTo = true;
				}
			}
		}
		if (bHasDragTo)
		{
			const bool bFoot = Limb == RogueClimbLimb::LeftFoot || Limb == RogueClimbLimb::RightFoot;
			const FClimbHandGrip OnFace = ProbeContactToward(Surface, SurfaceNormal, Surface, bFoot ? FootIKSettings.FootProbeRadius : HandIKSettings.HandProbeRadius,
				bFoot ? FootIKSettings.FootProbeReach : HandIKSettings.HandProbeReach, bFoot ? FootIKSettings.FootProbeBackoff : HandIKSettings.HandProbeBackoff);
			if (OnFace.bFound)
			{
				// The followed target moves with the pin: the leash is a continuous constraint, not a jump to absorb - easing
				// it would lag the shown limb behind the dragged target, back out of reach.
				const FVector Delta = (OnFace.Location + OnFace.Normal * LimbIKSettings.LimbPinSurfaceOffset) - Target;
				Pin.Location = OnFace.Location;
				Pin.Normal = OnFace.Normal;
				Pin.FollowWorld += Delta;
				if (Pin.bPinned)
				{
					Pin.LastPinLocation = Pin.Location;
					Pin.LastPinNormal = Pin.Normal;
					// Pushed past its limit: at idle it joins the re-grip queue (RefreshClimbLimbSequencer).
					Pin.bLeashDragged = true;
				}
				bDragged = true;
#if ENABLE_DRAW_DEBUG
				// The leash, taut (limb root -> the dragged target) while it drags the limb: MAGENTA = along the clip's line,
				// ORANGE = to the nearest spot in reach. CYAN = the clip's line at the pin.
				if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld())
				{
					DrawDebugLine(GetWorld(), Root, Target + Delta, bAlongClip ? FColor::Magenta : FColor::Orange, false, -1.0f, 0, 1.0f);
					const FVector ClipOnFace = FVector::VectorPlaneProject(ClipLine, N).GetSafeNormal();
					if (!ClipOnFace.IsZero())
					{
						DrawDebugDirectionalArrow(GetWorld(), Target, Target + ClipOnFace * 15.0f, 4.0f, FColor::Cyan, false, -1.0f, 0, 0.5f);
					}
				}
#endif
				if (RogueClimbDebug::IsOn(CVarClimbingDebugLeash))
				{
					const FVector Up = GetUpDirection();
					const FVector2D Intent = ComputeRoundClimbWallIntent(*this).GetSafeNormal(); // X = up, Y = right
					const TCHAR* Why = bAlongClip ? TEXT("")
						: (ClipLine.IsZero() ? TEXT(" | nearest because: idle, no clip line")
							: TEXT(" | nearest because: no move along the clip line gets back in reach"));
					UE_LOG(LogTemp, Log, TEXT("[ClimbLeash] %s %s on the %s: drag %.1f cm (vertical %+.1f) | root->target %.1f > limit %.1f (%s) | target %+.1f cm above root | clip line up %+.2f right %+.2f%s"),
						LimbNames[Limb], bAlongClip ? TEXT("ALONG CLIP LINE") : TEXT("NEAREST"), bOnMap ? TEXT("map") : TEXT("plane"),
						Delta.Size(), FVector::DotProduct(Delta, Up), Distance, Limit,
						Limit > RatioLimit ? TEXT("its plant distance") : TEXT("leash angle"),
						FVector::DotProduct(Target - Root, Up), Intent.X, Intent.Y, Why);
				}
			}
		}
		if (bDragged || !Pin.bPinned || bHangHand)
		{
			continue; // A recovering hand must keep its support even if the leash finds no closer surface.
		}

		// A PINNED limb the leash can't keep on its face within reach (the face has no reachable point left - the body turned
		// away from it or pushed off - or that point is off the surface). Climb: let go and re-grip on the arc onto this tick's
		// plant (the resolver re-locks it right after; taken out of any retreat plan). Corner turn: hold - a reactive re-acquire
		// would land on the same unreachable face; the corner clip's stance ends it, and the reach cap bends it meanwhile. At the
		// corner rest the stance never ends: there it joins the re-grip queue.
		if (bPredictive)
		{
			BeginRegripSwing(Pin);
			DropLimbFromRetreatPlan(Limb);
			if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
			{
				UE_LOG(LogTemp, Log, TEXT("[ClimbReach] %s can't stay on its face within reach (%.0f%% of its reach) - re-grips"),
					LimbNames[Limb], FVector::Dist(Root, Target) / Reach * 100.0);
			}
		}
		else if (IsCornerTurnHolding())
		{
			// At the corner rest the clip's stance never ends it: it joins the re-grip queue, homed on its rest hold - measured from the
			// body, not this unreachable spot (RefreshCornerRestSequencer).
			Pin.bLeashDragged = true;
		}
#if ENABLE_DRAW_DEBUG
		// RED = a pinned limb the leash couldn't keep in reach (2 s for a climb re-grip; per tick while a corner pin holds).
		if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld())
		{
			DrawDebugLine(GetWorld(), Root, Target, FColor::Red, false, bPredictive ? 2.0f : -1.0f, 0, 1.5f);
		}
#endif
	}
}

void URogueCharacterMoverComponent::RegripLockedLimbsOnClipSwitch(const UAnimSequence* Clip, const FTransform& MeshXform,
	const FVector& WallNormal, const FVector& PlanePoint)
{
	const auto& LimbIKSettings = Profile().LimbIK;
	const auto& FootIKSettings = Profile().FootIK;
	const auto& HandIKSettings = Profile().HandIK;
	if (!LimbIKSettings.bRegripOnClipSwitch || !Clip)
	{
		return;
	}

	// Where the NEW clip is (its samples share the blendspace's normalized time, so the live phase is its phase too), and for
	// each locked limb the plant it has there - picked + resolved exactly as the resolver will re-lock it.
	float Phase01 = 0.0f;
	GetClimbMovePhase(Phase01); // the clean move phase (not diluted by the centre idle / the idle state)
	const float ClipLength = static_cast<float>(Clip->GetPlayLength());
	const float PhaseTime = Phase01 * ClipLength;

	static const TCHAR* LimbNames[RogueClimbLimb::Count] = { TEXT("LF"), TEXT("RF"), TEXT("LH"), TEXT("RH") };
	for (int32 Limb = 0; Limb < RogueClimbLimb::Count; ++Limb)
	{
		FClimbLimbPin& Pin = GetLimbPin(Limb);
		if (!Pin.bPinned || Pin.bRegripSwing || Pin.bClipSwitchRegripped)
		{
			continue;
		}

		// Only a limb the new clip also has in STANCE - one it has mid-swing is released by the resolver instead (fades out).
		const FName StanceCurveName = GetLimbStanceCurveName(Limb);
		const FRogueClimbLimbContact* Contact = GetLimbContact(Clip, StanceCurveName);
		const FRogueClimbLimbPlant* Plant = Contact ? Contact->FindNearestPlant(PhaseTime, ClipLength) : nullptr;
		if (!Plant || EvaluateClipCurve(*Clip, StanceCurveName, PhaseTime) <= FootIKSettings.FootPlantIdleInputDeadzone)
		{
			continue;
		}

		const bool bFoot = Limb == RogueClimbLimb::LeftFoot || Limb == RogueClimbLimb::RightFoot;
		const FClimbHandGrip NewGrip = ResolvePlantTarget(*Plant, Limb, MeshXform, WallNormal, PlanePoint,
			bFoot ? FootIKSettings.FootProbeRadius : HandIKSettings.HandProbeRadius, bFoot ? FootIKSettings.FootProbeReach : HandIKSettings.HandProbeReach, bFoot ? FootIKSettings.FootProbeBackoff : HandIKSettings.HandProbeBackoff);
		const float Distance = static_cast<float>(FVector::Dist(NewGrip.Location, Pin.Location));
		if (Distance <= LimbIKSettings.LimbRegripMinDistance)
		{
			continue; // close enough - keep the hold
		}

		BeginRegripSwing(GetLimbPin(Limb));
		Pin.bClipSwitchRegripped = true;
		if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
		{
			UE_LOG(LogTemp, Log, TEXT("[ClimbIK] %s re-grips onto %s's plant (%.0fcm away)"), LimbNames[Limb], *Clip->GetName(), Distance);
		}
	}
}

FName URogueCharacterMoverComponent::GetLimbRootBoneName(int32 Limb) const
{
	const auto& LimbSetupSettings = Profile().LimbSetup;
	switch (Limb)
	{
	case RogueClimbLimb::LeftFoot:  return LimbSetupSettings.LeftFootRootBoneName;
	case RogueClimbLimb::RightFoot: return LimbSetupSettings.RightFootRootBoneName;
	case RogueClimbLimb::LeftHand:  return LimbSetupSettings.LeftHandRootBoneName;
	default:                        return LimbSetupSettings.RightHandRootBoneName;
	}
}

FVector URogueCharacterMoverComponent::CapToLimbReach(const USkeletalMeshComponent* Mesh, int32 Limb, const FVector& Target)
{
	const auto& ReachSettings = Profile().Reach;
	if (!ReachSettings.bCapLimbReach || !Mesh)
	{
		return Target;
	}
	const FName RootBone = GetLimbRootBoneName(Limb);
	float Reach = GetLimbReachLength(Mesh, Limb);
	if (Reach <= KINDA_SMALL_NUMBER || Mesh->GetBoneIndex(RootBone) == INDEX_NONE)
	{
		return Target;
	}

	FVector Root = Mesh->GetBoneLocation(RootBone);
	// The rig subtracts the palm offset before solving the wrist. Apply the same
	// offset here so a downward reach can't use the socket as extra forearm length.
	const bool bHand = Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand;
	if (bHand && LastDominantClimbClip.IsValid() && !IsHangControllingMove()
		&& LimbUpperLengthCache[Limb] > 0.f && LimbLowerLengthCache[Limb] > 0.f)
	{
		const int32 Wrist = Mesh->GetBoneIndex(LimbContactBoneCache[Limb]);
		if (Wrist != INDEX_NONE)
		{
			Root += Mesh->GetBoneTransform(Wrist).TransformVector(LimbContactOffsetCache[Limb]);
			Reach = (LimbUpperLengthCache[Limb] + LimbLowerLengthCache[Limb]) * static_cast<float>(Mesh->GetComponentScale().X);
		}
	}
	const FVector ToTarget = Target - Root;
	const float Distance = static_cast<float>(ToTarget.Size());
	const float Soft = GetLimbReachRatioForMidAngle(Mesh, Limb, ReachSettings.LimbReachSoftStartMidAngle) * Reach;
	const float Limit = GetLimbReachRatioForMidAngle(Mesh, Limb, ReachSettings.LimbReachLimitMidAngle) * Reach;
	if (Distance <= FMath::Min(Soft, Limit) || Distance <= KINDA_SMALL_NUMBER)
	{
		return Target;
	}

	// Past the soft start: d' = s + (M - s)(1 - e^-((d - s)/(M - s))) - slope 1 where it begins (no kink), asymptotic to the
	// limit M. No soft band (M <= s) = a hard cap at M.
	const float Band = Limit - Soft;
	const float Capped = (Band > KINDA_SMALL_NUMBER)
		? Soft + Band * (1.0f - FMath::Exp(-(Distance - Soft) / Band))
		: Limit;
	const FVector Shown = Root + ToTarget * (Capped / Distance);

#if ENABLE_DRAW_DEBUG
	// YELLOW = the part of the target the limb can't reach (shown point -> real target).
	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld())
	{
		DrawDebugLine(GetWorld(), Shown, Target, FColor::Yellow, false, -1.0f, 0, 1.0f);
	}
#endif
	return Shown;
}

FName URogueCharacterMoverComponent::GetLimbReachTipName(int32 Limb) const
{
	const auto& LimbSetupSettings = Profile().LimbSetup;
	switch (Limb)
	{
	case RogueClimbLimb::LeftFoot:  return LimbSetupSettings.LeftFootReachTipName;
	case RogueClimbLimb::RightFoot: return LimbSetupSettings.RightFootReachTipName;
	case RogueClimbLimb::LeftHand:  return LimbSetupSettings.LeftHandSocketName;
	default:                        return LimbSetupSettings.RightHandSocketName;
	}
}

void URogueCharacterMoverComponent::RefreshLimbReachCache(const USkeletalMesh* Asset) const
{
	if (!Asset || LimbReachLengthCacheMesh.Get() == Asset)
	{
		return;
	}
	LimbReachLengthCacheMesh = Asset;
	for (int32 Index = 0; Index < RogueClimbLimb::Count; ++Index)
	{
		LimbReachLengthCache[Index] = ComputeLimbChainLength(*Asset, GetLimbRootBoneName(Index), GetLimbReachTipName(Index));
		ComputeLimbSegmentLengths(*Asset, GetLimbRootBoneName(Index), GetLimbReachTipName(Index), LimbUpperLengthCache[Index],
			LimbLowerLengthCache[Index]);
		ComputeLimbContact(*Asset, GetLimbReachTipName(Index), LimbContactBoneCache[Index], LimbContactOffsetCache[Index]);
	}
}

float URogueCharacterMoverComponent::GetLimbReachLength(const USkeletalMeshComponent* Mesh, int32 Limb) const
{
	const USkeletalMesh* Asset = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
	if (!Asset)
	{
		return 0.0f;
	}
	RefreshLimbReachCache(Asset);
	return LimbReachLengthCache[Limb] * static_cast<float>(Mesh->GetComponentScale().X);
}

void URogueCharacterMoverComponent::GetLimbContact(const USkeletalMeshComponent* Mesh, int32 Limb, FName& OutBone, FVector& OutOffset) const
{
	OutBone = NAME_None;
	OutOffset = FVector::ZeroVector;
	const USkeletalMesh* Asset = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
	if (!Asset)
	{
		return;
	}
	RefreshLimbReachCache(Asset);
	OutBone = LimbContactBoneCache[Limb];
	OutOffset = LimbContactOffsetCache[Limb];
}

bool URogueCharacterMoverComponent::IsLimbHeldForLeash(const FClimbLimbPin& Pin)
{
	return !Pin.bRegripSwing && (Pin.bPinned || (!Pin.bApproaching && Pin.Weight > KINDA_SMALL_NUMBER));
}

float URogueCharacterMoverComponent::GetLimbReachRatioForMidAngle(const USkeletalMeshComponent* Mesh, int32 Limb,
	float MidAngleDegrees) const
{
	const double Theta = FMath::DegreesToRadians(FMath::Clamp(static_cast<double>(MidAngleDegrees), 0.0, 180.0));
	const USkeletalMesh* Asset = Mesh ? Mesh->GetSkeletalMeshAsset() : nullptr;
	if (Asset)
	{
		RefreshLimbReachCache(Asset);
	}
	const double A = Asset ? LimbUpperLengthCache[Limb] : 0.0;
	const double B = Asset ? LimbLowerLengthCache[Limb] : 0.0;
	if (A <= UE_KINDA_SMALL_NUMBER || B <= UE_KINDA_SMALL_NUMBER)
	{
		return static_cast<float>(FMath::Sin(0.5 * Theta)); // bone lengths unknown: equal bones
	}
	// Law of cosines: the span across the mid joint at interior angle theta, over the straight length.
	return static_cast<float>(FMath::Sqrt(FMath::Max(0.0, A * A + B * B - 2.0 * A * B * FMath::Cos(Theta))) / (A + B));
}

float URogueCharacterMoverComponent::GetLimbLeashRatioLimit(const USkeletalMeshComponent* Mesh, int32 Limb) const
{
	const auto& ReachSettings = Profile().Reach;
	// The leash angle - for a hand the dead hang holds, eased toward its dead-hang angle with DeadHangAlpha (one limit at any
	// moment, just higher in that stance).
	float Angle = ReachSettings.LimbLeashMaxMidAngle;
	if (Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand)
	{
		Angle = FMath::Lerp(ReachSettings.LimbLeashMaxMidAngle, Profile().DeadHang.DeadHangLeashMaxMidAngle, DeadHangAlpha);
	}
	return GetLimbReachRatioForMidAngle(Mesh, Limb, Angle) * GetLimbReachLength(Mesh, Limb);
}

float URogueCharacterMoverComponent::GetLimbLeashLimit(const USkeletalMeshComponent* Mesh, int32 Limb) const
{
	const float Reach = GetLimbReachLength(Mesh, Limb);
	const float RatioLimit = GetLimbLeashRatioLimit(Mesh, Limb);
	const FClimbLimbPin& Pin = GetLimbPin(Limb);
	return (IsLimbHeldForLeash(Pin) && Pin.LeashPlantDistance >= 0.0f)
		? FMath::Clamp(Pin.LeashPlantDistance, RatioLimit, Reach)
		: RatioLimit;
}

bool URogueCharacterMoverComponent::IsDeadHangHoldingHand(int32 Limb) const
{
	return (HasForcedHangCatch() || DeadHangAlpha > KINDA_SMALL_NUMBER) && (Limb == RogueClimbLimb::LeftHand || Limb == RogueClimbLimb::RightHand);
}

namespace
{
	// The body stops this far inside each arm's limit (cm) - only so a frame of pose change (the pose is last tick's) can't tip
	// an arm past it. Not a limit of its own.
	constexpr double DeadHangLimitTolerance = 1.0;
	// How fast the body offset follows a changing solve while it's held (1/s) - the idle pose breathes; the alpha does the ease.
	constexpr float DeadHangOffsetFollowSpeed = 10.0f;
}

namespace RogueClimbHang
{
	// The LOWEST point (largest along Down) of { T : |T - C1| <= L1, |T - C2| <= L2, T . N >= W } - two balls and a half-space.
	// A linear objective over a convex set peaks on its boundary, where the active constraints are one ball (its bottom), both
	// balls (the bottom of the circle where the spheres meet), a ball and the plane (the bottom of their circle), or all three
	// (where the spheres' circle crosses the plane). Every candidate is tried; the lowest feasible one wins. False if empty.
	bool LowestInTwoBallsAndHalfSpace(const FVector& C1, double L1, const FVector& C2, double L2, const FVector& N, double W,
		const FVector& Down, FVector& OutT)
	{
		constexpr double Eps = 0.01; // cm
		auto Feasible = [&](const FVector& P)
		{
			return FVector::Dist(P, C1) <= L1 + Eps && FVector::Dist(P, C2) <= L2 + Eps && FVector::DotProduct(P, N) >= W - Eps;
		};
		bool bFound = false;
		double Best = 0.0;
		auto Consider = [&](const FVector& P)
		{
			if (Feasible(P))
			{
				const double Height = FVector::DotProduct(P, Down);
				if (!bFound || Height > Best)
				{
					Best = Height;
					OutT = P;
					bFound = true;
				}
			}
		};
		// Down, flattened onto the plane through the given normal (the way "lowest" points inside that plane).
		auto DownAcross = [&Down](const FVector& Normal) { return FVector::VectorPlaneProject(Down, Normal).GetSafeNormal(); };

		// 1) Each ball's bottom.
		Consider(C1 + Down * L1);
		Consider(C2 + Down * L2);

		// 2) The bottom of the circle where the two spheres meet.
		const FVector Between = C2 - C1;
		const double Gap = Between.Size();
		bool bCircle = false;
		FVector CircleCenter = FVector::ZeroVector;
		FVector Axis = FVector::ZeroVector;
		double CircleRadius = 0.0;
		if (Gap > Eps)
		{
			Axis = Between / Gap;
			const double X = (Gap * Gap + L1 * L1 - L2 * L2) / (2.0 * Gap);
			const double RadiusSq = L1 * L1 - X * X;
			if (RadiusSq >= 0.0)
			{
				bCircle = true;
				CircleCenter = C1 + Axis * X;
				CircleRadius = FMath::Sqrt(RadiusSq);
				const FVector Dir = DownAcross(Axis);
				Consider(Dir.IsZero() ? CircleCenter : CircleCenter + Dir * CircleRadius);
			}
		}

		// 3) The bottom of each sphere's circle on the plane T . N = W.
		for (int32 Ball = 0; Ball < 2; ++Ball)
		{
			const FVector& C = (Ball == 0) ? C1 : C2;
			const double L = (Ball == 0) ? L1 : L2;
			const double Delta = W - FVector::DotProduct(C, N); // C + N * Delta lies on the plane
			if (FMath::Abs(Delta) <= L)
			{
				const FVector Center = C + N * Delta;
				const FVector Dir = DownAcross(N);
				Consider(Dir.IsZero() ? Center : Center + Dir * FMath::Sqrt(L * L - Delta * Delta));
			}
		}

		// 4) Where the spheres' circle crosses the plane.
		if (bCircle && CircleRadius > Eps)
		{
			FVector E1;
			FVector E2;
			Axis.FindBestAxisVectors(E1, E2);
			const double A = CircleRadius * FVector::DotProduct(E1, N);
			const double B = CircleRadius * FVector::DotProduct(E2, N);
			const double K = W - FVector::DotProduct(CircleCenter, N);
			const double R = FMath::Sqrt(A * A + B * B);
			if (R > Eps && FMath::Abs(K) <= R)
			{
				const double Phi = FMath::Atan2(B, A);
				const double Spread = FMath::Acos(FMath::Clamp(K / R, -1.0, 1.0));
				for (const double Sign : { -1.0, 1.0 })
				{
					const double T = Phi + Sign * Spread;
					Consider(CircleCenter + (E1 * FMath::Cos(T) + E2 * FMath::Sin(T)) * CircleRadius);
				}
			}
		}
		return bFound;
	}
}

void URogueCharacterMoverComponent::RefreshDeadHang(const USkeletalMeshComponent* Mesh)
{
	if (HangTransfer.Active())
	{
		DeadHangAlpha = HangTransfer.Suspension;
		bDeadHangSuspended = DeadHangAlpha > 0.f;
		DeadHangDropWorld = DeadHangOffsetWorld = FVector::ZeroVector;
		// The transferred pair has already taken the full weight. Re-arming
		// the idle delay after the capsule turns would drop suspension for a frame.
		DeadHangArmSimTimeMs = LastPreSimTimeMs - 1000.0 * Profile().DeadHang.DeadHangDelaySeconds;
		return;
	}
	const auto& DeadHangSettings = Profile().DeadHang;
	const float Dt = LastPreSimDeltaSeconds;

	// 1) WHEN: a full lower-body hang, no clip-driven travel, for DeadHangDelaySeconds, with BOTH hands holding at full
	// weight (a hand caught mid-swing is on its way back to its last grip: ResolveLimbPinPredictive).
	const bool bIdle = GetClimbMoveSpeedFraction() <= Profile().FootIK.FootPlantIdleInputDeadzone;
	const bool bHangIdle = DeadHangSettings.bDeadHang && Mesh && IsClimbing() && IsLowerBodyHanging() && bIdle;
	if (!bHangIdle)
	{
		DeadHangArmSimTimeMs = LastPreSimTimeMs;
	}
	auto IsHolding = [](const FClimbLimbPin& Pin) { return Pin.bPinned && !Pin.bRegripSwing && Pin.Weight >= 0.9f; };
	// A hang starts with two landed grips. Only the suspended sequencer may intentionally unload one.
	const bool bExchanging = HangStep.Phase != EHangPhase::Idle && bDeadHangSuspended && bHangControlsMove;
	const bool bVoluntaryHang = bHangIdle && (bExchanging
		? IsHolding(LeftHandPin) || IsHolding(RightHandPin)
		: IsHolding(LeftHandPin) && IsHolding(RightHandPin)
			&& LastPreSimTimeMs - DeadHangArmSimTimeMs >= DeadHangSettings.DeadHangDelaySeconds * 1000.0);
	// The release starts the rig immediately. The ordinary dead-hang delay
	// would lose the acceleration that pulled the feet off in the first place.
	const bool bActive = HasForcedHangCatch() ? !ForcedHang.IsWallRecovery() : bVoluntaryHang;
	const bool bLowerReturn = ForcedHang.IsWallRecovery() && ForcedHang.Destination == EHangReturn::LowerBody;

	// 2) WHERE: the body (both shoulders together - one rigid offset T) goes to the LOWEST spot where BOTH arms are within
	// their dead-hang leash limit and the shoulders stay DeadHangShoulderClearance in front of the wall - so it swings in
	// under the hands and sinks until the first arm straightens (the pendulum's rest), resting against the face if it's in
	// the way. Per hand, "within the limit" is a ball: |S + T - H| <= L, i.e. T inside the ball of radius L around H - S. Arm
	// span = shoulder to the IK target (the pin pushed out by the lip standoff, exactly as the leash measures it); L = the
	// hand's leash limit at DeadHangLeashMaxMidAngle. Solved from the shoulders WITHOUT the shift the evaluated pose already
	// carries (last tick's), so it doesn't compound.
	FString Report; // for the engage log (game.climbing.DebugDraw)
	if (bActive)
	{
		bDeadHangSuspended = IsHangControllingMove();
	}
	if (bActive && bDeadHangSuspended)
	{
		// The rig reads this frame's rotated shoulders. Never feed last frame's pose into a second pelvis solve.
		DeadHangOffsetWorld = FVector::ZeroVector;
		Report = TEXT(" suspended from both hands");
	}
	else if (bActive || bLowerReturn)
	{
		const FVector Down = -GetUpDirection();
		const FVector N = ClimbDominantSurfaceNormalCache.GetSafeNormal();
		const FVector PlanePoint = ClimbDominantSurfaceLocationCache;

		FVector Shoulder[2];
		FVector Target[2];
		double Limit[2] = {};
		double Reach[2] = {};
		bool bValid = !N.IsZero();
		const int32 Hands[2] = { RogueClimbLimb::LeftHand, RogueClimbLimb::RightHand };
		for (int32 Index = 0; Index < 2 && bValid; ++Index)
		{
			const int32 Limb = Hands[Index];
			const FName RootBone = GetLimbRootBoneName(Limb);
			Reach[Index] = GetLimbReachLength(Mesh, Limb);
			if (Mesh->GetBoneIndex(RootBone) == INDEX_NONE || Reach[Index] <= UE_KINDA_SMALL_NUMBER)
			{
				bValid = false;
				break;
			}
			const FClimbLimbPin& Pin = GetLimbPin(Limb);
			Shoulder[Index] = Mesh->GetBoneLocation(RootBone) - LastPublishedBodyShiftWorld;
			Target[Index] = Pin.Location + Pin.Normal.GetSafeNormal() * Profile().LimbIK.LimbPinSurfaceOffset;
			Limit[Index] = FMath::Max(0.0, GetLimbReachRatioForMidAngle(Mesh, Limb, DeadHangSettings.DeadHangLeashMaxMidAngle) * Reach[Index]
				- DeadHangLimitTolerance);
		}

		FVector Offset = FVector::ZeroVector;
		if (bValid)
		{
			// The wall: every shoulder at least the clearance in front of the face -> T . N >= Clearance - (nearest shoulder's gap).
			const double NearestGap = FMath::Min(FVector::DotProduct(Shoulder[0] - PlanePoint, N), FVector::DotProduct(Shoulder[1] - PlanePoint, N));
			const double W = DeadHangSettings.DeadHangShoulderClearance - NearestGap;
			if (!RogueClimbHang::LowestInTwoBallsAndHalfSpace(Target[0] - Shoulder[0], Limit[0], Target[1] - Shoulder[1], Limit[1], N, W, Down, Offset))
			{
				Offset = FVector::ZeroVector; // no spot within both arms' reach (hands too far apart): leave the body as it is
				Report = TEXT(" | no spot within both arms' limits - body left as it is");
			}
			else
			{
				const FVector Along = FVector::VectorPlaneProject(Offset, N);
				Report = FString::Printf(TEXT(" | %.0f cm down, %.0f cm toward the wall, %.0f cm sideways"),
					FVector::DotProduct(Offset, Down), -FVector::DotProduct(Offset, N),
					FVector::VectorPlaneProject(Along, Down).Size());
				for (int32 Index = 0; Index < 2; ++Index)
				{
					const double Before = FVector::Dist(Shoulder[Index], Target[Index]);
					const double After = FVector::Dist(Shoulder[Index] + Offset, Target[Index]);
					Report += FString::Printf(TEXT(" | %s: span %.0f -> %.0f cm of reach %.0f (limit %.0f)"),
						Index == 0 ? TEXT("LH") : TEXT("RH"), Before, After, Reach[Index], Limit[Index]);
				}
			}
		}

		// Follow the solve smoothly while held (the pose breathes); while the alpha is still ~0, take it as is - the alpha eases.
		DeadHangOffsetWorld = (DeadHangAlpha <= 0.01f || Dt <= 0.0f)
			? Offset
			: FMath::VInterpTo(DeadHangOffsetWorld, Offset, Dt, DeadHangOffsetFollowSpeed);
	}

	// 3) EASE: in after the delay, out on input or leaving the hang - the offset fades with the alpha, keeping its last value.
	const bool bTimedRecovery = ForcedHang.IsWallRecovery();
	if (bTimedRecovery)
	{
		DeadHangAlpha = ForcedHang.RecoveryStartAlpha * (1.f - ForcedHang.RecoveryProgress);
	}
	else
	{
		const float AlphaTarget = bActive ? 1.0f : 0.0f;
		const float Speed = bActive ? DeadHangSettings.DeadHangBlendInSpeed : DeadHangSettings.DeadHangBlendOutSpeed;
		DeadHangAlpha = (Speed > 0.0f && Dt > 0.0f) ? FMath::FInterpTo(DeadHangAlpha, AlphaTarget, Dt, Speed) : AlphaTarget;
	}
	if (!IsClimbing() && !IsCornerTurning() && !HasForcedHangCatch())
	{
		DeadHangAlpha = 0.0f; // off the wall: nothing to hang from
	}
	if (!bActive && !bTimedRecovery && DeadHangAlpha <= 0.001f)
	{
		DeadHangAlpha = 0.0f;
		DeadHangOffsetWorld = FVector::ZeroVector;
	}
	if (DeadHangAlpha <= 0.0f && (!bTimedRecovery || ForcedHang.RecoveryTime >= 1.0))
	{
		bDeadHangSuspended = false;
	}
	DeadHangDropWorld = DeadHangOffsetWorld * (bLowerReturn ? ForcedHang.RecoveryProgress : DeadHangAlpha);

	if (bActive != bDeadHangWasActive && RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove))
	{
		if (bActive)
		{
			UE_LOG(LogTemp, Log, TEXT("[ClimbDeadHang] hanging%s"), *Report);
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("[ClimbDeadHang] released"));
		}
	}
	bDeadHangWasActive = bActive;

#if ENABLE_DRAW_DEBUG
	// The body's offset, from the capsule centre (orange, like the weight shift - an adjustment in progress; the weight shift
	// is off in a full hang, so the two never overlap).
	if (RogueClimbDebug::IsOn(CVarClimbingDebugClimbMove) && GetWorld() && GetUpdatedComponent() && !DeadHangDropWorld.IsNearlyZero(0.1))
	{
		const FVector Center = GetUpdatedComponent()->GetComponentLocation();
		DrawDebugLine(GetWorld(), Center, Center + DeadHangDropWorld, FColor::Orange, false, -1.0f, 0, 1.0f);
		DrawDebugSphere(GetWorld(), Center + DeadHangDropWorld, 3.0f, 8, FColor::Orange, false, -1.0f, 0, 0.5f);
	}
#endif
}

bool URogueCharacterMoverComponent::FindHandFallbackGrip(const FVector& VoidTarget, const FVector& LastGrip,
	const FVector& WallNormal, FVector& OutLocation, FVector& OutNormal) const
{
	// Default to grace-holding the last grip (the segment's far, on-wall end) - always a valid hold when we get here.
	OutLocation = LastGrip;
	OutNormal = WallNormal;
	if (!GetWorld())
	{
		return true;
	}

	// Sample a couple of points between the intended (void) grip and the last good grip; take the hit CLOSEST to the void
	// (most reach toward where the clip wanted the hand), so check the near fraction first. Each sample sphere-sweeps
	// toward the wall from just off it (the same pattern as the hand grip probe).
	const float Fractions[2] = { Profile().LimbIK.HandFallbackSampleNear, Profile().LimbIK.HandFallbackSampleFar };
	const FCollisionShape Sphere = FCollisionShape::MakeSphere(Profile().HandIK.HandProbeRadius);
	for (const float T : Fractions)
	{
		const FVector Sample = FMath::Lerp(VoidTarget, LastGrip, T);
		const FVector Origin = Sample + WallNormal * Profile().HandIK.HandProbeBackoff;
		const FVector End = Origin - WallNormal * (Profile().HandIK.HandProbeBackoff + Profile().HandIK.HandProbeReach);
		FHitResult Hit;
		if (RogueSurfaceQuery::SweepSingle(GetWorld(), Hit, Origin, End, FQuat::Identity, CLIMB_CHANNEL, Sphere, ClimbQueryParams)
			&& !Hit.bStartPenetrating)
		{
			const bool bSameFace = FVector::DotProduct(Hit.ImpactNormal, WallNormal) > 0.3f;
			if (bSameFace && IsTouchableSurface(Hit.ImpactNormal))
			{
				OutLocation = Hit.ImpactPoint; // raw; LimbPinSurfaceOffset is applied at consume (RefreshLimbPins)
				OutNormal = Hit.ImpactNormal;
				return true;
			}
		}
	}
	return true; // nothing between hit -> grace-hold LastGrip (already set)
}

namespace
{
	// The climb mode's orientation rule: up follows the face's up-slope, forward faces into it.
	FQuat CornerFacingQuat(const FVector& Up, const FVector& FaceNormal)
	{
		FVector FaceUp = (Up - Up.ProjectOnToNormal(FaceNormal)).GetSafeNormal();
		if (FaceUp.IsNearlyZero()) { FaceUp = Up; }
		return FRotationMatrix::MakeFromZX(FaceUp, -FaceNormal).ToQuat();
	}

	// The ball rolls at the hand row's height; a pose is the body's: along the face's up-slope to Reference's height.
	FVector CornerPoseAtHeight(const FVector& Up, const FVector& Reference, const FVector& Point, const FVector& FaceNormal)
	{
		FVector FaceUp = (Up - Up.ProjectOnToNormal(FaceNormal)).GetSafeNormal();
		if (FaceUp.IsNearlyZero()) { FaceUp = Up; }
		const double Rise = FVector::DotProduct(Point - Reference, Up);
		return Point - FaceUp * (Rise / FMath::Max(FVector::DotProduct(FaceUp, Up), 0.3));
	}

	// The rolling ball's sweep (a sphere of Ball's radius), as FClimbRollingBallSweepFn reports it.
	bool SweepClimbBall(const UWorld& World, const FCollisionShape& Ball, const FCollisionQueryParams& Params, const FVector& Start,
		const FVector& End, FClimbRollingBallHit& OutHit)
	{
		FHitResult Hit;
		if (!RogueSurfaceQuery::SweepSingle(&World, Hit, Start, End, FQuat::Identity, CLIMB_CHANNEL, Ball, Params))
		{
			return false;
		}
		OutHit.Location = Hit.Location;
		OutHit.ImpactPoint = Hit.ImpactPoint;
		OutHit.Normal = Hit.Normal;
		OutHit.ImpactNormal = Hit.ImpactNormal;
		OutHit.bStartPenetrating = Hit.bStartPenetrating;
		OutHit.PenetrationDepth = Hit.PenetrationDepth;
		return true;
	}
}

FClimbRollingBallSettings URogueCharacterMoverComponent::MakeClimbBallSettings() const
{
	const auto& RollingBallSettings = Profile().RollingBall;
	float CapR = 0.0f;
	float CapHH = 0.0f;
	GetClimbCapsuleSize(CapR, CapHH);
	FClimbRollingBallSettings Settings;
	Settings.Radius = FMath::Max(1.0f, CapR); // the climb capsule's: where the ball can't go, the body can't either
	Settings.Step = FMath::Max(1.0f, RollingBallSettings.ClimbBallStep);
	Settings.MinStep = FMath::Max(1.0f, RollingBallSettings.ClimbBallMinStep);
	Settings.SmoothStepDegrees = FMath::Max(0.1f, RollingBallSettings.ClimbBallSmoothDegrees);
	return Settings;
}

bool URogueCharacterMoverComponent::FitClimbCapsulePushedOut(FVector& Location, const FQuat& Rotation, const FVector& OutDirection) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	float CapR = 0.0f;
	float CapHH = 0.0f;
	GetClimbCapsuleSize(CapR, CapHH);
	const FCollisionShape FitCapsule = FCollisionShape::MakeCapsule(CapR, FMath::Max(CapHH, CapR));
	constexpr float MaxPushOut = 10.0f;
	constexpr float PushStep = 2.0f;
	for (float Push = 0.0f; Push <= MaxPushOut + KINDA_SMALL_NUMBER; Push += PushStep)
	{
		const FVector Candidate = Location + OutDirection * Push;
		if (!RogueSurfaceQuery::OverlapAnyTest(World, Candidate, Rotation, CLIMB_CHANNEL, FitCapsule, ClimbQueryParams))
		{
			Location = Candidate;
			return true;
		}
	}
	return false;
}

void URogueCharacterMoverComponent::RefreshCornerProbes(const FMoverInputCmdContext& InputCmd)
{
	LeftCorner = FClimbCornerProbeResult();
	RightCorner = FClimbCornerProbeResult();

	UWorld* World = GetWorld();
	if (!IsClimbing() || IsHangControllingMove() || bClimbOnCeiling || bClimbWaitingForTurn || ClimbDominantSurfaceNormalCache.IsNearlyZero() || !GetUpdatedComponent() || !World)
	{
		LastCornerVerdictCode[0] = LastCornerVerdictCode[1] = 255; // the next climb logs both sides afresh
		ClimbBallRows[0].Samples.Reset();
		ClimbBallRows[1].Samples.Reset();
		return;
	}

	// ONLY THE SIDE THE STICK HEADS: a turn starts only from a sideways stick (URogueCornerTurnTransition), so the other side
	// needs no ball. A side counts when the map's heading leads that way (GetClimbStickHeading - the map reaches farther there
	// too) or the transition's own test passes on the raw stick (sideways past CornerTurnIntentThreshold and over the up/down
	// part) - so the transition never asks for a side that wasn't probed.
	float HeadingSide = 0.0f;
	{
		const FVector2D Heading = GetClimbStickHeading(InputCmd);
		if (FMath::Abs(Heading.X) >= RogueClimbHeading::LeadPart)
		{
			HeadingSide = (Heading.X > 0.0) ? 1.0f : -1.0f;
		}
		const FCharacterDefaultInputs* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
		const FVector Stick = Inputs ? Inputs->GetMoveInput() : FVector::ZeroVector;
		if (HeadingSide == 0.0f && FMath::Abs(Stick.Y) >= Profile().CornerTurn.CornerTurnIntentThreshold && FMath::Abs(Stick.Y) > FMath::Abs(Stick.X))
		{
			HeadingSide = (Stick.Y > 0.0) ? 1.0f : -1.0f;
		}
	}

	// THE BALL DRAWS THE LINE between a climb and a corner (ReadCornerFromBall): the ball - the climb capsule's size - rolls
	// from the hand seed along the hand row's height just as far as its reading asks: past the reach (and a quarter turn round
	// an edge) to find the first bend, then a body width past it to tell a corner from a step. The new face beyond that is the
	// turn's to read, as it reaches the corner (FindCornerTurnEnd).
	const FClimbSurfaceMap& Map = ClimbSurfaceMap;
	const bool bHasSeed = Map.bValid && Map.Cells.IsValidIndex(Map.StartCell) && Map.Cells[Map.StartCell].bValid;
	const FClimbRollingBallSettings BallSettings = MakeClimbBallSettings();
	const FCollisionShape Ball = FCollisionShape::MakeSphere(static_cast<float>(BallSettings.Radius));
	auto SweepBall = [this, World, &Ball](const FVector& Start, const FVector& End, FClimbRollingBallHit& OutHit)
	{
		return SweepClimbBall(*World, Ball, ClimbQueryParams, Start, End, OutHit);
	};

	double BallMs = 0.0;
	const double ArmReach = GetCornerArmReach();
	for (const float Side : { -1.0f, 1.0f })
	{
		const int32 SideIndex = (Side > 0.0f) ? 1 : 0;
		FClimbRollingBallRow& Row = ClimbBallRows[SideIndex];
		if (Side != HeadingSide)
		{
			// Not probed (VerdictCode 0, not logged); the next probe of this side logs its verdict afresh. The row is emptied
			// whole - its sweep count too, or the cost log would keep counting the last roll's sweeps every tick.
			Row.Samples.Reset();
			Row.Sweeps = 0;
			Row.Stop = EClimbRollingBallStop::None;
			FClimbCornerProbeResult& NotProbed = (Side > 0.0f) ? RightCorner : LeftCorner;
			NotProbed.Verdict = TEXT("not probed (the stick isn't heading this way)");
			LastCornerVerdictCode[SideIndex] = 0;
			continue;
		}

		// BLOCKED -> TURN: on the side a blocked stride heads, the corner is searched for up to CornerBlockedMaxReach, past the
		// arms. The stride check stops the climb a stride short of a corner, at a distance that depends on where the clip plants
		// its hands, not on a fixed extra: only the surface says where the corner is.
		const bool bBlockedThisSide = ClimbStrideBlockedSide == Side && IsClimbMoveBlocked() && Profile().Corner.CornerBlockedMaxReach > 0.0f;
		const double SearchTo = bBlockedThisSide ? FMath::Max(ArmReach, static_cast<double>(Profile().Corner.CornerBlockedMaxReach)) : ArmReach;

		FClimbBallCornerReading Reading;
		const uint64 BallStartCycles = FPlatformTime::Cycles64();
		if (bHasSeed && Row.Begin(Map.Cells[Map.StartCell].Point, Map.Cells[Map.StartCell].Normal, Map.Up, Side, BallSettings, SweepBall))
		{
			Reading = ReadCornerFromBall(Row, Side, SearchTo);
			for (int32 Roll = 0; Roll < 6 && Reading.NeedLength > 0.0 && Row.CanExtend(); ++Roll)
			{
				Row.Extend(Reading.NeedLength, SweepBall);
				Reading = ReadCornerFromBall(Row, Side, SearchTo);
			}
			if (Reading.NeedLength > 0.0 && !Reading.bCorner && Reading.VerdictCode == 0)
			{
				// Still asking for more after the last roll: nothing seen far enough to offer.
				Reading.VerdictCode = 13;
				Reading.Verdict = FString::Printf(TEXT("can't tell a corner from a step: the ball still needs to roll to %.0f cm (rolled %.0f)"),
					Reading.NeedLength, Row.GetLength());
			}
		}
		else
		{
			Row.Samples.Reset();
			Reading.VerdictCode = 12;
			Reading.Verdict = bHasSeed ? TEXT("no ball (it couldn't be dropped onto the hand seed)") : TEXT("no ball (the surface map has no hand seed)");
		}
		BallMs += FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - BallStartCycles);

		FClimbCornerProbeResult& Corner = (Side > 0.0f) ? RightCorner : LeftCorner;
		Corner = ProbeCorner(Side, Row, Reading, /*bArmLimited*/ !bBlockedThisSide);

		// The verdict, logged when it changes (game.climbing.DebugDraw): why this side's corner is or isn't offered.
		if (Corner.VerdictCode != LastCornerVerdictCode[SideIndex] && RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn))
		{
			const FString What = (Corner.Type != ERogueClimbCornerType::None)
				? FString::Printf(TEXT("%s %.0f deg, the bend starts %.0f cm away%s - "), Corner.Type == ERogueClimbCornerType::Inner ? TEXT("INNER") : TEXT("OUTER"),
					Corner.TurnDegrees, Reading.StartDistance, bBlockedThisSide ? TEXT(" (stride blocked)") : TEXT(""))
				: FString();
			UE_LOG(LogTemp, Log, TEXT("[CornerTurn] %s side: %s%s"), Side > 0.0f ? TEXT("right") : TEXT("left"), *What, *Corner.Verdict);
		}
		LastCornerVerdictCode[SideIndex] = Corner.VerdictCode;
#if ENABLE_DRAW_DEBUG
		if (bBlockedThisSide && RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn))
		{
			const FVector N = ClimbDominantSurfaceNormalCache.GetSafeNormal();
			const FVector WallRight = FVector::CrossProduct(N, FVector::VectorPlaneProject(GetUpDirection(), N).GetSafeNormal());
			const FString What = Corner.bAvailable ? FString::Printf(TEXT("turn offered (the bend starts %.0f cm away)"), Reading.StartDistance) : Corner.Verdict;
			DrawDebugString(World, GetUpdatedComponent()->GetComponentLocation() + WallRight * Side * 60.0f + GetUpDirection() * 40.0f,
				FString::Printf(TEXT("stride blocked: %s"), *What), nullptr, Corner.bAvailable ? FColor::Green : FColor::Silver, 0.0f);
		}
#endif
	}

	if (RogueClimbDebug::IsOn(CVarClimbingDebugRollingBall))
	{
		DrawClimbRollingBallDebug(BallMs, ClimbBallRows[0].Sweeps + ClimbBallRows[1].Sweeps);
	}
}

FClimbBallCornerReading URogueCharacterMoverComponent::ReadCornerFromBall(const FClimbRollingBallRow& Row, float Side, double SearchTo) const
{
	const auto& CornerSettings = Profile().Corner;
	FClimbBallCornerReading Reading;
	const TArray<FClimbRollingBallSample>& Samples = Row.Samples;
	const int32 Count = Samples.Num();
	if (Count == 0)
	{
		Reading.VerdictCode = 12;
		Reading.Verdict = TEXT("no ball");
		return Reading;
	}
	const double Window = FMath::Max(10.0, static_cast<double>(CornerSettings.CornerBodyWindow));
	const double MinTurn = FMath::Max(1.0, static_cast<double>(GetCornerMinTurnDegrees()));
	// A step of a bend turns sharper than the corner's own rate - its min turn per body window (degrees per cm of the centre's
	// path). A curve gentler than that all the way never turns the min within a window: it's climbed, not turned.
	const double SharpPerCm = MinTurn / Window;
	const double Radius = Row.GetRadius();
	const double StepMargin = FMath::Max(static_cast<double>(Profile().RollingBall.ClimbBallStep), 1.0);
	// Roll on first when the ball is short of Length and could go farther.
	auto NeedMore = [&Row, &Reading](double Length)
	{
		if (Row.CanExtend() && Row.GetLength() < Length - 1.0)
		{
			Reading.NeedLength = Length;
			return true;
		}
		return false;
	};

	// Along the surface: the contacts' path from the body to each sample (the arms and the reach are measured on the surface,
	// not on the ball centre's path - longer round a convex face, shorter across a crease).
	TArray<double, TInlineAllocator<64>> SurfaceDistance;
	SurfaceDistance.SetNumUninitialized(Count);
	SurfaceDistance[0] = 0.0;
	for (int32 Index = 1; Index < Count; ++Index)
	{
		SurfaceDistance[Index] = SurfaceDistance[Index - 1] + FVector::Dist(Samples[Index - 1].Contact, Samples[Index].Contact);
	}
	// The step into Index turns Sign's way (+1 concave, -1 convex) at least at the corner's rate.
	auto IsSharpStep = [&Samples, SharpPerCm](int32 Index, double Sign)
	{
		const FClimbRollingBallSample& Sample = Samples[Index];
		const double Length = FMath::Max(Sample.Distance - Samples[Index - 1].Distance, 1.0);
		return Sample.StepTurn * Sign > 0.0 && FMath::Abs(Sample.StepTurn) >= FMath::Max(SharpPerCm * Length, 2.0);
	};

	// From the body outward: the first window (starting within the reach) that turns the min is THE EVENT. Nothing past it is
	// read - a corner beyond a step is the stride's to reach first.
	double MostInWindow = 0.0; // the most any window starting within reach turned (the "no corner" verdict's number)
	for (int32 First = 0; First < Count && SurfaceDistance[First] <= SearchTo; ++First)
	{
		double Peak = 0.0;
		for (int32 Last = First + 1; Last < Count && Samples[Last].Distance - Samples[First].Distance <= Window; ++Last)
		{
			const double Net = Samples[Last].Turn - Samples[First].Turn;
			if (FMath::Abs(Net) > FMath::Abs(Peak))
			{
				Peak = Net;
			}
		}
		MostInWindow = FMath::Max(MostInWindow, FMath::Abs(Peak));
		if (FMath::Abs(Peak) < MinTurn)
		{
			continue;
		}

		// THE BEND: b0 = the last sample before its first sharp step (still on face 1); b1 = the most it has turned within a
		// window of b0, carried on while it keeps turning sharply (the rest of a pivot round an edge).
		const double Sign = (Peak > 0.0) ? 1.0 : -1.0;
		int32 B0 = First;
		while (B0 + 1 < Count && !IsSharpStep(B0 + 1, Sign))
		{
			++B0;
		}
		if (B0 + 1 >= Count)
		{
			break; // no step sharp enough (a long run of tiny turns): not a corner
		}
		int32 B1 = B0 + 1;
		double Best = 0.0;
		for (int32 Last = B0 + 1; Last < Count && Samples[Last].Distance - Samples[B0].Distance <= Window; ++Last)
		{
			const double Net = (Samples[Last].Turn - Samples[B0].Turn) * Sign;
			if (Net > Best)
			{
				Best = Net;
				B1 = Last;
			}
		}
		while (B1 + 1 < Count && IsSharpStep(B1 + 1, Sign))
		{
			++B1;
		}

		const double BendTurn = Samples[B1].Turn - Samples[B0].Turn;
		const double HalfBend = 0.5 * FMath::Abs(BendTurn);
		Reading.StartDistance = SurfaceDistance[B0];

		// THE FACES. Face 1 = b0, face 2 = the first rest past the bend (b1 may still touch the edge it pivoted round) - unless
		// that one already turns back sharply. But a sample whose contact sits ON the edge touches both faces, and its sweep
		// reports just one of them: b0 lands there when the long step before the bend ends just past the edge (the ball tilts
		// less than a sharp step's turn). A sample counts only if it RESTS on the face it reports - that normal within half the
		// bend of the ball's own (an edge sample naming the near face is off by its small tilt, and still fine: the edge lies on
		// both planes; one naming the far face is off by nearly the whole bend). Otherwise the nearest one that rests, within a
		// body window: back toward the body for face 1, on past the bend for face 2; none -> the ball's own normal.
		const FVector PlaneUp = GetUpDirection();
		const double RestCos = FMath::Cos(FMath::DegreesToRadians(0.5 * FMath::Abs(BendTurn)));
		auto RestsOnItsFace = [&Samples, &PlaneUp, RestCos](int32 Index)
		{
			const FClimbRollingBallSample& Sample = Samples[Index];
			const FVector Reported = FVector::VectorPlaneProject(Sample.SurfaceNormal, PlaneUp).GetSafeNormal();
			return !Reported.IsZero() && FVector::DotProduct(Reported, Sample.BallNormal) > RestCos;
		};
		Reading.Face1 = B0;
		Reading.bFace1FromBall = true;
		for (int32 Index = B0; Index >= 0 && Samples[B0].Distance - Samples[Index].Distance <= Window; --Index)
		{
			if (RestsOnItsFace(Index))
			{
				Reading.Face1 = Index;
				Reading.bFace1FromBall = false;
				break;
			}
		}

		// A STEP, NOT A CORNER (1) - IT TURNS BACK before it's CornerLandingDepth off face 1's plane: by more than half the bend
		// within a body window - a riser and its top (a block or a ledge sticking out, a recess, a bump) - nothing a turn could
		// land on (the clips land the End about that far out along the new face). Measured straight off face 1, so a bevel counts
		// by how far it sticks out, not by its slope's length; and within a body window, so a new face that only curves gently
		// back (a big cylinder past a crease) never adds up to a step's far edge. Round the far edge of a riser the contacts stay
		// on that edge while the ball pivots, so the whole pivot counts at the riser's depth. The ball rolls far enough to see it
		// - past the corner if it must: to the depth along a new face leaving face 1 at the bend's angle, plus the centre's arc
		// round that edge, plus a step. (The new face beyond is the turn's to read, as it reaches the corner - FindCornerTurnEnd.)
		const FClimbRollingBallSample& Face1Sample = Samples[Reading.Face1];
		FVector Face1Dir = Reading.bFace1FromBall ? Face1Sample.BallNormal
			: FVector::VectorPlaneProject(Face1Sample.SurfaceNormal, PlaneUp).GetSafeNormal();
		if (Face1Dir.IsZero())
		{
			Face1Dir = Face1Sample.BallNormal;
		}
		const double LandingDepth = FMath::Max(static_cast<double>(CornerSettings.CornerLandingDepth), 0.0);
		const double StepOverDepth = FMath::Clamp(static_cast<double>(Profile().ClimbFrame.ClimbStepOverMaxDepth), 0.0, LandingDepth);
		// The new face leaves face 1's plane at sin(bend) per cm along it - never slower than at the min turn's.
		const double OffRate = FMath::Max(FMath::Abs(FMath::Sin(FMath::DegreesToRadians(BendTurn))),
			FMath::Sin(FMath::DegreesToRadians(FMath::Min(MinTurn, 90.0))));
		const double LookTo = Samples[B1].Distance + LandingDepth / FMath::Max(OffRate, 0.2)
			+ FMath::DegreesToRadians(FMath::Abs(BendTurn)) * Radius + StepMargin;
		if (NeedMore(LookTo))
		{
			return Reading;
		}
		double Back = 0.0;
		bool bPastDepth = false;
		bool bTurnsBack = false;
		for (int32 Index = B1 + 1; Index < Count; ++Index)
		{
			const double Off = FMath::Abs(FVector::DotProduct(Samples[Index].Contact - Face1Sample.Contact, Face1Dir));
			if (Off > LandingDepth)
			{
				bPastDepth = true;
				break;
			}
			Reading.LookedPast = FMath::Max(Reading.LookedPast, Off);
			for (int32 From = Index - 1; From >= B1; --From)
			{
				if (From < Index - 1 && Samples[Index].Distance - Samples[From].Distance > Window)
				{
					break;
				}
				Back = FMath::Max(Back, -(Samples[Index].Turn - Samples[From].Turn) * Sign);
			}
			if (Back > HalfBend)
			{
				bTurnsBack = true;
				break;
			}
		}
		Reading.MostBack = Back;
		if (bTurnsBack)
		{
			// Up to ClimbStepOverMaxDepth the stride climbs over it; deeper is the dead band - blocked, no turn either way.
			if (Reading.LookedPast <= StepOverDepth)
			{
				Reading.VerdictCode = 3;
				Reading.Verdict = FString::Printf(TEXT("a step to climb over, not a corner: the ball turns %+.0f deg %.0f cm away, then back %.0f - %.0f cm deep (climbed over up to %.0f: ClimbStepOverMaxDepth)"),
					BendTurn, SurfaceDistance[B0], Back, Reading.LookedPast, StepOverDepth);
			}
			else
			{
				Reading.VerdictCode = 14;
				Reading.Verdict = FString::Printf(TEXT("blocked: a step too deep to climb over, too shallow to turn round - the ball turns %+.0f deg %.0f cm away, then back %.0f, %.0f cm deep (climbed over up to %.0f, a turn needs %.0f to land: the dead band)"),
					BendTurn, SurfaceDistance[B0], Back, Reading.LookedPast, StepOverDepth, LandingDepth);
			}
			return Reading;
		}

		Reading.BendStart = B0;
		Reading.BendEnd = B1;
		Reading.BendTurn = BendTurn;
		const int32 FirstPast = (B1 + 1 < Count && !IsSharpStep(B1 + 1, -Sign)) ? B1 + 1 : B1;
		Reading.Face2 = FirstPast;
		Reading.bFace2FromBall = true;
		for (int32 Index = FirstPast; Index < Count && Samples[Index].Distance - Samples[B1].Distance <= Window; ++Index)
		{
			if (Index > FirstPast && IsSharpStep(Index, -Sign))
			{
				break; // turning back: past here isn't face 2
			}
			if (RestsOnItsFace(Index))
			{
				Reading.Face2 = Index;
				Reading.bFace2FromBall = false;
				break;
			}
		}
		// A STEP, NOT A CORNER (2) - BACK TO THE BODY'S FACE: the new face has turned less than half the bend from the face the
		// BODY is on (the climb frame's), the bend's way - the second half of a step whose first half is behind the ball (the
		// body already on its bevel: the bend starts at the ball's first sample), or turned less than the min turn (a shallow
		// bevel the scan skipped). Measured in the ball's cut plane, signed as the ball's turns (+ concave).
		const FVector BodyNormal = FVector::VectorPlaneProject(ClimbDominantSurfaceNormalCache, PlaneUp).GetSafeNormal();
		if (!BodyNormal.IsZero())
		{
			const FClimbRollingBallSample& Face2Sample = Samples[Reading.Face2];
			const FVector Face2Dir = Reading.bFace2FromBall ? Face2Sample.BallNormal
				: FVector::VectorPlaneProject(Face2Sample.SurfaceNormal, PlaneUp).GetSafeNormal();
			const FVector BodyTangent = FVector::CrossProduct(BodyNormal, PlaneUp).GetSafeNormal() * Side; // the way the ball rolls
			const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(BodyNormal, Face2Dir), -1.0, 1.0)));
			const double Signed = (FVector::DotProduct(Face2Dir, BodyTangent) < 0.0) ? Angle : -Angle;
			Reading.TurnFromBody = Signed * Sign;
			if (Reading.TurnFromBody < HalfBend)
			{
				Reading.VerdictCode = 3;
				Reading.Verdict = FString::Printf(TEXT("a step, not a corner: the ball turns %+.0f deg %.0f cm away, but the new face is only %.0f deg (the bend's way) from the face you're on"),
					BendTurn, SurfaceDistance[B0], Reading.TurnFromBody);
				return Reading;
			}
		}

		// NO PROOF, NO CORNER: the ball stopped before it could follow the new face CornerLandingDepth off face 1 (or roll the
		// length that takes) - it can't tell a corner from a step.
		if (!bPastDepth && Row.GetLength() < LookTo - 1.0)
		{
			Reading.VerdictCode = 13;
			Reading.Verdict = FString::Printf(TEXT("can't tell a corner from a step: the ball %s %.0f cm off your face past the bend, short of CornerLandingDepth (%.0f)"),
				FClimbRollingBallRow::StopName(Row.Stop), Reading.LookedPast, LandingDepth);
			return Reading;
		}

		Reading.bCorner = true;
		Reading.Type = (Sign > 0.0) ? ERogueClimbCornerType::Inner : ERogueClimbCornerType::Outer;
		// The arms measure from face 1's sample (its contact + its distance to the corner line).
		Reading.StartDistance = SurfaceDistance[Reading.Face1];
		// Mid: where half the bend is turned (in a clean crease, the ball nestled in it).
		Reading.Mid = B1;
		for (int32 Index = B0 + 1; Index <= B1; ++Index)
		{
			if ((Samples[Index].Turn - Samples[B0].Turn) * Sign >= 0.5 * FMath::Abs(BendTurn))
			{
				Reading.Mid = Index;
				break;
			}
		}
		return Reading;
	}

	// No bend within reach - once the ball has rolled past the reach (along the surface: round a convex face the ball's
	// centre travels farther than its contacts) and a quarter turn more: a crease shows the step the ball runs into it, an edge
	// within a quarter turn of the ball round it. (A rounded bend that only starts at the reach shows as the body nears it.)
	{
		double CentreAtReach = -1.0;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (SurfaceDistance[Index] >= SearchTo)
			{
				CentreAtReach = Samples[Index].Distance;
				break;
			}
		}
		if (CentreAtReach < 0.0)
		{
			CentreAtReach = Row.GetLength() + (SearchTo - SurfaceDistance.Last());
		}
		if (NeedMore(CentreAtReach + UE_HALF_PI * Radius))
		{
			return Reading;
		}
	}
	if (Row.Stop != EClimbRollingBallStop::Length && Row.Stop != EClimbRollingBallStop::None && SurfaceDistance.Last() < SearchTo)
	{
		Reading.VerdictCode = 4;
		Reading.Verdict = FString::Printf(TEXT("the ball %s %.0f cm away, before any corner"), FClimbRollingBallRow::StopName(Row.Stop),
			SurfaceDistance.Last());
		return Reading;
	}
	Reading.VerdictCode = 10;
	Reading.Verdict = FString::Printf(TEXT("no corner within %.0f cm: the ball turns at most %.0f deg within any %.0f cm (a surface to climb)"),
		SearchTo, MostInWindow, Window);
	return Reading;
}

FClimbCornerProbeResult URogueCharacterMoverComponent::ProbeCorner(float Side, const FClimbRollingBallRow& Row,
	const FClimbBallCornerReading& Reading, bool bArmLimited) const
{
	const auto& CornerSettings = Profile().Corner;
	FClimbCornerProbeResult Result;

	const USceneComponent* Updated = GetUpdatedComponent();
	const UWorld* World = GetWorld();
	if (!Updated || !World)
	{
		return Result;
	}
	const TArray<FClimbRollingBallSample>& Samples = Row.Samples;
	if (!Reading.bCorner)
	{
		Result.VerdictCode = Reading.VerdictCode;
		Result.Verdict = Reading.Verdict;
		return Result;
	}
	if (!Samples.IsValidIndex(Reading.BendStart) || !Samples.IsValidIndex(Reading.BendEnd) || !Samples.IsValidIndex(Reading.Face1)
		|| !Samples.IsValidIndex(Reading.Face2) || !Samples.IsValidIndex(Reading.Mid))
	{
		Result.VerdictCode = 12;
		Result.Verdict = TEXT("no ball (the reading points past it)");
		return Result;
	}

#if ENABLE_DRAW_DEBUG
	const bool bDebug = RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn);
#endif

	float CapR = 0.0f;
	float CapHH = 0.0f;
	GetClimbCapsuleSize(CapR, CapHH);
	const float Standoff = GetClimbStandoff(); // the body off each face; CapR / CapHH = the climb capsule the poses must fit
	// The ball's centre rests a ball radius off the surface; the body rests the standoff off it - this much farther out.
	const double Gap = static_cast<double>(Standoff) - Row.GetRadius();
	const FVector Up = GetUpDirection();
	const FVector Center = Updated->GetComponentLocation();
	const ERogueClimbCornerType Type = Reading.Type;
	const bool bInner = (Type == ERogueClimbCornerType::Inner);
	// A sample's face: the touched surface's own normal (3D - it keeps the wall's lean), the ball's normal if there's none or
	// the reading found no sample resting on that face (ReadCornerFromBall: an edge sample may report the other face).
	auto FaceNormalOf = [](const FClimbRollingBallSample& Sample, bool bFromBall)
	{
		const FVector Normal = Sample.SurfaceNormal.GetSafeNormal();
		return (bFromBall || Normal.IsNearlyZero()) ? Sample.BallNormal : Normal;
	};

	// --- Stage 1: the two faces, from the ball ---
	// Face 1 = where the ball last rests on it before the bend, face 2 = where it first rests past it: both at the crease, at
	// the hand row's height, on the real surfaces either side of whatever fills the crease (clutter the ball bridged).
	const FClimbRollingBallSample& Face1Sample = Samples[Reading.Face1];
	const FClimbRollingBallSample& Face2Sample = Samples[Reading.Face2];
	const FVector N1 = FaceNormalOf(Face1Sample, Reading.bFace1FromBall);
	const FVector P1 = Face1Sample.Contact;
	const FVector N2 = FaceNormalOf(Face2Sample, Reading.bFace2FromBall);
	const FVector P2 = Face2Sample.Contact;
	FVector WallUp = (Up - Up.ProjectOnToNormal(N1)).GetSafeNormal();
	if (WallUp.IsNearlyZero()) { WallUp = Up; }
	const FVector SideDir = FVector::CrossProduct(N1, WallUp).GetSafeNormal() * Side; // the climb mode's "right" is the stick's +Y
#if ENABLE_DRAW_DEBUG
	if (bDebug)
	{
		// The ball's last rest on face 1 (white) and first on face 2 (yellow).
		DrawDebugPoint(World, P1 + N1 * 2.0f, 10.0f, FColor::White, false, -1.0f, 0);
		DrawDebugPoint(World, P2 + N2 * 2.0f, 10.0f, FColor::Yellow, false, -1.0f, 0);
	}
#endif

	// The new face must be one the body can climb at, facing back at us (inner) or out the way we were going (outer).
	const double FaceSide = FVector::DotProduct(N2, SideDir);
	if (!IsClimbableLean(N2) || (bInner ? FaceSide >= 0.0 : FaceSide <= 0.0))
	{
		// Which way it faces, and where the faces were read (samples; b0 / b1 = the bend; "ball" = the ball's own normal).
		const TCHAR* Facing = (FMath::Abs(FaceSide) < 0.01)
			? (FVector::DotProduct(N1, N2) > 0.0 ? TEXT("the same way as the old face") : TEXT("opposite the old face"))
			: (FaceSide < 0.0 ? TEXT("back at us") : TEXT("away"));
		Result.VerdictCode = 2;
		Result.Verdict = FString::Printf(TEXT("the new face can't be climbed (%s corner %.0f cm away; it faces %s, %.0f deg off the old face, lean %+.0f deg; faces read at samples %d%s / %d%s, bend %d..%d)"),
			bInner ? TEXT("inner") : TEXT("outer"), Reading.StartDistance, Facing,
			FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(N1, N2), -1.0, 1.0))),
			FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(FVector::DotProduct(N2, Up), -1.0, 1.0))),
			Reading.Face1, Reading.bFace1FromBall ? TEXT(" (ball)") : TEXT(""), Reading.Face2, Reading.bFace2FromBall ? TEXT(" (ball)") : TEXT(""),
			Reading.BendStart, Reading.BendEnd);
		return Result;
	}
	Result.Type = Type;
	Result.NewWallNormal = N2;
	Result.NewWallLocation = P2;
	Result.OldWallNormalAtCorner = N1;
	Result.OldWallLocationAtCorner = P1;
	Result.TurnDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(N1, N2), -1.0f, 1.0f)));

	// --- Stage 2: the corner frame ---
	// The corner is the exact intersection line of the two planes (no edge scan needed) - behind clutter or a rounding, the
	// crease the two faces make. Orient it upward and slide it to the character's height, so the turn happens where we are.
	// The min sits under the map's turn limit (GetCornerMinTurnDegrees): a crease the map won't march across is one the corner
	// can take - no band where neither does.
	const float MinTurnDegrees = GetCornerMinTurnDegrees();
	FVector LinePoint, LineDir;
	if (Result.TurnDegrees < MinTurnDegrees || Result.TurnDegrees > CornerSettings.CornerMaxTurnDegrees
		|| !FMath::IntersectPlanes2(LinePoint, LineDir, FPlane(P1, N1), FPlane(P2, N2)))
	{
#if ENABLE_DRAW_DEBUG
		if (bDebug)
		{
			DrawDebugString(World, P2, FString::Printf(TEXT("corner %.0f deg (out of range)"), Result.TurnDegrees), nullptr, FColor::Red, 0.0f);
		}
#endif
		Result.VerdictCode = 6;
		Result.Verdict = FString::Printf(TEXT("turn %.0f deg is outside %.0f..%.0f (CornerMin/MaxTurnDegrees)"), Result.TurnDegrees, MinTurnDegrees, CornerSettings.CornerMaxTurnDegrees);
		return Result;
	}
	if (FVector::DotProduct(LineDir, Up) < 0.0f)
	{
		LineDir = -LineDir;
	}
	const FVector Corner = LinePoint + LineDir * FVector::DotProduct(Center - LinePoint, LineDir);
	Result.CornerPoint = Corner;
	Result.CornerDirection = LineDir;

	// THE ARMS (not on a blocked stride's side): the corner must lie within its arm of the body, along the surface - the
	// ball's contacts out to its last rest on face 1, then on to the corner line. Inner: a capsule radius +
	// CornerInnerArmDistance, outer: CornerOuterArmDistance - so a curve doesn't stretch it.
	const FVector LineAtP1 = LinePoint + LineDir * FVector::DotProduct(P1 - LinePoint, LineDir);
	const double CornerDistance = Reading.StartDistance + FVector::Dist(P1, LineAtP1);
	if (bArmLimited)
	{
		const double Arm = bInner ? static_cast<double>(Standoff + CornerSettings.CornerInnerArmDistance) : static_cast<double>(CornerSettings.CornerOuterArmDistance);
		if (CornerDistance > Arm)
		{
#if ENABLE_DRAW_DEBUG
			if (bDebug)
			{
				DrawDebugString(World, P2, FString::Printf(TEXT("%s corner %.0f cm away (arm %.0f)"),
					bInner ? TEXT("inner") : TEXT("outer"), CornerDistance, Arm), nullptr, FColor::Silver, 0.0f);
			}
#endif
			Result.VerdictCode = 5;
			Result.Verdict = FString::Printf(TEXT("%s corner %.0f cm away along the surface, beyond its arm (%.0f)"), bInner ? TEXT("inner") : TEXT("outer"), CornerDistance, Arm);
			return Result;
		}
	}

	// Mid (strike 1): rounding the corner, facing into the bisector - the ball where half the bend is turned, pushed out to the
	// standoff and slid along the corner line to the body's place on it. Inner: the standoff off BOTH faces (nestled) ->
	// Gap / cos(theta/2) along the bisector; outer: orbiting the edge at the standoff. In a clean crease that's the corner frame's
	// own Mid; with clutter or a rounding, it's where the ball fit.
	// IN THE CORNER LINE'S FRAME: its up is the line (it lies across the bisector), so a leaning edge leans the body with it, as the
	// clip's holds already do (the corner frame, SetupCornerTurnContactFrame) - not gravity's up flattened there, which crossed the
	// edge by its lean; and the slide from the ball's hand-row height runs along the line, not gravity's, which moved Mid off a
	// leaning edge. On an upright edge the line is gravity's up: as before.
	const FVector Bisector = (N1 + N2).GetSafeNormal();
	const float HalfCos = FMath::Cos(FMath::DegreesToRadians(Result.TurnDegrees * 0.5f));
	const double MidPush = bInner ? Gap / FMath::Max(static_cast<double>(HalfCos), 0.1) : Gap;
	const FQuat MidQuat = CornerFacingQuat(LineDir, Bisector);
	FVector MidLoc = CornerPoseAtHeight(LineDir, Center, Samples[Reading.Mid].Center + Bisector * MidPush, Bisector);

	// --- Stage 3: Mid fits the REAL climb capsule (the turn's move is unswept: a pose left overlapping hands the
	// climb a capsule inside the wall), pushed out along the bisector by up to 10 cm where something pokes in (the ball only
	// felt the hand row's height). The new face's End - its room, fit and hand purchase - is the turn's to find as it reaches
	// the corner (FindCornerTurnEnd): until then the turn can't go past the corner rest.
	const bool bMidFits = FitClimbCapsulePushedOut(MidLoc, MidQuat, Bisector);
	Result.MidTransform = FTransform(MidQuat, MidLoc);
	Result.bAvailable = bMidFits;
	if (bMidFits)
	{
		Result.VerdictCode = 1;
		Result.Verdict = FString::Printf(TEXT("available (the new face's end pose is found at the corner; past the bend it turns back at most %.0f deg within a body window, followed %.0f cm off your face; the new face is %.0f deg from yours)"),
			Reading.MostBack, Reading.LookedPast, Reading.TurnFromBody);
	}
	else
	{
		Result.VerdictCode = 7;
		Result.Verdict = TEXT("the middle pose doesn't fit the climb capsule (even pushed out 10 cm along the bisector)");
	}

#if ENABLE_DRAW_DEBUG
	if (bDebug)
	{
		// Corner line (white), the Mid ghost (green = the turn's offered, red = it doesn't fit) facing into the bisector, and a
		// type/angle label above the corner.
		DrawDebugLine(World, Corner - LineDir * 100.0f, Corner + LineDir * 100.0f, FColor::White, false, -1.0f, 0, 2.0f);
		const FColor MidColor = bMidFits ? FColor::Green : FColor::Red;
		DrawDebugCapsule(World, MidLoc, CapHH, CapR, MidQuat, MidColor, false, -1.0f, 0, 1.0f);
		DrawDebugDirectionalArrow(World, MidLoc, MidLoc - Bisector * 40.0f, 8.0f, MidColor, false, -1.0f, 0, 1.5f);
		const FString Label = FString::Printf(TEXT("%s %s %.0f deg"), Side > 0.0f ? TEXT("R") : TEXT("L"),
			bInner ? TEXT("INNER") : TEXT("OUTER"), Result.TurnDegrees);
		DrawDebugString(World, Corner + LineDir * 110.0f, Label, nullptr, MidColor, 0.0f);
	}
#endif

	return Result;
}

bool URogueCharacterMoverComponent::FindCornerTurnEnd(FTransform& OutEnd, uint8& OutCode, FString& OutVerdict) const
{
	const FRogueCornerTurnState& State = CornerTurn;
	const UWorld* World = GetWorld();
	const FVector N1 = State.OldFaceNormalAtCorner.GetSafeNormal();
	const FVector N2 = State.NewWallNormal.GetSafeNormal();
	const FVector LineDir = State.CornerDirection.GetSafeNormal();
	if (!World || N1.IsNearlyZero() || N2.IsNearlyZero() || LineDir.IsNearlyZero())
	{
		OutCode = 12;
		OutVerdict = TEXT("no corner to find the end pose from");
		return false;
	}
#if ENABLE_DRAW_DEBUG
	const bool bDebug = RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn);
#endif
	const bool bInner = (State.Type == ERogueClimbCornerType::Inner);
	// Built in the turn's own up, the corner line (as Mid is), not gravity's: on a leaning edge the ball rolls straight away from it
	// on the new face and End stands along it, level with Mid; a mover that rolled the climber at the corner rest rolled the line
	// with it, and the second half goes on round it in its frame - the ball's row, the End's facing and its height along the line.
	// Where that puts the climber is the climb's to judge as it takes over: onto a face gravity calls ground, it lies there and the
	// next input gets up (RefreshGetUpGround). On an upright static corner it's gravity's up, as before.
	const FVector Up = State.TurnUp.IsNearlyZero() ? GetUpDirection() : State.TurnUp.GetSafeNormal();
	const FClimbRollingBallSettings BallSettings = MakeClimbBallSettings();
	// The ball's centre rests a ball radius off the surface; the body rests the standoff off it - this much farther out.
	const double Gap = static_cast<double>(GetClimbStandoff()) - BallSettings.Radius;
	const double EndOffset = bInner ? Profile().Corner.CornerInnerEndOffset : Profile().Corner.CornerOuterEndOffset;

	// Along the new face, away from the corner line: the way the climber goes on round it, to the turn's side - the way the ball
	// rolls on the new face (FClimbRollingBallRow: its normal x up, times the side). On a real corner that's in front of the old
	// face for an inner corner (+N1) and round behind it for an outer one (-N1), but not read from N1: on a crease a moving skin
	// has flattened since the turn began, the new face's away direction lies along the old face and that sign flips.
	FVector Away2 = FVector::CrossProduct(LineDir, N2).GetSafeNormal();
	const double SideDot = FVector::DotProduct(Away2, FVector::CrossProduct(N2, Up) * State.Side);
	if (FMath::Abs(SideDot) > UE_KINDA_SMALL_NUMBER ? SideDot < 0.0 : FVector::DotProduct(Away2, bInner ? N1 : -N1) < 0.0)
	{
		Away2 = -Away2;
	}

	// A fresh ball on the new face from the probe's first rest on it, rolled the same way round (the climber's side stays the
	// climber's side round the corner) - to the end offset, with a radius and a step to spare.
	const FCollisionShape Ball = FCollisionShape::MakeSphere(static_cast<float>(BallSettings.Radius));
	auto SweepBall = [this, World, &Ball](const FVector& Start, const FVector& End, FClimbRollingBallHit& OutHit)
	{
		return SweepClimbBall(*World, Ball, ClimbQueryParams, Start, End, OutHit);
	};
	FClimbRollingBallRow Row;
	if (!Row.Begin(State.NewWallLocation, N2, Up, State.Side, BallSettings, SweepBall))
	{
		OutCode = 11;
		OutVerdict = TEXT("no room on the new face: the ball can't be dropped onto it");
		return false;
	}
	const double StartAlong = FVector::DotProduct(Row.Samples[0].Center - State.CornerPoint, Away2);
	Row.Extend(FMath::Max(EndOffset - StartAlong, 0.0) + BallSettings.Radius + FMath::Max(static_cast<double>(Profile().RollingBall.ClimbBallStep), 1.0), SweepBall);
	const TArray<FClimbRollingBallSample>& Samples = Row.Samples;
#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRollingBall))
	{
		for (int32 Index = 1; Index < Samples.Num(); ++Index)
		{
			DrawDebugLine(World, Samples[Index - 1].Center, Samples[Index].Center, FColor(0, 220, 255), false, 1.0f, 0, 1.0f);
		}
	}
#endif

	// Where the ball is the end offset from the corner line - interpolated between its rests, so on a curved new face the
	// pose stays on the real surface. The face is followed only while the ball hasn't turned off it by more than half the
	// corner: a face that ends sooner (a thin wall's end, a doorway's jamb) has no room for the turn.
	const double TurnOffLimit = 0.5 * State.TurnDegrees;
	int32 EndIndex = INDEX_NONE;
	double EndAlpha = 1.0;
	double Reached = StartAlong;
	bool bTurnedOff = false;
	for (int32 Index = 0; Index < Samples.Num(); ++Index)
	{
		if (FMath::Abs(Samples[Index].Turn) > TurnOffLimit)
		{
			bTurnedOff = true;
			break;
		}
		const double Along = FVector::DotProduct(Samples[Index].Center - State.CornerPoint, Away2);
		if (Along >= EndOffset)
		{
			EndIndex = Index;
			if (Index > 0)
			{
				const double Before = FVector::DotProduct(Samples[Index - 1].Center - State.CornerPoint, Away2);
				EndAlpha = (Along - Before > UE_KINDA_SMALL_NUMBER) ? FMath::Clamp((EndOffset - Before) / (Along - Before), 0.0, 1.0) : 1.0;
			}
			break;
		}
		Reached = FMath::Max(Reached, Along);
	}
	if (EndIndex == INDEX_NONE)
	{
		OutCode = 11;
		OutVerdict = FString::Printf(TEXT("the new face ends %.0f cm past the corner line, short of the end pose (%.0f) - the ball %s"),
			Reached, EndOffset, bTurnedOff ? TEXT("turns off it") : FClimbRollingBallRow::StopName(Row.Stop));
		return false;
	}
	// A sample's face normal - unless its contact sits on an edge and the sweep reported the other face (more than half the
	// corner off the ball's own normal, as ReadCornerFromBall tests): then the ball's normal.
	const double RestCos = FMath::Cos(FMath::DegreesToRadians(FMath::Max(TurnOffLimit, 1.0)));
	auto FaceNormalOf = [&Up, RestCos](const FClimbRollingBallSample& Sample)
	{
		const FVector Normal = Sample.SurfaceNormal.GetSafeNormal();
		const FVector Reported = FVector::VectorPlaneProject(Normal, Up).GetSafeNormal();
		return (Reported.IsZero() || FVector::DotProduct(Reported, Sample.BallNormal) <= RestCos) ? Sample.BallNormal : Normal;
	};
	const FClimbRollingBallSample& EndA = Samples[FMath::Max(EndIndex - 1, 0)];
	const FClimbRollingBallSample& EndB = Samples[EndIndex];
	FVector EndNormal = FMath::Lerp(FaceNormalOf(EndA), FaceNormalOf(EndB), EndAlpha).GetSafeNormal();
	if (EndNormal.IsNearlyZero())
	{
		EndNormal = N2;
	}
	const FVector EndContact = FMath::Lerp(EndA.Contact, EndB.Contact, EndAlpha);
	const FQuat EndQuat = CornerFacingQuat(Up, EndNormal);
	// Pushed out to the standoff along the new face's normal there, at Mid's height (the turn happens where we are).
	FVector EndLoc = CornerPoseAtHeight(Up, State.StrikeTarget[0].GetLocation(), FMath::Lerp(EndA.Center, EndB.Center, EndAlpha) + EndNormal * Gap, EndNormal);

	// The End fits the REAL climb capsule (pushed out up to 10 cm along the new face's normal), and the new face has hand
	// purchase there: the surface map's HAND ROW probe (the grab's own test) built from the End against the new face, at the
	// MOVE threshold - so the climb holds the face at hand-off and the turn never strands you in a cling.
	const bool bEndFits = FitClimbCapsulePushedOut(EndLoc, EndQuat, EndNormal);
	FClimbSurfaceMap EndMap;
	BuildClimbSurfaceMap(EndMap, EndLoc, EndNormal, EndContact, /*bHandRowOnly*/ true);
	const int32 HandHolds = EndMap.CountHandRowCells(Profile().Detection.ClimbHandWindowHalfWidth);
	const int32 HoldsNeeded = FMath::Max(Profile().Detection.ClimbHandRowMinCellsToMove, Profile().Detection.ClimbHandRowMinCells);
	const bool bHandPurchase = HandHolds >= HoldsNeeded;
	OutEnd = FTransform(EndQuat, EndLoc);

#if ENABLE_DRAW_DEBUG
	if (bDebug)
	{
		// The End ghost for a second (green = the turn goes on, orange = it fits but the new face lacks hand purchase, red = it
		// doesn't fit) and the new face's hand row from it (green = a hold, red = none).
		float CapR = 0.0f;
		float CapHH = 0.0f;
		GetClimbCapsuleSize(CapR, CapHH);
		const FColor EndColor = (bEndFits && bHandPurchase) ? FColor::Green : (bEndFits ? FColor::Orange : FColor::Red);
		DrawDebugCapsule(World, EndLoc, CapHH, CapR, EndQuat, EndColor, false, 1.0f, 0, 1.0f);
		DrawDebugDirectionalArrow(World, EndLoc, EndLoc - EndNormal * 40.0f, 8.0f, EndColor, false, 1.0f, 0, 1.5f);
		if (EndMap.HandRow != INDEX_NONE)
		{
			for (int32 Column = 0; Column < EndMap.Columns; ++Column)
			{
				if (FMath::Abs(EndMap.CellUV(Column, EndMap.HandRow).X) > Profile().Detection.ClimbHandWindowHalfWidth)
				{
					continue;
				}
				const FClimbSurfaceMapCell& HandCell = EndMap.Cell(Column, EndMap.HandRow);
				const bool bHold = HandCell.bValid && HandCell.bTouchable;
				const FVector Spot = HandCell.bValid ? HandCell.Point : EndMap.PlanePoint(EndMap.CellUV(Column, EndMap.HandRow));
				DrawDebugPoint(World, Spot, 8.0f, bHold ? FColor::Green : FColor::Red, false, 1.0f, 0);
			}
		}
	}
#endif

	if (!bEndFits)
	{
		OutCode = 8;
		OutVerdict = FString::Printf(TEXT("the end pose doesn't fit the climb capsule (even pushed out 10 cm along the new face's normal; %.0f cm off the start face's plane)"),
			FVector::DotProduct(EndLoc - State.CornerPoint, N1));
		return false;
	}
	if (!bHandPurchase)
	{
		OutCode = 9;
		OutVerdict = FString::Printf(TEXT("the new face has %d hand hold(s) at the end pose (needs %d)"), HandHolds, HoldsNeeded);
		return false;
	}
	OutCode = 1;
	OutVerdict = TEXT("the new face takes the turn");
	return true;
}

float URogueCharacterMoverComponent::GetCornerMinTurnDegrees() const
{
	const auto& CornerSettings = Profile().Corner;
	// Under the map's turn limit by a margin: the probe reads a crease a few degrees lower than the map's step does (it measures
	// a little farther from it on both faces), so a crease just over the limit must still read as a corner.
	return FMath::Max(0.0f, FMath::Min(CornerSettings.CornerMinTurnDegrees, Profile().SurfaceMap.ClimbSurfaceMapMaxTurnPerCell - CornerSettings.CornerTurnMapMargin));
}

UAnimSequence* URogueCharacterMoverComponent::GetCornerTurnAnimationFor(ERogueClimbCornerType Type, bool bRight) const
{
	const auto& CornerTurnSettings = Profile().CornerTurn;
	switch (Type)
	{
	case ERogueClimbCornerType::Inner: return bRight ? CornerTurnSettings.CornerInnerRightAnimation : CornerTurnSettings.CornerInnerLeftAnimation;
	case ERogueClimbCornerType::Outer: return bRight ? CornerTurnSettings.CornerOuterRightAnimation : CornerTurnSettings.CornerOuterLeftAnimation;
	default:                           return nullptr;
	}
}

bool URogueCharacterMoverComponent::CanBeginCornerTurn(bool bRight) const
{
	// Upright enough (IsClimbUpUpright): the probe reads the corner for an upright climber; the first strike rolls the body from
	// there onto the corner line (Mid and End stand along it).
	const FClimbCornerProbeResult& Corner = bRight ? RightCorner : LeftCorner;
	return Corner.bAvailable && IsClimbUpUpright() && GetCornerTurnAnimationFor(Corner.Type, bRight) && CacheOwnerCharacter
		&& CacheOwnerCharacter->GetMesh();
}

bool URogueCharacterMoverComponent::BeginCornerTurn(bool bRight)
{
	const auto& CornerTurnSettings = Profile().CornerTurn;
	const FClimbCornerProbeResult Corner = bRight ? RightCorner : LeftCorner;
	UAnimSequence* Animation = GetCornerTurnAnimationFor(Corner.Type, bRight);
	const USceneComponent* Updated = GetUpdatedComponent();
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	if (!Corner.bAvailable || !Animation || !Updated || !Mesh)
	{
		return false;
	}

	CornerTurn = FRogueCornerTurnState();
	CornerTurn.Animation = Animation;
	CornerTurn.Type = Corner.Type;
	CornerTurn.Side = bRight ? 1.0f : -1.0f;
	CornerTurn.MeshRelative = Mesh->GetRelativeTransform();
	// (The hang state needs no latch here: RefreshFootProbes freezes it - and the foot flags - for the whole turn.)

	// Rests: clip start (= the climb idle), the authored 4-limb corner rest (named notify), clip end (= climb on the new face).
	const double Length = Animation->GetPlayLength();
	double RestTime = Length * 0.5;
	bool bFoundRest = false;
	for (const FAnimNotifyEvent& Notify : Animation->Notifies)
	{
		if (Notify.NotifyName == CornerTurnSettings.CornerTurnRestNotifyName)
		{
			RestTime = Notify.GetTriggerTime();
			bFoundRest = true;
			break;
		}
	}
	if (!bFoundRest)
	{
		UE_LOG(LogTemp, Warning, TEXT("Corner turn: '%s' has no '%s' notify - using mid-clip as the corner rest."), *GetNameSafe(Animation), *CornerTurnSettings.CornerTurnRestNotifyName.ToString());
	}
	RestTime = FMath::Clamp(RestTime, UE_KINDA_SMALL_NUMBER, Length - UE_KINDA_SMALL_NUMBER);

	CornerTurn.RestTimes[0] = 0.0;
	CornerTurn.RestTimes[1] = RestTime;
	CornerTurn.RestTimes[2] = Length;
	CornerTurn.CommitTimes[0] = FMath::Lerp(CornerTurn.RestTimes[0], CornerTurn.RestTimes[1], static_cast<double>(CornerTurnSettings.CornerTurnStrike1CommitFraction));
	CornerTurn.CommitTimes[1] = FMath::Lerp(CornerTurn.RestTimes[1], CornerTurn.RestTimes[2], static_cast<double>(CornerTurnSettings.CornerTurnStrike2CommitFraction));

	CornerTurn.OldWallNormal = ClimbDominantSurfaceNormalCache;
	CornerTurn.OldWallLocation = ClimbDominantSurfaceLocationCache;
	CornerTurn.NewWallNormal = Corner.NewWallNormal;
	CornerTurn.NewWallLocation = Corner.NewWallLocation;
	CornerTurn.CornerPoint = Corner.CornerPoint;
	CornerTurn.CornerDirection = Corner.CornerDirection;
	CornerTurn.OldFaceNormalAtCorner = Corner.OldWallNormalAtCorner;
	CornerTurn.TurnDegrees = Corner.TurnDegrees;
	// The turn's own up: the corner line (pointing up), the up the probe built Mid in - carried with the crease from here.
	CornerTurn.TurnUp = Corner.CornerDirection.IsNearlyZero() ? GetUpDirection() : Corner.CornerDirection.GetSafeNormal();

	// Per-strike warp, fixed for the whole turn: strike 1 = here -> Mid, strike 2 = Mid -> End. Cache where the UNWARPED
	// clip would end each strike (and how far it rotates) - the warp maps that onto the target. Strike 2's End isn't known
	// yet: it's found as the turn reaches the corner (AdvanceCornerTurn -> FindCornerTurnEnd); Mid holds its place till then.
	CornerTurn.StrikeStart[0] = FTransform(Updated->GetComponentQuat(), Updated->GetComponentLocation());
	CornerTurn.StrikeTarget[0] = Corner.MidTransform;
	CornerTurn.StrikeStart[1] = Corner.MidTransform;
	CornerTurn.StrikeTarget[1] = Corner.MidTransform;
	CornerTurn.bEndReady = false;
	CornerTurn.EndVerdictCode = 0;
	for (int32 Strike = 0; Strike < 2; ++Strike)
	{
		CornerTurn.StrikeClipEnd[Strike] = ComputeCornerClipCapsule(Strike, CornerTurn.RestTimes[Strike + 1]);
		CornerTurn.StrikeClipAngle[Strike] = CornerTurn.StrikeStart[Strike].GetRotation().AngularDistance(CornerTurn.StrikeClipEnd[Strike].GetRotation());
	}

	// The pins: predicted from the clip's baked holds where it has them (mapped from the clip's own corner onto the real one).
	SetupCornerTurnContactFrame(Corner);
	// A new turn can start in swing on a limb the braced climb had fully planted.
	BeginStanceBlend(Profile().LimbIK.LimbIKFollowSpeed);

	// On a moving skin, the skin points the turn's spots ride (RogueCharacterMoverComponent_TraversalRide.cpp).
	AnchorCornerTurn();

	return true;
}

void URogueCharacterMoverComponent::SetupCornerTurnContactFrame(const FClimbCornerProbeResult& Corner)
{
	FRogueCornerTurnState& State = CornerTurn;
	State.bContactFrameValid = false;
	for (FRogueCornerTurnState::FPredictedHold& Hold : State.Predicted)
	{
		Hold = FRogueCornerTurnState::FPredictedHold();
	}
	const UAnimSequence* Clip = State.Animation;
	if (!Clip)
	{
		return;
	}

	// Only a clip with baked holds predicts; the rest keep the reactive pins.
	bool bAnyHolds = false;
	for (const FName Stance : { Profile().LimbSetup.LeftFootStanceCurveName, Profile().LimbSetup.RightFootStanceCurveName, Profile().LimbSetup.LeftHandStanceCurveName, Profile().LimbSetup.RightHandStanceCurveName })
	{
		const FRogueClimbLimbContact* Contact = GetLimbContact(Clip, Stance);
		bAnyHolds |= Contact && Contact->Plants.Num() > 0;
	}
	if (!bAnyHolds)
	{
		return;
	}
	// The baker samples with the root as the clip plays it: root-locked, its holds are root-relative - what the runtime
	// places on the capsule. Without the lock they'd carry the root's travel and land off by it.
	if (!Clip->bForceRootLock)
	{
		UE_LOG(LogTemp, Warning, TEXT("[CornerTurn] '%s' has baked holds but Force Root Lock is off - its holds include the root's travel; using the reactive pins. Turn Force Root Lock on (the corner turn needs it anyway) and re-apply the contact baker."),
			*GetNameSafe(Clip));
		return;
	}

	const float Standoff = GetClimbStandoff(); // the climb holds the body this far off its wall, so the clip's walls are this far ahead
	const FVector Up = GetUpDirection();
	const bool bInner = State.Type == ERogueClimbCornerType::Inner;

	// A face's in-face direction away from the line: inner, each face runs out IN FRONT of the other (+its normal); outer,
	// round BEHIND it.
	auto AwayFrom = [bInner](const FVector& Dir, const FVector& Normal, const FVector& OtherNormal)
	{
		FVector Away = FVector::CrossProduct(Dir, Normal).GetSafeNormal();
		const FVector Extent = bInner ? OtherNormal : -OtherNormal;
		if (FVector::DotProduct(Away, Extent) < 0.0)
		{
			Away = -Away;
		}
		return Away;
	};

	// --- THE CLIP'S CORNER: played from the live start (the unwarped clip), the walls its start and end poses face - the climb
	// faces into the wall (the capsule's forward = -normal) a capsule radius off it - and where they meet. Built from the clip
	// itself, so a clip authored at 85 deg, or a start pose not square to its wall, still maps exactly.
	const FTransform ClipStart = ComputeCornerClipCapsule(0, State.RestTimes[0]);
	const FTransform ClipMid = ComputeCornerClipCapsule(0, State.RestTimes[1]);
	const FTransform ClipEnd = ComputeCornerClipCapsule(0, State.RestTimes[2]);
	const FVector ClipN0 = -ClipStart.GetRotation().GetForwardVector();
	const FVector ClipN1 = -ClipEnd.GetRotation().GetForwardVector();
	const FVector ClipP0 = ClipStart.GetLocation() - ClipN0 * Standoff;
	const FVector ClipP1 = ClipEnd.GetLocation() - ClipN1 * Standoff;
	const float ClipTurn = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(ClipN0, ClipN1), -1.0, 1.0))));
	FVector ClipLinePoint;
	FVector ClipLineDir;
	if (ClipTurn < 20.0f || ClipTurn > 160.0f
		|| !FMath::IntersectPlanes2(ClipLinePoint, ClipLineDir, FPlane(ClipP0, ClipN0), FPlane(ClipP1, ClipN1)))
	{
		UE_LOG(LogTemp, Warning, TEXT("[CornerTurn] '%s': its start and end poses turn %.0f deg - no corner to map holds from; using the reactive pins."),
			*GetNameSafe(Clip), ClipTurn);
		return;
	}
	ClipLineDir = ClipLineDir.GetSafeNormal();
	if (FVector::DotProduct(ClipLineDir, Up) < 0.0)
	{
		ClipLineDir = -ClipLineDir;
	}
	FRogueCornerTurnState::FCornerFrame& ClipFrame = State.ClipFrame;
	ClipFrame.Dir = ClipLineDir;
	ClipFrame.Point = ClipLinePoint + ClipLineDir * FVector::DotProduct(ClipMid.GetLocation() - ClipLinePoint, ClipLineDir);
	ClipFrame.Normal[0] = ClipN0;
	ClipFrame.Normal[1] = ClipN1;
	ClipFrame.Away[0] = AwayFrom(ClipLineDir, ClipN0, ClipN1);
	ClipFrame.Away[1] = AwayFrom(ClipLineDir, ClipN1, ClipN0);

	// --- THE LIVE CORNER: the probe's crease - face 1 where the hand row ends, face 2 at the ray's hit - its point at the
	// middle pose's height (the middle pose sits on the crease's bisector there).
	const FVector LiveDir = Corner.CornerDirection.GetSafeNormal();
	const FVector LiveN0 = (!Corner.OldWallNormalAtCorner.IsNearlyZero() ? Corner.OldWallNormalAtCorner : State.OldWallNormal).GetSafeNormal();
	const FVector LiveN1 = Corner.NewWallNormal.GetSafeNormal();
	if (LiveDir.IsZero() || LiveN0.IsZero() || LiveN1.IsZero())
	{
		return;
	}
	FRogueCornerTurnState::FCornerFrame& LiveFrame = State.LiveFrame;
	LiveFrame.Dir = LiveDir;
	LiveFrame.Point = Corner.CornerPoint + LiveDir * FVector::DotProduct(Corner.MidTransform.GetLocation() - Corner.CornerPoint, LiveDir);
	LiveFrame.Normal[0] = LiveN0;
	LiveFrame.Normal[1] = LiveN1;
	LiveFrame.Away[0] = AwayFrom(LiveDir, LiveN0, LiveN1);
	LiveFrame.Away[1] = AwayFrom(LiveDir, LiveN1, LiveN0);
	State.bContactFrameValid = true;

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn) && GetWorld())
	{
		// The two corners for 3 s: ORANGE = the clip's own (played from here), WHITE = the real crease; each face's away direction.
		const float LiveTurn = static_cast<float>(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(LiveN0, LiveN1), -1.0, 1.0))));
		UE_LOG(LogTemp, Log, TEXT("[CornerTurn] predicted holds: the clip's corner turns %.0f deg, the real one %.0f deg"), ClipTurn, LiveTurn);
		auto CornerReport = [](const FRogueCornerTurnState::FCornerFrame& Frame, const FVector& Capsule)
		{
			const FVector Rel = Capsule - Frame.Point;
			return FString::Printf(TEXT("off face1 %+.0f / face2 %+.0f, along face1 %+.0f / face2 %+.0f"),
				FVector::DotProduct(Rel, Frame.Normal[0]), FVector::DotProduct(Rel, Frame.Normal[1]),
				FVector::DotProduct(Rel, Frame.Away[0]), FVector::DotProduct(Rel, Frame.Away[1]));
		};
		UE_LOG(LogTemp, Log, TEXT("[CornerTurn]   clip corner: start capsule %s | middle %s | end %s"),
			*CornerReport(ClipFrame, ClipStart.GetLocation()), *CornerReport(ClipFrame, ClipMid.GetLocation()), *CornerReport(ClipFrame, ClipEnd.GetLocation()));
		UE_LOG(LogTemp, Log, TEXT("[CornerTurn]   real corner: start capsule %s | middle target %s | end target found at the corner"),
			*CornerReport(LiveFrame, State.StrikeStart[0].GetLocation()), *CornerReport(LiveFrame, Corner.MidTransform.GetLocation()));
		for (const FRogueCornerTurnState::FCornerFrame* Frame : { &ClipFrame, &LiveFrame })
		{
			const FColor Color = (Frame == &ClipFrame) ? FColor::Orange : FColor::White;
			DrawDebugLine(GetWorld(), Frame->Point - Frame->Dir * 100.0f, Frame->Point + Frame->Dir * 100.0f, Color, false, 3.0f, 0, 1.5f);
			for (int32 Face = 0; Face < 2; ++Face)
			{
				DrawDebugDirectionalArrow(GetWorld(), Frame->Point, Frame->Point + Frame->Away[Face] * 40.0f, 6.0f, Color, false, 3.0f, 0, 1.0f);
			}
		}
	}
#endif
}

FTransform URogueCharacterMoverComponent::ComputeCornerClipCapsule(int32 Strike, double Time) const
{
	const FRogueCornerTurnState& State = CornerTurn;
	if (!State.Animation)
	{
		return State.StrikeStart[Strike];
	}

	// Root motion is a MESH-space delta (relative to the root at the strike start): with the root locked, the mesh moves by
	// it - MeshWorld(t) = Delta * MeshWorld(start) - and MeshWorld = MeshRelative * Capsule. Solving for the capsule:
	//   Capsule(t) = MeshRelative^-1 * Delta * MeshRelative * Capsule(start)
	// (conjugating by MeshRelative handles the mesh's -90deg yaw and its pivot below the capsule centre).
	const FTransform Delta = State.Animation->ExtractRootMotionFromRange(State.RestTimes[Strike], Time, FAnimExtractContext());
	return State.MeshRelative.Inverse() * Delta * State.MeshRelative * State.StrikeStart[Strike];
}

FTransform URogueCharacterMoverComponent::EvaluateCornerTurnStrike(int32 Strike, double Time) const
{
	const FRogueCornerTurnState& State = CornerTurn;
	const FTransform& Start = State.StrikeStart[Strike];
	const FTransform& Target = State.StrikeTarget[Strike];
	const FTransform& ClipEnd = State.StrikeClipEnd[Strike];
	const FTransform Clip = ComputeCornerClipCapsule(Strike, Time);

	const double StrikeStartTime = State.RestTimes[Strike];
	const double Span = State.RestTimes[Strike + 1] - StrikeStartTime;
	const double TimeAlpha = (Span > UE_KINDA_SMALL_NUMBER) ? FMath::Clamp((Time - StrikeStartTime) / Span, 0.0, 1.0) : 1.0;

	// Translation - SkewWarp's idea as a pure function of time: a rank-one linear map that takes the clip's total strike
	// translation onto the target's. Each instant is corrected in proportion to its progress ALONG the clip's own motion,
	// so the correction rides the clip (none while the body is still during a reach) and lands exactly on the target.
	const FVector StartLocation = Start.GetLocation();
	const FVector ClipDelta = Clip.GetLocation() - StartLocation;
	const FVector ClipTotal = ClipEnd.GetLocation() - StartLocation;
	const FVector TargetTotal = Target.GetLocation() - StartLocation;
	const double ClipTotalSq = ClipTotal.SizeSquared();
	const double Alpha = (ClipTotalSq > 1.0) ? FVector::DotProduct(ClipDelta, ClipTotal) / ClipTotalSq : TimeAlpha;
	const FVector Location = StartLocation + ClipDelta + (TargetTotal - ClipTotal) * Alpha;

	// Rotation - the clip's own turn, plus the residual (target vs the unwarped clip end) blended in by rotational progress.
	const FQuat Correction = Target.GetRotation() * ClipEnd.GetRotation().Inverse();
	const double Beta = (State.StrikeClipAngle[Strike] > 0.01f)
		? FMath::Clamp(Start.GetRotation().AngularDistance(Clip.GetRotation()) / State.StrikeClipAngle[Strike], 0.0, 1.0)
		: TimeAlpha;
	const FQuat Rotation = FQuat::Slerp(FQuat::Identity, Correction, Beta) * Clip.GetRotation();

	return FTransform(Rotation.GetNormalized(), Location);
}

ERogueCornerTurnStep URogueCharacterMoverComponent::AdvanceCornerTurn(float StickY, float DeltaSeconds, FTransform& OutCapsuleTarget)
{
	const auto& CornerTurnSettings = Profile().CornerTurn;
	FRogueCornerTurnState& State = CornerTurn;
	const USceneComponent* Updated = GetUpdatedComponent();
	if (!State.Animation || !Updated)
	{
		if (Updated)
		{
			OutCapsuleTarget = FTransform(Updated->GetComponentQuat(), Updated->GetComponentLocation());
		}
		return ERogueCornerTurnStep::FinishedOnOldFace;
	}

	constexpr double RestTolerance = 1e-4;
	const double Rest0 = State.RestTimes[0];
	const double Rest1 = State.RestTimes[1];
	const double Rest2 = State.RestTimes[2];

	// + = forward through the turn. "Right" stays right relative to the character all the way round, so holding the same
	// stick direction that entered the corner keeps going.
	// Resume at R1 for one full tick before accepting continuation or reversal.
	const float Push = ForcedHang.bReturningToCorner ? 0.f : StickY * State.Side;
	ForcedHang.bReturningToCorner = false;
	const bool bDriving = FMath::Abs(Push) > CornerTurnSettings.CornerTurnInputDeadzone && (Push > 0.0f || CornerTurnSettings.bCornerTurnAllowReverse);

	double Time = State.Playhead;
	if (bDriving)
	{
		// The stick drives the playhead (partial push = slower, like the climb playrate). Body and pose both follow it.
		Time += Push * CornerTurnSettings.CornerTurnPlayRate * DeltaSeconds;
	}
	else if (FMath::Abs(Time - Rest1) > RestTolerance && Time > Rest0 && Time < Rest2)
	{
		// Released mid-strike: settle to the nearest rest, forward or back depending on the strike's commit point.
		const bool bFirstStrike = Time < Rest1;
		const bool bCommitted = State.CommittedRest() == (bFirstStrike ? RogueCornerRide::Crease : RogueCornerRide::NewFace);
		const double Step = CornerTurnSettings.CornerTurnSettlePlayRate * DeltaSeconds;
		Time = bCommitted
			? FMath::Min(Time + Step, bFirstStrike ? Rest1 : Rest2)
			: FMath::Max(Time - Step, bFirstStrike ? Rest0 : Rest1);
	}
	Time = FMath::Clamp(Time, Rest0, Rest2);

	// STRIKE 2 NEEDS ITS END, found as the turn passes the corner rest (FindCornerTurnEnd): the turn was offered on the corner
	// and its Mid alone. Until the new face takes it - room for the end pose, its fit, hand purchase - the turn holds at the
	// corner rest; pulling back returns to the old face, pushing on looks again every tick.
	bool bEndBlocked = false;
	if (Time > Rest1 + RestTolerance && !State.bEndReady)
	{
		FTransform End;
		uint8 Code = 0;
		FString Verdict;
		if (FindCornerTurnEnd(End, Code, Verdict))
		{
			State.StrikeTarget[1] = End;
			State.bEndReady = true;
			AnchorCornerTurnEnd(); // End rides the skin under it from here
		}
		else
		{
			Time = Rest1;
			bEndBlocked = true;
		}
		if (Code != State.EndVerdictCode && RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn))
		{
			UE_LOG(LogTemp, Log, TEXT("[CornerTurn] at the corner: %s%s"), *Verdict, bEndBlocked ? TEXT(" - holding at the corner (pull back to return)") : TEXT(""));
		}
		State.EndVerdictCode = Code;
	}

	State.Playhead = Time;
	State.bHolding = FMath::Abs(Time - Rest1) <= RestTolerance && (!bDriving || bEndBlocked);

	// Strike 1 covers [Rest0, Rest1], strike 2 [Rest1, Rest2]; both evaluate to the Mid target exactly at Rest1.
	const int32 Strike = (Time <= Rest1) ? 0 : 1;
	OutCapsuleTarget = EvaluateCornerTurnStrike(Strike, Time);

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugCornerTurn))
	{
		float CapR = 0.0f;
		float CapHH = 0.0f;
		GetClimbCapsuleSize(CapR, CapHH);
		// Warp targets (cyan Mid, green End) vs where the UNWARPED clip would end each strike (silver): the gap between a
		// target and its silver ghost is how much the warp is correcting - tune the probe offsets to shrink it.
		for (int32 Index = 0; Index < (State.bEndReady ? 2 : 1); ++Index)
		{
			const FTransform& StrikeTarget = State.StrikeTarget[Index];
			const FTransform& ClipEnd = State.StrikeClipEnd[Index];
			DrawDebugCapsule(GetWorld(), StrikeTarget.GetLocation(), CapHH, CapR, StrikeTarget.GetRotation(), Index == 0 ? FColor::Cyan : FColor::Green, false, -1.0f, 0, 1.0f);
			DrawDebugCapsule(GetWorld(), ClipEnd.GetLocation(), CapHH, CapR, ClipEnd.GetRotation(), FColor::Silver, false, -1.0f, 0, 0.5f);
			DrawDebugLine(GetWorld(), ClipEnd.GetLocation(), StrikeTarget.GetLocation(), FColor::Silver, false, -1.0f, 0, 0.5f);
		}
		DrawDebugCapsule(GetWorld(), OutCapsuleTarget.GetLocation(), CapHH, CapR, OutCapsuleTarget.GetRotation(), State.bHolding ? FColor::Magenta : FColor::Yellow, false, -1.0f, 0, 1.5f);
	}
#endif

	if (Time >= Rest2 - RestTolerance)
	{
		return ERogueCornerTurnStep::FinishedOnNewFace;
	}
	if (Time <= Rest0 + RestTolerance && !(bDriving && Push > 0.0f))
	{
		return ERogueCornerTurnStep::FinishedOnOldFace;
	}
	return ERogueCornerTurnStep::InProgress;
}

void URogueCharacterMoverComponent::FinishCornerTurn(bool bOntoNewFace)
{
	// Seed (snap) the climb plane to the face we're resuming on: the first climbing tick builds its surface map in this frame
	// (RefreshClimbSurface - no frame carries through a traversal). Without it the map would be built on a stale plane, read
	// the new face badly - a false "can't climb" there trips the climb transition's exit-to-Falling.
	ClimbDominantSurfaceNormalCache = bOntoNewFace ? CornerTurn.NewWallNormal : CornerTurn.OldWallNormal;
	ClimbDominantSurfaceLocationCache = bOntoNewFace ? CornerTurn.NewWallLocation : CornerTurn.OldWallLocation;
	CornerTurn.bHolding = false;
	// On a moving skin, the climb rides on from that face's spot.
	HandCornerTurnRideToClimb(bOntoNewFace);
}

#if ENABLE_DRAW_DEBUG
void URogueCharacterMoverComponent::DrawMantleLabel(UCanvas* Canvas, APlayerController* Controller) const
{
	if (MantleLabelFrame != GFrameCounter || !Controller || Controller->GetWorld() != GetWorld())
	{
		return;
	}
	const FVector Pixel = Canvas->Project(MantleLabelPosition);
	if (Pixel.Z > 0.0 && Pixel.X >= 0 && Pixel.X <= Canvas->ClipX && Pixel.Y >= 0 && Pixel.Y <= Canvas->ClipY)
	{
		UFont* Font = GEngine->GetSmallFont();
		const double Width = Canvas->K2_TextSize(Font, MantleLabelText).X;
		const double X = Pixel.X + 28.0 + Width < Canvas->ClipX ? Pixel.X + 28.0 : FMath::Max(0.0, Pixel.X - Width - 28.0);
		Canvas->K2_DrawText(Font, MantleLabelText, FVector2D(X, FMath::Max(0.0, Pixel.Y - 22.0)),
			FVector2D::UnitVector, MantleLabelColor, 0.f, FLinearColor::Black, FVector2D::UnitVector, false, false, true);
	}
}
#endif

static bool IsMantleLipHeightInRange(float Height, const FClimbMantleUpSettings& Settings)
{
	return FMath::IsWithinInclusive(Height, Settings.MantleMinLedgeHeightFromFeet, Settings.MantleMaxLedgeHeightFromFeet);
}

ERogueMantleLip URogueCharacterMoverComponent::FindMantleLip(const FVector& Feet, const FVector& WallUp, const FVector& WallNormal, float Reach,
	int32 RefineSteps, bool bDraw, float& OutLipRise, FVector& OutLipPoint, bool& bOutRoundedTop, FHitResult* OutFaceHit) const
{
	const auto& MantleUpSettings = Profile().MantleUp;
	OutLipRise = 0.0f;
	OutLipPoint = FVector::ZeroVector;
	bOutRoundedTop = false;
	const UWorld* World = GetWorld();
	if (!World)
	{
		return ERogueMantleLip::PastLip;
	}

	const FVector Up = GetUpDirection();
	// From one step UNDER the band's min (so a lip sitting right at min still has a face probe below it) up to its max.
	const float Step = FMath::Max(MantleUpSettings.MantleLipMarchStep, 2.0f);
	const float Lo = MantleUpSettings.MantleMinLedgeHeightFromFeet - Step;
	const float Hi = FMath::Max(MantleUpSettings.MantleMaxLedgeHeightFromFeet, Lo + Step);
	const int32 Count = FMath::CeilToInt((Hi - Lo) / Step) + 1;

	// One probe PERPENDICULAR into the frame (-WallNormal), H up the wall from the feet. Perpendicular, not horizontal: the
	// climbing line sits one standoff off the face at any tilt, so these hit a flat face at the same short range on a wall, a
	// slab or an overhang (a horizontal ray drifts away from a slab and under an overhang). A STEEP hit is still the face; a
	// WALKABLE hit (a rounded top turning over) or a MISS (a sharp edge's empty air) is past the lip.
	enum : uint8 { ProbeMiss = 0, ProbeWalkable = 1, ProbeFace = 2 };
	const auto Probe = [&](float H, FVector& OutPoint) -> uint8
	{
		const FVector Start = Feet + WallUp * H;
		const FVector End = Start - WallNormal * Reach;
		FHitResult Hit;
		const bool bHit = RogueSurfaceQuery::LineTraceSingle(World, Hit, Start, End, CLIMB_CHANNEL, ClimbQueryParams);
		const uint8 Kind = !bHit ? ProbeMiss : (FVector::DotProduct(Hit.ImpactNormal, Up) < GetMantleWalkableDot() ? ProbeFace : ProbeWalkable);
		OutPoint = bHit ? Hit.ImpactPoint : End;
		// The upward march and then the bisections only advance the highest face hit.
		if (OutFaceHit && Kind == ProbeFace)
		{
			*OutFaceHit = Hit;
		}
#if ENABLE_DRAW_DEBUG
		// The extra probe below Min and any refinements there help locate the lip,
		// but only the visible band should look eligible for a mantle.
		if (bDraw && IsMantleLipHeightInRange(H, MantleUpSettings))
		{
			// Teal = still the face, green = a walkable slope (past a rounded lip), gray = nothing (past a sharp lip).
			const FColor C = (Kind == ProbeFace) ? FColor(0, 190, 160) : ((Kind == ProbeWalkable) ? FColor::Green : FColor(140, 140, 140));
			DrawDebugLine(World, Start, OutPoint, C, false, -1.0f, 0, 1.0f);
			if (bHit)
			{
				DrawDebugPoint(World, OutPoint, 6.0f, C, false, -1.0f);
			}
		}
#endif
		return Kind;
	};

	// The lip sits above the HIGHEST face hit, with only walkable hits or misses above it: a hold's walkable top lower down
	// doesn't end the face, and a face that resumes higher up (a taller wall behind a shelf) means the face goes on.
	int32 TopFace = -1;
	float TopFaceH = 0.0f;
	FVector TopFacePoint = FVector::ZeroVector;
	uint8 AboveKind = ProbeMiss;
	for (int32 i = 0; i < Count; ++i)
	{
		const float H = FMath::Min(Lo + Step * i, Hi);
		FVector Point;
		const uint8 Kind = Probe(H, Point);
		if (Kind == ProbeFace)
		{
			TopFace = i;
			TopFaceH = H;
			TopFacePoint = Point;
		}
		else if (TopFace == i - 1)
		{
			AboveKind = Kind;
		}
	}
	if (TopFace < 0)
	{
		return ERogueMantleLip::PastLip;
	}
	if (TopFace == Count - 1)
	{
		return ERogueMantleLip::FaceGoesOn;
	}

	// Bisect between the highest face hit and the probe above it.
	float FaceH = TopFaceH;
	float AboveH = FMath::Min(Lo + Step * (TopFace + 1), Hi);
	for (int32 r = 0; r < RefineSteps; ++r)
	{
		const float Mid = 0.5f * (FaceH + AboveH);
		FVector Point;
		const uint8 Kind = Probe(Mid, Point);
		if (Kind == ProbeFace)
		{
			FaceH = Mid;
			TopFacePoint = Point;
		}
		else
		{
			AboveH = Mid;
			AboveKind = Kind;
		}
	}
	// The lip is somewhere in [FaceH, AboveH]: take the middle (error +-half the bracket), lifted up the face from the last face hit.
	OutLipRise = 0.5f * (FaceH + AboveH);
	OutLipPoint = TopFacePoint + WallUp * (OutLipRise - FaceH);
	bOutRoundedTop = (AboveKind == ProbeWalkable);
	return ERogueMantleLip::Found;
}

// Keep the first window's feet target in the wall frame. A horizontal pullback would lose
// clearance and also change the target's height along the wall as the face tilts.
static FVector MantleEdgeFeet(const FVector& Lip, const FVector& WallUp, const FVector& WallNormal, const FClimbMantleUpSettings& Settings)
{
	return Lip + WallUp * Settings.MantleEdgeUp + WallNormal * Settings.MantleEdgeBackward;
}

void URogueCharacterMoverComponent::RefreshMantleProbe()
{
	const auto& MantleUpSettings = Profile().MantleUp;
	bMantleLedgeAvailable = false;
	if (IsHangControllingMove() || bClimbOnCeiling || bClimbWaitingForTurn)
	{
		return;
	}

	const USceneComponent* Updated = GetUpdatedComponent();
	UWorld* World = GetWorld();
	if (!Updated || !World)
	{
		return;
	}

	// Build the probe basis off the cached (smoothed) climb plane.
	const FVector WallNormal = ClimbDominantSurfaceNormalCache;
	const FVector IntoWall = (-WallNormal).GetSafeNormal2D();
	if (IntoWall.IsNearlyZero())
	{
		return;
	}

	float CapR = 0.0f;
	float CapHH = 0.0f;
	GetWalkingCapsuleSize(CapR, CapHH); // a standing body: the landing ends walking

	const FVector Up = GetUpDirection();
	FVector WallUp = (Up - Up.ProjectOnToNormal(WallNormal)).GetSafeNormal();
	if (WallUp.IsNearlyZero()) { WallUp = Up; }
	const FVector UpBias = GetClimbSampleUpBias(ClimbDominantSurfaceNormalCache);
	// [Fix A] Feet = the TILTED climbing body's bottom, along its axis WallUp - NOT world-down: that keeps Feet, and so the lip
	// march's probes, one standoff off the face at any tilt (world-down would put them on or behind a ~40 deg slab).
	// The mesh's feet hang the walking half height plus the climb capsule's offset (GetClimbCapsuleShift) below its centre.
	const FVector Feet = Updated->GetComponentLocation() - WallUp * (CapHH + ClimbCapsuleShift) + UpBias;
	const bool bDebug = RogueClimbDebug::IsOn(CVarClimbingDebugMantle);

	// (a) The LIP (FindMantleLip): march probes up the wall through the band; the lip is where they stop reading the face - a
	// sharp edge (they miss) or where a rounded top turns walkable (they hit a walkable slope). The gate is the lip's height
	// up the wall, "the hands have reached it": fixed in the world, so it falls as the body climbs, on a wall and a slab alike.
	// (The old gate measured the LANDING's height, which on a tilt includes how far inland it is - and on a rounded top the
	// landing trace hit just under its own start, so that reading rode up with the body and never entered the band.)
	float LipRise = 0.0f;
	FVector LipPoint = FVector::ZeroVector;
	bool bRoundedTop = false;
	const ERogueMantleLip Lip = FindMantleLip(Feet, WallUp, WallNormal, CapR + MantleUpSettings.MantleForwardReach,
		/*RefineSteps*/ 2, bDebug, LipRise, LipPoint, bRoundedTop, &MantleLipHit);
	const bool bLipFound = (Lip == ERogueMantleLip::Found);
	const bool bHeightOk = bLipFound && IsMantleLipHeightInRange(LipRise, MantleUpSettings);

	// (b) The LANDING: MantleForwardReach inland of the lip, a world-down trace for the walkable top. It starts high enough to
	// clear a top rising inland as steeply as is still walkable (MantleForwardReach x tan(max walkable slope), + 10 cm) and
	// reaches MantleDownReach below the lip (a top falling away inland). On a rounded top this lands on the crown.
	const float WalkDot = FMath::Clamp(GetMantleWalkableDot(), 0.1f, 1.0f);
	const float MaxInlandRise = MantleUpSettings.MantleForwardReach * FMath::Sqrt(FMath::Max(0.0f, 1.0f - WalkDot * WalkDot)) / WalkDot + 10.0f;
	const FVector Inland = LipPoint + IntoWall * MantleUpSettings.MantleForwardReach;
	const FVector DownStart = Inland + Up * MaxInlandRise;
	const FVector DownEnd = Inland - Up * MantleUpSettings.MantleDownReach;
	FHitResult DownHit;
	const bool bLandingHit = bLipFound && RogueSurfaceQuery::LineTraceSingle(World, DownHit, DownStart, DownEnd, CLIMB_CHANNEL, ClimbQueryParams);
	// A trace starting inside something (a roof low over the top) reports a hit at its start: no landing.
	const bool bWalkable = bLandingHit && !DownHit.bStartPenetrating && (FVector::DotProduct(DownHit.ImpactNormal, Up) >= GetMantleWalkableDot());

	// (c) Fit via a downward capsule SWEEP (not a static overlap): drop the real capsule onto the landing and find where it
	// RESTS. This settles onto a tilted walk surface without the false self-overlap a fixed vertical capsule hits on a slope,
	// still stops on real obstacles in the descent, and gives the real rest position (world-vertical: it stands upright).
	bool bFits = false;
	bool bRestOnRim = false;                     // a steep contact, but walkable ground under the centre (accepted)
	FVector RestCenter = FVector::ZeroVector;   // capsule center where it comes to rest
	FVector RestFeet = FVector::ZeroVector;      // capsule bottom = the standing feet position (the landing warp target)
	bool bSweepHit = false;
	FHitResult SweepHit;
	FHitResult GroundHit;
	FVector SweepStart = FVector::ZeroVector;
	float FitRadius = CapR;
	float FitHalfHeight = CapHH;
	if (bWalkable)
	{
		RestCenter = DownHit.ImpactPoint + Up * CapHH;   // nominal flat-rest (debug fallback until the sweep resolves)
		RestFeet = DownHit.ImpactPoint;

		// Shrunk by the shared fit skin (ClimbFitSkin): a minor penetration the landing resolves on its own still fits. The
		// shrunk capsule rests Skin lower than the real one would (its bottom is Skin higher on its centre), so the real rest is
		// Skin above where it settles.
		const float Skin = FMath::Clamp(Profile().Capsule.ClimbFitSkin, 0.0f, CapR - 1.0f);
		FitRadius = CapR - Skin;
		FitHalfHeight = FMath::Max(CapHH - Skin, CapR - Skin);
		const FCollisionShape FitCapsule = FCollisionShape::MakeCapsule(FitRadius, FitHalfHeight);
		// Start above the slope in FREE space (a start-penetration would read as a false blocker), sweep straight DOWN.
		SweepStart = DownHit.ImpactPoint + Up * (CapHH + MantleUpSettings.MantleFitSweepClearance);
		const FVector SweepEnd = DownHit.ImpactPoint + Up * (CapHH - MantleUpSettings.MantleFitSweepClearance - Skin);
		bSweepHit = RogueSurfaceQuery::SweepSingle(World, SweepHit, SweepStart, SweepEnd, FQuat::Identity, CLIMB_CHANNEL, FitCapsule, ClimbQueryParams);

		if (bSweepHit && !SweepHit.bStartPenetrating)
		{
			RestCenter = SweepHit.Location + Up * Skin; // the REAL capsule's centre at its settled resting position
			RestFeet = RestCenter - Up * CapHH;

			// Fits if it settled on a WALKABLE contact (not caught mid-descent on an obstacle / steep face) ...
			bFits = (FVector::DotProduct(SweepHit.ImpactNormal, Up) >= GetMantleWalkableDot());
			if (!bFits)
			{
				// ... or, like the walking mode's floor query (its sweep contact OR a line down from the centre is walkable), if
				// the bottom sphere only caught a rim or a steep facet off its axis (rounded, bumpy rock) while the ground straight
				// under the centre is walkable, within the walking mode's FloorSweepDistance below the feet.
				const UCommonLegacyMovementSettings* Legacy = FindSharedSettings<UCommonLegacyMovementSettings>();
				const float FloorReach = Legacy ? Legacy->FloorSweepDistance : 40.0f;
				const bool bGroundHit = RogueSurfaceQuery::LineTraceSingle(World, GroundHit, RestCenter, RestFeet - Up * FloorReach, CLIMB_CHANNEL, ClimbQueryParams);
				bRestOnRim = bGroundHit && !GroundHit.bStartPenetrating && (FVector::DotProduct(GroundHit.ImpactNormal, Up) >= GetMantleWalkableDot());
				bFits = bRestOnRim;
			}
		}
	}

	// (d) A SHALLOW TOP isn't mantled when there's a get-up clip: the body meets it at less than MantleGetUpMaxBendDegrees (the face
	// under the body vs the top where it would land), and a pull-up over a lip it hardly has reads wrong. The climb crawls over the
	// crest instead - the map follows any turn under ClimbSurfaceMapMaxTurnPerCell - lies on the top, and the held stick gets up.
	const double TopBendDeg = bWalkable
		? FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(WallNormal.GetSafeNormal(), DownHit.ImpactNormal.GetSafeNormal()), -1.0, 1.0)))
		: 90.0;
	const bool bShallowTop = Profile().GetUp.GetUpMontage && bWalkable && TopBendDeg < MantleUpSettings.MantleGetUpMaxBendDegrees;

	bMantleLedgeAvailable = bHeightOk && bWalkable && bFits && !bShallowTop;

	// The verdict, once a lip is in reach (most of a climb has none: quiet). The capsule's green/red alone can't say WHICH
	// check failed. Show the reason by the lip and log the full details once the verdict holds.
	enum : uint16 { MV_NoLanding = 1 << 0, MV_StartsInside = 1 << 1, MV_NoRest = 1 << 2, MV_RestSteep = 1 << 3, MV_TooLow = 1 << 4, MV_TooHigh = 1 << 5, MV_Ready = 1 << 6,
		MV_RimRest = 1 << 7, MV_ShallowTop = 1 << 8 };
	uint16 Verdict = 0;
	FString Label;
	FString Reasons;
	const auto SlopeDeg = [&Up](const FVector& Normal) { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Normal, Up), -1.0, 1.0))); };
	if (bLipFound)
	{
		const float MaxSlopeDeg = FMath::RadiansToDegrees(FMath::Acos(WalkDot));
		const auto Add = [&Label, &Reasons](const FString& Short, const FString& Long)
		{
			Label += (Label.IsEmpty() ? TEXT("") : TEXT(" | ")) + Short;
			Reasons += (Reasons.IsEmpty() ? TEXT("") : TEXT("; ")) + Long;
		};
		const TCHAR* LipKind = bRoundedTop ? TEXT("rounded") : TEXT("sharp");
		if (!bHeightOk)
		{
			const bool bLow = LipRise < MantleUpSettings.MantleMinLedgeHeightFromFeet;
			Verdict |= bLow ? MV_TooLow : MV_TooHigh;
			Add(bLow ? TEXT("too low") : TEXT("too high"),
				FString::Printf(TEXT("the %s lip is %.0f cm up the wall from the feet, %s (%.0f-%.0f)"), LipKind, LipRise,
					bLow ? TEXT("too low") : TEXT("too high"), MantleUpSettings.MantleMinLedgeHeightFromFeet, MantleUpSettings.MantleMaxLedgeHeightFromFeet));
		}
		if (!bWalkable)
		{
			Verdict |= MV_NoLanding;
			const FString Why = !bLandingHit ? FString::Printf(TEXT("nothing within %.0f cm (MantleDownReach) under the lip"), MantleUpSettings.MantleDownReach)
				: DownHit.bStartPenetrating ? FString::Printf(TEXT("the trace starts inside %s above the top"), *GetNameSafe(DownHit.GetActor()))
				: FString::Printf(TEXT("it hits a %.0f deg surface on %s (walkable up to %.0f)"), SlopeDeg(DownHit.ImpactNormal), *GetNameSafe(DownHit.GetActor()), MaxSlopeDeg);
			Add(TEXT("no walkable top"), FString::Printf(TEXT("no walkable top %.0f cm (MantleForwardReach) inland of the lip: %s"), MantleUpSettings.MantleForwardReach, *Why));
		}
		else if (!bSweepHit)
		{
			Verdict |= MV_NoRest;
			Add(TEXT("no rest"), TEXT("the fit sweep found nothing to rest on"));
		}
		else if (SweepHit.bStartPenetrating)
		{
			Verdict |= MV_StartsInside;
			Add(FString::Printf(TEXT("starts inside %s (%.0f cm)"), *GetNameSafe(SweepHit.GetActor()), SweepHit.PenetrationDepth),
				FString::Printf(TEXT("the fit capsule starts inside %s.%s (%.1f cm deep, pushes out along %s) - its bottom starts only %.0f cm (MantleFitSweepClearance) above the landing hit"),
					*GetNameSafe(SweepHit.GetActor()), *GetNameSafe(SweepHit.GetComponent()), SweepHit.PenetrationDepth, *SweepHit.Normal.ToCompactString(), MantleUpSettings.MantleFitSweepClearance));
		}
		else
		{
			const float ContactOffset = FVector::VectorPlaneProject(SweepHit.ImpactPoint - SweepHit.Location, Up).Size();
			if (bRestOnRim)
			{
				Verdict |= MV_RimRest;
				Add(TEXT("rim support"),
					FString::Printf(TEXT("the capsule rests on a %.0f deg contact %.0f cm off its axis (radius %.0f), but the ground under its centre is walkable (%.0f deg, %.0f cm down) - accepted, as walking would"),
						SlopeDeg(SweepHit.ImpactNormal), ContactOffset, FitRadius, SlopeDeg(GroundHit.ImpactNormal), FVector::DotProduct(RestFeet - GroundHit.ImpactPoint, Up)));
			}
			else if (!bFits)
			{
				Verdict |= MV_RestSteep;
				Add(FString::Printf(TEXT("rests on %.0f deg (max %.0f)"), SlopeDeg(SweepHit.ImpactNormal), MaxSlopeDeg),
					FString::Printf(TEXT("the capsule comes to rest on a %.0f deg contact (walkable up to %.0f) on %s, %.0f cm off its axis (radius %.0f), and the ground under its centre isn't walkable either"),
						SlopeDeg(SweepHit.ImpactNormal), MaxSlopeDeg, *GetNameSafe(SweepHit.GetActor()), ContactOffset, FitRadius));
			}
			if (bShallowTop && bHeightOk && bFits)
			{
				Verdict |= MV_ShallowTop;
				Add(FString::Printf(TEXT("shallow top (%.0f deg), use get-up"), TopBendDeg),
					FString::Printf(TEXT("the top meets the face at %.0f deg (under MantleGetUpMaxBendDegrees, %.0f): no mantle - the climb crawls over the crest, lies on the top and the held stick gets up"),
						TopBendDeg, MantleUpSettings.MantleGetUpMaxBendDegrees));
			}
			if (bMantleLedgeAvailable)
			{
				Verdict |= MV_Ready;
				Add(TEXT("ready"),
					FString::Printf(TEXT("%s lip %.0f cm up the wall (%.0f-%.0f), the top %+.0f cm from the lip, rests on a %.0f deg contact %.0f cm off its axis"),
						LipKind, LipRise, MantleUpSettings.MantleMinLedgeHeightFromFeet, MantleUpSettings.MantleMaxLedgeHeightFromFeet, FVector::DotProduct(RestFeet - LipPoint, Up),
						SlopeDeg(SweepHit.ImpactNormal), ContactOffset));
			}
		}
	}

	// Log once a verdict has held for a moment (a reading hovering on a threshold would otherwise log every tick).
	const double Now = World->GetTimeSeconds();
	if (Verdict != MantleProbePendingVerdict)
	{
		MantleProbePendingVerdict = Verdict;
		MantleProbePendingSince = Now;
	}
	if (Verdict != MantleProbeLastVerdict && (Now - MantleProbePendingSince) >= 0.15)
	{
		if (Verdict != 0)
		{
			const double FrameDeg = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(WallUp, Up), -1.0, 1.0)));
			const double Lean = FVector::DotProduct(WallUp, IntoWall);
			const TCHAR* FrameKind = (Lean > 0.01) ? TEXT("slab") : ((Lean < -0.01) ? TEXT("overhang") : TEXT("wall"));
			UE_LOG(LogTemp, Log, TEXT("[MantleProbe] %s: %s (frame %.0f deg %s)"),
				bMantleLedgeAvailable ? TEXT("ledge ready") : TEXT("lip in reach, can't mantle"), *Reasons, FrameDeg, FrameKind);
		}
		MantleProbeLastVerdict = Verdict;
	}

	if (bMantleLedgeAvailable)
	{
		// Face away from the wall (onto the ledge), kept vertical - same convention as the climb mode's orientation.
		const FRotator LandingRot = UMovementUtils::ApplyGravityToOrientationIntent((-WallNormal).ToOrientationRotator(), GetWorldToGravityTransform(), true);
		const FQuat LandingQuat = LandingRot.Quaternion();

		// Two warp targets for the two-phase (up-then-over) path (both FEET targets via WarpToFeetLocation):
		//  - Landing ("forward"): the swept capsule's rest feet on top - where the character actually ends up standing.
		//  - Edge ("up"): use this lip as a fallback if the precise scan at commit misses.
		MantleLandingTransformCache = FTransform(LandingQuat, RestFeet);
		MantleEdgeTransformCache = FTransform(LandingQuat, MantleEdgeFeet(LipPoint, WallUp, WallNormal, MantleUpSettings));
	}

#if ENABLE_DRAW_DEBUG
	if (bDebug)
	{
		// DrawDebugString depends on a HUD, which is optional in the climbing test maps.
		if (!MantleLabelHandle.IsValid())
		{
			MantleLabelHandle = UDebugDrawService::Register(TEXT("Game"),
				FDebugDrawDelegate::CreateUObject(this, &URogueCharacterMoverComponent::DrawMantleLabel));
		}
		MantleLabelFrame = GFrameCounter;
		const float MinHeight = MantleUpSettings.MantleMinLedgeHeightFromFeet;
		const float MaxHeight = MantleUpSettings.MantleMaxLedgeHeightFromFeet;
		if (!bLipFound)
		{
			MantleLabelPosition = Feet + WallUp * MaxHeight;
			MantleLabelText = Lip == ERogueMantleLip::FaceGoesOn
				? FString::Printf(TEXT("Face continues above %.0f cm"), MaxHeight)
				: FString::Printf(TEXT("No face in %.0f-%.0f cm range"), MinHeight, MaxHeight);
			MantleLabelColor = FColor::White;
		}
		else
		{
			MantleLabelPosition = LipPoint;
			MantleLabelText = FString::Printf(TEXT("Lip %.1f cm  [%s-%s]  %s"), LipRise,
				*FString::SanitizeFloat(MinHeight, 0), *FString::SanitizeFloat(MaxHeight, 0), *Label);
			MantleLabelColor = bMantleLedgeAvailable ? FColor(90, 255, 145) : FColor(255, 100, 90);
			DrawDebugSphere(World, LipPoint, 6.0f, 8, FColor::Yellow, false, -1.0f, 0, 1.5f);
			DrawDebugLine(World, DownStart, bLandingHit ? DownHit.ImpactPoint : DownEnd, bWalkable ? FColor::Green : FColor::Orange, false, -1.0f, 0, 1.0f);
		}
		if (bWalkable)
		{
			DrawDebugPoint(World, DownHit.ImpactPoint, 20.0f, FColor::Cyan, false, -1.0f);
			const FColor FitColor = (bFits && bHeightOk) ? FColor::Green : FColor::Red;
			DrawDebugCapsule(World, RestCenter, CapHH, CapR, FQuat::Identity, FitColor, false, -1.0f, 0, 1.0f);
			if (bSweepHit && SweepHit.bStartPenetrating)
			{
				// Where the fit sweep started (inside something): magenta, with the push-out direction.
				DrawDebugCapsule(World, SweepStart, FitHalfHeight, FitRadius, FQuat::Identity, FColor::Magenta, false, -1.0f, 0, 1.0f);
				DrawDebugDirectionalArrow(World, SweepStart, SweepStart + SweepHit.Normal * FMath::Max(SweepHit.PenetrationDepth, 20.0f), 6.0f, FColor::Magenta, false, -1.0f, 0, 1.5f);
			}
			else if (bSweepHit)
			{
				// Where the capsule rests and the contact's normal (red = too steep to stand on); on a rim, the line down to
				// the walkable ground under the centre that let it through.
				const bool bContactOk = FVector::DotProduct(SweepHit.ImpactNormal, Up) >= GetMantleWalkableDot();
				DrawDebugPoint(World, SweepHit.ImpactPoint, 10.0f, bContactOk ? FColor::Green : FColor::Red, false, -1.0f);
				DrawDebugDirectionalArrow(World, SweepHit.ImpactPoint, SweepHit.ImpactPoint + SweepHit.ImpactNormal * 30.0f, 6.0f, bContactOk ? FColor::Green : FColor::Red, false, -1.0f, 0, 1.5f);
				if (bRestOnRim)
				{
					DrawDebugLine(World, RestCenter, GroundHit.ImpactPoint, FColor::Green, false, -1.0f, 0, 1.0f);
				}
			}
			if (bMantleLedgeAvailable)
			{
				DrawDebugSphere(World, MantleLandingTransformCache.GetLocation(), 12.0f, 10, FColor::Purple, false, -1, 0, 2.0f);
				DrawDebugDirectionalArrow(World, RestCenter, RestCenter + IntoWall * 40.0f, 8.0f, FColor::Yellow, false, -1.0f, 0, 2.0f);
			}
		}
	}
#endif
}

bool URogueCharacterMoverComponent::ComputePreciseMantleEdge(FTransform& OutEdge) const
{
	const auto& MantleUpSettings = Profile().MantleUp;
	const USceneComponent* Updated = GetUpdatedComponent();
	if (!Updated)
	{
		return false;
	}

	// Same tilt-aware basis as the cheap probe. March UP THE WALL FACE (WallUp), not world-up, so the ray starts stay
	// glued to a receding tilted face instead of drifting off it (a straight-up march would out-run the face's recession).
	const FVector WallNormal = ClimbDominantSurfaceNormalCache;
	const FVector IntoWall = (-WallNormal).GetSafeNormal2D();
	if (IntoWall.IsNearlyZero())
	{
		return false;
	}

	const FVector Up = GetUpDirection();
	FVector WallUp = (Up - Up.ProjectOnToNormal(WallNormal)).GetSafeNormal();
	if (WallUp.IsNearlyZero())
	{
		WallUp = Up;
	}
	const FVector WallRight = FVector::CrossProduct(WallNormal, WallUp).GetSafeNormal();

	float CapR = 0.0f;
	float CapHH = 0.0f;
	GetWalkingCapsuleSize(CapR, CapHH); // a standing body: the landing ends walking
	// The SAME Feet the per-tick probe marches from (UpBias included), so each column's lip lines up with the one that armed.
	// [Fix A] WallUp*CapHH (the tilted climbing body's bottom), NOT world Up*CapHH - see the RefreshMantleProbe Feet note.
	const FVector Feet = Updated->GetComponentLocation() - WallUp * (CapHH + ClimbCapsuleShift) + GetClimbSampleUpBias(WallNormal);
	const float Reach = CapR + MantleUpSettings.MantleForwardReach;

	const int32 Iterations = FMath::Max(1, MantleUpSettings.MantleLipScanIterations);
	const int32 LateralSamples = FMath::Max(1, MantleUpSettings.MantleLipLateralSamples);

	// The per-tick probe's lip march (FindMantleLip) on a few lateral columns, refined further, averaged: smooths a ragged or
	// slanted lip and rejects a column that finds none. A sharp edge and a rounded top come out of the same rule.
	FVector LipSum = FVector::ZeroVector;
	int32 LipCount = 0;

	for (int32 s = 0; s < LateralSamples; ++s)
	{
		const float Frac = (LateralSamples > 1) ? ((static_cast<float>(s) / (LateralSamples - 1)) * 2.0f - 1.0f) : 0.0f;
		const FVector ColFeet = Feet + WallRight * (Frac * MantleUpSettings.MantleLipScanHalfWidth);
		float ColRise = 0.0f;
		FVector ColLip = FVector::ZeroVector;
		bool bColRounded = false;
		if (FindMantleLip(ColFeet, WallUp, WallNormal, Reach, Iterations, /*bDraw*/ false, ColRise, ColLip, bColRounded) == ERogueMantleLip::Found)
		{
			LipSum += ColLip;
			++LipCount;
		}
	}

	if (LipCount == 0)
	{
		return false;
	}

	const FVector LipPoint = LipSum / LipCount;

	// The offset follows the wall. The target heading remains upright, as on the landing.
	const FRotator LandingRot = UMovementUtils::ApplyGravityToOrientationIntent((-WallNormal).ToOrientationRotator(), GetWorldToGravityTransform(), true);
	OutEdge = FTransform(LandingRot.Quaternion(), MantleEdgeFeet(LipPoint, WallUp, WallNormal, MantleUpSettings));

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugMantle))
	{
		DrawDebugSphere(GetWorld(), OutEdge.GetLocation(), 10.0f, 12, FColor::Cyan, false, 3.0f, 0, 2.0f);  // precise lip (feet target)
		DrawDebugSphere(GetWorld(), LipPoint, 5.0f, 8, FColor::White, false, 3.0f, 0, 1.5f);                // raw averaged lip hit on the face
	}
#endif

	return true;
}

void URogueCharacterMoverComponent::RefreshMantleDownProbe()
{
	const auto& MantleDownSettings = Profile().MantleDown;
	bMantleDownAvailable = false;

	const USceneComponent* Updated = GetUpdatedComponent();
	if (!Updated || !MantleDownSettings.MantleDownMontage)
	{
		return;
	}

	// Standing basis: upright, forward = facing (toward the potential edge/drop). Flatten forward to horizontal so a
	// tiny capsule tilt doesn't skew the probe.
	const FVector Up = GetUpDirection();
	FVector Forward = (Updated->GetForwardVector() - Updated->GetForwardVector().ProjectOnToNormal(Up)).GetSafeNormal();
	if (Forward.IsNearlyZero())
	{
		return;
	}

	float CapR = 0.0f;
	float CapHH = 0.0f;
	GetWalkingCapsuleSize(CapR, CapHH); // the probes reach out from the standing body
	// The corridor follows the hang target one standoff off the face.
	const float HangStandoff = GetClimbStandoff();

	const FVector Location = Updated->GetComponentLocation();
	const FVector Feet = Location - Up * (CapHH + ClimbCapsuleShift); // no offset while walking - kept for a capsule still waiting to undo it

	// --- Stage 1: cheap arming gate. Is there air below-and-ahead (the ground has ended into an edge)? ---
	// A small capsule in the lower front; collision-free => at an edge. If it's blocked there's still ground ahead.
	const FVector GateCenter = Feet + Forward * MantleDownSettings.MantleDownGateForwardOffset - Up * MantleDownSettings.MantleDownGateDownOffset;
	const FCollisionShape GateShape = FCollisionShape::MakeCapsule(MantleDownSettings.MantleDownGateRadius, MantleDownSettings.MantleDownGateHalfHeight);
	const bool bGateBlocked = RogueSurfaceQuery::OverlapAnyTest(GetWorld(), GateCenter, FQuat::Identity, CLIMB_CHANNEL, GateShape, ClimbQueryParams);

#if ENABLE_DRAW_DEBUG
	const bool bDebugDraw = RogueClimbDebug::IsOn(CVarClimbingDebugMantle);
	if (bDebugDraw)
	{
		DrawDebugCapsule(GetWorld(), GateCenter, MantleDownSettings.MantleDownGateHalfHeight, MantleDownSettings.MantleDownGateRadius, FQuat::Identity, bGateBlocked ? FColor::Red : FColor::Green, false, -1.0f, 0, 0.6f);
	}
#endif

	if (bGateBlocked)
	{
		return; // ground still ahead -> not at an edge
	}

	// --- Stage 2: find the descendable face with BACKWARD rays. ---
	// Origins sit out-front-and-below the lip (over the drop, alongside the face); each fires back toward the wall.
	// The first near-vertical (climbable) hit is the face; its normal points back toward us (~+Forward). Averaging the
	// hits gives the wall plane; the topmost hit approximates the lip, the span confirms a hangable face.
	const int32 Samples = FMath::Max(2, MantleDownSettings.MantleDownFaceProbeCount);
	const float FrontDist = CapR + MantleDownSettings.MantleDownFaceSearchForward;

	FVector NormalSum = FVector::ZeroVector;
	int32 HitCount = 0;
	FVector TopFaceHit = FVector::ZeroVector;    // highest (nearest-top) climbable hit -> ~the lip
	FVector BottomFaceHit = FVector::ZeroVector; // lowest climbable hit -> face extent
	bool bHasFace = false;

	for (int32 i = 0; i < Samples; ++i)
	{
		const float Depth = FMath::Lerp(MantleDownSettings.MantleDownFaceProbeTopInset, MantleDownSettings.MantleDownMaxDepth, static_cast<float>(i) / (Samples - 1));
		const FVector Origin = Feet + Forward * FrontDist - Up * Depth;
		const FVector End = Feet - Forward * CapR - Up * Depth; // fire back toward (and just past) the character line
		FHitResult Hit;
		const bool bHit = RogueSurfaceQuery::LineTraceSingle(GetWorld(), Hit, Origin, End, CLIMB_CHANNEL, ClimbQueryParams);
		const bool bFace = bHit && IsSurfaceClimbable(FVector::DotProduct(Hit.ImpactNormal, Up));
		if (bFace)
		{
			NormalSum += Hit.ImpactNormal;
			++HitCount;
			if (!bHasFace)
			{
				MantleLipHit = Hit; // First face hit is highest until the lip scan refines it.
				TopFaceHit = Hit.ImpactPoint;
				bHasFace = true;
			}
			BottomFaceHit = Hit.ImpactPoint;                                  // last climbable hit = lowest
		}

#if ENABLE_DRAW_DEBUG
		if (bDebugDraw)
		{
			DrawDebugLine(GetWorld(), Origin, bHit ? Hit.ImpactPoint : End, bFace ? FColor::Green : (bHit ? FColor::Orange : FColor::Red), false, -1.0f, 0, 0.5f);
		}
#endif
	}

	if (HitCount < 2) // need a spanning face, not a lone hit
	{
		return;
	}

	const FVector WallNormal = NormalSum.GetSafeNormal();
	FVector WallUp = (Up - Up.ProjectOnToNormal(WallNormal)).GetSafeNormal(); // follows the wall's up-slope (tilt-consistent)
	if (WallUp.IsNearlyZero()) { WallUp = Up; }

	// Gates evaluated as inline bools (NOT early returns) so the debug draw below always runs once we have a face - a
	// green gate + green rays that still doesn't arm then shows WHICH gate failed, instead of silently drawing nothing.
	// Gate A - facing (loose): the character must roughly face the face (out over the drop); the warp snaps the rest.
	// Compare in the HORIZONTAL plane (both operands flattened) so the tolerance is a true horizontal angle at any tilt.
	// Forward is already flattened above; flatten WallNormal too, else its vertical (tilt) component shrinks the dot and
	// tightens the window on steep walls. A climbable face is near-vertical, so its 2D normal is well-defined (a
	// degenerate zero would simply fail the gate, which is safe).
	const FVector WallNormalHoriz = WallNormal.GetSafeNormal2D();
	const float FacingDot = FVector::DotProduct(Forward, WallNormalHoriz);
	const bool bFacingOk = FacingDot >= FMath::Cos(FMath::DegreesToRadians(MantleDownSettings.MantleDownFacingToleranceDegrees));
	// Gate B - min face height: the top-most and bottom-most face hits must span at least this along the wall (else it's a step).
	const float FaceSpan = FVector::DotProduct(TopFaceHit - BottomFaceHit, WallUp);
	const bool bHeightOk = FaceSpan >= MantleDownSettings.MantleDownMinFaceHeight;

	// Combined clearance corridor: ONE capsule lying PARALLEL to the wall, from the hang feet (bottom, = the purple warp
	// target) up along the wall to a configurable amount above the lip (top). This is the whole volume the body occupies
	// from the swing-over down into the hang, in a single test - it replaces the separate hang-fit + swing-clearance
	// capsules. Anchored at the hang feet (a real, stable point), so it doesn't drift like the old floating swing box;
	// wall-parallel because that's how the body lies against the face through the move.
	// Find the TRUE lip (top edge of the face) by marching UP the face from the topmost ray hit until a perpendicular
	// probe stops hitting the climbable face - the last on-face point is the edge. (An earlier version extrapolated the
	// face plane up to the FEET height, but that assumed the lip sits at the stance height; on a forward-leaning face the
	// lip can be below the stance, so it overshot ABOVE the lip. A local scan finds the real edge regardless of tilt or of
	// where the lip sits relative to the feet.) TopFaceHit sits ~MantleDownFaceProbeTopInset below the top, so the march
	// only needs to cover that inset plus a small margin.
	FVector LipPoint = TopFaceHit;
	{
		const float ScanReach = CapR + MantleDownSettings.MantleDownFaceSearchForward;
		const float ScanStep = 4.0f;
		const int32 ScanSteps = FMath::Clamp(FMath::CeilToInt((MantleDownSettings.MantleDownFaceProbeTopInset + 20.0f) / ScanStep), 1, 20);
		for (int32 s = 1; s <= ScanSteps; ++s)
		{
			const FVector Mid = TopFaceHit + WallUp * (ScanStep * s);
			// Perpendicular into the face (-WallNormal), matching the face probe: consistent ~CapR clearance at any tilt.
			FHitResult ScanHit;
			const bool bScanHit = RogueSurfaceQuery::LineTraceSingle(GetWorld(), ScanHit, Mid + WallNormal * ScanReach, Mid - WallNormal * CapR, CLIMB_CHANNEL, ClimbQueryParams);
			if (bScanHit && IsSurfaceClimbable(FVector::DotProduct(ScanHit.ImpactNormal, Up)))
			{
				MantleLipHit = ScanHit;
				LipPoint = ScanHit.ImpactPoint; // still on the face -> the lip is at least this high
			}
			else
			{
				break; // marched past the top edge
			}
		}
	}

	const FQuat HangQuat = FRotationMatrix::MakeFromZX(WallUp, -WallNormal).ToQuat();  // Z = WallUp -> capsule axis runs along the wall
	const FVector HangCenter = LipPoint - WallUp * MantleDownSettings.MantleDownHangDrop + WallNormal * HangStandoff;
	const FVector HangFeet = HangCenter - WallUp * CapHH;                               // corridor BOTTOM (= the purple hang target)
	const FVector CorridorTop = LipPoint + WallUp * MantleDownSettings.MantleDownSwingClearanceUp + WallNormal * HangStandoff; // TOP: above the lip, the same standoff off the face
	const FVector CorridorCenter = (HangFeet + CorridorTop) * 0.5f;
	const float CorridorRadius = FMath::Max(1.0f, MantleDownSettings.MantleDownCorridorRadius);
	const float CorridorHalfHeight = FMath::Max(CorridorRadius, (CorridorTop - HangFeet).Size() * 0.5f); // tips land on HangFeet / CorridorTop
	const FCollisionShape CorridorCapsule = FCollisionShape::MakeCapsule(CorridorRadius, CorridorHalfHeight);
	const bool bCorridorClear = !RogueSurfaceQuery::OverlapAnyTest(GetWorld(), CorridorCenter, HangQuat, CLIMB_CHANNEL, CorridorCapsule, ClimbQueryParams);

	bMantleDownAvailable = bFacingOk && bHeightOk && bCorridorClear;

	if (bMantleDownAvailable)
	{
		// The second warp window owns both the feet position and the wall-facing orientation.
		MantleDownHangTransformCache = FTransform(HangQuat, HangFeet);

		// The lip pivot starts facing out over the drop. BeginMantleDown adds the turn already
		// authored by the time the first window ends.
		const FRotator EdgeRot = UMovementUtils::ApplyGravityToOrientationIntent(WallNormal.ToOrientationRotator(), GetWorldToGravityTransform(), true);
		const FVector LipFeet = LipPoint - WallNormalHoriz * MantleDownSettings.MantleDownEdgeBackward;
		MantleDownEdgeTransformCache = FTransform(EdgeRot.Quaternion(), LipFeet);
	}

#if ENABLE_DRAW_DEBUG
	if (bDebugDraw)
	{
		// Corridor is ALWAYS drawn once we have a face, so a green gate + green rays never leaves "nothing drawn":
		//   green  = armed (all gates pass, corridor clear) | red = corridor blocked | yellow = corridor clear but an
		//   upstream gate (facing / face-height) failed - the arrows below say which.
		const FColor CorridorColor = bMantleDownAvailable ? FColor::Green : (!bCorridorClear ? FColor::Red : FColor::Yellow);
		DrawDebugCapsule(GetWorld(), CorridorCenter, CorridorHalfHeight, CorridorRadius, HangQuat, CorridorColor, false, -1.0f, 0, 1.0f);

		// Facing arrow (your forward) magenta when facing is the blocker; face-normal arrow orange when the span is too
		// short. Drawn from the reconstructed lip, which is also where the warp targets anchor.
		DrawDebugDirectionalArrow(GetWorld(), LipPoint, LipPoint + Forward * 45.0f, 8.0f, bFacingOk ? FColor::Green : FColor::Magenta, false, -1.0f, 0, 2.0f);
		DrawDebugDirectionalArrow(GetWorld(), LipPoint, LipPoint + WallNormal * 40.0f, 8.0f, bHeightOk ? FColor::Green : FColor::Orange, false, -1.0f, 0, 2.0f);

		if (bMantleDownAvailable)
		{
			DrawDebugSphere(GetWorld(), MantleDownEdgeTransformCache.GetLocation(), 10.0f, 12, FColor::Yellow, false, -1.0f, 0, 2.0f);  // forward/lip target
			DrawDebugSphere(GetWorld(), MantleDownHangTransformCache.GetLocation(), 10.0f, 12, FColor::Purple, false, -1.0f, 0, 2.0f);  // down warp target (upright-feet drop)
			// The purple hang target keeps the climb radius regardless of the clearance corridor.
			float HangR = 0.0f;
			float HangHH = 0.0f;
			GetClimbCapsuleSize(HangR, HangHH);
			DrawDebugCapsule(GetWorld(), HangCenter, CapHH, HangR, HangQuat, FColor::Purple, false, -1.0f, 0, 1.0f);
		}
	}
#endif
}

bool URogueCharacterMoverComponent::BeginMantle()
{
	const auto& MantleUpSettings = Profile().MantleUp;
	if (!MantleUpSettings.MantleMontage || !MotionWarpingComp || !CacheOwnerCharacter)
	{
		return false;
	}

	USkeletalMeshComponent* Mesh = CacheOwnerCharacter->GetMesh();
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return false;
	}

	// The anim system snaps the montage's root bone to origin (the visual lock that keeps the mesh riding the capsule)
	// ONLY when root extraction is enabled - i.e. RootMotionMode != NoRootMotionExtraction (an anim-system step, not a
	// CMC one). Force it here so a locomotion AnimBP whose Root Motion Mode is "No Root Motion Extraction" doesn't leave
	// the mantle mesh drifting. (This can also be set once in the AnimBP's Class Settings -> Root Motion.)
	AnimInstance->SetRootMotionMode(ERootMotionMode::RootMotionFromMontagesOnly);

	// Each mantle starts HOLDING the climb's wall tilt; the upright blend waits for the montage's gameplay event. (When
	// MantleUprightBlendEventTag is unset, ShouldMantleBlendUpright() returns true immediately - the pre-notify behavior.)
	bMantleUprightBlendRequested = false;

	// Precisely localize the lip NOW (commit-time), decoupled from the landing - handles a lip that sits higher than the
	// walkable top, which the cheap plane-derived edge can't. Fall back to the per-frame cache if the scan finds nothing.
	FTransform PreciseEdge;
	if (ComputePreciseMantleEdge(PreciseEdge))
	{
		MantleEdgeTransformCache = PreciseEdge;
	}

	// Set the warp targets FIRST - the layered move reads them during ConvertLocalRootMotionToWorld, which first ticks
	// a frame later, so setting them now (while the move is only queued) guarantees the ordering. Two targets for the
	// two-phase path: "up" -> the lip/edge, "forward" -> the landing on top.
	PublishMantleTargets(/*bDown*/ false);

	// Play the montage for the POSE on the mesh; the layered move independently re-samples its root motion for the sim.
	const float MontageLength = AnimInstance->Montage_Play(MantleUpSettings.MantleMontage, MantleUpSettings.MantleMontagePlayRate);
	if (MontageLength <= 0.0f)
	{
		return false;
	}

	FAnimMontageInstance* MontageInstance = AnimInstance->GetActiveInstanceForMontage(MantleUpSettings.MantleMontage);
	if (!MontageInstance)
	{
		return false;
	}
	// Disable only the MOVEMENT-facing root motion so this layered move is the single capsule driver (no double). Per
	// the engine, PushDisableRootMotion does NOT disable the anim system's visual root SNAP (SlotEvaluatePose) - that
	// keeps the mesh root pinned to origin so the mesh rides the capsule, as long as extraction is enabled (the mode
	// set above / the AnimBP's Root Motion Mode must not be "No Root Motion Extraction").
	MontageInstance->PushDisableRootMotion();
	const float StartPosition = MontageInstance->GetPosition();

	TSharedPtr<FLayeredMove_AnimRootMotion> MantleMove = MakeShared<FLayeredMove_AnimRootMotion>();
	MantleMove->MontageState.Montage = MantleUpSettings.MantleMontage;
	MantleMove->MontageState.PlayRate = MantleUpSettings.MantleMontagePlayRate;
	MantleMove->MontageState.StartingMontagePosition = StartPosition;
	MantleMove->MontageState.CurrentPosition = StartPosition;
	MantleMove->DurationMs = ((MantleUpSettings.MantleMontage->GetPlayLength() - StartPosition) / FMath::Abs(MantleUpSettings.MantleMontagePlayRate)) * 1000.0f;
	// Zero the velocity handed to Walking when the move ends, so there's no launch/skate onto the ledge.
	MantleMove->FinishVelocitySettings.FinishVelocityMode = ELayeredMoveFinishVelocityMode::SetVelocity;
	MantleMove->FinishVelocitySettings.SetVelocity = FVector::ZeroVector;
	// MixMode is OverrideAll from the struct constructor.

	TArray<FMotionWarpingWindowData> Windows;
	UMotionWarpingUtilities::GetMotionWarpingWindowsForWarpTargetFromAnimation(
		MantleUpSettings.MantleMontage, MantleUpSettings.MantleUpWarpTargetName, Windows);
	AnchorMantleAtLip(/*bDown*/ false, Windows.IsEmpty() ? MontageLength : Windows[0].EndTime);
	QueueLayeredMove(MantleMove);

	// (Capsule collision is relaxed for the traversal by URogueMantleMode::Activate/Deactivate.)
	return true;
}

void URogueCharacterMoverComponent::OnMantleUprightBlendEvent(FGameplayTag EventTag, FRogueGameplayEventData Payload)
{
	const auto& MantleUpSettings = Profile().MantleUp;
	// Start the mantle's ease-to-vertical from this authored point in the montage. Only while actually mantling, and only
	// for our configured tag (the delegate is global - it fires for every gameplay event on the action system).
	if (IsMantling() && MantleUpSettings.MantleUprightBlendEventTag.IsValid() && EventTag.MatchesTag(MantleUpSettings.MantleUprightBlendEventTag))
	{
		bMantleUprightBlendRequested = true;
	}
}

bool URogueCharacterMoverComponent::BeginMantleDown()
{
	const auto& MantleDownSettings = Profile().MantleDown;
	if (!MantleDownSettings.MantleDownMontage || !MotionWarpingComp || !CacheOwnerCharacter)
	{
		return false;
	}

	USkeletalMeshComponent* Mesh = CacheOwnerCharacter->GetMesh();
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!AnimInstance)
	{
		return false;
	}

	// Keep the mesh riding the capsule during warping: root extraction must be enabled (see BeginMantle for the full why).
	AnimInstance->SetRootMotionMode(ERootMotionMode::RootMotionFromMontagesOnly);

	// Correct an oblique approach by first contact without undoing the clip's turn. The
	// lip target faces out plus the yaw already authored at the end of the forward window.
	TArray<FMotionWarpingWindowData> Windows;
	UMotionWarpingUtilities::GetMotionWarpingWindowsForWarpTargetFromAnimation(
		MantleDownSettings.MantleDownMontage, MantleDownSettings.MantleDownForwardWarpTargetName, Windows);
	if (!Windows.IsEmpty())
	{
		const FQuat ClipTurn = UMotionWarpingUtilities::ExtractRootMotionFromAnimation(
			MantleDownSettings.MantleDownMontage, 0.f, Windows[0].EndTime).GetRotation();
		const FQuat MeshRotation = GetBaseVisualComponentTransform().GetRotation();
		const FQuat ActorTurn = MeshRotation * ClipTurn * MeshRotation.Inverse();
		const FQuat Yaw(FVector::UpVector, ActorTurn.GetTwistAngle(FVector::UpVector));
		MantleDownEdgeTransformCache.SetRotation((MantleDownEdgeTransformCache.GetRotation() * Yaw).GetNormalized());
	}

	// Warp targets from the per-tick probe (already validated -> always-succeed). Two-phase: "forward" -> the lip pivot
	// over the edge, "down" -> the hang on the face. Set BEFORE the layered move ticks (see BeginMantle for the ordering).
	PublishMantleTargets(/*bDown*/ true);

	const float MontageLength = AnimInstance->Montage_Play(MantleDownSettings.MantleDownMontage, MantleDownSettings.MantleDownMontagePlayRate);
	if (MontageLength <= 0.0f)
	{
		return false;
	}

	FAnimMontageInstance* MontageInstance = AnimInstance->GetActiveInstanceForMontage(MantleDownSettings.MantleDownMontage);
	if (!MontageInstance)
	{
		return false;
	}
	// Disable only the MOVEMENT-facing root motion so this layered move is the single capsule driver (the visual root
	// snap stays; see BeginMantle).
	MontageInstance->PushDisableRootMotion();
	const float StartPosition = MontageInstance->GetPosition();

	TSharedPtr<FLayeredMove_AnimRootMotion> MantleDownMove = MakeShared<FLayeredMove_AnimRootMotion>();
	MantleDownMove->MontageState.Montage = MantleDownSettings.MantleDownMontage;
	MantleDownMove->MontageState.PlayRate = MantleDownSettings.MantleDownMontagePlayRate;
	MantleDownMove->MontageState.StartingMontagePosition = StartPosition;
	MantleDownMove->MontageState.CurrentPosition = StartPosition;
	MantleDownMove->DurationMs = ((MantleDownSettings.MantleDownMontage->GetPlayLength() - StartPosition) / FMath::Abs(MantleDownSettings.MantleDownMontagePlayRate)) * 1000.0f;
	// Zero the velocity handed to Climbing when the move ends, so there's no launch off the face.
	MantleDownMove->FinishVelocitySettings.FinishVelocityMode = ELayeredMoveFinishVelocityMode::SetVelocity;
	MantleDownMove->FinishVelocitySettings.SetVelocity = FVector::ZeroVector;
	// MixMode is OverrideAll from the struct constructor.

	AnchorMantleAtLip(/*bDown*/ true);
	QueueLayeredMove(MantleDownMove);

	// The hang target faces into the wall. Seed the climb plane from it and carry it with the lip until handoff.
	ClimbDominantSurfaceNormalCache = -MantleDownHangTransformCache.GetUnitAxis(EAxis::X);
	ClimbDominantSurfaceLocationCache = MantleDownHangTransformCache.GetLocation() - ClimbDominantSurfaceNormalCache * GetClimbStandoff();
	return true;
}
