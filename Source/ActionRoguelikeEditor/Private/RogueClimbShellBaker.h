// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"

class URogueClimbShell;
class URogueClimbSurfaceData;

namespace RogueClimbShellBaker
{
	/**
	 * Splits the shell's SourceMesh into one piece per climb bone, writes each piece as a static mesh when
	 * bWriteMeshes, and measures every piece and seam against the real skinned surface over the report clips.
	 * Results go back onto the shell (Pieces, Seams, ReportFile) and into a markdown report under Saved/ClimbShell.
	 */
	void Run(URogueClimbShell& Shell, bool bWriteMeshes);

	/**
	 * Skins SourceMesh and CompareMesh with the same poses (ref pose + every report clip frame) and measures, at
	 * ReportScale, how far each surface is from the other: render skin -> climb mesh (does a hand sink or float?)
	 * and climb mesh -> render skin (is there climbable surface where the troll has none?). Per body region.
	 */
	void Compare(URogueClimbShell& Shell);

	/**
	 * Bakes a deforming climb surface: welds the source mesh's vertices (with their skin weights), winds every triangle
	 * outward, and groups the triangles into body regions. Results go onto the asset (save it afterwards).
	 */
	void BakeSurface(URogueClimbSurfaceData& Surface);
}
