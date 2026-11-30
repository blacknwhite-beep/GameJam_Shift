// Copyright GameJam Shift 2026. All Rights Reserved.

#include "Variant_Shooter/AI/ZombieEnemy.h"
#include "Variant_Shooter/AI/ZombieAnimInstance.h"
#include "AIController.h"
#include "Navigation/PathFollowingComponent.h"
#include "DimensionShiftSubsystem.h"
#include "Farming/FarmPlotBase.h"
#include "ShooterGameMode.h"
#include "EngineUtils.h"
#include "Animation/AnimSequence.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Sound/SoundBase.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "TimerManager.h"

AZombieEnemy::AZombieEnemy()
{
	PrimaryActorTick.bCanEverTick = true;
	WeaponClass = nullptr;
	CurrentHP = 100.0f;
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = AAIController::StaticClass();

	if (UCapsuleComponent* Cap = GetCapsuleComponent())
	{
		Cap->SetCapsuleSize(34.0f, 90.0f);
		// The capsule is for movement/AI only. Bullet and visibility traces must reach the
		// actual skeletal mesh so shots beside/above the head cannot hit an oversized capsule.
		Cap->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
		Cap->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Ignore);
		if (UCameraComponent* FPCam = GetFirstPersonCameraComponent())
		{
			FPCam->SetupAttachment(Cap);
		}
	}

	if (USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		// Query-only mesh collision keeps movement on the capsule while giving projectiles
		// and visibility traces the real per-bone hit surface. Ragdoll death replaces this
		// profile with the full physics ragdoll profile later.
		SkelMesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		SkelMesh->SetCollisionObjectType(ECC_PhysicsBody);
		SkelMesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		SkelMesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		SkelMesh->SetCollisionResponseToChannel(ECC_GameTraceChannel1, ECR_Block);
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = ZombieMoveSpeed;
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = false;
		MoveComp->RotationRate = FRotator(0.0f, 540.0f, 0.0f);
	}
	bUseControllerRotationYaw = false;
}

