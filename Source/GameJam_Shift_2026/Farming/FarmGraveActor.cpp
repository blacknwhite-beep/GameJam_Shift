// Copyright GameJam Shift 2026. All Rights Reserved.

#include "FarmGraveActor.h"
#include "DeadCivilianBody.h"
#include "GameJam_Shift_2026.h"
#include "Components/SceneComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"

AFarmGraveActor::AFarmGraveActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	// Covers the 260 x 150 cm grave opening (and extends down into the 6ft pit + slightly above grass)
	GraveInteractBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("GraveInteractBounds"));
	GraveInteractBounds->SetupAttachment(RootScene);
	GraveInteractBounds->SetBoxExtent(FVector(140.0f, 85.0f, 120.0f));
	GraveInteractBounds->SetRelativeLocation(FVector(0.0f, 0.0f, -60.0f));
	GraveInteractBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	GraveInteractBounds->SetCollisionObjectType(ECC_WorldDynamic);
	GraveInteractBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	GraveInteractBounds->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	GraveInteractBounds->SetCanEverAffectNavigation(false);

	// Safety grate at Z=-32 cm: blocks pawns only, so the player can step over the rim and
	// walk back out instead of falling into the 205 cm pit. Visibility traces and dumped
	// bodies (which use non-pawn collision) remain completely unaffected.
	PawnSafetyFloor = CreateDefaultSubobject<UBoxComponent>(TEXT("PawnSafetyFloor"));
	PawnSafetyFloor->SetupAttachment(RootScene);
	PawnSafetyFloor->SetBoxExtent(FVector(130.0f, 75.0f, 10.0f));
	PawnSafetyFloor->SetRelativeLocation(FVector(0.0f, 0.0f, -32.0f));
	PawnSafetyFloor->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PawnSafetyFloor->SetCollisionObjectType(ECC_WorldStatic);
	PawnSafetyFloor->SetCollisionResponseToAllChannels(ECR_Ignore);
	PawnSafetyFloor->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	PawnSafetyFloor->SetCanEverAffectNavigation(false);
}

void AFarmGraveActor::BeginPlay()
{
	Super::BeginPlay();
	BuildGraveVisuals();
}

