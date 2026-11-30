// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ShooterPlayerController.generated.h"

class UInputMappingContext;
class AShooterCharacter;
class UShooterBulletCounterUI;

/**
 *  Simple PlayerController for a first person shooter game
 *  Manages input mappings
 *  Respawns the player pawn when it's destroyed
 */
UCLASS(abstract, config="Game")
class GAMEJAM_SHIFT_2026_API AShooterPlayerController : public APlayerController
{
	GENERATED_BODY()
	
protected:

	/** Input mapping contexts for this player */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> DefaultMappingContexts;

	/** Input Mapping Contexts */
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> MobileExcludedMappingContexts;

	/** Mobile controls widget to spawn */
	UPROPERTY(EditAnywhere, Category="Input|Touch Controls")
	TSubclassOf<UUserWidget> MobileControlsWidgetClass;

	/** Pointer to the mobile controls widget */
	UPROPERTY()
	TObjectPtr<UUserWidget> MobileControlsWidget;

	/** If true, the player will use UMG touch controls even if not playing on mobile platforms */
	UPROPERTY(EditAnywhere, Config, Category = "Input|Touch Controls")
	bool bForceTouchControls = false;

	/** Character class to respawn when the possessed pawn is destroyed */
	UPROPERTY(EditAnywhere, Category="Shooter|Respawn")
	TSubclassOf<AShooterCharacter> CharacterClass;

	/** Type of bullet counter UI widget to spawn */
	UPROPERTY(EditAnywhere, Category="Shooter|UI")
	TSubclassOf<UShooterBulletCounterUI> BulletCounterUIClass;

	/** Tag to grant the possessed pawn to flag it as the player */
	UPROPERTY(EditAnywhere, Category="Shooter|Player")
	FName PlayerPawnTag = FName("Player");

	/** Pointer to the bullet counter UI widget */
	UPROPERTY()
	TObjectPtr<UShooterBulletCounterUI> BulletCounterUI;

	/** Persistent Gold economy HUD widget (visible in both Combat and Farming) */
	UPROPERTY()
	TObjectPtr<class UGoldHUDWidget> GoldHUDWidget;

	/** Horizontally split Dual-Dimension Start Menu overlay widget */
	UPROPERTY()
	TObjectPtr<class UStartMenuWidget> StartMenuWidget;

public:

	/** Returns the persistent Gold/clock HUD, used for centered screen notifications */
	class UGoldHUDWidget* GetGoldHUDWidget() const { return GoldHUDWidget; }

protected:

	/** Gameplay Initialization */
	virtual void BeginPlay() override;

	/** Initialize input bindings */
	virtual void SetupInputComponent() override;

	/** Pawn initialization */
	virtual void OnPossess(APawn* InPawn) override;

	/** Called if the possessed pawn is destroyed */
	UFUNCTION()
	void OnPawnDestroyed(AActor* DestroyedActor);

	/** Called when the bullet count on the possessed pawn is updated */
	UFUNCTION()
	void OnBulletCountUpdated(int32 MagazineSize, int32 Bullets);

	/** Called when the possessed pawn is damaged */
	UFUNCTION()
	void OnPawnDamaged(float LifePercent);

	/** Returns true if the player should use UMG touch controls */
	bool ShouldUseTouchControls() const;

	/** Closes inventory, weapon wheel, and Barn Shop overlays before pausing/traveling. */
	void CloseTransientOverlays();

	/** Creates and shows the main-menu overlay, with a bounded retry on first launch. */
	void ShowStartMenu();

	/** Bounded retries for widget creation on a cold packaged launch. */
	int32 StartMenuCreationAttempts = 0;

public:

	/** Returns the combat bullet counter UI widget */
	UFUNCTION(BlueprintPure, Category="Shooter|UI")
	UShooterBulletCounterUI* GetBulletCounterUI() const { return BulletCounterUI; }

	/** Toggles the Start / Settings Menu overlay in-game (bound to P key) */
	UFUNCTION(BlueprintCallable, Category="Shooter|UI")
	void ToggleSettingsMenu();

	/** Opens/closes the true paused-game settings overlay (Escape or P). */
	UFUNCTION(BlueprintCallable, Category="Shooter|UI")
	void TogglePauseMenu();

	/** Returns from the pause menu to a fresh main-menu overlay. */
	UFUNCTION(BlueprintCallable, Category="Shooter|UI")
	void QuitToMainMenu();
};
