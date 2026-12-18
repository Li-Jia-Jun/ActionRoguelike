// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "AI/Giant/RogueClimbSurfaceData.h"
#include "AI/Giant/RogueClimbSurfaceSubsystem.h"
#include "Player/Movement/RogueClimbDebug.h"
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


DECLARE_CYCLE_STAT(TEXT("Surface: pose (bones + loose boxes)"), STAT_ClimbSurfacePose, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface: skin"), STAT_ClimbSurfaceSkin, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface: line traces"), STAT_ClimbSurfaceLineTrace, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface: sweeps"), STAT_ClimbSurfaceSweep, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface: overlaps"), STAT_ClimbSurfaceOverlap, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: regions skinned"), STAT_ClimbSurfaceRegionsSkinned, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: vertices skinned"), STAT_ClimbSurfaceVerticesSkinned, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: line traces"), STAT_ClimbSurfaceNumLineTraces, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: sweeps"), STAT_ClimbSurfaceNumSweeps, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: overlaps"), STAT_ClimbSurfaceNumOverlaps, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: regions tested"), STAT_ClimbSurfaceRegionsTested, STATGROUP_RogueClimbSurface);
DECLARE_CYCLE_STAT(TEXT("Surface: refit"), STAT_ClimbSurfaceRefit, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: triangles visited (whole regions, or the leaves reached)"), STAT_ClimbSurfaceTrianglesVisited, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: triangles fully tested"), STAT_ClimbSurfaceTrianglesTested, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: regions refit"), STAT_ClimbSurfaceRegionsRefit, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: tree boxes tested"), STAT_ClimbSurfaceTreeBoxes, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: tree leaves visited"), STAT_ClimbSurfaceTreeLeaves, STATGROUP_RogueClimbSurface);
DECLARE_DWORD_COUNTER_STAT(TEXT("Surface: tree vs brute force mismatches"), STAT_ClimbSurfaceTreeMismatches, STATGROUP_RogueClimbSurface);


static TAutoConsoleVariable<int32> CVarClimbSurfaceDebug(TEXT("game.climbing.DebugClimbSurface"), 0,
	TEXT("Climb surfaces (skinned climb meshes on creatures): 1 = region boxes (bold + label = entered by climb queries since the last frame, with their query and triangle counts; thin grey = not entered) ")
	TEXT("and every triangle a query hits (yellow = line, cyan = sweep, red = start overlapped); 2 = also the whole mesh; 3 = instead, the tree's leaf boxes in the regions the queries entered. ")
	TEXT("Grey boxes are loose (from the bones): what a query tests before skinning a region."),
	ECVF_Cheat);

static TAutoConsoleVariable<int32> CVarClimbSurfaceSkinAll(TEXT("game.climbing.ClimbSurfaceSkinAll"), 0,
	TEXT("Climb surface skinning: 0 = a region is skinned only when a query reaches its loose box (from the bones), 1 = every region on every pose update (for comparison). ")
	TEXT("Surfaces baked without bone boxes always skin every region."),
	ECVF_Cheat);

static TAutoConsoleVariable<int32> CVarClimbSurfaceBvh(TEXT("game.climbing.ClimbSurfaceBvh"), 1,
	TEXT("Inside a climb surface region: 0 = brute force (every triangle), 1 = the region's tree (BVH), ")
	TEXT("2 = both, warning on any difference (a check: slower, and the stats count both). Surfaces baked without trees always brute-force."),
	ECVF_Cheat);


namespace
{
	/** A ray prepared for many box tests: the per-axis division done once. */
	struct FRayBoxTester
	{
		FVector Start;
		FVector InvDelta;
		bool bMoves[3];

		FRayBoxTester(const FVector& InStart, const FVector& Delta)
			: Start(InStart)
		{
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				bMoves[Axis] = FMath::Abs(Delta[Axis]) >= UE_DOUBLE_SMALL_NUMBER;
				InvDelta[Axis] = bMoves[Axis] ? 1.0 / Delta[Axis] : 0.0;
			}
		}

		/** Does Start + Delta * t, t in [0, MaxTime], touch the box [Min, Max]? OutEnter = where it enters (0 if it starts inside). */
		FORCEINLINE bool Hits(const FVector& Min, const FVector& Max, double MaxTime, double& OutEnter) const
		{
			double Enter = 0.0;
			double Exit = MaxTime;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				if (!bMoves[Axis])
				{
					if (Start[Axis] < Min[Axis] || Start[Axis] > Max[Axis])
					{
						return false;
					}
					continue;
				}
				double Near = (Min[Axis] - Start[Axis]) * InvDelta[Axis];
				double Far = (Max[Axis] - Start[Axis]) * InvDelta[Axis];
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
	};

	FORCEINLINE bool BoxesTouch(const FRogueClimbSurfaceNodeBounds& Node, const FBox& Box)
	{
		return Node.Min.X <= Box.Max.X && Node.Max.X >= Box.Min.X
			&& Node.Min.Y <= Box.Max.Y && Node.Max.Y >= Box.Min.Y
			&& Node.Min.Z <= Box.Max.Z && Node.Max.Z >= Box.Min.Z;
	}

