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

The desktop C++ code contains a `CameraInitializationAdapter` contract and ambiguity-safe `InitializationAdapterRegistry`; it is an extension boundary, not a claim that vendor SDK integrations already exist. A vendor adapter may be enabled only when its protocol/SDK behavior is backed by official documentation or an authorized SDK, the license and platform support are reviewed, and automated protocol tests exist. ONVIF discovery does not standardize first-time activation. Until an adapter is implemented and validated, Initialize uses the camera's own setup UI and labels unsupported/unknown activation state. No CP PLUS, Prama or Hikvision proprietary activation behavior is inferred from brand detection alone.

## Post-initialization network read-back

After a fresh discovery matches the selected camera using strong identity evidence, compare the fresh ONVIF network fields with the pre-setup snapshot. Always record the current address; compare subnet mask, gateway, DNS and DHCP only when both snapshots report a known configuration. Record changed fields and current values in the operation history. Missing fields are unknown, not a mismatch. Identity match and network read-back do not by themselves prove first-time activation; explicit device activation evidence remains a separate requirement.

## Validation required before merge

- Desktop: Windows, macOS and Linux build/test matrix.
- Mobile: Flutter analyze and unit/widget test suite.
- UI: reachable, not reachable, not checked, permission denied, empty scan, stale device, no HTTP endpoint, activation-required/login-required/unsupported setup page.
- Hardware: multiple vendor families and firmware generations; record tested model/firmware separately from generic ONVIF compatibility.


## Vendor-specific activation evidence reviewed (2026-12-10)

| Vendor | Public evidence found | Engineering decision |
|---|---|---|
| Hikvision | The official South Asia HiTools catalogue describes HiTools Delivery as integrating SADP device discovery, one-click activation, network configuration and password reset; the catalogue also lists Device Network SDK packages for Windows and Linux. The official camera manual describes LAN activation by selecting a device and setting a new password, with the PC and camera on the same subnet. | A real vendor-specific integration path exists, but do not copy undocumented wire behavior. Obtain and review the SDK package and its Materials License Agreement, identify the supported SDK APIs and OS/CPU coverage, then implement an optional desktop adapter with mock-backed tests. Mobile support must use a supported API or documented device web flow; do not assume the desktop SDK works on Android/iOS. |
| CP PLUS | A CP PLUS-branded camera quick-start guide available through a third-party document mirror describes IP Finder/web-interface initialization on select models and requires the PC and camera to share a subnet. | This supports a guided IP Finder/web setup fallback, not a universal activation protocol. Obtain the exact official SDK/protocol documentation from CP PLUS before implementing a native activation adapter. Model coverage must remain explicit. |
| Prama | Prama's official download centre exposes an SDK download category, but the public listing reviewed did not provide an activation protocol/API contract or model/firmware coverage. | Request the relevant SDK, license and activation documentation through the official partner/support channel. Do not infer compatibility from the existence of an SDK category. |

### Source links

- Hikvision official HiTools / SDK catalogue: https://pro-av.hikvision.com/sa/support/tools/hitools/
- Hikvision official Network Camera User Manual (activation via SADP and web browser): https://assets.hikvision.com/prd/normal/all/doc/m000000187/UD28967B-E_Network-Camera_User-Manual_5.7.20_20260528.pdf
- CP PLUS camera quick-start guide copy (third-party mirror; obtain the current official revision before product certification): https://device.report/m/c100b1f50264007b045c352febd47df5ee00ea4a67a8892cc99328c3163d0644
- Prama official downloads / SDK category: https://www.pramaindia.in/support/download/client-software/

**Current implementation status:** this sprint does not claim a native CP PLUS, Prama or Hikvision activation adapter. Hikvision is the clearest next native-adapter candidate, subject to SDK license review, package access, platform support and model/firmware tests. The camera's own setup page remains the safe cross-vendor fallback.
