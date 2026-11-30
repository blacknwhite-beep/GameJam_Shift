// Copyright GameJam Shift 2026. All Rights Reserved.

#include "InterWorld/GoldHUDWidget.h"
#include "DimensionShiftSubsystem.h"
#include "Farming/FarmPlotBase.h"
#include "Farming/FarmGraveActor.h"
#include "Farming/DeadCivilianBody.h"
#include "Farming/FarmBedActor.h"
#include "Farming/BarnShopActor.h"
#include "Farming/FarmingComponent.h"
#include "Variant_Shooter/ShooterCharacter.h"
#include "Camera/CameraComponent.h"
#include "EngineUtils.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/SpotLightComponent.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "UObject/Class.h"
#include "UObject/Field.h"
#include "UObject/UnrealType.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

void UGoldHUDWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	if (!WidgetTree)
	{
		WidgetTree = NewObject<UWidgetTree>(this, TEXT("WidgetTree"));
	}
	if (WidgetTree->RootWidget)
	{
		return;
	}

	UCanvasPanel* RootCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("GoldRootCanvas"));
	WidgetTree->RootWidget = RootCanvas;

	// =========================================================================
	// 0. TOP-LEFT: OBJECTIVE / TASK LIST PANEL (replaces on-screen debug text)
	// =========================================================================
	TaskListCardBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("TaskListCardBorder"));
	TaskListCardBorder->SetBrushColor(FLinearColor(0.04f, 0.06f, 0.08f, 0.86f));
	TaskListCardBorder->SetPadding(FMargin(22.0f, 16.0f));
	if (UCanvasPanelSlot* TaskSlot = RootCanvas->AddChildToCanvas(TaskListCardBorder))
	{
		TaskSlot->SetAnchors(FAnchors(0.0f, 0.0f));
		TaskSlot->SetAlignment(FVector2D(0.0f, 0.0f));
		TaskSlot->SetPosition(FVector2D(26.0f, 22.0f));
		TaskSlot->SetAutoSize(true);
	}

	UVerticalBox* TaskVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("TaskVBox"));
	TaskListCardBorder->SetContent(TaskVBox);

	TaskListHeaderText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TaskListHeaderText"));
	TaskListHeaderText->SetText(FText::FromString(TEXT("TASKS")));
	TaskListHeaderText->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.82f, 0.42f, 1.0f)));
	{
		FSlateFontInfo F = TaskListHeaderText->GetFont();
		F.Size = 17;
		TaskListHeaderText->SetFont(F);
	}
	if (UVerticalBoxSlot* HSlot = TaskVBox->AddChildToVerticalBox(TaskListHeaderText))
	{
		HSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 8.0f));
	}

	TaskListBodyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TaskListBodyText"));
	TaskListBodyText->SetText(FText::FromString(TEXT("[ ] Plant your crops\n[ ] Water your crops")));
	TaskListBodyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.94f, 0.96f, 1.0f)));
	{
		FSlateFontInfo F = TaskListBodyText->GetFont();
		F.Size = 15;
		TaskListBodyText->SetFont(F);
	}
	TaskVBox->AddChildToVerticalBox(TaskListBodyText);

	// Corrupted heavy-outlined horror text for "Bury the bodies" / "Burn the bodies"
	TaskListCreepyBodyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TaskListCreepyBodyText"));
	TaskListCreepyBodyText->SetText(FText::GetEmpty());
	TaskListCreepyBodyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.88f, 0.10f, 0.10f, 1.0f)));
	{
		FSlateFontInfo F = TaskListCreepyBodyText->GetFont();
		F.Size = 17;
		F.TypefaceFontName = FName(TEXT("Bold"));
		F.LetterSpacing = 35;
		F.OutlineSettings.OutlineSize = 5;
		F.OutlineSettings.OutlineColor = FLinearColor(0.01f, 0.0f, 0.01f, 1.0f);
		F.OutlineSettings.bApplyOutlineToDropShadows = true;
		TaskListCreepyBodyText->SetFont(F);
	}
	TaskListCreepyBodyText->SetShadowOffset(FVector2D(2.0f, 2.0f));
	TaskListCreepyBodyText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.95f));
	TaskListCreepyBodyText->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* CSlot = TaskVBox->AddChildToVerticalBox(TaskListCreepyBodyText))
	{
		CSlot->SetPadding(FMargin(0.0f, 5.0f, 0.0f, 3.0f));
	}

	TaskListSleepText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TaskListSleepText"));
	TaskListSleepText->SetText(FText::FromString(TEXT("[ ] Go to sleep")));
	TaskListSleepText->SetColorAndOpacity(FSlateColor(FLinearColor(0.93f, 0.95f, 0.94f, 1.0f)));
	{
		FSlateFontInfo F = TaskListSleepText->GetFont();
		F.Size = 15;
		TaskListSleepText->SetFont(F);
	}
	TaskListSleepText->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* SSlot = TaskVBox->AddChildToVerticalBox(TaskListSleepText))
	{
		SSlot->SetPadding(FMargin(0.0f, 3.0f, 0.0f, 0.0f));
	}

	// =========================================================================
	// 1. TOP-RIGHT: GOLD BALANCE BADGE
	// =========================================================================
	UBorder* Badge = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("GoldBadge"));
	Badge->SetBrushColor(FLinearColor(0.05f, 0.06f, 0.08f, 0.90f));
	Badge->SetPadding(FMargin(18.0f, 9.0f));
	if (UCanvasPanelSlot* BadgeSlot = RootCanvas->AddChildToCanvas(Badge))
	{
		BadgeSlot->SetAnchors(FAnchors(1.0f, 0.0f));
		BadgeSlot->SetAlignment(FVector2D(1.0f, 0.0f));
		BadgeSlot->SetPosition(FVector2D(-28.0f, 22.0f));
		BadgeSlot->SetAutoSize(true);
	}

	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("GoldRow"));
	Badge->SetContent(Row);

	GoldAmountText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("GoldAmountText"));
	FSlateFontInfo MainFont = GoldAmountText->GetFont();
	MainFont.Size = 18;
	GoldAmountText->SetFont(MainFont);
	GoldAmountText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.82f, 0.25f, 1.0f)));
	GoldAmountText->SetText(FText::FromString(TEXT("GOLD: 2000")));
	UHorizontalBoxSlot* MainSlot = Row->AddChildToHorizontalBox(GoldAmountText);
	MainSlot->SetVerticalAlignment(VAlign_Center);

	GoldDeltaText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("GoldDeltaText"));
	FSlateFontInfo DeltaFont = GoldDeltaText->GetFont();
	DeltaFont.Size = 15;
	GoldDeltaText->SetFont(DeltaFont);
	GoldDeltaText->SetColorAndOpacity(FSlateColor(FLinearColor(0.35f, 1.0f, 0.45f, 1.0f)));
	GoldDeltaText->SetVisibility(ESlateVisibility::Collapsed);
	UHorizontalBoxSlot* DeltaSlot = Row->AddChildToHorizontalBox(GoldDeltaText);
	DeltaSlot->SetVerticalAlignment(VAlign_Center);
	DeltaSlot->SetPadding(FMargin(10.0f, 0.0f, 0.0f, 0.0f));

	// =========================================================================
	// 2. MIDDLE-RIGHT: 24-HOUR CLOCK & DIMENSION SCHEDULE WIDGET
	// =========================================================================
	ClockCardBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("ClockCardBorder"));
	ClockCardBorder->SetBrushColor(FLinearColor(0.04f, 0.07f, 0.09f, 0.88f));
	ClockCardBorder->SetPadding(FMargin(18.0f, 12.0f));
	if (UCanvasPanelSlot* ClockSlot = RootCanvas->AddChildToCanvas(ClockCardBorder))
	{
		ClockSlot->SetAnchors(FAnchors(1.0f, 0.50f));
		ClockSlot->SetAlignment(FVector2D(1.0f, 0.50f));
		ClockSlot->SetPosition(FVector2D(-26.0f, 16.0f));
		ClockSlot->SetAutoSize(true);
	}

	UVerticalBox* ClockVBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("ClockVBox"));
	ClockCardBorder->SetContent(ClockVBox);

	ClockTimeText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ClockTimeText"));
	ClockTimeText->SetText(FText::FromString(TEXT("06:00  (6:00 AM)")));
	ClockTimeText->SetJustification(ETextJustify::Right);
	ClockTimeText->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.94f, 0.72f, 1.0f)));
	{
		FSlateFontInfo F = ClockTimeText->GetFont();
		F.Size = 18;
		ClockTimeText->SetFont(F);
	}
	if (UVerticalBoxSlot* VSlot = ClockVBox->AddChildToVerticalBox(ClockTimeText))
	{
		VSlot->SetHorizontalAlignment(HAlign_Right);
		VSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 3.0f));
	}

	ClockPhaseText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ClockPhaseText"));
	ClockPhaseText->SetText(FText::FromString(TEXT("DAY 1  |  FARM HOURS (06:00 - 00:00)")));
	ClockPhaseText->SetJustification(ETextJustify::Right);
	ClockPhaseText->SetColorAndOpacity(FSlateColor(FLinearColor(0.58f, 0.96f, 0.68f, 1.0f)));
	{
		FSlateFontInfo F = ClockPhaseText->GetFont();
		F.Size = 10;
		ClockPhaseText->SetFont(F);
	}
	if (UVerticalBoxSlot* VSlot = ClockVBox->AddChildToVerticalBox(ClockPhaseText))
	{
		VSlot->SetHorizontalAlignment(HAlign_Right);
		VSlot->SetPadding(FMargin(0.0f, 0.0f, 0.0f, 4.0f));
	}

	ClockShiftStatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ClockShiftStatusText"));
	ClockShiftStatusText->SetText(FText::FromString(TEXT("COMBAT SHIFT UNLOCKS AT 00:00")));
	ClockShiftStatusText->SetJustification(ETextJustify::Right);
	ClockShiftStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.88f, 0.72f, 0.42f, 1.0f)));
	{
		FSlateFontInfo F = ClockShiftStatusText->GetFont();
		F.Size = 9;
		ClockShiftStatusText->SetFont(F);
	}
	if (UVerticalBoxSlot* VSlot = ClockVBox->AddChildToVerticalBox(ClockShiftStatusText))
	{
		VSlot->SetHorizontalAlignment(HAlign_Right);
	}

	// =========================================================================
	// 3. CENTER: TEMPORARY NOTIFICATION BANNER (ShowCenterNotification)
	// =========================================================================
	CenterNotificationBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("CenterNotificationBorder"));
	CenterNotificationBorder->SetBrushColor(FLinearColor(0.02f, 0.02f, 0.03f, 0.78f));
	CenterNotificationBorder->SetPadding(FMargin(28.0f, 14.0f));
	CenterNotificationBorder->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* BannerSlot = RootCanvas->AddChildToCanvas(CenterNotificationBorder))
	{
		BannerSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		BannerSlot->SetAlignment(FVector2D(0.5f, 0.5f));
		BannerSlot->SetPosition(FVector2D(0.0f, 0.0f));
		BannerSlot->SetAutoSize(true);
	}

	CenterNotificationText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CenterNotificationText"));
	{
		FSlateFontInfo F = CenterNotificationText->GetFont();
		F.Size = 24;
		CenterNotificationText->SetFont(F);
	}
	CenterNotificationText->SetJustification(ETextJustify::Center);
	CenterNotificationText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.85f, 0.35f, 1.0f)));
	CenterNotificationText->SetShadowOffset(FVector2D(2.0f, 2.0f));
	CenterNotificationText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));
	CenterNotificationBorder->SetContent(CenterNotificationText);

	// =========================================================================
	// 4. UNDER-CROSSHAIR CONTEXTUAL ACTION PROMPT (Body Carry, Grave Dump/Burn, Bed, Shop)
	// =========================================================================
	CrosshairPromptBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("CrosshairPromptBorder"));
	CrosshairPromptBorder->SetBrushColor(FLinearColor(0.03f, 0.04f, 0.05f, 0.84f));
	CrosshairPromptBorder->SetPadding(FMargin(14.0f, 6.0f));
	CrosshairPromptBorder->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* PromptSlot = RootCanvas->AddChildToCanvas(CrosshairPromptBorder))
	{
		PromptSlot->SetAnchors(FAnchors(0.5f, 0.5f));
		PromptSlot->SetAlignment(FVector2D(0.5f, 0.0f));
		PromptSlot->SetPosition(FVector2D(0.0f, 44.0f));
		PromptSlot->SetAutoSize(true);
	}

	CrosshairPromptText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("CrosshairPromptText"));
	{
		FSlateFontInfo F = CrosshairPromptText->GetFont();
		F.Size = 12;
		CrosshairPromptText->SetFont(F);
	}
	CrosshairPromptText->SetJustification(ETextJustify::Center);
	CrosshairPromptText->SetColorAndOpacity(FSlateColor(FLinearColor(0.96f, 0.94f, 0.86f, 1.0f)));
	CrosshairPromptText->SetShadowOffset(FVector2D(1.0f, 1.0f));
	CrosshairPromptText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));
	CrosshairPromptBorder->SetContent(CrosshairPromptText);

	// =========================================================================
	// 5. BOTTOM-LEFT: PERMANENT [F] FLASHLIGHT HINT (Zombie world only)
	// =========================================================================
	FlashlightHintBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("FlashlightHintBorder"));
	FlashlightHintBorder->SetBrushColor(FLinearColor(0.10f, 0.06f, 0.03f, 0.84f));
	FlashlightHintBorder->SetPadding(FMargin(14.0f, 7.0f));
	FlashlightHintBorder->SetVisibility(ESlateVisibility::Collapsed);
	if (UCanvasPanelSlot* HintSlot = RootCanvas->AddChildToCanvas(FlashlightHintBorder))
	{
		HintSlot->SetAnchors(FAnchors(0.0f, 1.0f));
		HintSlot->SetAlignment(FVector2D(0.0f, 1.0f));
		HintSlot->SetPosition(FVector2D(26.0f, -24.0f));
		HintSlot->SetAutoSize(true);
	}

	FlashlightHintText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("FlashlightHintText"));
	{
		FSlateFontInfo F = FlashlightHintText->GetFont();
		F.Size = 14;
		F.TypefaceFontName = FName(TEXT("Bold"));
		FlashlightHintText->SetFont(F);
	}
	FlashlightHintText->SetText(FText::FromString(TEXT("[F] Flashlight: OFF")));
	FlashlightHintText->SetColorAndOpacity(FSlateColor(FLinearColor(1.00f, 0.72f, 0.28f, 1.00f)));
	FlashlightHintText->SetShadowOffset(FVector2D(1.0f, 1.0f));
	FlashlightHintText->SetShadowColorAndOpacity(FLinearColor(0.0f, 0.0f, 0.0f, 0.85f));
	FlashlightHintBorder->SetContent(FlashlightHintText);
}

