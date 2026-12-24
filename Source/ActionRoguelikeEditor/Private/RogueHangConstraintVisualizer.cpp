#include "RogueHangConstraintVisualizer.h"

#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "Player/Movement/RogueHangConstraintComponent.h"
#include "PrimitiveDrawInterface.h"
#include "PrimitiveDrawingUtils.h"
#include "SceneView.h"

void FRogueHangConstraintVisualizer::DrawVisualization(const UActorComponent* Component, const FSceneView* View,
	FPrimitiveDrawInterface* PDI)
{
	const auto* C = Cast<URogueHangConstraintComponent>(Component);
	const auto* Character = C ? Cast<ACharacter>(C->GetOwner()) : nullptr;
	const auto* Mesh = Character ? Character->GetMesh() : nullptr;
	if (!Mesh || !Mesh->GetSkeletalMeshAsset() || !Mesh->DoesSocketExist(TEXT("pelvis")))
	{
		return;
	}

	// Use the preview character for scale and proportions. A hanging stick figure
	// makes the parent frames visible even when the Blueprint mesh is in its A pose.
	const FVector Down = -Character->GetActorUpVector();
	const FVector Forward = Character->GetActorForwardVector();
	const FVector Right = Character->GetActorRightVector();
	const double Azimuth = FMath::DegreesToRadians(C->PreviewSwingDirection);
	const FVector Aim = Forward * FMath::Cos(Azimuth) + Right * FMath::Sin(Azimuth);
	const FVector Pelvis = Mesh->GetSocketLocation(TEXT("pelvis"));
	const FVector Left = Mesh->GetSocketLocation(TEXT("upperarm_l"));
	const FVector Elbow = Mesh->GetSocketLocation(TEXT("lowerarm_l"));
	const FVector Hand = Mesh->GetSocketLocation(TEXT("hand_l"));
	const FVector Shoulder = (Left + Mesh->GetSocketLocation(TEXT("upperarm_r"))) * 0.5;
	const double Width = FVector::Distance(Left, Shoulder);
	const double Length = FMath::Max(1.0, FVector::Distance(Pelvis, Shoulder) - 7.5);
	const double Span = FVector::Distance(Left, Elbow) + FVector::Distance(Elbow, Hand);
	const FVector Pivot = Pelvis - Down * (Length + 7.5 + Span);

	auto Line = [PDI](FVector A, FVector B, FLinearColor Color, float Thickness = 1.f)
	{
		PDI->DrawLine(A, B, Color, SDPG_Foreground, Thickness, 0.f, true);
	};
	auto Tilt = [](const FVector& Axis, const FVector& Tangent, double Angle)
	{
		return Axis * FMath::Cos(Angle) + Tangent * FMath::Sin(Angle);
	};
	auto Cone = [&](const FRogueHangCone& Limits, FVector Origin, FVector Parent, double Size, float Bend, bool bShow)
	{
		const FQuat Swing = FQuat::FindBetweenNormals(Down, Parent);
		if (bShow)
		{
			FVector LastSoft = Origin, LastHard = Origin;
			constexpr int32 Sides = 64;
			for (int32 I = 0; I <= Sides; ++I)
			{
				const double T = 2.0 * UE_DOUBLE_PI * I / Sides;
				const FVector Tangent = Swing.RotateVector(Forward * FMath::Cos(T) + Right * FMath::Sin(T));
				const double Max = Limits.Angle(FMath::Cos(T));
				const FVector Soft = Origin + Size * Tilt(Parent, Tangent, Max * Limits.SoftLimitStart);
				const FVector Hard = Origin + Size * Tilt(Parent, Tangent, Max);
				if (I > 0)
				{
					Line(LastSoft, Soft, FLinearColor::Yellow);
					Line(LastHard, Hard, FLinearColor::Red, 1.5f);
					if (I % 4 == 0)
					{
						Line(Origin, Soft, FLinearColor::Green);
						Line(Soft, Hard, FLinearColor::Yellow);
					}
				}
				LastSoft = Soft;
				LastHard = Hard;
			}
		}
		const double Sign = Bend < 0.f ? -1.0 : 1.0;
		return Tilt(Parent, Swing.RotateVector(Aim), Bend * Limits.Angle(Sign * (Aim | Forward)));
	};

	const FVector Arms = Tilt(Down, Aim, FMath::DegreesToRadians(C->PreviewSwingAngle));
	const FVector Top = Pivot + Span * Arms;
	const FVector Chest = Top + Down * 7.5;
	const FVector Spine = Cone(C->Limits.Shoulder, Top, Arms, Length, C->PreviewShoulderBend, C->bShowShoulderLimits);
	const FVector Hip = Chest + Spine * Length;
	const FVector Thighs = Cone(C->Limits.Pelvis, Hip, Spine, Length, C->PreviewPelvisBend, C->bShowPelvisLimits);
	const FLinearColor Bone(0.1f, 0.8f, 1.f);
	for (const double Side : { -1.0, 1.0 })
	{
		const FVector Offset = Right * (Side * Width);
		Line(Pivot + Offset, Top + Offset, Bone, 2.f);
		Line(Top + Offset, Top, Bone, 2.f);
		Line(Hip + Offset * 0.45, Hip + Offset * 0.45 + Thighs * Length, Bone, 2.f);
		Line(Hip, Hip + Offset * 0.45, Bone, 2.f);
	}
	Line(Pivot, Top, Bone);
	Line(Top, Chest, Bone, 2.f);
	Line(Chest, Hip, Bone, 2.f);
	if (C->bShowBodyProxies)
	{
		DrawWireSphere(PDI, Chest, FLinearColor::White, C->ChestRadius, 16, SDPG_Foreground);
		DrawWireSphere(PDI, (Chest + Hip) * 0.5, FLinearColor::White, C->AbdomenRadius, 16, SDPG_Foreground);
		DrawWireSphere(PDI, Hip, FLinearColor::White, C->PelvisRadius, 16, SDPG_Foreground);
	}
}
