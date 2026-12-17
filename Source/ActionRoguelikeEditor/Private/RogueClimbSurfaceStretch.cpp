// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueClimbSurfaceStretch.h"

#include "AI/Giant/RogueClimbSurfaceData.h"
#include "Algo/BinarySearch.h"
#include "AnimPose.h"
#include "Animation/AnimSequence.h"
#include "Async/ParallelFor.h"
#include "Engine/SkeletalMesh.h"
#include "Math/RandomStream.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"

DEFINE_LOG_CATEGORY_STATIC(LogRogueClimbStretch, Log, All);

namespace
{
	// Pairs are drawn "along the skin": the shortest walk over the triangles (centroid to centroid) from one point to the
	// other's triangle may be at most this many times their straight distance, plus two triangles' size. Rules out pairs
	// across a gap (a hand and the thigh it hangs beside) without needing an exact geodesic.
	constexpr double GeodesicSlack = 1.5;
	// The same pairs every run, so two runs (another clip, a re-bake) compare.
	constexpr int32 RandomSeed = 1977;

	/** A point of the surface: a triangle and its barycentric weights on corners X, Y, Z. */
	struct FSkinPoint
	{
		int32 Triangle = INDEX_NONE;
		FVector Barycentric = FVector::ZeroVector;
	};

	/** The skin's frame at a point, built as URogueClimbSurfaceComponent::GetSurfaceFrame builds it: Z = the outside normal, X = along A -> B. */
	struct FPointFrame
	{
		FVector Origin = FVector::ZeroVector;
		FVector X = FVector::XAxisVector;
		FVector Y = FVector::YAxisVector;
		FVector Z = FVector::ZAxisVector;
		bool bValid = false;
	};

	FPointFrame MakeFrame(const TArray<FVector>& Positions, const FIntVector& Corners, const FVector& Barycentric)
	{
		FPointFrame Frame;
		const FVector& A = Positions[Corners.X];
		const FVector& B = Positions[Corners.Y];
		const FVector& C = Positions[Corners.Z];
		const FVector Normal = FVector::CrossProduct(B - A, C - A).GetSafeNormal();
		const FVector Edge = (B - A).GetSafeNormal();
		if (Normal.IsZero() || Edge.IsZero())
		{
			return Frame;
		}
		const FMatrix Axes = FRotationMatrix::MakeFromZX(Normal, Edge);
		Frame.X = Axes.GetUnitAxis(EAxis::X);
		Frame.Y = Axes.GetUnitAxis(EAxis::Y);
		Frame.Z = Axes.GetUnitAxis(EAxis::Z);
		Frame.Origin = A * Barycentric.X + B * Barycentric.Y + C * Barycentric.Z;
		Frame.bValid = true;
		return Frame;
	}

	struct FPair
	{
		FSkinPoint A;
		FSkinPoint B;
		int32 Band = 0;
		// The normals are at least StretchTurnedPairDegrees apart in the bind pose: two faces, as across a corner.
		bool bTurned = false;
		int32 RegionA = INDEX_NONE;
		int32 RegionB = INDEX_NONE;
		float BindDistance = 0.0f;
		float BindAngle = 0.0f;
		// Every corner of both triangles skinned wholly to this one bone (Bones index): the pair moves rigidly, so its
		// drift and span change must read ~0. The self-check of the skinning and the pose.
		int32 RigidBone = INDEX_NONE;
	};

	/** One pair at one frame: B in A's frame, their distance and the angle between their normals. Distance < 0 = unreadable. */
	struct FPairFrame
	{
		FVector3f Local = FVector3f::ZeroVector;
		float Distance = -1.0f;
		float Angle = 0.0f;
	};

	/** One pair over one clip (times in seconds into the clip). */
	struct FClipResult
	{
		bool bValid = false;
		// The most the distance changes within the window: shorter at SpanShort, longer at SpanLong.
		float Span = 0.0f;
		float SpanShort = 0.0f;
		float SpanLong = 0.0f;
		// The fastest the distance changes between two frames (cm/s), ending at RateAt.
		float Rate = 0.0f;
		float RateAt = 0.0f;
		// The farthest B moves in A's frame within the window (anchored at DriftFrom, still riding at DriftTo).
		float Drift = 0.0f;
		float DriftFrom = 0.0f;
		float DriftTo = 0.0f;
		// The most B's height over A's plane changes within the window: the drift's part along A's normal (a pose riding A
		// floats or sinks by it).
		float DriftNormal = 0.0f;
		// The most the angle between the normals changes within the window (degrees): smaller at TurnLow, larger at TurnHigh.
		float Turn = 0.0f;
		float TurnLow = 0.0f;
		float TurnHigh = 0.0f;
	};

	/** One pair's worst over every clip, and where each worst is. */
	struct FPairResult
	{
		FClipResult Span;
		int32 SpanClip = INDEX_NONE;
		FClipResult Rate;
		int32 RateClip = INDEX_NONE;
		FClipResult Drift;
		int32 DriftClip = INDEX_NONE;
		float DriftNormal = 0.0f;
		FClipResult Turn;
		int32 TurnClip = INDEX_NONE;
	};

	struct FClipInfo
	{
		FString Name;
		float Length = 0.0f;
		int32 Frames = 0;
	};

	/**
	 * Every change is measured between two frames at most WindowFrames apart (taken at the earlier one, still there at the
	 * later): with a window as long as the clip, the whole clip's range.
	 */
	FClipResult MeasureClip(const FPairFrame* Frames, const TArray<float>& Times, float SampleRate, int32 WindowFrames)
	{
		FClipResult Result;
		const int32 NumFrames = Times.Num();
		int32 Previous = INDEX_NONE;
		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			const FPairFrame& Sample = Frames[Frame];
			if (Sample.Distance < 0.0f)
			{
				continue;
			}
			Result.bValid = true;
			if (Previous == Frame - 1 && Previous != INDEX_NONE)
			{
				const float Rate = FMath::Abs(Sample.Distance - Frames[Previous].Distance) * SampleRate;
				if (Rate > Result.Rate)
				{
					Result.Rate = Rate;
					Result.RateAt = Times[Frame];
				}
			}
			Previous = Frame;

			for (int32 Earlier = FMath::Max(0, Frame - WindowFrames); Earlier < Frame; ++Earlier)
			{
				const FPairFrame& Then = Frames[Earlier];
				if (Then.Distance < 0.0f)
				{
					continue;
				}
				const float Span = FMath::Abs(Sample.Distance - Then.Distance);
				if (Span > Result.Span)
				{
					Result.Span = Span;
					const bool bLongerNow = Sample.Distance > Then.Distance;
					Result.SpanShort = bLongerNow ? Times[Earlier] : Times[Frame];
					Result.SpanLong = bLongerNow ? Times[Frame] : Times[Earlier];
				}
				// The drift: B's position in A's frame now against then (the anchor taken then, still ridden now).
				const float Drift = FVector3f::Dist(Sample.Local, Then.Local);
				if (Drift > Result.Drift)
				{
					Result.Drift = Drift;
					Result.DriftFrom = Times[Earlier];
					Result.DriftTo = Times[Frame];
				}
				Result.DriftNormal = FMath::Max(Result.DriftNormal, FMath::Abs(Sample.Local.Z - Then.Local.Z));
				const float Turn = FMath::Abs(Sample.Angle - Then.Angle);
				if (Turn > Result.Turn)
				{
					Result.Turn = Turn;
					const bool bWiderNow = Sample.Angle > Then.Angle;
					Result.TurnLow = bWiderNow ? Times[Earlier] : Times[Frame];
					Result.TurnHigh = bWiderNow ? Times[Frame] : Times[Earlier];
				}
			}
		}
		return Result;
	}

	/** The P-th fraction of the values (sorts them). */
	float Percentile(TArray<float>& Values, double P)
	{
		if (Values.IsEmpty())
		{
			return 0.0f;
		}
		Values.Sort();
		const int32 Index = FMath::Clamp(FMath::CeilToInt32(P * Values.Num()) - 1, 0, Values.Num() - 1);
		return Values[Index];
	}
}


