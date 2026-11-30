// Copyright GameJam Shift 2026. All Rights Reserved.

#include "DimensionShiftSubsystem.h"
#include "GameJam_Shift_2026.h"
#include "GameFramework/Character.h"
#include "Components/CapsuleComponent.h"
#include "Components/BoxComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "GameFramework/WorldSettings.h"
#include "Farming/FarmPlotBase.h"
#include "Farming/BarnShopActor.h"
#include "Farming/FarmHouseActor.h"
#include "Farming/FarmBedActor.h"
#include "Farming/DeadCivilianBody.h"
#include "Farming/FarmGraveActor.h"
#include "Traps/LandmineActor.h"
#include "Kismet/GameplayStatics.h"
#include "ShooterCharacter.h"
#include "ShooterPlayerController.h"
#include "InterWorld/GoldHUDWidget.h"
#include "AudioDevice.h"
#include "Sound/AmbientSound.h"
#include "Components/AudioComponent.h"
#include "Engine/LevelStreamingDynamic.h"
#include "Misc/PackageName.h"
#include "EngineUtils.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"

namespace
{
	/** Returns a bit index for environment component types we swap between dimensions, or INDEX_NONE. */
	int32 GetEnvironmentTypeIndex(const UActorComponent* Comp)
	{
		if (Comp->IsA<UDirectionalLightComponent>())     { return 0; }
		if (Comp->IsA<USkyLightComponent>())             { return 1; }
		if (Comp->IsA<USkyAtmosphereComponent>())        { return 2; }
		if (Comp->IsA<UExponentialHeightFogComponent>()) { return 3; }
		if (Comp->IsA<UVolumetricCloudComponent>())      { return 4; }
		return INDEX_NONE;
	}

	/** Ground + capsule clearance test for a Combat arrival spot at XY; on success writes the grounded location. */
	bool ProbeCombatSpot(const UWorld* World, const FVector& XY, bool bRequireGroundCheck, FVector& OutLocation)
	{
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(CombatCenterProbe), false);

		const FVector RayStart(XY.X, XY.Y, 600.0f);
		const FVector RayEnd(XY.X, XY.Y, -2000.0f);

		FHitResult GroundHit;
		bool bHitGround = World->LineTraceSingleByChannel(GroundHit, RayStart, RayEnd, ECC_WorldStatic, QueryParams);
		if (!bHitGround)
		{
			bHitGround = World->LineTraceSingleByChannel(GroundHit, RayStart, RayEnd, ECC_WorldDynamic, QueryParams);
		}

		const bool bWalkableGround = bHitGround && (GroundHit.Normal.Z >= 0.5f);
		if (bRequireGroundCheck && !bWalkableGround)
		{
			return false;
		}

		const FVector Candidate(XY.X, XY.Y, bWalkableGround ? GroundHit.ImpactPoint.Z + 98.0f : 98.0f);
		if (bWalkableGround && GroundHit.GetActor())
		{
			QueryParams.AddIgnoredActor(GroundHit.GetActor());
		}

		FHitResult ObstructionHit;
		const bool bObstructed = World->SweepSingleByChannel(
			ObstructionHit,
			Candidate + FVector(0.0f, 0.0f, 5.0f),
			Candidate + FVector(0.0f, 0.0f, 6.0f),
			FQuat::Identity,
			ECC_Pawn,
			FCollisionShape::MakeCapsule(38.0f, 90.0f),
			QueryParams
		);
		if (bObstructed && ObstructionHit.GetActor())
		{
			return false;
		}

