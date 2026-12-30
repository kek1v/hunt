#include "Weapons/HuntRangeTarget.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/Material.h"
#include "Sound/SoundBase.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "Weapons/HuntBallistics.h"

AHuntRangeTarget::AHuntRangeTarget()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("TargetRoot")));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Disc(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Paint(TEXT("/Game/Maps/Range/M_RangePaint.M_RangePaint"));
	static ConstructorHelpers::FObjectFinder<USoundBase> Sound(TEXT("/Game/WeaponsAndGear/Winchester70/Audio/S_W70_Steel.S_W70_Steel"));
	RingSound = Sound.Object;
	for (int32 I = 0; I < 10; ++I)
	{
		UStaticMeshComponent* Ring = CreateDefaultSubobject<UStaticMeshComponent>(*FString::Printf(TEXT("Band%d"), I));
		Ring->SetupAttachment(RootComponent);
		Ring->SetStaticMesh(Disc.Object);
		Ring->SetMaterial(0, Paint.Object);
		const float Diameter = (1.f - I * .1f) * RadiusCm * .02f;
		Ring->SetRelativeTransform(FTransform(FRotator(90, 0, 0), FVector(I ? -I * .45 : 2., 0, 0),
			FVector(Diameter, Diameter, I ? .003 : .04)));
		Ring->SetCollisionEnabled(I ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);
		Ring->SetGenerateOverlapEvents(false);
		Ring->SetCastShadow(!I);
		if (!I)
		{
			Plate = Ring;
		}
	}
}

void AHuntRangeTarget::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	for (USceneComponent* Child : RootComponent->GetAttachChildren())
	{
		UStaticMeshComponent* Ring = Cast<UStaticMeshComponent>(Child);
		if (!Ring || !Ring->GetName().StartsWith(TEXT("Band"))) continue;
		const int32 I = FCString::Atoi(*Ring->GetName().Right(1));
		const FLinearColor Color = I >= 8 ? (I == 9 ? FLinearColor(1,.48f,.04f) : FLinearColor(.88f,.05f,.01f))
			: I % 2 ? FLinearColor(.86f,.86f,.75f) : FLinearColor(.012f,.023f,.034f);
		Ring->SetVectorParameterValueOnMaterials(TEXT("Tint"), FVector(Color.R, Color.G, Color.B));
	}
}

void AHuntRangeTarget::RegisterImpact(FHuntShotResult& Result, const FVector& Listener)
{
	const FVector Local = GetActorTransform().InverseTransformPosition(Result.Flight.PositionCm);
	Result.OffsetCm = FVector2D(Local.Y, Local.Z);
	Result.Score = FMath::Clamp(10 - FMath::FloorToInt(Result.OffsetCm.Size() * 10 / RadiusCm), 1, 10);
	constexpr int32 MaxMarks = 24;
	if (Marks.Num() < MaxMarks)
	{
		auto* Mark = NewObject<UStaticMeshComponent>(this);
		Mark->SetupAttachment(RootComponent);
		Mark->SetStaticMesh(Plate->GetStaticMesh());
		Mark->SetMaterial(0, Plate->GetMaterial(0)->GetMaterial());
		Mark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mark->SetCastShadow(false);
		Mark->RegisterComponent();
		Mark->SetVectorParameterValueOnMaterials(TEXT("Tint"), FVector(.01, .95, .78));
		Marks.Add(Mark);
	}
	Marks[NextMark]->SetRelativeTransform(FTransform(FRotator(90, 0, 0), FVector(-5,Local.Y,Local.Z), FVector(.072,.072,.002)));
	NextMark = (NextMark + 1) % MaxMarks;

	// A distant plate is heard after the bullet arrives and the ring travels back.
	const float DistanceM = FVector::Distance(Listener, Result.Flight.PositionCm) * .01f;
	FTimerHandle Handle;
	GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, DistanceM]()
	{
		UGameplayStatics::PlaySoundAtLocation(this, RingSound, GetActorLocation(),
			.57f / (1.f + DistanceM / 150.f), FMath::FRandRange(.97f, 1.03f));
	}), FMath::Max(.01f, DistanceM / 343.f), false);
}
