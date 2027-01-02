// Fill out your copyright notice in the Description page of Project Settings.

// URogueCharacterMoverComponent, THE GET-UP RULE: a body lying on walkable ground holds there, and the next input stands it up
// (Docs/climb/get-up.md). One rule for every state no fixed clip owns - the climb (idle or moving) and a corner turn held at its
// rest; never a corner strike, a mantle or the get-up itself.
//
//   RefreshGetUpGround - lying or not (the hysteresis), from the pre-sim tick after the climb surface; lying, no climbing moves
//   ShouldBeginGetUp   - the verdict for this tick's input (URogueGetUpTransition)
//   BeginGetUp         - the start pose on the ground, the mesh held where the climb had it, the montage and its root motion
//   GetGetUpMeshEase   - that hold, eased out with the montage's own blend weight
//   GetGetUpClipStart  - the montage's first frame as authored: its root, its pelvis, the way it lies
//   StraightenGetUp    - once the clip has stood the body up on a slope, the slope eased out
//   FollowGetUpSurface - follow height and tilt under the root and take over the pelvis anchor once standing
//   EndGetUp           - the follow's summary as the get-up ends
//
// The get-up itself runs in URogueGetUpMode (RogueGetUpMode.cpp).

#include "RogueCharacterMoverComponent.h"

#include "RogueSharedGameplayTags.h"
#include "RogueGameTypes.h"
#include "RogueSurfaceQuery.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "Components/SkeletalMeshComponent.h"
#include "DefaultMovementSet/LayeredMoves/AnimRootMotionLayeredMove.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "MoverDataModelTypes.h"
#include "RogueClimbDebug.h"

namespace
{
	// The held pose and the first root-motion tick must agree on both the
	// heading and the pelvis position, even when the mesh rolls 180 degrees.
	FTransform PlaceGetUpMesh(const FTransform& RootFromLocked, const FVector& ClipPelvis, const FVector& ClipHead,
		const FVector& Normal, const FVector& Head, const FVector& PelvisWorld)
	{
		const FQuat ToWorld = FRotationMatrix::MakeFromZX(Normal, Head).ToQuat()
			* FRotationMatrix::MakeFromZX(FVector::UpVector, ClipHead).ToQuat().Inverse();
		return RootFromLocked * FTransform(ToWorld, PelvisWorld - ToWorld.RotateVector(ClipPelvis));
	}
}

bool URogueCharacterMoverComponent::IsGettingUp() const
{
	return HasGameplayTag(RogueSharedGameplayTags::Mover_Climb_GetUp, true);
}

bool URogueCharacterMoverComponent::TraceGetUpFloor(const FVector& Pelvis, const FVector& Normal, FHitResult& Hit) const
{
	const UWorld* World = GetWorld();
	const FVector Start = Pelvis + Normal * 10.0;
	const FVector End = Pelvis - Normal * (GetClimbStandoff() + Profile().Anchoring.ClimbBodyAnchorReach);
	return World && RogueSurfaceQuery::LineTraceSingle(World, Hit, Start, End, CLIMB_CHANNEL, ClimbQueryParams)
		&& !Hit.bStartPenetrating && !Hit.ImpactNormal.IsNearlyZero() && (Hit.ImpactNormal | GetUpDirection()) >= GetMantleWalkableDot();
}

UAnimMontage* URogueCharacterMoverComponent::SelectGetUpMontage(bool bFaceUp, const UPrimitiveComponent* Floor) const
{
	const FClimbGetUpSettings& Settings = Profile().GetUp;
	UAnimMontage* Crouch = bFaceUp ? Settings.FaceUpGetUpCrouchMontage.Get() : Settings.GetUpCrouchMontage.Get();
	// If the pelvis trace missed, the last climb support still carries the body.
	if (!Floor)
	{
		Floor = Cast<UPrimitiveComponent>(ClimbBodyAnchor.Ride.GetRiddenComponent());
	}
	if (Crouch && ShouldCrouchOnLanding(Floor))
	{
		return Crouch;
	}
	return bFaceUp ? Settings.FaceUpGetUpMontage.Get() : Settings.GetUpMontage.Get();
}

UAnimMontage* URogueCharacterMoverComponent::GetGetUpMontage() const
{
	if (ActiveGetUpMontage)
	{
		return ActiveGetUpMontage.Get();
	}
	return GroundReleaseMontage ? GroundReleaseMontage.Get() : Profile().GetUp.GetUpMontage.Get();
}

