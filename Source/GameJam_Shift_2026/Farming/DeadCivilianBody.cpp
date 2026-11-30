// Copyright GameJam Shift 2026. All Rights Reserved.

#include "DeadCivilianBody.h"
#include "Components/SceneComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"

ADeadCivilianBody::ADeadCivilianBody()
{
	PrimaryActorTick.bCanEverTick = false;

	RootScene = CreateDefaultSubobject<USceneComponent>(TEXT("RootScene"));
	SetRootComponent(RootScene);

	BodyMesh = CreateDefaultSubobject<UPoseableMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(RootScene);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	BodyMesh->SetCastShadow(true);

	// Generous pickup hitbox covering the lying corpse for easy Right-Click pickup in Farm
	PickupBounds = CreateDefaultSubobject<UBoxComponent>(TEXT("PickupBounds"));
	PickupBounds->SetupAttachment(RootScene);
	PickupBounds->SetBoxExtent(FVector(95.0f, 60.0f, 38.0f));
	PickupBounds->SetRelativeLocation(FVector(0.0f, 0.0f, 24.0f));
	PickupBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	PickupBounds->SetCollisionObjectType(ECC_WorldDynamic);
	PickupBounds->SetCollisionResponseToAllChannels(ECR_Ignore);
	PickupBounds->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	PickupBounds->SetCanEverAffectNavigation(false);
}

void ADeadCivilianBody::BeginPlay()
{
	Super::BeginPlay();

	if (!bInitialized)
	{
		InitializeRandomCorpse();
	}
}

void ADeadCivilianBody::InitializeRandomCorpse()
{
	if (bInitialized || !BodyMesh)
	{
		return;
	}

	// 1. Randomly pick between our 2 civilian NPC variations (50/50)
	const bool bUseBlueShorts = FMath::RandBool();
	const TCHAR* MeshPath = bUseBlueShorts
		? TEXT("/Game/Dev_Blueprint/Characters/Civilians/SKM_Civilian_BlueShirt_Shorts.SKM_Civilian_BlueShirt_Shorts")
		: TEXT("/Game/Dev_Blueprint/Characters/Civilians/SKM_Civilian_RedShirt_Jeans.SKM_Civilian_RedShirt_Jeans");

	USkeletalMesh* CivMesh = LoadObject<USkeletalMesh>(nullptr, MeshPath);
	if (!CivMesh)
	{
		UE_LOG(LogTemp, Warning, TEXT("ADeadCivilianBody: Failed to load civilian mesh %s"), MeshPath);
		return;
	}

	bInitialized = true;
	BodyMesh->SetSkinnedAssetAndUpdate(CivMesh, true);

	// 2. Apply one of 5 varied lying dead poses
	LyingPoseIndex = FMath::RandRange(0, 4);
	ApplyLyingPose(LyingPoseIndex);

	// 3. Randomly sever head and/or 1-2 limbs with gory crimson + pale bone stumps
	ApplyRandomDismemberment();

	// 4. Attach zombie-style bullet hole wound markers onto intact body bones
	SpawnBulletHoleMarkers();

	// 5. Place a glossy crimson blood pool underneath the body on the farm ground
	SpawnGroundBloodPool();
}

void ADeadCivilianBody::ApplyLyingPose(int32 PoseIdx)
{
	if (!BodyMesh)
	{
		return;
	}

	FVector MeshRelLoc(0.0f, 0.0f, 14.0f);
	FRotator MeshRelRot(0.0f, 0.0f, 0.0f);

	switch (PoseIdx % 5)
	{
	case 0:
		// Flat on back looking up
		MeshRelLoc = FVector(75.0f, 0.0f, 14.0f);
		MeshRelRot = FRotator(88.0f, 0.0f, 0.0f);
		break;

	case 1:
		// Face-down slumped on the dirt
		MeshRelLoc = FVector(-75.0f, 0.0f, 14.0f);
		MeshRelRot = FRotator(-88.0f, 0.0f, 0.0f);
		break;

	case 2:
		// Flat on back angled slightly
		MeshRelLoc = FVector(72.0f, 6.0f, 14.0f);
		MeshRelRot = FRotator(86.0f, 12.0f, 8.0f);
		break;

	case 3:
		// Lying on left side
		MeshRelLoc = FVector(0.0f, -72.0f, 16.0f);
		MeshRelRot = FRotator(6.0f, 0.0f, 88.0f);
		break;

	case 4:
	default:
		// Lying on right side
		MeshRelLoc = FVector(0.0f, 72.0f, 16.0f);
		MeshRelRot = FRotator(-6.0f, 0.0f, -88.0f);
		break;
	}

	BodyMesh->SetRelativeLocation(MeshRelLoc);
	BodyMesh->SetRelativeRotation(MeshRelRot);
	BodyMesh->SetRelativeScale3D(FVector(1.0f));
	ApplyNaturalLimbPose(PoseIdx, false);
}

