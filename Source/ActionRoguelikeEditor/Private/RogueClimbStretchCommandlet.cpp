// Fill out your copyright notice in the Description page of Project Settings.

#include "RogueClimbStretchCommandlet.h"

#include "AI/Giant/RogueClimbSurfaceData.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/PackageName.h"
#include "RogueClimbSurfaceStretch.h"

DEFINE_LOG_CATEGORY_STATIC(LogRogueClimbStretchCommandlet, Log, All);

namespace
{
	/** "/Game/Path/Asset" -> "/Game/Path/Asset.Asset"; a full object path is kept. */
	FString ToObjectPath(const FString& Path)
	{
		return Path.Contains(TEXT(".")) ? Path : Path + TEXT(".") + FPackageName::GetShortName(Path);
	}
}

URogueClimbStretchCommandlet::URogueClimbStretchCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 URogueClimbStretchCommandlet::Main(const FString& Params)
{
	FString SurfacePath;
	if (!FParse::Value(*Params, TEXT("Surface="), SurfacePath))
	{
		UE_LOG(LogRogueClimbStretchCommandlet, Error, TEXT("Usage: -run=RogueClimbStretch -Surface=/Game/Path/DA_Surface [-Clips=/Game/A+/Game/B] [-PoseMesh=/Game/Path/SKM] [-Scale=15] [-Window=2]"));
		return 1;
	}
	URogueClimbSurfaceData* Surface = LoadObject<URogueClimbSurfaceData>(nullptr, *ToObjectPath(SurfacePath));
	if (!Surface)
	{
		UE_LOG(LogRogueClimbStretchCommandlet, Error, TEXT("No climb surface data at %s."), *SurfacePath);
		return 1;
	}

#if WITH_EDITORONLY_DATA
	FString ClipList;
	if (FParse::Value(*Params, TEXT("Clips="), ClipList))
	{
		TArray<FString> ClipPaths;
		ClipList.ParseIntoArray(ClipPaths, TEXT("+"));
		Surface->StretchAnimations.Reset();
		for (const FString& ClipPath : ClipPaths)
		{
			if (UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr, *ToObjectPath(ClipPath)))
			{
				Surface->StretchAnimations.Add(Clip);
			}
			else
			{
				UE_LOG(LogRogueClimbStretchCommandlet, Warning, TEXT("No animation sequence at %s; skipped."), *ClipPath);
			}
		}
	}
	FString PoseMeshPath;
	if (FParse::Value(*Params, TEXT("PoseMesh="), PoseMeshPath))
	{
		Surface->StretchPoseMesh = LoadObject<USkeletalMesh>(nullptr, *ToObjectPath(PoseMeshPath));
		if (!Surface->StretchPoseMesh)
		{
			UE_LOG(LogRogueClimbStretchCommandlet, Error, TEXT("No skeletal mesh at %s."), *PoseMeshPath);
			return 1;
		}
	}
	float Scale = 0.0f;
	if (FParse::Value(*Params, TEXT("Scale="), Scale) && Scale > 0.0f)
	{
		Surface->StretchScale = Scale;
	}
	float Window = 0.0f;
	if (FParse::Value(*Params, TEXT("Window="), Window) && Window >= 0.0f)
	{
		Surface->StretchWindowSeconds = Window;
	}
#endif

	RogueClimbSurfaceStretch::Measure(*Surface);
	return 0;
}
