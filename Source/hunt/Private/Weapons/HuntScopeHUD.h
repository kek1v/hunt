#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "HuntScopeHUD.generated.h"

UCLASS()
class AHuntScopeHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

private:
	void BuildMask(const FVector2D& Center, double Radius);
	TArray<FCanvasUVTri> Mask;
	FVector2D LastCenter = FVector2D::ZeroVector;
};
