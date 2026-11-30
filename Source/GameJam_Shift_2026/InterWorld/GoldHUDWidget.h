// Copyright GameJam Shift 2026. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "GoldHUDWidget.generated.h"

class UTextBlock;
class UBorder;

/**
 * Persistent HUD widget displaying:
 *  - Top-Right: Gold balance & +100 kill delta popup.
 *  - Middle-Right: 24-Hour Day/Night Clock, Day counter, active phase (FARM / ZOMBIE NIGHT),
 *    and Shift Unlock status indicator (plus [+] Dev skip hint when Developer Mode is active).
 *  - Bottom-Left: Permanent "[F] Flashlight: ON/OFF" hint (Combat / Zombie world only).
 */
UCLASS()
class GAMEJAM_SHIFT_2026_API UGoldHUDWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Shows a centered, auto-hiding notification banner for DurationSeconds. */
	void ShowCenterNotification(const FString& Message, float DurationSeconds = 2.0f, FLinearColor TextColor = FLinearColor(1.0f, 0.85f, 0.35f, 1.0f));

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

	UFUNCTION()
	void HandleGoldChanged(int32 NewGold, int32 Delta);

	void RefreshClockDisplay();
	void RefreshTaskList();
	void RefreshCrosshairPrompt();

	/** Shows/updates the permanent bottom-left [F] flashlight hint (Combat / Zombie world only). */
	void RefreshFlashlightHint();

	UPROPERTY(Transient)
	TObjectPtr<UBorder> CrosshairPromptBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CrosshairPromptText;

	/** Bottom-left "[F] Flashlight: ON/OFF" badge — only visible in the dark Zombie world. */
	UPROPERTY(Transient)
	TObjectPtr<UBorder> FlashlightHintBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> FlashlightHintText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> TaskListCardBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TaskListHeaderText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TaskListBodyText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TaskListCreepyBodyText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> TaskListSleepText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> GoldAmountText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> GoldDeltaText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> ClockCardBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ClockTimeText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ClockPhaseText;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> ClockShiftStatusText;

	UPROPERTY(Transient)
	TObjectPtr<UBorder> CenterNotificationBorder;

	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> CenterNotificationText;

private:
	float DeltaDisplayRemaining = 0.0f;
	float NotificationTimeRemaining = 0.0f;
	float TaskRefreshAccum = 0.0f;
	float PromptRefreshAccum = 0.0f;
	float CreepyJitterAccum = 0.0f;
};
