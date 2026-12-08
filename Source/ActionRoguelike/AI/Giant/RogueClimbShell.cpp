// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueClimbShell.h"


#if WITH_EDITOR
TFunction<void(URogueClimbShell&, bool)> URogueClimbShell::EditorBakeHandler;
TFunction<void(URogueClimbShell&)> URogueClimbShell::EditorCompareHandler;
#endif


void URogueClimbShell::Bake()
{
	RunEditorBake(/*bWriteMeshes*/ true);
}


void URogueClimbShell::MeasureGaps()
{
	RunEditorBake(/*bWriteMeshes*/ false);
}


void URogueClimbShell::CompareMeshes()
{
#if WITH_EDITOR
	if (EditorCompareHandler)
	{
		EditorCompareHandler(*this);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("ClimbShell: the ActionRoguelikeEditor module isn't loaded, so there's nothing to compare with."));
	}
#endif
}


void URogueClimbShell::RunEditorBake(bool bWriteMeshes)
{
#if WITH_EDITOR
	if (EditorBakeHandler)
	{
		EditorBakeHandler(*this, bWriteMeshes);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("ClimbShell: the ActionRoguelikeEditor module isn't loaded, so there's nothing to bake with."));
	}
#endif
}


TArray<FName> URogueClimbShell::GetEffectiveClimbBones() const
{
	return ClimbBones.IsEmpty() ? GetDefaultClimbBones() : ClimbBones;
}


TArray<FName> URogueClimbShell::GetDefaultClimbBones()
{
	// UE5 mannequin skeleton. Twist bones get their own pieces: the finer the split, the smaller each
	// piece's error. Fingers, IK and helper bones fold into the nearest listed ancestor.
	TArray<FName> Bones = {
		"pelvis", "spine_01", "spine_02", "spine_03", "spine_04", "spine_05", "neck_01", "neck_02", "head",
	};

	for (const TCHAR* Side : { TEXT("l"), TEXT("r") })
	{
		for (const TCHAR* Bone : {
			TEXT("clavicle"), TEXT("upperarm"), TEXT("upperarm_twist_01"), TEXT("upperarm_twist_02"),
			TEXT("lowerarm"), TEXT("lowerarm_twist_01"), TEXT("lowerarm_twist_02"), TEXT("hand"),
			TEXT("thigh"), TEXT("thigh_twist_01"), TEXT("thigh_twist_02"),
			TEXT("calf"), TEXT("calf_twist_01"), TEXT("calf_twist_02"), TEXT("foot"), TEXT("ball") })
		{
			Bones.Add(FName(FString::Printf(TEXT("%s_%s"), Bone, Side)));
		}
	}
	return Bones;
}
