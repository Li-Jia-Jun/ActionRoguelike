// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "HAL/IConsoleManager.h"

// THE CLIMB'S DEBUG SWITCHES (Docs/climb/README.md#debug). Each climb feature has its own game.climbing.Debug* switch, all off by
// default. game.climbing.DebugDraw is the MASTER over all of them: on (the default) leaves each to its own switch; off turns every
// climb debug off at once, draws and logs, whatever its own switch says. It never turns one on.
//
// Defined in RogueCharacterMoverComponent.cpp. The giant's own (game.climbing.DebugClimbFloor, DebugClimbSurface) are defined with
// their components and go through IsOn / Level too.
extern TAutoConsoleVariable<bool> CVarClimbingDebugDrawing;      // game.climbing.DebugDraw - the master
extern TAutoConsoleVariable<bool> CVarClimbingDebugClimbMove;    // game.climbing.DebugClimbMove - the sustained climb and its limbs
extern TAutoConsoleVariable<bool> CVarClimbingDebugCornerTurn;   // game.climbing.DebugCornerTurn - the corner probes and the turn
extern TAutoConsoleVariable<bool> CVarClimbingDebugMantle;       // game.climbing.DebugMantle - the mantle up and down
extern TAutoConsoleVariable<bool> CVarClimbingDebugGetUp;        // game.climbing.DebugGetUp - lying and the get-up
extern TAutoConsoleVariable<bool> CVarClimbingDebugSurfaceMap;   // game.climbing.DebugSurfaceMap
extern TAutoConsoleVariable<bool> CVarClimbingDebugLeash;        // game.climbing.DebugLeash
extern TAutoConsoleVariable<bool> CVarClimbingDebugShake;        // game.climbing.DebugShake
extern TAutoConsoleVariable<bool> CVarClimbingDebugRollingBall;  // game.climbing.DebugRollingBall
extern TAutoConsoleVariable<bool> CVarClimbingDebugRide;         // game.climbing.DebugClimbRide

namespace RogueClimbDebug
{
	/** The master: off = every climb debug off. */
	inline bool IsMasterOn()
	{
		return CVarClimbingDebugDrawing.GetValueOnGameThread();
	}

	/** A climb debug switch: on only while the master is on too. */
	inline bool IsOn(const TAutoConsoleVariable<bool>& Switch)
	{
		return IsMasterOn() && Switch.GetValueOnGameThread();
	}

	/** A climb debug level switch (0 = off): on only while the master is on too. */
	inline bool IsOn(const TAutoConsoleVariable<int32>& Switch)
	{
		return IsMasterOn() && Switch.GetValueOnGameThread() > 0;
	}

	/** A climb debug level switch's level, 0 while the master is off. */
	inline int32 Level(const TAutoConsoleVariable<int32>& Switch)
	{
		return IsMasterOn() ? Switch.GetValueOnGameThread() : 0;
	}
}