		OutLocation = Candidate;
		return true;
	}

	/** Runtime safety pass: ensures all flower/grass/weed/plant/bush static & instanced meshes have NoCollision. */
	void DisableFoliageCollisionInWorld(UWorld* World)
	{
		if (!World)
		{
			return;
		}

		static const TCHAR* FlowerKeywords[] = {
			TEXT("flower"), TEXT("grass"), TEXT("daisy"), TEXT("tulip"), TEXT("poppy"),
			TEXT("clover"), TEXT("wildflower"), TEXT("sunflower"), TEXT("lavender"),
			TEXT("fern"), TEXT("weed"), TEXT("petal"), TEXT("blossom"), TEXT("dandelion"),
			TEXT("bush"), TEXT("shrub"), TEXT("foliage"), TEXT("plant"), TEXT("herb"),
			TEXT("reed"), TEXT("cattail"), TEXT("lily")
		};
		static const TCHAR* ExcludeKeywords[] = {
			TEXT("barn"), TEXT("house"), TEXT("fence"), TEXT("wall"), TEXT("floor"),
			TEXT("terrain"), TEXT("ground"), TEXT("road"), TEXT("rock"), TEXT("stone"),
			TEXT("tree"), TEXT("trunk"), TEXT("log"), TEXT("stump"), TEXT("crate"),
			TEXT("barrel"), TEXT("plot"), TEXT("crop"), TEXT("bed"), TEXT("shop"),
			TEXT("grave"), TEXT("pond"), TEXT("water"), TEXT("silo"), TEXT("tractor"),
			TEXT("truck"), TEXT("car"), TEXT("windmill"), TEXT("well"), TEXT("bridge"),
			TEXT("gate"), TEXT("post"), TEXT("sign")
		};

		auto IsFlowerLike = [](const FString& Name) -> bool
		{
			if (Name.IsEmpty())
			{
				return false;
			}
			const FString Lower = Name.ToLower();
			for (const TCHAR* Ex : ExcludeKeywords)
			{
				if (Lower.Contains(Ex))
				{
					return false;
				}
			}
			for (const TCHAR* Kw : FlowerKeywords)
			{
				if (Lower.Contains(Kw))
				{
					return true;
				}
			}
			return false;
		};

		int32 DisabledCount = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor))
			{
				continue;
			}
			const bool bActorMatches = IsFlowerLike(Actor->GetName());

			TInlineComponentArray<UStaticMeshComponent*> MeshComps(Actor);
			for (UStaticMeshComponent* Comp : MeshComps)
			{
				if (!IsValid(Comp))
				{
					continue;
				}
				const FString MeshName = Comp->GetStaticMesh() ? Comp->GetStaticMesh()->GetName() : FString();
				const FString MeshPath = Comp->GetStaticMesh() ? Comp->GetStaticMesh()->GetPathName() : FString();
				if (bActorMatches || IsFlowerLike(MeshName) || IsFlowerLike(MeshPath))
				{
					Comp->SetCollisionProfileName(TEXT("NoCollision"));
					Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					Comp->SetCollisionResponseToAllChannels(ECR_Ignore);
					Comp->CanCharacterStepUpOn = ECB_No;
					Comp->SetGenerateOverlapEvents(false);
					++DisabledCount;
				}
			}
		}

		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Disabled collision on %d flower/foliage components at runtime."), DisabledCount);
	}

	/**
	 * Forces every AmbientSound in the world to be clean 2D non-spatialized ambience at a gentle
	 * comfortable volume, playing ONLY the active dimension's ambience (and softening during Start Menu)
	 * so it never ear-rapes, never pans inconsistently when turning, and never cuts out at map edges.
	 */
	void UpdateDimensionAmbience(UWorld* World, EGameDimension ActiveDimension, bool bStartMenuActive)
	{
		if (!World)
		{
			return;
		}

		for (TActorIterator<AAmbientSound> It(World); It; ++It)
		{
			AAmbientSound* Amb = *It;
			if (!IsValid(Amb))
			{
				continue;
			}
			UAudioComponent* AudioComp = Amb->GetAudioComponent();
			if (!IsValid(AudioComp))
			{
				continue;
			}

			AudioComp->bAllowSpatialization = false;
			AudioComp->bOverrideAttenuation = true;
			AudioComp->bIsUISound = false;

			const bool bIsFarmAmbience = (Amb->GetActorLocation().Z < -10000.0f);
			const bool bShouldPlay = (ActiveDimension == EGameDimension::Farming) ? bIsFarmAmbience : !bIsFarmAmbience;

			if (bStartMenuActive)
			{
				// Soft subtle ambience on the start menu — never loud, never pans when camera moves
				AudioComp->SetVolumeMultiplier(bIsFarmAmbience ? 0.04f : 0.0f);
				if (bIsFarmAmbience && !AudioComp->IsPlaying())
				{
					AudioComp->Play();
				}
				else if (!bIsFarmAmbience && AudioComp->IsPlaying())
				{
					AudioComp->Stop();
				}
			}
			else if (bShouldPlay)
			{
				// Gentle, comfortable non-harsh levels (0.12 Farm wind, 0.10 Zombie ambience)
				AudioComp->SetVolumeMultiplier(bIsFarmAmbience ? 0.12f : 0.10f);
				if (!AudioComp->IsPlaying())
				{
					AudioComp->Play();
				}
			}
			else
			{
				AudioComp->SetVolumeMultiplier(0.0f);
				if (AudioComp->IsPlaying())
				{
					AudioComp->Stop();
				}
			}
		}
	}

	/**
	 * Guarantees Hay Bales, Silos, and Trees are solid (BlockAll + QueryAndPhysics) in BOTH Farm
	 * and Combat worlds, and spawns 4 invisible solid perimeter boundary walls around each
	 * dimension's terrain edges so the player can never walk or fall off the map.
	 */
	void EnforceWorldCollisionsAndPerimeterBounds(UWorld* World)
	{
		if (!World)
		{
			return;
		}

		bool bHasFarmBounds = false;
		bool bHasCombatBounds = false;
		FVector FarmOrigin = FVector::ZeroVector;
		FVector FarmExtent = FVector::ZeroVector;
		FVector CombatOrigin = FVector::ZeroVector;
		FVector CombatExtent = FVector::ZeroVector;
		bool bFarmWallsAlreadyExist = false;
		bool bCombatWallsAlreadyExist = false;

		int32 SolidPropsFixed = 0;
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = *It;
			if (!IsValid(Actor))
			{
				continue;
			}

			if (Actor->ActorHasTag(FName("WorldBoundaryWalls")))
			{
				if (Actor->GetActorLocation().Z < -10000.0f) { bFarmWallsAlreadyExist = true; }
				else { bCombatWallsAlreadyExist = true; }
				continue;
			}

			const FString ActorNameLow = Actor->GetName().ToLower();
			TInlineComponentArray<UStaticMeshComponent*> MeshComps(Actor);
			for (UStaticMeshComponent* Comp : MeshComps)
			{
				if (!IsValid(Comp) || !Comp->GetStaticMesh())
				{
					continue;
				}
				const FString MeshNameLow = Comp->GetStaticMesh()->GetName().ToLower();

				if (MeshNameLow.Contains(TEXT("farmterrain")) || ActorNameLow.Contains(TEXT("farmterrain")) ||
					ActorNameLow.Contains(TEXT("combat_ground_asphalt")))
				{
					FVector Origin, Extent;
					Actor->GetActorBounds(false, Origin, Extent);
					if (Origin.Z < -10000.0f)
					{
						FarmOrigin = Origin;
						FarmExtent = Extent;
						bHasFarmBounds = true;
					}
					else
					{
						CombatOrigin = Origin;
						CombatExtent = Extent;
						bHasCombatBounds = true;
					}
				}

				if (MeshNameLow.Contains(TEXT("hay")) || ActorNameLow.Contains(TEXT("hay")) ||
					MeshNameLow.Contains(TEXT("bale")) || ActorNameLow.Contains(TEXT("bale")) ||
					MeshNameLow.Contains(TEXT("silo")) || ActorNameLow.Contains(TEXT("silo")) ||
					MeshNameLow.Contains(TEXT("tree")))
				{
					Comp->SetCollisionProfileName(TEXT("BlockAll"));
					Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
					++SolidPropsFixed;
				}
			}
		}

		auto SpawnPerimeterWalls = [&](const FVector& Origin, const FVector& Extent)
		{
			const float Inset = 140.0f;
			const float HalfX = FMath::Max(1200.0f, Extent.X - Inset);
			const float HalfY = FMath::Max(1200.0f, Extent.Y - Inset);
			const float WallHalfThick = 100.0f;
			const float WallHalfHeight = 1400.0f;
			const float WallZ = Origin.Z + 800.0f;

			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* BoundsActor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector(Origin.X, Origin.Y, WallZ), FRotator::ZeroRotator, SpawnParams);
			if (!BoundsActor)
			{
				return;
			}
			BoundsActor->Tags.Add(FName("WorldBoundaryWalls"));

			USceneComponent* Root = NewObject<USceneComponent>(BoundsActor, TEXT("BoundsRoot"));
			BoundsActor->SetRootComponent(Root);
			Root->RegisterComponent();

			auto AddWall = [&](const TCHAR* Name, const FVector& RelLoc, const FVector& BoxExtent)
			{
				UBoxComponent* Wall = NewObject<UBoxComponent>(BoundsActor, Name);
				Wall->SetupAttachment(Root);
				Wall->SetRelativeLocation(RelLoc);
				Wall->SetBoxExtent(BoxExtent);
				Wall->SetCollisionProfileName(TEXT("BlockAll"));
				Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
				Wall->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
				Wall->SetHiddenInGame(true);
				Wall->SetCanEverAffectNavigation(false);
				Wall->RegisterComponent();
			};

			AddWall(TEXT("NorthWall"), FVector(0.0f,  HalfY, 0.0f), FVector(HalfX + 200.0f, WallHalfThick, WallHalfHeight));
			AddWall(TEXT("SouthWall"), FVector(0.0f, -HalfY, 0.0f), FVector(HalfX + 200.0f, WallHalfThick, WallHalfHeight));
			AddWall(TEXT("EastWall"),  FVector( HalfX, 0.0f, 0.0f), FVector(WallHalfThick, HalfY + 200.0f, WallHalfHeight));
			AddWall(TEXT("WestWall"),  FVector(-HalfX, 0.0f, 0.0f), FVector(WallHalfThick, HalfY + 200.0f, WallHalfHeight));
		};

		if (bHasFarmBounds && !bFarmWallsAlreadyExist)
		{
			SpawnPerimeterWalls(FarmOrigin, FarmExtent);
		}
		if (bHasCombatBounds && !bCombatWallsAlreadyExist)
		{
			SpawnPerimeterWalls(CombatOrigin, CombatExtent);
		}

		UE_LOG(LogGameJam_Shift_2026, Log,
			TEXT("UDimensionShiftSubsystem: Enforced solid collisions on %d hay/silo/tree comps and perimeter bounds (Farm=%d, Combat=%d)."),
			SolidPropsFixed, bHasFarmBounds ? 1 : 0, bHasCombatBounds ? 1 : 0);
	}
}

UDimensionShiftSubsystem::UDimensionShiftSubsystem()
	: FarmWorldOffset(500000.0f, 0.0f, -20000.0f)
	, ShiftCooldown(0.5f)
	, bRequireGroundCheck(true)
	, CurrentDimension(EGameDimension::Combat)
	, FarmLevel(FSoftObjectPath(TEXT("/Game/Dev_Blueprint/Maps/Lvl_Farm.Lvl_Farm")))
	, FarmWorldTag(TEXT("FarmWorld"))
	, LastShiftTime(-100.0f)
{
}

void UDimensionShiftSubsystem::EnsureFarmLevelLoaded(UWorld* World)
{
	if (!World || !World->IsGameWorld() || FarmLevel.IsNull())
	{
		return;
	}

	if (FarmLevelStreaming.IsValid() && FarmLevelStreaming->GetWorld() == World)
	{
		return;
	}

	const FString PackageName = FarmLevel.ToSoftObjectPath().GetLongPackageName();
	if (!FPackageName::DoesPackageExist(PackageName))
	{
		UE_LOG(LogGameJam_Shift_2026, Warning, TEXT("UDimensionShiftSubsystem: Farm level %s not found, using prototype platform."), *PackageName);
		return;
	}

	bool bSuccess = false;
	ULevelStreamingDynamic* Streaming = ULevelStreamingDynamic::LoadLevelInstanceBySoftObjectPtr(
		World, FarmLevel, FarmWorldOffset, FRotator::ZeroRotator, bSuccess);

	if (bSuccess && Streaming)
	{
		Streaming->bShouldBlockOnLoad = true;
		Streaming->OnLevelShown.AddUniqueDynamic(this, &UDimensionShiftSubsystem::HandleFarmLevelShown);
		FarmLevelStreaming = Streaming;
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Streaming %s at %s."), *PackageName, *FarmWorldOffset.ToString());
	}
	else
	{
		UE_LOG(LogGameJam_Shift_2026, Warning, TEXT("UDimensionShiftSubsystem: Failed to stream farm level %s."), *PackageName);
	}
}