// Read the displayed torso on the release tick. The capsule faces into the
// surface on both landings, so it cannot tell a prone pose from a back landing.
bool URogueCharacterMoverComponent::SampleGroundLanding(const FVector& Normal, FVector& OutHead, FVector& OutPelvis, bool& bOutFaceUp) const
{
	const auto& Settings = Profile().GetUp;
	const auto& Limbs = Profile().LimbSetup;
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	if (!Mesh || !Mesh->GetAnimInstance()
		|| Mesh->GetBoneIndex(Settings.GetUpPelvisBoneName) == INDEX_NONE
		|| !Mesh->DoesSocketExist(Limbs.LeftHandRootBoneName) || !Mesh->DoesSocketExist(Limbs.RightHandRootBoneName))
	{
		return false;
	}
	const FVector Left = Mesh->GetSocketLocation(Limbs.LeftHandRootBoneName);
	const FVector Right = Mesh->GetSocketLocation(Limbs.RightHandRootBoneName);
	const FVector Pelvis = Mesh->GetBoneLocation(Settings.GetUpPelvisBoneName);
	const FVector Spine = (Left + Right) * 0.5 - Pelvis;
	const FVector Front = ((Right - Left) ^ Spine).GetSafeNormal();
	const FVector Head = FVector::VectorPlaneProject(Spine, Normal).GetSafeNormal();
	if (RogueClimbDebug::IsOn(CVarClimbingDebugGetUp))
	{
		UE_LOG(LogTemp, Log, TEXT("[ClimbGetUp] settled chest dot floor %.3f"), Front | Normal);
	}
	if (Head.IsZero() || Front.IsZero())
	{
		return false;
	}
	OutHead = Head;
	OutPelvis = Pelvis;
	bOutFaceUp = (Front | Normal) > 0. && Settings.FaceUpGetUpMontage != nullptr;
	return true;
}

// A fresh press starts the release. Blend the loaded arms into frame zero
// before root motion takes over. No montage is active during the ground hold.
bool URogueCharacterMoverComponent::BeginGroundGripRelease(const FTransform& Capsule, const FVector& Floor, bool bFaceUp)
{
	// The sampled ground hold gives a point, but the tag lives on its supporting component or owner.
	const FVector Normal = -Capsule.GetUnitAxis(EAxis::X);
	FHitResult GroundHit;
	const bool bHit = TraceGetUpFloor(Floor, Normal, GroundHit);
	UAnimMontage* Montage = SelectGetUpMontage(bFaceUp, bHit ? GroundHit.GetComponent() : nullptr);
	UAnimInstance* Anim = CacheOwnerCharacter->GetMesh()->GetAnimInstance();
	FTransform Root;
	FVector Pelvis, Head;
	if (!Anim || !GetGetUpClipStart(Montage, Root, Pelvis, Head) || Head.IsZero()
		|| Anim->Montage_Play(Montage, Profile().GetUp.GetUpMontagePlayRate) <= 0.f)
	{
		return false;
	}
	Anim->Montage_Pause(Montage);
	const FTransform Mesh = PlaceGetUpMesh(Root, Pelvis, Head, Normal, Capsule.GetUnitAxis(EAxis::Z), Floor + Normal * Pelvis.Z);
	GroundReleaseMeshOffset = GetBaseVisualComponentTransform().Inverse() * Mesh * Capsule.Inverse();
	GroundReleaseMontage = Montage;
	return true;
}

void URogueCharacterMoverComponent::CancelGroundGripRelease()
{
	if (!GroundReleaseMontage) { return; }
	USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	if (UAnimInstance* Anim = Mesh ? Mesh->GetAnimInstance() : nullptr)
	{
		Anim->Montage_Stop(Profile().ForcedHang.RestGripBlendTime, GroundReleaseMontage);
	}
	GroundReleaseMontage = nullptr;
	ClimbMeshEase = FTransform::Identity;
}