void ADeadCivilianBody::ApplyNaturalLimbPose(int32 PoseIdx, bool bCarriedPose)
{
	if (!BodyMesh || !BodyMesh->GetSkinnedAsset())
	{
		return;
	}

	// Reset limb bones to clean reference pose first (leaves spine_* & clavicle_* untouched so shirts NEVER twist!)
	static const FName LimbBones[] = {
		FName("upperarm_l"), FName("lowerarm_l"),
		FName("upperarm_r"), FName("lowerarm_r"),
		FName("thigh_l"),    FName("calf_l"),
		FName("thigh_r"),    FName("calf_r")
	};
	for (const FName& BoneName : LimbBones)
	{
		if (BodyMesh->GetBoneIndex(BoneName) != INDEX_NONE)
		{
			BodyMesh->ResetBoneTransformByName(BoneName);
		}
	}
	BodyMesh->RefreshBoneTransforms();

	if (BodyMesh->GetBoneIndex(FName("upperarm_l")) == INDEX_NONE ||
		BodyMesh->GetBoneIndex(FName("upperarm_r")) == INDEX_NONE)
	{
		return;
	}

	// Dynamically derive the skeleton's true Left / Right / Forward axes in Component Space
	const FVector PosArmL = BodyMesh->GetBoneLocationByName(FName("upperarm_l"), EBoneSpaces::ComponentSpace);
	const FVector PosArmR = BodyMesh->GetBoneLocationByName(FName("upperarm_r"), EBoneSpaces::ComponentSpace);
	const FVector LeftDir = FVector(PosArmL.X - PosArmR.X, PosArmL.Y - PosArmR.Y, 0.0f).GetSafeNormal();
	if (LeftDir.IsNearlyZero())
	{
		return;
	}
	const FVector RightDir = -LeftDir;
	const FVector DownDir(0.0f, 0.0f, -1.0f);
	const FVector ForwardDir = FVector::CrossProduct(DownDir, LeftDir).GetSafeNormal();

	auto AimBoneToward = [&](FName BoneName, FName ChildBoneName, const FVector& DesiredDirCS)
	{
		if (BodyMesh->GetBoneIndex(BoneName) == INDEX_NONE ||
			BodyMesh->GetBoneIndex(ChildBoneName) == INDEX_NONE)
		{
			return;
		}
		const FVector BonePos = BodyMesh->GetBoneLocationByName(BoneName, EBoneSpaces::ComponentSpace);
		const FVector ChildPos = BodyMesh->GetBoneLocationByName(ChildBoneName, EBoneSpaces::ComponentSpace);
		const FVector CurDir = (ChildPos - BonePos).GetSafeNormal();
		const FVector TargetDir = DesiredDirCS.GetSafeNormal();
		if (CurDir.IsNearlyZero() || TargetDir.IsNearlyZero())
		{
			return;
		}
		const FQuat DeltaQ = FQuat::FindBetweenNormals(CurDir, TargetDir);
		const FQuat CurRot = BodyMesh->GetBoneRotationByName(BoneName, EBoneSpaces::ComponentSpace).Quaternion();
		BodyMesh->SetBoneRotationByName(BoneName, (DeltaQ * CurRot).Rotator(), EBoneSpaces::ComponentSpace);
		BodyMesh->RefreshBoneTransforms();
	};

	if (bCarriedPose)
	{
		// Relaxed dangling arms & legs while slung over the player's left shoulder (zero T-pose!)
		AimBoneToward(FName("upperarm_l"), FName("lowerarm_l"), DownDir * 0.94f + LeftDir * 0.14f + ForwardDir * 0.12f);
		AimBoneToward(FName("lowerarm_l"), FName("hand_l"),     DownDir * 0.96f + LeftDir * 0.08f + ForwardDir * 0.22f);
		AimBoneToward(FName("upperarm_r"), FName("lowerarm_r"), DownDir * 0.94f + RightDir * 0.14f + ForwardDir * 0.12f);
		AimBoneToward(FName("lowerarm_r"), FName("hand_r"),     DownDir * 0.96f + RightDir * 0.08f + ForwardDir * 0.22f);
		AimBoneToward(FName("thigh_l"),    FName("calf_l"),     DownDir * 0.96f + LeftDir * 0.06f + ForwardDir * 0.18f);
		AimBoneToward(FName("calf_l"),     FName("foot_l"),     DownDir * 0.92f + LeftDir * 0.05f - ForwardDir * 0.28f);
		AimBoneToward(FName("thigh_r"),    FName("calf_r"),     DownDir * 0.96f + RightDir * 0.06f + ForwardDir * 0.14f);
		AimBoneToward(FName("calf_r"),     FName("foot_r"),     DownDir * 0.92f + RightDir * 0.05f - ForwardDir * 0.24f);
		return;
	}

	// 5 distinct natural dead limb poses (arms down/splayed/bent, legs relaxed — zero T-pose, zero shirt twist!)
	switch (PoseIdx % 5)
	{
	case 0:
		// Sprawled on back: arms relaxed down & slightly splayed, knees slightly parted
		AimBoneToward(FName("upperarm_l"), FName("lowerarm_l"), DownDir * 0.88f + LeftDir * 0.34f);
		AimBoneToward(FName("lowerarm_l"), FName("hand_l"),     DownDir * 0.92f + LeftDir * 0.22f + ForwardDir * 0.14f);
		AimBoneToward(FName("upperarm_r"), FName("lowerarm_r"), DownDir * 0.90f + RightDir * 0.26f);
		AimBoneToward(FName("lowerarm_r"), FName("hand_r"),     DownDir * 0.95f + RightDir * 0.12f + ForwardDir * 0.16f);
		AimBoneToward(FName("thigh_l"),    FName("calf_l"),     DownDir * 0.97f + LeftDir * 0.14f);
		AimBoneToward(FName("thigh_r"),    FName("calf_r"),     DownDir * 0.98f + RightDir * 0.10f);
		break;

	case 1:
		// Face-down slump: left arm bent near head/side, right arm down along hip
		AimBoneToward(FName("upperarm_l"), FName("lowerarm_l"), DownDir * 0.72f + LeftDir * 0.46f);
		AimBoneToward(FName("lowerarm_l"), FName("hand_l"),     DownDir * 0.45f + LeftDir * 0.18f - ForwardDir * 0.22f);
		AimBoneToward(FName("upperarm_r"), FName("lowerarm_r"), DownDir * 0.94f + RightDir * 0.18f);
		AimBoneToward(FName("lowerarm_r"), FName("hand_r"),     DownDir * 0.96f + RightDir * 0.10f);
		AimBoneToward(FName("thigh_l"),    FName("calf_l"),     DownDir * 0.96f + LeftDir * 0.16f);
		AimBoneToward(FName("calf_l"),     FName("foot_l"),     DownDir * 0.92f + LeftDir * 0.10f - ForwardDir * 0.24f);
		AimBoneToward(FName("thigh_r"),    FName("calf_r"),     DownDir * 0.98f + RightDir * 0.08f);
		break;

	case 2:
		// Collapsed back: one arm across torso, other arm splayed out
		AimBoneToward(FName("upperarm_l"), FName("lowerarm_l"), DownDir * 0.90f + LeftDir * 0.22f + ForwardDir * 0.18f);
		AimBoneToward(FName("lowerarm_l"), FName("hand_l"),     DownDir * 0.65f + RightDir * 0.45f + ForwardDir * 0.28f);
		AimBoneToward(FName("upperarm_r"), FName("lowerarm_r"), DownDir * 0.78f + RightDir * 0.44f);
		AimBoneToward(FName("lowerarm_r"), FName("hand_r"),     DownDir * 0.86f + RightDir * 0.32f);
		AimBoneToward(FName("thigh_l"),    FName("calf_l"),     DownDir * 0.95f + LeftDir * 0.18f + ForwardDir * 0.12f);
		AimBoneToward(FName("calf_l"),     FName("foot_l"),     DownDir * 0.92f + LeftDir * 0.12f - ForwardDir * 0.18f);
		AimBoneToward(FName("thigh_r"),    FName("calf_r"),     DownDir * 0.97f + RightDir * 0.12f);
		break;

	case 3:
		// Curled slightly on left side
		AimBoneToward(FName("upperarm_l"), FName("lowerarm_l"), DownDir * 0.88f + LeftDir * 0.22f + ForwardDir * 0.25f);
		AimBoneToward(FName("lowerarm_l"), FName("hand_l"),     DownDir * 0.78f + ForwardDir * 0.42f);
		AimBoneToward(FName("upperarm_r"), FName("lowerarm_r"), DownDir * 0.86f + LeftDir * 0.12f + ForwardDir * 0.34f);
		AimBoneToward(FName("lowerarm_r"), FName("hand_r"),     DownDir * 0.75f + LeftDir * 0.20f + ForwardDir * 0.45f);
		AimBoneToward(FName("thigh_l"),    FName("calf_l"),     DownDir * 0.90f + ForwardDir * 0.32f);
		AimBoneToward(FName("calf_l"),     FName("foot_l"),     DownDir * 0.92f - ForwardDir * 0.28f);
		AimBoneToward(FName("thigh_r"),    FName("calf_r"),     DownDir * 0.94f + ForwardDir * 0.22f);
		AimBoneToward(FName("calf_r"),     FName("foot_r"),     DownDir * 0.94f - ForwardDir * 0.22f);
		break;

	case 4:
	default:
		// Curled slightly on right side
		AimBoneToward(FName("upperarm_r"), FName("lowerarm_r"), DownDir * 0.88f + RightDir * 0.22f + ForwardDir * 0.25f);
		AimBoneToward(FName("lowerarm_r"), FName("hand_r"),     DownDir * 0.78f + ForwardDir * 0.42f);
		AimBoneToward(FName("upperarm_l"), FName("lowerarm_l"), DownDir * 0.86f + RightDir * 0.12f + ForwardDir * 0.34f);
		AimBoneToward(FName("lowerarm_l"), FName("hand_l"),     DownDir * 0.75f + RightDir * 0.20f + ForwardDir * 0.45f);
		AimBoneToward(FName("thigh_r"),    FName("calf_r"),     DownDir * 0.90f + ForwardDir * 0.32f);
		AimBoneToward(FName("calf_r"),     FName("foot_r"),     DownDir * 0.92f - ForwardDir * 0.28f);
		AimBoneToward(FName("thigh_l"),    FName("calf_l"),     DownDir * 0.94f + ForwardDir * 0.22f);
		AimBoneToward(FName("calf_l"),     FName("foot_l"),     DownDir * 0.94f - ForwardDir * 0.22f);
		break;
	}
}