void UGoldHUDWidget::ShowCenterNotification(const FString& Message, float DurationSeconds, FLinearColor TextColor)
{
	if (!CenterNotificationText || !CenterNotificationBorder)
	{
		return;
	}

	CenterNotificationText->SetText(FText::FromString(Message));
	CenterNotificationText->SetColorAndOpacity(FSlateColor(TextColor));
	CenterNotificationBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	NotificationTimeRemaining = DurationSeconds;
}

void UGoldHUDWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UDimensionShiftSubsystem* Subsystem = GI->GetSubsystem<UDimensionShiftSubsystem>())
			{
				Subsystem->OnGoldChanged.AddUniqueDynamic(this, &UGoldHUDWidget::HandleGoldChanged);
				if (GoldAmountText)
				{
					GoldAmountText->SetText(FText::FromString(
						Subsystem->IsDeveloperModeEnabled()
						? TEXT("GOLD: INF (DEV)")
						: FString::Printf(TEXT("GOLD: %d"), Subsystem->GetGold())
					));
				}
			}
		}
	}

	RefreshClockDisplay();
	RefreshTaskList();
	RefreshFlashlightHint();
}

void UGoldHUDWidget::NativeDestruct()
{
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UDimensionShiftSubsystem* Subsystem = GI->GetSubsystem<UDimensionShiftSubsystem>())
			{
				Subsystem->OnGoldChanged.RemoveDynamic(this, &UGoldHUDWidget::HandleGoldChanged);
			}
		}
	}
	Super::NativeDestruct();
}

void UGoldHUDWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (DeltaDisplayRemaining > 0.0f && GoldDeltaText)
	{
		DeltaDisplayRemaining -= InDeltaTime;
		if (DeltaDisplayRemaining <= 0.0f)
		{
			GoldDeltaText->SetVisibility(ESlateVisibility::Collapsed);
		}
		else
		{
			GoldDeltaText->SetRenderOpacity(FMath::Clamp(DeltaDisplayRemaining / 1.4f, 0.0f, 1.0f));
		}
	}

	if (NotificationTimeRemaining > 0.0f && CenterNotificationBorder)
	{
		NotificationTimeRemaining -= InDeltaTime;
		if (NotificationTimeRemaining <= 0.0f)
		{
			CenterNotificationBorder->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	RefreshClockDisplay();

	TaskRefreshAccum += InDeltaTime;
	if (TaskRefreshAccum >= 0.25f)
	{
		TaskRefreshAccum = 0.0f;
		RefreshTaskList();
	}

	PromptRefreshAccum += InDeltaTime;
	if (PromptRefreshAccum >= 0.08f)
	{
		PromptRefreshAccum = 0.0f;
		RefreshCrosshairPrompt();
		// 0.08s cadence so pressing [F] flips the flashlight hint almost instantly.
		RefreshFlashlightHint();
	}

	// Subtle uneasy micro-tremor on the corrupted body/burn task line
	if (TaskListCreepyBodyText && TaskListCreepyBodyText->GetVisibility() != ESlateVisibility::Collapsed)
	{
		CreepyJitterAccum += InDeltaTime;
		if (CreepyJitterAccum >= 0.075f)
		{
			CreepyJitterAccum = 0.0f;
			const float Jx = FMath::FRandRange(-0.9f, 0.9f);
			const float Jy = FMath::FRandRange(-0.7f, 0.7f);
			TaskListCreepyBodyText->SetRenderTranslation(FVector2D(Jx, Jy));
		}
	}
}

void UGoldHUDWidget::RefreshCrosshairPrompt()
{
	if (!CrosshairPromptBorder || !CrosshairPromptText)
	{
		return;
	}

	UWorld* World = GetWorld();
	UDimensionShiftSubsystem* Sub = (World && World->GetGameInstance())
		? World->GetGameInstance()->GetSubsystem<UDimensionShiftSubsystem>()
		: nullptr;
	AShooterCharacter* Shooter = Cast<AShooterCharacter>(GetOwningPlayerPawn());

	if (!Sub || Sub->bIsStartMenuActive || !Shooter || Sub->GetCurrentDimension() != EGameDimension::Farming || Shooter->IsSleepingInBed())
	{
		CrosshairPromptBorder->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	UCameraComponent* Camera = Shooter->GetFirstPersonCameraComponent();
	if (!Camera)
	{
		CrosshairPromptBorder->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	const FVector Start = Camera->GetComponentLocation();
	const FVector End = Start + Camera->GetForwardVector() * 440.0f;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(CrosshairPromptTrace), false, Shooter);
	if (Shooter->CarriedBody)
	{
		Params.AddIgnoredActor(Shooter->CarriedBody);
	}

	AActor* HitActor = nullptr;
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params))
	{
		HitActor = Hit.GetActor();
	}
	if (!HitActor)
	{
		FHitResult SweepHit;
		if (World->SweepSingleByChannel(SweepHit, Start, End, FQuat::Identity, ECC_Visibility, FCollisionShape::MakeSphere(34.0f), Params))
		{
			HitActor = SweepHit.GetActor();
		}
	}

	FString Prompt;
	FLinearColor TextColor(0.96f, 0.94f, 0.86f, 1.0f);

	const AFarmGraveActor* LookedGrave = Cast<AFarmGraveActor>(HitActor);
	const ADeadCivilianBody* LookedBody = Cast<ADeadCivilianBody>(HitActor);
	const AFarmBedActor* LookedBed = Cast<AFarmBedActor>(HitActor);
	const ABarnShopActor* LookedShop = Cast<ABarnShopActor>(HitActor);

	if (Shooter->CarriedBody)
	{
		if (LookedGrave && FVector::Dist2D(Shooter->GetActorLocation(), LookedGrave->GetActorLocation()) <= 480.0f)
		{
			if (LookedGrave->CanAcceptBody())
			{
				Prompt = TEXT("[Left Click] Dump Body in Grave  |  [Right Click] Drop");
				TextColor = FLinearColor(0.92f, 0.16f, 0.16f, 1.0f);
			}
			else if (LookedGrave->IsFullForBurning())
			{
				Prompt = TEXT("Grave Full (6/6) — [Right Click] Drop Body & Equip Lighter [2] to Burn");
				TextColor = FLinearColor(0.94f, 0.24f, 0.14f, 1.0f);
			}
			else
			{
				Prompt = TEXT("Grave is burning...  |  [Right Click] Drop Body");
				TextColor = FLinearColor(0.95f, 0.28f, 0.14f, 1.0f);
			}
		}
		else
		{
			Prompt = TEXT("Carrying Body — Bring to Red Grave Behind Barn  |  [Right Click] Drop");
			TextColor = FLinearColor(0.92f, 0.20f, 0.20f, 1.0f);
		}
	}
	else if (LookedBody && !LookedBody->IsCarried() && FVector::Dist(Shooter->GetActorLocation(), LookedBody->GetActorLocation()) <= 380.0f)
	{
		Prompt = TEXT("[Right Click] Carry Body");
		TextColor = FLinearColor(0.92f, 0.18f, 0.18f, 1.0f);
	}
	else if (LookedGrave && FVector::Dist2D(Shooter->GetActorLocation(), LookedGrave->GetActorLocation()) <= 480.0f)
	{
		const bool bHoldingLighter = Shooter->GetFarmingComponent() && (Shooter->GetFarmingComponent()->GetActiveTool() == EFarmTool::Lighter);
		if (LookedGrave->IsBurning())
		{
			Prompt = TEXT("Burning Bodies...");
			TextColor = FLinearColor(1.0f, 0.55f, 0.18f, 1.0f);
		}
		else if (LookedGrave->IsFullForBurning())
		{
			Prompt = bHoldingLighter
				? TEXT("[Left Click] Burn Bodies in Grave")
				: TEXT("Grave Full (6/6) — Press [2] for Lighter to Burn");
			TextColor = FLinearColor(1.0f, 0.62f, 0.22f, 1.0f);
		}
		else
		{
			Prompt = FString::Printf(TEXT("Grave (%d/6 Bodies) — Carry a body here & Left Click to dump"), LookedGrave->DumpedBodyCount);
			TextColor = FLinearColor(0.86f, 0.88f, 0.90f, 1.0f);
		}
	}
	else if (LookedBed && FVector::Dist(Shooter->GetActorLocation(), LookedBed->GetActorLocation()) <= 360.0f)
	{
		Prompt = TEXT("[E] Lie in Bed");
		TextColor = FLinearColor(0.75f, 0.92f, 1.0f, 1.0f);
	}
	else if (LookedShop && FVector::Dist(Shooter->GetActorLocation(), LookedShop->GetActorLocation()) <= 420.0f)
	{
		Prompt = TEXT("[Left Click] or [B] Open Barn Shop");
		TextColor = FLinearColor(1.0f, 0.88f, 0.45f, 1.0f);
	}

	if (Prompt.IsEmpty())
	{
		CrosshairPromptBorder->SetVisibility(ESlateVisibility::Collapsed);
	}
	else
	{
		CrosshairPromptText->SetText(FText::FromString(Prompt));
		CrosshairPromptText->SetColorAndOpacity(FSlateColor(TextColor));
		CrosshairPromptBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
	}
}

