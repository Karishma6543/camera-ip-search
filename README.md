# Oxita Camera Device Manager

A cross-platform Qt 6 desktop utility for discovering IP cameras and other network devices, opening camera setup pages inside Oxita, inspecting device/network information, and performing a limited set of explicitly supported ONVIF operations.

**Release status: Pre-production.** CI builds and automated tests run on Windows, Ubuntu and macOS, but CI is not proof of physical-camera compatibility. Real-device interoperability, exact model/firmware evidence, security review, and signed distribution packaging remain release gates. Do not treat a manufacturer name or an open TCP port as proof of compatibility.

> Discovery evidence, classification confidence, filters and known limitations are documented in [Network device discovery and classification](docs/network-device-discovery-and-classification.md).

## Technology stack

| Layer | Technology | Purpose |
|---|---|---|
| Language | C++20 | Desktop application and network/protocol logic |
| Desktop UI | Qt 6 Widgets | Native cross-platform desktop interface and dialogs |
| Networking | Qt Network | IPv4 interfaces, UDP discovery, TCP reachability and ONVIF HTTP/SOAP |
| Data | App-private JSON via Qt `QSaveFile` | Saved device inventory and bounded operation history; credentials and session tokens are excluded |
| Parsing | Qt XML plus bounded JSON parsing | ONVIF XML and Oxita Contract B discovery responses |
| Build | CMake 3.21+ | Cross-platform configure, compile and install |
| Tests | Qt Test / CTest and Python simulator fixtures | Unit, parser, loopback network, startup and deterministic protocol tests |
| CI | GitHub Actions | Windows, Ubuntu and macOS build/test matrix, sanitizers and CodeQL |

The desktop client is written in C++/Qt; it is not a Flutter application and does not require a hosted backend or cloud service. Discovery and supported camera operations run locally on the user's network. Confirmed device inventory and operation history are stored as app-private JSON files using atomic file replacement; SQLite is not used.

## Live scan results versus saved inventory

The device list is split into two independent workspaces:

- **Live Scan Results** starts empty every time the application opens. Historical saved inventory and operation history are not loaded into this table.
- Starting **Discover cameras** clears the previous live set before ONVIF/Oxita/SSDP discovery begins. Only responses from the active run populate the live table. A later scan replaces that set, so a device that does not answer again disappears from the live view.
- Starting **Scan subnet** also replaces the live set. Its TCP-only results are marked as unverified candidates and are not promoted to confirmed cameras merely because a port is open.
- **Saved Inventory** contains confirmed devices observed in earlier scans. Manually added candidates remain in the active live session and are not persisted. Saved records are historical and are not proof of current reachability.
- The current desktop UI does not yet provide per-record deletion, age-based retention, backup or restore. Local JSON files are stored in the application data folder; malformed existing files are preserved rather than silently replaced.
- Discovery observations continue to update the corresponding saved record. A fresh live scan does not clear Saved Inventory; the two workspaces remain independent.

The two workspaces deliberately have different meanings: the live table answers “what did this scan find?”, while Saved Inventory answers “what has this application recorded before?”. Operation History remains a separate audit trail.

## Implemented in this build

