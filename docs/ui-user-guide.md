# User guide: screens, buttons and options

This guide describes controls wired into the current desktop source. A visible device field or action does not imply that every camera model supports it. Physical-camera compatibility remains unverified until an exact model and firmware are tested.

## 1. Discover devices

1. Open the application.
2. **Discover cameras** always uses all eligible active IPv4 interfaces. The interface selector is used by the explicit **Scan subnet** action and interface-scoped network operations.
3. Click **Discover cameras** for ONVIF WS-Discovery, Oxita Contract B UDP discovery, SSDP/UPnP and a fast TCP sweep of up to 512 hosts per eligible active subnet. The primary action uses only priority ports; it does not run the deep-port phase. While active, the button becomes **Stop scan**.
4. Results appear in **Live Scan Results**. A new discovery run replaces the previous live result set.
5. If a device does not answer protocol discovery or the fast sweep, select its connected adapter and use **Scan subnet**. Review the interface, scope and host count before starting. This runs the broader fast-plus-deep TCP port set over a maximum 1,024-host window; results are unverified candidates, not confirmed cameras.

Discovery is local-link IPv4. It does not automatically cross routers or VLANs. An open TCP port does not prove that a host is a camera or supports ONVIF.

## 2. Live Scan Results and Saved Inventory

- **Live Scan Results** is the current session's discovered devices and candidates. It starts empty when the app opens. Starting discovery or a subnet scan replaces the previous live set.
- **Saved Inventory** is a separate app-private historical list of confirmed devices observed in earlier scans. It is not a live reachability view.
- Manually added IP/hostname entries are temporary candidates for the current session. They are not saved inventory records and are not proof that a camera is present.
- The current UI does not provide per-record deletion, age-based retention, import, backup or restore. Confirmed inventory and operation history are stored in JSON files in the application data folder. Malformed existing files are preserved rather than silently overwritten.
- Camera passwords and session-scoped ONVIF interface tokens are not persisted.

## 3. Top bar and live-result controls

| Control | What it does |
|---|---|
| **Help** | Opens in-app guidance about discovery and safe network operations. |
| **Settings** | Shows the application version, selected scan interface and local application-data folder. The folder contains saved-inventory.json and operation-history.json when those stores have been created. |
| **Search** | Filters the live result table by available device fields such as IP, name, MAC, model and serial. |
| **Network interface selector** | The primary Discover action always scans all eligible active IPv4 adapters. This selector chooses the single interface used by Scan subnet and interface-scoped network actions. |
| **Device type filter** | Filters evidence-based classifications such as Camera, NVR, Router, Switch, Printer, Computer and Unknown. A Probable classification is not a verified identity. |
| **Manufacturer filter** | Filters by the manufacturer/discovery evidence shown by the application; it is not a vendor certification. |
| **Status filter** | Filters current reachability/activation evidence. Unknown means the app has not confirmed that state. |
| **Add device** | Adds a temporary IP/hostname candidate to the live session. It does not verify or persist the device. |
| **Export CSV** | Exports the current live result set. Review the CSV before sharing it because it can contain local network and device identifiers. |
| **Rename** | Sets a local friendly label for the selected discovered device; it does not rename the camera itself. |
| **Check reachability** | Tests selected/checked devices, or the current displayed set when none are selected. It can be cancelled while running. |
| **Scan subnet** | Runs the broader fast-plus-deep TCP candidate scan on the selected IPv4 interface, up to a 1,024-host window. |
| **Discover cameras** | Runs ONVIF, Oxita Contract B and SSDP/UPnP discovery plus the fast TCP sweep across all eligible active IPv4 subnets. |

## 4. Device workspace

The lower workspace contains **Device Info**, **Configuration** and **Operation History**.

### Device Info

Select a live row to inspect manufacturer, model, firmware, serial, hardware identifier, discovery source, capabilities, services and any verified network information. Empty values mean the device did not provide that field during the latest confirmed exchange; they do not prove that the feature is absent.

### Configuration