void UGoldHUDWidget::RefreshTaskList()
{
	UWorld* World = GetWorld();
	UDimensionShiftSubsystem* Sub = (World && World->GetGameInstance())
		? World->GetGameInstance()->GetSubsystem<UDimensionShiftSubsystem>()
		: nullptr;
	if (!Sub || !TaskListHeaderText || !TaskListBodyText || !TaskListCardBorder)
	{
		return;
	}

	if (Sub->bIsStartMenuActive)
	{
		TaskListCardBorder->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}
	TaskListCardBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);

	const bool bInCombat = (Sub->GetCurrentDimension() == EGameDimension::Combat);
	if (UCanvasPanelSlot* TaskSlot = Cast<UCanvasPanelSlot>(TaskListCardBorder->Slot))
	{
		// In Combat, sit cleanly below the top-left orange health bar (Y = 92); in Farm, sit at top-left (Y = 22)
		TaskSlot->SetPosition(bInCombat ? FVector2D(26.0f, 92.0f) : FVector2D(26.0f, 22.0f));
	}

	if (bInCombat)
	{
		TaskListCardBorder->SetBrushColor(FLinearColor(0.11f, 0.035f, 0.04f, 0.86f));
		TaskListHeaderText->SetText(FText::FromString(TEXT("TASKS")));
		TaskListHeaderText->SetColorAndOpacity(FSlateColor(FLinearColor(0.90f, 0.12f, 0.12f, 1.0f)));
		TaskListBodyText->SetText(FText::FromString(TEXT("- Survive and defend your crops")));
		TaskListBodyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.28f, 0.24f, 1.0f)));
		if (TaskListCreepyBodyText)
		{
			TaskListCreepyBodyText->SetVisibility(ESlateVisibility::Collapsed);
		}
		if (TaskListSleepText)
		{
			TaskListSleepText->SetVisibility(ESlateVisibility::Collapsed);
		}
		return;
	}

	// FARM WORLD TASKS
	TaskListCardBorder->SetBrushColor(FLinearColor(0.04f, 0.07f, 0.06f, 0.86f));
	TaskListHeaderText->SetText(FText::FromString(TEXT("TASKS")));
	TaskListHeaderText->SetColorAndOpacity(FSlateColor(FLinearColor(0.62f, 0.96f, 0.70f, 1.0f)));

	bool bAnyPlanted = false;
	bool bAnyWatered = false;
	for (TActorIterator<AFarmPlotBase> It(World); It; ++It)
	{
		AFarmPlotBase* Plot = *It;
		if (IsValid(Plot) && Plot->GetActorLocation().Z < -10000.0f)
		{
			if (Plot->GetCurrentStage() != ECropStage::Empty)
			{
				bAnyPlanted = true;
				if (Plot->IsWatered() || Plot->IsAwaitingSleepGrowth() || Plot->GetCurrentStage() == ECropStage::Mature)
				{
					bAnyWatered = true;
				}
			}
		}
	}

	TArray<FString> NormalLines;
	NormalLines.Add(bAnyPlanted ? TEXT("[x] Plant your crops") : TEXT("[ ] Plant your crops"));
	NormalLines.Add(bAnyWatered ? TEXT("[x] Water your crops") : TEXT("[ ] Water your crops"));

	TaskListBodyText->SetText(FText::FromString(FString::Join(NormalLines, TEXT("\n"))));
	TaskListBodyText->SetColorAndOpacity(FSlateColor(FLinearColor(0.93f, 0.95f, 0.94f, 1.0f)));

	// From the 2nd night / day onward (CurrentDay >= 2): show body burial / burning in corrupted horror text
	if (TaskListCreepyBodyText)
	{
		if (Sub->CurrentDay >= 2)
		{
			AFarmGraveActor* Grave = nullptr;
			for (TActorIterator<AFarmGraveActor> It(World); It; ++It)
			{
				if (IsValid(*It))
				{
					Grave = *It;
					break;
				}
			}

			int32 UnburiedBodies = 0;
			for (TActorIterator<ADeadCivilianBody> It(World); It; ++It)
			{
				ADeadCivilianBody* Body = *It;
				if (IsValid(Body) && Body->GetActorLocation().Z < -10000.0f && Body->GetActorLocation().Z > -20040.0f)
				{
					++UnburiedBodies;
				}
			}

			FString CreepyLine;
			if (Grave && Grave->IsFullForBurning())
			{
				CreepyLine = TEXT("[ ] Burn the bodies (Equip Lighter [2])");
			}
			else if (Grave && Grave->IsBurning())
			{
				CreepyLine = TEXT("[...] Burning the bodies...");
			}
			else if (UnburiedBodies > 0)
			{
				CreepyLine = FString::Printf(TEXT("[ ] Bury the bodies (%d left)"), UnburiedBodies);
			}
			else
			{
				CreepyLine = TEXT("[x] Bury the bodies");
			}

			TaskListCreepyBodyText->SetText(FText::FromString(CreepyLine));
			TaskListCreepyBodyText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		}
		else
		{
			TaskListCreepyBodyText->SetVisibility(ESlateVisibility::Collapsed);
		}
	}

	// "Go to sleep" ONLY appears once the clock hits 12:00 AM (IsNightWindow() == true)
	if (TaskListSleepText)
	{
		TaskListSleepText->SetVisibility(Sub->IsNightWindow()
			? ESlateVisibility::SelfHitTestInvisible
			: ESlateVisibility::Collapsed);
	}
}