void UDimensionShiftSubsystem::HandleFarmLevelShown()
{
	if (FarmLevelStreaming.IsValid())
	{
		UWorld* World = FarmLevelStreaming->GetWorld();
		ApplyDimensionLighting(World, CurrentDimension);

		// Ensure Barn Shop counter exists at the Barn front entrance (relative to FarmWorldOffset)
		if (World)
		{
			TArray<AActor*> Shops;
			UGameplayStatics::GetAllActorsOfClass(World, ABarnShopActor::StaticClass(), Shops);
			if (Shops.Num() == 0)
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				World->SpawnActor<ABarnShopActor>(ABarnShopActor::StaticClass(), FarmWorldOffset + FVector(-700.0f, -2780.0f, 0.0f), FRotator::ZeroRotator, Params);
				UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Spawned ABarnShopActor at Barn entrance."));
			}

			// Ensure the farmhouse (with its bedroom/bed) exists beside the Barn in BOTH Farm and Combat worlds
			bool bHasFarmHouse = false;
			bool bHasCombatHouse = false;
			for (TActorIterator<AFarmHouseActor> It(World); It; ++It)
			{
				if (IsValid(*It))
				{
					if (It->GetActorLocation().Z < -10000.0f) { bHasFarmHouse = true; }
					else { bHasCombatHouse = true; }
				}
			}
			if (!bHasFarmHouse)
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				World->SpawnActor<AFarmHouseActor>(AFarmHouseActor::StaticClass(), FarmWorldOffset + FVector(-1950.0f, -3150.0f, 0.0f), FRotator::ZeroRotator, Params);
				UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Spawned Farm AFarmHouseActor beside the Barn."));
			}
			if (!bHasCombatHouse)
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				World->SpawnActor<AFarmHouseActor>(AFarmHouseActor::StaticClass(), FVector(-1950.0f, -3150.0f, 0.0f), FRotator::ZeroRotator, Params);
				UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Spawned Combat mirror AFarmHouseActor so the bedroom persists at night."));
			}

			// Ensure the true 6ft carved grave pit exists behind the back wall of the Red Barn
			// Note: SM_FarmTerrain_WithGrave has a watertight 260x150cm cutout centered at (-700, -4020, 0),
			// so spawn directly at Z = 0 relative to FarmWorldOffset rather than tracing through the hole!
			TArray<AActor*> Graves;
			UGameplayStatics::GetAllActorsOfClass(World, AFarmGraveActor::StaticClass(), Graves);
			if (Graves.Num() == 0)
			{
				const FVector GraveLoc = FarmWorldOffset + FVector(-700.0f, -4020.0f, 0.0f);
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				World->SpawnActor<AFarmGraveActor>(AFarmGraveActor::StaticClass(), GraveLoc, FRotator::ZeroRotator, Params);
				UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Spawned 6ft AFarmGraveActor behind the Red Barn at %s."), *GraveLoc.ToString());
			}

			DisableFoliageCollisionInWorld(World);
			EnforceWorldCollisionsAndPerimeterBounds(World);
			SyncFarmPlotsToCombat(World);
			SyncLandminesToCombat(World);
		}
	}
}

void UDimensionShiftSubsystem::SyncFarmPlotsToCombat(UWorld* World) const
{
	if (!World)
	{
		return;
	}

	TArray<AFarmPlotBase*> FarmPlots;
	TArray<AFarmPlotBase*> CombatPlots;
	for (TActorIterator<AFarmPlotBase> It(World); It; ++It)
	{
		AFarmPlotBase* Plot = *It;
		if (!IsValid(Plot))
		{
			continue;
		}
		if (Plot->GetActorLocation().Z < -10000.0f)
		{
			FarmPlots.Add(Plot);
		}
		else
		{
			CombatPlots.Add(Plot);
		}
	}

	// FarmPlots (morning/Farm world) are the authoritative 1:1 source of truth.
	// Every plot kept, moved, added, planted, watered, or deleted in Farm is mirrored into Combat.
	TSet<AFarmPlotBase*> MatchedCombatPlots;
	int32 SyncedCount = 0;
	int32 SpawnedCount = 0;
	int32 DestroyedCount = 0;

	for (AFarmPlotBase* FarmPlot : FarmPlots)
	{
		const FVector ExpectedCombatLoc = FarmPlot->GetActorLocation() - FarmWorldOffset;
		const FRotator ExpectedCombatRot = FarmPlot->GetActorRotation();
		const FVector ExpectedCombatScale = FarmPlot->GetActorScale3D();

		AFarmPlotBase* BestCombatPlot = nullptr;
		float BestDistSq = 250.0f * 250.0f;

		for (AFarmPlotBase* CombatPlot : CombatPlots)
		{
			if (MatchedCombatPlots.Contains(CombatPlot))
			{
				continue;
			}
			const float DistSq = FVector::DistSquared2D(CombatPlot->GetActorLocation(), ExpectedCombatLoc);
			if (DistSq < BestDistSq)
			{
				BestDistSq = DistSq;
				BestCombatPlot = CombatPlot;
			}
		}

		if (BestCombatPlot)
		{
			MatchedCombatPlots.Add(BestCombatPlot);
			BestCombatPlot->SetActorLocationAndRotation(ExpectedCombatLoc, ExpectedCombatRot, false, nullptr, ETeleportType::TeleportPhysics);
			BestCombatPlot->SetActorScale3D(ExpectedCombatScale);
			BestCombatPlot->ApplyMirroredState(FarmPlot);
			++SyncedCount;
		}
		else
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			UClass* PlotClass = FarmPlot->GetClass() ? FarmPlot->GetClass() : AFarmPlotBase::StaticClass();
			if (AFarmPlotBase* NewCombatPlot = World->SpawnActor<AFarmPlotBase>(PlotClass, ExpectedCombatLoc, ExpectedCombatRot, SpawnParams))
			{
				NewCombatPlot->SetActorScale3D(ExpectedCombatScale);
				NewCombatPlot->ApplyMirroredState(FarmPlot);
				++SpawnedCount;
				++SyncedCount;
			}
		}
	}

	// Destroy any orphaned Combat plots that no longer exist in the Farm world (e.g. deleted in Farm).
	for (AFarmPlotBase* CombatPlot : CombatPlots)
	{
		if (IsValid(CombatPlot) && !MatchedCombatPlots.Contains(CombatPlot))
		{
			CombatPlot->Destroy();
			++DestroyedCount;
		}
	}

	UE_LOG(LogGameJam_Shift_2026, Log,
		TEXT("UDimensionShiftSubsystem: 1:1 Mirrored %d Farm plots -> Combat world (%d spawned, %d deleted)."),
		SyncedCount, SpawnedCount, DestroyedCount);
}