	/** Leaf boxes grow by this (cm) at refit, so a ray grazing a triangle that lies in a box face can't round its way out. */
	constexpr double TreeBoxPadding = 0.01;

	/** One query's costs, added to `stat RogueClimbSurface` at the end. */
	struct FQueryCounters
	{
		uint32 Regions = 0;
		uint32 TrianglesVisited = 0;
		uint32 TrianglesTested = 0;
		uint32 Boxes = 0;
		uint32 Leaves = 0;

		void Commit() const
		{
			INC_DWORD_STAT_BY(STAT_ClimbSurfaceRegionsTested, Regions);
			INC_DWORD_STAT_BY(STAT_ClimbSurfaceTrianglesVisited, TrianglesVisited);
			INC_DWORD_STAT_BY(STAT_ClimbSurfaceTrianglesTested, TrianglesTested);
			INC_DWORD_STAT_BY(STAT_ClimbSurfaceTreeBoxes, Boxes);
			INC_DWORD_STAT_BY(STAT_ClimbSurfaceTreeLeaves, Leaves);
		}
	};

	/**
	 * Walks a region's tree along a ray, nearer box first, calling VisitLeaf(FirstTriangle, NumTriangles) for each leaf
	 * whose box (grown by Grow: the swept shape's extent, or zero) the ray enters no later than BestTime. BestTime is read
	 * live: the visitor lowers it as it finds hits, and a deferred box that starts beyond it is skipped. The caller has
	 * already tested the root's box (= the region box).
	 */
	template <typename TVisitLeaf>
	void RayThroughTree(const TArray<FRogueClimbSurfaceNode>& Nodes, const TArray<FRogueClimbSurfaceNodeBounds>& Bounds, int32 Root,
		const FRayBoxTester& Ray, const FVector& Grow, const double& BestTime, FQueryCounters& Counters, TVisitLeaf&& VisitLeaf)
	{
		struct FDeferred
		{
			int32 Node;
			double Enter;
		};
		// At most one deferred node per level, and a region tree is ~log2(triangles) deep.
		TArray<FDeferred, TInlineAllocator<64>> Deferred;
		int32 NodeIndex = Root;
		for (;;)
		{
			const FRogueClimbSurfaceNode& Node = Nodes[NodeIndex];
			if (Node.IsLeaf())
			{
				++Counters.Leaves;
				VisitLeaf(Node.Index, Node.NumTriangles);
			}
			else
			{
				const int32 Left = NodeIndex + 1;
				const int32 Right = Node.Index;
				const double Limit = FMath::Max(BestTime, 0.0);
				double LeftEnter = 0.0;
				double RightEnter = 0.0;
				const bool bLeft = Ray.Hits(Bounds[Left].Min - Grow, Bounds[Left].Max + Grow, Limit, LeftEnter);
				const bool bRight = Ray.Hits(Bounds[Right].Min - Grow, Bounds[Right].Max + Grow, Limit, RightEnter);
				Counters.Boxes += 2;
				if (bLeft && bRight)
				{
					const bool bLeftFirst = LeftEnter <= RightEnter;
					Deferred.Add({ bLeftFirst ? Right : Left, bLeftFirst ? RightEnter : LeftEnter });
					NodeIndex = bLeftFirst ? Left : Right;
					continue;
				}
				if (bLeft || bRight)
				{
					NodeIndex = bLeft ? Left : Right;
					continue;
				}
			}

			// Back to the latest deferred box that the ray still enters before the best hit.
			NodeIndex = INDEX_NONE;
			while (!Deferred.IsEmpty())
			{
				const FDeferred Next = Deferred.Pop(EAllowShrinking::No);
				if (Next.Enter <= FMath::Max(BestTime, 0.0))
				{
					NodeIndex = Next.Node;
					break;
				}
			}
			if (NodeIndex == INDEX_NONE)
			{
				return;
			}
		}
	}

