#include "RefuelAnywhereSubsystem.h"
#include "RefuelAnywhereWidget.h"
#include "Buildables/FGBuildableDockingStation.h"
#include "WheeledVehicles/FGDockingStationIdentifier.h"
#include "WheeledVehicles/FGVehicleSubsystem.h"
#include "WheeledVehicles/FGWheeledVehicle.h"
#include "WheeledVehicles/FGWheeledVehicleIdentifier.h"
#include "Net/UnrealNetwork.h"
#include "EngineUtils.h"
#include "Patching/WidgetBlueprintHookManager.h"
#include "Subsystem/SubsystemActorManager.h"

ARefuelAnywhereSubsystem::ARefuelAnywhereSubsystem()
{
    ReplicationPolicy = ESubsystemReplicationPolicy::SpawnOnServer_Replicate;
    bReplicates = true;
    bAlwaysRelevant = true;
}

ARefuelAnywhereSubsystem* ARefuelAnywhereSubsystem::Get(const UWorld* World)
{
    auto* Manager = World ? World->GetSubsystem<USubsystemActorManager>() : nullptr;
    return Manager ? Manager->GetSubsystemActor<ARefuelAnywhereSubsystem>() : nullptr;
}

bool ARefuelAnywhereSubsystem::MigrateLegacyActor(UWorld* World)
{
    if (!World || World->GetNetMode() == NM_Client) return false;
    const FName LegacyName(TEXT("GlobalRefuel_GlobalRefuelSubsystem"));
    const FName CurrentName(TEXT("RefuelAnywhere_RefuelAnywhereSubsystem"));
    ARefuelAnywhereSubsystem* LegacyActor = nullptr;
    for (TActorIterator<ARefuelAnywhereSubsystem> It(World); It; ++It)
    {
        if (It->GetFName() == CurrentName) return false;
        if (It->GetFName() == LegacyName) LegacyActor = *It;
    }
    // SML finds saved subsystem actors by this plugin-and-class name before spawning a new one.
    return LegacyActor && LegacyActor->Rename(*CurrentName.ToString(), nullptr,
        REN_DontCreateRedirectors | REN_NonTransactional);
}

void ARefuelAnywhereSubsystem::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(ARefuelAnywhereSubsystem, Routes);
}

bool ARefuelAnywhereSubsystem::IsFuelStation(const AFGWheeledVehicleIdentifier* Vehicle, const FGuid& Station) const
{
    const auto* Route = Routes.FindByPredicate([Vehicle](const auto& Entry) { return Entry.Vehicle == Vehicle; });
    return Route && (Route->FuelStations.Contains(Station) || Route->PendingFuelStations.Contains(Station));
}

bool ARefuelAnywhereSubsystem::ShouldSkipCargo(const AFGBuildableDockingStation* Station) const
{
    const auto* Vehicle = Cast<AFGWheeledVehicle>(Station->GetDockedActor());
    const auto* Identifier = Vehicle ? Vehicle->GetVehicleIdentifier() : nullptr;
    const auto* StationIdentifier = Station->GetStationIdentifier();
    return Identifier && Identifier->IsAutopilotEnabled() && StationIdentifier
        && Identifier->GetVehicleRoute().Contains(StationIdentifier->GetPathNodeGUID())
        && IsFuelStation(Identifier, StationIdentifier->GetPathNodeGUID());
}

void ARefuelAnywhereSubsystem::SetFuelStation(AFGWheeledVehicleIdentifier* Vehicle, const FGuid& Station, bool bFuelOnly)
{
    const auto* Vehicles = AFGVehicleSubsystem::Get(GetWorld());
    if (!HasAuthority() || !IsValid(Vehicle) || Vehicle->GetWorld() != GetWorld() || !Station.IsValid()
        || !Vehicles || !Vehicles->FindDockingStationIdentifierForPathNodeGuid(Station)) return;

    auto* Route = Routes.FindByPredicate([Vehicle](const auto& Entry) { return Entry.Vehicle == Vehicle; });
    if (!Route && bFuelOnly)
    {
        Route = &Routes.AddDefaulted_GetRef();
        Route->Vehicle = Vehicle;
    }
    if (Route)
    {
        if (bFuelOnly) Route->PendingFuelStations.AddUnique(Station);
        else
        {
            Route->FuelStations.Remove(Station);
            Route->PendingFuelStations.Remove(Station);
        }
    }
    SanitizeRoutes();
}

