# Live-only device discovery — implementation contract

## Product behavior

Oxita Camera IP Search is a live network scanner, not a persistent inventory manager. Desktop and mobile must present one current-session device list and keep discovered device records only in memory.

## Required behavior

- Remove the Saved Inventory view, saved-device CRUD, inventory backup/restore, and all persistence of discovered/manual device records.
- Do not create, open, migrate, or write a SQLite/SQL database for device discovery, device metadata, labels, scan snapshots, or operation history.
- Do not hydrate the device list from files, databases, backups, or prior sessions at startup.
- A new scan starts a fresh session and clears the prior result set before discovery begins.
- Stopping/cancelling a scan clears the live result set and selection.
- While live discovery is active, refresh observations and remove devices only after a bounded missed-response/reachability policy (never on one missed packet). Protocol-discovery observations expire after 20 seconds without a valid response. TCP-only candidates from a one-shot bounded subnet sweep receive a 120-second session TTL so early scan results are not removed before a sweep completes.
- When the application loses its active network session or exits, live device records are discarded. Relaunch starts empty.
- Manual IP candidates, if retained, are session-only and disappear on stop/reset.
- Camera initialization is available directly from the selected live result. Initialization state is transient and must not require a saved inventory record.
- Preserve non-inventory security functions such as OS secure credential storage only if they remain explicitly separate from device/session persistence. Do not persist camera discovery results or credentials in a new general-purpose database.
- Operation history, if displayed, is in-memory for the current app session only. Diagnostic export must not reintroduce a persistent inventory database.

## Cross-platform acceptance

1. Cold launch shows no previously discovered devices.
2. Scan discovers and displays currently responding devices.
3. A device that stops responding is removed only after the documented expiry policy.
4. Stop/reset clears devices, selection, and transient initialization state.
5. A subsequent scan shows only fresh observations.
6. App restart shows an empty result list.
7. No SQLite database is created or accessed for device records/history.
8. Initialization can be launched from a current live result and uses the existing safe HTTP(S)/ONVIF flows.
9. Desktop and mobile have matching lifecycle semantics and equivalent tests.

## Engineering notes

- Keep discovery protocol, ONVIF configuration, identity verification, and camera setup support. This change removes persistence, not capabilities.
- Keep device records in a session-scoped in-memory map keyed by the strongest available identity evidence, with safe IP fallback and conflict handling.
- Never infer successful initialization from opening a browser page or from a camera merely being rediscovered.
- Add deterministic tests for fresh scan reset, stop reset, stale expiry, transient manual candidates, and initialization from a live result.


## Combined protocol and subnet discovery

- The primary Discover action starts ONVIF WS-Discovery, Oxita UDP 9988 and SSDP/UPnP protocol probes together with a TCP service sweep.
- With no interface selected, the TCP sweep uses every eligible active IPv4 interface; a selected interface scopes both protocol discovery and TCP probes to that interface.
- The scanner binds each TCP connection to the source IPv4 address belonging to the target interface. It reports source-address bind failures and a specific zero-response diagnostic instead of silently presenting an unexplained empty result.
- The automatic sweep checks all usable host addresses on subnets up to 4,096 hosts. Larger subnets use a 4,096-address window centered around the local interface address. The explicit subnet action uses the same policy: full coverage up to 4,096 hosts and a 4,096-address window on larger networks.
- TCP-only results are unverified network candidates. Multiple open ports are merged into one host record; ONVIF/Oxita/SSDP identity evidence can subsequently upgrade classification.
- UDP SSDP port 1900 is not incorrectly probed as TCP. The TCP fingerprint set includes common camera, NVR, management, printer and computer services.
- Cancellation stops both protocol discovery and active/pending TCP probes. Candidate records remain for the documented 120-second TTL and are not expired while the subnet sweep is running.
- Devices outside a larger-subnet scan window, devices with every probed TCP port filtered/closed, VLAN-separated devices and Wi-Fi clients isolated from one another can still be undiscovered. This is an explicit network-coverage limitation, not proof that no device exists.