void ADeadCivilianBody::ApplyRandomDismemberment()
{
	USkeletalMesh* SkelMesh = BodyMesh ? Cast<USkeletalMesh>(BodyMesh->GetSkinnedAsset()) : nullptr;
	if (!BodyMesh || !SkelMesh)
	{
		return;
	}

	SeveredBones.Reset();

	// Helper that hides SeverBone AND every descendant bone in its hierarchy so no floating
	// hands/feet or stretched shoulder/hip spikes ever appear!
	const FReferenceSkeleton& RefSkel = SkelMesh->GetRefSkeleton();
	auto HideBoneSubtree = [&](FName RootBoneName)
	{
		const int32 RootIdx = RefSkel.FindBoneIndex(RootBoneName);
		if (RootIdx == INDEX_NONE)
		{
			return;
		}
		TSet<int32> SubtreeIndices;
		SubtreeIndices.Add(RootIdx);
		for (int32 BoneIdx = RootIdx + 1; BoneIdx < RefSkel.GetNum(); ++BoneIdx)
		{
			const int32 ParentIdx = RefSkel.GetParentIndex(BoneIdx);
			if (SubtreeIndices.Contains(ParentIdx))
			{
				SubtreeIndices.Add(BoneIdx);
			}
		}
		for (int32 BoneIdx : SubtreeIndices)
		{
			const FName BName = RefSkel.GetBoneName(BoneIdx);
			BodyMesh->HideBoneByName(BName, PBO_Term);
			SeveredBones.Add(BName);
		}
	};

	// ~35% chance cleanly decapitated at the neck
	if (FMath::FRand() < 0.35f)
	{
		if (BodyMesh->GetBoneIndex(FName("head")) != INDEX_NONE)
		{
			HideBoneSubtree(FName("head"));
			AttachStumpCap(FName("neck_01"), true);
		}
	}

	// ~60% chance cleanly missing 1 or 2 distal limbs (elbows/knees have clean disconnected mesh rings — zero triangle stretching!)
	if (FMath::FRand() < 0.60f)
	{
		struct FLimbDef
		{
			FName SeverBone;
			FName ParentBone;
		};

		TArray<FLimbDef> LimbPool = {
			{ FName("lowerarm_l"), FName("upperarm_l") },
			{ FName("lowerarm_r"), FName("upperarm_r") },
			{ FName("calf_l"),     FName("thigh_l") },
			{ FName("calf_r"),     FName("thigh_r") }
		};

		const int32 NumLimbsToSever = (FMath::FRand() < 0.40f) ? 2 : 1;
		for (int32 i = 0; i < NumLimbsToSever && LimbPool.Num() > 0; ++i)
		{
			const int32 PickIdx = FMath::RandRange(0, LimbPool.Num() - 1);
			const FLimbDef Pick = LimbPool[PickIdx];
			LimbPool.RemoveAtSwap(PickIdx);

			if (SeveredBones.Contains(Pick.SeverBone))
			{
				continue;
			}
			if (BodyMesh->GetBoneIndex(Pick.SeverBone) != INDEX_NONE)
			{
				HideBoneSubtree(Pick.SeverBone);
				AttachStumpCap(Pick.ParentBone, false);
			}
		}
	}
}

