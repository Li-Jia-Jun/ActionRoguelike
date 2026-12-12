// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueClimbShellBaker.h"

#include "AI/Giant/RogueClimbShell.h"
#include "AI/Giant/RogueClimbSurfaceData.h"
#include "Algo/Sort.h"
#include "AnimPose.h"
#include "Animation/AnimSequence.h"
#include "Async/ParallelFor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkinnedAssetCommon.h"
#include "Engine/StaticMesh.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "PhysicsEngine/BodySetup.h"
#include "Rendering/SkeletalMeshLODModel.h"
#include "Rendering/SkeletalMeshModel.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY_STATIC(LogRogueClimbShell, Log, All);

namespace
{
	const FName ClimbShellSlotName(TEXT("ClimbShell"));

	/** One skin vertex, welded by position (render vertices are split at UV/normal seams; collision wants them joined). */
	struct FShellVertex
	{
		/** Bind pose, component space, native size. */
		FVector3f Position = FVector3f::ZeroVector;
		FVector3f Normal = FVector3f::UpVector;
		/** Ref-skeleton bone index and weight (weights sum to 1). The raw skin, before any folding into climb bones. */
		TArray<TPair<int32, float>, TInlineAllocator<8>> Influences;
	};

	struct FSlotStats
	{
		int32 Triangles = 0;
		bool bExcluded = false;
	};

	struct FShellData
	{
		TArray<FShellVertex> Vertices;
		/** Welded vertex indices, in render winding. */
		TArray<FIntVector3> Triangles;
		/** Climb bone (ref-skeleton index) that owns each triangle. */
		TArray<int32> TriangleBone;
		/** Per ref bone: bind pose in component space. */
		TArray<FTransform> BindComponentSpace;
		/** Per ref bone: the climb bone it folds into. */
		TArray<int32> FoldMap;
		/** Ref-skeleton indices of the climb bones that exist on this skeleton, in hierarchy order. */
		TArray<int32> ClimbBoneIndices;
		/** Per welded vertex: the climb bones whose pieces contain it (2+ = a seam vertex). */
		TArray<TArray<int32, TInlineAllocator<2>>> VertexPieces;
		TMap<FName, FSlotStats> Slots;
		TArray<FName> MissingClimbBones;
		TArray<FName> UnknownExcludedSlots;
		int32 IslandTrianglesMoved = 0;
	};

	uint64 MakePairKey(int32 A, int32 B)
	{
		return (uint64(uint32(FMath::Min(A, B))) << 32) | uint64(uint32(FMath::Max(A, B)));
	}

	/** What to read and how to split it: the climb shell's pieces, or the climb surface's regions. */
	struct FShellSource
	{
		/** For log lines: the asset being baked. */
		FString Name;
		const USkeletalMesh* Mesh = nullptr;
		int32 LODIndex = 0;
		TArray<FName> ExcludedSlots;
		/** One group per listed bone; every other bone folds into its nearest listed ancestor. */
		TArray<FName> Bones;
		int32 MinIslandTriangles = 0;
	};

	FShellSource MakeShellSource(const URogueClimbShell& Shell, const USkeletalMesh* Mesh, int32 LODIndex)
	{
		return { Shell.GetName(), Mesh, LODIndex, Shell.ExcludedMaterialSlots, Shell.GetEffectiveClimbBones(), Shell.MinIslandTriangles };
	}

	/** Reads the skin, welds it, and gives every triangle to a climb bone. */
	bool BuildShellData(const FShellSource& Source, FShellData& Data)
	{
		const USkeletalMesh* Mesh = Source.Mesh;
		const int32 LODIndex = Source.LODIndex;

		if (!Mesh)
		{
			UE_LOG(LogRogueClimbShell, Error, TEXT("%s: no mesh set."), *Source.Name);
			return false;
		}

		const FSkeletalMeshModel* Model = Mesh->GetImportedModel();
		if (!Model || !Model->LODModels.IsValidIndex(LODIndex))
		{
			UE_LOG(LogRogueClimbShell, Error, TEXT("%s: %s has no source LOD %d."), *Source.Name, *Mesh->GetName(), LODIndex);
			return false;
		}
		const FSkeletalMeshLODModel& LOD = Model->LODModels[LODIndex];
		const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
		const int32 NumBones = RefSkeleton.GetNum();

		// Bind pose in component space (parents always come before children in a reference skeleton).
		const TArray<FTransform>& LocalBindPose = RefSkeleton.GetRefBonePose();
		Data.BindComponentSpace.SetNum(NumBones);
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			const int32 Parent = RefSkeleton.GetParentIndex(Bone);
			Data.BindComponentSpace[Bone] = Parent == INDEX_NONE ? LocalBindPose[Bone] : LocalBindPose[Bone] * Data.BindComponentSpace[Parent];
		}

		// Climb bones, and where every other bone folds to.
		TArray<bool> IsClimbBone;
		IsClimbBone.Init(false, NumBones);
		for (const FName Name : Source.Bones)
		{
			const int32 Index = RefSkeleton.FindBoneIndex(Name);
			if (Index == INDEX_NONE)
			{
				Data.MissingClimbBones.Add(Name);
				continue;
			}
			if (!IsClimbBone[Index])
			{
				IsClimbBone[Index] = true;
				Data.ClimbBoneIndices.Add(Index);
			}
		}
		if (Data.ClimbBoneIndices.IsEmpty())
		{
			UE_LOG(LogRogueClimbShell, Error, TEXT("%s: none of the climb bones exist on %s."), *Source.Name, *Mesh->GetName());
			return false;
		}
		Data.ClimbBoneIndices.Sort();
		// Bones above every climb bone (root, IK bones) fall back to the top-most climb bone. Skin is rarely weighted to them.
		const int32 FallbackClimbBone = Data.ClimbBoneIndices[0];

