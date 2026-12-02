# CyberCam v0.8.1 — Native C++ for Cardputer Zero

CyberCam's first planned public native C++ release replaces the legacy Python camera pipeline with a compact ARM64 application designed for the M5Stack Cardputer Zero and IMX219 camera. It runs offline without a Python runtime for normal camera use.

## Highlights
- Full-resolution 3280 × 2464 JPEG photography, with optional matching original and filtered images.
- 26 selectable looks including GBOY, CINEMA, VHS1998 and MAC1984.
- Hardware H.264 MP4 recording up to 1920 × 1080; native ALSA microphone capture and AAC-LC audio.
- GIF capture, timelapse and local media gallery with pair switching, thumbnails, metadata and playback.
- Camera controls, burst, timer, filter strength, zoom and exposure settings.
- Asynchronous MP4 packet writer, larger ALSA capture buffer and single-buffer full-resolution photography for improved reliability on memory-constrained hardware.

## Validation on Cardputer Zero (December 1, 2026)
- Native ARM64 compilation and 12/12 C++ regression suites passed.
- 673 creative, gallery and filter equivalence checks passed.
- 8/8 targeted recording tests and 48/48 comprehensive hardware QA cases passed.
- Three five-minute GBOY recordings across the two QA runs: 14,980 recorded frames, zero reported queue drops, missing audio samples or ALSA xruns.
- Production package upgraded successfully from 0.7.3 to 0.8.1; SHA-256 verified after transfer.

These results describe the tested device and configuration, not a guarantee against intermittent faults. Manual APPLaunch and perceptual audio/video acceptance must be confirmed before public release. Video performance varies with resolution, filter and scene; the tested regular recording cases were approximately 16.6 fps. The 1640 × 1232 video preset remains experimental. Native audio is for regular video; GIF and timelapse are silent. The native edition has no Wi-Fi Gallery, Boomerang or Stop Motion modes. High-resolution capture depends on available camera memory. The package requires compatible ARM64 Debian libraries including libcamera 0.8 and FFmpeg 7.1 ABI libraries (see DEB dependencies).

## Installation
Download the ARM64 DEB and its SHA-256 file from the release, then on Cardputer Zero:

```sh
sha256sum -c cybercam_0.8.1_arm64.deb.sha256
sudo apt install ./cybercam_0.8.1_arm64.deb
```

Launch CyberCam from APPLaunch. Existing media should be retained; back up important files before upgrading. See `native/README.md` for controls, building and diagnostics.