void ADeadCivilianBody::AttachStumpCap(FName ParentBone, bool bIsHead)
{
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Crops/Materials/M_CropBase.M_CropBase"));
	if (!BodyMesh || !SphereMesh || !BaseMat || BodyMesh->GetBoneIndex(ParentBone) == INDEX_NONE)
	{
		return;
	}

	// Exact same glossy crimson flesh + pale bone stump look as AZombieEnemy::AttachStumpCap
	UStaticMeshComponent* FleshCap = NewObject<UStaticMeshComponent>(this);
	FleshCap->SetStaticMesh(SphereMesh);
	FleshCap->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	FleshCap->SetCastShadow(false);
	const float CapScale = bIsHead ? 0.14f : 0.11f;
	FleshCap->SetRelativeScale3D(FVector(CapScale, CapScale, CapScale * 0.72f));
	if (UMaterialInstanceDynamic* FleshMID = UMaterialInstanceDynamic::Create(BaseMat, this))
	{
		FleshMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.28f, 0.008f, 0.008f, 1.0f));
		FleshMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.06f, 0.002f, 0.002f, 1.0f));
		FleshCap->SetMaterial(0, FleshMID);
	}
	FleshCap->SetupAttachment(BodyMesh, ParentBone);
	FleshCap->RegisterComponent();

	if (CylinderMesh)
	{
		UStaticMeshComponent* BoneStub = NewObject<UStaticMeshComponent>(this);
		BoneStub->SetStaticMesh(CylinderMesh);
		BoneStub->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BoneStub->SetCastShadow(false);
		const float BoneScale = bIsHead ? 0.045f : 0.036f;
		BoneStub->SetRelativeScale3D(FVector(BoneScale, BoneScale, 0.07f));
		BoneStub->SetRelativeLocation(FVector(0.0f, 0.0f, 2.0f));
		if (UMaterialInstanceDynamic* BoneMID = UMaterialInstanceDynamic::Create(BaseMat, this))
		{
			BoneMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.84f, 0.79f, 0.70f, 1.0f));
			BoneMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.02f, 0.02f, 0.02f, 1.0f));
			BoneStub->SetMaterial(0, BoneMID);
		}
		BoneStub->SetupAttachment(BodyMesh, ParentBone);
		BoneStub->RegisterComponent();
	}
}