void URogueCharacterMoverComponent::RefreshGetUpGround()
{
	const auto& GetUpSettings = Profile().GetUp;
	// THE SURFACE THE BODY LIES AGAINST, where the rule applies: the climb frame's, or at a corner turn's rest the crease's bisector
	// (Mid's pose faces into it). Anywhere else - a strike, a mantle, the get-up itself, off the climb - nothing lies. With no get-up
	// clip there's no lying at all: a walkable climb frame ends the climb, as before.
	FVector Normal = FVector::ZeroVector;
	if (GetUpSettings.GetUpMontage && !HasForcedHangCatch())
	{
		if (IsClimbing() && bClimbFrameValid)
		{
			Normal = ClimbFrameNormal;
		}
		else if (IsCornerTurnHolding())
		{
			Normal = -CornerTurn.StrikeTarget[0].GetRotation().GetForwardVector();
		}
	}
	Normal = Normal.GetSafeNormal();
	GetUpGroundNormal = Normal;

	// LYING: the slope within GetUpLieSlopeDegrees for GetUpLieSettleSeconds; no longer once it passes the walkable limit.
	const bool bWasLying = bLyingOnGround;
	const double UpDot = Normal.IsZero() ? -1.0 : FVector::DotProduct(Normal, GetUpDirection());
	if (Normal.IsZero())
	{
		bLyingOnGround = false;
		GetUpLieSinceMs = -1.0;
	}
	else if (bLyingOnGround)
	{
		if (UpDot < GetMantleWalkableDot())
		{
			bLyingOnGround = false;
			GetUpLieSinceMs = -1.0;
		}
	}
	else if (UpDot >= FMath::Cos(FMath::DegreesToRadians(static_cast<double>(GetUpSettings.GetUpLieSlopeDegrees))))
	{
		if (GetUpLieSinceMs < 0.0)
		{
			GetUpLieSinceMs = LastPreSimTimeMs;
		}
		bLyingOnGround = LastPreSimTimeMs - GetUpLieSinceMs >= GetUpSettings.GetUpLieSettleSeconds * 1000.0;
	}
	else
	{
		GetUpLieSinceMs = -1.0;
	}

	if (GroundReleaseMontage && !IsGettingUp() && !bLyingOnGround && ForcedHang.Destination != EHangReturn::Ground)
	{
		CancelGroundGripRelease();
	}

	// Lying, the climb holds the ground: no climbing moves on it - the next input gets up instead.
	if (bLyingOnGround && IsClimbing())
	{
		bCanMoveOnWall = false;
	}

	const double SlopeDegrees = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(UpDot, -1.0, 1.0)));
	if (bLyingOnGround != bWasLying && RogueClimbDebug::IsOn(CVarClimbingDebugGetUp))
	{
		UE_LOG(LogTemp, Log, TEXT("[ClimbGetUp] %s (slope %.0f deg)"),
			bLyingOnGround ? TEXT("lying on the ground - the next input gets up") : TEXT("off the ground"), SlopeDegrees);
	}
#if ENABLE_DRAW_DEBUG
	const USceneComponent* Updated = GetUpdatedComponent();
	if (bLyingOnGround && Updated && GetWorld() && RogueClimbDebug::IsOn(CVarClimbingDebugGetUp))
	{
		DrawDebugString(GetWorld(), Updated->GetComponentLocation() + Normal * 40.0, FString::Printf(TEXT("lying: slope %.0f deg - any input gets up"),
			SlopeDegrees), nullptr, FColor::Cyan, 0.0f, false, 1.0f);
	}
#endif
}

bool URogueCharacterMoverComponent::ShouldBeginGetUp(const FMoverInputCmdContext& InputCmd) const
{
	// Lying, in a state the rule covers (the climb, a corner turn's rest), with a clip to play: any stick push - a held one too, so
	// climbing onto a flat top flows straight into the get-up - or jump, which on the ground has nowhere to let go to.
	if (!bLyingOnGround || !GetGetUpMontage() || !(IsClimbing() || IsCornerTurnHolding()) || !CacheOwnerCharacter || !CacheOwnerCharacter->GetMesh())
	{
		return false;
	}
	const FCharacterDefaultInputs* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	// The grip release already consumed the press that started its blend.
	return GroundReleaseMontage || (Inputs && Inputs->bIsJumpJustPressed) || !GetClimbStickHeading(InputCmd).IsZero();
}