void UGoldHUDWidget::RefreshClockDisplay()
{
	UWorld* World = GetWorld();
	UDimensionShiftSubsystem* Sub = (World && World->GetGameInstance())
		? World->GetGameInstance()->GetSubsystem<UDimensionShiftSubsystem>()
		: nullptr;
	if (!Sub || !ClockTimeText || !ClockPhaseText || !ClockShiftStatusText)
	{
		return;
	}

	const bool bIsNight = Sub->IsNightWindow();
	const bool bInCombat = (Sub->GetCurrentDimension() == EGameDimension::Combat);
	const bool bDev = Sub->IsDeveloperModeEnabled();

	ClockTimeText->SetText(FText::FromString(
		FString::Printf(TEXT("%s  (%s)"), *Sub->GetFormattedTime24H(), *Sub->GetFormattedTime12H())
	));

	if (bIsNight)
	{
		ClockTimeText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.45f, 0.38f, 1.0f)));
		ClockPhaseText->SetText(FText::FromString(FString::Printf(TEXT("DAY %d  |  ZOMBIE NIGHT (00:00 - 06:00)"), Sub->CurrentDay)));
		ClockPhaseText->SetColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.65f, 0.58f, 1.0f)));

		if (ClockCardBorder)
		{
			ClockCardBorder->SetBrushColor(FLinearColor(0.11f, 0.035f, 0.04f, 0.90f));
		}

		if (bInCombat)
		{
			ClockShiftStatusText->SetText(FText::FromString(
				bDev ? TEXT("FARM SHIFT UNLOCKS AT 06:00  |  [+] +1m") : TEXT("FARM SHIFT UNLOCKS AT 06:00")
			));
			ClockShiftStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.95f, 0.72f, 0.42f, 1.0f)));
		}
		else
		{
			const bool bSleeping = Sub->IsPlayerSleepingInBed();
			FString StatusText = bSleeping
				? TEXT("SLEEPING - PRESS [LEFT SHIFT] TO ENTER COMBAT")
				: TEXT("12:00 AM - SLEEP IN FARMHOUSE BED [E]");
			if (bDev)
			{
				StatusText += TEXT("  |  [+] +1m");
			}
			ClockShiftStatusText->SetText(FText::FromString(StatusText));
			ClockShiftStatusText->SetColorAndOpacity(FSlateColor(bSleeping
				? FLinearColor(0.40f, 1.0f, 0.55f, 1.0f)
				: FLinearColor(1.0f, 0.82f, 0.35f, 1.0f)));
		}
	}
	else
	{
		ClockTimeText->SetColorAndOpacity(FSlateColor(FLinearColor(0.98f, 0.94f, 0.72f, 1.0f)));
		ClockPhaseText->SetText(FText::FromString(FString::Printf(TEXT("DAY %d  |  FARM HOURS (06:00 - 00:00)"), Sub->CurrentDay)));
		ClockPhaseText->SetColorAndOpacity(FSlateColor(FLinearColor(0.58f, 0.96f, 0.68f, 1.0f)));

		if (ClockCardBorder)
		{
			ClockCardBorder->SetBrushColor(FLinearColor(0.04f, 0.08f, 0.06f, 0.90f));
		}

		if (!bInCombat)
		{
			ClockShiftStatusText->SetText(FText::FromString(
				bDev ? TEXT("SHIFT TO COMBAT AT 12:00 AM  |  [+] +1m") : TEXT("SHIFT TO COMBAT AT 12:00 AM")
			));
			ClockShiftStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.78f, 0.45f, 1.0f)));
		}
		else
		{
			ClockShiftStatusText->SetText(FText::FromString(
				bDev ? TEXT("[LEFT SHIFT] RETURN TO FARM UNLOCKED!  |  [+] +1m") : TEXT("[LEFT SHIFT] RETURN TO FARM UNLOCKED!")
			));
			ClockShiftStatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.40f, 1.0f, 0.55f, 1.0f)));
		}
	}
}