void ADeadCivilianBody::SpawnBulletHoleMarkers()
{
	UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Crops/Materials/M_CropBase.M_CropBase"));
	if (!BodyMesh || !SphereMesh || !BaseMat)
	{
		return;
	}

	struct FWoundSite
	{
		FName Bone;
		FVector OffsetMin;
		FVector OffsetMax;
	};

	TArray<FWoundSite> Sites = {
		{ FName("spine_03"),   FVector(-10.0f, -12.0f, -8.0f),  FVector(10.0f, 12.0f, 10.0f) },
		{ FName("spine_02"),   FVector(-10.0f, -11.0f, -8.0f),  FVector(10.0f, 11.0f, 8.0f) },
		{ FName("pelvis"),     FVector(-9.0f,  -10.0f, -6.0f),  FVector(9.0f,  10.0f, 6.0f) },
		{ FName("upperarm_l"), FVector(-5.0f,  -5.0f,  -5.0f),  FVector(5.0f,  5.0f,  5.0f) },
		{ FName("upperarm_r"), FVector(-5.0f,  -5.0f,  -5.0f),  FVector(5.0f,  5.0f,  5.0f) },
		{ FName("thigh_l"),    FVector(-6.0f,  -6.0f,  -8.0f),  FVector(6.0f,  6.0f,  8.0f) },
		{ FName("thigh_r"),    FVector(-6.0f,  -6.0f,  -8.0f),  FVector(6.0f,  6.0f,  8.0f) },
		{ FName("head"),       FVector(-5.0f,  -8.0f,  -4.0f),  FVector(5.0f,  8.0f,  6.0f) }
	};

	const int32 NumWounds = FMath::RandRange(3, 6);
	for (int32 i = 0; i < NumWounds; ++i)
	{
		const FWoundSite& Site = Sites[FMath::RandRange(0, Sites.Num() - 1)];
		if (SeveredBones.Contains(Site.Bone) || BodyMesh->GetBoneIndex(Site.Bone) == INDEX_NONE)
		{
			continue;
		}

		const FVector WoundOffset(
			FMath::FRandRange(Site.OffsetMin.X, Site.OffsetMax.X),
			FMath::FRandRange(Site.OffsetMin.Y, Site.OffsetMax.Y),
			FMath::FRandRange(Site.OffsetMin.Z, Site.OffsetMax.Z)
		);

		// Outer crimson arterial bullet wound blotch (matches AZombieEnemy::ApplyBulletWound)
		UStaticMeshComponent* OuterWound = NewObject<UStaticMeshComponent>(this);
		OuterWound->SetStaticMesh(SphereMesh);
		OuterWound->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		OuterWound->SetCastShadow(false);
		const float OuterRadius = FMath::FRandRange(0.08f, 0.13f);
		OuterWound->SetRelativeScale3D(FVector(OuterRadius, OuterRadius, OuterRadius));
		OuterWound->SetRelativeLocation(WoundOffset);
		if (UMaterialInstanceDynamic* WoundMID = UMaterialInstanceDynamic::Create(BaseMat, this))
		{
			WoundMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.24f, 0.005f, 0.005f, 1.0f));
			WoundMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.05f, 0.001f, 0.001f, 1.0f));
			OuterWound->SetMaterial(0, WoundMID);
		}
		OuterWound->SetupAttachment(BodyMesh, Site.Bone);
		OuterWound->RegisterComponent();

		// Inner dark bullet entry hole
		UStaticMeshComponent* EntryHole = NewObject<UStaticMeshComponent>(this);
		EntryHole->SetStaticMesh(SphereMesh);
		EntryHole->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		EntryHole->SetCastShadow(false);
		const float InnerRadius = OuterRadius * 0.45f;
		EntryHole->SetRelativeScale3D(FVector(InnerRadius, InnerRadius, InnerRadius * 1.15f));
		EntryHole->SetRelativeLocation(WoundOffset + WoundOffset.GetSafeNormal() * 1.2f);
		if (UMaterialInstanceDynamic* HoleMID = UMaterialInstanceDynamic::Create(BaseMat, this))
		{
			HoleMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.025f, 0.003f, 0.003f, 1.0f));
			HoleMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.0f, 0.0f, 0.0f, 1.0f));
			EntryHole->SetMaterial(0, HoleMID);
		}
		EntryHole->SetupAttachment(BodyMesh, Site.Bone);
		EntryHole->RegisterComponent();
	}
}

