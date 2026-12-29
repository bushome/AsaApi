# ASA 101.9 native signatures and field layouts

**Category:** game compatibility · **Affects:** plugins that use the changed wrappers; every plugin via the offsets cache

## Problem

ASA 101.9 changed native signatures and object layouts used by AsaApi. Plugins compile these calls and field accesses from the public headers. A new offsets cache can supply the current addresses, but the headers must also pass the arguments the executable expects and access fields on the right object.

## Change

- The native wrappers for wind tunnels, biome volumes, cameras, dino cheats, weapon animation and movement use the current signatures. For example, `SetTunnelData` now takes a `bool`, and `GetCarryHold` takes a float pointer for its output.
- The crop refresh queue is exposed as typed entries. In build 27306884 the engine keeps the queue at offset `0x44b0` on `AShooterGameMode`; each 16-byte entry holds its timestamp at +0 and the crop plot weak pointer at +8.
- Where the dedicated executable exposes a function and its parameter layout through Unreal reflection, the wrapper calls it that way. Beam aiming and local visual tracing are implemented with current native operations.
- Declarations the game retired give a compile-time error instead of calling a function that no longer exists.

These headers replace or retire 60 lookups the old headers required. A cache check that still requires those old keys reports them as missing, even when the cache has every lookup the current headers need.

<details>
<summary>The 60 lookups replaced or retired</summary>

```text
AActor.GetActorQuat()
ABiomeZoneVolume.GetPhysicsVolumeAtLocation(UWorld*,UE::Math::TVector<double>,bool)
ABiomeZoneVolume.GetWaterVolumeAtPoint(UWorld*,UE::Math::TVector<double>,bool,float,bool,bool,float,float)
ABiomeZoneVolume.IsPointUnderwater(UWorld*,UE::Math::TVector<double>,bool,float,bool,bool,float,float)
APrimalBuff_WindTunnel.GetCarryHold(UE::Math::TVector<double>*)
APrimalBuff_WindTunnel.SetTunnelData(AWindBoosterTunnel*)
APrimalDinoCharacter.BPOnDinoCheat(FName,bool,float)
APrimalDinoCharacter.ModifyFirstPersonCameraLocation(UE::Math::TVector<double>&,float)
APrimalDinoCharacter.OnDinoCheat(FName,bool,float)
APrimalStructureWatchtower.GetStableGUID_Implementation()
APrimalStructureWatchtower.GetStaticMinimapData_Implementation(FMinimapMarkerStaticData&)
APrimalStructureWatchtower.OnActivated(AShooterPlayerController*)
APrimalStructureWatchtower.OnDeactivated(AShooterPlayerController*)
APrimalStructureWatchtower.PlayerActivatable
APrimalStructureWatchtower.Uuid
AShooterCharacter.ModifyFirstPersonCameraLocation(UE::Math::TVector<double>&,float)
AShooterGameState.GetPlayerHeatLevel(UE::Math::TVector<double>&)
AShooterGameState.GetPlayerUnderwaterHeatLevel(UE::Math::TVector<double>&)
AShooterGameState.InitPlayerHeatMap()
AShooterGameState.PlayerHeatMapDebugDrawZHeight
AShooterGameState.PlayerHeatMapGridSizeX
AShooterGameState.PlayerHeatMapGridSizeY
AShooterGameState.PlayerHeatMapWorldWidthX
AShooterGameState.PlayerHeatMapWorldWidthY
AShooterPlayerController.ClientSyncActivatableState(AActor*,bool)
AShooterPlayerController.ClientSyncActivatableState_Implementation(AActor*,bool)
AShooterPlayerController.SetActivatableState(IActivatableInterface*,bool,bool,bool)
AShooterPlayerController.UpdateDirtyKnownMinimapMarkers()
AShooterPlayerController.UpdatedPlayerDataTimerHandle
AShooterWeapon.GetWeaponCameraSettingsOverride()
AShooterWeapon.PlayWeaponAnimationEx(FWeaponAnim&,float,bool,bool,bool,bool,bool,bool)
AWindBooster.ActivatorReference
AWindBooster.GetGUID()
AWindBooster.GetStableGUID_Implementation()
AWindBooster.GetStaticMinimapData_Implementation(FMinimapMarkerStaticData&)
AWindBooster.OnActivated(AShooterPlayerController*)
AWindBooster.OnDeactivated(AShooterPlayerController*)
AWindBooster.PlayerActivatable
AWindBooster.RefreshActivator()
AWindBooster.Uuid
AWindBoosterCircle.GetStaticMinimapData_Implementation(FMinimapMarkerStaticData&)
AWindBoosterTunnel.HandlePlayerDataUpdated(AShooterPlayerController*)
AWindBoosterTunnel.PlayerDataUpdatedHandle
AWindBoosterTunnel.bTubeShowsActive
UPlayerActivatableComponent.ActivateByDefaultFor(AShooterPlayerController*)
UPlayerActivatableComponent.BeginPlay()
UPlayerActivatableComponent.EndPlay(EEndPlayReason::Type)
UPlayerActivatableComponent.HandlePlayerDataUpdated(AShooterPlayerController*)
UPlayerActivatableComponent.HasAuthorityToActivate_Implementation(AShooterPlayerController*)
UPlayerActivatableComponent.IsActive_Implementation(AShooterPlayerController*)
UPlayerActivatableComponent.SetIsActive_Implementation(AShooterPlayerController*,bool)
UPrimalCharacterMovement.GetJumpZVelocity()
UPrimalGlobals.ShowConfirmationDialog(FString&,FString&,bool)
UPrimalPathFollowingComponent.CalculateAngleChange(TArray<UE::Math::TVector<double>,TSizedDefaultAllocator<32>>&)
UPrimalShipCannonComponent.ComputeAimDeviationDegrees(UE::Math::TVector<double>&,UE::Math::TVector<double>&,float&,float&)
UShooterGameUserSettings.ShowPlayerServers
USplineComponent.GetDistanceAlongSplineAtLocation(UE::Math::TVector<double>&,ESplineCoordinateSpace::Type)
UVesselDynamicsComponent.ApplyKinematicVesselHit(FHitResult&)
UVictoryCore.IsChildOfClassesSoftRefT<APrimalBuff>(TSubclassOf<UObject>,TArray<TSoftClassPtr<APrimalBuff>,TSizedDefaultAllocator<32>>&)
UVictoryCore.IsChildOfClassesSoftRefT<AShooterWeapon>(TSubclassOf<UObject>,TArray<TSoftClassPtr<AShooterWeapon>,TSizedDefaultAllocator<32>>&)
```

