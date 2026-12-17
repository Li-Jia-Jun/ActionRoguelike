// Fill out your copyright notice in the Description page of Project Settings.

// URogueCharacterMoverComponent, the TRAVERSALS RIDING A MOVING SKIN (Docs/climb/climb-moving-giant.md). A traversal moves the body
// to targets it keeps in world space, so on a moving skin it rides by carrying those targets, each with the skin at its own spot.
// The sustained climb's own ride (CarryClimbWithSkin, the limbs' shared carry and anchors) is in RogueCharacterMoverComponent.cpp.
//
//   the corner turn - AnchorCornerTurn / AnchorCornerTurnEnd: the skin points its spots ride - the start, the crease, the new face
//                     CarryCornerTurnWithSkin: their motions applied to the turn's state, the limbs and the capsule
//                     HandCornerTurnRideToClimb: the face it ends on handed to the climb
//                     DrawCornerTurnRide: game.climbing.DebugClimbRide
//   the mantles     - not yet: they still move to world-space targets (the ride drops for a mantle and starts again after it)

#include "RogueCharacterMoverComponent.h"

#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MoveLibrary/MovementUtils.h"
#include "RogueSkinAnchor.h"
#include "AI/Giant/RogueClimbSurfaceComponent.h"

// Defined in RogueCharacterMoverComponent.cpp.
extern TAutoConsoleVariable<bool> CVarClimbRidesSkin;
extern TAutoConsoleVariable<bool> CVarClimbingDebugRide;

namespace RogueTraversalRide
{
	// A pose rides the motion: its point moves, its orientation turns.
	void MoveTransform(const FRogueSkinMotion& Motion, FTransform& Transform)
	{
		Transform.SetLocation(Motion.MovePoint(Transform.GetLocation()));
		Transform.SetRotation(Motion.MoveRotation(Transform.GetRotation()));
	}

	// A corner as the pins read it rides rigidly: its line's point moves, its directions turn.
	void MoveCornerFrame(const FRogueSkinMotion& Motion, FRogueCornerTurnState::FCornerFrame& Frame)
	{
		Frame.Point = Motion.MovePoint(Frame.Point);
		Frame.Dir = Motion.MoveVector(Frame.Dir);
		for (int32 Face = 0; Face < 2; ++Face)
		{
			Frame.Normal[Face] = Motion.MoveVector(Frame.Normal[Face]);
			Frame.Away[Face] = Motion.MoveVector(Frame.Away[Face]);
		}
	}

	const TCHAR* SpotName(int32 Spot, bool bEndReady)
	{
		switch (Spot)
		{
		case RogueCornerRide::Start:  return TEXT("start");
		case RogueCornerRide::Crease: return TEXT("crease");
		default:                      return bEndReady ? TEXT("end") : TEXT("new face");
		}
	}
}

// ---------------------------------------------------------------------------------------------------------------------------------
// THE CORNER TURN
// ---------------------------------------------------------------------------------------------------------------------------------