bool URogueCharacterMoverComponent::BeginGetUp()
{
	USceneComponent* Updated = GetUpdatedComponent();
	USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	const FVector BodyNormal = GetUpGroundNormal;
	if (!Updated || !AnimInstance || BodyNormal.IsZero())
	{
		return false;
	}
	const bool bBodyPelvis = Mesh->GetBoneIndex(Profile().GetUp.GetUpPelvisBoneName) != INDEX_NONE;
	const FVector BodyPelvis = bBodyPelvis ? Mesh->GetBoneLocation(Profile().GetUp.GetUpPelvisBoneName) : Mesh->GetComponentLocation();

	// THE GROUND the get-up stands on: the real surface under the pelvis - traced into it along the body's plane's normal, from a
	// little above the pelvis to the standoff and the anchor reach past it. Not the body's plane itself: that's the climb frame, the
	// surface along the body's whole column from the feet to the hands, eased - on a slope that curves (a crest, feet still on the
	// steeper part) it isn't the ground under the pelvis. A ground that isn't walkable there, or no hit: the body's plane (walkable:
	// the body lies on it).
	FVector N = BodyNormal;
	FVector GroundPoint = FVector::ZeroVector;
	FHitResult GroundHit;
	const bool bGroundTraced = TraceGetUpFloor(BodyPelvis, BodyNormal, GroundHit);
	if (bGroundTraced)
	{
		N = GroundHit.ImpactNormal.GetSafeNormal();
		GroundPoint = GroundHit.ImpactPoint;
	}

	// A grip release has already blended to frame zero. Resume exactly that clip.
	UAnimMontage* Montage = GroundReleaseMontage ? GroundReleaseMontage.Get()
		: SelectGetUpMontage(false, bGroundTraced ? GroundHit.GetComponent() : nullptr);
	if (!Montage)
	{
		return false;
	}

	// THE WAY THE HEAD POINTS along the ground - the capsule's up while the climb lies the body along it (bAlignToClimbSurface);
	// else the climber's up, or the capsule's forward, laid on it.
	const FQuat OldRotation = Updated->GetComponentQuat();
	FVector Head = FVector::VectorPlaneProject(OldRotation.GetUpVector(), N).GetSafeNormal();
	if (Head.IsZero())
	{
		Head = GetClimbWallUp(N);
	}
	if (Head.IsZero() || FMath::Abs(FVector::DotProduct(Head, N)) > 0.99)
	{
		Head = FVector::VectorPlaneProject(OldRotation.GetForwardVector(), N).GetSafeNormal();
	}
	if (Head.IsZero())
	{
		return false;
	}

	// THE CLIP'S FIRST FRAME, PUT ON THE GROUND. As authored it lies on a floor (its XY plane) along a way from the pelvis to the head,
	// the pelvis some height above the floor - lying down either by its pose over an upright root, or by its root itself (Y down, Z
	// along the body: the climb's own way, whose root motion then stands the capsule up). ClipToWorld turns the clip's floor onto the
	// ground (its Z -> n) and its head's way onto the body's, and puts its pelvis where the body's is along the ground, at the clip's
	// own height above it: the clip stands up on the real ground, not floating or sunk (the climb held the body at its standoff). The
	// mesh then shows the authored pose there: mesh = root-from-locked x ClipToWorld (the montage draws the pose with its root where
	// it locks it, GetGetUpClipStart).
	const FTransform MeshRelative = GetBaseVisualComponentTransform();
	FTransform RootFromLocked = FTransform::Identity;
	FVector ClipPelvis = FVector::ZeroVector;
	FVector ClipHead = FVector::ZeroVector;
	const bool bClipStart = GetGetUpClipStart(Montage, RootFromLocked, ClipPelvis, ClipHead);
	if (!bClipStart || ClipHead.IsZero())
	{
		// Unreadable: an upright root, lying along the mesh's own forward (the capsule's forward, in the mesh's space).
		RootFromLocked = FTransform::Identity;
		ClipHead = FVector::VectorPlaneProject(MeshRelative.InverseTransformVectorNoScale(FVector::ForwardVector), FVector::UpVector).GetSafeNormal();
	}
	const FVector PelvisOnGround = bGroundTraced ? BodyPelvis - N * FVector::DotProduct(BodyPelvis - GroundPoint, N) + N * ClipPelvis.Z : BodyPelvis;
	const FTransform MeshWanted = PlaceGetUpMesh(RootFromLocked, ClipPelvis, ClipHead, N, Head, PelvisOnGround);

	// The capsule the mesh hangs that way from (mesh = MeshRelative x capsule).
	const FVector Scale = Updated->GetComponentScale();
	const FQuat Frame = (MeshWanted.GetRotation() * MeshRelative.GetRotation().Inverse()).GetNormalized();
	const FVector Location = MeshWanted.GetLocation() - Frame.RotateVector(Scale * MeshRelative.GetLocation());

	// THE MESH, HELD WHERE THE CLIMB HAD IT. The capsule goes onto the ground at once, but the pose that shows as the montage blends in
	// is still the climb's, and the mesh moves under it: the clip's first frame is put so its pelvis is the body's, and its root sits
	// elsewhere relative to the pelvis than the climb clips' (a get-up's root at the toes, the climb's ~30 cm past the feet) - plus the
	// small turn from the body's plane onto the ground's. So the mesh keeps its old world transform (a visual offset on the capsule,
	// the climb's root ease) and eases into its new place with the montage's own blend weight (GetGetUpMeshEase): the climb pose at
	// weight 0 where it was, the clip at full weight where it lies. For a move this keeps the pelvis still through the whole blend; a
	// big turn (a clip lying by its pose turns the mesh 90 deg) would bulge mid-blend. The get-up's own hand-off: nothing in the AnimBP.
	// mesh = base x ease x capsule, so ease = base^-1 x old mesh x capsule^-1.
	const FTransform MeshOld = Mesh->GetComponentTransform();
	const FTransform EaseStart = MeshRelative.Inverse() * MeshOld * FTransform(Frame, Location, Scale).Inverse();

	// THE MONTAGE, for the pose, and its root motion as a layered move, for the capsule (as BeginMantle, which says why each step).
	AnimInstance->SetRootMotionMode(ERootMotionMode::RootMotionFromMontagesOnly);
	const float PlayRate = Profile().GetUp.GetUpMontagePlayRate;
	if (GroundReleaseMontage && AnimInstance->Montage_IsActive(Montage))
	{
		AnimInstance->Montage_SetPlayRate(Montage, PlayRate);
		AnimInstance->Montage_Resume(Montage);
	}
	else if (AnimInstance->Montage_Play(Montage, PlayRate) <= 0.0f)
	{
		return false;
	}
	FAnimMontageInstance* MontageInstance = AnimInstance->GetActiveInstanceForMontage(Montage);
	if (!MontageInstance)
	{
		return false;
	}
	MontageInstance->PushDisableRootMotion();
	const float StartPosition = MontageInstance->GetPosition();
	TSharedPtr<FLayeredMove_AnimRootMotion> GetUpMove = MakeShared<FLayeredMove_AnimRootMotion>();
	GetUpMove->MontageState.Montage = Montage;
	GetUpMove->MontageState.PlayRate = PlayRate;
	GetUpMove->MontageState.StartingMontagePosition = StartPosition;
	GetUpMove->MontageState.CurrentPosition = StartPosition;
	GetUpMove->DurationMs = ((Montage->GetPlayLength() - StartPosition) / FMath::Abs(PlayRate)) * 1000.0f;
	// Zero the velocity handed to Walking when the move ends: no launch or skate as the body stands.
	GetUpMove->FinishVelocitySettings.FinishVelocityMode = ELayeredMoveFinishVelocityMode::SetVelocity;
	GetUpMove->FinishVelocitySettings.SetVelocity = FVector::ZeroVector;
	ActiveGetUpMontage = Montage;
	QueueLayeredMove(GetUpMove);
	GetUpSurfaceTotalGap = 0.0;
	GetUpSurfaceMaxStep = 0.0;

	// Start on the same contact used to place the clip. The root can be over the edge while prone.
	// A miss keeps the climb's last support, but a confirmed static floor ends the previous ride.
	const FClimbRideAnchor PreviousSupport = ClimbBodyAnchor;
	ResetClimbSkinAnchors();
	if (bGroundTraced)
	{
		ClimbBodyAnchor.bStatic = !ClimbBodyAnchor.Ride.SetFromHit(GroundHit);
	}
	else
	{
		ClimbBodyAnchor = PreviousSupport;
	}
	EnsureClimbTicksAfter(ClimbBodyAnchor.Ride);
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
	{
		UE_LOG(LogTemp, Log, TEXT("[ClimbRide] get-up ground (%s): %s"),
			bGroundTraced ? TEXT("pelvis") : TEXT("previous support"),
			ClimbBodyAnchor.bStatic ? TEXT("static") : *ClimbBodyAnchor.Ride.Describe());
	}

	// The capsule goes onto the ground on the get-up mode's first tick (ConsumeGetUpStart), this frame; the clip's floor is the
	// ground's, until StraightenGetUp eases its slope out.
	GetUpStartPose = FTransform(Frame, Location);
	bGetUpStartPending = true;
	GetUpFloorNormal = N;
	GetUpMeshEaseStart = EaseStart;
	ClimbMeshEase = EaseStart; // from this frame (HandlePostFinalize keeps it on the montage's weight)

	// The camera boom's origin rides the capsule: it keeps its world spot and eases over, as in the climb's own capsule hand-offs.
	FVector BoomLocal = ClimbCameraBoomBaseLocation;
	if (Profile().Capsule.bClimbCameraKeepsWalkingHeight)
	{
		BoomLocal.Z -= bClimbCapsuleShiftPending ? PendingClimbCapsuleShift : ClimbCapsuleShift;
	}
	AddClimbVisualEase(FTransform::Identity, (Updated->GetComponentLocation() + OldRotation.RotateVector(BoomLocal)) - (Location + Frame.RotateVector(BoomLocal)));

	if (RogueClimbDebug::IsOn(CVarClimbingDebugGetUp))
	{
		const auto SlopeOf = [this](const FVector& Normal) { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Normal, GetUpDirection()), -1.0, 1.0))); };
		UE_LOG(LogTemp, Log, TEXT("[ClimbGetUp] getting up with %s: ground slope %.0f deg (%s; the body's plane %.0f deg), the capsule turned %.0f deg, moved %.0f cm; %s"), *Montage->GetName(),
			SlopeOf(N), bGroundTraced ? TEXT("under the pelvis") : TEXT("the body's plane - nothing walkable traced under the pelvis"), SlopeOf(BodyNormal),
			FMath::RadiansToDegrees(OldRotation.AngularDistance(Frame)), FVector::Dist(Updated->GetComponentLocation(), Location),
			bClipStart ? *FString::Printf(TEXT("the clip's first frame: its %s %.0f cm above its floor (lying: about 10-30), its root turned %.0f deg from where the montage locks it (about 90: it lies down by its root, and its root motion stands the capsule up)"),
				*Profile().GetUp.GetUpPelvisBoneName.ToString(), ClipPelvis.Z, FMath::RadiansToDegrees(RootFromLocked.GetRotation().AngularDistance(FQuat::Identity)))
				: TEXT("couldn't read the clip's first frame - taken as lying over an upright root, along the mesh's forward"));
	}
	return true;
}