void AZombieEnemy::BeginPlay()
{
	Super::BeginPlay();

	const float HalfHeight = GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.0f;

	// Snap zombie cleanly onto solid floor so it never spawns floating
	if (UWorld* World = GetWorld())
	{
		FHitResult GroundHit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ZombieGroundSnap), false);
		Params.AddIgnoredActor(this);
		const FVector Loc = GetActorLocation();
		if (World->LineTraceSingleByChannel(GroundHit, Loc + FVector(0.0f, 0.0f, 200.0f), Loc - FVector(0.0f, 0.0f, 600.0f), ECC_WorldStatic, Params))
		{
			SetActorLocation(FVector(Loc.X, Loc.Y, GroundHit.ImpactPoint.Z + HalfHeight));
		}
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = ZombieMoveSpeed;
		MoveComp->bOrientRotationToMovement = false;
		MoveComp->bUseControllerDesiredRotation = false;
		MoveComp->SetMovementMode(MOVE_Walking);
	}

	// Ground feet at the exact bottom of the capsule and align mesh forward
	if (USkeletalMeshComponent* SkelMesh = GetMesh())
	{
		SkelMesh->SetRelativeLocation(FVector(0.0f, 0.0f, -HalfHeight));
		SkelMesh->SetRelativeRotation(FRotator(0.0f, MeshYawOffset, 0.0f));
		SkelMesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		SkelMesh->SetAnimInstanceClass(UZombieAnimInstance::StaticClass());

		ZombieWoundMIDs.Reset();
		const int32 NumMats = SkelMesh->GetNumMaterials();
		for (int32 i = 0; i < NumMats; ++i)
		{
			UMaterialInterface* BaseMat = ZombieSkinMaterial ? ZombieSkinMaterial.Get() : SkelMesh->GetMaterial(i);
			if (BaseMat)
			{
				if (UMaterialInstanceDynamic* WoundMID = SkelMesh->CreateDynamicMaterialInstance(i, BaseMat))
				{
					ZombieWoundMIDs.Add(WoundMID);
				}
			}
		}
	}

	// Lazily fall back to the imported Zombie animations if not already set on the Blueprint
	if (!IdleAnim)   { IdleAnim = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Dev_Blueprint/Characters/Zombie/Animations/Anim_Zombie_idle1.Anim_Zombie_idle1")); }
	if (!WalkAnim)   { WalkAnim = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Dev_Blueprint/Characters/Zombie/Animations/Anim_Zombie_walk.Anim_Zombie_walk")); }
	if (!RunAnim)    { RunAnim = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Dev_Blueprint/Characters/Zombie/Animations/Anim_Zombie_run.Anim_Zombie_run")); }
	if (!AttackAnim) { AttackAnim = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Dev_Blueprint/Characters/Zombie/Animations/Anim_Zombie_atack1.Anim_Zombie_atack1")); }
	if (!DeathAnim)  { DeathAnim = LoadObject<UAnimSequence>(nullptr, TEXT("/Game/Dev_Blueprint/Characters/Zombie/Animations/Anim_Zombie_death1.Anim_Zombie_death1")); }

	if (UZombieAnimInstance* ZAnim = GetZombieAnimInstance())
	{
		if (IdleAnim)
		{
			ZAnim->PlayZombieSequence(IdleAnim, true, 1.0f);
			CurrentLoopAnim = IdleAnim;
		}
	}
}

UZombieAnimInstance* AZombieEnemy::GetZombieAnimInstance() const
{
	return GetMesh() ? Cast<UZombieAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr;
}

void AZombieEnemy::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (bIsDead)
	{
		// Explosion ragdolls are owned by Chaos; do not animate/settle them flat.
		if (!bExplosionDeath && bIsCrawling && GetMesh())
		{
			const FVector DeadTargetLoc(-65.0f, 0.0f, -30.0f);
			const FRotator DeadTargetRot(0.0f, MeshYawOffset, 82.0f);
			GetMesh()->SetRelativeLocation(FMath::VInterpTo(GetMesh()->GetRelativeLocation(), DeadTargetLoc, DeltaTime, 7.5f));
			GetMesh()->SetRelativeRotation(FMath::RInterpTo(GetMesh()->GetRelativeRotation(), DeadTargetRot, DeltaTime, 7.5f));
		}
		return;
	}

	// Smoothly pitch the zombie belly-down onto the ground while crawling (after losing a leg)
	if (bIsCrawling && GetMesh())
	{
		CrawlBlendAlpha = FMath::Min(1.0f, CrawlBlendAlpha + DeltaTime * 3.8f);
		const float Smooth = FMath::InterpEaseOut(0.0f, 1.0f, CrawlBlendAlpha, 2.0f);
		const float GroundSpeed = GetVelocity().Size2D();
		if (GroundSpeed > 8.0f)
		{
			CrawlRockTime += DeltaTime * 6.5f;
		}
		const float SideRock = FMath::Sin(CrawlRockTime) * 6.5f * Smooth;
		const float TargetPitchRoll = 64.0f * Smooth;
		const float TargetMeshZ = FMath::Lerp(DefaultMeshRelativeZ, -12.0f, Smooth);
		const float TargetMeshX = -65.0f * Smooth;
		GetMesh()->SetRelativeLocation(FVector(TargetMeshX, 0.0f, TargetMeshZ));
		GetMesh()->SetRelativeRotation(FRotator(SideRock, MeshYawOffset, TargetPitchRoll));
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(World, 0);
	if (!PlayerPawn)
	{
		UpdateLocomotionAnimation();
		return;
	}

	// Pause cleanly if player shifted down into the Farm world or while the Start Menu is active (zombies roam instead of attacking)
	bool bStartMenuOpen = false;
	bool bIsNighttime = false;
	if (UGameInstance* GI = World->GetGameInstance())
	{
		if (UDimensionShiftSubsystem* Sub = GI->GetSubsystem<UDimensionShiftSubsystem>())
		{
			bStartMenuOpen = Sub->bIsStartMenuActive;
			bIsNighttime = Sub->IsNightWindow();
		}
	}

	if (bStartMenuOpen)
	{
		if (bCropPursuitActive)
		{
			StopAIMovement();
			bMemoryMoveIssued = false;
			bHasRoamTarget = false;
			NextRoamTime = World->GetTimeSeconds();
		}
		ClearCropTarget(false);
		bAwarePlayer = false;
		bCanSeePlayer = false;
		if (UZombieAnimInstance* ZAnim = GetZombieAnimInstance())
		{
			ZAnim->SetHeadLookAngles(!bHeadSevered && !bIsDead, bIsCrawling, 15.0f, 0.0f);
		}
		RoamAround(World->GetTimeSeconds());
		FaceVelocity(DeltaTime);
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			MoveComp->MaxWalkSpeed = ZombieMoveSpeed * RoamSpeedScale;
		}
		UpdateLocomotionAnimation();
		return;
	}

	if (PlayerPawn->GetActorLocation().Z < -10000.0f)
	{
		ClearCropTarget(false);
		StopAIMovement();
		bAwarePlayer = false;
		bCanSeePlayer = false;
		if (UZombieAnimInstance* ZAnim = GetZombieAnimInstance())
		{
			ZAnim->SetHeadLookAngles(false, bIsCrawling, 15.0f, 0.0f);
		}
		UpdateLocomotionAnimation();
		return;
	}

	// Update pre-finalization head look-at angles so the zombie's upper spine, neck, and head always crane up at the player!
	if (UZombieAnimInstance* ZAnim = GetZombieAnimInstance())
	{
		const FVector PlayerEyeWS = PlayerPawn->GetActorLocation() + FVector(0.0f, 0.0f, 52.0f);
		const FVector ZombieHeadApproxWS = GetActorLocation()
			+ GetActorForwardVector() * (bIsCrawling ? 45.0f : 15.0f)
			+ FVector(0.0f, 0.0f, bIsCrawling ? 28.0f : 65.0f);
		const FVector LocalToPlayer = GetActorTransform().InverseTransformVectorNoScale(PlayerEyeWS - ZombieHeadApproxWS);
		const float ForwardDist = FMath::Max(35.0f, LocalToPlayer.X);
		const float HorizDist = FMath::Max(45.0f, FVector2D(ForwardDist, LocalToPlayer.Y).Size());
		const float DesiredYawDeg = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(LocalToPlayer.Y, ForwardDist)), -65.0f, 65.0f);
		const float DesiredPitchDeg = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(LocalToPlayer.Z, HorizDist)), bIsCrawling ? 8.0f : -30.0f, 55.0f);
		ZAnim->SetHeadLookAngles(!bHeadSevered && !bIsDead, bIsCrawling, DesiredPitchDeg, DesiredYawDeg);
	}

	const float Now = World->GetTimeSeconds();
	const FVector MyLoc = GetActorLocation();
	const FVector PlayerLoc = PlayerPawn->GetActorLocation();
	const float DistToPlayer = FVector::Dist(MyLoc, PlayerLoc);

	// During Nighttime ONLY, find the nearest living mirrored crop in the Combat world so zombies attack planted crops as well as the player!
	AFarmPlotBase* TargetCrop = nullptr;
	float DistToCrop = FLT_MAX;
	if (bIsNighttime)
	{
		for (TActorIterator<AFarmPlotBase> It(World); It; ++It)
		{
			AFarmPlotBase* Plot = *It;
			if (!IsValid(Plot) || !Plot->IsCombatWorldPlot() || !Plot->HasLivingCrop())
			{
				continue;
			}
			if (Plot == UnreachableCropTarget.Get() && Now < UnreachableCropUntil)
			{
				continue;
			}
			const float D = FVector::Dist2D(MyLoc, Plot->GetActorLocation());
			if (D < 3600.0f && D < DistToCrop)
			{
				DistToCrop = D;
				TargetCrop = Plot;
			}
		}
	}

	bCanSeePlayer = CanSeePlayer(PlayerPawn);
	if (bCanSeePlayer)
	{
		bAwarePlayer = true;
		bMemoryMoveIssued = false;
		LastSeenTime = Now;
		LastKnownPlayerLocation = PlayerLoc;
	}
	else if (bAwarePlayer && Now - LastSeenTime > LoseSightDelay)
	{
		bAwarePlayer = false;
		bHasRoamTarget = false;
		NextRoamTime = Now + RoamPauseSeconds;
		StopAIMovement();
	}

	// Choose between attacking the Player vs attacking a planted Crop at night:
	// - If the player is close (< 450 cm) or closer than the crop, prioritize the player;
	// - Otherwise, during nighttime, charge and attack the nearest living planted crop!
	const bool bTargetCropThisTick = (bIsNighttime && TargetCrop != nullptr)
		&& (!bCanSeePlayer || (DistToPlayer > 450.0f && DistToCrop < DistToPlayer * 0.90f));

	if (!bTargetCropThisTick)
	{
		if (bCropPursuitActive)
		{
			// Abandon the old crop path and make sure player investigation or roaming
			// issues a replacement request this tick instead of following a stale path.
			StopAIMovement();
			bMemoryMoveIssued = false;
			bHasRoamTarget = false;
			NextRoamTime = Now;
		}
		ClearCropTarget(false);
	}

	if (bTargetCropThisTick)
	{
		PursueCrop(TargetCrop, Now, DeltaTime);
	}
	else if (bCanSeePlayer)
	{
		// Turn smoothly to face the player, then chase or attack while in line of sight
		const FVector ToPlayer2D = (PlayerLoc - MyLoc).GetSafeNormal2D();
		if (!ToPlayer2D.IsNearlyZero())
		{
			const FRotator DesiredRot(0.0f, ToPlayer2D.Rotation().Yaw, 0.0f);
			SetActorRotation(FMath::RInterpTo(GetActorRotation(), DesiredRot, DeltaTime, 12.0f));
		}

		StopAIMovement();
		if (DistToPlayer <= MeleeRange)
		{
			if (Now - LastAttackTime >= AttackCooldown)
			{
				LastAttackTime = Now;
				PerformMeleeAttack(PlayerPawn);
			}
		}
		else
		{
			AddMovementInput(ToPlayer2D, 1.0f);
		}
	}
	else if (bAwarePlayer)
	{
		// Lost sight: investigate the last place the player was seen (with direct fallback steering if NavMesh pathing stalls)
		if (!bMemoryMoveIssued)
		{
			if (AAIController* AICon = Cast<AAIController>(GetController()))
			{
				AICon->MoveToLocation(LastKnownPlayerLocation, 80.0f);
			}
			bMemoryMoveIssued = true;
		}
		if (GetVelocity().Size2D() < 20.0f && FVector::Dist2D(MyLoc, LastKnownPlayerLocation) > 90.0f)
		{
			AddMovementInput((LastKnownPlayerLocation - MyLoc).GetSafeNormal2D(), 1.0f);
		}
		FaceVelocity(DeltaTime);
	}
	else
	{
		RoamAround(Now);
		if (bHasRoamTarget && GetVelocity().Size2D() < 15.0f && FVector::Dist2D(MyLoc, RoamTarget) > 90.0f)
		{
			AddMovementInput((RoamTarget - MyLoc).GetSafeNormal2D(), 1.0f);
		}
		FaceVelocity(DeltaTime);
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		const bool bChasing = bAwarePlayer || bTargetCropThisTick;
		MoveComp->MaxWalkSpeed = bChasing ? ZombieMoveSpeed : ZombieMoveSpeed * RoamSpeedScale;
	}

	UpdateLocomotionAnimation();
}

