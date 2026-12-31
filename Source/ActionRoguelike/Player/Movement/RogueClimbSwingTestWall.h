#pragma once

#include "CoreMinimal.h"
#include "Engine/StaticMeshActor.h"
#include "RogueClimbSwingTestWall.generated.h"

UENUM()
enum class ERogueSwingTestMove : uint8
{
	Side UMETA(DisplayName = "1 Side"),
	Away UMETA(DisplayName = "2 Away"),
	Cruise UMETA(DisplayName = "3 Cruise"),
	Yaw UMETA(DisplayName = "4 Yaw"),
	Roll UMETA(DisplayName = "5 Roll"),
	Up UMETA(DisplayName = "6 Up"),
	Down UMETA(DisplayName = "7 Down"),
	CeilingTurn UMETA(DisplayName = "8 Wall to ceiling"),
	GroundTurn UMETA(DisplayName = "9 Wall to floor"),
	Invert UMETA(DisplayName = "I Invert"),
	Orbit UMETA(DisplayName = "O Orbit and reorient"),
	BackLanding UMETA(DisplayName = "B Back landing"),
	Count UMETA(Hidden)
};

/** A manually triggered, repeatable ride for the fourth station in TestClimbAngles. */
UCLASS()
class ACTIONROGUELIKE_API ARogueClimbSwingTestWall : public AStaticMeshActor
{
	GENERATED_BODY()

public:
	ARogueClimbSwingTestWall();
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostLoad() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	int32 GetActiveCase() const { return ActiveCase; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Swing Test")
	TObjectPtr<UStaticMeshComponent> CurvedEntry;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Swing Test")
	TObjectPtr<UStaticMeshComponent> Ceiling;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Swing Test")
	TObjectPtr<UStaticMeshComponent> CornerBlock;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Swing Test")
	TObjectPtr<UStaticMeshComponent> HangingLedge;

	// Playback rates preserve the path, including the original acceleration and braking profiles.
	// 1x travels 12 m sideways with a 600 cm/s peak.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "1 Side Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float SideSpeedScale = 1.f;

	// 1x travels 12 m away with a 600 cm/s peak.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "2 Away Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float AwaySpeedScale = 1.f;

	// 1x travels 36 m with a 900 cm/s peak.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "3 Cruise Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float CruiseSpeedScale = 1.f;

	// 1x yaws 90 degrees in 1.1 seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "4 Yaw Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float YawSpeedScale = 1.f;

	// 1x rolls 45 degrees in 0.7 seconds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "5 Roll Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float RollSpeedScale = 1.f;

	// 1x rises 12 m with a 900 cm/s peak.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "6 Up Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float UpSpeedScale = 1.f;

	// Start 12 m above the origin, then descend with a 900 cm/s peak at 1x.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "7 Down Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float DownSpeedScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "8 Ceiling Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float CeilingSpeedScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "9 Ground Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float GroundSpeedScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "I Invert Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float InvertSpeedScale = 1.f;

	// Two horizontal loops twist the freely swinging body. Use 1x for a back-to-wall recovery.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "O Orbit Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float OrbitSpeedScale = 1.f;

	// Sweep the floor under the climber. The torso pose decides which get-up plays.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Speed", meta = (DisplayName = "B Back Landing Speed Scale", ClampMin = "0.01", UIMax = "3"))
	float BackLandingSpeedScale = 1.f;

	// Seconds to hold at the top after teleporting. Independent of the descent speed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Swing Test|Timing", meta = (DisplayName = "7 Down Start Delay", ForceUnits = "s", ClampMin = "0"))
	float DownStartDelay = 1.f;

	// Analytic peaks at the actor origin. A grip farther from a rotation pivot travels faster.
	UPROPERTY(VisibleAnywhere, Transient, Category = "Swing Test", meta = (DisplayName = "Peak Speed and Acceleration"))
	FString PeakMotion[(uint8)ERogueSwingTestMove::Count];

	// Measured world velocity at the wall origin in cm/s. Teleports are excluded.
	UPROPERTY(VisibleInstanceOnly, Transient, BlueprintReadOnly, Category = "Swing Test|Live Motion", meta = (ForceUnits = "cm/s"))
	FVector MotionVelocity = FVector::ZeroVector;

	// Measured world acceleration at the wall origin in cm/s².
	UPROPERTY(VisibleInstanceOnly, Transient, BlueprintReadOnly, Category = "Swing Test|Live Motion", meta = (ForceUnits = "cm/s^2"))
	FVector MotionAcceleration = FVector::ZeroVector;

private:
	void RefreshMotionPeaks();
	double SpeedScale(int32 Number) const;
	// Local rigid motion from the starting pose, in centimeters and seconds.
	FTransform MotionAt(double Time, double& OutDuration) const;
	void TeleportStation(const FTransform& Pose);

	FTransform Origin = FTransform::Identity;
	FVector HalfSize = FVector::ZeroVector;
	double Elapsed = 0.0;
	double DelayRemaining = 0.0;
	double PreviousDt = 0.0;
	int32 ActiveCase = 0;
	bool bAtDestination = false;
};