void UDimensionShiftSubsystem::SyncLandminesToCombat(UWorld* World) const
{
	if (!World)
	{
		return;
	}

	TArray<ALandmineActor*> FarmMines;
	TArray<ALandmineActor*> CombatMines;
	for (TActorIterator<ALandmineActor> It(World); It; ++It)
	{
		ALandmineActor* Mine = *It;
		if (!IsValid(Mine))
		{
			continue;
		}
		if (Mine->GetActorLocation().Z < -10000.0f)
		{
			FarmMines.Add(Mine);
		}
		else
		{
			CombatMines.Add(Mine);
		}
	}

	TMap<FGuid, ALandmineActor*> CombatMirrorsByPair;
	TSet<ALandmineActor*> DuplicateMirrors;
	for (ALandmineActor* Mine : CombatMines)
	{
		if (Mine->IsCombatMirror() && Mine->GetMirrorPairId().IsValid())
		{
			ALandmineActor* Existing = CombatMirrorsByPair.FindRef(Mine->GetMirrorPairId());
			if (IsValid(Existing) && Existing != Mine)
			{
				DuplicateMirrors.Add(Mine);
			}
			else if (!IsValid(Existing))
			{
				CombatMirrorsByPair.Add(Mine->GetMirrorPairId(), Mine);
			}
		}
	}

	TSet<FGuid> ValidFarmPairs;
	int32 SyncedCount = 0;
	int32 CreatedCount = 0;
	for (ALandmineActor* FarmMine : FarmMines)
	{
		if (FarmMine->IsExploded())
		{
			continue;
		}
		const FGuid PairId = FarmMine->GetMirrorPairId();
		if (!PairId.IsValid())
		{
			continue;
		}
		ValidFarmPairs.Add(PairId);

		ALandmineActor* CombatMirror = CombatMirrorsByPair.FindRef(PairId);
		if (!IsValid(CombatMirror))
		{
			FActorSpawnParameters SpawnParams;
			SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			CombatMirror = World->SpawnActor<ALandmineActor>(
				ALandmineActor::StaticClass(),
				FarmMine->GetActorLocation() - FarmWorldOffset,
				FarmMine->GetActorRotation(),
				SpawnParams
			);
			if (CombatMirror)
			{
				CombatMirror->ConfigureAsMirror(FarmMine);
				CombatMirrorsByPair.Add(PairId, CombatMirror);
				++CreatedCount;
			}
		}

		if (IsValid(CombatMirror))
		{
			FarmMine->SetLinkedMirror(CombatMirror);
			CombatMirror->SetLinkedMirror(FarmMine);
			++SyncedCount;
		}
	}

	// Remove duplicate and orphaned Combat mirrors, keeping exactly one copy per Farm source.
	for (ALandmineActor* Mine : CombatMines)
	{
		if (!Mine->IsCombatMirror())
		{
			continue;
		}
		if (DuplicateMirrors.Contains(Mine) || !ValidFarmPairs.Contains(Mine->GetMirrorPairId()))
		{
			Mine->Destroy();
		}
	}

	UE_LOG(LogGameJam_Shift_2026, Log,
		TEXT("UDimensionShiftSubsystem: Synced %d Landmines -> Combat world (%d new mirrors)."),
		SyncedCount, CreatedCount);
}

void UDimensionShiftSubsystem::MatureSleepReadyCrops(UWorld* World)
{
	if (!World)
	{
		return;
	}

	int32 MaturedCount = 0;
	for (TActorIterator<AFarmPlotBase> It(World); It; ++It)
	{
		AFarmPlotBase* Plot = *It;
		// Only the Farm-world source plots own crop state; Combat plots are mirrored from them.
		if (IsValid(Plot) && Plot->GetActorLocation().Z < -10000.0f && Plot->IsAwaitingSleepGrowth())
		{
			Plot->MatureAfterSleep();
			++MaturedCount;
		}
	}

	if (MaturedCount > 0)
	{
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: %d watered crops matured after sleep at dawn."), MaturedCount);
	}
}

void UDimensionShiftSubsystem::ApplyDimensionLighting(UWorld* World, EGameDimension Dimension) const
{
	if (!World)
	{
		return;
	}

	// Pass 1: which environment types does the farm provide?
	uint8 FarmTypesMask = 0;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (!It->ActorHasTag(FarmWorldTag))
		{
			continue;
		}
		for (UActorComponent* Comp : It->GetComponents())
		{
			const int32 TypeIndex = GetEnvironmentTypeIndex(Comp);
			if (TypeIndex != INDEX_NONE)
			{
				FarmTypesMask |= (1 << TypeIndex);
			}
		}
	}

	const bool bFarming = (Dimension == EGameDimension::Farming);

	// Pass 2: toggle visibility
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		const bool bIsFarmActor = It->ActorHasTag(FarmWorldTag);
		for (UActorComponent* Comp : It->GetComponents())
		{
			const int32 TypeIndex = GetEnvironmentTypeIndex(Comp);
			if (TypeIndex == INDEX_NONE)
			{
				continue;
			}

			bool bVisible;
			if (bIsFarmActor)
			{
				bVisible = bFarming;
			}
			else
			{
				// Never leave the farm without a sun/sky: only hide combat types the farm replaces.
				const bool bFarmReplacesType = (FarmTypesMask & (1 << TypeIndex)) != 0;
				bVisible = !bFarming || !bFarmReplacesType;
			}

			if (USceneComponent* SceneComp = Cast<USceneComponent>(Comp))
			{
				SceneComp->SetVisibility(bVisible, true);
			}
		}
	}

	UpdateDimensionAmbience(World, Dimension, bIsStartMenuActive);
}

void UDimensionShiftSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	CurrentDimension = EGameDimension::Combat;
	LastShiftTime = -100.0f;
	CurrentGold = StartingGold;
	UnlockedWeaponSlots.Reset();
	UnlockedWeaponSlots.Add(0); // Slot 0 (M1911 Classic) is always owned at the start
	bIsStartMenuActive = true;
	bHasDismissedStartMenu = false;
	CurrentTimeOfDay = 6.0f; // Day begins at 06:00 AM (Farm Phase)
	CurrentDay = 1;
	bIsSleepingInBed = false;
	bShouldReturnToBed = false;
	LastSleptBed.Reset();
	PrototypeFarmPlatform.Reset();
	// Suppress all on-screen debug texts so messages go to Output Log only and never cover the Top-Left Task List
	GAreScreenMessagesEnabled = false;
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem initialized. Starting in Combat dimension with %d Gold and M1911 Classic."), CurrentGold);
}

void UDimensionShiftSubsystem::Deinitialize()
{
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem deinitialized."));
	PrototypeFarmPlatform.Reset();
	Super::Deinitialize();
}