		Data.FoldMap.SetNum(NumBones);
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			int32 Ancestor = Bone;
			while (Ancestor != INDEX_NONE && !IsClimbBone[Ancestor])
			{
				Ancestor = RefSkeleton.GetParentIndex(Ancestor);
			}
			Data.FoldMap[Bone] = Ancestor == INDEX_NONE ? FallbackClimbBone : Ancestor;
		}

		// Read the sections: weld their vertices and collect their triangles.
		const FSkeletalMeshLODInfo* LODInfo = Mesh->GetLODInfo(LODIndex);
		const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();

		int32 NumRenderVertices = 0;
		for (const FSkelMeshSection& Section : LOD.Sections)
		{
			NumRenderVertices = FMath::Max(NumRenderVertices, int32(Section.BaseVertexIndex) + Section.SoftVertices.Num());
		}
		TArray<int32> RenderToWelded;
		RenderToWelded.Init(INDEX_NONE, NumRenderVertices);
		TMap<FIntVector, int32> WeldMap;

		for (int32 SectionIndex = 0; SectionIndex < LOD.Sections.Num(); ++SectionIndex)
		{
			const FSkelMeshSection& Section = LOD.Sections[SectionIndex];

			int32 MaterialIndex = Section.MaterialIndex;
			if (LODInfo && LODInfo->LODMaterialMap.IsValidIndex(SectionIndex) && LODInfo->LODMaterialMap[SectionIndex] != INDEX_NONE)
			{
				MaterialIndex = LODInfo->LODMaterialMap[SectionIndex];
			}
			const FName Slot = Materials.IsValidIndex(MaterialIndex)
				? Materials[MaterialIndex].MaterialSlotName
				: FName(*FString::Printf(TEXT("Material_%d"), MaterialIndex));

			const bool bExcludedSlot = Source.ExcludedSlots.Contains(Slot);
			FSlotStats& SlotStats = Data.Slots.FindOrAdd(Slot);
			SlotStats.Triangles += Section.NumTriangles;
			SlotStats.bExcluded |= bExcludedSlot;
			if (bExcludedSlot || Section.bDisabled)
			{
				continue;
			}

			for (int32 Local = 0; Local < Section.SoftVertices.Num(); ++Local)
			{
				const FSoftSkinVertex& SoftVertex = Section.SoftVertices[Local];
				// Render duplicates at UV/normal seams share the exact position; 1/1000 cm is plenty to join them.
				const FIntVector Key(
					FMath::RoundToInt(SoftVertex.Position.X * 1000.0f),
					FMath::RoundToInt(SoftVertex.Position.Y * 1000.0f),
					FMath::RoundToInt(SoftVertex.Position.Z * 1000.0f));

				int32 Welded = INDEX_NONE;
				if (const int32* Found = WeldMap.Find(Key))
				{
					Welded = *Found;
				}
				else
				{
					Welded = Data.Vertices.AddDefaulted();
					WeldMap.Add(Key, Welded);

					FShellVertex& Vertex = Data.Vertices[Welded];
					Vertex.Position = SoftVertex.Position;
					Vertex.Normal = FVector3f(SoftVertex.TangentZ.X, SoftVertex.TangentZ.Y, SoftVertex.TangentZ.Z).GetSafeNormal();

					float WeightSum = 0.0f;
					for (int32 Influence = 0; Influence < MAX_TOTAL_INFLUENCES; ++Influence)
					{
						const uint16 RawWeight = SoftVertex.InfluenceWeights[Influence];
						const int32 SectionBone = SoftVertex.InfluenceBones[Influence];
						if (RawWeight == 0 || !Section.BoneMap.IsValidIndex(SectionBone))
						{
							continue;
						}
						const float Weight = RawWeight / 65535.0f;
						Vertex.Influences.Add({ int32(Section.BoneMap[SectionBone]), Weight });
						WeightSum += Weight;
					}

					if (WeightSum > 0.0f)
					{
						for (TPair<int32, float>& Influence : Vertex.Influences)
						{
							Influence.Value /= WeightSum;
						}
					}
					else
					{
						Vertex.Influences.Add({ FallbackClimbBone, 1.0f });
					}
				}
				RenderToWelded[Section.BaseVertexIndex + Local] = Welded;
			}

			for (uint32 Triangle = 0; Triangle < Section.NumTriangles; ++Triangle)
			{
				int32 Corners[3];
				bool bValid = true;
				for (int32 Corner = 0; Corner < 3; ++Corner)
				{
					const uint32 RenderIndex = LOD.IndexBuffer[Section.BaseIndex + Triangle * 3 + Corner];
					Corners[Corner] = RenderToWelded.IsValidIndex(int32(RenderIndex)) ? RenderToWelded[RenderIndex] : INDEX_NONE;
					bValid &= Corners[Corner] != INDEX_NONE;
				}
				// Skip triangles that collapse once their seam duplicates are welded.
				if (bValid && Corners[0] != Corners[1] && Corners[1] != Corners[2] && Corners[0] != Corners[2])
				{
					Data.Triangles.Add(FIntVector3(Corners[0], Corners[1], Corners[2]));
				}
			}
		}

		for (const FName Excluded : Source.ExcludedSlots)
		{
			if (!Data.Slots.Contains(Excluded))
			{
				Data.UnknownExcludedSlots.Add(Excluded);
			}
		}

		if (Data.Triangles.IsEmpty())
		{
			UE_LOG(LogRogueClimbShell, Error, TEXT("%s: no triangles left after excluding material slots."), *Source.Name);
			return false;
		}

		// Give each triangle to the climb bone with the most summed weight over its three corners.
		const int32 NumTriangles = Data.Triangles.Num();
		Data.TriangleBone.SetNum(NumTriangles);
		for (int32 Triangle = 0; Triangle < NumTriangles; ++Triangle)
		{
			TArray<TPair<int32, float>, TInlineAllocator<12>> Totals;
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				for (const TPair<int32, float>& Influence : Data.Vertices[Data.Triangles[Triangle][Corner]].Influences)
				{
					const int32 ClimbBone = Data.FoldMap[Influence.Key];
					TPair<int32, float>* Total = Totals.FindByPredicate([ClimbBone](const TPair<int32, float>& Entry) { return Entry.Key == ClimbBone; });
					if (Total)
					{
						Total->Value += Influence.Value;
					}
					else
					{
						Totals.Add({ ClimbBone, Influence.Value });
					}
				}
			}

			int32 BestBone = FallbackClimbBone;
			float BestWeight = -1.0f;
			for (const TPair<int32, float>& Total : Totals)
			{
				if (Total.Value > BestWeight)
				{
					BestBone = Total.Key;
					BestWeight = Total.Value;
				}
			}
			Data.TriangleBone[Triangle] = BestBone;
		}

		// Island cleanup: small patches of one bone inside another's area go to the bone around them.
		if (Source.MinIslandTriangles > 0)
		{
			TArray<TArray<int32, TInlineAllocator<3>>> Neighbours;
			Neighbours.SetNum(NumTriangles);
			TMap<uint64, int32> EdgeOwner;
			EdgeOwner.Reserve(NumTriangles * 2);
			for (int32 Triangle = 0; Triangle < NumTriangles; ++Triangle)
			{
				const FIntVector3& Tri = Data.Triangles[Triangle];
				for (int32 Edge = 0; Edge < 3; ++Edge)
				{
					const uint64 Key = MakePairKey(Tri[Edge], Tri[(Edge + 1) % 3]);
					if (const int32* Other = EdgeOwner.Find(Key))
					{
						Neighbours[Triangle].Add(*Other);
						Neighbours[*Other].Add(Triangle);
					}
					else
					{
						EdgeOwner.Add(Key, Triangle);
					}
				}
			}

			TArray<int32> Island;
			TArray<bool> Visited;
			for (int32 Pass = 0; Pass < 8; ++Pass)
			{
				int32 MovedThisPass = 0;
				Visited.Init(false, NumTriangles);
				for (int32 Seed = 0; Seed < NumTriangles; ++Seed)
				{
					if (Visited[Seed])
					{
						continue;
					}

					// Flood-fill the connected patch of this bone.
					const int32 IslandBone = Data.TriangleBone[Seed];
					Island.Reset();
					Island.Add(Seed);
					Visited[Seed] = true;
					for (int32 Cursor = 0; Cursor < Island.Num(); ++Cursor)
					{
						for (const int32 Next : Neighbours[Island[Cursor]])
						{
							if (!Visited[Next] && Data.TriangleBone[Next] == IslandBone)
							{
								Visited[Next] = true;
								Island.Add(Next);
							}
						}
					}

					if (Island.Num() >= Source.MinIslandTriangles)
					{
						continue;
					}

					// Hand it to the bone it shares the most edges with. A patch with no other bone around it is a separate part: keep it.
					TMap<int32, int32> EdgeVotes;
					for (const int32 Member : Island)
					{
						for (const int32 Next : Neighbours[Member])
						{
							if (Data.TriangleBone[Next] != IslandBone)
							{
								++EdgeVotes.FindOrAdd(Data.TriangleBone[Next]);
							}
						}
					}
					if (EdgeVotes.IsEmpty())
					{
						continue;
					}

					int32 NewBone = INDEX_NONE;
					int32 MostVotes = 0;
					for (const TPair<int32, int32>& Vote : EdgeVotes)
					{
						if (Vote.Value > MostVotes)
						{
							NewBone = Vote.Key;
							MostVotes = Vote.Value;
						}
					}
					for (const int32 Member : Island)
					{
						Data.TriangleBone[Member] = NewBone;
					}
					MovedThisPass += Island.Num();
				}

				Data.IslandTrianglesMoved += MovedThisPass;
				if (MovedThisPass == 0)
				{
					break;
				}
			}
		}

		// Which pieces each vertex ends up in. Two or more = a seam vertex, duplicated across those pieces.
		Data.VertexPieces.SetNum(Data.Vertices.Num());
		for (int32 Triangle = 0; Triangle < NumTriangles; ++Triangle)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				Data.VertexPieces[Data.Triangles[Triangle][Corner]].AddUnique(Data.TriangleBone[Triangle]);
			}
		}

		return true;
	}

	/** Writes (or rewrites in place) one piece as a static mesh in its bone's local space, with its triangles as its collision. */
	UStaticMesh* WritePieceMesh(const FString& PackagePath, const FString& AssetName, const FShellData& Data, int32 Bone, const TArray<int32>& PieceTriangles)
	{
		const FTransform& Bind = Data.BindComponentSpace[Bone];

		FMeshDescription MeshDescription;
		FStaticMeshAttributes Attributes(MeshDescription);
		Attributes.Register();
		TVertexAttributesRef<FVector3f> Positions = Attributes.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Normals = Attributes.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attributes.GetVertexInstanceUVs();
		// The static mesh build needs one UV channel; collision doesn't use it.
		UVs.SetNumChannels(1);
		TPolygonGroupAttributesRef<FName> SlotNames = Attributes.GetPolygonGroupMaterialSlotNames();

		const FPolygonGroupID Group = MeshDescription.CreatePolygonGroup();
		SlotNames[Group] = ClimbShellSlotName;

		TMap<int32, FVertexInstanceID> Instances;
		for (const int32 Triangle : PieceTriangles)
		{
			FVertexInstanceID Corners[3];
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const int32 Welded = Data.Triangles[Triangle][Corner];
				if (const FVertexInstanceID* Existing = Instances.Find(Welded))
				{
					Corners[Corner] = *Existing;
					continue;
				}

				const FShellVertex& Vertex = Data.Vertices[Welded];
				const FVertexID NewVertex = MeshDescription.CreateVertex();
				Positions[NewVertex] = FVector3f(Bind.InverseTransformPosition(FVector(Vertex.Position)));
				const FVertexInstanceID NewInstance = MeshDescription.CreateVertexInstance(NewVertex);
				Normals[NewInstance] = FVector3f(Bind.InverseTransformVectorNoScale(FVector(Vertex.Normal)));
				UVs.Set(NewInstance, 0, FVector2f::ZeroVector);
				Instances.Add(Welded, NewInstance);
				Corners[Corner] = NewInstance;
			}
			MeshDescription.CreateTriangle(Group, Corners);
		}

		const FString PackageName = PackagePath / AssetName;
		const FString ObjectPath = PackageName + TEXT(".") + AssetName;
		UStaticMesh* StaticMesh = LoadObject<UStaticMesh>(nullptr, *ObjectPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
		const bool bCreated = StaticMesh == nullptr;
		if (bCreated)
		{
			UPackage* Package = CreatePackage(*PackageName);
			StaticMesh = NewObject<UStaticMesh>(Package, FName(*AssetName), RF_Public | RF_Standalone | RF_Transactional);
		}
		else
		{
			// Rebake in place, so anything referencing the piece keeps working.
			StaticMesh->PreEditChange(nullptr);
		}
		StaticMesh->Modify();

		StaticMesh->SetNumSourceModels(1);
		FMeshBuildSettings& BuildSettings = StaticMesh->GetSourceModel(0).BuildSettings;
		BuildSettings.bRecomputeNormals = false;
		BuildSettings.bRecomputeTangents = true;
		BuildSettings.bGenerateLightmapUVs = false;
		// Keep every skin triangle: the collision should match the skin exactly in the bind pose.
		BuildSettings.bRemoveDegenerates = false;

		StaticMesh->CreateMeshDescription(0, MoveTemp(MeshDescription));
		StaticMesh->CommitMeshDescription(0);
		StaticMesh->SetStaticMaterials({ FStaticMaterial(nullptr, ClimbShellSlotName, ClimbShellSlotName) });

		// Trace against the triangles themselves, not convex hulls: hulls would bridge every hollow of the skin.
		StaticMesh->CreateBodySetup();
		UBodySetup* BodySetup = StaticMesh->GetBodySetup();
		BodySetup->Modify();
		BodySetup->CollisionTraceFlag = CTF_UseComplexAsSimple;
		BodySetup->bDoubleSidedGeometry = false;

		StaticMesh->PostEditChange();
		BodySetup->InvalidatePhysicsData();
		BodySetup->CreatePhysicsMeshes();
		StaticMesh->MarkPackageDirty();

		if (bCreated)
		{
			FAssetRegistryModule::AssetCreated(StaticMesh);
		}
		return StaticMesh;
	}

	struct FPieceStats
	{
		float WorstNormalGap = 0.0f;
		float WorstOffset = 0.0f;
		FName WorstInAnimation;
		float WorstAtTime = 0.0f;
		TArray<float> AbsNormalGaps;
	};

	struct FSeamStats
	{
		int32 BoneA = INDEX_NONE;
		int32 BoneB = INDEX_NONE;
		int32 NumSeamVertices = 0;
		float WorstCrack = 0.0f;
		FName WorstInAnimation;
		float WorstAtTime = 0.0f;
		TArray<float> Cracks;
	};

	float Percentile95(TArray<float>& Values)
	{
		if (Values.IsEmpty())
		{
			return 0.0f;
		}
		Values.Sort();
		return Values[FMath::FloorToInt32(0.95f * float(Values.Num() - 1))];
	}

	/**
	 * Plays each report clip on the source mesh and compares, at every vertex and frame, the real skinned position
	 * (linear blend of all its bones, as the GPU skins it) with where each rigid piece holding that vertex puts it.
	 */
	void MeasureGaps(const URogueClimbShell& Shell, const FShellData& Data, TArray<FPieceStats>& PieceStats, TMap<uint64, FSeamStats>& SeamStats, int32& OutNumFrames, FScopedSlowTask& Progress)
	{
		const USkeletalMesh* Mesh = Shell.SourceMesh;
		const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
		const int32 NumBones = RefSkeleton.GetNum();
		const float Scale = Shell.ReportScale;
		OutNumFrames = 0;

		PieceStats.SetNum(NumBones);

		for (int32 Vertex = 0; Vertex < Data.Vertices.Num(); ++Vertex)
		{
			const TArray<int32, TInlineAllocator<2>>& Owners = Data.VertexPieces[Vertex];
			for (int32 A = 0; A < Owners.Num(); ++A)
			{
				for (int32 B = A + 1; B < Owners.Num(); ++B)
				{
					FSeamStats& Seam = SeamStats.FindOrAdd(MakePairKey(Owners[A], Owners[B]));
					Seam.BoneA = FMath::Min(Owners[A], Owners[B]);
					Seam.BoneB = FMath::Max(Owners[A], Owners[B]);
					++Seam.NumSeamVertices;
				}
			}
		}

		TArray<FTransform> InverseBind;
		InverseBind.SetNum(NumBones);
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			InverseBind[Bone] = Data.BindComponentSpace[Bone].Inverse();
		}

		// The pose as the game plays it, on THIS mesh's proportions (the troll's bones, not Manny's).
		FAnimPoseEvaluationOptions Options;
		Options.OptionalSkeletalMesh = const_cast<USkeletalMesh*>(Mesh);
		Options.bExtractRootMotion = false;
		Options.bIncorporateRootMotionIntoPose = false;
		Options.bEvaluateCurves = false;

		const TArray<FTransform>& LocalBindPose = RefSkeleton.GetRefBonePose();
		TArray<FTransform> Current;
		Current.SetNum(NumBones);
		TArray<FTransform> Skin;
		Skin.SetNum(NumBones);

		for (const TObjectPtr<UAnimSequence>& Animation : Shell.ReportAnimations)
		{
			if (!Animation)
			{
				continue;
			}

			const double Length = Animation->GetPlayLength();
			const int32 NumSamples = FMath::Max(1, FMath::CeilToInt32(Length * Shell.ReportSampleRate));
			const FName AnimationName = Animation->GetFName();

			TSet<FName> PoseBones;
			for (int32 Sample = 0; Sample < NumSamples; ++Sample)
			{
				Progress.EnterProgressFrame(1.0f, FText::FromString(FString::Printf(TEXT("Measuring %s"), *AnimationName.ToString())));

				// Loop clips: the last frame equals the first, so sample [0, Length).
				const double Time = Length * Sample / NumSamples;
				FAnimPose Pose;
				UAnimPoseExtensions::GetAnimPoseAtTime(Animation, Time, Options, Pose);
				if (!UAnimPoseExtensions::IsValid(Pose))
				{
					UE_LOG(LogRogueClimbShell, Warning, TEXT("%s: couldn't evaluate %s at %.3f s; skipping that frame."), *Shell.GetName(), *AnimationName.ToString(), Time);
					continue;
				}
				if (PoseBones.IsEmpty())
				{
					TArray<FName> Names;
					UAnimPoseExtensions::GetBoneNames(Pose, Names);
					PoseBones.Append(Names);
				}

				for (int32 Bone = 0; Bone < NumBones; ++Bone)
				{
					const FName BoneName = RefSkeleton.GetBoneName(Bone);
					const int32 Parent = RefSkeleton.GetParentIndex(Bone);
					if (PoseBones.Contains(BoneName))
					{
						Current[Bone] = UAnimPoseExtensions::GetBonePose(Pose, BoneName, EAnimPoseSpaces::World);
					}
					else
					{
						// A bone the pose doesn't have rides along with its parent.
						Current[Bone] = Parent == INDEX_NONE ? LocalBindPose[Bone] : LocalBindPose[Bone] * Current[Parent];
					}
					Skin[Bone] = InverseBind[Bone] * Current[Bone];
				}
				++OutNumFrames;

				for (int32 Vertex = 0; Vertex < Data.Vertices.Num(); ++Vertex)
				{
					const TArray<int32, TInlineAllocator<2>>& Owners = Data.VertexPieces[Vertex];
					if (Owners.IsEmpty())
					{
						continue;
					}

					const FShellVertex& ShellVertex = Data.Vertices[Vertex];
					const FVector BindPosition(ShellVertex.Position);
					const FVector BindNormal(ShellVertex.Normal);

					FVector Skinned = FVector::ZeroVector;
					FVector SkinnedNormal = FVector::ZeroVector;
					for (const TPair<int32, float>& Influence : ShellVertex.Influences)
					{
						Skinned += Skin[Influence.Key].TransformPosition(BindPosition) * Influence.Value;
						SkinnedNormal += Skin[Influence.Key].TransformVectorNoScale(BindNormal) * Influence.Value;
					}
					SkinnedNormal = SkinnedNormal.GetSafeNormal();

					TArray<FVector, TInlineAllocator<4>> Rigid;
					for (const int32 Owner : Owners)
					{
						const FVector RigidPosition = Skin[Owner].TransformPosition(BindPosition);
						Rigid.Add(RigidPosition);

						const FVector Offset = (RigidPosition - Skinned) * Scale;
						const float NormalGap = FVector::DotProduct(Offset, SkinnedNormal);

						FPieceStats& Stats = PieceStats[Owner];
						Stats.AbsNormalGaps.Add(FMath::Abs(NormalGap));
						if (FMath::Abs(NormalGap) > FMath::Abs(Stats.WorstNormalGap))
						{
							Stats.WorstNormalGap = NormalGap;
							Stats.WorstInAnimation = AnimationName;
							Stats.WorstAtTime = Time;
						}
						Stats.WorstOffset = FMath::Max(Stats.WorstOffset, float(Offset.Size()));
					}

					for (int32 A = 0; A < Owners.Num(); ++A)
					{
						for (int32 B = A + 1; B < Owners.Num(); ++B)
						{
							const float Crack = float((Rigid[A] - Rigid[B]).Size()) * Scale;
							FSeamStats& Seam = SeamStats.FindChecked(MakePairKey(Owners[A], Owners[B]));
							Seam.Cracks.Add(Crack);
							if (Crack > Seam.WorstCrack)
							{
								Seam.WorstCrack = Crack;
								Seam.WorstInAnimation = AnimationName;
								Seam.WorstAtTime = Time;
							}
						}
					}
				}
			}
		}
	}

	FString FormatCm(float Value, bool bSigned = false)
	{
		return bSigned ? FString::Printf(TEXT("%+.1f"), Value) : FString::Printf(TEXT("%.1f"), Value);
	}
}


