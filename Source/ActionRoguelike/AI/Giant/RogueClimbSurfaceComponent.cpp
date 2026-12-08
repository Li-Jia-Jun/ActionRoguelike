// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "AI/Giant/RogueClimbSurfaceData.h"
#include "AI/Giant/RogueClimbSurfaceSubsystem.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "CollisionShape.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Chaos/GJK.h"
#include "Chaos/Capsule.h"
#include "Chaos/Sphere.h"
#include "Chaos/TriangleRegister.h"

DEFINE_LOG_CATEGORY_STATIC(LogRogueClimbSurface, Log, All);


DECLARE_CYCLE_STAT(TEXT("Surface: skin"), STAT_ClimbSurfaceSkin, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface: line traces"), STAT_ClimbSurfaceLineTrace, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface: sweeps"), STAT_ClimbSurfaceSweep, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface: overlaps"), STAT_ClimbSurfaceOverlap, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: skins"), STAT_ClimbSurfaceSkins, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: vertices skinned"), STAT_ClimbSurfaceVerticesSkinned, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: line traces"), STAT_ClimbSurfaceNumLineTraces, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: sweeps"), STAT_ClimbSurfaceNumSweeps, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: overlaps"), STAT_ClimbSurfaceNumOverlaps, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: regions tested"), STAT_ClimbSurfaceRegionsTested, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: triangles in tested regions"), STAT_ClimbSurfaceTrianglesVisited, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: triangles fully tested"), STAT_ClimbSurfaceTrianglesTested, STATGROUP_RogueClimbSurface);


static TAutoConsoleVariable<int32> CVarClimbSurfaceDebug(TEXT("game.climbing.DebugClimbSurface"), 0,
	TEXT("Climb surfaces (skinned climb meshes on creatures): 1 = region boxes + every triangle a climb query hits (yellow = line, cyan = sweep, red = start overlapped), 2 = also the whole mesh."),
	ECVF_Cheat);


namespace
{
	/** Ray (Start + Delta * t, t in [0, MaxTime]) against a box. OutEnter = where it enters (0 if it starts inside). */
	bool RayHitsBox(const FVector& Start, const FVector& Delta, const FBox& Box, double MaxTime, double& OutEnter)
	{
		double Enter = 0.0;
		double Exit = MaxTime;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			const double From = Start[Axis];
			const double Step = Delta[Axis];
			if (FMath::Abs(Step) < UE_DOUBLE_SMALL_NUMBER)
			{
				if (From < Box.Min[Axis] || From > Box.Max[Axis])
				{
					return false;
				}
				continue;
			}
			const double InvStep = 1.0 / Step;
			double Near = (Box.Min[Axis] - From) * InvStep;
			double Far = (Box.Max[Axis] - From) * InvStep;
			if (Near > Far)
			{
				Swap(Near, Far);
			}
			Enter = FMath::Max(Enter, Near);
			Exit = FMath::Min(Exit, Far);
			if (Enter > Exit)
			{
				return false;
			}
		}
		OutEnter = Enter;
		return true;
	}

	/**
	 * Moller-Trumbore, outside faces only. Det = -Delta . ((B - A) x (C - A)): positive when the ray comes at the
	 * outside, zero when parallel, negative from behind. OutTime is a fraction of Delta.
	 */
	FORCEINLINE bool RayHitsTriangle(const FVector& Start, const FVector& Delta, const FVector& A, const FVector& B, const FVector& C, double& OutTime)
	{
		const FVector EdgeAB = B - A;
		const FVector EdgeAC = C - A;
		const FVector P = FVector::CrossProduct(Delta, EdgeAC);
		const double Det = FVector::DotProduct(EdgeAB, P);
		if (Det <= UE_DOUBLE_SMALL_NUMBER)
		{
			return false;
		}
		const FVector FromA = Start - A;
		const double U = FVector::DotProduct(FromA, P);
		if (U < 0.0 || U > Det)
		{
			return false;
		}
		const FVector Q = FVector::CrossProduct(FromA, EdgeAB);
		const double V = FVector::DotProduct(Delta, Q);
		if (V < 0.0 || U + V > Det)
		{
			return false;
		}
		OutTime = FVector::DotProduct(EdgeAC, Q) / Det;
		return OutTime >= 0.0 && OutTime <= 1.0;
	}

	FORCEINLINE FVector TransformPositionFast(const FMatrix& M, const FVector& V)
	{
		return FVector(
			V.X * M.M[0][0] + V.Y * M.M[1][0] + V.Z * M.M[2][0] + M.M[3][0],
			V.X * M.M[0][1] + V.Y * M.M[1][1] + V.Z * M.M[2][1] + M.M[3][1],
			V.X * M.M[0][2] + V.Y * M.M[1][2] + V.Z * M.M[2][2] + M.M[3][2]);
	}

	/** Chaos works in single precision: give it the triangle relative to the query, where the numbers are small. */
	FORCEINLINE Chaos::FTriangleRegister MakeLocalTriangle(const FVector& A, const FVector& B, const FVector& C, const FVector& Origin)
	{
		const FVector LA = A - Origin;
		const FVector LB = B - Origin;
		const FVector LC = C - Origin;
		return Chaos::FTriangleRegister(
			MakeVectorRegisterFloat(float(LA.X), float(LA.Y), float(LA.Z), 0.0f),
			MakeVectorRegisterFloat(float(LB.X), float(LB.Y), float(LB.Z), 0.0f),
			MakeVectorRegisterFloat(float(LC.X), float(LC.Y), float(LC.Z), 0.0f));
	}

	/** World box of a sphere or capsule (capsule axis = the rotation's Z). */
	FBox ShapeBounds(const FVector& Center, const FQuat& Rotation, double Radius, double HalfSegment)
	{
		const FVector Axis = Rotation.GetAxisZ() * HalfSegment;
		const FVector Extent = Axis.GetAbs() + FVector(Radius);
		return FBox(Center - Extent, Center + Extent);
	}
}


