// Copyright 2022 (c) Microsoft. All rights reserved.

#pragma once

#include "CoreMinimal.h"
#include "Commandlets/Commandlet.h"

#include "VSTestAdapterCommandlet.generated.h"

UCLASS()
class UVSTestAdapterCommandlet
	: public UCommandlet
{
	GENERATED_BODY()

public:
	UVSTestAdapterCommandlet();

public:
	virtual int32 Main(const FString& Params) override;

private:
	void PrintHelp() const;
};
