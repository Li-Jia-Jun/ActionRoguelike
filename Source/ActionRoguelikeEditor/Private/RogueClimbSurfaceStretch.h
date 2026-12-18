// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class URogueClimbSurfaceData;

namespace RogueClimbSurfaceStretch
{
	/**
	 * Measure Stretch: how much a creature's climb surface deforms under its clips, at the creature's scale.
	 *  - Skins the surface over every frame of the asset's Stretch Animations exactly as the game does (the clip evaluated on
	 *    the animated mesh, the climb mesh's own bind, linear blend).
	 *  - Draws pairs of skin points along the skin (not across a gap) in distance bands, and measures per pair, over each clip:
	 *    how much their distance changes, how far one drifts in the other's frame (the error if it rode the other's anchor,
	 *    FRogueRideAnchor), and how much the angle between their normals changes.
	 *  - Writes a markdown report and a CSV of every pair under Saved/ClimbSurface, and a summary to the Output Log.
	 * Docs/climb/climb-skin-stretch.md.
	 */
	void Measure(URogueClimbSurfaceData& Surface);
}
