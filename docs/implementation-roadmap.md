# Implementation roadmap

Checkboxes distinguish code present from validation evidence. A checked implementation item is not proof of successful hardware interoperability.

## Milestone 0 — Architecture and safety baseline
- [x] Define capability-based compatibility strategy.
- [x] Separate ONVIF, project firmware, vendor and fallback discovery paths.
- [x] Define contributor and hardware-evidence requirements.
- [x] Record security boundaries and unsupported states.

## Milestone 1 — Application foundations
- [x] Qt desktop shell and active IPv4 interface enumeration/selection.
- [x] Basic device record and adapter registry.
- [x] Stable device identity matching across MAC, ONVIF endpoint, serial/manufacturer and guarded IP fallback.
- [x] Require protocol evidence before promoting a TCP-only candidate.
- [x] Add conservative device-type classification and confidence labels for Camera, NVR, Router, Switch, Printer, Computer and Unknown.
- [x] Add combined device-type, manufacturer/discovery-source, reachability/activation and text filters; expose classification in the inventory.
- [x] Add an evidence-based camera onboarding state evaluator with explicit unsupported/authentication/verification states and regression tests.\n- [ ] Separate application coordinator and normalized observation/error models.
- [ ] Move all persistence out of the UI layer into a testable repository.
- [x] Add rotating application logs with best-effort secret redaction and regression tests.
- [x] Add user-confirmed diagnostic export with OS/application/interface details, recent operation history and recent logs.
- [ ] Complete broader secret-redaction review and validate support-bundle privacy on each OS.
- [ ] Move all potentially blocking work off the GUI thread and prove responsiveness under load.

## Milestone 2 — Discovery
- [x] ONVIF WS-Discovery probe and ProbeMatch parser.
- [x] Project UDP 9988 Contract B discovery codec.
- [x] Fast priority-port TCP sweep of up to 512 hosts per eligible active subnet during Discover; explicit Scan subnet runs fast plus deep ports over a 1,024-host window.
- [x] Run primary ONVIF, Oxita and SSDP discovery across all eligible active IPv4 interfaces; use the selected adapter for explicit subnet scans and interface-scoped operations.
- [x] SSDP/UPnP M-SEARCH discovery with bounded response parsing; LOCATION URLs are not fetched.
- [x] Basic duplicate merging and discovery provenance.
- [x] Add unit tests for invalid interfaces, IPv4 mask/prefix mismatch and unusable /31-/32 scan ranges.
- [x] Add cancellation for in-flight ONVIF enrichment and reject stale replies after cancellation/restart.
- [x] Close and delete discovery UDP sockets after timeout/cancellation; add a regression assertion for socket cleanup.
- [ ] Add end-to-end integration tests for socket lifecycle, cancellation, multiple interfaces, duplicate responses and timeouts. SSDP response parsing has focused unit tests; multicast delivery still requires physical-network validation.
- [x] Add a local Contract B/ONVIF simulator and deterministic Python fixture tests; full C++ socket integration remains pending.
- [ ] Verify broadcast/multicast behavior on Windows, macOS and Linux.
- [ ] Test VLAN, multiple NIC, Wi-Fi/Ethernet, firewall and routed-network limitations.

## Milestone 3 — Device information and inventory
- [x] Keep the live scan result set session-only and empty on application startup; never hydrate it from persisted inventory.
- [x] Separate Saved Inventory from Live Scan Results; discovery and subnet scans replace only the live set.
- [ ] Add explicit saved-record deletion, user-confirmed age retention, import and recovery controls; none are available in the current UI.
- [x] Keep startup live results separate from historical saved inventory; [ ] add versioned saved-inventory migration and age-retention tests.
- [ ] Add repeated-scan, missing-device, cancellation-race and large-inventory acceptance tests.
- [x] ONVIF GetDeviceInformation request/response handling.
- [x] ONVIF GetCapabilities, GetNetworkInterfaces and GetDNS request/response handling.
- [x] Select the ONVIF network interface matching the discovered camera IPv4 address before exposing its token for configuration; cover multi-interface selection in parser tests.
- [x] Validate advertised ONVIF endpoints against the responding host and reject embedded credentials/query strings.
- [x] Bind project discovery addresses to the UDP source except for explicitly unconfigured 0.0.0.0 responses.
- [x] App-private JSON saved inventory for confirmed discoveries, bounded operation history, temporary manual candidates, local labels and CSV export.
- [ ] Move persistence out of MainWindow into a testable repository with versioned JSON schemas.
- [ ] Add backup/restore, corruption recovery, read-only-path, disk-full and abrupt-interruption tests.
- [x] Preserve malformed/unknown-format JSON files rather than silently replacing them during later writes.
- [ ] Expand UI tests for device selection, filters, import/export, persistence and empty/error states.
- [x] Add a desktop startup smoke test for the Operation History workspace.
- [ ] Validate inventory behavior with large device lists and repeated discovery.

See [vendor protocol research](vendor-protocol-research.md) for model-specific public evidence and the adapter boundaries.

## Milestone 4 — Vendor integrations
- [x] Research public official product/protocol evidence for CP Plus; proprietary API/SDK contract and redistribution terms remain unverified.
- [ ] Research official SDK/protocol options for Hikvision.
- [x] Research public official product/protocol evidence for Prama; exact model/firmware hardware validation remains pending.
- [ ] Implement adapters only for exact models/firmware with authorized documentation and licensing.
- [ ] Add model-level hardware evidence to the compatibility matrix.

