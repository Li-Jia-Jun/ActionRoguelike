// Fill out your copyright notice in the Description page of Project Settings.


#include "AI/Giant/RogueGiantCharacter.h"
#include "AI/Giant/RogueGiantAIController.h"
#include "AI/Giant/RogueClimbSurfaceComponent.h"
#include "AI/Giant/RogueClimbFloorComponent.h"
#include "Player/Movement/RogueCharacterMoverComponent.h"
#include "RogueGameTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/CharacterMovementComponent.h"


ARogueGiantCharacter::ARogueGiantCharacter()
{
	PrimaryActorTick.bCanEverTick = false;

	// The mesh and all dynamically created floor tiles share this owner.
	Tags.AddUnique(URogueCharacterMoverComponent::CrouchSurfaceTag);

	AIControllerClass = ARogueGiantAIController::StaticClass();
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;

	// The movement component turns the giant toward its travel direction; the controller's rotation must not.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	ApplyClimbCollisionRules();

	ClimbSurface = CreateDefaultSubobject<URogueClimbSurfaceComponent>(TEXT("ClimbSurface"));
	ClimbFloor = CreateDefaultSubobject<URogueClimbFloorComponent>(TEXT("ClimbFloor"));

	USkeletalMeshComponent* MeshComp = GetMesh();
	// Mannequin-skeleton meshes face +Y; the actor's forward is +X.
	MeshComp->SetRelativeRotation(FRotator(0.0f, -90.0f, 0.0f));
	// Never skip or interpolate an animation frame, and refresh bones even when off-screen:
	// the climb surface is skinned from this pose every frame, or a climber on it jitters/freezes.
	// (ACharacter defaults to AlwaysTickPose, which stops refreshing bones when the mesh isn't rendered.)
	MeshComp->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	MeshComp->bEnableUpdateRateOptimizations = false;

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->bOrientRotationToMovement = true;
	MoveComp->bUseControllerDesiredRotation = false;
	// Without this the movement component won't rotate the character while root motion plays,
	// and the giant could only walk in a straight line.
	MoveComp->bAllowPhysicsRotationDuringAnimRootMotion = true;

	// Out-of-the-box back and forth: 40 m ahead of where it's placed, then back.
	PatrolPoints = { FVector(4000.0f, 0.0f, 0.0f), FVector::ZeroVector };

	ApplyGiantScale(/*bFromConstructor*/ true);
}


void ARogueGiantCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);

	// Editor preview: see the scaled giant and its capsule while placing and tuning it.
	ApplyGiantScale();
}


void ARogueGiantCharacter::PostInitializeComponents()
{
	// Before Super: ACharacter caches the mesh's relative offset in PostInitializeComponents
	// (used for mesh smoothing), so the scaled offset must already be in place.
	ApplyGiantScale();

	Super::PostInitializeComponents();
}


void ARogueGiantCharacter::BeginPlay()
{
	Super::BeginPlay();

	// Again here: a collision preset picked in the Blueprint (or on the placed giant) would override the constructor's.
	ApplyClimbCollisionRules();

	// A wide turn can put the capsule under a jump platform on the return leg.
	// Ignore only these sweeps so the platforms still support the player.
	for (AActor* Platform : TestPlatformsToIgnore)
	{
		if (IsValid(Platform))
		{
			GetCapsuleComponent()->IgnoreActorWhenMoving(Platform, true);
		}
	}

	// The edit-widget points are local to the actor, so they'd travel with the giant. Freeze them in world space.
	const FTransform StartTransform = GetActorTransform();
	PatrolPointsWorld.Reset(PatrolPoints.Num());
	for (const FVector& LocalPoint : PatrolPoints)
	{
		PatrolPointsWorld.Add(StartTransform.TransformPosition(LocalPoint));
	}
}


void ARogueGiantCharacter::ApplyClimbCollisionRules()
{
	// A climber lives INSIDE both of these: the capsule (radius ~7 m at scale 15) and the physics asset's
	// bodies, which float off the skin. A query that starts inside a blocking body hits at distance zero:
	//  - Camera: the player's boom probe would collapse the camera onto the player.
	//  - Climb: the climb probes would grab the pill instead of the skin (ClimbSurface is the surface).
	// The capsule still blocks WorldStatic: that is how it stands on floors (its response to the floor's
	// object type), which is why climbing has its own channel rather than reusing WorldStatic.
	UCapsuleComponent* Capsule = GetCapsuleComponent();
	// It only stands the giant on the ground; it must not block or push the player either.
	Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Capsule->SetCollisionResponseToChannel(CLIMB_CHANNEL, ECR_Ignore);

	// The physics asset keeps answering every other channel (weapon and projectile hits). Pawn is left to the Blueprint's
	// preset: blocking it keeps walkers out of the body. Climbers ignore the whole giant while climbing
	// (URogueCharacterMoverComponent::UpdateClimbCreatureIgnore), and stand on its floor tiles (ClimbFloor), not on these.
	USkeletalMeshComponent* MeshComp = GetMesh();
	MeshComp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	MeshComp->SetCollisionResponseToChannel(CLIMB_CHANNEL, ECR_Ignore);
}


float ARogueGiantCharacter::GetAnimRate() const
{
	if (AnimRateOverride > 0.0f)
	{
		return AnimRateOverride;
	}

	// Constant Froude number (v^2 / gL): stride grows with size L, speed with sqrt(L),
	// so step frequency, i.e. playback rate, goes as 1/sqrt(L).
	return 1.0f / FMath::Sqrt(FMath::Max(GiantScale, 0.1f));
}


void ARogueGiantCharacter::ApplyGiantScale(bool bFromConstructor)
{
	const float Scale = FMath::Max(GiantScale, 0.1f);
	const float AnimRate = GetAnimRate();

	const float HalfHeight = BaseCapsuleHalfHeight * Scale;
	// A capsule's radius can't exceed its half height.
	const float Radius = FMath::Min(BaseCapsuleRadius * Scale, HalfHeight);
	if (bFromConstructor)
	{
		// SetCapsuleSize builds a body setup (NewObject), which isn't allowed inside a constructor.
		GetCapsuleComponent()->InitCapsuleSize(Radius, HalfHeight);
	}
	else
	{
		GetCapsuleComponent()->SetCapsuleSize(Radius, HalfHeight, /*bUpdateOverlaps*/ false);
	}

	USkeletalMeshComponent* MeshComp = GetMesh();
	MeshComp->SetRelativeScale3D(FVector(Scale));
	// The mesh origin is at its feet; put the feet on the capsule bottom.
	MeshComp->SetRelativeLocation(FVector(0.0f, 0.0f, -HalfHeight));
	// Slows the whole AnimBP, and with it the root motion, since root motion is extracted from animation time.
	MeshComp->GlobalAnimRateScale = AnimRate;

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	MoveComp->MaxStepHeight = BaseMaxStepHeight * Scale;
	MoveComp->RotationRate = FRotator(0.0f, TurnRateDegrees, 0.0f);
	if (!bUseRootMotion)
	{
		// Fallback: match the in-place clip's stride by hand. Root motion ignores MaxWalkSpeed.
		MoveComp->MaxWalkSpeed = InPlaceWalkSpeed * Scale * AnimRate;
	}
}