URogueClimbSurfaceComponent::URogueClimbSurfaceComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	// Ticks after the animated mesh (prerequisite set in BeginPlay); the tick only marks the pose as new.
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}


void URogueClimbSurfaceComponent::BeginPlay()
{
	Super::BeginPlay();

	ResolveDrivingMesh();
	USkeletalMeshComponent* Mesh = DrivingMesh.Get();
	if (!Mesh)
	{
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: the owner has no skeletal mesh to skin from."), *GetPathName());
		return;
	}
	if (!SurfaceData || !SurfaceData->IsBaked())
	{
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: no baked Surface Data, so the creature isn't climbable."), *GetPathName());
		return;
	}
	if (Mesh->LeaderPoseComponent.IsValid())
	{
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: %s follows a leader pose; skin from the leader instead."), *GetPathName(), *Mesh->GetName());
	}

	// Bones by name: the climb mesh may be a different asset (and bone order) than the animated mesh.
	const int32 NumBones = SurfaceData->Bones.Num();
	MeshBoneIndices.SetNum(NumBones);
	InverseBind.SetNum(NumBones);
	SkinToWorld.SetNum(NumBones);
	TArray<FName> Missing;
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		const FRogueClimbSurfaceBone& BakedBone = SurfaceData->Bones[Bone];
		const int32 MeshBone = Mesh->GetBoneIndex(BakedBone.Name);
		if (MeshBone == INDEX_NONE)
		{
			Missing.Add(BakedBone.Name);
		}
		// A missing bone rides on the root: its vertices won't follow the animation.
		MeshBoneIndices[Bone] = MeshBone == INDEX_NONE ? 0 : MeshBone;
		InverseBind[Bone] = BakedBone.BindPose.ToMatrixWithScale().Inverse();
	}
	if (!Missing.IsEmpty())
	{
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: %d bones aren't on %s (their vertices won't follow the animation): %s"),
			*GetPathName(), Missing.Num(), *Mesh->GetName(), *FString::JoinBy(Missing, TEXT(", "), [](const FName& Name) { return Name.ToString(); }));
	}

	WorldPositions.SetNumUninitialized(SurfaceData->NumVertices);
	RegionBounds.Init(FBox(ForceInit), SurfaceData->Regions.Num());
	bHasUpdate = false;

	AddTickPrerequisiteComponent(Mesh);

	if (URogueClimbSurfaceSubsystem* Subsystem = GetWorld()->GetSubsystem<URogueClimbSurfaceSubsystem>())
	{
		Subsystem->Register(this);
	}
}


void URogueClimbSurfaceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		if (URogueClimbSurfaceSubsystem* Subsystem = World->GetSubsystem<URogueClimbSurfaceSubsystem>())
		{
			Subsystem->Unregister(this);
		}
	}
	Super::EndPlay(EndPlayReason);
}


void URogueClimbSurfaceComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// The animated mesh has ticked (prerequisite): its pose may be new. The next query re-skins; nothing to do until then.
	++PoseSerial;

#if ENABLE_DRAW_DEBUG
	const int32 DebugLevel = CVarClimbSurfaceDebug.GetValueOnGameThread();
	if (DebugLevel > 0 && EnsureUpdated())
	{
		DrawDebug(DebugLevel);
	}
#endif
}


bool URogueClimbSurfaceComponent::IsReady() const
{
	return DrivingMesh.IsValid() && SurfaceData && SurfaceData->IsBaked() && MeshBoneIndices.Num() == SurfaceData->Bones.Num()
		&& WorldPositions.Num() == SurfaceData->NumVertices;
}


FBox URogueClimbSurfaceComponent::GetCoarseBounds() const
{
	const USkeletalMeshComponent* Mesh = DrivingMesh.Get();
	return Mesh ? Mesh->Bounds.GetBox().ExpandBy(BoundsMargin) : FBox(ForceInit);
}


void URogueClimbSurfaceComponent::ResolveDrivingMesh()
{
	AActor* Owner = GetOwner();
	USkeletalMeshComponent* Mesh = nullptr;
	if (const ACharacter* Character = Cast<ACharacter>(Owner))
	{
		Mesh = Character->GetMesh();
	}
	if (!Mesh && Owner)
	{
		Mesh = Owner->FindComponentByClass<USkeletalMeshComponent>();
	}
	DrivingMesh = Mesh;
}


bool URogueClimbSurfaceComponent::EnsureUpdated()
{
	if (!IsReady())
	{
		return false;
	}
	const USkeletalMeshComponent* Mesh = DrivingMesh.Get();
	if (bHasUpdate && UpdatedPoseSerial == PoseSerial && UpdatedComponentToWorld.Equals(Mesh->GetComponentTransform(), 0.0))
	{
		return true;
	}
	UpdateSkin();
	return bHasUpdate;
}