	/**
	 * Calls VisitLeaf(FirstTriangle, NumTriangles) for each leaf of a region's tree whose box touches Box, until it
	 * returns true. The caller has already tested the root's box (= the region box).
	 */
	template <typename TVisitLeaf>
	void BoxThroughTree(const TArray<FRogueClimbSurfaceNode>& Nodes, const TArray<FRogueClimbSurfaceNodeBounds>& Bounds, int32 Root,
		const FBox& Box, FQueryCounters& Counters, TVisitLeaf&& VisitLeaf)
	{
		TArray<int32, TInlineAllocator<64>> Pending;
		Pending.Add(Root);
		while (!Pending.IsEmpty())
		{
			const int32 NodeIndex = Pending.Pop(EAllowShrinking::No);
			const FRogueClimbSurfaceNode& Node = Nodes[NodeIndex];
			if (Node.IsLeaf())
			{
				++Counters.Leaves;
				if (VisitLeaf(Node.Index, Node.NumTriangles))
				{
					return;
				}
				continue;
			}
			Counters.Boxes += 2;
			if (BoxesTouch(Bounds[Node.Index], Box))
			{
				Pending.Add(Node.Index);
			}
			if (BoxesTouch(Bounds[NodeIndex + 1], Box))
			{
				Pending.Add(NodeIndex + 1);
			}
		}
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

	/** Linear blend skinning, as the render skin does it: the vertex moved by each of its bones, blended by weight. */
	FORCEINLINE FVector SkinVertex(const URogueClimbSurfaceData& Data, const TArray<FMatrix>& SkinToWorld, int32 Vertex)
	{
		const FVector Bind(Data.Positions[Vertex]);
		FVector Skinned = FVector::ZeroVector;
		const int32 End = Data.InfluenceStart[Vertex + 1];
		for (int32 Influence = Data.InfluenceStart[Vertex]; Influence < End; ++Influence)
		{
			Skinned += TransformPositionFast(SkinToWorld[Data.InfluenceBones[Influence]], Bind) * double(Data.InfluenceWeights[Influence]);
		}
		return Skinned;
	}

	/**
	 * Added around a region's loose box (cm). The bound is exact maths, but the weights sum to 1 only to float
	 * precision, which moves a skinned vertex by ~1e-7 of its distance from the world origin (~0.01 cm at 1 km).
	 */
	constexpr double LooseBoxMargin = 1.0;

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
	BoneToWorld.SetNum(NumBones);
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
	RegionQueries.Init(0, SurfaceData->Regions.Num());
	RegionTriangles.Init(0, SurfaceData->Regions.Num());
	bHasUpdate = false;

	bHasTrees = ValidateTrees();
	NodeBounds.SetNumUninitialized(bHasTrees ? SurfaceData->Nodes.Num() : 0);
	RegionRefitSkin.Init(0, SurfaceData->Regions.Num());
	RegionLooseBounds.Init(FBox(ForceInit), SurfaceData->Regions.Num());
	RegionSkinned.Init(0, SurfaceData->Regions.Num());
	UpdateSerial = 0;
	TreeMismatches = 0;
	if (!bHasTrees)
	{
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: %s %s; queries test every triangle of a region. Re-bake it."), *GetPathName(), *SurfaceData->GetName(),
			SurfaceData->Nodes.IsEmpty() ? TEXT("has no region trees (baked before they existed)") : TEXT("has inconsistent region trees"));
	}
	bHasBoneBoxes = ValidateBoneBoxes();
	if (!bHasBoneBoxes)
	{
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: %s %s; every region is skinned on every update. Re-bake it."), *GetPathName(), *SurfaceData->GetName(),
			SurfaceData->BoneBoxes.IsEmpty() ? TEXT("has no bone boxes (baked before they existed)") : TEXT("has inconsistent bone boxes"));
	}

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

	// The animated mesh has ticked (prerequisite): its pose may be new. The next query updates; nothing to do until then.
	++PoseSerial;

#if ENABLE_DRAW_DEBUG
	const int32 DebugLevel = RogueClimbDebug::Level(CVarClimbSurfaceDebug);
	if (DebugLevel > 0 && EnsureUpdated())
	{
		// Drawn for the pose just updated: the regions the queries entered are skinned (and refit, for the leaf boxes);
		// level 2 skins every region, to draw the whole mesh.
		for (int32 Region = 0; Region < RegionQueries.Num(); ++Region)
		{
			const bool bEntered = RegionQueries[Region] > 0;
			if (bEntered || DebugLevel == 2)
			{
				EnsureRegionSkinned(Region);
			}
			if (bEntered && DebugLevel >= 3 && bHasTrees)
			{
				EnsureRegionRefit(Region);
			}
		}
		DrawDebug(DebugLevel);
	}
#endif

	// One frame's worth per draw (and no overflow when nothing draws).
	for (int32 Region = 0; Region < RegionQueries.Num(); ++Region)
	{
		RegionQueries[Region] = 0;
		RegionTriangles[Region] = 0;
	}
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
	UpdatePose();
	return bHasUpdate;
}


