#include "RogueCharacterMoverComponent.h"

#include "Animation/AnimSequence.h"
#include "MoverDataModelTypes.h"

UAnimSequence* FClimbDirectionClips::Get(int32 Direction) const
{
	switch (Direction)
	{
	case 0: return Up;
	case 1: return UpRight;
	case 2: return Right;
	case 3: return DownRight;
	case 4: return Down;
	case 5: return DownLeft;
	case 6: return Left;
	case 7: return UpLeft;
	default: return nullptr;
	}
}

namespace RogueBracedClimb
{
	// Interpret notify timestamps as interval starts. Explicit-time evaluation can skip
	// a marker or pause exactly on one, so no gameplay decision depends on it firing.
	struct FPhases
	{
		enum { BigReach, BigPull, SmallReach, SmallPull, Count };
		float Start[Count] = { -1.f, -1.f, -1.f, -1.f };
		float Length = 0.f;

		bool Read(const UAnimSequence* Clip)
		{
			if (!Clip || Clip->GetPlayLength() <= KINDA_SMALL_NUMBER)
			{
				return false;
			}
			static const FName Names[] = { TEXT("BigReach"), TEXT("BigPull"), TEXT("SmallReach"), TEXT("SmallPull") };
			Length = Clip->GetPlayLength();
			for (const FAnimNotifyEvent& Marker : Clip->Notifies)
			{
				for (int32 Index = 0; Index < Count; ++Index)
				{
					if (Marker.NotifyName == Names[Index])
					{
						if (Start[Index] >= 0.f)
						{
							return false;
						}
						Start[Index] = Marker.GetTime();
					}
				}
			}
			// One trip round the four boundaries must take exactly one lap.
			int32 Wraps = 0;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float Time = Start[Index];
				const float Next = Start[(Index + 1) % Count];
				if (Time < 0.f || Time >= Length || Time == Next)
				{
					return false;
				}
				Wraps += Next < Time;
			}
			return Wraps == 1;
		}

		int32 At(float Time) const
		{
			for (int32 Index = 0; Index < Count; ++Index)
			{
				const float A = Start[Index];
				const float B = Start[(Index + 1) % Count];
				if (A < B ? Time >= A && Time < B : Time >= A || Time < B)
				{
					return Index;
				}
			}
			return INDEX_NONE;
		}

		float Span(float A, float B) const { return B >= A ? B - A : B + Length - A; }
		static bool Pull(int32 Phase) { return Phase == BigPull || Phase == SmallPull; }
	};

	float Curve(const UAnimSequence& Clip, FName Name, float Time)
	{
		return Clip.EvaluateCurveData(Name, FAnimExtractContext(static_cast<double>(Time)));
	}

	// Difference each distance curve only against itself, even across a loop seam.
	float Advance(const UAnimSequence& Clip, FName Distance, float& Time, float Seconds)
	{
		const float Duration = Clip.GetPlayLength();
		if (Duration <= KINDA_SMALL_NUMBER || Seconds <= 0.f)
		{
			return 0.f;
		}
		const float Before = Time;
		const float End = Time + Seconds;
		const int32 Laps = FMath::FloorToInt(End / Duration);
		Time = FMath::Max(0.f, End - Laps * Duration);
		float Delta = Curve(Clip, Distance, Time) - Curve(Clip, Distance, Before);
		if (Laps > 0)
		{
			Delta += Laps * (Curve(Clip, Distance, Duration) - Curve(Clip, Distance, 0.f));
		}
		return FMath::Max(0.f, Delta);
	}
}

FClimbBracedPlayback URogueCharacterMoverComponent::GetClimbPlayback() const
{
	// A valid pose for every evaluator before the first move and on state entry.
	FClimbBracedPlayback Pose = BracedPlayback;
	if (!Pose.ToClip)
	{
		Pose.ToClip = Profile().BracedClimbing.ClimbIdleClip;
	}
	if (!Pose.FromClip)
	{
		Pose.FromClip = Pose.ToClip;
		Pose.FromTime = Pose.ToTime;
	}
	return Pose;
}

FVector2D URogueCharacterMoverComponent::GetClimbMoveIntent() const
{
	return IsClimbing() && bCanMoveOnWall && !bClimbMoveBlocked && !IsClimbEntryActive()
		&& !IsClimbWaitingForTurn() && !IsHangControllingMove() ? BracedIntent : FVector2D::ZeroVector;
}

float URogueCharacterMoverComponent::GetClimbMoveSpeedFraction() const
{
	return GetClimbMoveIntent().Size();
}

bool URogueCharacterMoverComponent::IsBracedPull() const
{
	RogueBracedClimb::FPhases Phases;
	return !GetClimbMoveIntent().IsNearlyZero() && Phases.Read(BracedPlayback.ToClip)
		&& Phases.Pull(Phases.At(BracedPlayback.ToTime));
}

