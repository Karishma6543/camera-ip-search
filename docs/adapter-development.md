# Adapter development guide

**Status:** Contributor guide  
**Related:** [Universal compatibility strategy](universal-compatibility.md), [Architecture](architecture.md), [Protocol contract](protocol-contract.md).

## 1. Adapter responsibilities

An adapter translates one discovery or management protocol into the application's normalized device and capability model. It must not own UI widgets or directly write presentation state.

Current C++ boundary:
- DeviceAdapter defines adapter identity, display name, device matching, verified read operations, explicitly implemented write operations and typed operation support.
- AdapterRegistry::registerAdapter() accepts owned adapters at application composition time. IDs must be non-empty and unique (case-insensitive); null and duplicate registrations are rejected.
- AdapterRegistry::adapterFor() selects the matching adapter with the highest explicit matchPriority. Equal highest priorities are rejected as ambiguous; registration order is never a tie-breaker. The generic ONVIF adapter uses priority 10.
- The built-in ONVIF adapter only matches an HTTP(S) device-service endpoint whose host matches the discovered device IP and whose discovery evidence identifies ONVIF. Discovery sends both the typed NetworkVideoTransmitter probe and an untyped WS-Discovery compatibility probe, because some cameras omit or misreport the advertised type. Both requests use unique MessageIDs; responses still undergo endpoint and identity validation.

DiscoveryService exposes registerDeviceAdapter() and adapterFor() so application composition can register authorized adapters and use the same selected adapter for refresh and operation-compatibility reporting. The registry is an extension point, not a plugin loader. Dynamic third-party loading, SDK isolation and vendor-specific transports are not implemented by this change.

## 2. Required behavior

Every adapter must:
- Declare protocol name, version and supported platform constraints.
- Declare which operations it supports and any model/firmware restrictions.
- Validate inbound data (size, encoding, required fields, numeric ranges and endpoint addresses).
- Use explicit timeouts, bounded retries and cancellation.
- Avoid blocking the UI thread.
- Return structured errors; do not silently swallow failures.
- Never log credentials or sensitive payloads.
- Avoid sending state-changing commands during discovery.
- Include unit tests with valid, malformed, truncated, oversized and unexpected responses.
- Document hardware/models and firmware versions actually tested.

The default DeviceAdapter::supports() implementation is conservative: unlisted management operations return false. An adapter must not advertise a write action merely because a protocol standard defines that action; its implementation and model/firmware applicability must be verified first.

## 3. Vendor integration process

For each new vendor/model family:

1. Identify exact model, hardware revision and firmware version.
2. Check official vendor documentation and SDK availability/licensing.
3. Determine whether ONVIF already supplies the required discovery and management features.
4. Implement the smallest useful capability set first (usually discovery and device information).
5. Test on isolated lab equipment and capture expected request/response behavior.
6. Add negative tests and record unsupported operations.
7. Enable provisioning actions only after authentication, authorization, error handling and recovery are verified.
8. Update the compatibility matrix and release notes.

Do not assume CP Plus, Hikvision or Prama share one protocol across all product families. Do not copy undocumented packet formats from unrelated models.

## 4. Error and capability semantics

Use explicit outcomes such as:
- unsupported
- authentication_required
- authentication_failed
- timeout
- malformed_response
- network_unreachable
- device_busy
- firmware_incompatible
- operation_cancelled

A timeout is not evidence that a device is unsupported. Preserve the distinction between “not discovered”, “discovered but not identified”, “unsupported operation” and “authentication required”.

## 5. Test strategy

- Unit tests: codecs, normalization, identity merging, capability calculation and registry precedence.
- Protocol tests: deterministic local UDP/TCP fixtures and malformed input cases.
- Integration tests: ONVIF simulator and project firmware simulator.
- Hardware tests: physical cameras across the supported vendor/model matrix.
- UI tests: progress, cancellation, partial batch failure, unknown devices and unsupported actions.
- Platform tests: Windows, macOS and Linux network-interface behavior and firewall permissions.

Tests must not require real cameras for the normal CI pipeline. Hardware tests are a separate, explicitly labeled validation job.


## Adapter matching priority

The registry selects the matching adapter with the highest explicit `matchPriority`. The generic ONVIF adapter uses priority 10. A vendor/model adapter should use a higher priority only when it has positive, model-specific evidence (for example an exact manufacturer/model/firmware match and an authorized protocol implementation). If two matching adapters share the highest priority, resolution returns no adapter rather than depending on registration order. This prevents a generic ONVIF adapter from shadowing a future CP PLUS or Prama adapter and prevents ambiguous vendor matches from silently selecting the wrong protocol.