void URogueClimbSurfaceComponent::UpdatePose()
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfacePose);

	const USkeletalMeshComponent* Mesh = DrivingMesh.Get();
	const TArray<FTransform>& ComponentSpace = Mesh->GetComponentSpaceTransforms();
	if (ComponentSpace.IsEmpty())
	{
		return;
	}

	// Per bone: bind space -> world, and bind-pose vertex -> world. UE matrices are row-vector: A * B applies A first.
	const FTransform& ComponentToWorld = Mesh->GetComponentTransform();
	const FMatrix ToWorld = ComponentToWorld.ToMatrixWithScale();
	for (int32 Bone = 0; Bone < MeshBoneIndices.Num(); ++Bone)
	{
		const int32 MeshBone = MeshBoneIndices[Bone];
		const FMatrix Pose = ComponentSpace.IsValidIndex(MeshBone) ? ComponentSpace[MeshBone].ToMatrixWithScale() : FMatrix::Identity;
		BoneToWorld[Bone] = Pose * ToWorld;
		SkinToWorld[Bone] = InverseBind[Bone] * BoneToWorld[Bone];
	}

	UpdatedPoseSerial = PoseSerial;
	UpdatedComponentToWorld = ComponentToWorld;
	bHasUpdate = true;
	// Every region's skin and tree are stale now; each is redone when a query first reaches it.
	++UpdateSerial;

	const URogueClimbSurfaceData& Data = *SurfaceData;
	if (!bHasBoneBoxes || CVarClimbSurfaceSkinAll.GetValueOnGameThread() != 0)
	{
		SkinAllRegions();
		// Every region is skinned already: its exact box is the first test too.
		RegionLooseBounds = RegionBounds;
		return;
	}

	// Loose boxes: each bone box moved by its bone (the box of the moved box), merged per region. See FRogueClimbSurfaceBoneBox.
	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		FBox Box(ForceInit);
		for (int32 Index = Info.FirstBoneBox; Index < Info.FirstBoneBox + Info.NumBoneBoxes; ++Index)
		{
			const FRogueClimbSurfaceBoneBox& BoneBox = Data.BoneBoxes[Index];
			const FMatrix& M = BoneToWorld[BoneBox.Bone];
			const FVector Center = FVector(BoneBox.Min + BoneBox.Max) * 0.5;
			const FVector Extent = FVector(BoneBox.Max - BoneBox.Min) * 0.5;
			const FVector WorldCenter = TransformPositionFast(M, Center);
			const FVector WorldExtent(
				FMath::Abs(M.M[0][0]) * Extent.X + FMath::Abs(M.M[1][0]) * Extent.Y + FMath::Abs(M.M[2][0]) * Extent.Z,
				FMath::Abs(M.M[0][1]) * Extent.X + FMath::Abs(M.M[1][1]) * Extent.Y + FMath::Abs(M.M[2][1]) * Extent.Z,
				FMath::Abs(M.M[0][2]) * Extent.X + FMath::Abs(M.M[1][2]) * Extent.Y + FMath::Abs(M.M[2][2]) * Extent.Z);
			Box += FBox(WorldCenter - WorldExtent, WorldCenter + WorldExtent);
		}
		RegionLooseBounds[Region] = Box.ExpandBy(LooseBoxMargin);
	}
}


void URogueClimbSurfaceComponent::SkinRegion(int32 Region)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfaceSkin);

	// One position per welded vertex, shared by all its triangles; a vertex on a region border is skinned by both regions.
	const URogueClimbSurfaceData& Data = *SurfaceData;
	const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
	FBox Box(ForceInit);
	for (int32 Index = Info.FirstVertex; Index < Info.FirstVertex + Info.NumVertices; ++Index)
	{
		const int32 Vertex = Data.RegionVertices[Index];
		const FVector Skinned = SkinVertex(Data, SkinToWorld, Vertex);
		WorldPositions[Vertex] = Skinned;
		Box += Skinned;
	}
	// The exact box, straight from the skinned vertices: always contains the region's triangles, joints included.
	RegionBounds[Region] = Box;
	RegionSkinned[Region] = UpdateSerial;
	WarnIfOutsideCoarseBounds(Box);

	INC_DWORD_STAT(STAT_ClimbSurfaceRegionsSkinned);
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceVerticesSkinned, Info.NumVertices);
}


void URogueClimbSurfaceComponent::SkinAllRegions()
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfaceSkin);

	const URogueClimbSurfaceData& Data = *SurfaceData;
	for (int32 Vertex = 0; Vertex < Data.NumVertices; ++Vertex)
	{
		WorldPositions[Vertex] = SkinVertex(Data, SkinToWorld, Vertex);
	}
	FBox AllBounds(ForceInit);
	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		FBox Box(ForceInit);
		for (int32 Index = Info.FirstVertex; Index < Info.FirstVertex + Info.NumVertices; ++Index)
		{
			Box += WorldPositions[Data.RegionVertices[Index]];
		}
		RegionBounds[Region] = Box;
		RegionSkinned[Region] = UpdateSerial;
		AllBounds += Box;
	}
	WarnIfOutsideCoarseBounds(AllBounds);

	INC_DWORD_STAT_BY(STAT_ClimbSurfaceRegionsSkinned, Data.Regions.Num());
	INC_DWORD_STAT_BY(STAT_ClimbSurfaceVerticesSkinned, Data.NumVertices);
}


void URogueClimbSurfaceComponent::WarnIfOutsideCoarseBounds(const FBox& SkinnedBox)
{
	if (!bWarnedBounds && !GetCoarseBounds().IsInside(SkinnedBox))
	{
		bWarnedBounds = true;
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: the skinned surface pokes out of %s's bounds + BoundsMargin (%.0f cm); climb queries near the edge may miss it. Raise BoundsMargin."),
			*GetPathName(), *GetNameSafe(DrivingMesh.Get()), BoundsMargin);
	}
}


bool URogueClimbSurfaceComponent::ValidateBoneBoxes() const
{
	const URogueClimbSurfaceData& Data = *SurfaceData;
	if (Data.BoneBoxes.IsEmpty())
	{
		return false;
	}
	for (const FRogueClimbSurfaceRegion& Info : Data.Regions)
	{
		if (Info.NumBoneBoxes <= 0 || Info.FirstBoneBox < 0 || Info.FirstBoneBox + Info.NumBoneBoxes > Data.BoneBoxes.Num())
		{
			return false;
		}
		for (int32 Index = Info.FirstBoneBox; Index < Info.FirstBoneBox + Info.NumBoneBoxes; ++Index)
		{
			if (!Data.Bones.IsValidIndex(Data.BoneBoxes[Index].Bone))
			{
				return false;
			}
		}
	}
	return true;
}