void UDimensionShiftSubsystem::EnsurePrototypeFarmPlatform(UWorld* World) const
{
	if (!World)
	{
		return;
	}

	// Ensure world KillZ is deep enough to allow characters and objects to exist at Z = -20000
	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		if (WS->KillZ > -30000.0f)
		{
			WS->KillZ = -100000.0f;
			UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Adjusted WorldSettings->KillZ to -100000.0 to support Farming world."));
		}
	}

	if (PrototypeFarmPlatform.IsValid())
	{
		return;
	}

	// Check if any floor already exists around FarmWorldOffset
	FHitResult FloorHit;
	FCollisionQueryParams CheckParams(SCENE_QUERY_STAT(FarmFloorPreCheck), false);
	const bool bHasFloor = World->LineTraceSingleByChannel(
		FloorHit,
		FarmWorldOffset + FVector(0.0f, 0.0f, 1000.0f),
		FarmWorldOffset + FVector(0.0f, 0.0f, -1000.0f),
		ECC_WorldStatic,
		CheckParams
	);

	if (bHasFloor)
	{
		return;
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Center at FarmWorldOffset.Z - 50.0f. With Cube thickness 100, the top surface is exactly FarmWorldOffset.Z.
	const FVector PlatformLoc = FarmWorldOffset + FVector(0.0f, 0.0f, -50.0f);
	AStaticMeshActor* Platform = World->SpawnActor<AStaticMeshActor>(AStaticMeshActor::StaticClass(), PlatformLoc, FRotator::ZeroRotator, SpawnParams);
	if (Platform)
	{
		if (UStaticMeshComponent* MeshComp = Platform->GetStaticMeshComponent())
		{
			MeshComp->SetMobility(EComponentMobility::Movable);
			if (UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")))
			{
				MeshComp->SetStaticMesh(CubeMesh);
			}
			MeshComp->SetWorldScale3D(FVector(1000.0f, 1000.0f, 1.0f));
			MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			MeshComp->SetCollisionObjectType(ECC_WorldStatic);
			MeshComp->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			MeshComp->SetCollisionResponseToAllChannels(ECR_Block);
			MeshComp->RecreatePhysicsState();
		}
#if WITH_EDITOR
		Platform->SetActorLabel(TEXT("Prototype_Farm_Platform"));
#endif
		PrototypeFarmPlatform = Platform;
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Spawned 1km x 1km prototype farm platform at Z = -20000 with collision."));
	}

	// Check if any farm plots already exist; if none exist, spawn a row of 3 plots for prototyping
	TArray<AActor*> ExistingPlots;
	UGameplayStatics::GetAllActorsOfClass(World, AFarmPlotBase::StaticClass(), ExistingPlots);
	if (ExistingPlots.Num() == 0)
	{
		const FVector PlotLocations[] = {
			FarmWorldOffset + FVector(250.0f, -200.0f, 0.0f),
			FarmWorldOffset + FVector(250.0f, 0.0f, 0.0f),
			FarmWorldOffset + FVector(250.0f, 200.0f, 0.0f)
		};

		for (int32 i = 0; i < 3; ++i)
		{
			AFarmPlotBase* Plot = World->SpawnActor<AFarmPlotBase>(AFarmPlotBase::StaticClass(), PlotLocations[i], FRotator::ZeroRotator, SpawnParams);
#if WITH_EDITOR
			if (Plot)
			{
				Plot->SetActorLabel(FString::Printf(TEXT("Prototype_FarmPlot_%d"), i + 1));
			}
#endif
		}
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Spawned 3 prototype AFarmPlotBase actors at Z = -20000."));
	}
}

bool UDimensionShiftSubsystem::CanShiftSafely(const FVector& SourceLocation, FVector& OutTargetLocation, const UWorld* World) const
{
	if (!World)
	{
		return false;
	}

	// Farm -> Combat: always arrive at the exact middle of Lvl_Combat (0, 0).
	// If the center is momentarily occupied, use the first clear nearby spot so the player is never stuck in bed.
	if (SourceLocation.Z <= -10000.0f)
	{
		static const FVector2D CombatCenterOffsets[] = {
			FVector2D(0.0f, 0.0f),
			FVector2D(120.0f, 0.0f),
			FVector2D(-120.0f, 0.0f),
			FVector2D(0.0f, 120.0f),
			FVector2D(0.0f, -120.0f),
			FVector2D(200.0f, 200.0f),
			FVector2D(-200.0f, -200.0f)
		};

		for (const FVector2D& Offset : CombatCenterOffsets)
		{
			if (ProbeCombatSpot(World, FVector(Offset.X, Offset.Y, 0.0f), bRequireGroundCheck, OutTargetLocation))
			{
				return true;
			}
		}

		UE_LOG(LogGameJam_Shift_2026, Warning, TEXT("CanShiftSafely failed: no clear arrival spot near the center of Lvl_Combat."));
		return false;
	}

	// Strictly altitude-based dimension determination:
	// Combat world is around Z = 0 .. 2,000.
	// Farming world is around Z = -20,000.
	// Threshold at Z = -10,000 ensures deterministic shifting regardless of previous state.
	const bool bPhysicallyInCombat = (SourceLocation.Z > -10000.0f);
	const FVector DimensionDelta = bPhysicallyInCombat ? FarmWorldOffset : -FarmWorldOffset;
	FVector CandidateTarget = SourceLocation + DimensionDelta;

	// When shifting into Farming, make sure Lvl_Farm is fully streamed in; fall back to the prototype platform
	if (bPhysicallyInCombat)
	{
		UWorld* MutableWorld = const_cast<UWorld*>(World);
		const_cast<UDimensionShiftSubsystem*>(this)->EnsureFarmLevelLoaded(MutableWorld);
		if (FarmLevelStreaming.IsValid() && !FarmLevelStreaming->IsLevelVisible())
		{
			MutableWorld->FlushLevelStreaming();
		}
		EnsurePrototypeFarmPlatform(MutableWorld);

		// Returning from Combat after sleeping: land directly back in the exact farmhouse bed sleeping anchor
		if (bShouldReturnToBed)
		{
			AFarmBedActor* ReturnBed = LastSleptBed.Get();
			if (!ReturnBed)
			{
				ReturnBed = Cast<AFarmBedActor>(UGameplayStatics::GetActorOfClass(MutableWorld, AFarmBedActor::StaticClass()));
			}
			if (ReturnBed)
			{
				OutTargetLocation = ReturnBed->GetSleepAnchorLocation();
				return true;
			}
		}
	}

	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(DimensionShiftSafetySweep), false);

	// 1. Ground raycast to verify solid footing and snap feet to floor
	const FVector RayStart = CandidateTarget + FVector(0.0f, 0.0f, 600.0f);
	const FVector RayEnd = CandidateTarget - FVector(0.0f, 0.0f, 2000.0f);

	FHitResult GroundHit;
	bool bHitGround = World->LineTraceSingleByChannel(GroundHit, RayStart, RayEnd, ECC_WorldStatic, QueryParams);
	if (!bHitGround)
	{
		bHitGround = World->LineTraceSingleByChannel(GroundHit, RayStart, RayEnd, ECC_WorldDynamic, QueryParams);
	}

	const bool bWalkableGround = bHitGround && (GroundHit.Normal.Z >= 0.5f);

	// If ground check is required (default true), strictly deny teleport if no valid walkable floor is below destination
	if (bRequireGroundCheck && !bWalkableGround)
	{
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 3.5f, FColor::Orange, TEXT(">>> [DIMENSION] Shift Denied: No solid floor at destination!"));
		}
		UE_LOG(LogGameJam_Shift_2026, Warning, TEXT("CanShiftSafely failed: No solid walkable floor below candidate target %s (Hit: %d, NormalZ: %.2f)"), 
			*CandidateTarget.ToString(), bHitGround ? 1 : 0, bHitGround ? GroundHit.Normal.Z : 0.0f);
		return false;
	}

	if (bWalkableGround)
	{
		// Align target Z with ground surface + standard character half-height (96) + 2cm cushion
		CandidateTarget.Z = GroundHit.ImpactPoint.Z + 98.0f;
		if (GroundHit.GetActor())
		{
			QueryParams.AddIgnoredActor(GroundHit.GetActor());
		}
	}
	else
	{
		// Fallback to direct delta height only if bRequireGroundCheck was explicitly disabled
		CandidateTarget.Z = SourceLocation.Z + DimensionDelta.Z;
	}

	// 2. Capsule sweep to ensure destination body is not obstructed by solid walls or actors
	const FCollisionShape CapsuleShape = FCollisionShape::MakeCapsule(38.0f, 90.0f);
	const FVector SweepStart = CandidateTarget + FVector(0.0f, 0.0f, 5.0f);
	const FVector SweepEnd = CandidateTarget + FVector(0.0f, 0.0f, 6.0f);

	FHitResult ObstructionHit;
	const bool bObstructed = World->SweepSingleByChannel(
		ObstructionHit,
		SweepStart,
		SweepEnd,
		FQuat::Identity,
		ECC_Pawn,
		CapsuleShape,
		QueryParams
	);

	if (bObstructed && ObstructionHit.GetActor() && ObstructionHit.GetActor() != GroundHit.GetActor())
	{
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 4.0f, FColor::Red, FString::Printf(TEXT(">>> [DIMENSION] Shift Blocked: Obstructed by %s!"), *GetNameSafe(ObstructionHit.GetActor())));
		}
		UE_LOG(LogGameJam_Shift_2026, Warning, TEXT("CanShiftSafely failed: Target location obstructed by %s"), *GetNameSafe(ObstructionHit.GetActor()));
		return false;
	}

	OutTargetLocation = CandidateTarget;
	return true;
}