void ARefuelAnywhereSubsystem::SanitizeRoutes(AFGWheeledVehicleIdentifier* UpdatedVehicle)
{
    if (!HasAuthority()) return;
    for (auto& Route : Routes)
    {
        if (!IsValid(Route.Vehicle)) continue;
        const auto& VehicleRoute = Route.Vehicle->GetVehicleRoute();
        const bool bRouteCommitted = Route.Vehicle == UpdatedVehicle;
        Route.PendingFuelStations.RemoveAll([&Route, &VehicleRoute, bRouteCommitted](const FGuid& Station) {
            if (VehicleRoute.Contains(Station))
            {
                Route.FuelStations.AddUnique(Station);
                return true;
            }
            // A completed route edit discards choices for stops that were not retained.
            return bRouteCommitted;
        });
        Route.FuelStations.RemoveAll([&VehicleRoute](const FGuid& Station) {
            return !VehicleRoute.Contains(Station);
        });
    }
    Routes.RemoveAll([](const auto& Route) {
        return !IsValid(Route.Vehicle) || (Route.FuelStations.IsEmpty() && Route.PendingFuelStations.IsEmpty());
    });
    ForceNetUpdate();
}

void ARefuelAnywhereSubsystem::GatherDependencies_Implementation(TArray<UObject*>& OutDependencies)
{
    for (const auto& Route : Routes)
    {
        if (IsValid(Route.Vehicle)) OutDependencies.AddUnique(Route.Vehicle);
    }
}

void ARefuelAnywhereSubsystem::PreSaveGame_Implementation(int32 SaveVersion, int32 GameVersion)
{
    SanitizeRoutes();
}

void URefuelAnywhereRemoteCallObject::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(URefuelAnywhereRemoteCallObject, bReplicationAnchor);
}

void URefuelAnywhereRemoteCallObject::Server_SetFuelStation_Implementation(AFGWheeledVehicleIdentifier* Vehicle, FGuid Station, bool bFuelOnly)
{
    if (auto* Subsystem = ARefuelAnywhereSubsystem::Get(GetWorld()))
        Subsystem->SetFuelStation(Vehicle, Station, bFuelOnly);
}

URefuelAnywhereGameWorldModule::URefuelAnywhereGameWorldModule()
{
    bRootModule = true;
    ModSubsystems.Add(ARefuelAnywhereSubsystem::StaticClass());
}

void URefuelAnywhereGameWorldModule::DispatchLifecycleEvent(ELifecyclePhase Phase)
{
    if (Phase == ELifecyclePhase::CONSTRUCTION)
    {
        ARefuelAnywhereSubsystem::MigrateLegacyActor(GetWorld());
    }
    Super::DispatchLifecycleEvent(Phase);
}

URefuelAnywhereGameInstanceModule::URefuelAnywhereGameInstanceModule()
{
    bRootModule = true;
    RemoteCallObjects.Add(URefuelAnywhereRemoteCallObject::StaticClass());
    if (!IsRunningDedicatedServer())
    {
        auto* Hook = CreateDefaultSubobject<UWidgetBlueprintHookData>(TEXT("RouteFuelSettings"));
        Hook->WidgetClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(
            TEXT("/Game/FactoryGame/Buildable/Vehicle/BPW_VehiclePath_ListItem.BPW_VehiclePath_ListItem_C")));
        Hook->ParentWidgetName = TEXT("mRemoveButton");
        Hook->ParentWidgetType = EWidgetBlueprintHookParentType::Indirect_Child;
        Hook->NewWidgetName = TEXT("RefuelAnywhereFuelStation");
        Hook->NewWidgetClass = URefuelAnywhereWidget::StaticClass();
        // Default auto sizing lets the existing fill slot push this control to the right edge.
        WidgetBlueprintHooks.Add(Hook);

        auto* Header = CreateDefaultSubobject<UWidgetBlueprintHookData>(TEXT("RouteFuelHeader"));
        Header->WidgetClass = TSoftClassPtr<UUserWidget>(FSoftObjectPath(
            TEXT("/Game/FactoryGame/Buildable/Vehicle/BPW_VehiclePathManager.BPW_VehiclePathManager_C")));
        Header->ParentWidgetName = TEXT("mCurrentTimeTable");
        Header->ParentWidgetType = EWidgetBlueprintHookParentType::Indirect_Child;
        Header->NewWidgetName = TEXT("RefuelAnywhereRefuelOnlyHeader");
        Header->NewWidgetClass = URefuelAnywhereHeaderWidget::StaticClass();
        Header->SlotConfiguration = CreateDefaultSubobject<URefuelAnywhereHeaderSlot>(TEXT("RouteFuelHeaderSlot"));
        WidgetBlueprintHooks.Add(Header);
    }
}
