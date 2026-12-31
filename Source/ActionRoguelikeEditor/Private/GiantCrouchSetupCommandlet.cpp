#include "GiantCrouchSetupCommandlet.h"

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "AssetCompilingManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"

namespace
{
bool SaveClip(UAnimSequence* Asset)
{
	UPackage* Package = Asset->GetOutermost();
	Asset->MarkPackageDirty();
	FAssetCompilingManager::Get().FinishAllCompilation();
	const FString Filename = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	return UPackage::SavePackage(Package, Asset, *Filename, Args);
}

// Build just the two clips we use, on the project's Manny skeleton. No dependency on the pack's demo mesh.
UAnimSequence* BakeClip(UAnimSequence* Source, USkeleton* Skeleton, bool bWalk)
{
	const FString Name = bWalk ? TEXT("A_GiantCrouch_Walk") : TEXT("A_GiantCrouch_Idle");
	const FString Path = TEXT("/Game/CrouchAnimationPack/Player/") + Name;
	if (FPackageName::DoesPackageExist(Path))
	{
		UAnimSequence* Existing = LoadObject<UAnimSequence>(nullptr, *(Path + TEXT(".") + Name));
		if (!Existing || Existing->GetSkeleton() != Skeleton)
		{
			UE_LOG(LogTemp, Error, TEXT("Expected a Manny animation at %s"), *Path);
			return nullptr;
		}
		return Existing;
	}

	const IAnimationDataModel* Model = Source->GetDataModel();

	// Fwd_Loop spans three steps at 30 fps. Use one complete stride and blend the last six frames
	// into the matching lead-in so the two feet and their IK targets agree across the loop.
	const int32 First = bWalk ? 12 : 0;
	const int32 Frames = bWalk ? 39 : Model->GetNumberOfFrames();
	if (Frames <= 0 || First + Frames >= Model->GetNumberOfKeys() || Model->GetFrameRate() != FFrameRate(30, 1)
		|| !Model->IsValidBoneTrackName(TEXT("pelvis")) || !Model->IsValidBoneTrackName(TEXT("ik_foot_l")) || !Model->IsValidBoneTrackName(TEXT("ik_foot_r")))
	{
		UE_LOG(LogTemp, Error, TEXT("Unexpected source animation format for %s"), *Source->GetName());
		return nullptr;
	}

	UAnimSequence* Clip = NewObject<UAnimSequence>(CreatePackage(*Path), *Name, RF_Public | RF_Standalone);
	Clip->SetSkeleton(Skeleton);
	IAnimationDataController& Controller = Clip->GetController();
	Controller.InitializeModel();
	Controller.OpenBracket(FText::FromString(Name), false);
	Controller.SetFrameRate(Model->GetFrameRate(), false);
	Controller.SetNumberOfFrames(Frames, false);

	TArray<FName> Bones;
	Model->GetBoneTrackNames(Bones);
	bool bSuccess = true;
	for (FName Bone : Bones)
	{
		if (Skeleton->GetReferenceSkeleton().FindBoneIndex(Bone) == INDEX_NONE)
		{
			continue;
		}
		TArray<FVector> Positions, Scales;
		TArray<FQuat> Rotations;
		for (int32 Frame = 0; Frame <= Frames; ++Frame)
		{
			FTransform Key = Model->GetBoneTrackTransform(Bone, First + Frame);
			if (bWalk && Frame > Frames - 6)
			{
				const float Alpha = 1.f - (Frames - Frame) / 6.f;
				Key.BlendWith(Model->GetBoneTrackTransform(Bone, First + Frame - Frames), Alpha);
			}
			// Only Mover translates the pawn, including when the floor is moving.
			Positions.Add(Bone == TEXT("root") ? FVector::ZeroVector : Key.GetTranslation());
			Rotations.Add(Key.GetRotation());
			Scales.Add(Key.GetScale3D());
		}
		if (!Controller.AddBoneCurve(Bone, false) || !Controller.SetBoneTrackKeys(Bone, Positions, Rotations, Scales, false))
		{
			UE_LOG(LogTemp, Error, TEXT("Failed to copy %s from %s"), *Bone.ToString(), *Source->GetName());
			bSuccess = false;
			break;
		}
	}
	Controller.NotifyPopulated();
	Controller.CloseBracket(false);
	if (!bSuccess)
	{
		return nullptr;
	}

	FAssetRegistryModule::AssetCreated(Clip);
	return SaveClip(Clip) ? Clip : nullptr;
}
}

UGiantCrouchSetupCommandlet::UGiantCrouchSetupCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UGiantCrouchSetupCommandlet::Main(const FString& Params)
{
	USkeleton* Skeleton = LoadObject<USkeleton>(nullptr, TEXT("/Game/ControlRig/Characters/Mannequins/Meshes/SK_Mannequin.SK_Mannequin"));
	UAnimSequence* Idle = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/CrouchAnimationPack/Animations/anim_Crouch_Idle_L_01.anim_Crouch_Idle_L_01"));
	UAnimSequence* Walk = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/CrouchAnimationPack/Animations/anim_Crouch_Fwd_Loop.anim_Crouch_Fwd_Loop"));
	if (!Skeleton || !Idle || !Walk)
	{
		UE_LOG(LogTemp, Error, TEXT("Giant crouch requires Manny and the Advance Crouch Animation Pack in /Game/CrouchAnimationPack."));
		return 1;
	}

	if (!BakeClip(Idle, Skeleton, false) || !BakeClip(Walk, Skeleton, true))
	{
		return 1;
	}
	UE_LOG(LogTemp, Display, TEXT("The two Manny clips for BS_GiantCrouch are ready."));
	return 0;
}
