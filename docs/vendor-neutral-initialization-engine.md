# Oxita vendor-neutral initialization engine

## Implementation boundary

Desktop uses the existing C++20/Qt6 DeviceAdapter registry for protocol capabilities and the separate CameraInitializationAdapter contract for vendor-authorized first-time activation. InitializationEngine::assess is a non-mutating readiness assessment. It never changes credentials or network settings and never marks a camera initialized from discovery alone.

Mobile exposes the same states and capability meanings in Dart. It reuses its ONVIF device service, credential vault, identity matcher, network validator and read-back logic; it does not depend on the desktop C++ runtime.

## Status semantics

- Unsupported: no unambiguous supported protocol adapter was selected.
- PartiallySupported: protocol operations are available, but activation or another required operation is unavailable or unverified.
- ReadyForConfiguration: reserved for a device-side preflight proving the selected operation is supported.
- Initialized: reserved for successful device-side verification of all required steps; discovery and SOAP acknowledgements are insufficient.
- Failed: an attempted operation failed; preserve the actual observed state.

## Capability evidence

Distinguish implementation availability, device-advertised service, successful device response, authorization, and verified post-write read-back. A service advertisement is not proof that a particular write is supported. Never infer a vendor protocol from a brand label, open port, or similar-looking model.

## Vendor adapter policy

CP PLUS, Prama, Hikvision and Dahua are extension points, not claims of working activation support. Register a concrete adapter only after its official API/SDK/protocol is documented, licensing and redistribution are reviewed, and exact supported model/firmware families are tested. Unknown manufacturers retain generic ONVIF fallback where a safe endpoint is advertised.

## Security and recovery

- Keep credentials in the platform credential vault; never include them in diagnostics, audit history, exception strings, or adapter evidence.
- Before sensitive writes, verify stable device identity (MAC or serial plus manufacturer), not IP alone.
- Validate static IPv4 parameters and check address conflicts before writing.
- After a network write, rediscover the same device and read back address, prefix/subnet, gateway, DNS and DHCP state. Preserve partial outcomes.
- Do not disable TLS validation globally or follow cross-host redirects.
- Respect deadlines/cancellation and make reboot/factory reset explicit user actions with confirmation.

## Hardware qualification

CI fixtures and simulators validate parsing and state transitions only. They do not certify activation, password creation, firmware behavior, or network write interoperability on physical devices. Publish a support claim only with vendor, exact model, hardware revision, firmware, protocol/SDK version, test date, operations tested, and read-back evidence.
