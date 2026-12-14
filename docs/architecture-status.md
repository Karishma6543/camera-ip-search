# Desktop Architecture Status

This file records the production architecture after the cross-platform safety pass.

## Active components

- IpConflictProbe is called by the desktop single-camera and bulk static-IP paths.
- IpAssignmentPreflight is used by both paths; Unknown and invalid plans fail closed.
- OnvifNetworkConfig is the active ONVIF network-interface parser and write/read-back implementation.
- OnvifDnsParser parses DNS addresses and the explicit FromDHCP state.
- DiagnosticLog is the active application diagnostic logger and export path.
- Local persistence is implemented in MainWindow with app-private JSON files and atomic `QSaveFile` replacement. No SQLite/InventoryBackup component or backup/restore workflow exists in the current application.
- DeviceIdentity is the active identity matching utility used by discovery and setup verification.
- CameraBrowserDialog and CameraBrowserPolicy implement desktop camera setup browsing.

## Retired disconnected components

The following code was removed because it was not used by the application and duplicated active paths or represented an unconnected design-only abstraction:

- BatchOperationRunner and BatchOperationPreflight: the desktop UI has its own asynchronous discovery/refresh flow; the runner's synchronous handler contract was not wired to that flow.
- OnboardingState: the actual setup workflow is implemented in MainWindow and performs a fresh rediscovery/identity match; the separate evaluator was not consumed.
- OnvifNetworkInterfaceParser: duplicate of the active OnvifNetworkConfig parser.
- DiagnosticLogger: duplicate logger with different rotation/retention policy; DiagnosticLog is authoritative.
- DeviceObservation and DeviceCapability: unused header-only models that were not part of the persisted or runtime device pipeline.

The corresponding CMake entries and isolated tests were removed with the components. The active replacements retain their focused tests.

## Remaining maintainability work

MainWindow remains a large UI translation unit. Refactoring it into focused view/controller components is a separate maintainability task and must preserve current behavior with widget tests. Do not introduce parallel parsers, loggers or operation runners without wiring them into the real application and tests.