void UGoldHUDWidget::HandleGoldChanged(int32 NewGold, int32 Delta)
{
	bool bDevMode = false;
	if (UWorld* World = GetWorld())
	{
		if (UGameInstance* GI = World->GetGameInstance())
		{
			if (UDimensionShiftSubsystem* Sub = GI->GetSubsystem<UDimensionShiftSubsystem>())
			{
				bDevMode = Sub->IsDeveloperModeEnabled();
			}
		}
	}

	if (GoldAmountText)
	{
		GoldAmountText->SetText(FText::FromString(
			bDevMode
			? TEXT("GOLD: INF (DEV)")
			: FString::Printf(TEXT("GOLD: %d"), NewGold)
		));
	}

	if (GoldDeltaText && Delta != 0)
	{
		const bool bPositive = (Delta > 0);
		GoldDeltaText->SetColorAndOpacity(FSlateColor(bPositive
			? FLinearColor(0.35f, 1.0f, 0.45f, 1.0f)
			: FLinearColor(1.0f, 0.35f, 0.30f, 1.0f)));
		GoldDeltaText->SetText(FText::FromString(bPositive
			? FString::Printf(TEXT("+%d"), Delta)
			: FString::Printf(TEXT("%d"), Delta)));
		GoldDeltaText->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
		GoldDeltaText->SetRenderOpacity(1.0f);
		DeltaDisplayRemaining = 1.4f;
	}
}