void ADeadCivilianBody::SpawnGroundBloodPool()
{
	UWorld* World = GetWorld();
	UStaticMesh* CylinderMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Dev_Blueprint/Crops/Materials/M_CropBase.M_CropBase"));
	if (!World || !CylinderMesh || !BaseMat)
	{
		return;
	}

	// Spawn as a standalone world actor so picking up the body leaves the pool of blood behind on the ground!
	FActorSpawnParameters PoolParams;
	PoolParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector PoolLoc = GetActorLocation() + FVector(0.0f, 0.0f, 0.8f);
	const FRotator PoolRot(0.0f, FMath::FRandRange(0.0f, 360.0f), 0.0f);

	AActor* PoolActor = World->SpawnActor<AActor>(AActor::StaticClass(), PoolLoc, PoolRot, PoolParams);
	if (!PoolActor)
	{
		return;
	}

	UStaticMeshComponent* PoolMesh = NewObject<UStaticMeshComponent>(PoolActor, TEXT("BloodPoolMesh"));
	PoolMesh->SetStaticMesh(CylinderMesh);
	PoolMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PoolMesh->SetCastShadow(false);
	PoolMesh->SetWorldScale3D(FVector(FMath::FRandRange(0.55f, 0.95f), FMath::FRandRange(0.45f, 0.85f), 0.008f));

	if (UMaterialInstanceDynamic* PoolMID = UMaterialInstanceDynamic::Create(BaseMat, PoolActor))
	{
		PoolMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.20f, 0.005f, 0.005f, 1.0f));
		PoolMID->SetVectorParameterValue(TEXT("Emissive"), FLinearColor(0.04f, 0.001f, 0.001f, 1.0f));
		PoolMesh->SetMaterial(0, PoolMID);
	}

	PoolMesh->RegisterComponent();
	PoolActor->SetRootComponent(PoolMesh);
}