void URogueCharacterMoverComponent::AnchorCornerTurn()
{
	for (FClimbSkinAnchor& Anchor : CornerTurnAnchors)
	{
		Anchor = FClimbSkinAnchor();
	}
	if (!CVarClimbRidesSkin.GetValueOnGameThread())
	{
		return;
	}
	const FRogueCornerTurnState& State = CornerTurn;

	// THE START: the climb's body anchor, handed over - the skin under the climb frame, read in this tick's pose (RefreshClimbSkinAnchors
	// ends the pre-sim tick; the turn begins in the sim after it).
	CornerTurnAnchors[RogueCornerRide::Start] = ClimbBodyAnchor;

	// THE CREASE: the skin at the corner line, at Mid's height - traced from Mid (in the open: the turn's body rests there) toward
	// the line, and on past it by the anchor reach: a rounded outer edge sits behind the line, a rounded inner crease in front of it.
	const FVector Mid = State.StrikeTarget[0].GetLocation();
	const FVector LineDir = State.CornerDirection.GetSafeNormal();
	const FVector LinePoint = State.CornerPoint + LineDir * FVector::DotProduct(Mid - State.CornerPoint, LineDir);
	const FVector Out = Mid - LinePoint;
	FClimbSkinAnchor& Crease = CornerTurnAnchors[RogueCornerRide::Crease];
	if (!Out.IsNearlyZero())
	{
		AnchorClimbPoint(LinePoint, Out.GetSafeNormal(), FMath::Max(Out.Size(), static_cast<double>(ClimbBodyAnchorReach)), Crease.Skin, Crease.bStatic);
	}

	// THE NEW FACE: where the probe's ball first rested on it - End's search starts there (FindCornerTurnEnd).
	FClimbSkinAnchor& NewFace = CornerTurnAnchors[RogueCornerRide::NewFace];
	AnchorClimbPoint(State.NewWallLocation, State.NewWallNormal, ClimbBodyAnchorReach, NewFace.Skin, NewFace.bStatic);

	for (const FClimbSkinAnchor& Anchor : CornerTurnAnchors)
	{
		EnsureClimbTicksAfter(Anchor.Skin.Surface.Get());
	}

	if (CVarClimbingDebugRide.GetValueOnGameThread())
	{
		auto Describe = [](const FClimbSkinAnchor& Anchor)
		{
			return Anchor.Skin.IsSet()
				? FString::Printf(TEXT("%s triangle %d"), *GetNameSafe(Anchor.Skin.Surface->GetOwner()), Anchor.Skin.Triangle)
				: FString(Anchor.bStatic ? TEXT("static ground") : TEXT("no skin found (rides the start's)"));
		};
		UE_LOG(LogTemp, Log, TEXT("[ClimbRide] corner turn rides: start %s | crease %s | new face %s"),
			*Describe(CornerTurnAnchors[RogueCornerRide::Start]), *Describe(Crease), *Describe(NewFace));
	}
}

void URogueCharacterMoverComponent::AnchorCornerTurnEnd()
{
	if (!CVarClimbRidesSkin.GetValueOnGameThread())
	{
		return;
	}
	// The End pose faces into the new face (CornerFacingQuat: forward = -its normal), the standoff off it: the skin under it.
	const FTransform& End = CornerTurn.StrikeTarget[1];
	const FVector Normal = -End.GetRotation().GetForwardVector();
	FClimbSkinAnchor Fresh;
	AnchorClimbPoint(End.GetLocation() - Normal * GetClimbStandoff(), Normal, ClimbBodyAnchorReach, Fresh.Skin, Fresh.bStatic);
	if (Fresh.Skin.IsSet() || Fresh.bStatic)
	{
		CornerTurnAnchors[RogueCornerRide::NewFace] = Fresh;
		EnsureClimbTicksAfter(Fresh.Skin.Surface.Get());
	}
	// A miss keeps the search point's: the same face, the end offset away.
}