void AFarmGraveActor::BuildGraveVisuals()
{
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Crops/Materials/M_CropBase.M_CropBase"));
	if (!CubeMesh || !BaseMat)
	{
		return;
	}

	auto MakeMat = [&](const FLinearColor& Col, const FLinearColor& Emissive = FLinearColor::Black) -> UMaterialInstanceDynamic*
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (MID)
		{
			MID->SetVectorParameterValue(TEXT("Color"), Col);
			MID->SetVectorParameterValue(TEXT("Emissive"), Emissive);
		}
		return MID;
	};

	UMaterialInstanceDynamic* PitFloorMat  = MakeMat(FLinearColor(0.025f, 0.016f, 0.010f, 1.0f)); // Deep dark earthen bottom (-205 cm)
	UMaterialInstanceDynamic* InnerWallMat = MakeMat(FLinearColor(0.065f, 0.042f, 0.024f, 1.0f)); // Steep dark excavated soil walls
	UMaterialInstanceDynamic* DirtRimMat   = MakeMat(FLinearColor(0.14f,  0.095f, 0.055f, 1.0f)); // Freshly dug brown topsoil rim
	UMaterialInstanceDynamic* DirtMoundMat = MakeMat(FLinearColor(0.16f,  0.108f, 0.062f, 1.0f)); // Excavated dirt mound
	UMaterialInstanceDynamic* WoodMat      = MakeMat(FLinearColor(0.24f,  0.15f,  0.08f,  1.0f)); // Shovel handle
	UMaterialInstanceDynamic* MetalMat     = MakeMat(FLinearColor(0.22f,  0.23f,  0.25f,  1.0f)); // Shovel blade

	auto AddPart = [&](UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale, const FRotator& Rot, UMaterialInterface* Mat, bool bCollision = false)
	{
		if (!Mesh)
		{
			return;
		}
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
		Comp->SetStaticMesh(Mesh);
		Comp->SetRelativeLocation(Loc);
		Comp->SetRelativeRotation(Rot);
		Comp->SetRelativeScale3D(Scale);
		Comp->SetCollisionEnabled(bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		if (bCollision)
		{
			Comp->SetCollisionResponseToAllChannels(ECR_Block);
		}
		Comp->SetCastShadow(true);
		if (Mat)
		{
			Comp->SetMaterial(0, Mat);
		}
		Comp->SetupAttachment(RootScene);
		Comp->RegisterComponent();
	};

	// True 6ft+ deep grave pit matching the watertight 260 x 150 cm cutout in SM_FarmTerrain_WithGrave:
	// Opening: X = [-130 .. +130] (260 cm), Y = [-75 .. +75] (150 cm), Depth: Z = 0 down to -205 cm (~6.7 ft!)
	// 1. Solid earthen pit floor at Z = -205 cm
	AddPart(CubeMesh, FVector(0.0f, 0.0f, -210.0f), FVector(2.85f, 1.75f, 0.10f), FRotator::ZeroRotator, PitFloorMat, true);

	// 2. Four steep solid earthen walls descending from Z = +12 cm rim all the way down to Z = -210 cm (222 cm tall!)
	// North / South long walls
	AddPart(CubeMesh, FVector(0.0f,  82.0f, -99.0f), FVector(2.86f, 0.16f, 2.22f), FRotator::ZeroRotator, InnerWallMat, true);
	AddPart(CubeMesh, FVector(0.0f, -82.0f, -99.0f), FVector(2.86f, 0.16f, 2.22f), FRotator::ZeroRotator, InnerWallMat, true);
	// East / West short walls
	AddPart(CubeMesh, FVector( 137.0f, 0.0f, -99.0f), FVector(0.16f, 1.78f, 2.22f), FRotator::ZeroRotator, InnerWallMat, true);
	AddPart(CubeMesh, FVector(-137.0f, 0.0f, -99.0f), FVector(0.16f, 1.78f, 2.22f), FRotator::ZeroRotator, InnerWallMat, true);

	// 3. Subtle low topsoil lip around the cutout edge (Z = 0..14 cm) blending into the farm grass
	AddPart(CubeMesh, FVector(0.0f,  98.0f, 4.0f),  FVector(3.15f, 0.42f, 0.18f), FRotator(0.0f, 0.0f,  18.0f), DirtRimMat, false);
	AddPart(CubeMesh, FVector(0.0f, -98.0f, 4.0f),  FVector(3.15f, 0.42f, 0.18f), FRotator(0.0f, 0.0f, -18.0f), DirtRimMat, false);
	AddPart(CubeMesh, FVector( 155.0f, 0.0f, 4.0f), FVector(0.42f, 1.95f, 0.18f), FRotator(-18.0f, 0.0f, 0.0f), DirtRimMat, false);
	AddPart(CubeMesh, FVector(-155.0f, 0.0f, 4.0f), FVector(0.42f, 1.95f, 0.18f), FRotator( 18.0f, 0.0f, 0.0f), DirtRimMat, false);

	// 4. Excavated pile of dug-up dirt heaped beside the back edge (-Y) of the grave
	if (SphereMesh)
	{
		AddPart(SphereMesh, FVector(-40.0f, -165.0f, 18.0f), FVector(1.75f, 1.05f, 0.65f), FRotator(0.0f,  12.0f, 0.0f), DirtMoundMat, true);
		AddPart(SphereMesh, FVector( 50.0f, -158.0f, 16.0f), FVector(1.45f, 0.92f, 0.56f), FRotator(0.0f, -18.0f, 0.0f), DirtMoundMat, true);
		AddPart(SphereMesh, FVector(  5.0f, -178.0f, 26.0f), FVector(1.20f, 0.78f, 0.50f), FRotator(0.0f,   5.0f, 0.0f), DirtRimMat, false);
	}

	// 5. Shovel stabbed upright into the excavated dirt mound
	if (CylinderMesh)
	{
		AddPart(CylinderMesh, FVector(75.0f, -162.0f, 70.0f), FVector(0.045f, 0.045f, 1.18f), FRotator(14.0f, 22.0f, -8.0f), WoodMat, false);
		AddPart(CubeMesh,     FVector(65.0f, -159.0f, 26.0f), FVector(0.24f,  0.04f,  0.30f), FRotator(14.0f, 22.0f, -8.0f), MetalMat, false);
	}

	// 6. Red see-through-walls highlight (DisableDepthTest=True material) shown while carrying a body!
	UMaterialInterface* RedBeaconMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Maps/Farm_Environment/M_GraveBeaconRed.M_GraveBeaconRed"));
	if (RedBeaconMat)
	{
		auto AddHighlight = [&](UStaticMesh* Mesh, const FVector& Loc, const FVector& Scale)
		{
			if (!Mesh)
			{
				return;
			}
			UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(this);
			Comp->SetStaticMesh(Mesh);
			Comp->SetRelativeLocation(Loc);
			Comp->SetRelativeScale3D(Scale);
			Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Comp->SetCastShadow(false);
			Comp->SetMaterial(0, RedBeaconMat);
			Comp->SetVisibility(false);
			Comp->SetupAttachment(RootScene);
			Comp->RegisterComponent();
			CarryHighlightMeshes.Add(Comp);
		};

		// Glowing red rectangular grave outline around the 260 x 150 cm opening + vertical marker beam
		AddHighlight(CubeMesh, FVector(0.0f,  78.0f, 14.0f), FVector(2.74f, 0.10f, 0.18f));
		AddHighlight(CubeMesh, FVector(0.0f, -78.0f, 14.0f), FVector(2.74f, 0.10f, 0.18f));
		AddHighlight(CubeMesh, FVector( 133.0f, 0.0f, 14.0f), FVector(0.10f, 1.66f, 0.18f));
		AddHighlight(CubeMesh, FVector(-133.0f, 0.0f, 14.0f), FVector(0.10f, 1.66f, 0.18f));
		// Translucent red beacon glow box filling the grave & rising slightly so it's unmistakable through the Barn
		AddHighlight(CubeMesh, FVector(0.0f, 0.0f, 65.0f), FVector(2.55f, 1.45f, 1.35f));
	}
}

