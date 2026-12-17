// Copyright Epic Games, Inc. All Rights Reserved.

#include "Modules/ModuleManager.h"
#include "AI/Giant/RogueClimbShell.h"
#include "AI/Giant/RogueClimbSurfaceData.h"
#include "RogueClimbShellBaker.h"
#include "RogueClimbSurfaceStretch.h"

// Editor-only module. Hosts offline tooling that writes runtime data onto assets: the climb anim
// modifiers, the climb shell baker behind URogueClimbShell's Bake / Measure Gaps buttons, and the climb surface bake.
class FActionRoguelikeEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		// The shell lives in the runtime module, which can't link editor code; hand it the baker here.
		URogueClimbShell::EditorBakeHandler = [](URogueClimbShell& Shell, bool bWriteMeshes)
		{
			RogueClimbShellBaker::Run(Shell, bWriteMeshes);
		};
		URogueClimbShell::EditorCompareHandler = [](URogueClimbShell& Shell)
		{
			RogueClimbShellBaker::Compare(Shell);
		};
		URogueClimbSurfaceData::EditorBakeHandler = [](URogueClimbSurfaceData& Surface)
		{
			RogueClimbShellBaker::BakeSurface(Surface);
		};
		URogueClimbSurfaceData::EditorMeasureStretchHandler = [](URogueClimbSurfaceData& Surface)
		{
			RogueClimbSurfaceStretch::Measure(Surface);
		};
	}

	virtual void ShutdownModule() override
	{
		URogueClimbShell::EditorBakeHandler = nullptr;
		URogueClimbShell::EditorCompareHandler = nullptr;
		URogueClimbSurfaceData::EditorBakeHandler = nullptr;
		URogueClimbSurfaceData::EditorMeasureStretchHandler = nullptr;
	}
};

IMPLEMENT_MODULE(FActionRoguelikeEditorModule, ActionRoguelikeEditor);
