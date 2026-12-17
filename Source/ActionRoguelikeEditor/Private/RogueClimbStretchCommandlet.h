// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "RogueClimbStretchCommandlet.generated.h"

/**
 * Measure Stretch from a terminal, without opening the editor (RogueClimbSurfaceStretch::Measure; nothing is saved):
 *
 *   UnrealEditor-Cmd.exe <project> -run=RogueClimbStretch -Surface=/Game/Path/DA_Surface
 *       [-Clips=/Game/Path/ClipA+/Game/Path/ClipB] [-PoseMesh=/Game/Path/SKM_Creature] [-Scale=15] [-Window=2]
 *
 * Clips, pose mesh, scale and window (seconds) override the asset's Stretch settings for this run only. Docs/climb/climb-skin-stretch.md.
 */
UCLASS()
class URogueClimbStretchCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	URogueClimbStretchCommandlet();

	virtual int32 Main(const FString& Params) override;
};