void URogueClimbSurfaceComponent::UpdateSkin()
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfaceSkin);

	const USkeletalMeshComponent* Mesh = DrivingMesh.Get();
	const TArray<FTransform>& ComponentSpace = Mesh->GetComponentSpaceTransforms();
	if (ComponentSpace.IsEmpty())
	{
		return;
	}

	// Per bone: bind-pose vertex -> world. UE matrices are row-vector: A * B applies A first.
	const FTransform& ComponentToWorld = Mesh->GetComponentTransform();
	const FMatrix ToWorld = ComponentToWorld.ToMatrixWithScale();
	for (int32 Bone = 0; Bone < MeshBoneIndices.Num(); ++Bone)
	{
		const int32 MeshBone = MeshBoneIndices[Bone];
		const FMatrix Pose = ComponentSpace.IsValidIndex(MeshBone) ? ComponentSpace[MeshBone].ToMatrixWithScale() : FMatrix::Identity;
		SkinToWorld[Bone] = InverseBind[Bone] * Pose * ToWorld;
	}

	// Linear blend skinning, as the render skin does it. One position per welded vertex, shared by all its triangles.
	const URogueClimbSurfaceData& Data = *SurfaceData;
	const int32 NumVertices = Data.NumVertices;
	for (int32 Vertex = 0; Vertex < NumVertices; ++Vertex)
	{
		const FVector Bind(Data.Positions[Vertex]);
		FVector Skinned = FVector::ZeroVector;
		const int32 End = Data.InfluenceStart[Vertex + 1];
		for (int32 Influence = Data.InfluenceStart[Vertex]; Influence < End; ++Influence)
		{
			Skinned += TransformPositionFast(SkinToWorld[Data.InfluenceBones[Influence]], Bind) * double(Data.InfluenceWeights[Influence]);
		}
		WorldPositions[Vertex] = Skinned;
	}

	// Region boxes straight from the skinned vertices: always contain their triangles, joints included.
	SkinnedBounds = FBox(ForceInit);
	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		FBox Box(ForceInit);
		for (int32 Index = Info.FirstVertex; Index < Info.FirstVertex + Info.NumVertices; ++Index)
		{
			Box += WorldPositions[Data.RegionVertices[Index]];
		}
		RegionBounds[Region] = Box;
		SkinnedBounds += Box;
	}

	if (!bWarnedBounds && !GetCoarseBounds().IsInside(SkinnedBounds))
	{
		bWarnedBounds = true;
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: the skinned surface pokes out of %s's bounds + BoundsMargin (%.0f cm); climb queries near the edge may miss it. Raise BoundsMargin."),
			*GetPathName(), *Mesh->GetName(), BoundsMargin);
	}

	UpdatedPoseSerial = PoseSerial;
	UpdatedComponentToWorld = ComponentToWorld;
	bHasUpdate = true;

	INC_DWORD_STAT(STAT_ClimbSurfaceSkins);
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceVerticesSkinned, NumVertices);
}


int32 URogueClimbSurfaceComponent::FindRegionOfTriangle(int32 Triangle) const
{
	const TArray<FRogueClimbSurfaceRegion>& Regions = SurfaceData->Regions;
	for (int32 Region = 0; Region < Regions.Num(); ++Region)
	{
		if (Triangle >= Regions[Region].FirstTriangle && Triangle < Regions[Region].FirstTriangle + Regions[Region].NumTriangles)
		{
			return Region;
		}
	}
	return INDEX_NONE;
}


bool URogueClimbSurfaceComponent::GetTriangle(int32 Triangle, FVector& OutA, FVector& OutB, FVector& OutC) const
{
	if (!bHasUpdate || !SurfaceData || !SurfaceData->Triangles.IsValidIndex(Triangle))
	{
		return false;
	}
	const FIntVector& Corners = SurfaceData->Triangles[Triangle];
	OutA = WorldPositions[Corners.X];
	OutB = WorldPositions[Corners.Y];
	OutC = WorldPositions[Corners.Z];
	return true;
}


void URogueClimbSurfaceComponent::FillHitCommon(FHitResult& OutHit, int32 Triangle) const
{
	OutHit.bBlockingHit = true;
	OutHit.FaceIndex = Triangle;
	OutHit.Item = INDEX_NONE;
	const int32 Region = FindRegionOfTriangle(Triangle);
	OutHit.BoneName = Region != INDEX_NONE ? SurfaceData->Regions[Region].Bone : NAME_None;
	OutHit.Component = DrivingMesh.Get();
	OutHit.HitObjectHandle = FActorInstanceHandle(GetOwner());
}