## Milestone 5 — Safe provisioning
- [x] Implement guarded ONVIF static IPv4 request with local validation, confirmation and post-change verification path.
- [x] Gate ONVIF network writes through the adapter's implemented-operation list.
- [x] Persist a verified new IP and report partial failure when a subsequent gateway update fails.
- [ ] Add guided recovery/reconnect instructions for partial network-configuration failures.
- [ ] Verify ONVIF write behavior, authentication and recovery on supported physical models.
- [x] Preserve the verified new IP and report partial failure when gateway application fails.
- [x] Verify static IPv4 address, subnet prefix and DHCP-disabled state by GetNetworkInterfaces read-back.
- [x] Verify gateway by a second GetNetworkInterfaces read-back after SetNetworkDefaultGateway is accepted (PR #28 merged; build, test, sanitizer, packaging and CodeQL checks passed on the PR head).
- [x] Add service-level static-IP changed-address reconnect and stale-address read-back tests; add gateway-failure partial-outcome test (this PR). Remaining: transport-loss/reboot-required and wrong-prefix/gateway-read-back edge cases.
- [ ] Define and version the project's activation/network-configuration contract before implementation.
- [x] Add local operation history for discovery, scans, reachability, manual inventory changes, exports and static-IPv4 outcomes.
- [ ] Expand audit coverage to every request/response stage and partial failure.
- [ ] Add batch preview/confirmation only after single-device flows are validated.

## Milestone 6 — Firmware management
- [ ] Define vendor firmware package metadata and compatibility rules.
- [ ] Verify package integrity and model/hardware/region compatibility.
- [ ] Implement only vendor-authorized upgrade transports and recovery behavior.
- [ ] Add progress, cancellation policy and per-device results.

## Milestone 7 — Production release
- [ ] Fix and pass CI on Windows, macOS and Linux.
- [ ] Complete unit, integration, UI and network simulation coverage (simulator fixtures and a startup smoke test now exist; full socket/service/UI coverage remains).
- [ ] Complete model/firmware hardware validation matrix.
- [ ] Package installers and portable builds; test install, upgrade and uninstall.
- [ ] Sign/notarize releases where applicable and define update distribution.
- [ ] Complete security, privacy, dependency/license and support review using [security-and-privacy-review.md](security-and-privacy-review.md).
- [ ] Publish supported models, known limitations, troubleshooting and release notes.

## Evidence levels

- **Implemented:** code exists and automated tests pass.
- **Protocol-tested:** validated against a simulator or protocol fixture.
- **Hardware-tested:** validated against the exact documented physical model/firmware.
- **Vendor-certified:** only if the vendor explicitly certifies it.

Do not mark a whole brand as supported based on one model.


## Compatibility reporting

- [x] Report ONVIF service categories returned by GetServices, with same-host endpoint validation.
- [x] Show a per-device operation compatibility matrix separating application implementation, observed device responses and advertised services.
- [x] Add loopback ONVIF HTTP/SOAP integration tests for HTTP Basic and WS-Security challenge/retry, GetServices request/response, SOAP faults, malformed responses, redirect refusal and request timeouts.
- [x] Add parser-level static-IP read-back mismatch tests and service-level DHCP/DNS read-back mismatch fixtures (PR #28, merged and CI-passing).
- [x] Implement ONVIF WS-Security UsernameToken PasswordDigest with fresh nonce/Created values, in-memory session credentials and challenge/retry.
- [x] Add deterministic digest unit tests and loopback SOAP challenge/retry integration coverage.
- [ ] Validate WS-Security interoperability and clock/nonce behavior on representative physical camera models.
- [x] Add loopback tests for request timeouts, redirect refusal, malformed responses and oversized responses.
- [x] Add end-to-end changed-IP reconnect, stale-address read-back mismatch and gateway-failure partial-outcome fixtures (this PR). Remaining: transport-loss/reboot-required and wrong-prefix/gateway-read-back edge cases.
- [ ] Validate representative CP Plus and Prama camera models and firmware versions on physical hardware.
- [ ] Add vendor-specific adapters only where protocol behavior is documented and testable.
## Milestone 8 — New-camera Ethernet onboarding\n\nSee [new-camera Ethernet initialization plan](new-camera-ethernet-initialization-plan.md) for the complete work breakdown and acceptance criteria. The first implementation slice adds a typed, evidence-based onboarding state evaluator. It deliberately does not infer factory activation from vendor name, reachability, open ports or missing credentials.\n
 
## Milestone 9 — Browser-first camera setup

See [new-camera Ethernet initialization plan](new-camera-ethernet-initialization-plan.md), section “Browser-first universal initialization experience”.

- [x] Add a selected-device Initialize action that opens the camera web interface inside Oxita.
- [x] Add an embedded Qt WebEngine view with navigation, loading feedback and HTTP/HTTPS switching.
- [x] Keep browser cookies/cache session-only and do not persist camera credentials.
- [x] Restrict top-level navigation to the selected camera host and reject pop-up windows.
- [x] Prompt for HTTP authentication without storing credentials; reject invalid HTTPS certificates rather than bypassing validation.
- [x] Start fresh discovery after the user indicates camera setup is complete.
- [x] Require a strong MAC, serial-plus-manufacturer or ONVIF-endpoint identity match; do not use IP-only matches as proof of the same camera.
- [x] Add unit tests for same-host browser navigation/resource policy, cross-host rejection and credential-bearing URL rejection.
- [x] Poll adapter state every three seconds and show disabled, link-down and link-up-without-IPv4 interfaces for direct Ethernet workflows.
- [x] Explain cable/power/PoE and safe manual same-subnet PC addressing when no IPv4 address is available; never change host network settings silently.
- [ ] Verify device identity and read back network/device configuration after setup before marking it Ready.
- [ ] Test the embedded browser against camera web interfaces on Windows, macOS and Linux.
- [ ] Validate Qt WebEngine runtime deployment, installer size, licensing and legacy camera browser compatibility.
- [ ] Add per-model physical hardware evidence for CP PLUS, Prama and other manufacturers.