void URogueCharacterMoverComponent::RefreshBracedClimb(const FMoverInputCmdContext& InputCmd, float Dt)
{
	using namespace RogueBracedClimb;
	const auto& Settings = Profile().BracedClimbing;
	const auto* Inputs = InputCmd.InputCollection.FindDataByType<FCharacterDefaultInputs>();
	const FVector Stick = Inputs ? Inputs->GetMoveInput() : FVector::ZeroVector;
	const FVector2D Intent = FVector2D(Stick.X, Stick.Y).GetClampedToMaxSize(1.);
	UAnimSequence* Clip = ClimbStrideCheckClip.Get();
	bHasBracedTravel = false;
	BracedTargetBlendStep = 0.f;
	BracedTravelVelocity = FVector2D::ZeroVector;
	if (!IsClimbing() || IsHangControllingMove() || IsClimbWaitingForTurn() || IsClimbEntryActive())
	{
		BracedIntent = FVector2D::ZeroVector;
		bBracedRestartPending = false;
		ClimbStrideCheckClip.Reset();
		return;
	}
	if (!bClimbStrideCheckValid || bClimbMoveBlocked || !bCanMoveOnWall || !Clip
		|| Intent.Size() <= Profile().FootIK.FootPlantIdleInputDeadzone)
	{
		// Cancel the previous stride velocity now. Free-move braking would slide
		// the capsule after the playhead stopped, especially on fast reaches.
		bHasBracedTravel = !BracedIntent.IsNearlyZero() || bClimbMoveBlocked || (!Clip && bClimbStrideCheckValid);
		// Freeze the outgoing pose for the AnimBP's fade to idle only.
		bBracedRestartPending = false;
		BracedIntent = FVector2D::ZeroVector;
		return;
	}

	auto& Pose = BracedPlayback;
	if (bClimbStrideStartsClip)
	{
		// At full idle the state machine owns the entire transition. A quick
		// re-press only needs to blend out the part of the old pose still visible.
		const bool bFromIdle = BracedIntent.IsNearlyZero();
		float Visible = 1.f;
		if (bFromIdle)
		{
			static const FName MoveWeight(TEXT("ClimbMoveWeight"));
			GetStanceCurveValue(MoveWeight, Visible);
			Visible = FMath::Clamp(Visible, 0.f, 1.f);
		}
		if (!Pose.ToClip)
		{
			Visible = 0.f;
		}

		const bool bInertial = Settings.DirectionBlendMode == EClimbDirectionBlendMode::Inertialization;
		if (bInertial)
		{
			// The graph remembers the outgoing pose. Switch the evaluator and
			// capsule to the new clip now, even if a previous blend is unfinished.
			Pose.FromClip = nullptr;
			Pose.InertializationTime = Visible * Settings.InertializationTime;
			if (Visible > KINDA_SMALL_NUMBER)
			{
				Pose.bAlternatePose = !Pose.bAlternatePose;
			}
			BracedBlendDuration = Visible * Settings.InertialIKBlendTime;
		}
		else
		{
			// The false branch is the original two-way blend. On a quick re-press
			// retain the more visible of the two sources but freeze its travel.
			Pose.bAlternatePose = false;
			Pose.InertializationTime = 0.f;
			if (!bFromIdle || !Pose.FromClip || Pose.Alpha >= 0.5f)
			{
				Pose.FromClip = Pose.ToClip;
				Pose.FromTime = Pose.ToTime;
			}
			BracedBlendDuration = Visible * Settings.DirectionBlendTime;
		}
		BracedFromHeading = BracedIntent.GetSafeNormal();
		Pose.ToClip = Clip;
		Pose.ToTime = ClimbStridePrevPhaseTime; // exactly the entry pose that passed the stride probe
		BracedBlendElapsed = 0.f;
		BracedIKAlpha = BracedBlendDuration > KINDA_SMALL_NUMBER ? 0.f : 1.f;
	}
	// A re-press during a committed pull never passes through idle. Remember
	// the release until we reach the boundary and can start the new stroke.
	bBracedRestartPending = bClimbStrikeCommitting || (bBracedRestartPending && !bClimbStrideStartsClip);
	BracedIntent = Intent;
	BracedBlendElapsed += Dt;
	if (BracedIKAlpha < 1.f)
	{
		const float Previous = BracedIKAlpha;
		BracedIKAlpha = FMath::SmoothStep(0.f, BracedBlendDuration, BracedBlendElapsed);
		// The IK follow starts from its last output, which already includes Previous.
		// Spend only this tick's share of the remaining distance to finish with the IK fade.
		BracedTargetBlendStep = (BracedIKAlpha - Previous) / (1.f - Previous);
	}
	Pose.Alpha = Pose.FromClip ? BracedIKAlpha : 1.f;

	// Stop a buffered turn or a release exactly on the first frame of the next
	// reach. Discard the sub-frame overshoot instead of taking a step into it.
	float Seconds = Dt * FMath::Max(0.01f, Settings.ClimbPlayRate) * Intent.Size();
	FPhases Phases;
	float StopAt = -1.f;
	if ((bBracedRestartPending || ClimbPendingDirection != INDEX_NONE) && Phases.Read(Clip))
	{
		const int32 Phase = Phases.At(Pose.ToTime);
		if (Phases.Pull(Phase))
		{
			const float Next = Phases.Start[(Phase + 1) % FPhases::Count];
			const float Remaining = Phases.Span(Pose.ToTime, Next);
			if (Seconds >= Remaining)
			{
				StopAt = Next;
				Seconds = Remaining;
			}
		}
	}

	const FName Distance = Settings.ClimbDistanceCurveName;
	const float AdvanceCm = Advance(*Clip, Distance, Pose.ToTime, Seconds);
	if (StopAt >= 0.f)
	{
		Pose.ToTime = StopAt;
	}
	FVector2D Travel = Intent.GetSafeNormal() * AdvanceCm;
	if (Pose.FromClip && Pose.Alpha < 1.f)
	{
		// A stopped source is visual only. The new stride travels exactly as on a fresh press.
		if (!BracedFromHeading.IsNearlyZero())
		{
			const float FromCm = Advance(*Pose.FromClip, Distance, Pose.FromTime, Seconds);
			Travel = FMath::Lerp(BracedFromHeading * FromCm, Travel, Pose.Alpha);
		}
	}
	else
	{
		Pose.FromClip = nullptr;
	}
	bHasBracedTravel = Clip->HasCurveData(Distance, false);
	if (Dt > KINDA_SMALL_NUMBER)
	{
		BracedTravelVelocity = Travel / Dt;
	}
}