bool URogueClimbSurfaceComponent::LineTrace(const FVector& Start, const FVector& End, float MaxTime, FHitResult& OutHit)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfaceLineTrace);
	INC_DWORD_STAT(STAT_ClimbSurfaceNumLineTraces);

	if (MaxTime <= 0.0f || !EnsureUpdated())
	{
		return false;
	}

	const URogueClimbSurfaceData& Data = *SurfaceData;
	const FVector Delta = End - Start;
	double BestTime = MaxTime;
	int32 BestTriangle = INDEX_NONE;
	uint32 RegionsTested = 0;
	uint32 TrianglesTested = 0;

	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		double Enter = 0.0;
		if (!RayHitsBox(Start, Delta, RegionBounds[Region], BestTime, Enter))
		{
			continue;
		}
		++RegionsTested;

		// Brute force inside the region (the place a per-region BVH would go).
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		const int32 Last = Info.FirstTriangle + Info.NumTriangles;
		TrianglesTested += Info.NumTriangles;
		for (int32 Triangle = Info.FirstTriangle; Triangle < Last; ++Triangle)
		{
			const FIntVector& Corners = Data.Triangles[Triangle];
			double Time = 0.0;
			if (RayHitsTriangle(Start, Delta, WorldPositions[Corners.X], WorldPositions[Corners.Y], WorldPositions[Corners.Z], Time) && Time < BestTime)
			{
				BestTime = Time;
				BestTriangle = Triangle;
			}
		}
	}

	INC_DWORD_STAT_BY(STAT_ClimbSurfaceRegionsTested, RegionsTested);
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceTrianglesVisited, TrianglesTested);
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceTrianglesTested, TrianglesTested);

	if (BestTriangle == INDEX_NONE)
	{
		return false;
	}

	FVector A, B, C;
	GetTriangle(BestTriangle, A, B, C);
	OutHit = FHitResult(Start, End);
	FillHitCommon(OutHit, BestTriangle);
	OutHit.Time = float(BestTime);
	OutHit.Distance = float(Delta.Size() * BestTime);
	OutHit.Location = OutHit.ImpactPoint = Start + Delta * BestTime;
	OutHit.Normal = OutHit.ImpactNormal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();

#if ENABLE_DRAW_DEBUG
	if (CVarClimbSurfaceDebug.GetValueOnGameThread() > 0)
	{
		DrawTriangle(BestTriangle, FColor::Yellow);
	}
#endif
	return true;
}


