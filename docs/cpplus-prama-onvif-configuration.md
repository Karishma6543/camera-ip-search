# CP PLUS and Prama compatibility strategy

## Compatibility objective

Oxita Device Manager is designed for broad compatibility across camera manufacturers, model families, hardware revisions and firmware versions. The application must not require a hard-coded model allowlist before attempting standards-based discovery and capability detection.

A model number or firmware version is useful for diagnostics, compatibility reporting, reproducing failures and hardware validation. It is not a prerequisite for the generic ONVIF path. The software must discover the capabilities exposed by each individual device at runtime and enable only operations supported by observed evidence.

"Designed for broad compatibility" is not a claim that every camera or firmware combination has already been tested. Proprietary activation and configuration behavior cannot be guaranteed without an authorized protocol contract and validation.

## Layered support strategy

1. **Discovery:** use standards-based discovery paths such as ONVIF WS-Discovery, SSDP and bounded network probing. Discovery only means a device responded; it does not prove identity or configurability.
2. **Identity:** query device information and retain manufacturer, model, hardware revision and firmware when the camera supplies them. Missing or unusual metadata must not block generic protocol probing.
3. **Capability negotiation:** query advertised services, operations, network interfaces and authentication requirements. Treat runtime responses as the source of truth for that device session, not a brand-name assumption.
4. **Protocol adapters:** prefer standards-based adapters such as ONVIF when the device exposes them. Use vendor-specific adapters only when an authorized, documented protocol/SDK is available. Exact model/firmware constraints belong in adapter matching evidence where the vendor protocol genuinely requires them; they must not restrict generic ONVIF support.
5. **Operation-level decisions:** evaluate each action independently. A camera may support reading identity and reboot but not network writes; it may support DNS configuration while not exposing a usable interface token for DHCP/static IP.
6. **Verification:** after a write, read back the setting where the protocol supports it, rediscover after address changes, and report verified, accepted-but-unverified, unsupported, authentication-blocked and failed outcomes distinctly.
7. **Compatibility telemetry:** maintain a sanitized capability record keyed by observed vendor/model/firmware/protocol details. Use this to improve interoperability without sending credentials or sensitive network secrets.

## Current ONVIF operations

Oxita uses the same standards-based ONVIF Device-service path for CP PLUS, Prama and other manufacturers when a camera exposes a compatible endpoint. Manufacturer matching alone never enables a write operation.

The current desktop implementation can request:

- Read device information, capabilities, services and network interfaces.
- Set static IPv4 configuration (including interface address/prefix and the separately managed default gateway).
- Enable DHCP.
- Configure DNS.
- Request a reboot.

These operations require an authenticated account with the corresponding permissions. The application validates the target endpoint against the discovered camera IP and verifies read-back where the operation supports it.

## Operation-specific prerequisites

| Operation | Required evidence |
|---|---|
| Static IPv4 | Same-host HTTP(S) ONVIF Device endpoint, a verified interface token matching the camera's current IPv4 address, current IPv4 address and subnet prefix |
| DHCP | Same-host HTTP(S) ONVIF Device endpoint and verified interface token |
| DNS | Same-host HTTP(S) ONVIF Device endpoint; a network-interface token is not required by the ONVIF DNS operation |
| Reboot | Same-host HTTP(S) ONVIF Device endpoint; a network-interface token is not required |

The desktop UI separates service-level readiness from interface-level readiness. DHCP and static-IP changes require verified interface evidence. DNS and reboot do not require that interface token.

If static IPv4 or DHCP is unavailable, refresh the camera and inspect its ONVIF GetNetworkInterfaces response. Oxita deliberately refuses to guess an interface token or write to an interface that does not match the camera's current IP address.

## Vendor-specific protocols

This implementation does not claim proprietary CP PLUS or Prama activation/configuration support. No undocumented CGI endpoint, private packet format, default credential or reverse-engineered activation flow is used.

When an official vendor protocol is needed, implement it as an additional adapter without narrowing or breaking the generic protocol paths. The adapter must declare its actual applicability and must not claim all models/firmware unless the official protocol documentation supports that scope. Obtain the relevant SDK/API documentation, licensing and redistribution terms, and representative hardware for validation. Model and firmware details help us build a validation matrix; they are not a demand that the architecture support only those exact units.

## Runtime compatibility reporting

For every device, report capabilities per operation, for example:

- Discovered / identity verified.
- ONVIF service reachable / authentication required.
- Read operation implemented / advertised / successfully exercised.
- Write operation implemented / permission verified / read-back verified.
- Vendor-specific adapter matched / no documented adapter / ambiguous adapter match.
- Unsupported or unavailable, with a sanitized reason.

Do not display a single blanket "CP PLUS supported" or "Prama supported" label when only some operations are available. Show what this particular camera can do in the current session.

## Validation strategy

Automated CI and protocol simulators validate implementation behavior, not universal hardware compatibility. Maintain a growing hardware validation matrix across representative device families and firmware releases. For each test unit, record:

1. ONVIF WS-Discovery result and device-service URL.
2. GetDeviceInformation result (manufacturer/model/firmware/serial, when supplied).
3. Advertised services and operations.
4. GetNetworkInterfaces response and selected interface token, if available.
5. Account role and authentication mode used.
6. Static IPv4 change and read-back, if supported.
7. DHCP change and read-back, including rediscovery after address changes, if supported.
8. DNS change and GetDNS read-back, if supported.
9. Reboot acceptance and successful rediscovery, if supported.
10. Sanitized logs and application commit SHA.

A camera may be discoverable over ONVIF but reject one or more write operations because of firmware behavior, disabled ONVIF configuration permissions, account role, authentication mode or vendor-specific implementation differences. Report these limitations accurately; do not infer unsupported behavior from a timeout alone.

Never store test passwords in source control or attach credentials to diagnostic logs.