namespace
{
	/**
	 * Read-only lookup of the player's tactical flashlight.
	 *
	 * AShooterCharacter::TacticalFlashlight is a PRIVATE member (UHT's GENERATED_BODY() leaves the
	 * class in a private section, and there is no getter), and ShooterCharacter.h/.cpp must not be
	 * edited, so the light is located without touching that class: first by its fixed native
	 * component name, then through reflection on the UPROPERTY as a fallback. Never mutates anything.
	 *
	 * @return The flashlight component, or nullptr when it cannot be resolved.
	 */
	USpotLightComponent* FindTacticalFlashlight(const AShooterCharacter* Shooter)
	{
		if (!IsValid(Shooter))
		{
			return nullptr;
		}

		// Fast path: the flashlight is a native subobject named "TacticalFlashlight" on the pawn.
		TArray<USpotLightComponent*> SpotLights;
		Shooter->GetComponents<USpotLightComponent>(SpotLights);
		for (USpotLightComponent* Light : SpotLights)
		{
			if (IsValid(Light) && Light->GetName() == TEXT("TacticalFlashlight"))
			{
				return Light;
			}
		}

		// Fallback: read the private-but-reflected TacticalFlashlight UPROPERTY directly.
		if (FProperty* LightProperty = AShooterCharacter::StaticClass()->FindPropertyByName(FName(TEXT("TacticalFlashlight"))))
		{
			if (FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(LightProperty))
			{
				return Cast<USpotLightComponent>(ObjectProperty->GetObjectPropertyValue_InContainer(Shooter));
			}
		}

		return nullptr;
	}
}

