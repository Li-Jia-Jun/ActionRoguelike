#include "RogueCharacterMoverComponent.h"

#include "RogueClimbDebug.h"
#include "RogueClimbOrientation.h"
#include "RogueGameTypes.h"
#include "RogueSurfaceQuery.h"

// The original ceiling exchange lasts 0.15 + 0.35 + 0.10 + 0.35 + 0.15 seconds.
// A recovery scales this same sequence to the profile's Effort Duration.
double FRogueHangReorientation::PhaseStart(ERogueHangPhase Phase)
{
	switch (Phase)
	{
	case ERogueHangPhase::Prepare:      return 0.;
	case ERogueHangPhase::TurnReach:    return 0.15 / CeilingSeconds;
	case ERogueHangPhase::TurnTransfer: return 0.50 / CeilingSeconds;
	case ERogueHangPhase::TurnFollow:   return 0.60 / CeilingSeconds;
	case ERogueHangPhase::TurnSeat:     return 0.95 / CeilingSeconds;
	default: return 1.;
	}
}

namespace
{
	using Phase = ERogueHangPhase;
	constexpr Phase Stages[] = { Phase::Prepare, Phase::TurnReach, Phase::TurnTransfer, Phase::TurnFollow, Phase::TurnSeat, Phase::Idle };
}

ERogueHangPhase FRogueHangReorientation::Phase() const
{
	for (int32 I = 1; I < UE_ARRAY_COUNT(Stages); ++I)
	{
		if (Elapsed < PhaseStart(Stages[I]) * Duration)
		{
			return Stages[I - 1];
		}
	}
	return ERogueHangPhase::Idle;
}

double FRogueHangReorientation::Progress(ERogueHangPhase Stage) const
{
	for (int32 I = 1; I < UE_ARRAY_COUNT(Stages); ++I)
	{
		if (Stages[I - 1] == Stage)
		{
			return FMath::SmoothStep(PhaseStart(Stage) * Duration, PhaseStart(Stages[I]) * Duration, Elapsed);
		}
	}
	return 0.;
}

double FRogueHangReorientation::Yaw(bool bWideGrips) const
{
	// With full-width ceiling holds, keep the shoulders square to the brief
	// double support. Continuing to turn here yanks the loaded arm at landing.
	if (bWideGrips)
	{
		return Radians * 0.5 * (Progress(ERogueHangPhase::TurnReach) + Progress(ERogueHangPhase::TurnFollow));
	}
	// Let the reaching hand leave first. Carry through the weight transfer without stopping at 90 degrees.
	return Radians * FMath::SmoothStep(Duration * 0.16, Duration * 0.84, Elapsed);
}

double FRogueHangReorientation::PullWeight() const
{
	return FMath::SmoothStep(0., 0.18 * Duration, Elapsed) * (1. - FMath::SmoothStep(0.84 * Duration, LoweringEnd(), Elapsed));
}

double FRogueHangReorientation::RightLoad() const
{
	if (!ExchangesHands())
	{
		return 0.5;
	}
	const double LeadLoad = 0.5 * (1. - Progress(ERogueHangPhase::Prepare))
		+ Progress(ERogueHangPhase::TurnTransfer) - 0.5 * Progress(ERogueHangPhase::TurnSeat);
	return Lead() == 1 ? LeadLoad : 1. - LeadLoad;
}

bool FRogueHangReorientation::Supports(int32 Side) const
{
	if (!ExchangesHands()) { return true; }
	const auto Stage = Phase();
	if (Stage == ERogueHangPhase::TurnReach) { return Side != Lead(); }
	return Stage != ERogueHangPhase::TurnFollow || Side == Lead();
}

void URogueCharacterMoverComponent::LandHangGrip(FClimbLimbPin& Pin)
{
	Pin.bRegripSwing = false;
	Pin.bPinned = Pin.bHasLastPin = true;
	Pin.LastPinLocation = Pin.Location;
	Pin.LastPinNormal = Pin.Normal;
	Pin.LeashPlantDistance = -1.f;
	Pin.bLeashDragged = false;
	Pin.bFollowValid = false; // show the exact end of the arc even if this tick crossed its end
}

