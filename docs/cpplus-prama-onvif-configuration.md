# CP PLUS and Prama configuration through ONVIF

## What this implementation supports

Oxita uses the same standards-based ONVIF Device-service path for CP PLUS, Prama and other manufacturers when a camera exposes a compatible ONVIF endpoint. Manufacturer matching alone never enables a write operation.

The current desktop implementation can request these ONVIF operations:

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

The desktop UI now separates service-level readiness from interface-level readiness. Previously, a shared preflight helper required an interface token for DNS and reboot as well as DHCP. This incorrectly blocked DNS/reboot on ONVIF cameras whose network-interface response could not be matched, even though those operations do not use the interface token. DHCP retains the interface-token prerequisite.

If static IPv4 or DHCP is unavailable, refresh the camera and inspect its ONVIF GetNetworkInterfaces response. Oxita deliberately refuses to guess an interface token or write to an interface that does not match the camera's current IP address.

## Vendor-specific limits

This does not add proprietary CP PLUS or Prama activation/configuration APIs. No undocumented CGI endpoint, private packet format, default credential or reverse-engineered activation flow is used.

Before adding a vendor-specific adapter, obtain:
- Exact camera model and hardware revision.
- Exact firmware version.
- Official SDK/API documentation for that model family.
- Written permission and redistribution/licensing terms for any SDK dependency.
- A physical test unit and a test account with the required permissions.

A camera may be discoverable over ONVIF but reject one or more write operations because of model firmware, disabled ONVIF configuration permissions, account role, authentication mode or incomplete vendor implementation. CI and simulator tests are protocol-level evidence only; they do not certify CP PLUS or Prama hardware.

## Hardware acceptance checklist

For each exact model/firmware, record:
1. ONVIF WS-Discovery result and device-service URL.
2. GetDeviceInformation result (manufacturer/model/firmware/serial).
3. GetNetworkInterfaces response and the selected interface token.
4. Account role and authentication mode used.
5. Static IPv4 change and read-back.
6. DHCP change and read-back, including rediscovery after address changes.
7. DNS change and GetDNS read-back.
8. Reboot acceptance and successful rediscovery.
9. Sanitized logs and application commit SHA.

Never store test passwords in source control or attach credentials to diagnostic logs.