</details>

## Ten more in 3.3

These ten functions got another parameter in 101.9 too. The headers up to 3.2 still call them without it, so the function reads whatever happens to be in that register or stack slot. A cache that only has the current names doesn't have the old ones at all.

| Function | New parameter | Default | Effect |
| --- | --- | --- | --- |
| `APrimalCharacter::ModifyFirstPersonCameraLocation` | `APrimalCharacter* Character` | `nullptr` | The base version ignores it |
| `APrimalStructure::ReplicateAttachmentForShips` | `bool` | `true` | `false` skips the `MulticastProperty` call that sends the attachment to the clients |
| `AShooterWeapon::PlayWeaponAnimation` | `bool bAlwaysPlayFirstPerson` | `false` | |
| `UCharacterMovementComponent::GetJumpZVelocity` | `bool` | `false` | The base version ignores it |
| `UDracoFlightMovementComponent::GetDiveBonusAppliedPercent` | `bool bIgnoreWindTunnelBoost` | `false` | |
| `UFoliageConeAttractionComponent::EvaluateConeAttractionMotion` | `double ScaleMultiplier` | `1.0` | Multiplies `OutScale` |
| `UFoliageConeAttractionComponent::EvaluateMotion` | `double ScaleMultiplier` | `1.0` | Multiplies `OutScale` |
| `UPrimalEngramEntry::MeetsEngramRequirements` | `bool` | `false` | `true` skips the check that the player owns the engram's DLC |
| `UPrimalShipCannonComponent::UpdateAimToBandSlot` | `bool` | `false` | `true` aims at once instead of turning |
| `UVesselDynamicsComponent::ApplyKinematicStaticHit` | `float DeltaTime` | none | Scales the push out of the obstacle |