bool AZombieEnemy::CanSeePlayer(const APawn* PlayerPawn) const
{
	UWorld* World = GetWorld();
	if (!World || !PlayerPawn)
	{
		return false;
	}

	const FVector EyeLoc = GetActorLocation() + FVector(0.0f, 0.0f, 75.0f);
	const FVector TargetLoc = PlayerPawn->GetActorLocation() + FVector(0.0f, 0.0f, 65.0f);
	const FVector ToTarget = TargetLoc - EyeLoc;
	const float Dist = ToTarget.Size();

	const float EffectiveRange = bUseRunAnim ? FMath::Max(DetectionRange, 3200.0f) : DetectionRange;
	if (Dist > EffectiveRange)
	{
		return false;
	}

	// Within close/mid-range (1650 cm for fast sprinters, 1150 cm for shamblers), zombies hear/smell the player in 360 deg!
	const float HearingRadius = bUseRunAnim ? 1650.0f : 1150.0f;
	if (Dist > HearingRadius)
	{
		const FVector Forward2D = GetActorForwardVector().GetSafeNormal2D();
		const FVector ToTarget2D = ToTarget.GetSafeNormal2D();
		const float EffectiveHalfAngle = bUseRunAnim ? FMath::Max(SightHalfAngle, 105.0f) : SightHalfAngle;
		if (FVector::DotProduct(Forward2D, ToTarget2D) < FMath::Cos(FMath::DegreesToRadians(EffectiveHalfAngle)))
		{
			return false;
		}
	}

	// Within 900 cm, zombies always lock onto the player even around low fences/bushes
	if (Dist <= 900.0f)
	{
		return true;
	}

	// Trace only solid WorldStatic walls/buildings at upper-head height (Z+110) so low fences & Cozy Nature bushes never blind zombies!
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ZombieSightTrace), false);
	Params.AddIgnoredActor(this);
	Params.AddIgnoredActor(PlayerPawn);
	const FVector HighEye = GetActorLocation() + FVector(0.0f, 0.0f, 110.0f);
	const FVector HighTarget = PlayerPawn->GetActorLocation() + FVector(0.0f, 0.0f, 110.0f);
	if (World->LineTraceSingleByChannel(Hit, HighEye, HighTarget, ECC_WorldStatic, Params))
	{
		// Only block sight if the obstacle is tall/solid (like the Barn or Farmhouse), not a small tree branch
		if (Hit.GetActor() && Hit.GetActor()->GetName().Contains(TEXT("Barn")))
		{
			return false;
		}
	}
	return true;
}

void AZombieEnemy::RoamAround(float Now)
{
	AAIController* AICon = Cast<AAIController>(GetController());
	UWorld* World = GetWorld();
	if (!AICon || !World)
	{
		return;
	}

	if (bHasRoamTarget)
	{
		const bool bArrived = FVector::Dist2D(GetActorLocation(), RoamTarget) < 90.0f;
		const bool bTimedOut = Now - RoamTargetSetTime > 8.0f;
		if (bArrived || bTimedOut)
		{
			bHasRoamTarget = false;
			NextRoamTime = Now + RoamPauseSeconds;
			AICon->StopMovement();
		}
		return;
	}

	if (Now < NextRoamTime)
	{
		return;
	}

	if (UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World))
	{
		FNavLocation NavLoc;
		if (NavSys->GetRandomReachablePointInRadius(GetActorLocation(), RoamRadius, NavLoc))
		{
			RoamTarget = NavLoc.Location;
			RoamTargetSetTime = Now;
			bHasRoamTarget = true;
			AICon->MoveToLocation(RoamTarget, 60.0f);
			return;
		}
	}

	// Direct fallback roam point if NavMesh is still generating
	const float Angle = FMath::FRandRange(0.0f, 2.0f * PI);
	const float Dist = FMath::FRandRange(300.0f, 750.0f);
	RoamTarget = GetActorLocation() + FVector(FMath::Cos(Angle) * Dist, FMath::Sin(Angle) * Dist, 0.0f);
	RoamTargetSetTime = Now;
	bHasRoamTarget = true;
}

void AZombieEnemy::StopAIMovement()
{
	if (AAIController* AICon = Cast<AAIController>(GetController()))
	{
		AICon->StopMovement();
	}
}

void AZombieEnemy::ClearCropTarget(bool bStopMovement)
{
	CurrentCropTarget.Reset();
	bCropPursuitActive = false;
	bCropMoveIssued = false;
	CropMoveIssuedTime = 0.0f;
	NextCropMoveRetryTime = 0.0f;
	CropMoveFailureCount = 0;
	CropPathStallCount = 0;
	if (bStopMovement)
	{
		StopAIMovement();
	}
}

void AZombieEnemy::PursueCrop(AFarmPlotBase* TargetCrop, float Now, float DeltaTime)
{
	if (!IsValid(TargetCrop))
	{
		ClearCropTarget(true);
		return;
	}

	bCropPursuitActive = true;
	const FVector MyLoc = GetActorLocation();
	const FVector CropLoc = TargetCrop->GetActorLocation();
	const FVector ToCrop2D = (CropLoc - MyLoc).GetSafeNormal2D();
	if (!ToCrop2D.IsNearlyZero())
	{
		const FRotator DesiredRot(0.0f, ToCrop2D.Rotation().Yaw, 0.0f);
		SetActorRotation(FMath::RInterpTo(GetActorRotation(), DesiredRot, DeltaTime, 12.0f));
	}

	const float CropAttackRange = FMath::Max(MeleeRange, 155.0f);
	const float CropDist2D = FVector::Dist2D(MyLoc, CropLoc);
	if (CropDist2D <= CropAttackRange)
	{
		// Stay latched onto this crop while attacking. If it is destroyed, the next
		// tick can detect that crop pursuit was active and cleanly resume roaming.
		StopAIMovement();
		bCropMoveIssued = false;
		CropMoveIssuedTime = 0.0f;
		NextCropMoveRetryTime = 0.0f;
		CropMoveFailureCount = 0;
		CropPathStallCount = 0;
		if (Now - LastAttackTime >= AttackCooldown)
		{
			LastAttackTime = Now;
			PerformMeleeAttack(TargetCrop);
		}
		return;
	}

	AAIController* AICon = Cast<AAIController>(GetController());
	if (!AICon)
	{
		// Preserve movement for malformed/spawn-edge cases that somehow lack a controller.
		AddMovementInput(ToCrop2D, 1.0f);
		return;
	}

	if (CurrentCropTarget.Get() != TargetCrop)
	{
		CurrentCropTarget = TargetCrop;
		bCropMoveIssued = false;
		CropMoveIssuedTime = 0.0f;
		NextCropMoveRetryTime = 0.0f;
		CropMoveFailureCount = 0;
		CropPathStallCount = 0;
	}

	if (bCropMoveIssued)
	{
		const EPathFollowingStatus::Type MoveStatus = AICon->GetMoveStatus();
		const bool bStalled = Now - CropMoveIssuedTime > 2.0f && GetVelocity().Size2D() < 15.0f;
		if (MoveStatus == EPathFollowingStatus::Moving && GetVelocity().Size2D() > 30.0f)
		{
			CropPathStallCount = 0;
			return;
		}
		if (MoveStatus == EPathFollowingStatus::Idle || bStalled)
		{
			// The path ended or stalled before melee range. Repath after a short delay
			// instead of steering directly into the fence/prop that blocked it.
			++CropPathStallCount;
			bCropMoveIssued = false;
			if (CropPathStallCount >= 2)
			{
				UnreachableCropTarget = TargetCrop;
				UnreachableCropUntil = Now + 8.0f;
				bMemoryMoveIssued = false;
				bHasRoamTarget = false;
				NextRoamTime = Now;
				ClearCropTarget(true);
				return;
			}
			NextCropMoveRetryTime = Now + (bStalled ? 1.0f : 0.25f);
			return;
		}

		// Waiting/Moving: let the existing path continue. Reissuing MoveToActor every
		// tick would abort the path and prevent the zombie from ever rounding a corner.
		return;
	}

	if (Now < NextCropMoveRetryTime)
	{
		return;
	}

	// Stop comfortably inside melee range. The plot's solid InteractionBox still
	// stops the capsule at about 114 cm, while attack range is 155..165 cm.
	const float AcceptanceRadius = FMath::Clamp(CropAttackRange - 50.0f, 80.0f, FMath::Max(80.0f, CropAttackRange - 20.0f));
	const EPathFollowingRequestResult::Type MoveResult = AICon->MoveToActor(
		TargetCrop, AcceptanceRadius, true, true, true, nullptr, false);
	bCropMoveIssued = true;
	CropMoveIssuedTime = Now;

	if (MoveResult == EPathFollowingRequestResult::Failed)
	{
		++CropMoveFailureCount;
		CropPathStallCount = 0;
		bCropMoveIssued = false;
		NextCropMoveRetryTime = Now + 2.0f;

		if (CropMoveFailureCount >= 2)
		{
			// Temporarily ignore a crop the navmesh cannot reach so the zombie picks
			// another living crop or resumes roaming instead of parking at a fence.
			UnreachableCropTarget = TargetCrop;
			UnreachableCropUntil = Now + 8.0f;
			bMemoryMoveIssued = false;
			bHasRoamTarget = false;
			NextRoamTime = Now;
			ClearCropTarget(true);
		}
	}
	else
	{
		CropMoveFailureCount = 0;
	}
}