template <typename TGeometry>
bool URogueClimbSurfaceComponent::SweepGeometry(const TGeometry& Geometry, double BoundRadius, const FVector& Start, const FVector& End, const FQuat& Rotation, float MaxTime, FHitResult& OutHit)
{
	const URogueClimbSurfaceData& Data = *SurfaceData;
	const FVector Delta = End - Start;
	const double Length = Delta.Size();
	const FVector Direction = Delta / Length;
	const double HalfSegment = BoundRadius - double(Geometry.GetRadiusf());

	// The swept shape's world box, and the triangle-space start: Chaos sweeps B (the shape) against A (the triangle).
	FBox SweepBox = ShapeBounds(Start, Rotation, Geometry.GetRadiusf(), HalfSegment);
	SweepBox += ShapeBounds(End, Rotation, Geometry.GetRadiusf(), HalfSegment);
	const FVector ShapeExtent = SweepBox.GetExtent() - Delta.GetAbs() * 0.5;
	const Chaos::FRigidTransform3 StartTM(Chaos::FVec3::ZeroVector, Rotation);

	double BestDistance = double(MaxTime) * Length;
	int32 BestTriangle = INDEX_NONE;
	FVector BestPosition = FVector::ZeroVector;
	FVector BestNormal = FVector::ZeroVector;
	uint32 RegionsTested = 0;
	uint32 TrianglesVisited = 0;
	uint32 TrianglesTested = 0;

	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		// The region box grown by the shape: a ray against it = the shape's centre against the region.
		double Enter = 0.0;
		const FBox Grown = RegionBounds[Region].ExpandBy(ShapeExtent);
		if (!RayHitsBox(Start, Delta, Grown, FMath::Max(BestDistance / Length, 0.0), Enter))
		{
			continue;
		}
		++RegionsTested;

		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		const int32 Last = Info.FirstTriangle + Info.NumTriangles;
		TrianglesVisited += Info.NumTriangles;
		for (int32 Triangle = Info.FirstTriangle; Triangle < Last; ++Triangle)
		{
			const FIntVector& Corners = Data.Triangles[Triangle];
			const FVector& A = WorldPositions[Corners.X];
			const FVector& B = WorldPositions[Corners.Y];
			const FVector& C = WorldPositions[Corners.Z];

			// Cheap rejects first: boxes, then the facing, then the plane. GJK only for what's left.
			FBox TriangleBox(A, A);
			TriangleBox += B;
			TriangleBox += C;
			if (!TriangleBox.Intersect(SweepBox))
			{
				continue;
			}
			const FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
			if (Normal.IsZero())
			{
				continue;
			}
			// Moving along the outside normal = coming from inside: skip, as Chaos does for a one-sided mesh.
			if (FVector::DotProduct(Normal, Direction) > UE_KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const double StartSide = FVector::DotProduct(Start - A, Normal);
			const double EndSide = FVector::DotProduct(End - A, Normal);
			if ((StartSide > BoundRadius && EndSide > BoundRadius) || (StartSide < -BoundRadius && EndSide < -BoundRadius))
			{
				continue;
			}

			++TrianglesTested;
			const Chaos::FTriangleRegister Local = MakeLocalTriangle(A, B, C, Start);
			Chaos::FReal Distance = 0.0;
			Chaos::FVec3 Position;
			Chaos::FVec3 HitNormal;
			// bComputeMTD: an initial overlap comes back as Distance = -penetration, with the push-out normal.
			if (Chaos::GJKRaycast2<Chaos::FReal>(Local, Geometry, StartTM, Chaos::FVec3(Direction), Chaos::FReal(Length),
				Distance, Position, HitNormal, 0.0, /*bComputeMTD*/ true) && Distance < BestDistance)
			{
				BestDistance = Distance;
				BestTriangle = Triangle;
				BestPosition = Start + FVector(Position);
				BestNormal = FVector(HitNormal);
			}
		}
	}

	INC_DWORD_STAT_BY(STAT_ClimbSurfaceRegionsTested, RegionsTested);
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceTrianglesVisited, TrianglesVisited);
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceTrianglesTested, TrianglesTested);

	if (BestTriangle == INDEX_NONE)
	{
		return false;
	}

	FVector A, B, C;
	GetTriangle(BestTriangle, A, B, C);
	const FVector FaceNormal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();

	OutHit = FHitResult(Start, End);
	FillHitCommon(OutHit, BestTriangle);
	OutHit.ImpactPoint = BestPosition;
	if (BestDistance <= 0.0)
	{
		// Started overlapped: what a physics sweep reports (Time 0, depth, push-out direction).
		OutHit.bStartPenetrating = true;
		OutHit.Time = 0.0f;
		OutHit.Distance = 0.0f;
		OutHit.PenetrationDepth = float(-BestDistance);
		OutHit.Location = Start;
		const FVector PushOut = BestNormal.GetSafeNormal();
		OutHit.Normal = OutHit.ImpactNormal = PushOut.IsZero() ? FaceNormal : PushOut;
	}
	else
	{
		OutHit.Time = float(BestDistance / Length);
		OutHit.Distance = float(BestDistance);
		OutHit.Location = Start + Direction * BestDistance;
		// Normal: from the contact toward the shape (an edge hit tilts it); ImpactNormal: the triangle's face.
		FVector SweepNormal = BestNormal.GetSafeNormal();
		if (SweepNormal.IsZero() || FVector::DotProduct(SweepNormal, Direction) > 0.0)
		{
			SweepNormal = FaceNormal;
		}
		OutHit.Normal = SweepNormal;
		OutHit.ImpactNormal = FaceNormal;
	}

#if ENABLE_DRAW_DEBUG
	if (CVarClimbSurfaceDebug.GetValueOnGameThread() > 0)
	{
		DrawTriangle(BestTriangle, OutHit.bStartPenetrating ? FColor::Red : FColor::Cyan);
	}
#endif
	return true;
}


