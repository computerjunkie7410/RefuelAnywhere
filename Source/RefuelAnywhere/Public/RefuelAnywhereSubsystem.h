#pragma once

#include "CoreMinimal.h"
#include "FGSaveInterface.h"
#include "FGRemoteCallObject.h"
#include "Module/GameInstanceModule.h"
#include "Module/GameWorldModule.h"
#include "Subsystem/ModSubsystem.h"
#include "RefuelAnywhereSubsystem.generated.h"

class AFGWheeledVehicleIdentifier;
class AFGBuildableDockingStation;

USTRUCT()
struct FRefuelAnywhereRoute
{
    GENERATED_BODY()

    UPROPERTY(SaveGame)
    TObjectPtr<AFGWheeledVehicleIdentifier> Vehicle;

    UPROPERTY(SaveGame)
    TArray<FGuid> FuelStations;

    // The route editor can display a new stop before the vehicle's route is committed.
    UPROPERTY(Transient)
    TArray<FGuid> PendingFuelStations;
};

UCLASS()
class REFUELANYWHERE_API ARefuelAnywhereSubsystem : public AModSubsystem, public IFGSaveInterface
{
    GENERATED_BODY()
public:
    ARefuelAnywhereSubsystem();
    static ARefuelAnywhereSubsystem* Get(const UWorld* World);
    static bool MigrateLegacyActor(UWorld* World);
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual bool ShouldSave_Implementation() const override { return true; }
    virtual void GatherDependencies_Implementation(TArray<UObject*>& OutDependencies) override;
    virtual void PreSaveGame_Implementation(int32 SaveVersion, int32 GameVersion) override;

    bool IsFuelStation(const AFGWheeledVehicleIdentifier* Vehicle, const FGuid& Station) const;
    bool ShouldSkipCargo(const AFGBuildableDockingStation* Station) const;
    void SetFuelStation(AFGWheeledVehicleIdentifier* Vehicle, const FGuid& Station, bool bFuelOnly);
    void SanitizeRoutes(AFGWheeledVehicleIdentifier* UpdatedVehicle = nullptr);

private:
    UPROPERTY(SaveGame, Replicated)
    TArray<FRefuelAnywhereRoute> Routes;
};

UCLASS()
class REFUELANYWHERE_API URefuelAnywhereRemoteCallObject : public UFGRemoteCallObject
{
    GENERATED_BODY()
public:
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UFUNCTION(Server, Reliable)
    void Server_SetFuelStation(AFGWheeledVehicleIdentifier* Vehicle, FGuid Station, bool bFuelOnly);
private:
    // An RCO needs a replicated property to participate in networking.
    UPROPERTY(Replicated)
    bool bReplicationAnchor = false;
};

UCLASS()
class REFUELANYWHERE_API URefuelAnywhereGameWorldModule : public UGameWorldModule
{
    GENERATED_BODY()
public:
    URefuelAnywhereGameWorldModule();
    virtual void DispatchLifecycleEvent(ELifecyclePhase Phase) override;
};

UCLASS()
class REFUELANYWHERE_API URefuelAnywhereGameInstanceModule : public UGameInstanceModule
{
    GENERATED_BODY()
public:
    URefuelAnywhereGameInstanceModule();
};