void AZombieEnemy::FaceVelocity(float DeltaTime)
{
	const FVector Vel2D = GetVelocity().GetSafeNormal2D();
	if (Vel2D.IsNearlyZero())
	{
		return;
	}

	const FRotator DesiredRot(0.0f, Vel2D.Rotation().Yaw, 0.0f);
	SetActorRotation(FMath::RInterpTo(GetActorRotation(), DesiredRot, DeltaTime, 6.0f));
}

void AZombieEnemy::UpdateLocomotionAnimation()
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	UWorld* World = GetWorld();
	if (!SkelMesh || !World)
	{
		return;
	}

	// Let one-shot melee attack animation finish before resuming idle/walk/run
	if (World->GetTimeSeconds() < ActionAnimEndTime)
	{
		return;
	}

	const float Speed2D = GetVelocity().Size2D();
	UAnimSequence* TargetAnim = IdleAnim;
	float TargetPlayRate = 1.0f;

	if (Speed2D > 15.0f)
	{
		TargetAnim = (bUseRunAnim && RunAnim) ? RunAnim : WalkAnim;
		if (ReferenceAnimSpeed > 1.0f)
		{
			TargetPlayRate = FMath::Clamp(Speed2D / ReferenceAnimSpeed, 0.55f, 1.85f);
		}
	}

	if (UZombieAnimInstance* ZAnim = GetZombieAnimInstance())
	{
		if (TargetAnim && TargetAnim != CurrentLoopAnim)
		{
			ZAnim->PlayZombieSequence(TargetAnim, true, CurrentLocoPlayRate);
			CurrentLoopAnim = TargetAnim;
		}
		CurrentLocoPlayRate = FMath::FInterpTo(CurrentLocoPlayRate, TargetPlayRate, World->GetDeltaSeconds(), 8.0f);
		ZAnim->SetZombiePlayRate(CurrentLocoPlayRate);
	}
}

void AZombieEnemy::PerformMeleeAttack(AActor* TargetActor)
{
	if (!TargetActor || bIsDead)
	{
		return;
	}

	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->StopMovementImmediately();
	}

	if (AttackAnim)
	{
		if (UZombieAnimInstance* ZAnim = GetZombieAnimInstance())
		{
			ZAnim->PlayZombieSequence(AttackAnim, false, 1.4f);
			CurrentLoopAnim = nullptr;
			ActionAnimEndTime = GetWorld()->GetTimeSeconds() + FMath::Min(1.05f, AttackAnim->GetPlayLength() / 1.4f);
		}
	}

	if (USoundBase* BiteHitSnd = LoadObject<USoundBase>(nullptr, TEXT("/Game/Dev_Blueprint/Audio/SFX_ZombieBiteHit.SFX_ZombieBiteHit")))
	{
		UGameplayStatics::PlaySound2D(this, BiteHitSnd, 1.0f, FMath::FRandRange(0.95f, 1.06f));
	}
	else if (AttackGroanSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, AttackGroanSound, GetActorLocation());
	}

	if (AFarmPlotBase* TargetCrop = Cast<AFarmPlotBase>(TargetActor))
	{
		// Kill planted crops in 5 to 6 zombie hits (100 MaxCropHealth / 17..20 damage per hit)
		const float CropHitDamage = FMath::FRandRange(17.0f, 20.0f);
		TargetCrop->ReceiveZombieAttack(CropHitDamage);
	}
	else
	{
		UGameplayStatics::ApplyDamage(TargetActor, MeleeDamage, GetController(), this, nullptr);
	}
}