void URogueCharacterMoverComponent::CarryCornerTurnWithSkin()
{
	using namespace RogueTraversalRide;

	USceneComponent* Updated = GetUpdatedComponent();
	FRogueCornerTurnState& State = CornerTurn;
	ClimbCarryVelocity = FVector::ZeroVector;
	if (!Updated)
	{
		return;
	}

	// Each spot's motion since last tick. A spot with no skin found under it rides the start's (the turn's spots are a stride or two
	// apart on one creature); one on static ground holds still.
	FRogueSkinMotion Motion[RogueCornerRide::Count];
	bool bMoves[RogueCornerRide::Count] = {};
	for (int32 Spot = 0; Spot < RogueCornerRide::Count; ++Spot)
	{
		if (CornerTurnAnchors[Spot].Skin.IsSet())
		{
			bMoves[Spot] = CornerTurnAnchors[Spot].Skin.Advance(Motion[Spot]);
		}
	}
	for (int32 Spot = RogueCornerRide::Start + 1; Spot < RogueCornerRide::Count; ++Spot)
	{
		const FClimbSkinAnchor& Anchor = CornerTurnAnchors[Spot];
		if (!Anchor.Skin.IsSet() && !Anchor.bStatic && bMoves[RogueCornerRide::Start])
		{
			Motion[Spot] = Motion[RogueCornerRide::Start];
			bMoves[Spot] = true;
		}
	}

	// THE LIMBS: each by its own hold, as in the climb (a hold with no skin found under it rides the crease, the turn's middle).
	CarryClimbLimbsWithSkin(bMoves[RogueCornerRide::Crease] ? &Motion[RogueCornerRide::Crease] : nullptr);

	bool bAnyMoved = false;
	for (int32 Spot = 0; Spot < RogueCornerRide::Count; ++Spot)
	{
		bMoves[Spot] &= !Motion[Spot].IsIdentity();
		bAnyMoved |= bMoves[Spot];
	}
	if (!bAnyMoved)
	{
		return;
	}

	// THE START: strike 1's start, and where its unwarped clip ends (the clip is played from the start, so it moves with it); the old
	// face (the climb resumes on it if the turn settles back; the inner corner's IK plane); the clip's own corner (also played from
	// the start).
	if (bMoves[RogueCornerRide::Start])
	{
		const FRogueSkinMotion& M = Motion[RogueCornerRide::Start];
		MoveTransform(M, State.StrikeStart[0]);
		MoveTransform(M, State.StrikeClipEnd[0]);
		State.OldWallLocation = M.MovePoint(State.OldWallLocation);
		State.OldWallNormal = M.MoveVector(State.OldWallNormal);
		MoveCornerFrame(M, State.ClipFrame);
	}

	// THE CREASE: Mid - strike 1's target and strike 2's start, with where strike 2's unwarped clip ends; the corner line End is
	// searched from; the live corner frame the clip's holds are mapped through; and End itself until it's found (it holds Mid's place).
	if (bMoves[RogueCornerRide::Crease])
	{
		const FRogueSkinMotion& M = Motion[RogueCornerRide::Crease];
		MoveTransform(M, State.StrikeTarget[0]);
		MoveTransform(M, State.StrikeStart[1]);
		MoveTransform(M, State.StrikeClipEnd[1]);
		if (!State.bEndReady)
		{
			MoveTransform(M, State.StrikeTarget[1]);
		}
		State.CornerPoint = M.MovePoint(State.CornerPoint);
		State.CornerDirection = M.MoveVector(State.CornerDirection);
		State.OldFaceNormalAtCorner = M.MoveVector(State.OldFaceNormalAtCorner);
		MoveCornerFrame(M, State.LiveFrame);
	}

	// THE NEW FACE: its plane (End's search starts there; the climb resumes on it; the inner corner's IK plane), and End once found.
	if (bMoves[RogueCornerRide::NewFace])
	{
		const FRogueSkinMotion& M = Motion[RogueCornerRide::NewFace];
		State.NewWallLocation = M.MovePoint(State.NewWallLocation);
		State.NewWallNormal = M.MoveVector(State.NewWallNormal);
		if (State.bEndReady)
		{
			MoveTransform(M, State.StrikeTarget[1]);
		}
	}

	// THE CAPSULE: where the strike now has it at this playhead - the same pose, its ends where the skin took them. Collision is off
	// in the turn (URogueCornerTurnMode::Activate), so it's moved, not swept. CheckForExternalMovement hands it to the sim as its
	// start, and the mode moves on from there.
	const int32 Strike = (State.Playhead <= State.RestTimes[1]) ? 0 : 1;
	const FTransform Pose = EvaluateCornerTurnStrike(Strike, State.Playhead);
	const FVector OldLocation = Updated->GetComponentLocation();
	const FQuat OldRotation = Updated->GetComponentQuat();
	FHitResult Hit(1.0f);
	UMovementUtils::TrySafeMoveUpdatedComponentNoMovementRecord(FMovingComponentSet(this), Pose.GetLocation() - OldLocation,
		Pose.GetRotation(), /*bSweep*/ false, Hit, ETeleportType::None);
	bClimbCarriedThisTick = true; // also tells the corner pins the corner moved (ResolveCornerPinPredicted maps their holds again)
	ClimbCarryRotation = (Updated->GetComponentQuat() * OldRotation.Inverse()).GetNormalized();
	if (LastPreSimDeltaSeconds > 0.0f)
	{
		ClimbCarryVelocity = (Updated->GetComponentLocation() - OldLocation) / LastPreSimDeltaSeconds;
	}

	// The body's world-space offsets turn with it: the weight shift easing out, the dead hang's, the camera's ease.
	for (FVector* Offset : { &BodyShiftWorld, &BodyShiftRate, &LastPublishedBodyShiftWorld, &DeadHangOffsetWorld, &DeadHangDropWorld, &ClimbCameraEase })
	{
		*Offset = ClimbCarryRotation.RotateVector(*Offset);
	}
}

