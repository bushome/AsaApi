# AsaApi 3.1 compatibility for ASA 103.5

This release corrects SDK accessors for Steam build 27513674. The fork version is 3.1 and the plugin-facing API version remains 2.11.

## Plugin changes

Update affected plugin calls and rebuild them against the 3.1 SDK. The old receiver forms are deleted so a rebuild catches affected calls at compile time. Previously compiled plugins that use the old forms need the same source migration.

- Read `NetworkTimeSeconds` and `LocationDeltaSq` through an engine-owned `APrimalWheeledVehicleCharacter::ServerUpdateTransformMessage`.
- Use `AShooterGameMode::FOrphanedProfileUpload` for `FailedAttempts`, `StartRealTime`, and `NextAttemptRealTime` on orphaned-profile uploads. Use `AShooterGameMode::FDepartedTributeDownloadClaim` for `FailedAttempts` and `NextAttemptRealTime` on departed-tribute claims. These wrappers require a pointer or reference to the corresponding engine-owned queue record.
- Call `UShooterGameUserSettings::UseFirstPersonRiding(character)` with an `APrimalCharacter&`. It uses the character's `AllowFirstPerson()` lookup. `bFirstPersonRidingField()` remains available as a settings accessor.

## Cache for build 27513674

The verified archive is keyed by the SHA-256 of `ArkAscendedServer.exe`. It passed the 52,747-key compatibility inventory plus the harvesting lookup required by LethalQuestsAscended. APICACHE loaded 707,328 offsets and 13,147 bitfields, reached advertising with all expected plugins, and completed its 120-second dwell on the compatibility build used for rollout. The ZIP SHA-256 is `92d077dae17c9557f1b6d8779f0ff7cf079e33f49c95ea0d5b1f5fe8ba2c6e26`. [Verified cache archive](https://cdn.bushome.dev/cache-alt/d1b0891da66c75890d467a8a341187d07ddaedf556798e3befdc81c9b636b9a1.zip)

For automatic download on build 27513674, set `settings.AutomaticCacheDownload.DownloadCacheURL` to `https://cdn.bushome.dev/cache-alt/` in your existing `Win64/config.json`. If automatic download is disabled, copy the complete verified `Win64/ArkApi/Cache` from a test instance running the same dedicated executable. That folder includes `cached_key.cache` and its matching generation.

The packaged loader uses `Win64/ArkApi/AsaApi.dll`. On startup, check for `ARK:SA Api V2.11` followed by `Fork build 3.1`.