void AZombieEnemy::Die()
{
	if (bIsDead)
	{
		return;
	}

	if (UGameInstance* GI = GetGameInstance())
	{
		if (UDimensionShiftSubsystem* Subsystem = GI->GetSubsystem<UDimensionShiftSubsystem>())
		{
			if (KillGoldReward > 0)
			{
				Subsystem->AddGold(KillGoldReward);
			}
			Subsystem->NotifyZombieKilled(GetWorld(), GetActorLocation());
		}
	}

	if (bExplosionDeath && GetMesh())
	{
		// Let the shared NPC death path handle score, delegate, capsule/movement shutdown
		// and ragdoll activation. This intentionally bypasses wound/dismember/death-anim logic.
		DeferredDestructionTime = FMath::Max(DeferredDestructionTime, 8.0f);
		CurrentLoopAnim = nullptr;
		ClearCropTarget(false);

		TArray<UBoxComponent*> HitBoxes;
		GetComponents<UBoxComponent>(HitBoxes);
		for (UBoxComponent* Box : HitBoxes)
		{
			if (Box)
			{
				Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
		}

		Super::Die();

		if (USkeletalMeshComponent* ZombieMesh = GetMesh())
		{
			ZombieMesh->SetPhysicsLinearVelocity(PendingExplosionLaunchVelocity, false);
			ZombieMesh->SetPhysicsAngularVelocityInDegrees(PendingExplosionSpinVelocity, false);

			const FName ImpulseBone = ZombieMesh->DoesSocketExist(FName("Zombie_Spine")) ? FName("Zombie_Spine") : NAME_None;
			const FVector ImpulseLocation = ImpulseBone != NAME_None
				? ZombieMesh->GetSocketLocation(ImpulseBone)
				: GetActorLocation() + FVector(0.0f, 0.0f, 60.0f);
			ZombieMesh->AddImpulseAtLocation(PendingExplosionLaunchVelocity * 24.0f, ImpulseLocation, ImpulseBone);
		}
		return;
	}

	if (GetMesh() && (bIsCrawling || DeathAnim))
	{
		bIsDead = true;
		ClearCropTarget(false);
		StopAIMovement();
		Tags.Add(DeathTag);
		OnPawnDeath.Broadcast();

		if (AShooterGameMode* GM = Cast<AShooterGameMode>(GetWorld()->GetAuthGameMode()))
		{
			GM->IncrementTeamScore(TeamByte);
		}

		const float HalfHeight = GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : (bIsCrawling ? 36.0f : 90.0f);

		if (UCapsuleComponent* Cap = GetCapsuleComponent())
		{
			Cap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		TArray<UBoxComponent*> HitBoxes;
		GetComponents<UBoxComponent>(HitBoxes);
		for (UBoxComponent* Box : HitBoxes)
		{
			if (Box)
			{
				Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			}
		}
		if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
		{
			MoveComp->StopMovementImmediately();
			MoveComp->StopActiveMovement();
			MoveComp->DisableMovement();
		}

		// Snap actor directly onto solid ground so dying zombies (crawling or standing) never float in mid-air
		if (UWorld* World = GetWorld())
		{
			FHitResult GroundHit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ZombieDeathGroundSnap), false);
			Params.AddIgnoredActor(this);
			const FVector Loc = GetActorLocation();
			if (World->LineTraceSingleByChannel(GroundHit, Loc + FVector(0.0f, 0.0f, 60.0f), Loc - FVector(0.0f, 0.0f, 400.0f), ECC_WorldStatic, Params))
			{
				SetActorLocation(FVector(Loc.X, Loc.Y, GroundHit.ImpactPoint.Z + HalfHeight));
			}
		}

		if (UZombieAnimInstance* ZAnim = GetZombieAnimInstance())
		{
			ZAnim->SetHeadLookAngles(false, bIsCrawling, 0.0f, 0.0f);
			if (bIsCrawling)
			{
				// Do NOT play standing vertical DeathAnim when already crawling on the ground!
				// Freeze limb crawl cycle while Evaluate slumps the head/chest down and Tick settles the body flat at Roll=82 deg.
				ZAnim->SetZombiePlayRate(0.0f);
			}
			else if (DeathAnim)
			{
				GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, -HalfHeight));
				GetMesh()->SetRelativeRotation(FRotator(0.0f, MeshYawOffset, 0.0f));
				ZAnim->PlayZombieSequence(DeathAnim, false, DeathPlayRate);
			}
		}
		CurrentLoopAnim = nullptr;

		GetWorld()->GetTimerManager().SetTimer(DeathTimer, this, &AZombieEnemy::DeferredDestruction, DeferredDestructionTime, false);
		return;
	}

	Super::Die();
}

void AZombieEnemy::KillByExplosion(const FVector& LaunchVelocity, const FVector& SpinVelocity)
{
	if (bIsDead)
	{
		return;
	}

	bExplosionDeath = true;
	PendingExplosionLaunchVelocity = LaunchVelocity;
	PendingExplosionSpinVelocity = SpinVelocity;
	CurrentHP = 0.0f;
	Die();
}

void AZombieEnemy::ApplyBulletWound(const FVector& WorldHitLocation, const FVector& ShotDirection)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 1. Tom Looman 3D Character Wound Shader Mask:
	// Store the hit offset relative to ActorLocation (matches WorldPosition - ActorPositionWS in M_ZombieMaster)
	const FVector LocalHitOffset = WorldHitLocation - GetActorLocation();
	const float WoundRadius = FMath::FRandRange(22.0f, 30.0f);
	const int32 SlotIdx = NextWoundSlotIndex % 4;
	NextWoundSlotIndex = (NextWoundSlotIndex + 1) % 4;

	const FName PosParamName(*FString::Printf(TEXT("HitPosition%d"), SlotIdx));
	const FName ActiveParamName(*FString::Printf(TEXT("HitActive%d"), SlotIdx));
	const FLinearColor WoundVec(LocalHitOffset.X, LocalHitOffset.Y, LocalHitOffset.Z, WoundRadius);

	for (UMaterialInstanceDynamic* MID : ZombieWoundMIDs)
	{
		if (MID)
		{
			MID->SetVectorParameterValue(PosParamName, WoundVec);
			MID->SetScalarParameterValue(ActiveParamName, 1.0f);
		}
	}

	// 2. Spawn Realistic Arterial Blood Droplet Burst & Ground Blood Splatter Pool
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Crops/Materials/M_CropBase.M_CropBase"));

	if (SphereMesh && BaseMat)
	{
		const FVector OutwardSprayDir = (-ShotDirection).GetSafeNormal();
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

		// Spawn 7 flying blood droplets with gravity arc
		for (int32 i = 0; i < 7; ++i)
		{
			AActor* DropActor = World->SpawnActor<AActor>(AActor::StaticClass(), WorldHitLocation, FRotator::ZeroRotator, Params);
			if (!DropActor)
			{
				continue;
			}

			UStaticMeshComponent* DropMesh = NewObject<UStaticMeshComponent>(DropActor, TEXT("BloodDropletMesh"));
			DropMesh->SetStaticMesh(SphereMesh);
			DropMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			DropMesh->SetCastShadow(false);
			const float DropScale = FMath::FRandRange(0.024f, 0.048f);
			DropMesh->SetWorldScale3D(FVector(DropScale, DropScale, DropScale * 1.35f));

			if (UMaterialInstanceDynamic* BloodMID = UMaterialInstanceDynamic::Create(BaseMat, DropActor))
			{
				BloodMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.26f, 0.006f, 0.006f, 1.0f));
				BloodMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.08f, 0.002f, 0.002f, 1.0f));
				DropMesh->SetMaterial(0, BloodMID);
			}

			DropMesh->RegisterComponent();
			DropActor->SetRootComponent(DropMesh);

			UProjectileMovementComponent* DropMove = NewObject<UProjectileMovementComponent>(DropActor, TEXT("BloodDropMove"));
			const FVector RandSpread = FVector(
				FMath::FRandRange(-0.55f, 0.55f),
				FMath::FRandRange(-0.55f, 0.55f),
				FMath::FRandRange(0.20f, 0.75f)
			);
			const FVector LaunchDir = (OutwardSprayDir * 0.65f + RandSpread).GetSafeNormal();
			const float Speed = FMath::FRandRange(180.0f, 420.0f);
			DropMove->Velocity = LaunchDir * Speed;
			DropMove->InitialSpeed = Speed;
			DropMove->MaxSpeed = 800.0f;
			DropMove->ProjectileGravityScale = 1.15f;
			DropMove->RegisterComponent();

			DropActor->SetLifeSpan(FMath::FRandRange(0.38f, 0.65f));
		}
	}

	// 3. Trace straight down to place a glossy crimson blood splatter pool on the floor under the bleeding zombie
	if (CylinderMesh && BaseMat)
	{
		FHitResult FloorHit;
		FCollisionQueryParams FloorParams(SCENE_QUERY_STAT(BloodFloorTrace), false);
		FloorParams.AddIgnoredActor(this);
		const FVector TraceStart = WorldHitLocation + FVector(FMath::FRandRange(-25.0f, 25.0f), FMath::FRandRange(-25.0f, 25.0f), 10.0f);
		if (World->LineTraceSingleByChannel(FloorHit, TraceStart, TraceStart - FVector(0.0f, 0.0f, 320.0f), ECC_WorldStatic, FloorParams))
		{
			FActorSpawnParameters PoolParams;
			PoolParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			AActor* PoolActor = World->SpawnActor<AActor>(AActor::StaticClass(), FloorHit.ImpactPoint + FVector(0.0f, 0.0f, 0.6f), FRotator(0.0f, FMath::FRandRange(0.0f, 360.0f), 0.0f), PoolParams);
			if (PoolActor)
			{
				UStaticMeshComponent* PoolMesh = NewObject<UStaticMeshComponent>(PoolActor, TEXT("BloodPoolMesh"));
				PoolMesh->SetStaticMesh(CylinderMesh);
				PoolMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				PoolMesh->SetCastShadow(false);
				const float PoolRadiusX = FMath::FRandRange(0.22f, 0.44f);
				const float PoolRadiusY = FMath::FRandRange(0.22f, 0.44f);
				PoolMesh->SetWorldScale3D(FVector(PoolRadiusX, PoolRadiusY, 0.008f));

				if (UMaterialInstanceDynamic* PoolMID = UMaterialInstanceDynamic::Create(BaseMat, PoolActor))
				{
					PoolMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.20f, 0.005f, 0.005f, 1.0f));
					PoolMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.04f, 0.001f, 0.001f, 1.0f));
					PoolMesh->SetMaterial(0, PoolMID);
				}

				PoolMesh->RegisterComponent();
				PoolActor->SetRootComponent(PoolMesh);
				PoolActor->SetLifeSpan(14.0f);
			}
		}
	}

	// 4. Evaluate CodeLikeMe-style limb dismemberment (Head -> instant kill, Arms -> fly off & keep chasing, Legs -> fly off & crawl!)
	TryDismemberAtHit(WorldHitLocation, ShotDirection);
}

