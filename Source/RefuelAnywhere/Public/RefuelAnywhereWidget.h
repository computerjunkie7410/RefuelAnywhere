#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Patching/WidgetBlueprintHookManager.h"
#include "RefuelAnywhereWidget.generated.h"

class AFGWheeledVehicleIdentifier;
class APlayerController;

struct FRefuelAnywhereRowContext
{
    AFGWheeledVehicleIdentifier* Vehicle = nullptr;
    APlayerController* Player = nullptr;
    FGuid Station;
    bool bCurrentRoute = false;

    bool HasRouteStop() const { return Vehicle && Station.IsValid() && bCurrentRoute; }
};

UCLASS()
class REFUELANYWHERE_API URefuelAnywhereWidget : public UUserWidget
{
    GENERATED_BODY()
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
private:
    FRefuelAnywhereRowContext ResolveContext() const;
    void SetFuelStation(bool bFuelOnly);

    friend class FRefuelAnywhereRouteRowTest;
};

UCLASS()
class REFUELANYWHERE_API URefuelAnywhereHeaderWidget : public UUserWidget
{
    GENERATED_BODY()
public:
    URefuelAnywhereHeaderWidget(const FObjectInitializer& ObjectInitializer);
protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
};

UCLASS()
class REFUELANYWHERE_API URefuelAnywhereHeaderSlot : public UWidgetBlueprintHookSlot
{
    GENERATED_BODY()
public:
    virtual void SetupPanelSlot(UPanelSlot* InPanelSlot) override;
};
