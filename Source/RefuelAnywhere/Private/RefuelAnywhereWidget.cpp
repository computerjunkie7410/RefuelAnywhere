#include "RefuelAnywhereWidget.h"
#include "RefuelAnywhereSubsystem.h"
#include "FGPlayerController.h"
#include "Blueprint/WidgetTree.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/TextBlock.h"
#include "Kismet/SMLBlueprintWidgetLibrary.h"
#include "Styling/CoreStyle.h"
#include "UObject/UnrealType.h"
#include "WheeledVehicles/FGDockingStationIdentifier.h"
#include "WheeledVehicles/FGWheeledVehicleIdentifier.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RefuelAnywhere"

namespace
{
    constexpr float ColumnPadding = 6.0f;

    UUserWidget* FindCurrentRouteLabel(const UWidgetTree* Tree)
    {
        return Tree ? Cast<UUserWidget>(Tree->FindWidget(TEXT("mTimeTableLabel"))) : nullptr;
    }
}

TSharedRef<SWidget> URefuelAnywhereWidget::RebuildWidget()
{
    const TWeakObjectPtr<URefuelAnywhereWidget> WeakThis(this);
    return SNew(SBox).Padding(FMargin(ColumnPadding, 0)).VAlign(VAlign_Center)
        .Visibility_Lambda([WeakThis] {
            const auto* Self = WeakThis.Get();
            return Self && Self->ResolveContext().bCurrentRoute ? EVisibility::Visible : EVisibility::Collapsed;
        })
        [SNew(SCheckBox)
            .IsEnabled_Lambda([WeakThis] {
                const auto* Self = WeakThis.Get();
                if (!Self) return false;
                const auto Context = Self->ResolveContext();
                return Context.HasRouteStop() && ARefuelAnywhereSubsystem::Get(Self->GetWorld());
            })
            .IsChecked_Lambda([WeakThis] {
                const auto* Self = WeakThis.Get();
                if (!Self) return ECheckBoxState::Unchecked;
                const auto Context = Self->ResolveContext();
                const auto* State = ARefuelAnywhereSubsystem::Get(Self->GetWorld());
                return State && Context.Vehicle && State->IsFuelStation(Context.Vehicle, Context.Station)
                    ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
            })
            .OnCheckStateChanged_Lambda([WeakThis](ECheckBoxState Checked) {
                if (auto* Self = WeakThis.Get()) Self->SetFuelStation(Checked == ECheckBoxState::Checked);
            })
            .ToolTipText(LOCTEXT("FuelStationTip", "Refuel Only: take fuel here without loading or unloading cargo. Applies only to this vehicle's route."))];
}

FRefuelAnywhereRowContext URefuelAnywhereWidget::ResolveContext() const
{
    FRefuelAnywhereRowContext Result;
    UUserWidget* Row = GetTypedOuter<UUserWidget>();
    if (!Row) return Result;
    Result.Player = GetOwningPlayer();

    // These properties belong to BPW_VehiclePath_ListItem, shared by both route columns.
    const auto* Current = FindFProperty<FBoolProperty>(Row->GetClass(), TEXT("mIsInCurrentTimeTable"));
    Result.bCurrentRoute = Current && Current->GetPropertyValue_InContainer(Row);
    const auto* Guid = FindFProperty<FStructProperty>(Row->GetClass(), TEXT("mGuid"));
    if (Guid && Guid->Struct == TBaseStructure<FGuid>::Get())
    {
        Result.Station = *Guid->ContainerPtrToValuePtr<FGuid>(Row);
    }
    if (!Result.Station.IsValid())
    {
        if (const auto* Property = FindFProperty<FObjectPropertyBase>(Row->GetClass(), TEXT("mDockingStation")))
        {
            if (const auto* Station = Cast<AFGDockingStationIdentifier>(Property->GetObjectPropertyValue_InContainer(Row)))
            {
                Result.Station = Station->GetPathNodeGUID();
            }
        }
    }

    // Follow the logical UMG hierarchy: dynamically created rows may have a player/world outer.
    for (UUserWidget* Owner = Row; Owner;)
    {
        if (auto* Player = Owner->GetOwningPlayer()) Result.Player = Player;
        if (const auto* Property = FindFProperty<FObjectPropertyBase>(Owner->GetClass(), TEXT("mVehicleIdentifier")))
        {
            Result.Vehicle = Cast<AFGWheeledVehicleIdentifier>(Property->GetObjectPropertyValue_InContainer(Owner));
            break;
        }
        if (!Owner->GetParent()) break; // A row being dragged may be temporarily detached.
        Owner = USMLBlueprintWidgetLibrary::FindParentWidgetOfClass(Owner, UUserWidget::StaticClass(), 0);
    }
    return Result;
}

void URefuelAnywhereWidget::SetFuelStation(bool bFuelOnly)
{
    const auto Context = ResolveContext();
    if (!Context.HasRouteStop() || !IsValid(Context.Vehicle)) return;
    auto* Controller = Cast<AFGPlayerController>(Context.Player);
    auto* Remote = Controller ? Controller->GetRemoteCallObjectOfClass<URefuelAnywhereRemoteCallObject>() : nullptr;
    if (Remote) Remote->Server_SetFuelStation(Context.Vehicle, Context.Station, bFuelOnly);
}

URefuelAnywhereHeaderWidget::URefuelAnywhereHeaderWidget(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    SetVisibility(ESlateVisibility::HitTestInvisible);
}

TSharedRef<SWidget> URefuelAnywhereHeaderWidget::RebuildWidget()
{
    FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle(TEXT("Regular"), 12);
    const auto* Owner = GetTypedOuter<UUserWidget>();
    const auto* Label = FindCurrentRouteLabel(Owner ? Owner->WidgetTree : nullptr);
    if (Label && Label->WidgetTree)
    {
        Label->WidgetTree->ForEachWidget([&Font](UWidget* Widget) {
            if (const auto* Text = Cast<UTextBlock>(Widget)) Font = Text->GetFont();
        });
    }

    return SNew(SBox).HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(FMargin(0, 0, ColumnPadding, 0))
        [SNew(STextBlock).Font(Font).Text(LOCTEXT("RefuelOnlyHeader", "Refuel Only"))];
}

void URefuelAnywhereHeaderSlot::SetupPanelSlot(UPanelSlot* InPanelSlot)
{
    auto* Slot = Cast<UCanvasPanelSlot>(InPanelSlot);
    auto* Tree = Slot ? Slot->GetTypedOuter<UWidgetTree>() : nullptr;
    const auto* Label = FindCurrentRouteLabel(Tree);
    const auto* LabelSlot = Label ? Cast<UCanvasPanelSlot>(Label->Slot) : nullptr;
    if (Slot && LabelSlot)
    {
        // Read the existing header bounds in both SML's archetype and live-widget paths.
        Slot->SetLayout(LabelSlot->GetLayout());
        Slot->SetZOrder(LabelSlot->GetZOrder() + 1);
    }
}

#undef LOCTEXT_NAMESPACE