void AZombieEnemy::TryDismemberAtHit(const FVector& WorldHitLocation, const FVector& ShotDirection)
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	if (!SkelMesh || bIsDead || WorldHitLocation.ContainsNaN())
	{
		return;
	}

	const FVector Dir = ShotDirection.GetSafeNormal();
	if (Dir.IsZero())
	{
		return;
	}

	// Recover the exact bone from the real skeletal mesh. The projectile API only passes
	// location/direction, so a short complex trace around the impact supplies Hit.BoneName.
	const FVector RayStart = WorldHitLocation - Dir * 8.0f;
	const FVector RayEnd = WorldHitLocation + Dir * 24.0f;
	FHitResult BoneHit;
	FCollisionQueryParams BoneTraceParams(SCENE_QUERY_STAT(ZombieBoneTrace), true);
	const bool bTracedMesh = SkelMesh->LineTraceComponent(BoneHit, RayStart, RayEnd, BoneTraceParams);

	enum class EHitZone : uint8
	{
		None,
		Head,
		LeftArm,
		RightArm,
		LeftLeg,
		RightLeg
	};

	auto ClassifyBone = [](FName Bone) -> EHitZone
	{
		if (Bone.IsNone())
		{
			return EHitZone::None;
		}
		const FString Name = Bone.ToString();
		if (Name == TEXT("Zombie_Head") || Name == TEXT("Zombie_Neck") ||
			Name == TEXT("head") || Name == TEXT("neck_01"))
		{
			return EHitZone::Head;
		}
		if (Name == TEXT("Zombie_LeftArm") || Name == TEXT("Zombie_LeftForeArm") ||
			Name == TEXT("Zombie_LeftHand") || Name == TEXT("Zombie_LeftShoulder"))
		{
			return EHitZone::LeftArm;
		}
		if (Name == TEXT("Zombie_RightArm") || Name == TEXT("Zombie_RightForeArm") ||
			Name == TEXT("Zombie_RightHand") || Name == TEXT("Zombie_RightShoulder"))
		{
			return EHitZone::RightArm;
		}
		if (Name == TEXT("Zombie_LeftUpLeg") || Name == TEXT("Zombie_LeftLeg") ||
			Name == TEXT("Zombie_LeftFoot"))
		{
			return EHitZone::LeftLeg;
		}
		if (Name == TEXT("Zombie_RightUpLeg") || Name == TEXT("Zombie_RightLeg") ||
			Name == TEXT("Zombie_RightFoot"))
		{
			return EHitZone::RightLeg;
		}
		return EHitZone::None;
	};

	struct FLimbCandidate
	{
		FName QueryBone;
		FName SeverBone;
		FName StumpBone;
		EHitZone Zone;
		bool bIsHead;
		bool bIsLeg;
		bool* bAlreadySevered;
	};

	const FLimbCandidate Candidates[] = {
		{ FName("Zombie_Head"),          FName("Zombie_Head"),          FName("Zombie_Neck"),          EHitZone::Head,     true,  false, &bHeadSevered },
		{ FName("Zombie_Neck"),          FName("Zombie_Head"),          FName("Zombie_Neck"),          EHitZone::Head,     true,  false, &bHeadSevered },
		{ FName("Zombie_LeftShoulder"),  FName("Zombie_LeftArm"),       FName("Zombie_LeftShoulder"),  EHitZone::LeftArm,  false, false, &bLeftArmSevered },
		{ FName("Zombie_LeftArm"),       FName("Zombie_LeftArm"),       FName("Zombie_LeftShoulder"),  EHitZone::LeftArm,  false, false, &bLeftArmSevered },
		{ FName("Zombie_LeftForeArm"),   FName("Zombie_LeftForeArm"),   FName("Zombie_LeftArm"),       EHitZone::LeftArm,  false, false, &bLeftArmSevered },
		{ FName("Zombie_LeftHand"),      FName("Zombie_LeftForeArm"),   FName("Zombie_LeftArm"),       EHitZone::LeftArm,  false, false, &bLeftArmSevered },
		{ FName("Zombie_RightShoulder"), FName("Zombie_RightArm"),      FName("Zombie_RightShoulder"), EHitZone::RightArm, false, false, &bRightArmSevered },
		{ FName("Zombie_RightArm"),      FName("Zombie_RightArm"),      FName("Zombie_RightShoulder"), EHitZone::RightArm, false, false, &bRightArmSevered },
		{ FName("Zombie_RightForeArm"),  FName("Zombie_RightForeArm"),  FName("Zombie_RightArm"),      EHitZone::RightArm, false, false, &bRightArmSevered },
		{ FName("Zombie_RightHand"),     FName("Zombie_RightForeArm"),  FName("Zombie_RightArm"),      EHitZone::RightArm, false, false, &bRightArmSevered },
		{ FName("Zombie_LeftUpLeg"),     FName("Zombie_LeftUpLeg"),     FName("Zombie_Spine"),         EHitZone::LeftLeg,  false, true,  &bLeftLegSevered },
		{ FName("Zombie_LeftLeg"),       FName("Zombie_LeftLeg"),       FName("Zombie_LeftUpLeg"),     EHitZone::LeftLeg,  false, true,  &bLeftLegSevered },
		{ FName("Zombie_LeftFoot"),      FName("Zombie_LeftLeg"),       FName("Zombie_LeftUpLeg"),     EHitZone::LeftLeg,  false, true,  &bLeftLegSevered },
		{ FName("Zombie_RightUpLeg"),    FName("Zombie_RightUpLeg"),    FName("Zombie_Spine"),        EHitZone::RightLeg, false, true,  &bRightLegSevered },
		{ FName("Zombie_RightLeg"),      FName("Zombie_RightLeg"),      FName("Zombie_RightUpLeg"),    EHitZone::RightLeg, false, true,  &bRightLegSevered },
		{ FName("Zombie_RightFoot"),     FName("Zombie_RightLeg"),      FName("Zombie_RightUpLeg"),    EHitZone::RightLeg, false, true,  &bRightLegSevered },
	};

	const FLimbCandidate* BestMatch = nullptr;
	const EHitZone TracedZone = bTracedMesh ? ClassifyBone(BoneHit.BoneName) : EHitZone::None;

	if (bTracedMesh && !BoneHit.BoneName.IsNone())
	{
		// A valid bone name is authoritative. Torso/pelvis/unknown bones deliberately map to
		// None and stop here: torso hits never fall through to a nearby limb candidate.
		if (TracedZone == EHitZone::None)
		{
			return;
		}

		for (const FLimbCandidate& C : Candidates)
		{
			if (C.Zone == TracedZone && C.QueryBone == BoneHit.BoneName && !*C.bAlreadySevered &&
				SkelMesh->GetBoneIndex(C.QueryBone) != INDEX_NONE)
			{
				BestMatch = &C;
				break;
			}
		}
	}
	else
	{
		// Fallback only when the trace supplied no usable bone. Require the impact to be tight
		// to both the bone and the shot ray; head/neck <=24 cm, arms/legs <=22 cm.
		float BestDist = FLT_MAX;
		for (const FLimbCandidate& C : Candidates)
		{
			if (*C.bAlreadySevered || SkelMesh->GetBoneIndex(C.QueryBone) == INDEX_NONE)
			{
				continue;
			}
			const float MaxDist = C.bIsHead ? 24.0f : 22.0f;
			const FVector BoneLoc = SkelMesh->GetBoneLocation(C.QueryBone);
			const float DistToImpact = FVector::Dist(WorldHitLocation, BoneLoc);
			const float DistToRay = FMath::PointDistToSegment(BoneLoc, RayStart, RayEnd);
			if (DistToImpact <= MaxDist && DistToRay <= MaxDist && DistToImpact < BestDist)
			{
				BestDist = DistToImpact;
				BestMatch = &C;
			}
		}
	}

	if (!BestMatch)
	{
		return;
	}

	*BestMatch->bAlreadySevered = true;
	DismemberLimb(BestMatch->SeverBone, BestMatch->StumpBone, BestMatch->bIsHead, BestMatch->bIsLeg, Dir);
}

