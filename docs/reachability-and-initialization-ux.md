# Reachability and guided initialization UX

## Reachability language and visual semantics

- Reachable is green and means at least one tested TCP service accepted a connection.
- Not reachable is red and means none of the tested TCP service ports responded.
- Not checked, permission errors and unknown outcomes use neutral/amber presentation.
- Status is always written as text; colour is supplementary and never the only signal.
- A reachable TCP port does not prove camera login, video streaming, ONVIF support or activation.
- A failed TCP probe does not prove that a camera is powered off. Firewalls, VLAN isolation, disabled services, unsupported ports and subnet mismatch can all produce no response.

## Troubleshooting shown for Not reachable

1. Confirm camera power and PoE; inspect Ethernet link/activity indicators.
2. Confirm the selected PC network adapter is connected to the camera network.
3. Check the camera IP address, subnet mask and the PC adapter IPv4 subnet.
4. Check duplicate IP addresses, VLAN/router isolation and firewall policy.
5. If a factory static IP is suspected, consult the exact model manual before changing the PC adapter. Never change host network settings silently.
6. Retry discovery and reachability after correcting the network.

Guidance states the evidence and uncertainty rather than diagnosing a cable/power fault without evidence.

## Guided initialization stages

1. Select one live device candidate. Do not initialize stale or historical entries.
2. Preflight the current address, interface, observed services and device identity evidence.
3. Open setup using the camera's own validated HTTP(S) interface. Keep navigation scoped to the selected camera host and preserve TLS validation.
4. User completes activation using the camera's documented workflow. Never inject scripts, bypass login, guess credentials or automate undocumented password creation.
5. Rediscover on the same selected network interface; allow for a changed address after DHCP/static configuration.
6. Match identity using stable evidence such as MAC, serial plus manufacturer, or stable ONVIF endpoint. Same-IP response alone is reachability evidence, not proof of physical identity.
7. Verify read-back and explicit activation evidence. Do not mark Initialized merely because a browser page opened or the camera reappeared.

## Vendor adapter policy

A vendor activation adapter may be enabled only when its protocol/SDK behavior is backed by official documentation or an authorized SDK and has automated protocol tests. ONVIF discovery does not standardize first-time activation. Until a vendor adapter is implemented and validated, the universal Initialize action uses the camera's own setup UI and clearly labels unsupported/unknown activation state. No CP PLUS, Prama or Hikvision proprietary activation behavior is inferred from brand detection alone.

## Validation required before merge

- Desktop: Windows, macOS and Linux build/test matrix.
- Mobile: Flutter analyze and unit/widget test suite.
- UI: reachable, not reachable, not checked, permission denied, empty scan, stale device, no HTTP endpoint, activation-required/login-required/unsupported setup page.
- Hardware: multiple vendor families and firmware generations; record tested model/firmware separately from generic ONVIF compatibility.