void RogueClimbShellBaker::Run(URogueClimbShell& Shell, bool bWriteMeshes)
{
	const double StartSeconds = FPlatformTime::Seconds();

	int32 TotalReportFrames = 0;
	for (const TObjectPtr<UAnimSequence>& Animation : Shell.ReportAnimations)
	{
		if (Animation)
		{
			TotalReportFrames += FMath::Max(1, FMath::CeilToInt32(Animation->GetPlayLength() * Shell.ReportSampleRate));
		}
	}

	FScopedSlowTask Progress(3.0f + TotalReportFrames, FText::FromString(bWriteMeshes ? TEXT("Baking climb shell") : TEXT("Measuring climb shell gaps")));
	Progress.MakeDialog();

	Progress.EnterProgressFrame(1.0f, FText::FromString(TEXT("Splitting the skin by bone")));
	FShellData Data;
	if (!BuildShellData(MakeShellSource(Shell, Shell.SourceMesh, Shell.SourceLOD), Data))
	{
		return;
	}

	const FReferenceSkeleton& RefSkeleton = Shell.SourceMesh->GetRefSkeleton();

	TMap<int32, TArray<int32>> TrianglesByBone;
	for (int32 Triangle = 0; Triangle < Data.Triangles.Num(); ++Triangle)
	{
		TrianglesByBone.FindOrAdd(Data.TriangleBone[Triangle]).Add(Triangle);
	}

	// Write the pieces.
	Progress.EnterProgressFrame(1.0f, FText::FromString(bWriteMeshes ? TEXT("Writing piece meshes") : TEXT("Skipping mesh writing")));
	TMap<FName, TObjectPtr<UStaticMesh>> PieceMeshes;
	for (const FRogueClimbShellPiece& Previous : Shell.Pieces)
	{
		PieceMeshes.Add(Previous.Bone, Previous.Mesh);
	}

	FString PiecesPath;
	if (bWriteMeshes)
	{
		PiecesPath = FPackageName::GetLongPackagePath(Shell.GetOutermost()->GetName()) / (Shell.GetName() + TEXT("_Pieces"));
		for (const int32 Bone : Data.ClimbBoneIndices)
		{
			const TArray<int32>* PieceTriangles = TrianglesByBone.Find(Bone);
			if (!PieceTriangles)
			{
				continue;
			}
			const FName BoneName = RefSkeleton.GetBoneName(Bone);
			const FString AssetName = FString::Printf(TEXT("SM_%s_%s"), *Shell.GetName(), *BoneName.ToString());
			PieceMeshes.Add(BoneName, WritePieceMesh(PiecesPath, AssetName, Data, Bone, *PieceTriangles));
		}
	}

	// Measure.
	Progress.EnterProgressFrame(1.0f, FText::FromString(TEXT("Measuring gaps")));
	TArray<FPieceStats> PieceStats;
	TMap<uint64, FSeamStats> SeamStats;
	int32 NumFrames = 0;
	MeasureGaps(Shell, Data, PieceStats, SeamStats, NumFrames, Progress);

	// Write the results back onto the shell.
	Shell.Modify();
	Shell.Pieces.Reset();
	for (const int32 Bone : Data.ClimbBoneIndices)
	{
		const TArray<int32>* PieceTriangles = TrianglesByBone.Find(Bone);
		if (!PieceTriangles)
		{
			continue;
		}

		FPieceStats& Stats = PieceStats[Bone];
		FRogueClimbShellPiece& Piece = Shell.Pieces.AddDefaulted_GetRef();
		Piece.Bone = RefSkeleton.GetBoneName(Bone);
		Piece.Mesh = PieceMeshes.FindRef(Piece.Bone);
		Piece.NumTriangles = PieceTriangles->Num();
		Piece.WorstNormalGap = Stats.WorstNormalGap;
		Piece.P95NormalGap = Percentile95(Stats.AbsNormalGaps);
		Piece.WorstOffset = Stats.WorstOffset;
		Piece.WorstInAnimation = Stats.WorstInAnimation;
		Piece.WorstAtTime = Stats.WorstAtTime;
	}

	Shell.Seams.Reset();
	for (TPair<uint64, FSeamStats>& Pair : SeamStats)
	{
		FSeamStats& Stats = Pair.Value;
		FRogueClimbShellSeam& Seam = Shell.Seams.AddDefaulted_GetRef();
		Seam.BoneA = RefSkeleton.GetBoneName(Stats.BoneA);
		Seam.BoneB = RefSkeleton.GetBoneName(Stats.BoneB);
		Seam.NumSeamVertices = Stats.NumSeamVertices;
		Seam.WorstCrack = Stats.WorstCrack;
		Seam.P95Crack = Percentile95(Stats.Cracks);
		Seam.WorstInAnimation = Stats.WorstInAnimation;
		Seam.WorstAtTime = Stats.WorstAtTime;
	}
	Shell.Seams.Sort([](const FRogueClimbShellSeam& A, const FRogueClimbShellSeam& B) { return A.WorstCrack > B.WorstCrack; });

	// Report.
	TArray<const FRogueClimbShellPiece*> PiecesByGap;
	for (const FRogueClimbShellPiece& Piece : Shell.Pieces)
	{
		PiecesByGap.Add(&Piece);
	}
	PiecesByGap.Sort([](const FRogueClimbShellPiece& A, const FRogueClimbShellPiece& B) { return FMath::Abs(A.WorstNormalGap) > FMath::Abs(B.WorstNormalGap); });

	FString Report;
	Report += FString::Printf(TEXT("# Climb shell gap report: %s\n\n"), *Shell.GetName());
	Report += FString::Printf(TEXT("- Source: %s, LOD %d\n"), *Shell.SourceMesh->GetPathName(), Shell.SourceLOD);
	Report += FString::Printf(TEXT("- Shell: %d vertices (welded), %d triangles, %d pieces, %d island triangles reassigned\n"),
		Data.Vertices.Num(), Data.Triangles.Num(), Shell.Pieces.Num(), Data.IslandTrianglesMoved);
	Report += FString::Printf(TEXT("- Measured over %d frames at %.0f fps from:"), NumFrames, Shell.ReportSampleRate);
	for (const TObjectPtr<UAnimSequence>& Animation : Shell.ReportAnimations)
	{
		if (Animation)
		{
			Report += FString::Printf(TEXT(" %s (%.2f s)"), *Animation->GetName(), Animation->GetPlayLength());
		}
	}
	Report += FString::Printf(TEXT("\n- **All distances are world cm at scale %.2f.** Normal gap: + = piece outside the skin (hand floats), - = inside (hand sinks).\n"), Shell.ReportScale);
	if (bWriteMeshes)
	{
		Report += FString::Printf(TEXT("- Pieces written to %s (unsaved until Save All)\n"), *PiecesPath);
	}
	if (!Data.MissingClimbBones.IsEmpty())
	{
		Report += TEXT("- Climb bones not on this skeleton (skipped):");
		for (const FName Name : Data.MissingClimbBones)
		{
			Report += TEXT(" ") + Name.ToString();
		}
		Report += TEXT("\n");
	}
	if (!Data.UnknownExcludedSlots.IsEmpty())
	{
		Report += TEXT("- Excluded slots that don't exist on this mesh:");
		for (const FName Name : Data.UnknownExcludedSlots)
		{
			Report += TEXT(" ") + Name.ToString();
		}
		Report += TEXT("\n");
	}

	Report += TEXT("\n## Material slots\n\n| Slot | Triangles | In shell |\n|---|---:|---|\n");
	for (const TPair<FName, FSlotStats>& Slot : Data.Slots)
	{
		Report += FString::Printf(TEXT("| %s | %d | %s |\n"), *Slot.Key.ToString(), Slot.Value.Triangles, Slot.Value.bExcluded ? TEXT("excluded") : TEXT("yes"));
	}

	Report += TEXT("\n## Pieces (worst first)\n\n| Piece | Triangles | Worst normal gap | P95 normal gap | Worst offset | Worst at |\n|---|---:|---:|---:|---:|---|\n");
	for (const FRogueClimbShellPiece* Piece : PiecesByGap)
	{
		Report += FString::Printf(TEXT("| %s | %d | %s | %s | %s | %s @ %.2f s |\n"),
			*Piece->Bone.ToString(), Piece->NumTriangles, *FormatCm(Piece->WorstNormalGap, true), *FormatCm(Piece->P95NormalGap),
			*FormatCm(Piece->WorstOffset), *Piece->WorstInAnimation.ToString(), Piece->WorstAtTime);
	}

	Report += TEXT("\n## Seams (widest crack first)\n\n| Seam | Seam vertices | Worst crack | P95 crack | Worst at |\n|---|---:|---:|---:|---|\n");
	for (const FRogueClimbShellSeam& Seam : Shell.Seams)
	{
		Report += FString::Printf(TEXT("| %s / %s | %d | %s | %s | %s @ %.2f s |\n"),
			*Seam.BoneA.ToString(), *Seam.BoneB.ToString(), Seam.NumSeamVertices, *FormatCm(Seam.WorstCrack), *FormatCm(Seam.P95Crack),
			*Seam.WorstInAnimation.ToString(), Seam.WorstAtTime);
	}

	const FString ReportPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ClimbShell") / (Shell.GetName() + TEXT("_GapReport.md")));
	FFileHelper::SaveStringToFile(Report, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Shell.ReportFile = ReportPath;
	Shell.MarkPackageDirty();

	// Short summary in the Output Log; the full tables are in the report file.
	UE_LOG(LogRogueClimbShell, Display, TEXT("%s: %s %d pieces from %d triangles in %.1f s. Report: %s"),
		*Shell.GetName(), bWriteMeshes ? TEXT("baked") : TEXT("measured"), Shell.Pieces.Num(), Data.Triangles.Num(),
		FPlatformTime::Seconds() - StartSeconds, *ReportPath);
	for (const TPair<FName, FSlotStats>& Slot : Data.Slots)
	{
		UE_LOG(LogRogueClimbShell, Display, TEXT("  slot %-24s %7d tris  %s"), *Slot.Key.ToString(), Slot.Value.Triangles, Slot.Value.bExcluded ? TEXT("excluded") : TEXT("in shell"));
	}
	if (NumFrames == 0)
	{
		UE_LOG(LogRogueClimbShell, Warning, TEXT("%s: no report frames (add clips to Report Animations to measure gaps)."), *Shell.GetName());
		return;
	}
	for (int32 Index = 0; Index < FMath::Min(5, PiecesByGap.Num()); ++Index)
	{
		const FRogueClimbShellPiece* Piece = PiecesByGap[Index];
		UE_LOG(LogRogueClimbShell, Display, TEXT("  piece %-20s worst normal gap %s cm (P95 %s), offset %s cm  [%s @ %.2f s]"),
			*Piece->Bone.ToString(), *FormatCm(Piece->WorstNormalGap, true), *FormatCm(Piece->P95NormalGap), *FormatCm(Piece->WorstOffset),
			*Piece->WorstInAnimation.ToString(), Piece->WorstAtTime);
	}
	for (int32 Index = 0; Index < FMath::Min(5, Shell.Seams.Num()); ++Index)
	{
		const FRogueClimbShellSeam& Seam = Shell.Seams[Index];
		UE_LOG(LogRogueClimbShell, Display, TEXT("  seam  %s / %s  worst crack %s cm (P95 %s)  [%s @ %.2f s]"),
			*Seam.BoneA.ToString(), *Seam.BoneB.ToString(), *FormatCm(Seam.WorstCrack), *FormatCm(Seam.P95Crack),
			*Seam.WorstInAnimation.ToString(), Seam.WorstAtTime);
	}
}


// ---------------------------------------------------------------------------------------------------------------
// Compare Meshes: a simplified (deforming) climb mesh vs. the render skin, both skinned by the same poses.
// ---------------------------------------------------------------------------------------------------------------

namespace
{
	/** One mesh skinned into one pose: component space, native size. */
	struct FSkinnedSurface
	{
		TArray<FVector> Positions;
		TArray<FVector> Normals;
		TArray<FVector> FaceNormals;
	};

	/**
	 * Skin matrices (inverse bind * current) for one mesh's skeleton. Bones are matched to the pose by NAME, so the
	 * compare mesh may be a separate asset. Null pose = the ref pose (every skin matrix is identity).
	 */
	void BuildSkinTransforms(const FReferenceSkeleton& RefSkeleton, const TArray<FTransform>& BindComponentSpace,
		const FAnimPose* Pose, const TSet<FName>& PoseBones, TArray<FTransform>& OutSkin)
	{
		const int32 NumBones = RefSkeleton.GetNum();
		OutSkin.SetNum(NumBones);
		if (!Pose)
		{
			for (FTransform& Skin : OutSkin)
			{
				Skin = FTransform::Identity;
			}
			return;
		}

		const TArray<FTransform>& LocalBindPose = RefSkeleton.GetRefBonePose();
		TArray<FTransform> Current;
		Current.SetNum(NumBones);
		for (int32 Bone = 0; Bone < NumBones; ++Bone)
		{
			const FName BoneName = RefSkeleton.GetBoneName(Bone);
			const int32 Parent = RefSkeleton.GetParentIndex(Bone);
			if (PoseBones.Contains(BoneName))
			{
				Current[Bone] = UAnimPoseExtensions::GetBonePose(*Pose, BoneName, EAnimPoseSpaces::World);
			}
			else
			{
				Current[Bone] = Parent == INDEX_NONE ? LocalBindPose[Bone] : LocalBindPose[Bone] * Current[Parent];
			}
			OutSkin[Bone] = BindComponentSpace[Bone].Inverse() * Current[Bone];
		}
	}

	/** Linear blend skinning, as the GPU does it. */
	void SkinSurface(const FShellData& Data, const TArray<FTransform>& Skin, FSkinnedSurface& Out)
	{
		const int32 NumVertices = Data.Vertices.Num();
		Out.Positions.SetNumUninitialized(NumVertices);
		Out.Normals.SetNumUninitialized(NumVertices);
		ParallelFor(NumVertices, [&](int32 Vertex)
		{
			const FShellVertex& Source = Data.Vertices[Vertex];
			const FVector BindPosition(Source.Position);
			const FVector BindNormal(Source.Normal);
			FVector Position = FVector::ZeroVector;
			FVector Normal = FVector::ZeroVector;
			for (const TPair<int32, float>& Influence : Source.Influences)
			{
				Position += Skin[Influence.Key].TransformPosition(BindPosition) * Influence.Value;
				Normal += Skin[Influence.Key].TransformVectorNoScale(BindNormal) * Influence.Value;
			}
			Out.Positions[Vertex] = Position;
			Out.Normals[Vertex] = Normal.GetSafeNormal();
		});

		const int32 NumTriangles = Data.Triangles.Num();
		Out.FaceNormals.SetNumUninitialized(NumTriangles);
		for (int32 Triangle = 0; Triangle < NumTriangles; ++Triangle)
		{
			const FIntVector3& Corners = Data.Triangles[Triangle];
			const FVector& A = Out.Positions[Corners.X];
			const FVector& B = Out.Positions[Corners.Y];
			const FVector& C = Out.Positions[Corners.Z];
			// UE render winding is clockwise seen from the front, so (C-A) x (B-A) points out.
			FVector FaceNormal = FVector::CrossProduct(C - A, B - A).GetSafeNormal();
			// Guard against a mesh with the other winding: agree with the averaged vertex normals.
			const FVector VertexNormal = Out.Normals[Corners.X] + Out.Normals[Corners.Y] + Out.Normals[Corners.Z];
			if (FVector::DotProduct(FaceNormal, VertexNormal) < 0.0)
			{
				FaceNormal = -FaceNormal;
			}
			Out.FaceNormals[Triangle] = FaceNormal;
		}
	}

	/** Uniform grid of triangles for closest-point queries. Rebuilt every frame (the surface moves). */
	struct FTriangleGrid
	{
		double CellSize = 1.0;
		TMap<FIntVector, TArray<int32>> Cells;
		const FShellData* Data = nullptr;
		const FSkinnedSurface* Surface = nullptr;

		FIntVector CellOf(const FVector& Point) const
		{
			return FIntVector(FMath::FloorToInt32(Point.X / CellSize), FMath::FloorToInt32(Point.Y / CellSize), FMath::FloorToInt32(Point.Z / CellSize));
		}

		void Build(const FShellData& InData, const FSkinnedSurface& InSurface, double InCellSize)
		{
			Data = &InData;
			Surface = &InSurface;
			CellSize = InCellSize;
			Cells.Reset();
			for (int32 Triangle = 0; Triangle < InData.Triangles.Num(); ++Triangle)
			{
				const FIntVector3& Corners = InData.Triangles[Triangle];
				FBox Bounds(ForceInit);
				Bounds += InSurface.Positions[Corners.X];
				Bounds += InSurface.Positions[Corners.Y];
				Bounds += InSurface.Positions[Corners.Z];
				const FIntVector Min = CellOf(Bounds.Min);
				const FIntVector Max = CellOf(Bounds.Max);
				for (int32 X = Min.X; X <= Max.X; ++X)
				for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
				for (int32 Z = Min.Z; Z <= Max.Z; ++Z)
				{
					Cells.FindOrAdd(FIntVector(X, Y, Z)).Add(Triangle);
				}
			}
		}

		/** Closest point on the surface; searches outward ring by ring until no nearer triangle can exist. */
		int32 FindClosest(const FVector& Point, FVector& OutClosest) const
		{
			const FIntVector Center = CellOf(Point);
			int32 BestTriangle = INDEX_NONE;
			double BestDistanceSquared = TNumericLimits<double>::Max();

			auto TestCell = [&](const FIntVector& Cell)
			{
				if (const TArray<int32>* Triangles = Cells.Find(Cell))
				{
					for (const int32 Triangle : *Triangles)
					{
						const FIntVector3& Corners = Data->Triangles[Triangle];
						const FVector Closest = FMath::ClosestPointOnTriangleToPoint(Point,
							Surface->Positions[Corners.X], Surface->Positions[Corners.Y], Surface->Positions[Corners.Z]);
						const double DistanceSquared = FVector::DistSquared(Point, Closest);
						if (DistanceSquared < BestDistanceSquared)
						{
							BestDistanceSquared = DistanceSquared;
							BestTriangle = Triangle;
							OutClosest = Closest;
						}
					}
				}
			};

			constexpr int32 MaxRing = 48;
			for (int32 Ring = 0; Ring <= MaxRing; ++Ring)
			{
				for (int32 X = -Ring; X <= Ring; ++X)
				for (int32 Y = -Ring; Y <= Ring; ++Y)
				for (int32 Z = -Ring; Z <= Ring; ++Z)
				{
					if (FMath::Max3(FMath::Abs(X), FMath::Abs(Y), FMath::Abs(Z)) == Ring)
					{
						TestCell(Center + FIntVector(X, Y, Z));
					}
				}
				// Anything in a ring further out is at least Ring cells away.
				if (BestTriangle != INDEX_NONE && FMath::Sqrt(BestDistanceSquared) <= Ring * CellSize)
				{
					return BestTriangle;
				}
			}

			if (BestTriangle == INDEX_NONE)
			{
				// Very far away: brute force.
				for (const TPair<FIntVector, TArray<int32>>& Cell : Cells)
				{
					TestCell(Cell.Key);
				}
			}
			return BestTriangle;
		}
	};

	double AverageEdgeLength(const FShellData& Data)
	{
		double Sum = 0.0;
		for (const FIntVector3& Corners : Data.Triangles)
		{
			Sum += FVector3f::Dist(Data.Vertices[Corners.X].Position, Data.Vertices[Corners.Y].Position);
		}
		return Data.Triangles.IsEmpty() ? 1.0 : Sum / Data.Triangles.Num();
	}

	struct FCompareStats
	{
		int32 NumVertices = 0;
		float WorstNegative = 0.0f;
		FName NegativeAnimation;
		float NegativeTime = 0.0f;
		float WorstPositive = 0.0f;
		FName PositiveAnimation;
		float PositiveTime = 0.0f;
		TArray<float> AbsDistances;
		float P95 = 0.0f;

		void Add(float Distance, FName Animation, float Time)
		{
			AbsDistances.Add(FMath::Abs(Distance));
			if (Distance < WorstNegative)
			{
				WorstNegative = Distance;
				NegativeAnimation = Animation;
				NegativeTime = Time;
			}
			if (Distance > WorstPositive)
			{
				WorstPositive = Distance;
				PositiveAnimation = Animation;
				PositiveTime = Time;
			}
		}

		float WorstAbs() const { return FMath::Max(-WorstNegative, WorstPositive); }
	};

	/** Region of a vertex: the climb bone its triangles belong to (first one at a seam). */
	TArray<FName> VertexRegions(const FShellData& Data, const FReferenceSkeleton& RefSkeleton)
	{
		TArray<FName> Regions;
		Regions.SetNum(Data.Vertices.Num());
		for (int32 Vertex = 0; Vertex < Data.Vertices.Num(); ++Vertex)
		{
			Regions[Vertex] = Data.VertexPieces[Vertex].IsEmpty() ? NAME_None : RefSkeleton.GetBoneName(Data.VertexPieces[Vertex][0]);
		}
		return Regions;
	}

	FString CompareTable(const TCHAR* Title, const TCHAR* NegativeLabel, const TCHAR* PositiveLabel, TMap<FName, FCompareStats>& Stats)
	{
		TArray<FName> Order;
		Stats.GetKeys(Order);
		Order.Sort([&Stats](const FName A, const FName B)
		{
			// The whole-body row first, then the worst regions.
			if (A == FName("ALL")) return true;
			if (B == FName("ALL")) return false;
			return Stats[A].WorstAbs() > Stats[B].WorstAbs();
		});

		FString Table = FString::Printf(TEXT("\n## %s\n\n| Region | Vertices | %s | %s | P95 abs | Worst at |\n|---|---:|---:|---:|---:|---|\n"), Title, NegativeLabel, PositiveLabel);
		for (const FName Region : Order)
		{
			const FCompareStats& Row = Stats[Region];
			const bool bNegativeWorse = -Row.WorstNegative >= Row.WorstPositive;
			Table += FString::Printf(TEXT("| %s | %d | %s | %s | %s | %s @ %.2f s |\n"),
				*Region.ToString(), Row.NumVertices, *FormatCm(Row.WorstNegative, true), *FormatCm(Row.WorstPositive, true), *FormatCm(Row.P95),
				*(bNegativeWorse ? Row.NegativeAnimation : Row.PositiveAnimation).ToString(), bNegativeWorse ? Row.NegativeTime : Row.PositiveTime);
		}
		return Table;
	}
}


void RogueClimbShellBaker::Compare(URogueClimbShell& Shell)
{
	const double StartSeconds = FPlatformTime::Seconds();
	if (!Shell.SourceMesh || !Shell.CompareMesh)
	{
		UE_LOG(LogRogueClimbShell, Error, TEXT("%s: Compare Meshes needs both Source Mesh and Compare Mesh."), *Shell.GetName());
		return;
	}

	int32 TotalFrames = 1; // the ref pose
	for (const TObjectPtr<UAnimSequence>& Animation : Shell.ReportAnimations)
	{
		if (Animation)
		{
			TotalFrames += FMath::Max(1, FMath::CeilToInt32(Animation->GetPlayLength() * Shell.ReportSampleRate));
		}
	}

	FScopedSlowTask Progress(1.0f + TotalFrames, FText::FromString(TEXT("Comparing climb mesh with the skin")));
	Progress.MakeDialog();
	Progress.EnterProgressFrame(1.0f, FText::FromString(TEXT("Reading both meshes")));

	FShellData Render;
	FShellData Climb;
	if (!BuildShellData(MakeShellSource(Shell, Shell.SourceMesh, Shell.SourceLOD), Render) || !BuildShellData(MakeShellSource(Shell, Shell.CompareMesh, Shell.CompareLOD), Climb))
	{
		return;
	}

	const FReferenceSkeleton& RenderSkeleton = Shell.SourceMesh->GetRefSkeleton();
	const FReferenceSkeleton& ClimbSkeleton = Shell.CompareMesh->GetRefSkeleton();
	const TArray<FName> RenderRegions = VertexRegions(Render, RenderSkeleton);
	const TArray<FName> ClimbRegions = VertexRegions(Climb, ClimbSkeleton);

	TArray<FName> MissingBones;
	for (int32 Bone = 0; Bone < ClimbSkeleton.GetNum(); ++Bone)
	{
		if (RenderSkeleton.FindBoneIndex(ClimbSkeleton.GetBoneName(Bone)) == INDEX_NONE)
		{
			MissingBones.Add(ClimbSkeleton.GetBoneName(Bone));
		}
	}

	const FName AllRegion("ALL");
	TMap<FName, FCompareStats> SkinToClimb;
	TMap<FName, FCompareStats> ClimbToSkin;
	for (const FName Region : RenderRegions) { ++SkinToClimb.FindOrAdd(Region).NumVertices; }
	for (const FName Region : ClimbRegions) { ++ClimbToSkin.FindOrAdd(Region).NumVertices; }
	SkinToClimb.FindOrAdd(AllRegion).NumVertices = Render.Vertices.Num();
	ClimbToSkin.FindOrAdd(AllRegion).NumVertices = Climb.Vertices.Num();

	// Cells about twice the average edge: a few triangles per cell on either mesh.
	const double RenderCell = FMath::Max(2.0 * AverageEdgeLength(Render), 0.5);
	const double ClimbCell = FMath::Max(2.0 * AverageEdgeLength(Climb), 0.5);
	const float Scale = Shell.ReportScale;

	FSkinnedSurface RenderSurface;
	FSkinnedSurface ClimbSurface;
	FTriangleGrid RenderGrid;
	FTriangleGrid ClimbGrid;
	TArray<FTransform> RenderSkin;
	TArray<FTransform> ClimbSkin;
	TArray<float> SkinToClimbDistances;
	TArray<float> ClimbToSkinDistances;
	int32 NumFrames = 0;

	auto MeasureFrame = [&](const FAnimPose* Pose, const TSet<FName>& PoseBones, FName Animation, float Time)
	{
		BuildSkinTransforms(RenderSkeleton, Render.BindComponentSpace, Pose, PoseBones, RenderSkin);
		BuildSkinTransforms(ClimbSkeleton, Climb.BindComponentSpace, Pose, PoseBones, ClimbSkin);
		SkinSurface(Render, RenderSkin, RenderSurface);
		SkinSurface(Climb, ClimbSkin, ClimbSurface);
		RenderGrid.Build(Render, RenderSurface, RenderCell);
		ClimbGrid.Build(Climb, ClimbSurface, ClimbCell);

		// Skin -> climb mesh, along the skin normal: + = climb surface outside the skin (a hand floats), - = inside (it sinks).
		SkinToClimbDistances.SetNumUninitialized(Render.Vertices.Num());
		ParallelFor(Render.Vertices.Num(), [&](int32 Vertex)
		{
			const FVector& Point = RenderSurface.Positions[Vertex];
			FVector Closest = Point;
			ClimbGrid.FindClosest(Point, Closest);
			const FVector Offset = Closest - Point;
			const double Sign = FVector::DotProduct(Offset, RenderSurface.Normals[Vertex]) >= 0.0 ? 1.0 : -1.0;
			SkinToClimbDistances[Vertex] = float(Offset.Size() * Sign * Scale);
		});

		// Climb mesh -> skin: + = climb surface outside the skin (grabbable air), - = inside.
		ClimbToSkinDistances.SetNumUninitialized(Climb.Vertices.Num());
		ParallelFor(Climb.Vertices.Num(), [&](int32 Vertex)
		{
			const FVector& Point = ClimbSurface.Positions[Vertex];
			FVector Closest = Point;
			const int32 Triangle = RenderGrid.FindClosest(Point, Closest);
			const FVector Offset = Point - Closest;
			const double Sign = Triangle == INDEX_NONE || FVector::DotProduct(Offset, RenderSurface.FaceNormals[Triangle]) >= 0.0 ? 1.0 : -1.0;
			ClimbToSkinDistances[Vertex] = float(Offset.Size() * Sign * Scale);
		});

		FCompareStats& SkinAll = SkinToClimb[AllRegion];
		for (int32 Vertex = 0; Vertex < Render.Vertices.Num(); ++Vertex)
		{
			SkinToClimb[RenderRegions[Vertex]].Add(SkinToClimbDistances[Vertex], Animation, Time);
			SkinAll.Add(SkinToClimbDistances[Vertex], Animation, Time);
		}
		FCompareStats& ClimbAll = ClimbToSkin[AllRegion];
		for (int32 Vertex = 0; Vertex < Climb.Vertices.Num(); ++Vertex)
		{
			ClimbToSkin[ClimbRegions[Vertex]].Add(ClimbToSkinDistances[Vertex], Animation, Time);
			ClimbAll.Add(ClimbToSkinDistances[Vertex], Animation, Time);
		}
		++NumFrames;
	};

	// The ref pose first: the simplifier's own error, before any animation.
	Progress.EnterProgressFrame(1.0f, FText::FromString(TEXT("Ref pose")));
	MeasureFrame(nullptr, TSet<FName>(), FName("RefPose"), 0.0f);

	FAnimPoseEvaluationOptions Options;
	Options.OptionalSkeletalMesh = Shell.SourceMesh;
	Options.bExtractRootMotion = false;
	Options.bIncorporateRootMotionIntoPose = false;
	Options.bEvaluateCurves = false;

	for (const TObjectPtr<UAnimSequence>& Animation : Shell.ReportAnimations)
	{
		if (!Animation)
		{
			continue;
		}
		const double Length = Animation->GetPlayLength();
		const int32 NumSamples = FMath::Max(1, FMath::CeilToInt32(Length * Shell.ReportSampleRate));
		const FName AnimationName = Animation->GetFName();
		TSet<FName> PoseBones;
		for (int32 Sample = 0; Sample < NumSamples; ++Sample)
		{
			Progress.EnterProgressFrame(1.0f, FText::FromString(FString::Printf(TEXT("Comparing over %s"), *AnimationName.ToString())));
			const double Time = Length * Sample / NumSamples;
			FAnimPose Pose;
			UAnimPoseExtensions::GetAnimPoseAtTime(Animation, Time, Options, Pose);
			if (!UAnimPoseExtensions::IsValid(Pose))
			{
				continue;
			}
			if (PoseBones.IsEmpty())
			{
				TArray<FName> Names;
				UAnimPoseExtensions::GetBoneNames(Pose, Names);
				PoseBones.Append(Names);
			}
			MeasureFrame(&Pose, PoseBones, AnimationName, float(Time));
		}
	}

	for (TPair<FName, FCompareStats>& Pair : SkinToClimb) { Pair.Value.P95 = Percentile95(Pair.Value.AbsDistances); Pair.Value.AbsDistances.Empty(); }
	for (TPair<FName, FCompareStats>& Pair : ClimbToSkin) { Pair.Value.P95 = Percentile95(Pair.Value.AbsDistances); Pair.Value.AbsDistances.Empty(); }

	FString Report;
	Report += FString::Printf(TEXT("# Climb mesh comparison: %s\n\n"), *Shell.GetName());
	Report += FString::Printf(TEXT("- Render skin: %s, LOD %d: %d vertices (welded), %d triangles\n"), *Shell.SourceMesh->GetPathName(), Shell.SourceLOD, Render.Vertices.Num(), Render.Triangles.Num());
	Report += FString::Printf(TEXT("- Climb mesh: %s, LOD %d: %d vertices (welded), %d triangles\n"), *Shell.CompareMesh->GetPathName(), Shell.CompareLOD, Climb.Vertices.Num(), Climb.Triangles.Num());
	Report += FString::Printf(TEXT("- %d frames: the ref pose plus every report clip at %.0f fps. Both meshes skinned by the same pose (linear blend).\n"), NumFrames, Shell.ReportSampleRate);
	Report += FString::Printf(TEXT("- **All distances are world cm at scale %.2f**, to the closest point on the other surface. + = climb surface OUTSIDE the skin, - = INSIDE.\n"), Shell.ReportScale);
	if (!MissingBones.IsEmpty())
	{
		Report += TEXT("- Climb mesh bones the render mesh lacks (they follow their parent):");
		for (const FName Name : MissingBones)
		{
			Report += TEXT(" ") + Name.ToString();
		}
		Report += TEXT("\n");
	}
	Report += CompareTable(TEXT("Skin -> climb mesh (from every render vertex: where would a hand on the visible skin actually land?)"),
		TEXT("Worst sink (-)"), TEXT("Worst float (+)"), SkinToClimb);
	Report += CompareTable(TEXT("Climb mesh -> skin (from every climb vertex: is there climbable surface where the troll has none?)"),
		TEXT("Worst inside (-)"), TEXT("Worst overhang (+)"), ClimbToSkin);

	const FString ReportPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("ClimbShell") / (Shell.GetName() + TEXT("_CompareReport.md")));
	FFileHelper::SaveStringToFile(Report, *ReportPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	Shell.Modify();
	Shell.CompareReportFile = ReportPath;
	Shell.MarkPackageDirty();

	const FCompareStats& SkinAll = SkinToClimb[AllRegion];
	const FCompareStats& ClimbAll = ClimbToSkin[AllRegion];
	UE_LOG(LogRogueClimbShell, Display, TEXT("%s: compared %d-tri climb mesh with %d-tri skin over %d frames in %.1f s. Report: %s"),
		*Shell.GetName(), Climb.Triangles.Num(), Render.Triangles.Num(), NumFrames, FPlatformTime::Seconds() - StartSeconds, *ReportPath);
	UE_LOG(LogRogueClimbShell, Display, TEXT("  skin -> climb: worst sink %s cm, worst float %s cm, P95 %s cm"),
		*FormatCm(SkinAll.WorstNegative, true), *FormatCm(SkinAll.WorstPositive, true), *FormatCm(SkinAll.P95));
	UE_LOG(LogRogueClimbShell, Display, TEXT("  climb -> skin: worst inside %s cm, worst overhang %s cm, P95 %s cm"),
		*FormatCm(ClimbAll.WorstNegative, true), *FormatCm(ClimbAll.WorstPositive, true), *FormatCm(ClimbAll.P95));
}


namespace
{
	/**
	 * Builds the tree node for Triangles[First, First + Count) and, below it, the whole subtree (see
	 * FRogueClimbSurfaceNode), reordering those triangles so each leaf's are contiguous. Median split: sort the
	 * triangles by their centre along the longest axis of the centres' box, and halve. Returns the subtree's depth.
	 */
	int32 BuildTreeNode(TArray<FIntVector>& Triangles, const TArray<FVector3f>& Positions, int32 First, int32 Count, int32 MaxLeaf,
		TArray<FRogueClimbSurfaceNode>& OutNodes)
	{
		const int32 NodeIndex = OutNodes.AddDefaulted();
		if (Count <= MaxLeaf)
		{
			OutNodes[NodeIndex].Index = First;
			OutNodes[NodeIndex].NumTriangles = Count;
			return 1;
		}

		// Three times the centre: only the order matters.
		auto Centre = [&Positions](const FIntVector& Corners) { return Positions[Corners.X] + Positions[Corners.Y] + Positions[Corners.Z]; };
		FBox3f Centres(ForceInit);
		for (int32 Triangle = First; Triangle < First + Count; ++Triangle)
		{
			Centres += Centre(Triangles[Triangle]);
		}
		const FVector3f Size = Centres.GetSize();
		const int32 Axis = (Size.X >= Size.Y && Size.X >= Size.Z) ? 0 : (Size.Y >= Size.Z ? 1 : 2);
		Algo::Sort(MakeArrayView(Triangles.GetData() + First, Count),
			[&Centre, Axis](const FIntVector& Left, const FIntVector& Right) { return Centre(Left)[Axis] < Centre(Right)[Axis]; });

		const int32 LeftCount = Count / 2;
		const int32 LeftDepth = BuildTreeNode(Triangles, Positions, First, LeftCount, MaxLeaf, OutNodes);
		const int32 RightIndex = OutNodes.Num();
		const int32 RightDepth = BuildTreeNode(Triangles, Positions, First + LeftCount, Count - LeftCount, MaxLeaf, OutNodes);
		OutNodes[NodeIndex].Index = RightIndex;
		OutNodes[NodeIndex].NumTriangles = 0;
		return 1 + FMath::Max(LeftDepth, RightDepth);
	}
}


void RogueClimbShellBaker::BakeSurface(URogueClimbSurfaceData& Surface)
{
	const double StartSeconds = FPlatformTime::Seconds();

	const FShellSource Source{ Surface.GetName(), Surface.SourceMesh, Surface.SourceLOD, Surface.ExcludedMaterialSlots,
		Surface.GetEffectiveRegionBones(), Surface.MinIslandTriangles };
	FShellData Data;
	if (!BuildShellData(Source, Data))
	{
		return;
	}

	const FReferenceSkeleton& RefSkeleton = Surface.SourceMesh->GetRefSkeleton();
	const int32 NumVertices = Data.Vertices.Num();

	// Vertices and their weights. Only bones some vertex is weighted to make it into the bone list.
	TMap<int32, int32> RefToBone;
	TArray<FRogueClimbSurfaceBone> Bones;
	TArray<FVector3f> Positions;
	TArray<int32> InfluenceStart;
	TArray<uint16> InfluenceBones;
	TArray<float> InfluenceWeights;
	Positions.Reserve(NumVertices);
	InfluenceStart.Reserve(NumVertices + 1);
	int32 MaxInfluences = 0;
	for (const FShellVertex& Vertex : Data.Vertices)
	{
		Positions.Add(Vertex.Position);
		InfluenceStart.Add(InfluenceBones.Num());
		MaxInfluences = FMath::Max(MaxInfluences, Vertex.Influences.Num());
		for (const TPair<int32, float>& Influence : Vertex.Influences)
		{
			int32 BoneIndex = INDEX_NONE;
			if (const int32* Found = RefToBone.Find(Influence.Key))
			{
				BoneIndex = *Found;
			}
			else
			{
				BoneIndex = Bones.Num();
				RefToBone.Add(Influence.Key, BoneIndex);
				FRogueClimbSurfaceBone& Bone = Bones.AddDefaulted_GetRef();
				Bone.Name = RefSkeleton.GetBoneName(Influence.Key);
				Bone.BindPose = Data.BindComponentSpace[Influence.Key];
			}
			InfluenceBones.Add(uint16(BoneIndex));
			InfluenceWeights.Add(Influence.Value);
		}
	}
	InfluenceStart.Add(InfluenceBones.Num());

	// Wind every triangle outward: the query treats (B - A) x (C - A) as the outside, and skips back faces.
	// The render normals are the reference: they point out of the body whatever the index order's convention.
	TArray<FIntVector> Oriented;
	Oriented.Reserve(Data.Triangles.Num());
	int32 Flipped = 0;
	for (const FIntVector3& Triangle : Data.Triangles)
	{
		const FShellVertex& A = Data.Vertices[Triangle.X];
		const FShellVertex& B = Data.Vertices[Triangle.Y];
		const FShellVertex& C = Data.Vertices[Triangle.Z];
		const FVector3f Face = FVector3f::CrossProduct(B.Position - A.Position, C.Position - A.Position);
		const FVector3f Smooth = A.Normal + B.Normal + C.Normal;
		if (FVector3f::DotProduct(Face, Smooth) < 0.0f)
		{
			Oriented.Add(FIntVector(Triangle.X, Triangle.Z, Triangle.Y));
			++Flipped;
		}
		else
		{
			Oriented.Add(FIntVector(Triangle.X, Triangle.Y, Triangle.Z));
		}
	}

	// Group the triangles by region (hierarchy order), and list each region's vertices for its box.
	TArray<FRogueClimbSurfaceRegion> Regions;
	TArray<FIntVector> Triangles;
	TArray<int32> RegionVertices;
	Triangles.Reserve(Oriented.Num());
	TArray<int32> VertexStamp;
	VertexStamp.Init(INDEX_NONE, NumVertices);
	TArray<FName> EmptyRegions;
	for (const int32 RegionBone : Data.ClimbBoneIndices)
	{
		FRogueClimbSurfaceRegion Region;
		Region.Bone = RefSkeleton.GetBoneName(RegionBone);
		Region.FirstTriangle = Triangles.Num();
		Region.FirstVertex = RegionVertices.Num();
		for (int32 Triangle = 0; Triangle < Oriented.Num(); ++Triangle)
		{
			if (Data.TriangleBone[Triangle] != RegionBone)
			{
				continue;
			}
			const FIntVector& Corners = Oriented[Triangle];
			Triangles.Add(Corners);
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				if (VertexStamp[Corners[Corner]] != RegionBone)
				{
					VertexStamp[Corners[Corner]] = RegionBone;
					RegionVertices.Add(Corners[Corner]);
				}
			}
		}
		Region.NumTriangles = Triangles.Num() - Region.FirstTriangle;
		Region.NumVertices = RegionVertices.Num() - Region.FirstVertex;
		if (Region.NumTriangles > 0)
		{
			Regions.Add(Region);
		}
		else
		{
			EmptyRegions.Add(Region.Bone);
		}
	}

	if (Bones.Num() > MAX_uint16)
	{
		UE_LOG(LogRogueClimbShell, Error, TEXT("%s: %d bones are weighted; the climb surface stores bone indices as 16 bits."), *Surface.GetName(), Bones.Num());
		return;
	}

	// One tree per region, built in the bind pose. Its shape never changes; the runtime only refits its boxes.
	TArray<FRogueClimbSurfaceNode> Nodes;
	const int32 MaxLeaf = FMath::Clamp(Surface.MaxLeafTriangles, 1, 64);
	for (FRogueClimbSurfaceRegion& Region : Regions)
	{
		Region.FirstNode = Nodes.Num();
		Region.TreeDepth = BuildTreeNode(Triangles, Positions, Region.FirstTriangle, Region.NumTriangles, MaxLeaf, Nodes);
		Region.NumNodes = Nodes.Num() - Region.FirstNode;
	}

	// Per region, per bone weighted to its vertices: those vertices' box in the bone's bind space (see FRogueClimbSurfaceBoneBox).
	TArray<FRogueClimbSurfaceBoneBox> BoneBoxes;
	for (FRogueClimbSurfaceRegion& Region : Regions)
	{
		TMap<int32, FBox3f> ByBone;
		for (int32 Index = Region.FirstVertex; Index < Region.FirstVertex + Region.NumVertices; ++Index)
		{
			const int32 Vertex = RegionVertices[Index];
			const FVector Position(Positions[Vertex]);
			for (int32 Influence = InfluenceStart[Vertex]; Influence < InfluenceStart[Vertex + 1]; ++Influence)
			{
				const int32 Bone = InfluenceBones[Influence];
				const FVector Local = Bones[Bone].BindPose.InverseTransformPosition(Position);
				ByBone.FindOrAdd(Bone, FBox3f(ForceInit)) += FVector3f(Local);
			}
		}
		ByBone.KeySort(TLess<int32>());
		Region.FirstBoneBox = BoneBoxes.Num();
		for (const TPair<int32, FBox3f>& Entry : ByBone)
		{
			FRogueClimbSurfaceBoneBox& Box = BoneBoxes.AddDefaulted_GetRef();
			Box.Bone = Entry.Key;
			// A hair of padding for float rounding; the box is conservative by construction.
			Box.Min = Entry.Value.Min - FVector3f(0.01f);
			Box.Max = Entry.Value.Max + FVector3f(0.01f);
		}
		Region.NumBoneBoxes = BoneBoxes.Num() - Region.FirstBoneBox;
	}

	Surface.Modify();
	Surface.Bones = MoveTemp(Bones);
	Surface.Positions = MoveTemp(Positions);
	Surface.InfluenceStart = MoveTemp(InfluenceStart);
	Surface.InfluenceBones = MoveTemp(InfluenceBones);
	Surface.InfluenceWeights = MoveTemp(InfluenceWeights);
	Surface.Triangles = MoveTemp(Triangles);
	Surface.Nodes = MoveTemp(Nodes);
	Surface.NumNodes = Surface.Nodes.Num();
	Surface.BoneBoxes = MoveTemp(BoneBoxes);
	Surface.RegionVertices = MoveTemp(RegionVertices);
	Surface.Regions = MoveTemp(Regions);
	Surface.NumVertices = NumVertices;
	Surface.NumTriangles = Surface.Triangles.Num();
	Surface.MaxInfluences = MaxInfluences;
	Surface.FlippedTriangles = Flipped;
	Surface.BakedFrom = FString::Printf(TEXT("%s, LOD %d"), *Surface.SourceMesh->GetName(), Surface.SourceLOD);
	Surface.MarkPackageDirty();

	UE_LOG(LogRogueClimbShell, Display, TEXT("%s: baked %d triangles, %d vertices (welded), %d bones, up to %d influences per vertex, %d triangles rewound outward, %d tree nodes (leaves of up to %d triangles), %d bone boxes, in %.2f s. Save the asset."),
		*Surface.GetName(), Surface.NumTriangles, NumVertices, Surface.Bones.Num(), MaxInfluences, Flipped, Surface.NumNodes, MaxLeaf, Surface.BoneBoxes.Num(),
		FPlatformTime::Seconds() - StartSeconds);
	for (const TPair<FName, FSlotStats>& Slot : Data.Slots)
	{
		UE_LOG(LogRogueClimbShell, Display, TEXT("  slot %-24s %6d triangles%s"), *Slot.Key.ToString(), Slot.Value.Triangles, Slot.Value.bExcluded ? TEXT("  (excluded)") : TEXT(""));
	}
	for (const FRogueClimbSurfaceRegion& Region : Surface.Regions)
	{
		UE_LOG(LogRogueClimbShell, Display, TEXT("  region %-16s %6d triangles %6d vertices %6d tree nodes, depth %2d, %3d bone boxes"), *Region.Bone.ToString(), Region.NumTriangles,
			Region.NumVertices, Region.NumNodes, Region.TreeDepth, Region.NumBoneBoxes);
	}
	if (Data.IslandTrianglesMoved > 0)
	{
		UE_LOG(LogRogueClimbShell, Display, TEXT("  %d triangles moved to the region around them (islands under %d triangles)."), Data.IslandTrianglesMoved, Surface.MinIslandTriangles);
	}
	for (const FName Missing : Data.MissingClimbBones)
	{
		UE_LOG(LogRogueClimbShell, Warning, TEXT("  region bone %s isn't on %s; skipped."), *Missing.ToString(), *Surface.SourceMesh->GetName());
	}
	for (const FName Empty : EmptyRegions)
	{
		UE_LOG(LogRogueClimbShell, Display, TEXT("  region %s got no triangles; dropped."), *Empty.ToString());
	}
	for (const FName Unknown : Data.UnknownExcludedSlots)
	{
		UE_LOG(LogRogueClimbShell, Warning, TEXT("  excluded slot %s isn't on %s."), *Unknown.ToString(), *Surface.SourceMesh->GetName());
	}
}