void UGoldHUDWidget::RefreshFlashlightHint()
{
	if (!FlashlightHintBorder || !FlashlightHintText)
	{
		return;
	}

	UWorld* World = GetWorld();
	UDimensionShiftSubsystem* Sub = (World && World->GetGameInstance())
		? World->GetGameInstance()->GetSubsystem<UDimensionShiftSubsystem>()
		: nullptr;

	// The hint exists only for the dark Zombie world: collapse it in Farm and on the Start Menu.
	if (!Sub || Sub->bIsStartMenuActive || Sub->GetCurrentDimension() != EGameDimension::Combat)
	{
		FlashlightHintBorder->SetVisibility(ESlateVisibility::Collapsed);
		return;
	}

	// Live state: AShooterCharacter keeps the spotlight's visibility in sync with bIsFlashlightOn.
	const USpotLightComponent* TacticalLight = FindTacticalFlashlight(Cast<AShooterCharacter>(GetOwningPlayerPawn()));
	const bool bFlashlightOn = (TacticalLight != nullptr) && TacticalLight->IsVisible();

	FlashlightHintText->SetText(FText::FromString(bFlashlightOn
		? TEXT("[F] Flashlight: ON")
		: TEXT("[F] Flashlight: OFF")));

	// Warm amber while OFF so the hint catches the eye in the dark; soft cool white while ON.
	FlashlightHintText->SetColorAndOpacity(FSlateColor(bFlashlightOn
		? FLinearColor(0.88f, 0.94f, 1.00f, 1.00f)
		: FLinearColor(1.00f, 0.72f, 0.28f, 1.00f)));

	FlashlightHintBorder->SetBrushColor(bFlashlightOn
		? FLinearColor(0.05f, 0.07f, 0.10f, 0.82f)
		: FLinearColor(0.10f, 0.06f, 0.03f, 0.84f));

	FlashlightHintBorder->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
}