- Enumerates active, non-loopback IPv4 network interfaces. Primary Discover always uses all eligible adapters; the interface selector scopes explicit subnet scans and interface-bound operations.
- Sends ONVIF WS-Discovery probes (UDP 3702).
- Sends the project's Contract B discovery probe (UDP 9988) for Oxita firmware only.
- Sends SSDP/UPnP M-SEARCH and parses bounded responses; SSDP LOCATION values are treated as untrusted metadata and are not fetched.
- Parses bounded ONVIF ProbeMatch XML and project JSON responses, including sequence/type checks, same-host endpoint validation and source-IP consistency checks.
- Enriches compatible ONVIF devices using GetDeviceInformation, GetCapabilities, GetServices, GetNetworkInterfaces and GetDNS where the device responds and authentication succeeds.
- The primary **Discover cameras** action combines ONVIF/Oxita/SSDP protocol discovery with a fast TCP sweep of up to 512 hosts per eligible active IPv4 subnet. It scans every eligible active adapter, not only the selected interface, and does not run the deep-port phase.
- The explicit **Scan subnet** action runs the broader fast-plus-deep TCP port set on one selected IPv4 interface, bounded to a 1,024-host window around the interface address. Results are **unverified candidates**, not confirmed cameras. An open port does not prove camera identity.
- Checks reachability using known/common TCP ports.
- Provides manual RTSP/RTSPS live preview through Qt Multimedia. The operator supplies the model-specific stream path; credentials are session-only. This is not recording or VMS functionality.
- Supports temporary manual IP candidates, local labels, CSV export and app-private JSON persistence for confirmed devices and operation history. Writes use `QSaveFile`; malformed or unknown-format existing files are preserved rather than overwritten.
- Inventory backup/restore and versioned schema migration are not implemented in this build.
- Offers guarded ONVIF static IPv4, gateway, DHCP enable/disable and DNS workflows when matching ONVIF interface tokens and current device-service endpoints have been obtained. Sensitive writes revalidate a valid unicast MAC address or a confirmed manufacturer/serial-number pair immediately before sending; hardware ID alone is not accepted as a unique identity; the post-address-change gateway write revalidates identity again at the new IP. Static IPv4 and gateway settings use ONVIF read-back verification. DHCP and DNS require post-write read-back, including explicit GetDNS FromDHCP-mode verification; DHCP address changes can require rediscovery. Single and bulk static IPv4 writes run live conflict preflight on the selected interface; Unknown blocks the write. Bulk assignments apply one camera at a time and record each result. There is no automatic rollback.
- Provides ONVIF reboot requests with response validation and explicit confirmation. A successful response means the request was accepted, not proof that the device completed rebooting.
- Implements ONVIF HTTP authentication challenge handling and WS-Security UsernameToken PasswordDigest with session-only credentials. Credentials are session-only and are not persisted.
- Provides local Operation History and user-confirmed diagnostic text export. Diagnostics can contain local network details and must be reviewed before sharing.
- Includes a local Contract B/limited ONVIF simulator and deterministic fixture tests; see [Simulator and integration testing](docs/simulator-and-integration-testing.md).
- Keeps activation, firmware flashing, NVR management, general-purpose bulk provisioning and unsupported vendor operations unavailable rather than simulating success. Bulk support is currently limited to static IPv4 network assignments.

## Quick start and common workflow

1. Start the application. **Discover cameras** automatically uses all eligible active IPv4 adapters; choose a specific adapter only when using **Scan subnet** or an interface-scoped network operation.
2. Select **Discover cameras** for ONVIF WS-Discovery, Oxita Contract B, SSDP/UPnP and the fast TCP sweep. It clears the Live Scan Results table before collecting the new results. Previous observations remain in Saved Inventory.
3. Optionally select one adapter and use **Scan subnet** for a deeper TCP port sweep. This replaces the live result set with unverified candidates and may include non-camera devices.
4. Select a row to inspect it in the **Device Info** workspace. Use **Configuration** for the supported device/network workflows and **Operation History** for recorded activity.
5. Use filters/search to narrow the currently displayed inventory, **Rename** to set a local friendly label, and **Export CSV** to save an inventory snapshot.
6. Use **Check reachability** to test selected/checked devices or the whole displayed inventory.
7. Before changing network settings, verify the selected camera, credentials, permissions and recovery access. Read the [UI user guide](docs/ui-user-guide.md).

## Camera compatibility: what “support” means

The application uses a standards-first ONVIF adapter and the project's own Oxita Contract B discovery codec. A CP PLUS, Prama, Hikvision or other manufacturer's camera may be discoverable and manageable through ONVIF **if its exact model and firmware expose the required ONVIF services and the network permits discovery traffic**.

This does not mean every model or every feature from that brand is supported. The repository does **not** currently contain validated CP PLUS, Prama or Hikvision proprietary vendor adapters. ONVIF feature availability, authentication, permissions and write behavior vary by model and firmware. Factory-reset request construction exists, but the UI action remains disabled pending exact-model/firmware validation.

The [compatibility matrix](docs/compatibility-matrix.md) is the source of truth for model-level evidence. No physical CP PLUS, Prama or Hikvision model/firmware combination is certified by CI. Do not advertise a brand as universally supported until representative physical hardware has been tested and the matrix records the results.

## Build

