// Copyright GameJam Shift 2026. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FarmGraveActor.generated.h"

class USceneComponent;
class UBoxComponent;
class UStaticMeshComponent;
class UPointLightComponent;
class ADeadCivilianBody;

/**
 * A true 6ft+ (205 cm) deep freshly-dug open grave pit located behind the Red Barn
 * in the Farm dimension. Holds up to 6 stacked dead civilian bodies cleanly below ground
 * level. Once 6 bodies are inside, equipping the Lighter [2] and Left-Clicking ignites
 * a roaring fire covering all 6 bodies, which then despawn so more can be buried.
 */
UCLASS()
class GAMEJAM_SHIFT_2026_API AFarmGraveActor : public AActor
{
	GENERATED_BODY()

public:
	AFarmGraveActor();

	static constexpr int32 MaxBodyCapacity = 6;

	virtual void Tick(float DeltaTime) override;

	/** True when the grave has room for another body (< 6) and is not currently burning. */
	bool CanAcceptBody() const { return !bIsBurning && DumpedBodies.Num() < MaxBodyCapacity; }

	/** True when the grave has reached 6 bodies and is ready to be burned with the Lighter. */
	bool IsFullForBurning() const { return !bIsBurning && DumpedBodies.Num() >= MaxBodyCapacity; }

	/** True while the grave fire is actively burning the bodies. */
	bool IsBurning() const { return bIsBurning; }

	/** Dumps the carried civilian body neatly inside the 6ft grave pit. Returns true if accepted. */
	bool DumpBodyIntoGrave(ADeadCivilianBody* Body);

	/** Ignites a roaring fire over all 6 bodies in the grave, then despawns them. Returns true if started. */
	bool BurnBodies();

	/** Shows/hides the glowing red see-through-walls grave highlight while the player carries a body. */
	void SetCarryHighlightVisible(bool bVisible);

	/** Number of bodies currently inside this grave (0..6). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Grave")
	int32 DumpedBodyCount = 0;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Grave")
	TObjectPtr<USceneComponent> RootScene;

	/** Visibility-blocking box covering the grave opening for dumping & lighting interactions. */
	UPROPERTY(VisibleAnywhere, Category = "Grave")
	TObjectPtr<UBoxComponent> GraveInteractBounds;

	/**
	 * Invisible pawn-only safety grate just below the grave rim. Pawns can walk over it and
	 * back out, while visibility traces and dumped civilian bodies pass through unaffected.
	 */
	UPROPERTY(VisibleAnywhere, Category = "Grave")
	TObjectPtr<UBoxComponent> PawnSafetyFloor;

	/** Bodies currently stacked inside the grave pit (max 6). */
	UPROPERTY()
	TArray<TObjectPtr<ADeadCivilianBody>> DumpedBodies;

	/** Temporary fire & smoke components active during BurnBodies(). */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> ActiveFireMeshes;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> ActiveFireLight;

	/** Red see-through-walls highlight frame + beacon shown only while the player is carrying a body. */
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> CarryHighlightMeshes;

	bool bIsBurning = false;
	float BurnElapsed = 0.0f;

	void BuildGraveVisuals();
	void FinishBurningAndDespawnBodies();
};
