// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "HuntObstacleCourse.generated.h"

class UMaterialInstanceDynamic;
class UMaterialInterface;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

/**
 * Procedural locomotion, parkour, and animation test course actor.
 * Generates color-coded, labeled obstacle zones (stairs, slopes, mantle blocks,
 * high-climb walls, crouch tunnels, sprint-jump gaps, drop-off tower, slalom track,
 * and rough forest-style logs/boulders) for testing 1P/3P GASP Motion Matching and traversal.
 */
UCLASS()
class HUNT_API AHuntObstacleCourse : public AActor
{
	GENERATED_BODY()

public:
	AHuntObstacleCourse();

	virtual void OnConstruction(const FTransform& InTransform) override;
	virtual void PostInitializeComponents() override;

	/** Rebuilds all procedural obstacle geometry and 3D zone signage deterministically. */
	UFUNCTION(BlueprintCallable, Category = "Hunt|ObstacleCourse")
	void RebuildCourse();

	/** Returns number of solid obstacle mesh components currently generated. */
	UFUNCTION(BlueprintPure, Category = "Hunt|ObstacleCourse")
	int32 GetBuiltObstacleCount() const { return SolidObstacleCount; }

	/** Returns world-space approach point facing the front wall of Mantle block index [0..3] (80/100/120/145 cm). */
	UFUNCTION(BlueprintPure, Category = "Hunt|ObstacleCourse")
	FTransform GetMantleApproachTransform(int32 InBlockIndex) const;

	/** Returns world-space approach point facing the front wall of HighClimb wall index [0..2] (170/205/240 cm). */
	UFUNCTION(BlueprintPure, Category = "Hunt|ObstacleCourse")
	FTransform GetHighClimbApproachTransform(int32 InWallIndex) const;

	/** Returns world-space entry point aligned with the straight 135 cm crouch-sprint tunnel. */
	UFUNCTION(BlueprintPure, Category = "Hunt|ObstacleCourse")
	FTransform GetCrouchTunnelApproachTransform() const;

protected:
	/** Base material with a Vector Parameter named "Tint" (defaults to M_RangePaint). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|ObstacleCourse")
	TObjectPtr<UMaterialInterface> PaintMaterial;

	/** Optional toggle to include outer perimeter walls around the 120 x 120 m arena. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|ObstacleCourse")
	bool bIncludePerimeterWalls = true;

	/** Optional toggle to display floating 3D zone and height labels above obstacles. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hunt|ObstacleCourse")
	bool bShowZoneLabels = true;

private:
	void ClearBuiltComponents();
	UMaterialInstanceDynamic* GetOrCreateTintMaterial(const FName& InKey, const FLinearColor& InColor);
	UStaticMeshComponent* AddBox(
		const FVector& InCenter,
		const FVector& InSizeCm,
		const FRotator& InRotation,
		const FName& InColorKey,
		const FLinearColor& InColor,
		bool bInSolid = true);
	UStaticMeshComponent* AddCylinder(
		const FVector& InCenter,
		float InRadiusCm,
		float InLengthCm,
		const FRotator& InRotation,
		const FName& InColorKey,
		const FLinearColor& InColor,
		bool bInSolid = true);
	void AddLabel(const FVector& InLocation, const FRotator& InRotation, const FString& InText, float InWorldSize = 26.0f);

	void BuildPerimeterAndMarkers();
	void BuildMantleZone();
	void BuildHighClimbZone();
	void BuildDropTowerZone();
	void BuildStairsAndStepsZone();
	void BuildSlopesZone();
	void BuildCrouchTunnelsZone();
	void BuildJumpGapsZone();
	void BuildRoughTerrainZone();

	UPROPERTY(VisibleAnywhere, Category = "Hunt|ObstacleCourse")
	TObjectPtr<UStaticMeshComponent> ArenaFloor;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY()
	TObjectPtr<UStaticMesh> CylinderMesh;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> BuiltComponents;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> TintMaterials;

	int32 SolidObstacleCount = 0;
};