| Action | Purpose and safety behavior |
|---|---|
| **Refresh device info** | Queries the selected ONVIF device service for device information, capabilities, services, network interfaces and DNS where supported. Credentials may be requested when challenged. |
| **Initialize / Open web interface** | Opens the selected camera's HTTP(S) setup page inside Oxita's embedded browser. Navigation is restricted to the selected camera host. Opening a page is not camera activation and does not prove that initial credentials or setup were completed. |
| **Live View** | Opens the RTSP/RTSPS playback dialog. Enter the stream path documented for the exact camera model/firmware and credentials in the separate fields. The host must match the selected camera; credentials are session-only. This is a preview, not a recording/VMS workflow. |
| **Preview IP configuration** | Validates a proposed IPv4 address, subnet mask, optional gateway and DNS locally. It does not contact or change the camera. |
| **Apply static IPv4 (ONVIF)** | Sends a guarded ONVIF static IPv4 request only when a matching interface token and stable camera identity are available. A valid unicast MAC or a confirmed manufacturer/serial pair is required; hardware ID or IP alone is insufficient. The app performs local validation and conflict preflight. Unknown conflict evidence blocks the write. The camera may disconnect immediately; there is no automatic rollback. |
| **Configure checked cameras** | Runs sequential per-camera static IPv4 configuration. Review each target and address before confirmation. A partial failure can leave earlier cameras changed; no automatic rollback is guaranteed. |
| **DHCP / DNS / Reboot** | ONVIF operations are available only when the selected adapter, camera firmware and account permissions support them. The app performs read-back where applicable. A reboot acknowledgement is not proof that reboot completed. |
| **Factory reset** | Intentionally disabled pending exact-model/firmware validation and recovery testing. |
| **Firmware information** | Displays device-reported firmware metadata. Firmware upload, update and recovery are not implemented. |

### Operation History

The application stores a bounded local activity history in operation-history.json. The history records recent discovery, scan, reachability and supported operation outcomes. It is not a remote audit service.

**Export diagnostics** creates a user-confirmed text file with application/OS/interface information and recent operation history. It excludes saved device records and ONVIF interface tokens, but may still contain local IP addresses, interface names, timestamps and error text. Review it before sharing.

## 5. Safe operator workflow

For discovery:
1. Choose the correct active network interface.
2. Run **Discover cameras**.
3. Use **Scan subnet** only when protocol discovery does not find the expected host.
4. Select a discovered device and refresh its ONVIF information.
5. Review the identity, discovery evidence and capabilities before attempting a write.
6. Use reachability checks when you need a current TCP response.

Before changing a camera IP:
1. Confirm the exact device and current address.
2. Refresh device information and confirm the ONVIF interface profile is current.
3. Preview the proposed address, mask and gateway.
4. Confirm that the target subnet is reachable and arrange recovery access.
5. Apply only when the identity and conflict preflight are explicitly confirmed.
6. Re-discover the device at its new address and verify the read-back. There is no automatic rollback.

For live view:
1. Confirm the selected camera IP.
2. Obtain the correct RTSP/RTSPS stream path from the model's documentation or camera configuration.
3. Enter the URL without embedded credentials and put the username/password in the separate fields.
4. Stop playback before closing the dialog. RTSP path compatibility depends on model and firmware.

## 6. Evidence terminology

- **Discovered:** a supported protocol response was received.
- **Candidate / unverified:** a TCP port responded during subnet scanning; device identity is not proven.
- **Reachable / Unreachable:** a TCP reachability result, not a complete health check.
- **Verified / High / Probable / Unverified:** confidence in classification based on available evidence, not vendor certification.
- **Activated / Not activated / Unknown:** activation is shown only when an authoritative source provides enough evidence. Opening the web page does not set activation to verified.
- The interface selector scopes explicit Scan subnet and interface-bound operations. Main Discover always uses all eligible active IPv4 adapters; it does not mean every VLAN or routed subnet is scanned.

## 7. Not available in this release

The following are not implemented as verified operations: universal first-time camera activation, initial password creation, firmware flashing/update/recovery, password changes, snapshot export, imaging/PTZ controls, event management, NVR channel management, proprietary CP PLUS/Hikvision/Prama adapters, SNMP/LLDP/mDNS discovery and routed/VLAN topology discovery. RTSP preview is implemented, but recording and VMS functions belong to the separate VMS product. Factory reset remains disabled pending exact-model/firmware validation. ONVIF static IPv4, DHCP, DNS and reboot depend on camera support, account permissions and successful read-back.
