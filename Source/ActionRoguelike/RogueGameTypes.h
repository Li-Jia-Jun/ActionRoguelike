#pragma once

#define NAME_TargetActor "TargetActor"

#define INTERACTION_CHANNEL ECC_GameTraceChannel1
#define PROJECTILE_CHANNEL ECC_GameTraceChannel2

// Every climb probe (surface map, rolling ball, grab trigger, mantle lip, fit tests) traces on this channel.
// Trace channel "Climb", default response Block, so world geometry stays climbable; anything that must not be
// grabbed (the giant's capsule and physics-asset bodies) ignores it, and the giant's climb mesh blocks it.
#define CLIMB_CHANNEL ECC_GameTraceChannel3