void URogueCharacterMoverComponent::HandCornerTurnRideToClimb(bool bOntoNewFace)
{
	if (!CVarClimbRidesSkin.GetValueOnGameThread())
	{
		return;
	}

	// The face it ends on rides on as the climb's body, its skin read this tick: the climb's first carry measures from here, so no
	// tick goes without a ride (the climb then moves its body anchor on to the point under its frame). A face with no skin found
	// under it rode the start's.
	const FClimbSkinAnchor& Face = CornerTurnAnchors[bOntoNewFace ? RogueCornerRide::NewFace : RogueCornerRide::Start];
	ClimbBodyAnchor = (Face.Skin.IsSet() || Face.bStatic) ? Face : CornerTurnAnchors[RogueCornerRide::Start];
	for (FClimbSkinAnchor& Anchor : CornerTurnAnchors)
	{
		Anchor = FClimbSkinAnchor();
	}

	// THE CLIMBER'S OWN UP starts as the capsule's. The turn's poses are upright, but a skin that turned under them turned them too:
	// the climb keeps that roll (RefreshClimbUp; the settle takes it back as the body moves) rather than standing the body upright
	// under its holds in one tick. On static ground it's the face's own up: no roll.
	if (const USceneComponent* Updated = GetUpdatedComponent())
	{
		ClimbUp = Updated->GetComponentQuat().GetUpVector();
		bClimbUpValid = true;
	}
}

void URogueCharacterMoverComponent::DrawCornerTurnRide() const
{
#if ENABLE_DRAW_DEBUG
	UWorld* World = GetWorld();
	if (!CVarClimbingDebugRide.GetValueOnGameThread() || !World)
	{
		return;
	}
	// MAGENTA = the skin point a spot of the turn rides, labelled (start / crease / new face, then end); SILVER = a spot on static
	// ground or with no skin found under it (it rides the start's), at the spot itself. The limbs' holds as in the climb.
	const FRogueCornerTurnState& State = CornerTurn;
	const FVector Where[RogueCornerRide::Count] = {
		State.StrikeStart[0].GetLocation(), State.StrikeTarget[0].GetLocation(),
		State.bEndReady ? State.StrikeTarget[1].GetLocation() : State.NewWallLocation };
	for (int32 Spot = 0; Spot < RogueCornerRide::Count; ++Spot)
	{
		const FClimbSkinAnchor& Anchor = CornerTurnAnchors[Spot];
		const bool bSkin = Anchor.Skin.IsSet();
		const FVector At = bSkin ? Anchor.Skin.Frame.GetLocation() : Where[Spot];
		const FColor Color = bSkin ? FColor::Magenta : FColor::Silver;
		DrawDebugSphere(World, At, 5.0f, 8, Color, false, -1.0f, 0, 1.0f);
		DrawDebugString(World, At, FString::Printf(TEXT("%s: %s"), RogueTraversalRide::SpotName(Spot, State.bEndReady),
			bSkin ? *FString::Printf(TEXT("triangle %d"), Anchor.Skin.Triangle) : (Anchor.bStatic ? TEXT("static") : TEXT("rides the start's"))),
			nullptr, Color, -1.0f, false, 1.0f);
	}
	for (const FClimbSkinAnchor& Anchor : ClimbLimbAnchors)
	{
		if (Anchor.Skin.IsSet())
		{
			DrawDebugSphere(World, Anchor.Skin.Frame.GetLocation(), 3.0f, 6, FColor::Magenta, false, -1.0f, 0, 0.75f);
		}
		else if (Anchor.bStatic)
		{
			DrawDebugSphere(World, Anchor.AnchoredAt, 3.0f, 6, FColor::Silver, false, -1.0f, 0, 0.75f);
		}
	}
#endif
}
