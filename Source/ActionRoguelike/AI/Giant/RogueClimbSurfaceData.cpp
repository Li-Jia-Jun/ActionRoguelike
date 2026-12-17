// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueClimbSurfaceData.h"


#if WITH_EDITOR
TFunction<void(URogueClimbSurfaceData&)> URogueClimbSurfaceData::EditorBakeHandler;
TFunction<void(URogueClimbSurfaceData&)> URogueClimbSurfaceData::EditorMeasureStretchHandler;
#endif


void URogueClimbSurfaceData::Bake()
{
#if WITH_EDITOR
	if (EditorBakeHandler)
	{
		EditorBakeHandler(*this);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("ClimbSurface: the ActionRoguelikeEditor module isn't loaded, so there's nothing to bake with."));
	}
#endif
}


void URogueClimbSurfaceData::MeasureStretch()
{
#if WITH_EDITOR
	if (EditorMeasureStretchHandler)
	{
		EditorMeasureStretchHandler(*this);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("ClimbSurface: the ActionRoguelikeEditor module isn't loaded, so there's nothing to measure with."));
	}
#endif
}


TArray<FName> URogueClimbSurfaceData::GetEffectiveRegionBones() const
{
	return RegionBones.IsEmpty() ? GetDefaultRegionBones() : RegionBones;
}


TArray<FName> URogueClimbSurfaceData::GetDefaultRegionBones()
{
	// UE5 mannequin skeleton, 15 regions:
	//  - pelvis = hips + lower torso (spine_01, spine_02 fold in);
	//  - spine_03 = upper torso (spine_04/05, neck, clavicles fold in);
	//  - head;
	//  - per side: upper arm, lower arm, hand (fingers), thigh, calf, foot (ball, toes). Twist bones fold into their limb bone.
	TArray<FName> Bones = { "pelvis", "spine_03", "head" };
	for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
	{
		for (const TCHAR* Bone : { TEXT("upperarm"), TEXT("lowerarm"), TEXT("hand"), TEXT("thigh"), TEXT("calf"), TEXT("foot") })
		{
			Bones.Add(FName(FString::Printf(TEXT("%s_%s"), Bone, Side)));
		}
	}
	return Bones;
}
