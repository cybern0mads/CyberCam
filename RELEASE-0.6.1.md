# CyberCam v0.6.1 — offline camera candidate

Status: hardware-test candidate. The branch was prepared from main (v0.5.3); the complete v0.6.1 source snapshot and package still need to be pushed before this branch represents the new build.

## Changes in the locally built candidate
- Remove the optional HTTP/Wi-Fi gallery server, token authentication and network CLI options.
- Retain the on-device Gallery (key 9) and existing media.
- Disable the application network permission in AppStore metadata.
- Split the persistent camera engine into a dedicated lightweight Python module, limit preview publication to 8 FPS and add startup diagnostics.
- Preserve existing photo, video and creative modes; no changes to operating-system Wi-Fi, SSH, swap or CMA.

## Validation
The local source regression suite passed 78 tests, including simulated camera subprocesses and offline gallery checks. The physical camera performance and stability are not verified; this is not a production release. The preceding v0.6.0 build exhibited startup timeouts and slow capture on Cardputer Zero.

## Next step
Push the complete v0.6.1 source snapshot, verify the package on a physical Cardputer Zero, and only then consider merging or publishing.