The defaults give the behaviour from before 101.9, so existing plugin source compiles unchanged. `ApplyKinematicStaticHit` has no value that does, so its new argument is required. Named parameters have the name from the executable's reflection data (`DeltaTime`: from its caller); the rest are called `AdditionalFlag` in the headers.

Plugins that call one of these need a rebuild with the 3.3 headers. Hooks on the old names need the new name and parameter.

Six more declarations named functions that moved, were renamed or lost their interface in 101.9:

- `APrimalAirShip::AllowsShipyardDocking` and `CanDoDocking_Implementation`: the versions that refuse docking belong to `APrimalDropShip` now, and airships use those of `APrimalShip`. The two declarations are gone from `APrimalAirShip`, so the same call reaches the inherited function.
- `APrimalStructure::GetIgnorePawns` is called `ShouldCameraPassThrough` now, with the same code. Both names work.
- `APrimalStructureWatchtower::GetGUID`, `APrimalStructureWatchtower::_getUObject` and `AWindBooster::_getUObject` belonged to an interface these classes no longer have. Calling them gives a compile-time error, like the related functions above.

Two fields:

- `UPrimalActor::ClientReplicationSendNowThreshold` was replaced in 101.9 by `OverridePrimitiveComponentsDrawDistance` at the same offset, so writing the old field changed the draw distance. The old accessor gives a compile-time error; the new field has its own.
- `UShooterGameUserSettings::ShowPlayerServers` was called `ShowNitradoServers` in 101.9 and has its old name back in 102.6 and later. Both accessors work. They need a cache that has `UShooterGameUserSettings.ShowPlayerServers`.

## Compatibility

The exported AsaApi functions stay compatible with 2.11. Plugins that use the changed inline wrappers need to be rebuilt against these headers, with their call sites updated where a signature changed. Use an offsets cache that matches the dedicated server executable and has been checked against these headers.

## How to verify it yourself

What you can check without special tools:

1. Start the server on this fork with a cache that matches your dedicated server build. The API logs no missing-symbol errors for the wrappers listed above.
2. Rebuild a plugin that uses one of the changed wrappers against these headers. Code that calls a retired declaration fails to compile with an error naming it, instead of calling a function that no longer exists.

The header changes were checked against the dedicated executable with tooling that isn't published.

## Testing

The header changes were checked against the dedicated executable's disassembly: argument setup and field accesses were traced to confirm what the native code expects and which object owns each field. Reflected calls were checked against Unreal's compiled function descriptors.

| Dedicated server build | Lookups required by these headers | Result |
| --- | ---: | --- |
| ASA 101.9, Steam build 27306884 | 52,746 / 52,746 | Offline cache validation |
| ASA 101.22, Steam build 27338215 | 52,746 / 52,746 | Test-server boot; 58,325 reflected member offsets matched with zero differences |
| ASA 101.26, Steam build 27350881 | 52,746 / 52,746 | Test-server boot, hooks initialised; 58,326 reflected member offsets matched with zero differences |

The ten functions added in 3.3 were checked in builds 101.8 and 104.13: what the new parameter does, what the game passes for it, and that the default follows the old code path. Their names resolve in the 104.13 cache (Steam build 27643206), and a stand-alone test compiled the declarations and checked every argument with mocked functions. They have not been called in game.

Six cannon math cases and eight beam cases passed with mocked native calls. Removing one required entry from a test cache made the strict check fail on that entry. Not yet covered: targeted in-game tests of the changed call paths. The beam trace and Draco dive paths rely on the 264-byte `FHitResult` layout seen in 101.9. See [TESTING.md](../../TESTING.md#asa-101x-compatibility).
