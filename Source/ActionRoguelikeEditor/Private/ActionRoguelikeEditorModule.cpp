// Copyright Epic Games, Inc. All Rights Reserved.

#include "Modules/ModuleManager.h"
#include "AI/Giant/RogueClimbShell.h"
#include "AI/Giant/RogueClimbSurfaceData.h"
#include "RogueClimbShellBaker.h"
#include "RogueClimbSurfaceStretch.h"
#include "RogueHangConstraintVisualizer.h"
#include "Player/Movement/RogueHangConstraintComponent.h"
#include "Editor/UnrealEdEngine.h"
#include "UnrealEdGlobals.h"

// Editor-only module. Hosts offline tooling that writes runtime data onto assets: the climb anim
// modifiers, the climb shell baker behind URogueClimbShell's Bake / Measure Gaps buttons, and the climb surface bake.
class FActionRoguelikeEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (GUnrealEd)
		{
			RegisterVisualizer();
		}
		else
		{
			FCoreDelegates::OnPostEngineInit.AddRaw(this, &FActionRoguelikeEditorModule::RegisterVisualizer);
		}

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
		FCoreDelegates::OnPostEngineInit.RemoveAll(this);
		if (GUnrealEd && Visualizer.IsValid())
		{
			GUnrealEd->UnregisterComponentVisualizer(URogueHangConstraintComponent::StaticClass()->GetFName());
		}
		Visualizer.Reset();
		URogueClimbShell::EditorBakeHandler = nullptr;
		URogueClimbShell::EditorCompareHandler = nullptr;
		URogueClimbSurfaceData::EditorBakeHandler = nullptr;
		URogueClimbSurfaceData::EditorMeasureStretchHandler = nullptr;
	}

private:
	TSharedPtr<FRogueHangConstraintVisualizer> Visualizer;

	void RegisterVisualizer()
	{
		if (GUnrealEd && !IsRunningCommandlet())
		{
			Visualizer = MakeShared<FRogueHangConstraintVisualizer>();
			GUnrealEd->RegisterComponentVisualizer(URogueHangConstraintComponent::StaticClass()->GetFName(), Visualizer);
			Visualizer->OnRegister();
		}
	}
};

IMPLEMENT_MODULE(FActionRoguelikeEditorModule, ActionRoguelikeEditor);