void AZombieEnemy::DismemberLimb(FName SeverBone, FName StumpSocketBone, bool bIsHead, bool bIsLeg, const FVector& ShotDirection)
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	if (!SkelMesh || SkelMesh->GetBoneIndex(SeverBone) == INDEX_NONE ||
		SkelMesh->GetBoneIndex(StumpSocketBone) == INDEX_NONE)
	{
		return;
	}

	const FVector SeverWorldLoc = SkelMesh->GetBoneLocation(SeverBone);
	const FRotator SeverWorldRot = SkelMesh->GetSocketRotation(SeverBone);

	// 1. Cleanly hide the severed bone & terminate its child physics bodies (zero mesh stretching!)
	SkelMesh->HideBoneByName(SeverBone, PBO_Term);

	// 2. Cap the severed joint with a gory crimson flesh + pale bone stump
	AttachStumpCap(StumpSocketBone, bIsHead);

	// 3. Spawn a flying physics-simulating severed limb piece that tumbles across the ground
	SpawnSeveredLimbGib(SeverWorldLoc, SeverWorldRot, bIsHead, bIsLeg, ShotDirection);

	// 4. Play a wet crunch sound & alert the zombie to the player
	if (AttackGroanSound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, AttackGroanSound, SeverWorldLoc, 0.9f, bIsHead ? 1.35f : 0.85f);
	}
	bAwarePlayer = true;

	// 5. Apply CodeLikeMe-style behavioral consequence:
	//    - Head blown off -> instant fatal headshot!
	//    - Leg blown off  -> drop to the ground and crawl relentlessly toward the player!
	//    - Both arms off  -> keep chasing with weaker bite damage!
	if (bIsHead)
	{
		CurrentHP = 0.0f;
		Die();
	}
	else if (bIsLeg && !bIsCrawling)
	{
		EnterCrawlState();
	}
	else if (bLeftArmSevered && bRightArmSevered)
	{
		MeleeDamage = FMath::Max(6.0f, MeleeDamage * 0.5f);
	}
}

void AZombieEnemy::EnterCrawlState()
{
	if (bIsCrawling || bIsDead)
	{
		return;
	}

	bIsCrawling = true;
	CrawlBlendAlpha = 0.0f;
	CrawlRockTime = 0.0f;
	// Capsule height changed. Rebuild whichever navigation path was active without
	// leaving player-investigation or roam flags pointing at an aborted move.
	const bool bWasPursuingCrop = bCropPursuitActive;
	if (bWasPursuingCrop)
	{
		StopAIMovement();
	}
	ClearCropTarget(false);
	bMemoryMoveIssued = false;
	bHasRoamTarget = false;
	if (UWorld* World = GetWorld())
	{
		NextRoamTime = World->GetTimeSeconds();
	}

	if (GetMesh())
	{
		DefaultMeshRelativeZ = GetMesh()->GetRelativeLocation().Z;
	}

	// Lower collision capsule so the player must aim down at the crawling zombie, and snap to floor with zero pop
	if (UCapsuleComponent* Cap = GetCapsuleComponent())
	{
		Cap->SetCapsuleSize(34.0f, 36.0f, true);
		if (UWorld* World = GetWorld())
		{
			FHitResult GroundHit;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(ZombieCrawlGroundSnap), false);
			Params.AddIgnoredActor(this);
			const FVector Loc = GetActorLocation();
			if (World->LineTraceSingleByChannel(GroundHit, Loc + FVector(0.0f, 0.0f, 60.0f), Loc - FVector(0.0f, 0.0f, 400.0f), ECC_WorldStatic, Params))
			{
				SetActorLocation(FVector(Loc.X, Loc.Y, GroundHit.ImpactPoint.Z + 36.0f));
				DefaultMeshRelativeZ = -36.0f;
				if (GetMesh())
				{
					GetMesh()->SetRelativeLocation(FVector(0.0f, 0.0f, DefaultMeshRelativeZ));
				}
			}
		}

		// Attach a horizontal crawling-body hitbox covering the tilted mesh from legs (-66) through chest (+45) to raised head (+78, Z up to +68)
		// so shooting anywhere on the crawling zombie's head, torso, or legs registers cleanly instead of passing above/in front of the tiny capsule!
		UBoxComponent* CrawlHitbox = NewObject<UBoxComponent>(this, TEXT("CrawlHitbox"));
		if (CrawlHitbox)
		{
			CrawlHitbox->SetBoxExtent(FVector(72.0f, 38.0f, 48.0f));
			CrawlHitbox->SetRelativeLocation(FVector(6.0f, 0.0f, 20.0f));
			CrawlHitbox->SetCollisionObjectType(ECC_Pawn);
			CrawlHitbox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			CrawlHitbox->SetCollisionResponseToAllChannels(ECR_Block);
			CrawlHitbox->SetCollisionResponseToChannel(ECC_WorldStatic, ECR_Ignore);
			CrawlHitbox->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			CrawlHitbox->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
			CrawlHitbox->SetCanEverAffectNavigation(false);
			CrawlHitbox->CanCharacterStepUpOn = ECanBeCharacterBase::ECB_No;
			CrawlHitbox->SetupAttachment(Cap);
			CrawlHitbox->RegisterComponent();
		}
	}

	// Slow down to a relentless ground crawl (fast zombies keep a faster frantic crawl matched to WalkAnim reference speed!)
	ZombieMoveSpeed = FMath::Max(55.0f, ZombieMoveSpeed * 0.38f);
	bUseRunAnim = false;
	ReferenceAnimSpeed = 140.0f;
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->MaxWalkSpeed = ZombieMoveSpeed;
	}
}