FTransform URogueCharacterMoverComponent::GetGetUpMeshEase() const
{
	const UAnimMontage* Montage = GetGetUpMontage();
	// The montage's own blend weight (its Blend In: a crossfade, so it rises over the blend time). Gone - or past its blend - none.
	const USkeletalMeshComponent* Mesh = CacheOwnerCharacter ? CacheOwnerCharacter->GetMesh() : nullptr;
	const UAnimInstance* AnimInstance = Mesh ? Mesh->GetAnimInstance() : nullptr;
	const FAnimMontageInstance* Instance = (AnimInstance && Montage) ? AnimInstance->GetActiveInstanceForMontage(Montage) : nullptr;
	const float Weight = Instance ? FMath::Clamp(Instance->GetWeight(), 0.0f, 1.0f) : 1.0f;
	if (Weight >= 1.0f)
	{
		return FTransform::Identity;
	}
	const float Keep = 1.0f - Weight;
	return FTransform(FQuat::Slerp(FQuat::Identity, GetUpMeshEaseStart.GetRotation(), Keep).GetNormalized(), GetUpMeshEaseStart.GetTranslation() * Keep);
}

bool URogueCharacterMoverComponent::ConsumeGetUpStart(FTransform& OutStart)
{
	if (!bGetUpStartPending)
	{
		return false;
	}
	bGetUpStartPending = false;
	OutStart = GetUpStartPose;
	return true;
}