bool URogueClimbSurfaceComponent::Sweep(const FVector& Start, const FVector& End, const FQuat& Rotation, const FCollisionShape& Shape, float MaxTime, FHitResult& OutHit)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfaceSweep);
	INC_DWORD_STAT(STAT_ClimbSurfaceNumSweeps);

	if (!Shape.IsSphere() && !Shape.IsCapsule())
	{
		if (!bWarnedShape)
		{
			bWarnedShape = true;
			UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: only sphere and capsule queries are supported; a box or line-shaped query skips the climb surface."), *GetPathName());
		}
		return false;
	}
	if (MaxTime <= 0.0f || !EnsureUpdated())
	{
		return false;
	}

	if ((End - Start).IsNearlyZero())
	{
		// No length to sweep: an overlap test, reported as a start-penetrating hit.
		if (!OverlapAny(Start, Rotation, Shape))
		{
			return false;
		}
		OutHit = FHitResult(Start, End);
		OutHit.bBlockingHit = true;
		OutHit.bStartPenetrating = true;
		OutHit.Time = 0.0f;
		OutHit.Location = OutHit.ImpactPoint = Start;
		OutHit.Component = DrivingMesh.Get();
		OutHit.HitObjectHandle = FActorInstanceHandle(GetOwner());
		return true;
	}

	const double Radius = Shape.IsSphere() ? Shape.GetSphereRadius() : Shape.GetCapsuleRadius();
	const double HalfSegment = Shape.IsCapsule() ? Shape.GetCapsuleAxisHalfLength() : 0.0;
	if (HalfSegment <= UE_KINDA_SMALL_NUMBER)
	{
		const Chaos::TSphere<Chaos::FReal, 3> Sphere(Chaos::FVec3::ZeroVector, Radius);
		return SweepGeometry(Sphere, Radius, Start, End, Rotation, MaxTime, OutHit);
	}
	const Chaos::FCapsule Capsule(Chaos::FVec3(0.0, 0.0, -HalfSegment), Chaos::FVec3(0.0, 0.0, HalfSegment), Radius);
	return SweepGeometry(Capsule, Radius + HalfSegment, Start, End, Rotation, MaxTime, OutHit);
}


template <typename TGeometry>
int32 URogueClimbSurfaceComponent::FindOverlap(const TGeometry& Geometry, double BoundRadius, const FVector& Position, const FQuat& Rotation)
{
	const URogueClimbSurfaceData& Data = *SurfaceData;
	const FBox QueryBox = ShapeBounds(Position, Rotation, Geometry.GetRadiusf(), BoundRadius - double(Geometry.GetRadiusf()));
	const VectorRegister4Float Translation = VectorZeroFloat();
	const VectorRegister4Float RotationSimd = MakeVectorRegisterFloat(float(Rotation.X), float(Rotation.Y), float(Rotation.Z), float(Rotation.W));
	uint32 RegionsTested = 0;
	uint32 TrianglesVisited = 0;
	uint32 TrianglesTested = 0;
	int32 Found = INDEX_NONE;

	for (int32 Region = 0; Region < Data.Regions.Num() && Found == INDEX_NONE; ++Region)
	{
		if (!RegionBounds[Region].Intersect(QueryBox))
		{
			continue;
		}
		++RegionsTested;

		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		const int32 Last = Info.FirstTriangle + Info.NumTriangles;
		TrianglesVisited += Info.NumTriangles;
		for (int32 Triangle = Info.FirstTriangle; Triangle < Last; ++Triangle)
		{
			const FIntVector& Corners = Data.Triangles[Triangle];
			const FVector& A = WorldPositions[Corners.X];
			const FVector& B = WorldPositions[Corners.Y];
			const FVector& C = WorldPositions[Corners.Z];

			FBox TriangleBox(A, A);
			TriangleBox += B;
			TriangleBox += C;
			if (!TriangleBox.Intersect(QueryBox))
			{
				continue;
			}
			const FVector Normal = FVector::CrossProduct(B - A, C - A);
			const double NormalSize = Normal.Size();
			if (NormalSize <= UE_DOUBLE_SMALL_NUMBER || FMath::Abs(FVector::DotProduct(Position - A, Normal)) > BoundRadius * NormalSize)
			{
				continue;
			}

			++TrianglesTested;
			const Chaos::FTriangleRegister Local = MakeLocalTriangle(A, B, C, Position);
			const VectorRegister4Float InitialDir = MakeVectorRegisterFloat(float(Normal.X), float(Normal.Y), float(Normal.Z), 0.0f);
			if (Chaos::GJKIntersectionSimd(Local, Geometry, Translation, RotationSimd, 0.0f, InitialDir))
			{
				Found = Triangle;
				break;
			}
		}
	}

	INC_DWORD_STAT_BY(STAT_ClimbSurfaceRegionsTested, RegionsTested);
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceTrianglesVisited, TrianglesVisited);
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceTrianglesTested, TrianglesTested);
	return Found;
}