bool URogueClimbSurfaceComponent::ValidateTrees() const
{
	const URogueClimbSurfaceData& Data = *SurfaceData;
	if (Data.Nodes.IsEmpty())
	{
		return false;
	}
	for (const FRogueClimbSurfaceRegion& Info : Data.Regions)
	{
		const int32 EndNode = Info.FirstNode + Info.NumNodes;
		if (Info.NumNodes <= 0 || Info.FirstNode < 0 || EndNode > Data.Nodes.Num())
		{
			return false;
		}
		const int32 EndTriangle = Info.FirstTriangle + Info.NumTriangles;
		for (int32 NodeIndex = Info.FirstNode; NodeIndex < EndNode; ++NodeIndex)
		{
			const FRogueClimbSurfaceNode& Node = Data.Nodes[NodeIndex];
			const bool bValid = Node.IsLeaf()
				? (Node.Index >= Info.FirstTriangle && Node.Index + Node.NumTriangles <= EndTriangle)
				: (NodeIndex + 1 < EndNode && Node.Index > NodeIndex + 1 && Node.Index < EndNode);
			if (!bValid)
			{
				return false;
			}
		}
	}
	return true;
}


int32 URogueClimbSurfaceComponent::GetTreeMode() const
{
	return bHasTrees ? FMath::Clamp(CVarClimbSurfaceBvh.GetValueOnGameThread(), 0, 2) : 0;
}


void URogueClimbSurfaceComponent::RefitRegion(int32 Region)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfaceRefit);
	INC_DWORD_STAT(STAT_ClimbSurfaceRegionsRefit);

	const URogueClimbSurfaceData& Data = *SurfaceData;
	const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
	const FVector Padding(TreeBoxPadding);

	// Children always come after their parent, so walking backwards finishes both before the parent needs them.
	for (int32 NodeIndex = Info.FirstNode + Info.NumNodes - 1; NodeIndex >= Info.FirstNode; --NodeIndex)
	{
		const FRogueClimbSurfaceNode& Node = Data.Nodes[NodeIndex];
		FRogueClimbSurfaceNodeBounds& Bounds = NodeBounds[NodeIndex];
		if (Node.IsLeaf())
		{
			// A leaf: its triangles' corners, as skinned this frame.
			FVector Min(UE_BIG_NUMBER);
			FVector Max(-UE_BIG_NUMBER);
			for (int32 Triangle = Node.Index; Triangle < Node.Index + Node.NumTriangles; ++Triangle)
			{
				const FIntVector& Corners = Data.Triangles[Triangle];
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const FVector& Position = WorldPositions[Corners[Corner]];
					Min = Min.ComponentMin(Position);
					Max = Max.ComponentMax(Position);
				}
			}
			Bounds.Min = Min - Padding;
			Bounds.Max = Max + Padding;
		}
		else
		{
			// An inner node: the union of its two children.
			const FRogueClimbSurfaceNodeBounds& First = NodeBounds[NodeIndex + 1];
			const FRogueClimbSurfaceNodeBounds& Second = NodeBounds[Node.Index];
			Bounds.Min = First.Min.ComponentMin(Second.Min);
			Bounds.Max = First.Max.ComponentMax(Second.Max);
		}
	}
	RegionRefitSkin[Region] = UpdateSerial;
}