void RogueClimbSurfaceStretch::Measure(URogueClimbSurfaceData& Surface)
{
#if WITH_EDITORONLY_DATA
	const double StartSeconds = FPlatformTime::Seconds();
	const FString AssetName = Surface.GetName();

	// ---- Checks ----
	if (!Surface.IsBaked())
	{
		UE_LOG(LogRogueClimbStretch, Error, TEXT("%s: bake the surface first (Bake)."), *AssetName);
		return;
	}
	USkeletalMesh* PoseMesh = Surface.StretchPoseMesh ? Surface.StretchPoseMesh.Get() : Surface.SourceMesh.Get();
	if (!PoseMesh)
	{
		UE_LOG(LogRogueClimbStretch, Error, TEXT("%s: set Stretch Pose Mesh (the creature's animated mesh) or Source Mesh."), *AssetName);
		return;
	}
	TArray<const UAnimSequence*> Clips;
	for (const TObjectPtr<UAnimSequence>& Clip : Surface.StretchAnimations)
	{
		if (!Clip)
		{
			continue;
		}
		if (Clip->IsValidAdditive())
		{
			UE_LOG(LogRogueClimbStretch, Warning, TEXT("%s: %s is additive (not a whole pose); skipped."), *AssetName, *Clip->GetName());
			continue;
		}
		Clips.Add(Clip.Get());
	}
	if (Clips.IsEmpty())
	{
		UE_LOG(LogRogueClimbStretch, Error, TEXT("%s: add the creature's clips to Stretch Animations."), *AssetName);
		return;
	}
	TArray<double> BandEdges;
	for (const float Edge : Surface.StretchBandEdges)
	{
		if (Edge > 0.0f && (BandEdges.IsEmpty() || Edge > BandEdges.Last()))
		{
			BandEdges.Add(Edge);
		}
	}
	if (BandEdges.Num() < 2)
	{
		UE_LOG(LogRogueClimbStretch, Error, TEXT("%s: Stretch Band Edges needs at least two ascending distances (e.g. 25, 50, 100, 200)."), *AssetName);
		return;
	}
	const int32 NumBands = BandEdges.Num() - 1;
	const double Scale = Surface.StretchScale;
	const float SampleRate = Surface.StretchSampleRate;
	// Changes are measured between frames at most this far apart; 0 = anywhere in the clip.
	const float WindowSeconds = Surface.StretchWindowSeconds;
	const int32 WindowFrames = WindowSeconds > 0.0f ? FMath::Max(1, FMath::RoundToInt32(WindowSeconds * SampleRate)) : MAX_int32 / 2;
	const FString WindowText = WindowSeconds > 0.0f ? FString::Printf(TEXT("within %.1f s"), WindowSeconds) : FString(TEXT("anywhere in a clip"));

	const URogueClimbSurfaceData& Data = Surface;
	const int32 NumVertices = Data.NumVertices;
	const int32 NumTriangles = Data.NumTriangles;

	// ---- The surface in the bind pose, at the creature's scale ----
	TArray<FVector> BindPositions;
	BindPositions.SetNumUninitialized(NumVertices);
	for (int32 Vertex = 0; Vertex < NumVertices; ++Vertex)
	{
		BindPositions[Vertex] = FVector(Data.Positions[Vertex]) * Scale;
	}
	TArray<int32> TriangleRegion;
	TriangleRegion.Init(INDEX_NONE, NumTriangles);
	for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
	{
		const FRogueClimbSurfaceRegion& Info = Data.Regions[Region];
		for (int32 Triangle = Info.FirstTriangle; Triangle < Info.FirstTriangle + Info.NumTriangles && Triangle < NumTriangles; ++Triangle)
		{
			TriangleRegion[Triangle] = Region;
		}
	}
	TArray<FVector> Centroids;
	TArray<double> Radii;
	TArray<double> CumulativeArea;
	Centroids.SetNumUninitialized(NumTriangles);
	Radii.SetNumUninitialized(NumTriangles);
	CumulativeArea.SetNumUninitialized(NumTriangles);
	double TotalArea = 0.0;
	double TotalEdge = 0.0;
	double LargestRadius = 0.0;
	for (int32 Triangle = 0; Triangle < NumTriangles; ++Triangle)
	{
		const FIntVector& Corners = Data.Triangles[Triangle];
		const FVector& A = BindPositions[Corners.X];
		const FVector& B = BindPositions[Corners.Y];
		const FVector& C = BindPositions[Corners.Z];
		const FVector Centroid = (A + B + C) / 3.0;
		Centroids[Triangle] = Centroid;
		Radii[Triangle] = FMath::Max3(FVector::Dist(A, Centroid), FVector::Dist(B, Centroid), FVector::Dist(C, Centroid));
		LargestRadius = FMath::Max(LargestRadius, Radii[Triangle]);
		TotalArea += 0.5 * FVector::CrossProduct(B - A, C - A).Size();
		CumulativeArea[Triangle] = TotalArea;
		TotalEdge += FVector::Dist(A, B) + FVector::Dist(B, C) + FVector::Dist(C, A);
	}
	const double MeanEdge = NumTriangles > 0 ? TotalEdge / (3.0 * NumTriangles) : 0.0;

	// Neighbours across shared edges (the surface is welded: one vertex index per position).
	TMap<uint64, TArray<int32, TInlineAllocator<2>>> EdgeTriangles;
	EdgeTriangles.Reserve(NumTriangles * 3 / 2);
	auto EdgeKey = [](int32 V0, int32 V1)
	{
		return (uint64(uint32(FMath::Min(V0, V1))) << 32) | uint64(uint32(FMath::Max(V0, V1)));
	};
	for (int32 Triangle = 0; Triangle < NumTriangles; ++Triangle)
	{
		const FIntVector& Corners = Data.Triangles[Triangle];
		EdgeTriangles.FindOrAdd(EdgeKey(Corners.X, Corners.Y)).Add(Triangle);
		EdgeTriangles.FindOrAdd(EdgeKey(Corners.Y, Corners.Z)).Add(Triangle);
		EdgeTriangles.FindOrAdd(EdgeKey(Corners.Z, Corners.X)).Add(Triangle);
	}
	TArray<TArray<int32, TInlineAllocator<3>>> Neighbours;
	Neighbours.SetNum(NumTriangles);
	for (const TPair<uint64, TArray<int32, TInlineAllocator<2>>>& Edge : EdgeTriangles)
	{
		for (const int32 First : Edge.Value)
		{
			for (const int32 Second : Edge.Value)
			{
				if (First != Second)
				{
					Neighbours[First].AddUnique(Second);
				}
			}
		}
	}

	// ---- Draw the pairs ----
	FScopedSlowTask PairTask(1.0f, FText::FromString(TEXT("Measure Stretch: drawing pairs along the skin")));
	PairTask.MakeDialog();
	FRandomStream Random(RandomSeed);
	TArray<FPair> Pairs;
	TArray<int32> PairsInBand;
	PairsInBand.Init(0, NumBands);
	const int32 PairsPerBand = Surface.StretchPairsPerBand;
	const double WalkLimit = GeodesicSlack * BandEdges.Last() + 2.0 * LargestRadius;
	const double TurnedCos = FMath::Cos(FMath::DegreesToRadians(double(Surface.StretchTurnedPairDegrees)));
	TArray<double> WalkDistance;
	TArray<int32> WalkStamp;
	WalkDistance.Init(0.0, NumTriangles);
	WalkStamp.Init(INDEX_NONE, NumTriangles);
	struct FWalkNode
	{
		double Distance;
		int32 Triangle;
		bool operator<(const FWalkNode& Other) const { return Distance < Other.Distance; }
	};
	TArray<FWalkNode> Heap;
	TArray<int32> Reached;
	TArray<int32> Candidates;

	auto FaceNormal = [&](int32 Triangle)
	{
		const FIntVector& Corners = Data.Triangles[Triangle];
		return FVector::CrossProduct(BindPositions[Corners.Y] - BindPositions[Corners.X], BindPositions[Corners.Z] - BindPositions[Corners.X]).GetSafeNormal();
	};
	auto RandomBarycentric = [&Random]()
	{
		double U = Random.FRand();
		double V = Random.FRand();
		if (U + V > 1.0)
		{
			U = 1.0 - U;
			V = 1.0 - V;
		}
		return FVector(1.0 - U - V, U, V);
	};
	// The one bone all three corners are skinned to (a weight of 1), or none.
	auto RigidBoneOf = [&Data](int32 Triangle)
	{
		const FIntVector& Corners = Data.Triangles[Triangle];
		int32 Bone = INDEX_NONE;
		for (const int32 Vertex : { Corners.X, Corners.Y, Corners.Z })
		{
			const int32 Start = Data.InfluenceStart[Vertex];
			const int32 End = Data.InfluenceStart[Vertex + 1];
			int32 Only = INDEX_NONE;
			for (int32 Influence = Start; Influence < End; ++Influence)
			{
				if (Data.InfluenceWeights[Influence] >= 0.999f)
				{
					Only = Data.InfluenceBones[Influence];
				}
			}
			if (Only == INDEX_NONE || (Bone != INDEX_NONE && Only != Bone))
			{
				return int32(INDEX_NONE);
			}
			Bone = Only;
		}
		return Bone;
	};
	auto PointOf = [&](const FSkinPoint& Point)
	{
		const FIntVector& Corners = Data.Triangles[Point.Triangle];
		return BindPositions[Corners.X] * Point.Barycentric.X + BindPositions[Corners.Y] * Point.Barycentric.Y + BindPositions[Corners.Z] * Point.Barycentric.Z;
	};

	const int32 MaxAttempts = PairsPerBand * NumBands * 4;
	for (int32 Attempt = 0; Attempt < MaxAttempts && TotalArea > 0.0; ++Attempt)
	{
		bool bAllFull = true;
		for (int32 Band = 0; Band < NumBands; ++Band)
		{
			bAllFull &= PairsInBand[Band] >= PairsPerBand;
		}
		if (bAllFull)
		{
			break;
		}

		// A: area-weighted, so every square metre of skin is as likely.
		FSkinPoint A;
		A.Triangle = FMath::Clamp(Algo::UpperBound(CumulativeArea, Random.FRand() * TotalArea), 0, NumTriangles - 1);
		A.Barycentric = RandomBarycentric();
		const FVector PointA = PointOf(A);
		const FVector NormalA = FaceNormal(A.Triangle);
		if (NormalA.IsZero())
		{
			continue;
		}

		// The walk over the skin from A (Dijkstra over the triangles, centroid to centroid).
		Heap.Reset();
		Reached.Reset();
		WalkStamp[A.Triangle] = Attempt;
		WalkDistance[A.Triangle] = FVector::Dist(Centroids[A.Triangle], PointA);
		Heap.HeapPush({ WalkDistance[A.Triangle], A.Triangle });
		while (!Heap.IsEmpty())
		{
			FWalkNode Node;
			Heap.HeapPop(Node);
			if (Node.Distance > WalkDistance[Node.Triangle])
			{
				continue;
			}
			if (Node.Distance > WalkLimit)
			{
				break;
			}
			Reached.Add(Node.Triangle);
			for (const int32 Next : Neighbours[Node.Triangle])
			{
				const double Distance = Node.Distance + FVector::Dist(Centroids[Node.Triangle], Centroids[Next]);
				if (WalkStamp[Next] != Attempt || Distance < WalkDistance[Next])
				{
					WalkStamp[Next] = Attempt;
					WalkDistance[Next] = Distance;
					Heap.HeapPush({ Distance, Next });
				}
			}
		}

		// B: one per band still short of pairs, on a triangle the walk reached about as directly as a straight line would.
		for (int32 Band = 0; Band < NumBands; ++Band)
		{
			if (PairsInBand[Band] >= PairsPerBand)
			{
				continue;
			}
			const double Low = BandEdges[Band];
			const double High = BandEdges[Band + 1];
			Candidates.Reset();
			for (const int32 Triangle : Reached)
			{
				const double Straight = FVector::Dist(Centroids[Triangle], PointA);
				if (Straight + Radii[Triangle] >= Low && Straight - Radii[Triangle] < High
					&& WalkDistance[Triangle] <= GeodesicSlack * Straight + 2.0 * Radii[Triangle])
				{
					Candidates.Add(Triangle);
				}
			}
			for (int32 Try = 0; Try < 16 && !Candidates.IsEmpty(); ++Try)
			{
				FSkinPoint B;
				B.Triangle = Candidates[Random.RandRange(0, Candidates.Num() - 1)];
				B.Barycentric = RandomBarycentric();
				const double Distance = FVector::Dist(PointOf(B), PointA);
				if (Distance < Low || Distance >= High)
				{
					continue;
				}
				const FVector NormalB = FaceNormal(B.Triangle);
				if (NormalB.IsZero())
				{
					continue;
				}
				FPair& Pair = Pairs.AddDefaulted_GetRef();
				Pair.A = A;
				Pair.B = B;
				Pair.Band = Band;
				const double Cos = FMath::Clamp(FVector::DotProduct(NormalA, NormalB), -1.0, 1.0);
				Pair.bTurned = Cos <= TurnedCos;
				Pair.RegionA = TriangleRegion[A.Triangle];
				Pair.RegionB = TriangleRegion[B.Triangle];
				Pair.BindDistance = float(Distance);
				Pair.BindAngle = float(FMath::RadiansToDegrees(FMath::Acos(Cos)));
				Pair.RigidBone = RigidBoneOf(A.Triangle);
				if (Pair.RigidBone != RigidBoneOf(B.Triangle))
				{
					Pair.RigidBone = INDEX_NONE;
				}
				++PairsInBand[Band];
				break;
			}
		}
	}
	PairTask.EnterProgressFrame(1.0f);
	if (Pairs.IsEmpty())
	{
		UE_LOG(LogRogueClimbStretch, Error, TEXT("%s: no pairs could be drawn (is the surface smaller than the first band, %.0f cm at scale %.1f?)."),
			*AssetName, BandEdges[0], Scale);
		return;
	}
	const int32 NumPairs = Pairs.Num();

	// Only the corners of the pairs' triangles are skinned.
	TArray<int32> NeededVertices;
	{
		TBitArray<> Needed(false, NumVertices);
		for (const FPair& Pair : Pairs)
		{
			for (const int32 Triangle : { Pair.A.Triangle, Pair.B.Triangle })
			{
				const FIntVector& Corners = Data.Triangles[Triangle];
				Needed[Corners.X] = true;
				Needed[Corners.Y] = true;
				Needed[Corners.Z] = true;
			}
		}
		for (TConstSetBitIterator<> It(Needed); It; ++It)
		{
			NeededVertices.Add(It.GetIndex());
		}
	}

	// ---- The skin, as URogueClimbSurfaceComponent::UpdatePose builds it ----
	// Bones by name on the animated mesh; a missing one rides on the root, as in the game.
	const FReferenceSkeleton& RefSkeleton = PoseMesh->GetRefSkeleton();
	const int32 NumMeshBones = RefSkeleton.GetNum();
	const int32 NumBones = Data.Bones.Num();
	TArray<int32> MeshBoneIndices;
	TArray<FMatrix> InverseBind;
	MeshBoneIndices.SetNum(NumBones);
	InverseBind.SetNum(NumBones);
	TArray<FName> MissingBones;
	for (int32 Bone = 0; Bone < NumBones; ++Bone)
	{
		const int32 MeshBone = RefSkeleton.FindBoneIndex(Data.Bones[Bone].Name);
		if (MeshBone == INDEX_NONE)
		{
			MissingBones.Add(Data.Bones[Bone].Name);
		}
		MeshBoneIndices[Bone] = MeshBone == INDEX_NONE ? 0 : MeshBone;
		InverseBind[Bone] = Data.Bones[Bone].BindPose.ToMatrixWithScale().Inverse();
	}
	if (!MissingBones.IsEmpty())
	{
		UE_LOG(LogRogueClimbStretch, Warning, TEXT("%s: %d bones aren't on %s (their vertices ride the root): %s"), *AssetName, MissingBones.Num(),
			*PoseMesh->GetName(), *FString::JoinBy(MissingBones, TEXT(", "), [](const FName& Name) { return Name.ToString(); }));
	}

	FAnimPoseEvaluationOptions Options;
	Options.OptionalSkeletalMesh = PoseMesh;
	Options.bExtractRootMotion = false;
	Options.bIncorporateRootMotionIntoPose = false;
	Options.bEvaluateCurves = false;

	TArray<FClipInfo> ClipInfos;
	int32 TotalFrames = 0;
	for (const UAnimSequence* Clip : Clips)
	{
		FClipInfo& Info = ClipInfos.AddDefaulted_GetRef();
		Info.Name = Clip->GetName();
		Info.Length = float(Clip->GetPlayLength());
		// Every frame, the last included: a one-shot (an attack) ends somewhere else than it starts.
		Info.Frames = FMath::Max(1, FMath::CeilToInt32(Info.Length * SampleRate)) + 1;
		TotalFrames += Info.Frames;
	}

	TArray<FPairResult> Results;
	Results.SetNum(NumPairs);
	// Per clip and band: the worst span change and drift in that clip.
	TArray<TArray<float>> ClipBandSpan;
	TArray<TArray<float>> ClipBandDrift;
	ClipBandSpan.SetNum(Clips.Num());
	ClipBandDrift.SetNum(Clips.Num());

	FScopedSlowTask ClipTask(float(TotalFrames), FText::FromString(TEXT("Measure Stretch: skinning the clips")));
	ClipTask.MakeDialog(/*bShowCancelButton*/ true);
	bool bCancelled = false;

	const TArray<FTransform>& LocalBindPose = RefSkeleton.GetRefBonePose();
	TArray<FTransform> Current;
	Current.SetNum(NumMeshBones);
	TArray<FMatrix> SkinMatrices;
	SkinMatrices.SetNum(NumBones);
	TArray<FVector> Positions;
	Positions.SetNumZeroed(NumVertices);
	TArray<FPairFrame> Frames;
	TArray<float> Times;
	int32 MeasuredFrames = 0;

	for (int32 ClipIndex = 0; ClipIndex < Clips.Num() && !bCancelled; ++ClipIndex)
	{
		const UAnimSequence* Clip = Clips[ClipIndex];
		const FClipInfo& Info = ClipInfos[ClipIndex];
		const int32 NumFrames = Info.Frames;
		Frames.SetNum(NumPairs * NumFrames);
		Times.SetNum(NumFrames);
		TSet<FName> PoseBones;

		for (int32 Frame = 0; Frame < NumFrames; ++Frame)
		{
			ClipTask.EnterProgressFrame(1.0f, FText::FromString(FString::Printf(TEXT("Measure Stretch: %s"), *Info.Name)));
			if (ClipTask.ShouldCancel())
			{
				bCancelled = true;
				break;
			}
			const double Time = NumFrames > 1 ? double(Info.Length) * Frame / (NumFrames - 1) : 0.0;
			Times[Frame] = float(Time);

			FAnimPose Pose;
			UAnimPoseExtensions::GetAnimPoseAtTime(Clip, Time, Options, Pose);
			const bool bPoseValid = UAnimPoseExtensions::IsValid(Pose);
			if (!bPoseValid)
			{
				UE_LOG(LogRogueClimbStretch, Warning, TEXT("%s: couldn't evaluate %s at %.3f s; skipping that frame."), *AssetName, *Info.Name, Time);
				for (int32 PairIndex = 0; PairIndex < NumPairs; ++PairIndex)
				{
					Frames[PairIndex * NumFrames + Frame] = FPairFrame();
				}
				continue;
			}
			if (PoseBones.IsEmpty())
			{
				TArray<FName> Names;
				UAnimPoseExtensions::GetBoneNames(Pose, Names);
				PoseBones.Append(Names);
				int32 NotInPose = 0;
				for (int32 Bone = 0; Bone < NumMeshBones; ++Bone)
				{
					NotInPose += PoseBones.Contains(RefSkeleton.GetBoneName(Bone)) ? 0 : 1;
				}
				UE_LOG(LogRogueClimbStretch, Display, TEXT("%s: %s poses %d bones; %d of %s's %d bones aren't in it (they keep their bind pose under their parent)."),
					*AssetName, *Info.Name, Names.Num(), NotInPose, *PoseMesh->GetName(), NumMeshBones);
			}

			// Component-space bones (EAnimPoseSpaces::World is component space for FAnimPose); a bone the pose lacks rides its parent.
			for (int32 Bone = 0; Bone < NumMeshBones; ++Bone)
			{
				const FName BoneName = RefSkeleton.GetBoneName(Bone);
				const int32 Parent = RefSkeleton.GetParentIndex(Bone);
				if (PoseBones.Contains(BoneName))
				{
					Current[Bone] = UAnimPoseExtensions::GetBonePose(Pose, BoneName, EAnimPoseSpaces::World);
				}
				else
				{
					Current[Bone] = Parent == INDEX_NONE ? LocalBindPose[Bone] : LocalBindPose[Bone] * Current[Parent];
				}
			}
			for (int32 Bone = 0; Bone < NumBones; ++Bone)
			{
				SkinMatrices[Bone] = InverseBind[Bone] * Current[MeshBoneIndices[Bone]].ToMatrixWithScale();
			}

			// Linear blend, the same as the game's SkinVertex; then the creature's scale.
			ParallelFor(NeededVertices.Num(), [&](int32 Index)
			{
				const int32 Vertex = NeededVertices[Index];
				const FVector Bind(Data.Positions[Vertex]);
				FVector Skinned = FVector::ZeroVector;
				const int32 End = Data.InfluenceStart[Vertex + 1];
				for (int32 Influence = Data.InfluenceStart[Vertex]; Influence < End; ++Influence)
				{
					Skinned += SkinMatrices[Data.InfluenceBones[Influence]].TransformPosition(Bind) * double(Data.InfluenceWeights[Influence]);
				}
				Positions[Vertex] = Skinned * Scale;
			});

			ParallelFor(NumPairs, [&](int32 PairIndex)
			{
				const FPair& Pair = Pairs[PairIndex];
				const FPointFrame FrameA = MakeFrame(Positions, Data.Triangles[Pair.A.Triangle], Pair.A.Barycentric);
				const FPointFrame FrameB = MakeFrame(Positions, Data.Triangles[Pair.B.Triangle], Pair.B.Barycentric);
				FPairFrame& Sample = Frames[PairIndex * NumFrames + Frame];
				if (!FrameA.bValid || !FrameB.bValid)
				{
					Sample = FPairFrame();
					return;
				}
				const FVector Offset = FrameB.Origin - FrameA.Origin;
				Sample.Local = FVector3f(FVector(FVector::DotProduct(Offset, FrameA.X), FVector::DotProduct(Offset, FrameA.Y), FVector::DotProduct(Offset, FrameA.Z)));
				Sample.Distance = float(Offset.Size());
				Sample.Angle = float(FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(FrameA.Z, FrameB.Z), -1.0, 1.0))));
			});
			++MeasuredFrames;
		}
		if (bCancelled)
		{
			break;
		}

		// The clip's worst per pair, then into each pair's worst over every clip.
		TArray<FClipResult> ClipResults;
		ClipResults.SetNum(NumPairs);
		ParallelFor(NumPairs, [&](int32 PairIndex)
		{
			ClipResults[PairIndex] = MeasureClip(&Frames[PairIndex * NumFrames], Times, SampleRate, WindowFrames);
		});
		ClipBandSpan[ClipIndex].Init(0.0f, NumBands);
		ClipBandDrift[ClipIndex].Init(0.0f, NumBands);
		for (int32 PairIndex = 0; PairIndex < NumPairs; ++PairIndex)
		{
			const FClipResult& InClip = ClipResults[PairIndex];
			if (!InClip.bValid)
			{
				continue;
			}
			FPairResult& Result = Results[PairIndex];
			if (Result.SpanClip == INDEX_NONE || InClip.Span > Result.Span.Span) { Result.Span = InClip; Result.SpanClip = ClipIndex; }
			if (Result.RateClip == INDEX_NONE || InClip.Rate > Result.Rate.Rate) { Result.Rate = InClip; Result.RateClip = ClipIndex; }
			if (Result.DriftClip == INDEX_NONE || InClip.Drift > Result.Drift.Drift) { Result.Drift = InClip; Result.DriftClip = ClipIndex; }
			if (Result.TurnClip == INDEX_NONE || InClip.Turn > Result.Turn.Turn) { Result.Turn = InClip; Result.TurnClip = ClipIndex; }
			Result.DriftNormal = FMath::Max(Result.DriftNormal, InClip.DriftNormal);
			const int32 Band = Pairs[PairIndex].Band;
			ClipBandSpan[ClipIndex][Band] = FMath::Max(ClipBandSpan[ClipIndex][Band], InClip.Span);
			ClipBandDrift[ClipIndex][Band] = FMath::Max(ClipBandDrift[ClipIndex][Band], InClip.Drift);
		}
	}
	if (bCancelled)
	{
		UE_LOG(LogRogueClimbStretch, Warning, TEXT("%s: Measure Stretch cancelled; no report written."), *AssetName);
		return;
	}

	// ---- The report ----
	auto RegionName = [&Data](int32 Region)
	{
		return Data.Regions.IsValidIndex(Region) ? Data.Regions[Region].Bone.ToString() : FString(TEXT("?"));
	};
	auto ClipName = [&ClipInfos](int32 Clip)
	{
		return ClipInfos.IsValidIndex(Clip) ? ClipInfos[Clip].Name : FString(TEXT("?"));
	};
	auto BandName = [&BandEdges](int32 Band)
	{
		return FString::Printf(TEXT("%.0f-%.0f cm"), BandEdges[Band], BandEdges[Band + 1]);
	};
	auto DriftWhere = [&](int32 PairIndex)
	{
		const FPairResult& Result = Results[PairIndex];
		const FPair& Pair = Pairs[PairIndex];
		return FString::Printf(TEXT("%s %.2f -> %.2f s, %s / %s"), *ClipName(Result.DriftClip), Result.Drift.DriftFrom, Result.Drift.DriftTo,
			*RegionName(Pair.RegionA), *RegionName(Pair.RegionB));
	};

	FString Report;
	Report += FString::Printf(TEXT("# Skin stretch: %s\n\n"), *AssetName);
	Report += FString::Printf(TEXT("- Surface: %d triangles, %d vertices; triangles average %.1f cm a side at scale %.1f.\n"), NumTriangles, NumVertices, MeanEdge, Scale);
	Report += FString::Printf(TEXT("- Posed on %s at %.0f frames/s; %d frames in all. Every change is measured between two frames %s.\n"),
		*PoseMesh->GetName(), SampleRate, MeasuredFrames, *WindowText);
	Report += TEXT("- Clips:");
	for (const FClipInfo& Info : ClipInfos)
	{
		Report += FString::Printf(TEXT(" %s (%.2f s)"), *Info.Name, Info.Length);
	}
	Report += TEXT("\n");
	Report += FString::Printf(TEXT("- %d pairs along the skin (seed %d):"), NumPairs, RandomSeed);
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		Report += FString::Printf(TEXT(" %s: %d;"), *BandName(Band), PairsInBand[Band]);
	}
	Report += FString::Printf(TEXT(" \"turned\" = normals at least %.0f deg apart in the bind pose.\n"), Surface.StretchTurnedPairDegrees);
	// The self-check: pairs skinned wholly to one bone move rigidly, so they must read ~0.
	int32 RigidPairs = 0;
	float RigidWorstDrift = 0.0f;
	float RigidWorstSpan = 0.0f;
	for (int32 PairIndex = 0; PairIndex < NumPairs; ++PairIndex)
	{
		if (Pairs[PairIndex].RigidBone != INDEX_NONE && Results[PairIndex].DriftClip != INDEX_NONE)
		{
			++RigidPairs;
			RigidWorstDrift = FMath::Max(RigidWorstDrift, Results[PairIndex].Drift.Drift);
			RigidWorstSpan = FMath::Max(RigidWorstSpan, Results[PairIndex].Span.Span);
		}
	}
	const bool bSelfCheckPassed = RigidWorstDrift < 0.5f && RigidWorstSpan < 0.5f;
	Report += FString::Printf(TEXT("- Self-check: %d pairs are skinned wholly to one bone; their worst drift is %.2f cm and span change %.2f cm (both should be ~0): %s.\n\n"),
		RigidPairs, RigidWorstDrift, RigidWorstSpan, RigidPairs == 0 ? TEXT("no such pairs") : (bSelfCheckPassed ? TEXT("passed") : TEXT("FAILED - the pose or the skinning is wrong")));
	struct FGroupStats
	{
		int32 Count = 0;
		float SpanMedian = 0.0f;
		float SpanP95 = 0.0f;
		float SpanWorst = 0.0f;
		float SpanUnder = 0.0f;
		float RateWorst = 0.0f;
		float DriftMedian = 0.0f;
		float DriftP95 = 0.0f;
		float DriftWorst = 0.0f;
		float DriftUnder = 0.0f;
		int32 DriftWorstPair = INDEX_NONE;
		float DriftNormalWorst = 0.0f;
		float TurnP95 = 0.0f;
		float TurnWorst = 0.0f;
	};
	// "Small enough to blend away": the share of pairs under this (cm) is reported next to each median.
	constexpr float SmallChange = 20.0f;
	auto Gather = [&](TFunctionRef<bool(int32)> Filter)
	{
		FGroupStats Stats;
		TArray<float> Spans;
		TArray<float> Drifts;
		TArray<float> Turns;
		int32 SpansUnder = 0;
		int32 DriftsUnder = 0;
		for (int32 PairIndex = 0; PairIndex < NumPairs; ++PairIndex)
		{
			const FPairResult& Result = Results[PairIndex];
			if (Result.DriftClip == INDEX_NONE || !Filter(PairIndex))
			{
				continue;
			}
			++Stats.Count;
			Spans.Add(Result.Span.Span);
			Drifts.Add(Result.Drift.Drift);
			Turns.Add(Result.Turn.Turn);
			SpansUnder += Result.Span.Span < SmallChange ? 1 : 0;
			DriftsUnder += Result.Drift.Drift < SmallChange ? 1 : 0;
			Stats.SpanWorst = FMath::Max(Stats.SpanWorst, Result.Span.Span);
			Stats.RateWorst = FMath::Max(Stats.RateWorst, Result.Rate.Rate);
			Stats.DriftNormalWorst = FMath::Max(Stats.DriftNormalWorst, Result.DriftNormal);
			Stats.TurnWorst = FMath::Max(Stats.TurnWorst, Result.Turn.Turn);
			if (Stats.DriftWorstPair == INDEX_NONE || Result.Drift.Drift > Stats.DriftWorst)
			{
				Stats.DriftWorst = Result.Drift.Drift;
				Stats.DriftWorstPair = PairIndex;
			}
		}
		Stats.SpanMedian = Percentile(Spans, 0.5);
		Stats.SpanP95 = Percentile(Spans, 0.95);
		Stats.DriftMedian = Percentile(Drifts, 0.5);
		Stats.DriftP95 = Percentile(Drifts, 0.95);
		Stats.TurnP95 = Percentile(Turns, 0.95);
		Stats.SpanUnder = Stats.Count > 0 ? 100.0f * SpansUnder / Stats.Count : 0.0f;
		Stats.DriftUnder = Stats.Count > 0 ? 100.0f * DriftsUnder / Stats.Count : 0.0f;
		return Stats;
	};
	TArray<FGroupStats> BandStats;
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		BandStats.Add(Gather([&](int32 PairIndex) { return Pairs[PairIndex].Band == Band; }));
	}
	// What each band stands for in a climb, when the bands are the default ones.
	auto BandMeaning = [&BandEdges](int32 Band)
	{
		const double Low = BandEdges[Band];
		const double High = BandEdges[Band + 1];
		if (Low >= 25.0 && High <= 50.0) { return FString(TEXT("two hands on the skin")); }
		if (Low >= 50.0 && High <= 100.0) { return FString(TEXT("the body and one of its holds")); }
		if (Low >= 100.0 && High <= 200.0) { return FString(TEXT("a corner turn's start and its end")); }
		return FString(TEXT("two spots this far apart"));
	};

	Report += TEXT("## What this measures\n\n");
	Report += TEXT("The climber rides the giant's skin: the body follows the skin under it, each hand and foot follows its own hold. When the skin ")
		TEXT("between two spots stretches, bends or folds, things held at those spots move relative to each other. This report says how much.\n\n");
	Report += TEXT("- **A pair** is two points on the skin, A and B, stuck to their triangles so they move exactly as the skin moves. ")
		TEXT("A is dropped at random on the skin; B is picked a set distance away *along the skin* (never across a gap, like a hand and the thigh beside it). ")
		TEXT("Many pairs spread over the whole body give medians and worst cases instead of one example.\n");
	Report += TEXT("- **The distance bands** stand for what a climber would hold that far apart:");
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		Report += FString::Printf(TEXT(" %s = %s;"), *BandName(Band), *BandMeaning(Band));
	}
	Report += TEXT("\n");
	Report += FString::Printf(TEXT("- **Over time**: each pair is followed through every frame of each clip; a change is measured between two frames %s. "), *WindowText);
	Report += TEXT("Each pair keeps its worst over all the clips.\n\n");
	Report += TEXT("The measures, per pair:\n\n");
	Report += TEXT("- **Span change**: how much the distance from A to B changes. If your hands held A and B, this is how much the skin would pull them apart or push them together. ")
		TEXT("Each hand rides its own hold, so the climb survives it: the reach leash and the traversal warp take it up, as long as it stays small.\n");
	Report += TEXT("- **Ride drift**: how far B moves as seen from A (in A's own frame, which turns with the skin there). This is the error if something at B rode A's anchor instead of its own: ")
		TEXT("e.g. a corner turn's end carried by its start's triangle. It includes bending as well as stretching, so it is larger than the span change.\n");
	Report += TEXT("- **Along the normal**: the part of the ride drift that goes off A's surface: how far a pose riding A's anchor would float off or sink into the skin at B.\n");
	Report += TEXT("- **Normal turn**: how much the angle between the surface directions at A and B changes. A corner opening flat or closing; near 180 deg, the skin folds inside a crease (armpit, hip, neck).\n");
	Report += TEXT("- **Fastest**: the quickest the span changes between two frames (cm/s): how violent the motion is.\n");
	Report += FString::Printf(TEXT("- **Median / P95 / worst**: half the pairs change less than the median; 95%% change less than P95; the worst is the single largest. ")
		TEXT("\"Under %.0f cm\" is the share of pairs that change less than that: roughly what blending and warping absorb without a visible slide.\n\n"), SmallChange);

	Report += TEXT("## Summary\n\n");
	Report += FString::Printf(TEXT("| Distance | Stands for | Span change: median / P95 | Under %.0f cm | Ride drift: median / P95 | Under %.0f cm |\n|---|---|---|---|---|---|\n"), SmallChange, SmallChange);
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		const FGroupStats& Stats = BandStats[Band];
		Report += FString::Printf(TEXT("| %s | %s | %.1f / %.1f cm | %.0f%% | %.1f / %.1f cm | %.0f%% |\n"), *BandName(Band), *BandMeaning(Band),
			Stats.SpanMedian, Stats.SpanP95, Stats.SpanUnder, Stats.DriftMedian, Stats.DriftP95, Stats.DriftUnder);
	}
	Report += TEXT("\nIn words:\n\n");
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		const FGroupStats& Stats = BandStats[Band];
		Report += FString::Printf(TEXT("- **%s** (%s): half the pairs change their distance by less than %.0f cm, and %.0f%% stay under %.0f cm. ")
			TEXT("Riding one spot's anchor for the other would be off by %.0f cm half the time, up to %.0f cm for 1 pair in 20.\n"),
			*BandName(Band), *BandMeaning(Band), Stats.SpanMedian, Stats.SpanUnder, SmallChange, Stats.DriftMedian, Stats.DriftP95);
	}
	Report += TEXT("\nThe tables below break this down by surface shape, by body region (where the skin deforms most: usually the creases) and by clip (which motion is worst).\n\n");

	Report += TEXT("## By distance\n\n");
	Report += TEXT("\"one face\": A and B face about the same way in the rest pose; \"turned\": they start 30+ deg apart, as across a corner.\n\n");
	Report += TEXT("| Distance | Normals | Pairs | Span change P95 / worst (cm) | Fastest (cm/s) | Ride drift P95 / worst (cm) | Along the normal (cm) | Normal turn P95 / worst (deg) | Worst drift at |\n");
	Report += TEXT("|---|---|---|---|---|---|---|---|---|\n");
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		for (const bool bTurned : { false, true })
		{
			const FGroupStats Stats = Gather([&](int32 PairIndex) { return Pairs[PairIndex].Band == Band && Pairs[PairIndex].bTurned == bTurned; });
			if (Stats.Count == 0)
			{
				continue;
			}
			Report += FString::Printf(TEXT("| %s | %s | %d | %.1f / %.1f | %.0f | %.1f / %.1f | %.1f | %.0f / %.0f | %s |\n"),
				*BandName(Band), bTurned ? TEXT("turned") : TEXT("one face"), Stats.Count, Stats.SpanP95, Stats.SpanWorst, Stats.RateWorst,
				Stats.DriftP95, Stats.DriftWorst, Stats.DriftNormalWorst, Stats.TurnP95, Stats.TurnWorst,
				Stats.DriftWorstPair != INDEX_NONE ? *DriftWhere(Stats.DriftWorstPair) : TEXT("-"));
		}
	}
	Report += TEXT("\n\"Worst drift at\": the clip, the two times (scrub there to see it) and the body regions of A / B.\n");

	auto RegionTable = [&](const TCHAR* Title, bool bDrift)
	{
		Report += FString::Printf(TEXT("\n## %s by body region (the first point's), P95 / worst (cm)\n\n| Region |"), Title);
		for (int32 Band = 0; Band < NumBands; ++Band)
		{
			Report += FString::Printf(TEXT(" %s |"), *BandName(Band));
		}
		Report += TEXT("\n|---|");
		for (int32 Band = 0; Band < NumBands; ++Band)
		{
			Report += TEXT("---|");
		}
		Report += TEXT("\n");
		for (int32 Region = 0; Region < Data.Regions.Num(); ++Region)
		{
			FString Row = FString::Printf(TEXT("| %s |"), *RegionName(Region));
			bool bAny = false;
			for (int32 Band = 0; Band < NumBands; ++Band)
			{
				const FGroupStats Stats = Gather([&](int32 PairIndex) { return Pairs[PairIndex].Band == Band && Pairs[PairIndex].RegionA == Region; });
				if (Stats.Count == 0)
				{
					Row += TEXT(" - |");
					continue;
				}
				bAny = true;
				Row += bDrift ? FString::Printf(TEXT(" %.1f / %.1f |"), Stats.DriftP95, Stats.DriftWorst) : FString::Printf(TEXT(" %.1f / %.1f |"), Stats.SpanP95, Stats.SpanWorst);
			}
			if (bAny)
			{
				Report += Row + TEXT("\n");
			}
		}
	};
	RegionTable(TEXT("Ride drift"), true);
	RegionTable(TEXT("Span change"), false);

	Report += TEXT("\n## By clip: worst span change / worst ride drift (cm)\n\n| Clip |");
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		Report += FString::Printf(TEXT(" %s |"), *BandName(Band));
	}
	Report += TEXT("\n|---|");
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		Report += TEXT("---|");
	}
	Report += TEXT("\n");
	for (int32 ClipIndex = 0; ClipIndex < ClipInfos.Num(); ++ClipIndex)
	{
		Report += FString::Printf(TEXT("| %s (%.2f s) |"), *ClipInfos[ClipIndex].Name, ClipInfos[ClipIndex].Length);
		for (int32 Band = 0; Band < NumBands; ++Band)
		{
			Report += FString::Printf(TEXT(" %.1f / %.1f |"), ClipBandSpan[ClipIndex][Band], ClipBandDrift[ClipIndex][Band]);
		}
		Report += TEXT("\n");
	}

	// Every pair, to sort and filter elsewhere; the triangles and weights find the points again.
	FString Csv = TEXT("band_low_cm,band_high_cm,turned,region_a,region_b,one_bone,bind_distance_cm,bind_angle_deg,")
		TEXT("span_change_cm,span_clip,span_shortest_s,span_longest_s,fastest_cm_s,fastest_clip,fastest_at_s,")
		TEXT("ride_drift_cm,drift_clip,drift_from_s,drift_to_s,drift_along_normal_cm,")
		TEXT("normal_turn_deg,turn_clip,turn_smallest_s,turn_largest_s,")
		TEXT("a_triangle,a_w0,a_w1,a_w2,b_triangle,b_w0,b_w1,b_w2\n");
	for (int32 PairIndex = 0; PairIndex < NumPairs; ++PairIndex)
	{
		const FPair& Pair = Pairs[PairIndex];
		const FPairResult& Result = Results[PairIndex];
		if (Result.DriftClip == INDEX_NONE)
		{
			continue;
		}
		Csv += FString::Printf(TEXT("%.0f,%.0f,%d,%s,%s,%s,%.1f,%.1f,%.2f,%s,%.3f,%.3f,%.1f,%s,%.3f,%.2f,%s,%.3f,%.3f,%.2f,%.1f,%s,%.3f,%.3f,%d,%.4f,%.4f,%.4f,%d,%.4f,%.4f,%.4f\n"),
			BandEdges[Pair.Band], BandEdges[Pair.Band + 1], Pair.bTurned ? 1 : 0, *RegionName(Pair.RegionA), *RegionName(Pair.RegionB),
			Pair.RigidBone != INDEX_NONE ? *Data.Bones[Pair.RigidBone].Name.ToString() : TEXT(""),
			Pair.BindDistance, Pair.BindAngle,
			Result.Span.Span, *ClipName(Result.SpanClip), Result.Span.SpanShort, Result.Span.SpanLong,
			Result.Rate.Rate, *ClipName(Result.RateClip), Result.Rate.RateAt,
			Result.Drift.Drift, *ClipName(Result.DriftClip), Result.Drift.DriftFrom, Result.Drift.DriftTo, Result.DriftNormal,
			Result.Turn.Turn, *ClipName(Result.TurnClip), Result.Turn.TurnLow, Result.Turn.TurnHigh,
			Pair.A.Triangle, Pair.A.Barycentric.X, Pair.A.Barycentric.Y, Pair.A.Barycentric.Z,
			Pair.B.Triangle, Pair.B.Barycentric.X, Pair.B.Barycentric.Y, Pair.B.Barycentric.Z);
	}

	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ClimbSurface"));
	const FString ReportPath = Folder / (AssetName + TEXT("_StretchReport.md"));
	const FString CsvPath = Folder / (AssetName + TEXT("_StretchPairs.csv"));
	FFileHelper::SaveStringToFile(Report, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	FFileHelper::SaveStringToFile(Csv, *CsvPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Surface.StretchReportFile = ReportPath;
	Surface.MarkPackageDirty();

	// Short summary in the Output Log; the tables are in the report.
	UE_LOG(LogRogueClimbStretch, Display, TEXT("%s: measured %d pairs over %d frames of %d clips in %.1f s at scale %.1f, changes %s. Report: %s"),
		*AssetName, NumPairs, MeasuredFrames, ClipInfos.Num(), FPlatformTime::Seconds() - StartSeconds, Scale, *WindowText, *ReportPath);
	if (RigidPairs > 0 && !bSelfCheckPassed)
	{
		UE_LOG(LogRogueClimbStretch, Warning, TEXT("%s: self-check FAILED: %d pairs skinned wholly to one bone drift up to %.2f cm (span %.2f cm); they should read ~0."),
			*AssetName, RigidPairs, RigidWorstDrift, RigidWorstSpan);
	}
	else
	{
		UE_LOG(LogRogueClimbStretch, Display, TEXT("  self-check: %d one-bone pairs, worst drift %.2f cm, span change %.2f cm (should be ~0)"), RigidPairs, RigidWorstDrift, RigidWorstSpan);
	}
	for (int32 Band = 0; Band < NumBands; ++Band)
	{
		const FGroupStats& Stats = BandStats[Band];
		UE_LOG(LogRogueClimbStretch, Display, TEXT("  %-12s span change P95 %5.1f / worst %5.1f cm, ride drift P95 %5.1f / worst %5.1f cm (%.1f along the normal), normal turn P95 %3.0f / worst %3.0f deg  [worst drift: %s]"),
			*BandName(Band), Stats.SpanP95, Stats.SpanWorst, Stats.DriftP95, Stats.DriftWorst, Stats.DriftNormalWorst, Stats.TurnP95, Stats.TurnWorst,
			Stats.DriftWorstPair != INDEX_NONE ? *DriftWhere(Stats.DriftWorstPair) : TEXT("-"));
	}
#else
	UE_LOG(LogRogueClimbStretch, Error, TEXT("Measure Stretch needs editor-only data."));
#endif
}