void ADeadCivilianBody::PickUpToShoulder(USceneComponent* CameraComponent)
{
	if (!CameraComponent || !BodyMesh)
	{
		return;
	}

	bIsCarried = true;

	if (PickupBounds)
	{
		PickupBounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}

	// Relaxed dangling limb pose while slung over the player's left shoulder (no T-pose, no shirt distortion)
	ApplyNaturalLimbPose(LyingPoseIndex, true);

	BodyMesh->SetCastShadow(false);

	// Attach directly to the First-Person Camera on the LEFT-hand side like resting on the left shoulder
	AttachToComponent(CameraComponent, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	SetActorRelativeLocation(FVector::ZeroVector);
	SetActorRelativeRotation(FRotator::ZeroRotator);

	// Left-shoulder carry transform in camera space:
	// +X = forward, -Y = left side of screen, -Z = shoulder height
	BodyMesh->SetRelativeLocation(FVector(42.0f, -34.0f, -26.0f));
	BodyMesh->SetRelativeRotation(FRotator(-84.0f, 168.0f, -14.0f));
	BodyMesh->SetRelativeScale3D(FVector(0.88f));
}

void ADeadCivilianBody::DropToGround(const FVector& DropLocation, float DropYaw)
{
	bIsCarried = false;

	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	SetActorLocation(DropLocation);
	SetActorRotation(FRotator(0.0f, DropYaw, 0.0f));

	if (BodyMesh)
	{
		BodyMesh->SetCastShadow(true);
	}
	ApplyLyingPose(LyingPoseIndex);

	if (PickupBounds)
	{
		PickupBounds->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	}
}

void ADeadCivilianBody::DumpIntoGrave(const FVector& GraveDropLocation, float GraveYaw)
{
	bIsCarried = false;

	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	SetActorLocation(GraveDropLocation);
	SetActorRotation(FRotator(0.0f, GraveYaw, 0.0f));

	if (BodyMesh)
	{
		BodyMesh->SetCastShadow(true);
	}
	ApplyLyingPose(LyingPoseIndex);

	// Keep pickup disabled once dumped into the grave
	if (PickupBounds)
	{
		PickupBounds->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}