void URogueClimbSurfaceComponent::ReportTreeMismatch(const TCHAR* Query, int32 TreeTriangle, double TreeValue, int32 BruteTriangle, double BruteValue)
{
	INC_DWORD_STAT(STAT_ClimbSurfaceTreeMismatches);
	++TreeMismatches;
	// The first few, then one in a hundred: a systematic error would flood the log otherwise.
	if (TreeMismatches <= 10 || TreeMismatches % 100 == 0)
	{
		UE_LOG(LogRogueClimbSurface, Warning, TEXT("ClimbSurface %s: tree and brute force disagree on a %s (#%u): tree triangle %d (%.6f), brute force triangle %d (%.6f)."),
			*GetPathName(), Query, TreeMismatches, TreeTriangle, TreeValue, BruteTriangle, BruteValue);
	}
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


bool URogueClimbSurfaceComponent::GetSurfaceFrame(int32 Triangle, const FVector& Barycentric, FTransform& OutFrame)
{
	if (!EnsureUpdated() || !SurfaceData->Triangles.IsValidIndex(Triangle))
	{
		return false;
	}
	// Straight from the pose: the three corners only, whether or not a query skinned their region this frame.
	const URogueClimbSurfaceData& Data = *SurfaceData;
	const FIntVector& Corners = Data.Triangles[Triangle];
	const FVector A = SkinVertex(Data, SkinToWorld, Corners.X);
	const FVector B = SkinVertex(Data, SkinToWorld, Corners.Y);
	const FVector C = SkinVertex(Data, SkinToWorld, Corners.Z);
	const FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
	const FVector Edge = (B - A).GetSafeNormal();
	if (Normal.IsZero() || Edge.IsZero())
	{
		return false;
	}
	OutFrame = FTransform(FRotationMatrix::MakeFromZX(Normal, Edge).ToQuat(), A * Barycentric.X + B * Barycentric.Y + C * Barycentric.Z);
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


int32 URogueClimbSurfaceComponent::FindRayHit(const FVector& Start, const FVector& Delta, bool bUseTrees, double& InOutBestTime)
{
	const URogueClimbSurfaceData& Data = *SurfaceData;
	const FRayBoxTester Ray(Start, Delta);
	double& BestTime = InOutBestTime;
	int32 BestTriangle = INDEX_NONE;
	FQueryCounters Counters;

	auto TestTriangles = [&](int32 First, int32 Count)
	{
		Counters.TrianglesVisited += uint32(Count);
		for (int32 Triangle = First; Triangle < First + Count; ++Triangle)
		{
			const FIntVector& Corners = Data.Triangles[Triangle];
			double Time = 0.0;
			if (RayHitsTriangle(Start, Delta, WorldPositions[Corners.X], WorldPositions[Corners.Y], WorldPositions[Corners.Z], Time) && Time < BestTime)
			{
				BestTime = Time;
				BestTriangle = Triangle;
			}
		}
	};

	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		// The loose box (from the bones) first; the region is skinned only if the ray reaches it. Then the exact box.
		double Enter = 0.0;
		const FBox& Loose = RegionLooseBounds[Region];
		if (!Ray.Hits(Loose.Min, Loose.Max, BestTime, Enter))
		{
			continue;
		}
		EnsureRegionSkinned(Region);
		const FBox& Box = RegionBounds[Region];
		if (!Ray.Hits(Box.Min, Box.Max, BestTime, Enter))
		{
			continue;
		}
		++Counters.Regions;
		const uint32 VisitedBefore = Counters.TrianglesVisited;
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		if (bUseTrees)
		{
			EnsureRegionRefit(Region);
			RayThroughTree(Data.Nodes, NodeBounds, Info.FirstNode, Ray, FVector::ZeroVector, BestTime, Counters, TestTriangles);
		}
		else
		{
			TestTriangles(Info.FirstTriangle, Info.NumTriangles);
		}
		NoteRegionEntered(Region, int32(Counters.TrianglesVisited - VisitedBefore));
	}

	// A line trace gives every triangle it visits the full test.
	Counters.TrianglesTested = Counters.TrianglesVisited;
	Counters.Commit();
	return BestTriangle;
}


bool URogueClimbSurfaceComponent::LineTrace(const FVector& Start, const FVector& End, float MaxTime, FHitResult& OutHit)
{
	SCOPE_CYCLE_COUNTER(STAT_ClimbSurfaceLineTrace);
	INC_DWORD_STAT(STAT_ClimbSurfaceNumLineTraces);

	if (MaxTime <= 0.0f || !EnsureUpdated())
	{
		return false;
	}

	const FVector Delta = End - Start;
	const int32 TreeMode = GetTreeMode();
	double BestTime = MaxTime;
	const int32 BestTriangle = FindRayHit(Start, Delta, TreeMode != 0, BestTime);
	if (TreeMode == 2)
	{
		double BruteTime = MaxTime;
		const int32 BruteTriangle = FindRayHit(Start, Delta, false, BruteTime);
		// The same time is enough: a ray through a shared edge may pick either triangle.
		if ((BestTriangle == INDEX_NONE) != (BruteTriangle == INDEX_NONE) || FMath::Abs(BestTime - BruteTime) > 1.0e-6)
		{
			ReportTreeMismatch(TEXT("line trace"), BestTriangle, BestTime, BruteTriangle, BruteTime);
		}
	}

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
	if (RogueClimbDebug::IsOn(CVarClimbSurfaceDebug))
	{
		DrawTriangle(BestTriangle, FColor::Yellow);
	}
#endif
	return true;
}


template <typename TGeometry>
int32 URogueClimbSurfaceComponent::FindSweepHit(const TGeometry& Geometry, double BoundRadius, const FVector& Start, const FVector& End, const FQuat& Rotation, bool bUseTrees,
	double& InOutBestDistance, FVector& OutPosition, FVector& OutNormal)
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
	const FRayBoxTester Ray(Start, Delta);

	double& BestDistance = InOutBestDistance;
	// Box tests take a fraction of the sweep. An overlap at the start (negative distance) still lets boxes at 0 in.
	double BestTime = FMath::Max(BestDistance / Length, 0.0);
	int32 BestTriangle = INDEX_NONE;
	FQueryCounters Counters;

	auto TestTriangles = [&](int32 First, int32 Count)
	{
		Counters.TrianglesVisited += uint32(Count);
		for (int32 Triangle = First; Triangle < First + Count; ++Triangle)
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

			++Counters.TrianglesTested;
			const Chaos::FTriangleRegister Local = MakeLocalTriangle(A, B, C, Start);
			Chaos::FReal Distance = 0.0;
			Chaos::FVec3 Position;
			Chaos::FVec3 HitNormal;
			// bComputeMTD: an initial overlap comes back as Distance = -penetration, with the push-out normal.
			if (Chaos::GJKRaycast2<Chaos::FReal>(Local, Geometry, StartTM, Chaos::FVec3(Direction), Chaos::FReal(Length),
				Distance, Position, HitNormal, 0.0, /*bComputeMTD*/ true) && Distance < BestDistance)
			{
				BestDistance = Distance;
				BestTime = FMath::Max(BestDistance / Length, 0.0);
				BestTriangle = Triangle;
				OutPosition = Start + FVector(Position);
				OutNormal = FVector(HitNormal);
			}
		}
	};

	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		// The region's boxes grown by the shape: a ray against them = the shape's centre against the region. Same for the
		// tree. The loose box (from the bones) first; the region is skinned only if the sweep reaches it.
		double Enter = 0.0;
		const FBox& Loose = RegionLooseBounds[Region];
		if (!Ray.Hits(Loose.Min - ShapeExtent, Loose.Max + ShapeExtent, BestTime, Enter))
		{
			continue;
		}
		EnsureRegionSkinned(Region);
		const FBox& Box = RegionBounds[Region];
		if (!Ray.Hits(Box.Min - ShapeExtent, Box.Max + ShapeExtent, BestTime, Enter))
		{
			continue;
		}
		++Counters.Regions;
		const uint32 VisitedBefore = Counters.TrianglesVisited;
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		if (bUseTrees)
		{
			EnsureRegionRefit(Region);
			RayThroughTree(Data.Nodes, NodeBounds, Info.FirstNode, Ray, ShapeExtent, BestTime, Counters, TestTriangles);
		}
		else
		{
			TestTriangles(Info.FirstTriangle, Info.NumTriangles);
		}
		NoteRegionEntered(Region, int32(Counters.TrianglesVisited - VisitedBefore));
	}

	Counters.Commit();
	return BestTriangle;
}