bool URogueCharacterMoverComponent::GetGetUpClipStart(const UAnimMontage* Montage, FTransform& OutRootFromLocked, FVector& OutPelvis, FVector& OutHeadDir) const
{
	const auto& GetUpSettings = Profile().GetUp;
	OutRootFromLocked = FTransform::Identity;
	OutPelvis = FVector::ZeroVector;
	OutHeadDir = FVector::ZeroVector;
	if (!Montage || Montage->SlotAnimTracks.IsEmpty() || Montage->SlotAnimTracks[0].AnimTrack.AnimSegments.IsEmpty())
	{
		return false;
	}
	const FAnimSegment& Segment = Montage->SlotAnimTracks[0].AnimTrack.AnimSegments[0];
	const UAnimSequence* Sequence = Cast<UAnimSequence>(Segment.GetAnimReference());
	const USkeleton* Skeleton = Sequence ? Sequence->GetSkeleton() : nullptr;
	if (!Skeleton)
	{
		return false;
	}
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	const int32 PelvisBone = RefSkeleton.FindBoneIndex(GetUpSettings.GetUpPelvisBoneName);
	if (PelvisBone == INDEX_NONE || RefSkeleton.GetNum() == 0)
	{
		return false;
	}

	// A bone as authored at the montage's first frame: its transforms up the chain, the root's included.
	const FAnimExtractContext Context(static_cast<double>(Segment.AnimStartTime));
	auto Authored = [&](int32 Bone)
	{
		FTransform InClip = FTransform::Identity;
		for (; Bone != INDEX_NONE; Bone = RefSkeleton.GetParentIndex(Bone))
		{
			FTransform Local;
			Sequence->GetBoneTransform(Local, FSkeletonPoseBoneIndex(Bone), Context, /*bUseRawData*/ false);
			InClip = InClip * Local;
		}
		return InClip;
	};
	const FTransform Root = Authored(0);

	// Where the montage locks the root while it plays (RootMotionRootLock): it draws the pose relative to its root from there, and
	// the root's own motion goes to the capsule.
	FTransform Locked = FTransform::Identity;
	switch (Sequence->RootMotionRootLock)
	{
	case ERootMotionRootLock::RefPose:
		Locked = RefSkeleton.GetRefBonePose()[0];
		break;
	case ERootMotionRootLock::AnimFirstFrame:
		Sequence->GetBoneTransform(Locked, FSkeletonPoseBoneIndex(0), FAnimExtractContext(0.0), /*bUseRawData*/ false);
		break;
	default:
		break; // Zero: the origin
	}
	OutRootFromLocked = Locked.Inverse() * Root;

	OutPelvis = Authored(PelvisBone).GetLocation();
	const int32 HeadBone = RefSkeleton.FindBoneIndex(GetUpSettings.GetUpHeadBoneName);
	if (HeadBone != INDEX_NONE)
	{
		OutHeadDir = FVector::VectorPlaneProject(Authored(HeadBone).GetLocation() - OutPelvis, FVector::UpVector).GetSafeNormal();
	}
	return true;
}

