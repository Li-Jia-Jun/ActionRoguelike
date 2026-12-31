#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"
#include "GiantCrouchSetupCommandlet.generated.h"

/** Recreate missing local Manny clips from the installed Advance Crouch Animation Pack. See Docs/climb/climb-giant-floor.md. */
UCLASS()
class UGiantCrouchSetupCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UGiantCrouchSetupCommandlet();

	virtual int32 Main(const FString& Params) override;
};
