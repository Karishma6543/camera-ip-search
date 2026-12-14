# Oxita first-boot onboarding in Device Manager

## Current supported path

1. Device Manager sends the existing version-1 Oxita Contract B UDP probe on UDP/9988 on each eligible local IPv4 interface.
2. The camera replies with its MAC, current IPv4 address, HTTP/RTSP ports, SoC, firmware version and explicit `activated` state.
3. A response with `activated: false` is displayed as **Not activated**. It is not promoted to Initialized/Ready.
4. Select the live device and choose **Initialize / open camera setup**. The in-app browser opens the camera's same-host setup page; the user completes the firmware's first-boot flow there.
5. After setup, run fresh discovery and refresh device information. The app must not infer successful activation from a successful page load.
6. For an authenticated ONVIF device with a verified stable identity and interface token, static IPv4/DHCP configuration can be applied through ONVIF and read back.

## Network constraints

The UDP discovery protocol is IP-based. The camera must have a usable IPv4 address, normally supplied by DHCP or link-local addressing, to answer it. A camera with no IPv4 address at all cannot be assigned one by this discovery response alone. The current application does not silently change the PC's Ethernet settings.

A static-IP write is not the same as factory activation. It requires a responding ONVIF device service, credentials, a verified interface token, and device authorization. Vendor-specific activation for CP PLUS, Prama and Hikvision remains gated on official documented APIs/SDKs and exact-model testing.

## Firmware compatibility

The matching firmware daemon change is in `SiddharthBairi935/camera-web-ui`: it adds a UDP/9988 responder compatible with the parser already used here. The responder advertises only public discovery fields and does not expose credentials or serial numbers. Physical board testing is still required.