Requirements: CMake 3.21+, a C++20 compiler and Qt 6.5+ with Widgets, Network, Xml, WebEngineWidgets, Multimedia and MultimediaWidgets. Qt Test is required only when tests are enabled. Qt WebEngine adds a substantial runtime dependency; package and distribute its required libraries, resources and third-party license notices.

Production-style build without test dependencies:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build --config Release
```

Developer build and tests:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build --config Debug
ctest --test-dir build --build-config Debug --output-on-failure
```

## Remaining engineering work

The detailed, maintained checklist is [Implementation roadmap](docs/implementation-roadmap.md) and the release gate is [Production readiness](docs/production-readiness.md). The highest-priority open work is:

1. **Complete local inventory lifecycle controls.** Live Scan Results and Saved Inventory are separate, fresh scans replace the live set, and confirmed devices/history are persisted in app-private JSON. Add deletion, retention, backup/restore, versioning and user-visible recovery controls, with UI and failure-path tests.
2. **Complete discovery integration validation.** Add full DiscoveryService tests for interface selection, multiple NICs, multicast/broadcast delivery, duplicate responses, timeouts, cancellation races and enrichment. Validate Windows/macOS/Linux behavior on physical Ethernet and Wi-Fi networks, including VLANs and firewalls.
3. **Expand UI and scanner acceptance coverage.** Test every workspace, filters, dialogs, CSV export, empty/error states, repeated scans, large inventories, full-subnet/window selection, cancellation and false-positive handling.
4. **Validate real cameras.** Test exact CP PLUS and Prama models (and additional target vendors) with model, hardware revision, firmware, account role and network topology recorded in the compatibility matrix. Simulator and CI results are not hardware evidence.
5. **Implement vendor-specific adapters only where justified.** Research authorized official APIs/SDKs and licensing for Hikvision and other target vendors. Do not guess proprietary endpoints or bypass authentication.
6. **Finish safe provisioning recovery.** Validate static-IP, gateway, DHCP, DNS and reboot on physical cameras; add transport-loss/reboot-required and remaining read-back edge cases, plus guided recovery for partial failures.
7. **Add secure persistent credential storage.** Integrate Windows Credential Manager, macOS Keychain and Linux Secret Service with explicit opt-in. Until then, credentials are session-only.
8. **Complete security/privacy review.** Finish adversarial log-redaction review, TLS certificate interoperability tests, endpoint/URL trust review, shutdown/cancellation checks and diagnostic-export privacy validation.
9. **Complete release engineering.** Produce and test installers/portable builds, signing/notarization and update distribution; publish a release evidence record tying source commit, CI, security review and hardware matrix together.

## Documentation

- [Architecture](docs/architecture.md)
- [Security and privacy review](docs/security-and-privacy-review.md)
- [Credential-storage design and implementation gate](docs/credential-storage.md)
- [Release engineering and packaging](docs/release-engineering.md)
- [Universal compatibility strategy](docs/universal-compatibility.md)
- [Adapter development guide](docs/adapter-development.md)
- [Implementation roadmap](docs/implementation-roadmap.md)
- [Production-readiness checklist](docs/production-readiness.md)
- [Compatibility and hardware test matrix](docs/compatibility-matrix.md)
- [Firmware communication contracts](docs/protocol-contract.md)
- [Development setup](docs/development.md)
- [UI user guide](docs/ui-user-guide.md)
- [UI/UX design system](docs/ui-ux-guidelines.md)
- [Contributing](CONTRIBUTING.md)

## Safety and known limitations

- Discovery is local-link IPv4 only; limited broadcast and link-local multicast do not cross routers. The application does not promise discovery across VLANs or routed subnets.
- The fallback scanner is bounded, user initiated and TCP-only. UDP-only services may be missed; a positive TCP connection is only an unverified candidate.
- Live Scan Results always starts empty. Historical rows are shown only in Saved Inventory as **Stale — historical**; see [Live scan results versus saved inventory](#live-scan-results-versus-saved-inventory).
- Camera credentials are requested interactively when challenged and are session-only. OS-backed credential-vault integration is not implemented.
- ONVIF write operations can disconnect a camera. Confirm reachability and network topology before changing its address; there is no automatic rollback.
- There is no project-camera activation or firmware-upgrade command in the Contract B protocol.
- Cross-platform packaging, signing, security review and real-device compatibility evidence remain release gates.
