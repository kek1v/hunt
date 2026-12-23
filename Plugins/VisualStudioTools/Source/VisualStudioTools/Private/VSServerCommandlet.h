// Copyright 2022 (c) Microsoft. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"

#include "VSServerCommandlet.generated.h"

UCLASS()
class UVSServerCommandlet
	: public UCommandlet
{
	GENERATED_BODY()

public:
	UVSServerCommandlet();

public:
	virtual int32 Main(const FString& Params) override;

private:
	void ExecuteSubCommandlet(const FString& InServerNamedPipe);
};
