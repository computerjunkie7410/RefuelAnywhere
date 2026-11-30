#if WITH_DEV_AUTOMATION_TESTS
#include "RefuelAnywhereSubsystem.h"
#include "RefuelAnywhereWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "EngineUtils.h"
#include "UObject/CoreRedirects.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/UnrealType.h"
#include "WheeledVehicles/FGWheeledVehicleIdentifier.h"
#include "Components/VerticalBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/OverlaySlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Patching/WidgetBlueprintHookManager.h"
#include "GameFramework/PlayerController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRefuelAnywhereRouteRowTest, "RefuelAnywhere.UI.CurrentRouteRows",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRefuelAnywhereRouteRowTest::RunTest(const FString& Parameters)
{
    const auto* Module = GetDefault<URefuelAnywhereGameInstanceModule>();
    if (!TestEqual(TEXT("Route checkbox and column header hooks"), Module->WidgetBlueprintHooks.Num(), 2)) return false;
    const auto* Hook = Module->WidgetBlueprintHooks[0].Get();
    auto* Parent = Hook->ResolveParentWidgetOnArchetype();
    if (!TestNotNull(TEXT("Actual station row hook target resolves"), Parent)) return false;
    if (!TestTrue(TEXT("Checkbox uses the outer station/action row"), Parent->IsA<UHorizontalBox>())) return false;
    const auto* RowTree = Parent->GetTypedOuter<UWidgetTree>();
    const auto* RemoveButton = RowTree ? RowTree->FindWidget(TEXT("mRemoveButton")) : nullptr;
    TestTrue(TEXT("Checkbox is appended outside the compact station-name panel"), RemoveButton && RemoveButton->GetParent() == Parent);
    const auto* RowSlot = Cast<UOverlaySlot>(Parent->Slot);
    TestTrue(TEXT("Outer row stretches across its column"), RowSlot && RowSlot->GetHorizontalAlignment() == HAlign_Fill);
    bool bHasFillChild = false;
    for (const auto* Child : Parent->GetAllChildren())
        if (const auto* ChildSlot = Cast<UHorizontalBoxSlot>(Child->Slot))
            bHasFillChild |= ChildSlot->GetSize().SizeRule == ESlateSizeRule::Fill;
    TestTrue(TEXT("Existing fill space pushes a trailing checkbox to the right edge"), bHasFillChild);
    TestNull(TEXT("Optional slot configuration stays unset"), Hook->SlotConfiguration.Get());

    const auto* Header = Module->WidgetBlueprintHooks[1].Get();
    auto* HeaderParent = Header->ResolveParentWidgetOnArchetype();
    if (!TestTrue(TEXT("Header target resolves to the route manager canvas"), HeaderParent && HeaderParent->IsA<UCanvasPanel>())) return false;
    if (!TestTrue(TEXT("Header uses the mod's canvas handler, not SML's generic handler"),
        Header->SlotConfiguration && Header->SlotConfiguration->IsA<URefuelAnywhereHeaderSlot>())) return false;
    const auto* HeaderTree = HeaderParent->GetTypedOuter<UWidgetTree>();
    if (!TestNotNull(TEXT("Header belongs to a widget tree"), HeaderTree)) return false;
    const auto* CurrentRouteLabel = HeaderTree->FindWidget(TEXT("mTimeTableLabel"));
    const auto* CurrentRouteSlot = CurrentRouteLabel ? Cast<UCanvasPanelSlot>(CurrentRouteLabel->Slot) : nullptr;
    if (!TestNotNull(TEXT("Current Route header has canvas bounds"), CurrentRouteSlot)) return false;
    auto* HeaderSlot = NewObject<UCanvasPanelSlot>(HeaderParent);
    Header->SlotConfiguration->SetupPanelSlot(HeaderSlot);
    const auto HeaderLayout = HeaderSlot->GetLayout();
    const auto CurrentLayout = CurrentRouteSlot->GetLayout();
    TestTrue(TEXT("Refuel Only stays in the existing header rectangle"),
        HeaderLayout.Offsets == CurrentLayout.Offsets && HeaderLayout.Alignment == CurrentLayout.Alignment
        && HeaderLayout.Anchors.Minimum == CurrentLayout.Anchors.Minimum && HeaderLayout.Anchors.Maximum == CurrentLayout.Anchors.Maximum);
    TestTrue(TEXT("New header draws above the existing header background"), HeaderSlot->GetZOrder() > CurrentRouteSlot->GetZOrder());

    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* TruckA = World->SpawnActor<AFGWheeledVehicleIdentifier>();
    auto* TruckB = World->SpawnActor<AFGWheeledVehicleIdentifier>();
    auto* ManagerClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/FactoryGame/Buildable/Vehicle/BPW_VehiclePathManager.BPW_VehiclePathManager_C"));
    if (!TestNotNull(TEXT("Real route manager class loads"), ManagerClass)) return false;
    auto* Manager = NewObject<UUserWidget>(World, ManagerClass);
    auto* Controller = World->SpawnActor<APlayerController>();
    auto* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
    LocalPlayer->PlayerController = Controller;
    Controller->Player = LocalPlayer;
    if (!World->GetFirstPlayerController()) World->AddController(Controller);
    Manager->SetPlayerContext(FLocalPlayerContext(LocalPlayer, World));
    Manager->WidgetTree = NewObject<UWidgetTree>(Manager);
    auto* RoutePanel = Manager->WidgetTree->ConstructWidget<UVerticalBox>();
    Manager->WidgetTree->RootWidget = RoutePanel;

    // A row may be owned by the world/player rather than the manager; follow logical parents.
    auto* Row = NewObject<UUserWidget>(World, Hook->WidgetClass.LoadSynchronous());
    Row->WidgetTree = NewObject<UWidgetTree>(Row);
    auto* InlinePanel = Row->WidgetTree->ConstructWidget<UHorizontalBox>();
    Row->WidgetTree->RootWidget = InlinePanel;
    auto* Checkbox = NewObject<URefuelAnywhereWidget>(Row->WidgetTree);
    InlinePanel->AddChild(Checkbox);
    RoutePanel->AddChild(Row);
    auto* VehicleProperty = FindFProperty<FObjectPropertyBase>(ManagerClass, TEXT("mVehicleIdentifier"));
    auto* CurrentProperty = FindFProperty<FBoolProperty>(Row->GetClass(), TEXT("mIsInCurrentTimeTable"));
    auto* StationProperty = FindFProperty<FStructProperty>(Row->GetClass(), TEXT("mGuid"));
    if (!VehicleProperty || !CurrentProperty || !StationProperty)
    {
        AddError(TEXT("The game route row/manager context properties changed"));
        return false;
    }
    const FGuid StationA = FGuid::NewGuid(), StationB = FGuid::NewGuid();
    VehicleProperty->SetObjectPropertyValue_InContainer(Manager, TruckA);
    *StationProperty->ContainerPtrToValuePtr<FGuid>(Row) = StationA;
    CurrentProperty->SetPropertyValue_InContainer(Row, false);
    TestFalse(TEXT("Available Stations rows do not expose the checkbox"), Checkbox->ResolveContext().bCurrentRoute);
    CurrentProperty->SetPropertyValue_InContainer(Row, true);
    auto Context = Checkbox->ResolveContext();
    TestTrue(TEXT("Current Route rows expose the checkbox"), Context.bCurrentRoute);
    TestTrue(TEXT("Checkbox resolves this route's vehicle via logical parents"), Context.Vehicle == TruckA);
    TestTrue(TEXT("Checkbox resolves this row's station GUID"), Context.Station == StationA);
    TestTrue(TEXT("Fresh world-owned rows use the route manager's player context"), Context.Player == Controller);
    TestTrue(TEXT("A newly added stop is editable before the vehicle route is committed"), Context.HasRouteStop());
    CurrentProperty->SetPropertyValue_InContainer(Row, false);
    TestFalse(TEXT("Available Stations controls stay disabled"), Checkbox->ResolveContext().HasRouteStop());
    CurrentProperty->SetPropertyValue_InContainer(Row, true);
    *StationProperty->ContainerPtrToValuePtr<FGuid>(Row) = StationB;
    VehicleProperty->SetObjectPropertyValue_InContainer(Manager, TruckB);
    Context = Checkbox->ResolveContext();
    TestTrue(TEXT("Reused/reordered row reads its current station"), Context.Station == StationB);
    TestTrue(TEXT("Changing vehicles does not retain the previous route"), Context.Vehicle == TruckB);
    RoutePanel->RemoveChild(Row);
    TestNull(TEXT("A detached drag row does not edit another route"), Checkbox->ResolveContext().Vehicle);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRefuelAnywhereSavedRoutesTest, "RefuelAnywhere.Routes.SavedPolicy",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRefuelAnywhereSavedRoutesTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    auto* State = World->SpawnActor<ARefuelAnywhereSubsystem>();
    auto* OtherState = World->SpawnActor<ARefuelAnywhereSubsystem>();
    auto* TruckA = World->SpawnActor<AFGWheeledVehicleIdentifier>();
    auto* TruckB = World->SpawnActor<AFGWheeledVehicleIdentifier>();
    const FGuid Fuel = FGuid::NewGuid(), Cargo = FGuid::NewGuid();
    const FGuid Draft = FGuid::NewGuid();
    auto* RouteProperty = FindFProperty<FArrayProperty>(TruckA->GetClass(), TEXT("mVehicleRoute"));
    auto& Route = *RouteProperty->ContainerPtrToValuePtr<TArray<FGuid>>(TruckA);
    Route = {Cargo, Fuel};
    TestFalse(TEXT("Existing routes default to normal cargo stops"), State->IsFuelStation(TruckA, Fuel));

    // Seed the same SaveGame property Unreal restores when a world is loaded.
    auto* SavedProperty = FindFProperty<FArrayProperty>(State->GetClass(), TEXT("Routes"));
    auto& SavedRoutes = *SavedProperty->ContainerPtrToValuePtr<TArray<FRefuelAnywhereRoute>>(State);
    auto& Entry = SavedRoutes.AddDefaulted_GetRef();
    Entry.Vehicle = TruckA;
    Entry.FuelStations = {Fuel};
    Entry.PendingFuelStations = {Draft};
    State->SanitizeRoutes();
    TestTrue(TEXT("An uncommitted station choice survives ordinary refreshes"), State->IsFuelStation(TruckA, Draft));
    TestTrue(TEXT("Selected station is fuel-only for its truck"), State->IsFuelStation(TruckA, Fuel));
    TestFalse(TEXT("Same station remains a cargo stop for another truck"), State->IsFuelStation(TruckB, Fuel));
    TestFalse(TEXT("Other stations on the same route remain cargo stops"), State->IsFuelStation(TruckA, Cargo));

    TArray<uint8> Bytes;
    FMemoryWriter Writer(Bytes);
    FObjectAndNameAsStringProxyArchive Save(Writer, false);
    Save.ArIsSaveGame = true;
    State->Serialize(Save);
    FMemoryReader Reader(Bytes);
    FObjectAndNameAsStringProxyArchive Load(Reader, true);
    Load.ArIsSaveGame = true;
    OtherState->Serialize(Load);
    TestTrue(TEXT("Fuel designation survives SaveGame serialization"), OtherState->IsFuelStation(TruckA, Fuel));
    TestFalse(TEXT("Reload does not change another truck"), OtherState->IsFuelStation(TruckB, Fuel));
    TestFalse(TEXT("Uncommitted station choices are excluded from the save"), OtherState->IsFuelStation(TruckA, Draft));
    State->SanitizeRoutes(TruckB);
    TestTrue(TEXT("Another vehicle's commit leaves draft choices alone"), State->IsFuelStation(TruckA, Draft));
    State->SanitizeRoutes(TruckA);
    TestFalse(TEXT("A commit discards choices for stops left out of the route"), State->IsFuelStation(TruckA, Draft));
    SavedRoutes[0].PendingFuelStations = {Draft};
    Route.Add(Draft);
    State->SanitizeRoutes(TruckA);
    TestTrue(TEXT("Committing a new stop preserves its fuel-only choice"), State->IsFuelStation(TruckA, Draft));
    TestTrue(TEXT("Committed choice moves into persisted route state"), SavedRoutes[0].FuelStations.Contains(Draft));
    TestTrue(TEXT("Committed draft state is cleared"), SavedRoutes[0].PendingFuelStations.IsEmpty());

    Route = {Fuel, Cargo, Fuel};
    State->SanitizeRoutes();
    TestTrue(TEXT("Reorder and repeated visits preserve station designation"), State->IsFuelStation(TruckA, Fuel));
    Route = {Cargo};
    State->SanitizeRoutes();
    Route.Add(Fuel);
    TestFalse(TEXT("Remove then re-add restores normal cargo behavior"), State->IsFuelStation(TruckA, Fuel));
    State->SetFuelStation(TruckB, FGuid(), true);
    TestFalse(TEXT("An invalid station cannot become fuel-only"), State->IsFuelStation(TruckB, FGuid()));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRefuelAnywhereLegacySaveTest, "RefuelAnywhere.Migration.LegacySave",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRefuelAnywhereLegacySaveTest::RunTest(const FString& Parameters)
{
    FSoftClassPath LegacyClass(TEXT("/Script/GlobalRefuel.GlobalRefuelSubsystem"));
    // Resolve the redirect before passing the path to LoadClass.
    TestTrue(TEXT("Legacy class path has a core redirect"), LegacyClass.FixupCoreRedirects());
    auto* RedirectedClass = LegacyClass.TryLoadClass<AActor>();
    if (!TestTrue(TEXT("Old saved class loads as the renamed subsystem"),
        RedirectedClass == ARefuelAnywhereSubsystem::StaticClass())) return false;
    const auto RedirectedStruct = FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Struct,
        FCoreRedirectObjectName(TEXT("/Script/GlobalRefuel.GlobalRefuelRoute")));
    TestTrue(TEXT("Saved route struct redirects to the renamed type"),
        RedirectedStruct == FCoreRedirectObjectName(TEXT("/Script/RefuelAnywhere.RefuelAnywhereRoute")));

    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    FActorSpawnParameters SpawnParameters;
    SpawnParameters.Name = TEXT("GlobalRefuel_GlobalRefuelSubsystem");
    auto* State = World->SpawnActor<ARefuelAnywhereSubsystem>(RedirectedClass, SpawnParameters);
    auto* Truck = World->SpawnActor<AFGWheeledVehicleIdentifier>();
    const FGuid Station = FGuid::NewGuid();
    auto* SavedProperty = FindFProperty<FArrayProperty>(State->GetClass(), TEXT("Routes"));
    auto& SavedRoutes = *SavedProperty->ContainerPtrToValuePtr<TArray<FRefuelAnywhereRoute>>(State);
    auto& Route = SavedRoutes.AddDefaulted_GetRef();
    Route.Vehicle = Truck;
    Route.FuelStations = {Station};

    TestTrue(TEXT("Legacy actor is adopted before SML registration"), ARefuelAnywhereSubsystem::MigrateLegacyActor(World));
    TestTrue(TEXT("Adopted name matches the new SML plugin-and-class identity"),
        State->GetFName() == FName(TEXT("RefuelAnywhere_RefuelAnywhereSubsystem")));
    TestTrue(TEXT("Adoption retains saved refuel-only choices"), State->IsFuelStation(Truck, Station));
    TestFalse(TEXT("Migration does not rename an already migrated actor"), ARefuelAnywhereSubsystem::MigrateLegacyActor(World));
    int32 SubsystemCount = 0;
    for (TActorIterator<ARefuelAnywhereSubsystem> It(World); It; ++It) ++SubsystemCount;
    TestEqual(TEXT("Migration does not duplicate the settings actor"), SubsystemCount, 1);
    return true;
}

#endif
