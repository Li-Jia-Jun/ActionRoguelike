#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RogueHangConstraintComponent.generated.h"

/** Angular range of a child segment around its parent. The positive pitch direction is character forward. */
USTRUCT(BlueprintType)
struct ACTIONROGUELIKE_API FRogueHangCone
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Limits", meta=(ForceUnits="deg", ClampMin="1", ClampMax="120"))
	float ForwardLimit = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Limits", meta=(ForceUnits="deg", ClampMin="1", ClampMax="120"))
	float BackwardLimit = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Limits", meta=(ForceUnits="deg", ClampMin="1", ClampMax="120"))
	float LateralLimit = 30.f;

	// Fraction of the available range where resistance begins. One disables the soft region.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Limits", meta=(ClampMin="0", ClampMax="1"))
	float SoftLimitStart = 0.8f;

	// Radius of the pitch/roll ellipse along a unit tangent, in radians.
	double Angle(double ForwardCosine) const
	{
		const double Pitch = FMath::Max(1.f, ForwardCosine >= 0.0 ? ForwardLimit : BackwardLimit);
		const double Roll = FMath::Max(1.f, LateralLimit);
		const double X2 = FMath::Min(1.0, FMath::Square(ForwardCosine));
		return FMath::DegreesToRadians(1.0 / FMath::Sqrt(X2 / (Pitch * Pitch) + (1.0 - X2) / (Roll * Roll)));
	}
};

USTRUCT(BlueprintType)
struct FRogueHangLimits
{
	GENERATED_BODY()

	FRogueHangLimits()
	{
		Pelvis.ForwardLimit = 65.f;
		Pelvis.BackwardLimit = 15.f;
		Pelvis.LateralLimit = 25.f;
	}

	// Torso relative to the line from the supporting wrists to the shoulders.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Limits")
	FRogueHangCone Shoulder;

	// Shared thigh swing relative to the torso. The clip retains its knee bend.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Limits")
	FRogueHangCone Pelvis;
};

/** Character geometry. Mover copies it into the rig drive. This component never ticks or collides. */
UCLASS(ClassGroup=(Climbing), meta=(BlueprintSpawnableComponent, DisplayName="Hang Constraints"))
class ACTIONROGUELIKE_API URogueHangConstraintComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Hang Constraints", meta=(ShowOnlyInnerProperties))
	FRogueHangLimits Limits;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body Proxies", meta=(ForceUnits="cm", ClampMin="0"))
	float ChestRadius = 16.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body Proxies", meta=(ForceUnits="cm", ClampMin="0"))
	float AbdomenRadius = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Body Proxies", meta=(ForceUnits="cm", ClampMin="0"))
	float PelvisRadius = 14.f;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category="Visualization")
	bool bShowShoulderLimits = true;

	UPROPERTY(EditAnywhere, Category="Visualization")
	bool bShowPelvisLimits = true;

	UPROPERTY(EditAnywhere, Category="Visualization")
	bool bShowBodyProxies = true;

	// Zero is forward, 90 is right and 180 is backward.
	UPROPERTY(EditAnywhere, Category="Visualization", meta=(ForceUnits="deg", ClampMin="-180", ClampMax="180"))
	float PreviewSwingDirection = 0.f;

	// Tilt the wrist-to-shoulder line in the selected direction.
	UPROPERTY(EditAnywhere, Category="Visualization", meta=(ForceUnits="deg", ClampMin="-90", ClampMax="90"))
	float PreviewSwingAngle = 0.f;

	// Signed fraction of each cone. Zero is straight, one shows its hard limit.
	UPROPERTY(EditAnywhere, Category="Visualization", meta=(ClampMin="-1", ClampMax="1"))
	float PreviewShoulderBend = 0.f;

	UPROPERTY(EditAnywhere, Category="Visualization", meta=(ClampMin="-1", ClampMax="1"))
	float PreviewPelvisBend = 0.f;
#endif
};