bool UDimensionShiftSubsystem::RequestShift(ACharacter* PlayerCharacter)
{
	if (!PlayerCharacter)
	{
		UE_LOG(LogGameJam_Shift_2026, Warning, TEXT("RequestShift failed: PlayerCharacter is null."));
		return false;
	}

	UWorld* World = PlayerCharacter->GetWorld();
	if (!World)
	{
		return false;
	}

	// Cooldown validation
	const float CurrentTime = World->GetTimeSeconds();
	if (CurrentTime - LastShiftTime < ShiftCooldown)
	{
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 1.5f, FColor::Yellow, TEXT(">>> [DIMENSION] Shift is on cooldown..."));
		}
		UE_LOG(LogGameJam_Shift_2026, Verbose, TEXT("RequestShift ignored: Shift is on cooldown."));
		return false;
	}

	// Ensure world KillZ is deep enough so player is not destroyed upon teleporting to Z = -20000
	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		if (WS->KillZ > -30000.0f)
		{
			WS->KillZ = -100000.0f;
		}
	}

	// Determine physical dimension strictly from altitude
	const bool bPhysicallyInCombat = (PlayerCharacter->GetActorLocation().Z > -10000.0f);
	const EGameDimension TargetDimension = bPhysicallyInCombat ? EGameDimension::Farming : EGameDimension::Combat;

	// Enforce 24-hour clock schedule for dimension shifting:
	//   - 06:00 -> 24:00 (Farm Phase): Shifting to Combat is locked until 00:00 (12:00 AM).
	//   - 00:00 -> 06:00 (Zombie Phase): Shifting to Combat is unlocked; shifting back to Farm unlocks at 06:00 AM.
	if (!CanShiftToDimension(TargetDimension))
	{
		if (TargetDimension == EGameDimension::Combat)
		{
			if (IsNightWindow())
			{
				ShowCenterMessage(TEXT("Go sleep in your bed inside the farmhouse [E] to enter the Zombie World!"), 3.0f, FLinearColor(1.0f, 0.45f, 0.38f, 1.0f));
			}
			else
			{
				ShowCenterMessage(FString::Printf(TEXT("Stay on the Farm until 12:00 AM! Current Time: %s"), *GetFormattedTime24H()), 3.0f, FLinearColor(1.0f, 0.65f, 0.25f, 1.0f));
			}
		}
		else if (GEngine)
		{
			const FString LockMsg = FString::Printf(TEXT("[SHIFT LOCKED] Survive the Zombie Night until 06:00 AM! Current Time: %s"), *GetFormattedTime24H());
			GEngine->AddOnScreenDebugMessage(9180, 3.5f, FColor::Orange, LockMsg);
		}
		return false;
	}

	const bool bEnteringCombatFromBed = (TargetDimension == EGameDimension::Combat && bIsSleepingInBed);
	const bool bReturningToBed = (TargetDimension == EGameDimension::Farming && bShouldReturnToBed);

	// Destination safety and clearance check
	FVector TargetLocation = FVector::ZeroVector;
	if (!CanShiftSafely(PlayerCharacter->GetActorLocation(), TargetLocation, World))
	{
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("RequestShift denied: Target destination is unsafe or obstructed."));
		return false;
	}

	// Zero out vertical velocity so the character lands cleanly without falling momentum
	if (UCharacterMovementComponent* MovementComp = PlayerCharacter->GetCharacterMovement())
	{
		MovementComp->Velocity = FVector(0.0f, 0.0f, 0.0f);
	}

	// Teleport character
	const bool bTeleported = PlayerCharacter->TeleportTo(TargetLocation, PlayerCharacter->GetActorRotation(), false, true);
	if (!bTeleported)
	{
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(-1, 3.0f, FColor::Red, TEXT(">>> [DIMENSION] TeleportTo returned false!"));
		}
		UE_LOG(LogGameJam_Shift_2026, Warning, TEXT("RequestShift failed: TeleportTo returned false."));
		return false;
	}

	// Update state
	LastShiftTime = CurrentTime;
	CurrentDimension = TargetDimension;
	bIsSleepingInBed = false;
	if (bEnteringCombatFromBed)
	{
		bShouldReturnToBed = true;
	}
	else if (bReturningToBed)
	{
		bShouldReturnToBed = false;
	}

	if (GEngine)
	{
		const FColor WorldColor = (CurrentDimension == EGameDimension::Farming) ? FColor::Green : FColor::Yellow;
		GEngine->AddOnScreenDebugMessage(-1, 5.0f, WorldColor, FString::Printf(TEXT(">>> [DIMENSION SHIFT SUCCESS] Swapped to: %s! Location: (Z=%.0f)"), 
			*UEnum::GetValueAsString(CurrentDimension), TargetLocation.Z));
	}

	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("Dimension shift successful! New dimension: %s, Location: %s"),
		*UEnum::GetValueAsString(CurrentDimension), *TargetLocation.ToString());

	// Swap sun / sky / fog to match the new dimension
	ApplyDimensionLighting(World, CurrentDimension);
	UpdateFarmSunForTimeOfDay(World);

	if (CurrentDimension == EGameDimension::Combat)
	{
		SyncFarmPlotsToCombat(World);
		SyncLandminesToCombat(World);
	}

	// Broadcast event to notify audio, camera shake, visual effects, and UI
	OnDimensionShifted.Broadcast(CurrentDimension, TargetLocation);

	// If returning from Combat after fighting time ends, place the player right back into the exact sleeping pose
	if (bReturningToBed)
	{
		AFarmBedActor* ReturnBed = LastSleptBed.Get();
		if (!ReturnBed || ReturnBed->GetActorLocation().Z >= -10000.0f)
		{
			ReturnBed = nullptr;
			for (TActorIterator<AFarmBedActor> It(World); It; ++It)
			{
				if (IsValid(*It) && It->GetActorLocation().Z < -10000.0f)
				{
					ReturnBed = *It;
					break;
				}
			}
		}
		if (AShooterCharacter* ShooterChar = Cast<AShooterCharacter>(PlayerCharacter))
		{
			if (ReturnBed)
			{
				ShooterChar->EnterBedSleep(ReturnBed, true);
			}
		}
	}

	return true;
}

void UDimensionShiftSubsystem::SetLastSleptBed(AFarmBedActor* Bed)
{
	LastSleptBed = Bed;
}

AFarmBedActor* UDimensionShiftSubsystem::GetLastSleptBed() const
{
	return LastSleptBed.Get();
}

bool UDimensionShiftSubsystem::TeleportToFarmStart(ACharacter* PlayerCharacter)
{
	if (!PlayerCharacter)
	{
		return false;
	}

	UWorld* World = PlayerCharacter->GetWorld();
	if (!World)
	{
		return false;
	}

	if (AWorldSettings* WS = World->GetWorldSettings())
	{
		if (WS->KillZ > -30000.0f)
		{
			WS->KillZ = -100000.0f;
		}
	}

	EnsureFarmLevelLoaded(World);
	if (FarmLevelStreaming.IsValid() && !FarmLevelStreaming->IsLevelVisible())
	{
		World->FlushLevelStreaming();
	}
	EnsurePrototypeFarmPlatform(World);

	// Scenic farm arrival spot between the Farmhouse & Barn, facing +Y toward the crop field
	FVector StartLocation = FarmWorldOffset + FVector(-700.0f, -2100.0f, 98.0f);
	FHitResult GroundHit;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(FarmStartGroundTrace), false);
	if (World->LineTraceSingleByChannel(
		GroundHit,
		FVector(StartLocation.X, StartLocation.Y, FarmWorldOffset.Z + 600.0f),
		FVector(StartLocation.X, StartLocation.Y, FarmWorldOffset.Z - 2000.0f),
		ECC_WorldStatic,
		QueryParams))
	{
		StartLocation.Z = GroundHit.ImpactPoint.Z + 98.0f;
	}

	if (UCharacterMovementComponent* MoveComp = PlayerCharacter->GetCharacterMovement())
	{
		MoveComp->Velocity = FVector::ZeroVector;
	}

	const FRotator StartRot(0.0f, 90.0f, 0.0f);
	PlayerCharacter->TeleportTo(StartLocation, StartRot, false, true);
	if (APlayerController* PC = Cast<APlayerController>(PlayerCharacter->GetController()))
	{
		PC->SetControlRotation(StartRot);
	}

	CurrentDimension = EGameDimension::Farming;
	bIsSleepingInBed = false;
	bShouldReturnToBed = false;
	ApplyDimensionLighting(World, EGameDimension::Farming);
	UpdateFarmSunForTimeOfDay(World);

	OnDimensionShifted.Broadcast(EGameDimension::Farming, StartLocation);
	return true;
}

void UDimensionShiftSubsystem::ShowCenterMessage(const FString& Message, float DurationSeconds, FLinearColor TextColor) const
{
	if (UWorld* World = GetWorld())
	{
		if (AShooterPlayerController* PC = Cast<AShooterPlayerController>(UGameplayStatics::GetPlayerController(World, 0)))
		{
			if (UGoldHUDWidget* HUD = PC->GetGoldHUDWidget())
			{
				HUD->ShowCenterNotification(Message, DurationSeconds, TextColor);
				return;
			}
		}
	}

	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(9190, DurationSeconds, TextColor.ToFColor(true), Message);
	}
}