void AFarmGraveActor::SetCarryHighlightVisible(bool bVisible)
{
	for (UStaticMeshComponent* Comp : CarryHighlightMeshes)
	{
		if (Comp)
		{
			Comp->SetVisibility(bVisible);
		}
	}
}

bool AFarmGraveActor::DumpBodyIntoGrave(ADeadCivilianBody* Body)
{
	if (!Body || !CanAcceptBody())
	{
		return false;
	}

	// Cleanly stack up to 6 bodies INSIDE the 205 cm deep pit (all 6 fit well below grass level Z=0!)
	// Layer 0: -195, Layer 1: -168, Layer 2: -141, Layer 3: -114, Layer 4: -87, Layer 5: -60
	const int32 SlotIndex = DumpedBodies.Num();
	const float StackZ = -195.0f + SlotIndex * 27.0f;
	const float OffsetX = FMath::FRandRange(-18.0f, 18.0f);
	const float OffsetY = FMath::FRandRange(-16.0f, 16.0f);

	const FVector GraveDropWorld = GetActorTransform().TransformPosition(FVector(OffsetX, OffsetY, StackZ));
	// Align bodies lengthwise along the 260cm X axis so they lie neatly inside the pit
	const float GraveYaw = GetActorRotation().Yaw + (FMath::RandBool() ? 0.0f : 180.0f) + FMath::FRandRange(-10.0f, 10.0f);

	Body->DumpIntoGrave(GraveDropWorld, GraveYaw);
	DumpedBodies.Add(Body);
	DumpedBodyCount = DumpedBodies.Num();

	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("[GRAVE] Dumped body #%d/%d into 6ft grave at Z=%.1f."),
		DumpedBodyCount, MaxBodyCapacity, GraveDropWorld.Z);
	return true;
}