void AZombieEnemy::AttachStumpCap(FName SocketBone, bool bIsHead)
{
	USkeletalMeshComponent* SkelMesh = GetMesh();
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Crops/Materials/M_CropBase.M_CropBase"));
	if (!SkelMesh || !SphereMesh || !BaseMat || SkelMesh->GetBoneIndex(SocketBone) == INDEX_NONE)
	{
		return;
	}

	UStaticMeshComponent* FleshCap = NewObject<UStaticMeshComponent>(this);
	FleshCap->SetStaticMesh(SphereMesh);
	FleshCap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FleshCap->SetCastShadow(false);
	const float CapScale = bIsHead ? 0.14f : 0.11f;
	FleshCap->SetRelativeScale3D(FVector(CapScale, CapScale, CapScale * 0.7f));
	if (UMaterialInstanceDynamic* FleshMID = UMaterialInstanceDynamic::Create(BaseMat, this))
	{
		FleshMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.28f, 0.008f, 0.008f, 1.0f));
		FleshMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.06f, 0.002f, 0.002f, 1.0f));
		FleshCap->SetMaterial(0, FleshMID);
	}
	FleshCap->SetupAttachment(SkelMesh, SocketBone);
	FleshCap->RegisterComponent();

	// Exposed pale bone tip poking slightly out of the crimson stump
	if (CylinderMesh)
	{
		UStaticMeshComponent* BoneTip = NewObject<UStaticMeshComponent>(this);
		BoneTip->SetStaticMesh(CylinderMesh);
		BoneTip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BoneTip->SetCastShadow(false);
		BoneTip->SetRelativeScale3D(FVector(0.032f, 0.032f, 0.09f));
		if (UMaterialInstanceDynamic* BoneMID = UMaterialInstanceDynamic::Create(BaseMat, this))
		{
			BoneMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.84f, 0.78f, 0.68f, 1.0f));
			BoneTip->SetMaterial(0, BoneMID);
		}
		BoneTip->SetupAttachment(FleshCap);
		BoneTip->RegisterComponent();
	}
}

void AZombieEnemy::SpawnSeveredLimbGib(const FVector& SpawnLoc, const FRotator& SpawnRot, bool bIsHead, bool bIsLeg, const FVector& ShotDirection)
{
	UWorld* World = GetWorld();
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Crops/Materials/M_CropBase.M_CropBase"));
	if (!BaseMat)
	{
		BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}
	if (!World || !SphereMesh || !CylinderMesh || !CubeMesh || !BaseMat)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// Base launch direction: along the bullet with a little upward pop and sideways scatter.
	const FVector Dir = ShotDirection.GetSafeNormal();
	const FVector UpLift = FVector(FMath::FRandRange(-0.2f, 0.2f), FMath::FRandRange(-0.2f, 0.2f), FMath::FRandRange(0.35f, 0.7f));
	const FVector LaunchDir = (Dir + UpLift).GetSafeNormal();

	// Spawns one physics-simulating chunk and returns its mesh so callers can layer extra effects.
	auto SpawnChunk = [&](UStaticMesh* ChunkMeshAsset, const FVector& Loc, const FRotator& Rot, const FVector& Scale,
	                      const FLinearColor& Color, const FVector& Velocity, const FVector& Spin, float Life)
	{
		AActor* Chunk = World->SpawnActor<AActor>(AActor::StaticClass(), Loc, Rot, Params);
		if (!Chunk)
		{
			return;
		}
		UStaticMeshComponent* Comp = NewObject<UStaticMeshComponent>(Chunk, TEXT("SeveredChunk"));
		Comp->SetStaticMesh(ChunkMeshAsset);
		Chunk->SetRootComponent(Comp);
		Comp->RegisterComponent();
		Comp->SetWorldScale3D(Scale);
		if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, Chunk))
		{
			MID->SetVectorParameterValue(TEXT("Color"), Color);
			MID->SetVectorParameterValue(TEXT("Emissive"), Color * 0.06f);
			Comp->SetMaterial(0, MID);
		}
		// AActor spawned without a root drops its requested location, so set it explicitly after root setup.
		Chunk->SetActorLocationAndRotation(Loc, Rot, false, nullptr, ETeleportType::TeleportPhysics);
		Comp->SetCollisionProfileName(TEXT("PhysicsActor"));
		Comp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Comp->SetCollisionObjectType(ECC_PhysicsBody);
		Comp->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		Comp->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
		Comp->SetSimulatePhysics(true);
		Comp->SetEnableGravity(true);
		Comp->SetLinearDamping(0.12f);
		Comp->SetAngularDamping(0.18f);
		Comp->SetPhysicsLinearVelocity(Velocity, false);
		Comp->SetPhysicsAngularVelocityInDegrees(Spin, false);
		Chunk->SetLifeSpan(Life);
	};

	const FLinearColor Flesh(0.24f, 0.26f, 0.17f, 1.0f);
	const FLinearColor Bone(0.72f, 0.68f, 0.55f, 1.0f);
	const FLinearColor Blood(0.35f, 0.015f, 0.012f, 1.0f);

	// 1. The main severed limb/head chunk — the big piece that flies off.
	const FVector MainScale = bIsHead
		? FVector(0.24f, 0.22f, 0.26f)
		: (bIsLeg ? FVector(0.15f, 0.15f, 0.52f) : FVector(0.12f, 0.12f, 0.44f));
	SpawnChunk(bIsHead ? SphereMesh : CylinderMesh, SpawnLoc, SpawnRot, MainScale, Flesh,
		LaunchDir * FMath::FRandRange(420.0f, 640.0f),
		FVector(FMath::FRandRange(-620.0f, 620.0f), FMath::FRandRange(-620.0f, 620.0f), FMath::FRandRange(-620.0f, 620.0f)),
		10.0f);

	// 2. A little exposed-bone shard for a messy, readable sever.
	SpawnChunk(CubeMesh, SpawnLoc + LaunchDir * 6.0f, SpawnRot, FVector(0.05f, 0.05f, 0.12f), Bone,
		LaunchDir * FMath::FRandRange(300.0f, 480.0f) + FVector(FMath::FRandRange(-120.0f, 120.0f), FMath::FRandRange(-120.0f, 120.0f), 120.0f),
		FVector(FMath::FRandRange(-900.0f, 900.0f), FMath::FRandRange(-900.0f, 900.0f), FMath::FRandRange(-900.0f, 900.0f)),
		10.0f);

	// 3. A spray of small gore/blood droplets that scatter and bounce for extra impact.
	UE_LOG(LogTemp, Warning, TEXT("[GIB] Spawned severed chunks at %s (head=%d leg=%d)"), *SpawnLoc.ToString(), bIsHead ? 1 : 0, bIsLeg ? 1 : 0);

	const int32 DropletCount = bIsHead ? 6 : 4;
	for (int32 i = 0; i < DropletCount; ++i)
	{
		const FVector Scatter(
			FMath::FRandRange(-0.55f, 0.55f),
			FMath::FRandRange(-0.55f, 0.55f),
			FMath::FRandRange(-0.1f, 0.75f));
		const FVector DropDir = (LaunchDir + Scatter).GetSafeNormal();
		SpawnChunk(SphereMesh, SpawnLoc + FVector(FMath::FRandRange(-8.0f, 8.0f), FMath::FRandRange(-8.0f, 8.0f), FMath::FRandRange(-8.0f, 8.0f)),
			FRotator::ZeroRotator,
			FVector(FMath::FRandRange(0.025f, 0.055f)),
			i % 3 == 0 ? Bone : Blood,
			DropDir * FMath::FRandRange(260.0f, 520.0f),
			FVector(FMath::FRandRange(-720.0f, 720.0f), FMath::FRandRange(-720.0f, 720.0f), FMath::FRandRange(-720.0f, 720.0f)),
			10.0f);
	}
}