void URogueCharacterMoverComponent::StraightenGetUp(float DeltaSeconds)
{
	const auto& GetUpSettings = Profile().GetUp;
	USceneComponent* Updated = GetUpdatedComponent();
	if (!Updated || GetUpSettings.GetUpUprightBlendSpeed <= 0.0f || DeltaSeconds <= 0.0f || GetUpFloorNormal.IsZero())
	{
		return;
	}

	// Only once the clip has stood the body up on its floor (a clip that lies down by its root stands the capsule up by its root
	// motion): straightening a body that still lies would lift it off the slope.
	if (!IsGetUpStanding())
	{
		return;
	}
	const FQuat Remaining = FQuat::FindBetweenNormals(GetUpFloorNormal, GetUpDirection());
	if (Remaining.AngularDistance(FQuat::Identity) < 1.e-3)
	{
		return;
	}

	// The slope eased out about the mesh's root - the feet on the floor - so they stay put.
	const FQuat Step = FQuat::Slerp(FQuat::Identity, Remaining, FMath::Clamp(DeltaSeconds * GetUpSettings.GetUpUprightBlendSpeed, 0.0f, 1.0f));
	const FTransform Capsule = Updated->GetComponentTransform();
	const FVector Pivot = (GetBaseVisualComponentTransform() * Capsule).GetLocation();
	Updated->SetWorldLocationAndRotation(Pivot + Step.RotateVector(Capsule.GetLocation() - Pivot), (Step * Capsule.GetRotation()).GetNormalized(),
		/*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);
	GetUpFloorNormal = Step.RotateVector(GetUpFloorNormal).GetSafeNormal();
}

bool URogueCharacterMoverComponent::IsGetUpStanding() const
{
	constexpr double StandingDegrees = 30.0;
	const USceneComponent* Updated = GetUpdatedComponent();
	return Updated && !GetUpFloorNormal.IsZero()
		&& FVector::DotProduct(Updated->GetUpVector(), GetUpFloorNormal) >= FMath::Cos(FMath::DegreesToRadians(StandingDegrees));
}

void URogueCharacterMoverComponent::FollowGetUpSurface(float DeltaSeconds)
{
	const auto& GetUpSettings = Profile().GetUp;
	USceneComponent* Updated = GetUpdatedComponent();
	const UWorld* World = GetWorld();
	const FVector N = GetUpFloorNormal;
	if (!Updated || !World || N.IsZero())
	{
		return;
	}

	// THE SURFACE UNDER THE ROOT - the clip's floor contact - traced along the floor's normal, from a reach above it to a reach below.
	// Only a walkable one: a root over an edge or a steep patch keeps the floor it has.
	constexpr double Reach = 50.0;
	const FVector Root = (GetBaseVisualComponentTransform() * Updated->GetComponentTransform()).GetLocation();
	FHitResult Hit;
	if (!RogueSurfaceQuery::LineTraceSingle(World, Hit, Root + N * Reach, Root - N * Reach, CLIMB_CHANNEL, ClimbQueryParams) || Hit.bStartPenetrating
		|| FVector::DotProduct(Hit.ImpactNormal, GetUpDirection()) < GetMantleWalkableDot())
	{
		return;
	}

	// Once the weight is on the feet, use the existing root hit for the next tick's carry.
	// A rigid component moves as one piece. On a deforming surface follow the triangle under the feet.
	const bool bStanding = IsGetUpStanding();
	if (bStanding && Hit.GetComponent() != ClimbBodyAnchor.Ride.Component.Get())
	{
		const USceneComponent* Previous = ClimbBodyAnchor.Ride.GetRiddenComponent();
		ClimbBodyAnchor.bStatic = !ClimbBodyAnchor.Ride.SetFromHit(Hit);
		if (ClimbBodyAnchor.Ride.GetRiddenComponent() != Previous)
		{
			EnsureClimbTicksAfter(ClimbBodyAnchor.Ride);
		}
	}

	// (1) HEIGHT: the capsule moved along the floor's normal until the root is on the surface. The clip's root steps along the floor's
	// plane each tick, so its straight line becomes the surface's curve - a convex one falls away from it by about d^2 / 2R after a
	// travel d (radius R), which no fixed lift fits. Moved, not swept (collision is off in the get-up).
	const double Gap = FVector::DotProduct(Root - Hit.ImpactPoint, N);
	GetUpSurfaceTotalGap += Gap;
	GetUpSurfaceMaxStep = FMath::Max(GetUpSurfaceMaxStep, FMath::Abs(Gap));
	const FVector RootOnSurface = Root - N * Gap;
	FVector Location = Updated->GetComponentLocation() - N * Gap;
	FQuat Rotation = Updated->GetComponentQuat();

	// (2) TILT, while the body hasn't stood up on its floor yet (StraightenGetUp owns the tilt from then): the floor's normal eased
	// toward the surface's under the root, the capsule turned about the root - its first frame's floor came from the ground under the
	// pelvis, a metre from the root, and a faceted surface's normals jump.
	const FVector SurfaceNormal = Hit.ImpactNormal.GetSafeNormal();
	if (!bStanding && GetUpSettings.GetUpSurfaceTurnSpeed > 0.0f && DeltaSeconds > 0.0f && !SurfaceNormal.IsZero())
	{
		const FQuat Step = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenNormals(N, SurfaceNormal), FMath::Clamp(DeltaSeconds * GetUpSettings.GetUpSurfaceTurnSpeed, 0.0f, 1.0f));
		Location = RootOnSurface + Step.RotateVector(Location - RootOnSurface);
		Rotation = (Step * Rotation).GetNormalized();
		GetUpFloorNormal = Step.RotateVector(N).GetSafeNormal();
	}
	Updated->SetWorldLocationAndRotation(Location, Rotation, /*bSweep*/ false, nullptr, ETeleportType::TeleportPhysics);

#if ENABLE_DRAW_DEBUG
	if (RogueClimbDebug::IsOn(CVarClimbingDebugGetUp))
	{
		// CYAN = the surface point the root is kept on, the floor's normal there.
		DrawDebugPoint(World, Hit.ImpactPoint, 8.0f, FColor::Cyan, false, -1.0f);
		DrawDebugLine(World, Hit.ImpactPoint, Hit.ImpactPoint + GetUpFloorNormal * 30.0, FColor::Cyan, false, -1.0f, 0, 1.0f);
	}
#endif
}

void URogueCharacterMoverComponent::EndGetUp()
{
	ActiveGetUpMontage = nullptr;
	GroundReleaseMontage = nullptr;
	if (!GetUpFloorNormal.IsZero() && RogueClimbDebug::IsOn(CVarClimbingDebugGetUp))
	{
		UE_LOG(LogTemp, Log, TEXT("[ClimbGetUp] done: the root followed the surface - moved %+.1f cm off the clip's flat floor in all, %.1f cm in its largest tick"),
			-GetUpSurfaceTotalGap, GetUpSurfaceMaxStep);
	}
	GetUpFloorNormal = FVector::ZeroVector;
	ResetClimbSkinAnchors(); // Walking owns any movement base from here.
}
