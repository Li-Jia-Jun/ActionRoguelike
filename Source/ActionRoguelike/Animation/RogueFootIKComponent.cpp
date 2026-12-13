// Fill out your copyright notice in the Description page of Project Settings.

#include "Animation/RogueFootIKComponent.h"
#include "RogueSurfaceQuery.h"
#include "Components/SkeletalMeshComponent.h"
#include "CollisionQueryParams.h"
#include "DrawDebugHelpers.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "MoverComponent.h"
#include "MoverTypes.h"


namespace
{
	TAutoConsoleVariable<int32> CVarDebugFootIK(
		TEXT("game.anim.DebugFootIK"), 0,
		TEXT("Ground foot IK (URogueFootIKComponent): 1 = draw each foot's trace (green = ground found, red = none), the ground's\n")
		TEXT("normal (blue), the eased foot height (yellow) and the pelvis drop (magenta), with the numbers over the character."),
		ECVF_Cheat);

	/** Exponential ease toward a target at Speed (1/s); 0 = jump straight there. */
	float EaseAlpha(float Speed, float DeltaTime)
	{
		return Speed > 0.0f ? 1.0f - FMath::Exp(-Speed * DeltaTime) : 1.0f;
	}
}


URogueFootIKComponent::URogueFootIKComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}


void URogueFootIKComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	const ACharacter* Character = Cast<ACharacter>(Owner);
	Mesh = Character ? Character->GetMesh() : Owner->FindComponentByClass<USkeletalMeshComponent>();
	Mover = Owner->FindComponentByClass<UMoverComponent>();

	if (!Mesh)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: URogueFootIKComponent found no skeletal mesh on %s; foot IK is off."), *GetName(), *GetNameSafe(Owner));
		SetComponentTickEnabled(false);
		return;
	}

	// The AnimBP reads the outputs while the mesh ticks: make that wait for this frame's values.
	Mesh->AddTickPrerequisiteComponent(this);
}


bool URogueFootIKComponent::IsGrounded() const
{
	if (Mover)
	{
		return Mover->HasGameplayTag(Mover_IsOnGround, true);
	}
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	const UCharacterMovementComponent* Movement = Character ? Character->GetCharacterMovement() : nullptr;
	return Movement && Movement->IsMovingOnGround();
}


void URogueFootIKComponent::TraceFoot(FName Bone, const FVector& Root, const FVector& Up, float& OutHeight, FQuat& OutTilt, FFootState& Debug) const
{
	OutHeight = 0.0f;
	OutTilt = FQuat::Identity;
	Debug.bHit = false;

	if (Mesh->GetBoneIndex(Bone) == INDEX_NONE)
	{
		return;
	}

	// Last frame's foot, moved onto the root plane: only where it is horizontally matters, so the IK can't feed back.
	const FVector Foot = Mesh->GetSocketLocation(Bone);
	const FVector OnRootPlane = Foot - Up * FVector::DotProduct(Foot - Root, Up);
	Debug.TraceStart = OnRootPlane + Up * TraceAbove;
	Debug.TraceEnd = OnRootPlane - Up * TraceBelow;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(RogueFootIK), false, GetOwner());
	FHitResult Hit;
	if (!RogueSurfaceQuery::LineTraceSingle(GetWorld(), Hit, Debug.TraceStart, Debug.TraceEnd, TraceChannel, Params) || Hit.bStartPenetrating)
	{
		return; // nothing under the foot within reach (or the trace began inside something): the clip's foot stays
	}

	Debug.bHit = true;
	Debug.HitPoint = Hit.ImpactPoint;
	Debug.HitNormal = Hit.ImpactNormal;

	OutHeight = FMath::Clamp(float(FVector::DotProduct(Hit.ImpactPoint - Root, Up)), -TraceBelow, TraceAbove);

	const FVector Normal = Hit.ImpactNormal.GetSafeNormal();
	if (FVector::DotProduct(Normal, Up) <= UE_KINDA_SMALL_NUMBER)
	{
		return; // a face that doesn't face up: height only
	}
	FQuat Tilt = FQuat::FindBetweenNormals(Up, Normal);
	FVector Axis;
	float Angle = 0.0f;
	Tilt.ToAxisAndAngle(Axis, Angle);
	const float MaxAngle = FMath::DegreesToRadians(MaxFootTiltDegrees);
	if (Angle > MaxAngle)
	{
		Tilt = FQuat(Axis, MaxAngle);
	}
	OutTilt = Tilt;
}


void URogueFootIKComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!Mesh)
	{
		return;
	}

	const FVector Up = Mover ? Mover->GetUpDirection() : Mesh->GetUpVector();
	const FVector Root = Mesh->GetComponentLocation();

	// Targets: the ground under each foot while on the ground, nothing otherwise (everything eases back to the clip).
	float LeftTarget = 0.0f;
	float RightTarget = 0.0f;
	FQuat LeftTilt = FQuat::Identity;
	FQuat RightTilt = FQuat::Identity;
	bGrounded = IsGrounded();
	if (bGrounded)
	{
		TraceFoot(LeftFootBone, Root, Up, LeftTarget, LeftTilt, Left);
		TraceFoot(RightFootBone, Root, Up, RightTarget, RightTilt, Right);
	}
	else
	{
		Left.bHit = false;
		Right.bHit = false;
	}

	// The pelvis drops with the lower foot so its leg can reach; it never rises (a raised foot bends its knee instead).
	const float PelvisTarget = FMath::Max(FMath::Min3(0.0f, LeftTarget, RightTarget), -MaxPelvisDrop);

	const float FootAlpha = EaseAlpha(FootInterpSpeed, DeltaTime);
	Left.Height = FMath::Lerp(Left.Height, LeftTarget, FootAlpha);
	Right.Height = FMath::Lerp(Right.Height, RightTarget, FootAlpha);
	Left.Tilt = FQuat::Slerp(Left.Tilt, LeftTilt, FootAlpha).GetNormalized();
	Right.Tilt = FQuat::Slerp(Right.Tilt, RightTilt, FootAlpha).GetNormalized();
	PelvisHeight = FMath::Lerp(PelvisHeight, PelvisTarget, EaseAlpha(PelvisInterpSpeed, DeltaTime));

	// Into the mesh's component space, where the Transform (Modify) Bone nodes add them.
	const FTransform& MeshTransform = Mesh->GetComponentTransform();
	const FQuat MeshQuat = MeshTransform.GetRotation();
	const FQuat ToComponent = MeshQuat.Inverse();
	LeftFootOffset = MeshTransform.InverseTransformVector(Up * Left.Height);
	RightFootOffset = MeshTransform.InverseTransformVector(Up * Right.Height);
	PelvisOffset = MeshTransform.InverseTransformVector(Up * PelvisHeight);
	LeftFootRotation = (ToComponent * Left.Tilt * MeshQuat).Rotator();
	RightFootRotation = (ToComponent * Right.Tilt * MeshQuat).Rotator();

	DrawDebug(Root, Up);
}


void URogueFootIKComponent::DrawDebug(const FVector& Root, const FVector& Up) const
{
#if ENABLE_DRAW_DEBUG
	if (CVarDebugFootIK.GetValueOnGameThread() == 0)
	{
		return;
	}
	const UWorld* World = GetWorld();

	auto DrawFoot = [&](const FFootState& Foot)
	{
		if (!bGrounded)
		{
			return;
		}
		DrawDebugLine(World, Foot.TraceStart, Foot.TraceEnd, Foot.bHit ? FColor::Green : FColor::Red, false, -1.0f, 0, 0.5f);
		if (Foot.bHit)
		{
			DrawDebugPoint(World, Foot.HitPoint, 8.0f, FColor::Green, false, -1.0f, 0);
			DrawDebugLine(World, Foot.HitPoint, Foot.HitPoint + Foot.HitNormal * 20.0f, FColor::Blue, false, -1.0f, 0, 0.5f);
		}
		// The eased height the foot is moved to, on its trace line.
		const FVector OnRootPlane = Foot.TraceStart - Up * TraceAbove;
		const FVector Eased = OnRootPlane + Up * Foot.Height;
		const FVector Side = FVector::CrossProduct(Up, (Foot.TraceStart - Root).GetSafeNormal()).GetSafeNormal() * 6.0f;
		DrawDebugLine(World, Eased - Side, Eased + Side, FColor::Yellow, false, -1.0f, 0, 1.0f);
	};
	DrawFoot(Left);
	DrawFoot(Right);

	DrawDebugLine(World, Root, Root + Up * PelvisHeight, FColor::Magenta, false, -1.0f, 0, 2.0f);
	DrawDebugString(World, Root + Up * 200.0f,
		FString::Printf(TEXT("foot IK %s  L %+.1f  R %+.1f  pelvis %+.1f cm"), bGrounded ? TEXT("on") : TEXT("off"), Left.Height, Right.Height, PelvisHeight),
		nullptr, bGrounded ? FColor::White : FColor::Silver, 0.0f, true);
#endif
}