bool URogueCharacterMoverComponent::PlanHangTurn()
{
	const FVector Across = RightHandPin.Location - LeftHandPin.Location;
	const FVector Right = GetHangRight();
	if (!bCanMoveOnWall || !GetWorld() || (Across | Right) <= 0.0)
	{
		return false;
	}

	// The old holds are already known. Check the one extra contact beside the left
	// palm before letting go. The right hand will seat on the exact old hold last.
	const FVector Normal = LeftHandPin.Normal;
	FHitResult Hit;
	auto FindTransfer = [&](const FVector& Direction)
	{
		const FVector Tangent = FVector::VectorPlaneProject(Direction, Normal).GetSafeNormal();
		const FVector Beside = LeftHandPin.Location + Tangent * 11.0;
		return !Tangent.IsZero() && RogueSurfaceQuery::LineTraceSingle(GetWorld(), Hit, Beside + Normal * 8.0,
			Beside - Normal * 8.0, CLIMB_CHANNEL, ClimbQueryParams) && !Hit.bStartPenetrating && (Hit.ImpactNormal | Normal) >= 0.9;
	};
	// At the edge, try just inside the original pair before declining the turn.
	if (!FindTransfer(Right ^ GetUpDirection()) && !FindTransfer(Across))
	{
		return false;
	}

	HangStep = FHangStep();
	HangStep.Settings = Profile().Ceiling.HangClimb;
	HangStep.BodySwing = Profile().BodySwing;
	HangStep.Turn.Duration = FRogueHangReorientation::CeilingSeconds;
	HangStep.Turn.Radians = -UE_PI;
	HangStep.bRightLeads = true;
	HangStep.Left = { Across, Normal, RightHandPin.Normal };
	HangStep.Right = { Hit.ImpactPoint - RightHandPin.Location, RightHandPin.Normal, Hit.ImpactNormal };
	return true;
}


// One hand reaches beside the supporting palm. After the transfer the other hand
// takes the old hold and the first slides into place. Don't animate the ride anchors.
FVector FRogueHangReorientation::HandOffset(int32 Side, const FVector& Normal, const FVector& LiveHalf) const
{
	const double Sign = Side == 0 ? -1. : 1.;
	if (!Active() || !ExchangesHands())
	{
		return Sign * LiveHalf;
	}
	const bool bLead = Side == Lead();
	const double U = Progress(bLead ? ERogueHangPhase::TurnReach : ERogueHangPhase::TurnFollow);
	const FVector From = FMath::Lerp(LiveHalf, StartHalf, Progress(ERogueHangPhase::Prepare));
	const FVector To = FMath::Lerp(EndHalf, LiveHalf, Progress(ERogueHangPhase::TurnSeat));
	const FVector Extra = bLead ? Beside * (1. - Progress(ERogueHangPhase::TurnSeat)) : FVector::ZeroVector;
	const FVector Contact = FMath::Lerp(Sign * From, Sign * To + Extra, U);
	const FVector Arc = Normal * Lift[bLead ? 0 : 1] + (bLead ? Beside : -Beside);
	return FVector::VectorPlaneProject(Contact, Normal) + Arc * (4. * U * (1. - U));
}

FVector FRogueHangReorientation::SupportOffset(const FVector& Normal) const
{
	if (!Active() || !ExchangesHands()) { return FVector::ZeroVector; }
	// Blend between planted positions only. The hand in flight has zero load.
	const FVector Half = Elapsed < 0.5 * Duration ? StartHalf : EndHalf;
	return FMath::Lerp(HandOffset(0, Normal, Half), HandOffset(1, Normal, Half), RightLoad());
}

// Exchange real ceiling pins on the same clock as the recovery turn. Consume every
// crossed boundary in order so even a hitch cannot leave both hands unpinned.
void URogueCharacterMoverComponent::AdvanceHangTurn()
{
	auto& Turn = HangStep.Turn;
	if (HangStep.Phase == EHangPhase::Idle)
	{
		LeftHandPin.Weight = RightHandPin.Weight = 1.f;
		HangStep.StartedMs = LastPreSimTimeMs;
		HangStep.Phase = EHangPhase::Prepare;
	}
	Turn.Elapsed = (LastPreSimTimeMs - HangStep.StartedMs) * 0.001;
	const auto Stage = Turn.Phase();
	for (int32 I = 1; I < UE_ARRAY_COUNT(Stages) && HangStep.Phase != Stage; ++I)
	{
		if (Stages[I - 1] != HangStep.Phase) { continue; }
		HangStep.Phase = Stages[I];
		auto Reach = [&](FClimbLimbPin& Pin, const FHangReach& Grip, float Lift)
		{
			BeginRegripSwing(Pin);
			Pin.Location += Grip.Delta;
			Pin.Normal = Grip.ToNormal;
			const double Start = Turn.PhaseStart(Stages[I]) * Turn.Duration;
			Pin.RegripSwingStartMs = HangStep.StartedMs + Start * 1000.;
			Pin.RegripSwingDuration = Turn.PhaseStart(Stages[I + 1]) * Turn.Duration - Start;
			Pin.RegripSwingLift = FMath::Max(0.f, Lift);
			Pin.RegripSwingPeelDir = FVector::ZeroVector;
		};
		switch (HangStep.Phase)
		{
		case EHangPhase::TurnReach:
			Reach(RightHandPin, HangStep.Right, HangStep.Settings.ReachLift);
			break;
		case EHangPhase::TurnTransfer:
			HangStep.Left = { RightHandPin.LastPinLocation - LeftHandPin.Location, LeftHandPin.Normal, RightHandPin.LastPinNormal };
			LandHangGrip(RightHandPin);
			break;
		case EHangPhase::TurnFollow:
			Reach(LeftHandPin, HangStep.Left, HangStep.Settings.FollowLift);
			break;
		case EHangPhase::TurnSeat:
			HangStep.Right = { LeftHandPin.LastPinLocation - RightHandPin.Location, RightHandPin.Normal, LeftHandPin.LastPinNormal };
			LandHangGrip(LeftHandPin);
			Reach(RightHandPin, HangStep.Right, FMath::Min(2.f, HangStep.Settings.FollowLift));
			break;
		case EHangPhase::Idle:
			LandHangGrip(RightHandPin);
			bHangFacingReversed = !bHangFacingReversed;
			HangStep = {};
			return;
		default: checkNoEntry(); break;
		}
	}
	HangStep.Progress = Turn.Progress(Stage);
}