bool AFarmGraveActor::BurnBodies()
{
	if (!IsFullForBurning())
	{
		return false;
	}

	UStaticMesh* ConeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Crops/Materials/M_CropBase.M_CropBase"));

	ActiveFireMeshes.Reset();
	bIsBurning = true;
	BurnElapsed = 0.0f;
	SetActorTickEnabled(true);

	if (ConeMesh && SphereMesh && BaseMat)
	{
		auto MakeFireMID = [&](const FLinearColor& Col, const FLinearColor& Emissive) -> UMaterialInstanceDynamic*
		{
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this);
			if (MID)
			{
				MID->SetVectorParameterValue(TEXT("Color"), Col);
				MID->SetVectorParameterValue(TEXT("Emissive"), Emissive);
			}
			return MID;
		};

		UMaterialInstanceDynamic* OuterFlameMat = MakeFireMID(FLinearColor(1.0f, 0.28f, 0.02f, 1.0f), FLinearColor(4.5f, 1.2f, 0.08f, 1.0f));
		UMaterialInstanceDynamic* InnerFlameMat = MakeFireMID(FLinearColor(1.0f, 0.78f, 0.14f, 1.0f), FLinearColor(6.0f, 3.4f, 0.35f, 1.0f));
		UMaterialInstanceDynamic* EmberMat      = MakeFireMID(FLinearColor(0.85f, 0.16f, 0.02f, 1.0f), FLinearColor(3.0f, 0.45f, 0.04f, 1.0f));

		// Glowing ember bed covering all 6 bodies across the grave pit
		UStaticMeshComponent* EmberBed = NewObject<UStaticMeshComponent>(this);
		EmberBed->SetStaticMesh(SphereMesh);
		EmberBed->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		EmberBed->SetCastShadow(false);
		EmberBed->SetRelativeLocation(FVector(0.0f, 0.0f, -40.0f));
		EmberBed->SetRelativeScale3D(FVector(2.35f, 1.25f, 0.25f));
		EmberBed->SetMaterial(0, EmberMat);
		EmberBed->SetupAttachment(RootScene);
		EmberBed->RegisterComponent();
		ActiveFireMeshes.Add(EmberBed);

		// 14 roaring flame tongues covering the entire grave length & width above the 6 bodies
		for (int32 i = 0; i < 14; ++i)
		{
			const float T = (i / 13.0f) * 2.0f - 1.0f; // -1 .. +1 along X
			const float FX = T * 105.0f + FMath::FRandRange(-12.0f, 12.0f);
			const float FY = FMath::FRandRange(-48.0f, 48.0f);
			const float FZ = FMath::FRandRange(-25.0f, 18.0f);
			const bool bInner = (i % 2 == 0);

			UStaticMeshComponent* Flame = NewObject<UStaticMeshComponent>(this);
			Flame->SetStaticMesh(ConeMesh);
			Flame->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Flame->SetCastShadow(false);
			Flame->SetRelativeLocation(FVector(FX, FY, FZ));
			Flame->SetRelativeRotation(FRotator(FMath::FRandRange(-12.0f, 12.0f), FMath::FRandRange(0.0f, 360.0f), FMath::FRandRange(-12.0f, 12.0f)));
			const float BaseXY = bInner ? FMath::FRandRange(0.32f, 0.50f) : FMath::FRandRange(0.45f, 0.72f);
			const float BaseZ  = bInner ? FMath::FRandRange(0.75f, 1.15f) : FMath::FRandRange(0.95f, 1.45f);
			Flame->SetRelativeScale3D(FVector(BaseXY, BaseXY, BaseZ));
			Flame->SetMaterial(0, bInner ? InnerFlameMat : OuterFlameMat);
			Flame->SetupAttachment(RootScene);
			Flame->RegisterComponent();
			ActiveFireMeshes.Add(Flame);
		}
	}

	// Bright flickering fire light illuminating the barn wall & grave
	ActiveFireLight = NewObject<UPointLightComponent>(this, TEXT("GraveFireLight"));
	ActiveFireLight->SetLightColor(FLinearColor(1.0f, 0.45f, 0.08f, 1.0f));
	ActiveFireLight->SetIntensity(28000.0f);
	ActiveFireLight->SetAttenuationRadius(1100.0f);
	ActiveFireLight->SetCastShadows(false);
	ActiveFireLight->SetRelativeLocation(FVector(0.0f, 0.0f, 45.0f));
	ActiveFireLight->SetupAttachment(RootScene);
	ActiveFireLight->RegisterComponent();

	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("[GRAVE] Ignited fire over %d bodies!"), DumpedBodies.Num());
	return true;
}