bool URogueClimbSurfaceComponent::OverlapAny(const FVector& Position, const FQuat& Rotation, const FCollisionShape& Shape)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfaceOverlap);
	INC_DWORD_STAT(STAT_ClimbSurfaceNumOverlaps);

	if (!Shape.IsSphere() && !Shape.IsCapsule())
	{
		if (!bWarnedShape)
		{
			bWarnedShape = true;
			UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: only sphere and capsule queries are supported; a box or line-shaped query skips the climb surface."), *GetPathName());
		}
		return false;
	}
	if (!EnsureUpdated())
	{
		return false;
	}

	const double Radius = Shape.IsSphere() ? Shape.GetSphereRadius() : Shape.GetCapsuleRadius();
	const double HalfSegment = Shape.IsCapsule() ? Shape.GetCapsuleAxisHalfLength() : 0.0;
	int32 Found = INDEX_NONE;
	if (HalfSegment <= UE_KINDA_SMALL_NUMBER)
	{
		const Chaos::TSphere<Chaos::FReal, 3> Sphere(Chaos::FVec3::ZeroVector, Radius);
		Found = FindOverlap(Sphere, Radius, Position, Rotation);
	}
	else
	{
		const Chaos::FCapsule Capsule(Chaos::FVec3(0.0, 0.0, -HalfSegment), Chaos::FVec3(0.0, 0.0, HalfSegment), Radius);
		Found = FindOverlap(Capsule, Radius + HalfSegment, Position, Rotation);
	}

#if ENABLE_DRAW_DEBUG
	if (Found != INDEX_NONE && CVarClimbSurfaceDebug.GetValueOnGameThread() > 0)
	{
		DrawTriangle(Found, FColor::Red);
	}
#endif
	return Found != INDEX_NONE;
}


void URogueClimbSurfaceComponent::DrawTriangle(int32 Triangle, const FColor& Color) const
{
#if ENABLE_DRAW_DEBUG
	FVector A, B, C;
	if (GetTriangle(Triangle, A, B, C))
	{
		const UWorld* World = GetWorld();
		DrawDebugLine(World, A, B, Color, false, -1.0f, SDPG_Foreground, 1.5f);
		DrawDebugLine(World, B, C, Color, false, -1.0f, SDPG_Foreground, 1.5f);
		DrawDebugLine(World, C, A, Color, false, -1.0f, SDPG_Foreground, 1.5f);
	}
#endif
}


void URogueClimbSurfaceComponent::DrawDebug(int32 Level) const
{
#if ENABLE_DRAW_DEBUG
	const UWorld* World = GetWorld();
	const URogueClimbSurfaceData& Data = *SurfaceData;
	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		const FBox& Box = RegionBounds[Region];
		const FColor Color = FColor::MakeRandomSeededColor(Region + 1);
		DrawDebugBox(World, Box.GetCenter(), Box.GetExtent(), Color, false, -1.0f, SDPG_World, 2.0f);
		DrawDebugString(World, Box.GetCenter(), FString::Printf(TEXT("%s (%d)"), *Data.Regions[Region].Bone.ToString(), Data.Regions[Region].NumTriangles),
			nullptr, Color, 0.0f, true);
	}

	if (Level >= 2)
	{
		for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
		{
			const FColor Color = FColor::MakeRandomSeededColor(Region + 1);
			const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
			for (int32 Triangle = Info.FirstTriangle; Triangle < Info.FirstTriangle + Info.NumTriangles; ++Triangle)
			{
				FVector A, B, C;
				GetTriangle(Triangle, A, B, C);
				DrawDebugLine(World, A, B, Color, false, -1.0f, SDPG_World, 0.0f);
				DrawDebugLine(World, B, C, Color, false, -1.0f, SDPG_World, 0.0f);
				DrawDebugLine(World, C, A, Color, false, -1.0f, SDPG_World, 0.0f);
			}
		}
	}
#endif
}