// The ride can turn a roof into a wall without changing the original catch type.
// Preserve navigation heading on the roof and use the live surface on a wall.
FVector URogueCharacterMoverComponent::HangRecoveryRight() const
{
	const FVector Up = GetUpDirection();
	const FVector Normal = ClimbFrameNormal.GetSafeNormal();
	const auto& Ceiling = Profile().Ceiling;
	const bool bRoof = CanClimbCeilings() && Ceiling.bClimbSuspendedIdle && RogueClimbOrientation::IsCeiling(
		Normal | Up, bClimbOnCeiling, Ceiling.ClimbCeilingSlopeDegrees, Ceiling.ClimbCeilingHysteresisDegrees);
	const FVector WallRight = (Normal ^ Up).GetSafeNormal();
	if (!bRoof && !WallRight.IsZero()) { return WallRight; }
	return FVector::VectorPlaneProject(GetHangRight(), Up).GetSafeNormal(UE_SMALL_NUMBER, WallRight);
}

// Plan one signed turn from the displayed pose. Keep the side choice stable near
// a half-turn and scale the pull down for smaller corrections.
bool URogueCharacterMoverComponent::NeedsHangReorientation()
{
	auto& State = ForcedHang;
	if (!State.Wall.IsCatch() || !State.bHasFacing) { return false; }
	const auto& Settings = Profile().ForcedHang.Reorientation;
	if (FMath::Abs(State.FacingError) <= FMath::DegreesToRadians(double(Settings.FacingTolerance)))
	{
		return FMath::Abs(State.FacingRate) > FMath::DegreesToRadians(45.);
	}
	auto& Turn = State.Wall.Turn;
	Turn = {};
	Turn.Radians = State.FacingError;
	if (FMath::Abs(Turn.Radians) > FMath::DegreesToRadians(179.5))
	{
		Turn.Radians = State.FacingRate < -0.1 ? -UE_PI : UE_PI;
	}
	Turn.Elapsed = LastPreSimDeltaSeconds;
	Turn.Duration = FMath::Max(0.25f, Settings.EffortDuration);
	const double Scale = FMath::Min(1., FMath::Abs(Turn.Radians) / UE_HALF_PI);
	Turn.PushSpeed = Settings.PushSpeed * Scale;
	Turn.PullDistance = Settings.PullDistance * Scale;
	Turn.StiffnessScale = FMath::Lerp(1., double(Settings.ArmStiffnessScale), Scale);
	const FVector Right = HangRecoveryRight();
	const FVector Normal = State.Wall.GripNormal;
	Turn.StartHalf = State.Wall.GripHalfOffset(FQuat(GetUpDirection(), -Turn.Radians).RotateVector(Right));
	Turn.EndHalf = State.Wall.GripHalfOffset(Right);
	// Separate the two palms during the brief double support even at zero grip spacing.
	const FVector Along = (Right ^ Normal).GetSafeNormal();
	Turn.Beside = (Along | GetUpDirection()) < 0. ? -Along * 7. : Along * 7.;
	const auto& Hands = Profile().Ceiling.HangClimb;
	Turn.Lift = FVector2D(Hands.ReachLift, Hands.FollowLift);
	State.Phase = EForcedHangPhase::Reorienting;
	if (RogueClimbDebug::IsOn(CVarClimbingDebugRide))
	{
		UE_LOG(LogTemp, Log, TEXT("[HangTurn] facing error=%.1f turn=%.1f lead=%d push=%.1f pull=%.1f"),
			FMath::RadiansToDegrees(State.FacingError), FMath::RadiansToDegrees(Turn.Radians), Turn.Lead(), Turn.PushSpeed, Turn.PullDistance);
	}
	return true;
}