void AFarmGraveActor::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (!bIsBurning)
	{
		SetActorTickEnabled(false);
		return;
	}

	constexpr float BurnDuration = 4.2f;
	BurnElapsed += DeltaTime;

	// Smooth ramp up (0..0.5s), roaring peak (0.5..3.2s), fade down (3.2..4.2s)
	float IntensityAlpha = 1.0f;
	if (BurnElapsed < 0.5f)
	{
		IntensityAlpha = FMath::Clamp(BurnElapsed / 0.5f, 0.05f, 1.0f);
	}
	else if (BurnElapsed > 3.2f)
	{
		IntensityAlpha = FMath::Clamp(1.0f - (BurnElapsed - 3.2f) / 1.0f, 0.0f, 1.0f);
	}

	// Animate flickering flame tongues
	for (int32 i = 1; i < ActiveFireMeshes.Num(); ++i)
	{
		if (UStaticMeshComponent* Flame = ActiveFireMeshes[i])
		{
			const float Flicker = 0.80f + 0.35f * FMath::Sin(BurnElapsed * (11.0f + i * 1.7f) + i);
			FVector S = Flame->GetRelativeScale3D();
			S.Z = FMath::Max(0.05f, (0.85f + 0.35f * (i % 3)) * Flicker * IntensityAlpha);
			Flame->SetRelativeScale3D(S);
		}
	}

	if (ActiveFireLight)
	{
		const float LightFlicker = 0.78f + 0.28f * FMath::Sin(BurnElapsed * 19.0f);
		ActiveFireLight->SetIntensity(28000.0f * LightFlicker * IntensityAlpha);
	}

	// Halfway through peak burn (2.8s), despawn all 6 burned bodies while the flames cover them!
	if (BurnElapsed >= 2.8f && DumpedBodies.Num() > 0)
	{
		for (ADeadCivilianBody* Body : DumpedBodies)
		{
			if (IsValid(Body))
			{
				Body->Destroy();
			}
		}
		DumpedBodies.Reset();
		DumpedBodyCount = 0;
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("[GRAVE] All 6 bodies burned and despawned — grave is now empty."));
	}

	if (BurnElapsed >= BurnDuration)
	{
		FinishBurningAndDespawnBodies();
	}
}

void AFarmGraveActor::FinishBurningAndDespawnBodies()
{
	// Safety cleanup in case any bodies remain
	for (ADeadCivilianBody* Body : DumpedBodies)
	{
		if (IsValid(Body))
		{
			Body->Destroy();
		}
	}
	DumpedBodies.Reset();
	DumpedBodyCount = 0;

	for (UStaticMeshComponent* Flame : ActiveFireMeshes)
	{
		if (Flame)
		{
			Flame->DestroyComponent();
		}
	}
	ActiveFireMeshes.Reset();

	if (ActiveFireLight)
	{
		ActiveFireLight->DestroyComponent();
		ActiveFireLight = nullptr;
	}

	bIsBurning = false;
	BurnElapsed = 0.0f;
	SetActorTickEnabled(false);
}