template <typename TGeometry>
bool URogueClimbSurfaceComponent::SweepGeometry(const TGeometry& Geometry, double BoundRadius, const FVector& Start, const FVector& End, const FQuat& Rotation, float MaxTime, FHitResult& OutHit)
{
	const FVector Delta = End - Start;
	const double Length = Delta.Size();
	const FVector Direction = Delta / Length;

	const int32 TreeMode = GetTreeMode();
	double BestDistance = double(MaxTime) * Length;
	FVector BestPosition = FVector::ZeroVector;
	FVector BestNormal = FVector::ZeroVector;
	const int32 BestTriangle = FindSweepHit(Geometry, BoundRadius, Start, End, Rotation, TreeMode != 0, BestDistance, BestPosition, BestNormal);
	if (TreeMode == 2)
	{
		double BruteDistance = double(MaxTime) * Length;
		FVector BrutePosition = FVector::ZeroVector;
		FVector BruteNormal = FVector::ZeroVector;
		const int32 BruteTriangle = FindSweepHit(Geometry, BoundRadius, Start, End, Rotation, false, BruteDistance, BrutePosition, BruteNormal);
		// GJK runs in single precision: a hundredth of a centimetre either way is the same hit.
		if ((BestTriangle == INDEX_NONE) != (BruteTriangle == INDEX_NONE) || FMath::Abs(BestDistance - BruteDistance) > 0.01)
		{
			ReportTreeMismatch(TEXT("sweep"), BestTriangle, BestDistance, BruteTriangle, BruteDistance);
		}
	}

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
	if (RogueClimbDebug::IsOn(CVarClimbSurfaceDebug))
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
int32 URogueClimbSurfaceComponent::FindOverlap(const TGeometry& Geometry, double BoundRadius, const FVector& Position, const FQuat& Rotation, bool bUseTrees)
{
	const URogueClimbSurfaceData& Data = *SurfaceData;
	const FBox QueryBox = ShapeBounds(Position, Rotation, Geometry.GetRadiusf(), BoundRadius - double(Geometry.GetRadiusf()));
	const VectorRegister4Float Translation = VectorZeroFloat();
	const VectorRegister4Float RotationSimd = MakeVectorRegisterFloat(float(Rotation.X), float(Rotation.Y), float(Rotation.Z), float(Rotation.W));
	FQueryCounters Counters;
	int32 Found = INDEX_NONE;

	// True once it finds one, which ends the walk.
	auto TestTriangles = [&](int32 First, int32 Count) -> bool
	{
		Counters.TrianglesVisited += uint32(Count);
		for (int32 Triangle = First; Triangle < First + Count; ++Triangle)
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

			++Counters.TrianglesTested;
			const Chaos::FTriangleRegister Local = MakeLocalTriangle(A, B, C, Position);
			const VectorRegister4Float InitialDir = MakeVectorRegisterFloat(float(Normal.X), float(Normal.Y), float(Normal.Z), 0.0f);
			if (Chaos::GJKIntersectionSimd(Local, Geometry, Translation, RotationSimd, 0.0f, InitialDir))
			{
				Found = Triangle;
				return true;
			}
		}
		return false;
	};

	for (int32 Region = 0; Region < Data.Regions.Num() && Found == INDEX_NONE; ++Region)
	{
		if (!RegionLooseBounds[Region].Intersect(QueryBox))
		{
			continue;
		}
		EnsureRegionSkinned(Region);
		if (!RegionBounds[Region].Intersect(QueryBox))
		{
			continue;
		}
		++Counters.Regions;
		const uint32 VisitedBefore = Counters.TrianglesVisited;
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		if (bUseTrees)
		{
			EnsureRegionRefit(Region);
			BoxThroughTree(Data.Nodes, NodeBounds, Info.FirstNode, QueryBox, Counters, TestTriangles);
		}
		else
		{
			TestTriangles(Info.FirstTriangle, Info.NumTriangles);
		}
		NoteRegionEntered(Region, int32(Counters.TrianglesVisited - VisitedBefore));
	}

	Counters.Commit();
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
	const int32 TreeMode = GetTreeMode();
	int32 Found = INDEX_NONE;
	int32 BruteFound = INDEX_NONE;
	if (HalfSegment <= UE_KINDA_SMALL_NUMBER)
	{
		const Chaos::TSphere<Chaos::FReal, 3> Sphere(Chaos::FVec3::ZeroVector, Radius);
		Found = FindOverlap(Sphere, Radius, Position, Rotation, TreeMode != 0);
		if (TreeMode == 2)
		{
			BruteFound = FindOverlap(Sphere, Radius, Position, Rotation, false);
		}
	}
	else
	{
		const Chaos::FCapsule Capsule(Chaos::FVec3(0.0, 0.0, -HalfSegment), Chaos::FVec3(0.0, 0.0, HalfSegment), Radius);
		Found = FindOverlap(Capsule, Radius + HalfSegment, Position, Rotation, TreeMode != 0);
		if (TreeMode == 2)
		{
			BruteFound = FindOverlap(Capsule, Radius + HalfSegment, Position, Rotation, false);
		}
	}
	// Any overlapping triangle answers "yes", and the two walks meet them in a different order: compare yes / no only.
	if (TreeMode == 2 && (Found == INDEX_NONE) != (BruteFound == INDEX_NONE))
	{
		ReportTreeMismatch(TEXT("overlap"), Found, Found != INDEX_NONE ? 1.0 : 0.0, BruteFound, BruteFound != INDEX_NONE ? 1.0 : 0.0);
	}

#if ENABLE_DRAW_DEBUG
	if (Found != INDEX_NONE && RogueClimbDebug::IsOn(CVarClimbSurfaceDebug))
	{
		DrawTriangle(Found, FColor::Red);
	}
#endif
	return Found != INDEX_NONE;
}


