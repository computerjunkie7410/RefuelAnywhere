#include "RefuelAnywhereSubsystem.h"
#include "Buildables/FGBuildableDockingStation.h"
#include "WheeledVehicles/FGWheeledVehicleIdentifier.h"
#include "Modules/ModuleManager.h"
#include "Patching/NativeHookManager.h"
#include "UObject/CoreRedirects.h"

namespace
{
    const TArray<FCoreRedirect>& LegacySaveRedirects()
    {
        static const TArray<FCoreRedirect> Redirects = {
            FCoreRedirect(ECoreRedirectFlags::Type_Class,
                TEXT("/Script/GlobalRefuel.GlobalRefuelSubsystem"),
                TEXT("/Script/RefuelAnywhere.RefuelAnywhereSubsystem")),
            FCoreRedirect(ECoreRedirectFlags::Type_Struct,
                TEXT("/Script/GlobalRefuel.GlobalRefuelRoute"),
                TEXT("/Script/RefuelAnywhere.RefuelAnywhereRoute"))
        };
        return Redirects;
    }
}

#if !WITH_EDITOR
// Keep access to the protected transfer function inside a derived class.
class FRefuelAnywhereDockingAccess : public AFGBuildableDockingStation
{
public:
    static FDelegateHandle Install()
    {
        return SUBSCRIBE_METHOD(AFGBuildableDockingStation::Factory_LoadUnloadDockedInventory,
            [](auto& Scope, const AFGBuildableDockingStation* Station, UFGInventoryComponent*) {
                if (!Station->HasAuthority()) return;
                const auto* Subsystem = ARefuelAnywhereSubsystem::Get(Station->GetWorld());
                if (Subsystem && Subsystem->ShouldSkipCargo(Station)) Scope.Override(0);
            });
    }

    static void Remove(FDelegateHandle Handle)
    {
        UNSUBSCRIBE_METHOD(AFGBuildableDockingStation::Factory_LoadUnloadDockedInventory, Handle);
    }
};
#endif

class FRefuelAnywhereModule : public IModuleInterface
{
#if !WITH_EDITOR
    FDelegateHandle CargoHook, SetRouteHook, RemoveWaypointHook, SanitizeHook;

    static void RouteChanged(AFGWheeledVehicleIdentifier* Vehicle, bool bRouteCommitted = false)
    {
        if (!Vehicle->HasAuthority()) return;
        if (auto* Subsystem = ARefuelAnywhereSubsystem::Get(Vehicle->GetWorld()))
        {
            Subsystem->SanitizeRoutes(bRouteCommitted ? Vehicle : nullptr);
        }
    }
#endif
public:
    virtual void StartupModule() override
    {
        FCoreRedirects::AddRedirectList(LegacySaveRedirects(), TEXT("RefuelAnywhere"));
#if !WITH_EDITOR
        CargoHook = FRefuelAnywhereDockingAccess::Install();
        SetRouteHook = SUBSCRIBE_METHOD_AFTER(AFGWheeledVehicleIdentifier::SetVehicleRoute,
            [](AFGWheeledVehicleIdentifier* Vehicle, const TArray<FGuid>&) { RouteChanged(Vehicle, true); });
        RemoveWaypointHook = SUBSCRIBE_METHOD_AFTER(AFGWheeledVehicleIdentifier::RemoveWaypointAtIndex,
            [](AFGWheeledVehicleIdentifier* Vehicle, int32) { RouteChanged(Vehicle); });
        SanitizeHook = SUBSCRIBE_METHOD_AFTER(AFGWheeledVehicleIdentifier::SanitizeVehicleRoute,
            [](AFGWheeledVehicleIdentifier* Vehicle) { RouteChanged(Vehicle); });
#endif
    }

    virtual void ShutdownModule() override
    {
#if !WITH_EDITOR
        FRefuelAnywhereDockingAccess::Remove(CargoHook);
        UNSUBSCRIBE_METHOD(AFGWheeledVehicleIdentifier::SetVehicleRoute, SetRouteHook);
        UNSUBSCRIBE_METHOD(AFGWheeledVehicleIdentifier::RemoveWaypointAtIndex, RemoveWaypointHook);
        UNSUBSCRIBE_METHOD(AFGWheeledVehicleIdentifier::SanitizeVehicleRoute, SanitizeHook);
#endif
        FCoreRedirects::RemoveRedirectList(LegacySaveRedirects(), TEXT("RefuelAnywhere"));
    }
};

IMPLEMENT_MODULE(FRefuelAnywhereModule, RefuelAnywhere)
