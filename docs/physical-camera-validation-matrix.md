# Physical camera validation matrix

This matrix is a required release artifact. No vendor/model/firmware combination is certified by protocol simulation or by another model from the same brand.

## Per-device record

| Field | Required value |
|---|---|
| Vendor / exact model | Manufacturer and full model identifier |
| Hardware revision | Label or device-reported revision |
| Firmware | Full build/version string and date if available |
| Initial state | Factory-new, already activated, reset, unknown |
| Power / network | PoE injector or switch, link speed, VLAN, topology |
| Host | OS version, app build, selected interface and IPv4 subnet |
| Discovery | ONVIF / Oxita / SSDP / TCP candidate and response evidence |
| Setup | HTTP/HTTPS endpoint, status, redirect behavior, certificate result |
| Activation | Required / already active / unsupported / failed / completed with authoritative evidence |
| Identity | MAC, serial, manufacturer, model, stable ONVIF endpoint |
| Network read-back | Address, mask, gateway, DNS, DHCP before and after |
| Result | Pass / fail / blocked / not testable, logs and reproduction steps |

## Required scenarios

- First-time activation and already-activated camera.
- Incorrect credentials, locked account, unsupported model and timeout.
- Camera changes IP during setup; DHCP lease and static address cases.
- Wrong subnet, duplicate IP, blocked TCP/UDP services, VLAN/client isolation.
- ONVIF disabled, partial ONVIF implementation and no-ONVIF camera.
- HTTP-only setup, HTTPS with valid certificate, invalid/self-signed certificate.
- Legacy setup pages requiring browser plug-ins or vendor discovery utilities.
- Reboot, power interruption, cancellation and app background/foreground.
- Verify network read-back without confusing missing fields with unchanged values.

## Release gate

Automated unit, parser, mock-transport and CI tests can pass without hardware. Physical vendor compatibility remains **not validated** until at least one physical unit for each claimed model/firmware range has a completed record above. A simulator or TCP responder is not a physical camera test.