void URogueClimbSurfaceComponent::NoteRegionEntered(int32 Region, int32 NumTriangles)
{
	if (RegionQueries.IsValidIndex(Region))
	{
		++RegionQueries[Region];
		RegionTriangles[Region] += uint32(NumTriangles);
	}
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
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		const uint32 Queries = RegionQueries.IsValidIndex(Region) ? RegionQueries[Region] : 0;
		if (Queries > 0)
		{
			// Entered by climb queries since the last draw: bold, over the giant, with what it cost.
			const FColor Color = FColor::MakeRandomSeededColor(Region + 1);
			DrawDebugBox(World, Box.GetCenter(), Box.GetExtent(), Color, false, -1.0f, SDPG_Foreground, 6.0f);
			DrawDebugString(World, Box.GetCenter(), FString::Printf(TEXT("%s: %u queries, %s tris (of %d)"), *Info.Bone.ToString(), Queries,
				*FString::FormatAsNumber(int32(RegionTriangles[Region])), Info.NumTriangles), nullptr, Color, 0.0f, true, 1.2f);
		}
		else
		{
			// Not entered: its loose box (from the bones), what a query tests before skinning the region.
			const FBox& Loose = RegionLooseBounds[Region];
			const FColor Grey(120, 120, 120);
			DrawDebugBox(World, Loose.GetCenter(), Loose.GetExtent(), Grey, false, -1.0f, SDPG_World, 0.5f);
			DrawDebugString(World, Loose.GetCenter(), FString::Printf(TEXT("%s (%d)"), *Info.Bone.ToString(), Info.NumTriangles), nullptr, Grey, 0.0f, false, 0.8f);
		}
	}

	if (Level == 2)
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

	if (Level >= 3 && bHasTrees)
	{
		// The leaf boxes of the regions the queries entered (refit in the tick): tight where the region moves rigidly,
		// stretched where triangles span a bending joint.
		for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
		{
			if (RegionQueries[Region] == 0 || RegionRefitSkin[Region] != UpdateSerial)
			{
				continue;
			}
			const FColor Color = FColor::MakeRandomSeededColor(Region + 1);
			const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
			for (int32 NodeIndex = Info.FirstNode; NodeIndex < Info.FirstNode + Info.NumNodes; ++NodeIndex)
			{
				if (Data.Nodes[NodeIndex].IsLeaf())
				{
					const FRogueClimbSurfaceNodeBounds& Bounds = NodeBounds[NodeIndex];
					DrawDebugBox(World, (Bounds.Min + Bounds.Max) * 0.5, (Bounds.Max - Bounds.Min) * 0.5, Color, false, -1.0f, SDPG_World, 0.0f);
				}
			}
		}
	}
#endif
}