void UDimensionShiftSubsystem::SetCurrentDimension(EGameDimension NewDimension)
{
	CurrentDimension = NewDimension;
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("Dimension state manually set to %s"), *UEnum::GetValueAsString(CurrentDimension));
}

void UDimensionShiftSubsystem::AddGold(int32 Amount)
{
	if (Amount == 0)
	{
		return;
	}

	CurrentGold = FMath::Max(0, CurrentGold + Amount);
	OnGoldChanged.Broadcast(CurrentGold, Amount);
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("Economy: %+d Gold -> Balance: %d"), Amount, CurrentGold);
}

bool UDimensionShiftSubsystem::SpendGold(int32 Amount)
{
	if (bDeveloperMode)
	{
		// Infinite money in Developer Mode: always succeeds without depleting Gold
		OnGoldChanged.Broadcast(CurrentGold, 0);
		return true;
	}

	if (Amount <= 0 || CurrentGold < Amount)
	{
		return false;
	}

	CurrentGold -= Amount;
	OnGoldChanged.Broadcast(CurrentGold, -Amount);
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("Economy: Spent %d Gold -> Balance: %d"), Amount, CurrentGold);
	return true;
}

bool UDimensionShiftSubsystem::IsWeaponUnlocked(int32 SlotIndex) const
{
	if (bDeveloperMode || SlotIndex == 0)
	{
		return true; // Slot 0 (M1911 Classic) is always unlocked; Developer Mode unlocks all 7 weapons
	}
	return UnlockedWeaponSlots.Contains(SlotIndex);
}

void UDimensionShiftSubsystem::UnlockWeapon(int32 SlotIndex)
{
	UnlockedWeaponSlots.Add(SlotIndex);
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("Economy: Unlocked weapon slot %d"), SlotIndex);
}

void UDimensionShiftSubsystem::SetMasterVolume(float NewVolume, UWorld* WorldContext)
{
	MasterVolume = FMath::Clamp(NewVolume, 0.0f, 1.0f);

	UWorld* TargetWorld = WorldContext ? WorldContext : GetWorld();
	if (TargetWorld)
	{
		if (FAudioDeviceHandle AudioDevice = TargetWorld->GetAudioDevice())
		{
			AudioDevice->SetTransientPrimaryVolume(MasterVolume);
		}
	}
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("Settings: MasterVolume set to %.2f"), MasterVolume);
}

void UDimensionShiftSubsystem::SetMouseSensitivity(float NewSensitivity)
{
	MouseSensitivity = FMath::Clamp(NewSensitivity, 0.2f, 3.0f);
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("Settings: MouseSensitivity set to %.2f"), MouseSensitivity);
}

void UDimensionShiftSubsystem::SetDeveloperMode(bool bEnabled)
{
	bDeveloperMode = bEnabled;
	if (bDeveloperMode)
	{
		CurrentGold = 999999;
		for (int32 i = 0; i < 7; ++i)
		{
			UnlockedWeaponSlots.Add(i);
		}
	}
	else
	{
		// Restore normal Gold cap if coming back from infinite dev gold
		if (CurrentGold >= 900000)
		{
			CurrentGold = StartingGold;
		}
	}
	OnGoldChanged.Broadcast(CurrentGold, 0);
	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("Settings: DeveloperMode %s"), bDeveloperMode ? TEXT("ENABLED") : TEXT("DISABLED"));
}

bool UDimensionShiftSubsystem::CanShiftToDimension(EGameDimension TargetDimension) const
{
	if (TargetDimension == EGameDimension::Combat)
	{
		// Entering the Zombie/Combat world unlocks at 12:00 AM (00:00 -> 06:00) and only while asleep in the farmhouse bed
		return IsNightWindow() && bIsSleepingInBed;
	}
	// Returning to the Farm world unlocks at 06:00 AM (06:00 -> 24:00)
	return !IsNightWindow();
}

void UDimensionShiftSubsystem::ResetSession()
{
	const int32 OldGold = CurrentGold;
	CurrentGold = StartingGold;
	CurrentTimeOfDay = 6.0f;
	CurrentDay = 1;
	CurrentDimension = EGameDimension::Combat;
	bIsStartMenuActive = true;
	bHasDismissedStartMenu = false;
	bIsSleepingInBed = false;
	bShouldReturnToBed = false;
	LastSleptBed.Reset();
	LastShiftTime = -100.0f;
	FarmLevelStreaming.Reset();
	PrototypeFarmPlatform.Reset();

	UnlockedWeaponSlots.Reset();
	UnlockedWeaponSlots.Add(0);

	OnGoldChanged.Broadcast(CurrentGold, CurrentGold - OldGold);
}

void UDimensionShiftSubsystem::TickDayNightClock(UWorld* World, float DeltaTime)
{
	if (!World)
	{
		return;
	}

	// Keep 2D ambience immediately synced whenever Start Menu opens/closes or dimension changes
	static TWeakObjectPtr<UWorld> LastAmbienceWorld;
	static bool bLastAmbienceMenuState = false;
	static EGameDimension LastAmbienceDim = EGameDimension::Combat;
	if (LastAmbienceWorld.Get() != World || bLastAmbienceMenuState != bIsStartMenuActive || LastAmbienceDim != CurrentDimension)
	{
		LastAmbienceWorld = World;
		bLastAmbienceMenuState = bIsStartMenuActive;
		LastAmbienceDim = CurrentDimension;
		UpdateDimensionAmbience(World, CurrentDimension, bIsStartMenuActive);
	}

	if (bIsStartMenuActive || DeltaTime <= 0.0f)
	{
		return;
	}

	// Rule 1: In the Farm world, time will NOT move past 12:00 AM (00:00) until the player sleeps & shifts to Combat.
	if (CurrentDimension == EGameDimension::Farming && IsNightWindow())
	{
		CurrentTimeOfDay = 0.0f;
		UpdateFarmSunForTimeOfDay(World);
		return;
	}

	// Rule 2: In the Zombie/Combat world, time STOPS at 6:00 AM (06:00) and no more zombies spawn.
	if (CurrentDimension == EGameDimension::Combat && !IsNightWindow())
	{
		CurrentTimeOfDay = 6.0f;
		return;
	}

	const bool bWasNight = IsNightWindow();

	// 06:00 -> 24:00 (18 in-game hours) = 5 real-time minutes (300s) => 0.060 in-game hours per real second
	// 00:00 -> 06:00 (6 in-game hours)  = 3 real-time minutes (180s) => 0.03333 in-game hours per real second
	const float HoursPerRealSecond = bWasNight ? (6.0f / 180.0f) : (18.0f / 300.0f);
	CurrentTimeOfDay += DeltaTime * HoursPerRealSecond;

	if (CurrentDimension == EGameDimension::Farming && CurrentTimeOfDay >= 24.0f)
	{
		// Hit 12:00 AM in Farm -> freeze at 00:00 until player sleeps!
		CurrentTimeOfDay = 0.0f;
		SyncFarmPlotsToCombat(World);
		SyncLandminesToCombat(World);
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("[CLOCK] 12:00 AM reached in Farm — clock paused until player sleeps."));
	}
	else if (CurrentDimension == EGameDimension::Combat && bWasNight && CurrentTimeOfDay >= 6.0f)
	{
		// Hit 6:00 AM in Zombie world -> freeze at 06:00, increment day, mature watered crops, stop zombie spawning!
		CurrentTimeOfDay = 6.0f;
		++CurrentDay;
		MatureSleepReadyCrops(World);
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("[CLOCK] 06:00 AM reached in Combat (Day %d) — clock paused and zombie spawning halted."), CurrentDay);
	}
	else if (CurrentTimeOfDay >= 24.0f)
	{
		CurrentTimeOfDay = FMath::Fmod(CurrentTimeOfDay, 24.0f);
	}

	UpdateFarmSunForTimeOfDay(World);
}

