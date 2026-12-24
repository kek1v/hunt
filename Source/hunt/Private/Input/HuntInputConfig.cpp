// Copyright Epic Games, Inc. All Rights Reserved.

#include "Input/HuntInputConfig.h"
#include "InputAction.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"

EDataValidationResult UHuntInputConfig::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult SuperResult = Super::IsDataValid(Context);
	bool bHasError = (SuperResult == EDataValidationResult::Invalid);

	if (!MoveAction)
	{
		Context.AddError(FText::FromString(TEXT("MoveAction is required in UHuntInputConfig.")));
		bHasError = true;
	}

	if (!LookAction)
	{
		Context.AddError(FText::FromString(TEXT("LookAction is required in UHuntInputConfig.")));
		bHasError = true;
	}

	if (!JumpAction)
	{
		Context.AddWarning(FText::FromString(TEXT("JumpAction is not assigned in UHuntInputConfig.")));
	}

	if (!SprintAction)
	{
		Context.AddWarning(FText::FromString(TEXT("SprintAction is not assigned in UHuntInputConfig.")));
	}

	if (!CrouchAction)
	{
		Context.AddWarning(FText::FromString(TEXT("CrouchAction is not assigned in UHuntInputConfig.")));
	}

	if (!QuietWalkAction)
	{
		Context.AddWarning(FText::FromString(TEXT("QuietWalkAction is not assigned in UHuntInputConfig.")));
	}

	if (!InteractAction)
	{
		Context.AddWarning(FText::FromString(TEXT("InteractAction is not assigned in UHuntInputConfig.")));
	}

	if (!ToggleCameraViewAction)
	{
		Context.AddWarning(FText::FromString(TEXT("ToggleCameraViewAction is not assigned in UHuntInputConfig.")));
	}

	return bHasError ? EDataValidationResult::Invalid : EDataValidationResult::Valid;
}
#endif