void UDimensionShiftSubsystem::AdvanceTimeByRealMinute(UWorld* WorldContext)
{
	if (!bDeveloperMode)
	{
		return;
	}

	UWorld* World = WorldContext ? WorldContext : GetWorld();

	// Respect the same 12:00 AM Farm freeze and 6:00 AM Combat freeze
	if (CurrentDimension == EGameDimension::Farming && IsNightWindow())
	{
		CurrentTimeOfDay = 0.0f;
		return;
	}
	if (CurrentDimension == EGameDimension::Combat && !IsNightWindow())
	{
		CurrentTimeOfDay = 6.0f;
		return;
	}

	const bool bWasNight = IsNightWindow();
	const float DeltaHours = bWasNight ? 2.0f : 3.6f;
	CurrentTimeOfDay += DeltaHours;

	if (CurrentDimension == EGameDimension::Farming && CurrentTimeOfDay >= 24.0f)
	{
		CurrentTimeOfDay = 0.0f;
		if (World)
		{
			SyncFarmPlotsToCombat(World);
			SyncLandminesToCombat(World);
		}
	}
	else if (CurrentDimension == EGameDimension::Combat && bWasNight && CurrentTimeOfDay >= 6.0f)
	{
		CurrentTimeOfDay = 6.0f;
		++CurrentDay;
		if (World)
		{
			MatureSleepReadyCrops(World);
		}
	}
	else if (CurrentTimeOfDay >= 24.0f)
	{
		CurrentTimeOfDay = FMath::Fmod(CurrentTimeOfDay, 24.0f);
	}

	if (World)
	{
		UpdateFarmSunForTimeOfDay(World);
	}

	UE_LOG(LogGameJam_Shift_2026, Log, TEXT("[DEV TIME +1 MIN] Clock advanced to %s (%s)"), *GetFormattedTime24H(), *GetFormattedTime12H());
}

void UDimensionShiftSubsystem::UpdateFarmSunForTimeOfDay(UWorld* World) const
{
	if (!World)
	{
		return;
	}

	// Find ONLY the Farm's DirectionalLight (tagged FarmWorldTag) — never touch Combat lights!
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (!It->ActorHasTag(FarmWorldTag))
		{
			continue;
		}

		if (UDirectionalLightComponent* SunComp = It->FindComponentByClass<UDirectionalLightComponent>())
		{
			// Ensure the Farm sun light component is Movable at runtime so rotating it never triggers mobility warnings
			if (SunComp->Mobility != EComponentMobility::Movable)
			{
				SunComp->SetMobility(EComponentMobility::Movable);
			}
			if (USceneComponent* RootComp = It->GetRootComponent())
			{
				if (RootComp->Mobility != EComponentMobility::Movable)
				{
					RootComp->SetMobility(EComponentMobility::Movable);
				}
			}

			// Map 06:00 -> 20:00 to a smooth sun arc across the sky (-8 deg sunrise -> -72 deg noon -> -172 deg sunset)
			// and 20:00 -> 06:00 to cool twilight / moonlit farm evening so the farm feels late at night
			float SunPitch = -24.0f;
			float SunIntensity = 7.5f;
			FColor SunColor(255, 224, 178);

			if (CurrentTimeOfDay >= 6.0f && CurrentTimeOfDay < 20.0f)
			{
				const float DayAlpha = (CurrentTimeOfDay - 6.0f) / 14.0f; // 0.0 at 6am -> 0.5 at 1pm -> 1.0 at 8pm
				SunPitch = FMath::Lerp(-10.0f, -170.0f, DayAlpha);
				const float Elev = FMath::Sin(DayAlpha * PI); // 0 at horizon, 1 at midday
				SunIntensity = FMath::Lerp(2.2f, 9.5f, Elev);

				// Warm golden sunrise/sunset transitioning to crisp bright sunlight at midday
				const uint8 G = static_cast<uint8>(FMath::Lerp(155.0f, 240.0f, Elev));
				const uint8 B = static_cast<uint8>(FMath::Lerp(95.0f, 215.0f, Elev));
				SunColor = FColor(255, G, B);
			}
			else
			{
				// Evening / Midnight on the Farm (20:00 -> 06:00): soft cool moonlight over the valley
				const float NightT = (CurrentTimeOfDay >= 20.0f) ? ((CurrentTimeOfDay - 20.0f) / 10.0f) : ((CurrentTimeOfDay + 4.0f) / 10.0f);
				SunPitch = FMath::Lerp(-16.0f, -52.0f, FMath::Sin(NightT * PI));
				SunIntensity = 1.6f;
				SunColor = FColor(135, 165, 225);
			}

			It->SetActorRotation(FRotator(SunPitch, -55.0f, 0.0f));
			SunComp->SetIntensity(SunIntensity);
			SunComp->SetLightColor(SunColor);
			break;
		}
	}
}

FString UDimensionShiftSubsystem::GetFormattedTime24H() const
{
	const int32 TotalMinutes = FMath::FloorToInt(CurrentTimeOfDay * 60.0f) % (24 * 60);
	const int32 Hours = TotalMinutes / 60;
	const int32 Minutes = TotalMinutes % 60;
	return FString::Printf(TEXT("%02d:%02d"), Hours, Minutes);
}

FString UDimensionShiftSubsystem::GetFormattedTime12H() const
{
	const int32 TotalMinutes = FMath::FloorToInt(CurrentTimeOfDay * 60.0f) % (24 * 60);
	const int32 Hour24 = TotalMinutes / 60;
	const int32 Minutes = TotalMinutes % 60;
	const TCHAR* Suffix = (Hour24 >= 12) ? TEXT("PM") : TEXT("AM");
	int32 Hour12 = Hour24 % 12;
	if (Hour12 == 0) { Hour12 = 12; }
	return FString::Printf(TEXT("%d:%02d %s"), Hour12, Minutes, Suffix);
}

void UDimensionShiftSubsystem::NotifyZombieKilled(UWorld* World, const FVector& CombatDeathLocation)
{
	if (!World || !World->IsGameWorld())
	{
		return;
	}

	++ZombieKillsForCivilianBodies;
	if (ZombieKillsForCivilianBodies % 2 != 0)
	{
		return;
	}

	EnsureFarmLevelLoaded(World);

	const FVector BaseFarmPos = CombatDeathLocation + FarmWorldOffset;
	FVector SpawnLoc = BaseFarmPos;
	bool bFoundGround = false;

	FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(DeadCivilianGroundTrace), false);

	// Try up to 6 random offsets around the mirrored kill location to land cleanly on Farm terrain
	for (int32 Attempt = 0; Attempt < 6; ++Attempt)
	{
		const float AngleRad = FMath::FRandRange(0.0f, 2.0f * PI);
		const float Radius = FMath::FRandRange(140.0f, 440.0f);
		const FVector CandidateXY(
			BaseFarmPos.X + FMath::Cos(AngleRad) * Radius,
			BaseFarmPos.Y + FMath::Sin(AngleRad) * Radius,
			BaseFarmPos.Z
		);

		FHitResult GroundHit;
		const FVector TraceStart(CandidateXY.X, CandidateXY.Y, BaseFarmPos.Z + 600.0f);
		const FVector TraceEnd(CandidateXY.X, CandidateXY.Y, BaseFarmPos.Z - 1400.0f);
		if (World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_WorldStatic, TraceParams))
		{
			SpawnLoc = GroundHit.ImpactPoint;
			bFoundGround = true;
			break;
		}
	}

	if (!bFoundGround)
	{
		FHitResult FallbackHit;
		if (World->LineTraceSingleByChannel(FallbackHit, BaseFarmPos + FVector(0.0f, 0.0f, 600.0f), BaseFarmPos - FVector(0.0f, 0.0f, 1400.0f), ECC_WorldStatic, TraceParams))
		{
			SpawnLoc = FallbackHit.ImpactPoint;
		}
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FRotator RandomYaw(0.0f, FMath::FRandRange(0.0f, 360.0f), 0.0f);
	if (ADeadCivilianBody* Body = World->SpawnActor<ADeadCivilianBody>(ADeadCivilianBody::StaticClass(), SpawnLoc, RandomYaw, SpawnParams))
	{
		UE_LOG(LogGameJam_Shift_2026, Log, TEXT("UDimensionShiftSubsystem: Spawned dead civilian body #%d in Farm at %s (from Combat kill at %s)."),
			ZombieKillsForCivilianBodies / 2, *SpawnLoc.ToString(), *CombatDeathLocation.ToString());
	}
}
