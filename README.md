# CyberCam v0.8.1 — by Cybern0mads

**Native offline camera for M5Stack Cardputer Zero · 8 MP photos · 26 creative looks · H.264/AAC MP4 · GIF · timelapse · local Gallery**

CyberCam is a keyboard-operated ARM64 C++ camera for the Raspberry Pi-based Cardputer Zero, IMX219 sensor and 320×170 display. Normal camera operation needs no Python runtime or network connection.

## Install

Download `cybercam_0.8.1_arm64.deb` and its `.sha256` file from the [GitHub releases page](https://github.com/cybern0mads/CyberCam/releases). On compatible Cardputer Zero firmware:

```sh
sha256sum -c cybercam_0.8.1_arm64.deb.sha256
sudo apt install ./cybercam_0.8.1_arm64.deb
```

Open CyberCam in APPLaunch. Back up important media before upgrading. Package dependencies include libcamera 0.8, FFmpeg 7.1 ABI libraries and ALSA.

## Features

- JPEG photos up to 3280×2464; optional clean original and filtered pair.
- 26 looks including GBOY, CINEMA, MONO and retro/film simulations.
- Hardware H.264 video up to 1920×1080, with native ALSA/AAC microphone audio and adjustable gain.
- GIF animation, timelapse, local Gallery, thumbnails, metadata and pair switching.
- Timer, burst, zoom, filter strength, grid, exposure and white balance.

| Key | Action |
|---|---|
| 1 / 2 / 3 / 4 | Photo / GIF / Video / Timelapse |
| 6 | Capture / start / stop |
| 7 | Resolution |
| 8 | Timelapse interval |
| N / L / 5 | NORMAL / look menu / next look |
| G / 9 | Gallery / settings |
| E / X | Export GIF / cancel |
| 0 / Q | Back or mode menu / exit |

## Build and validate

The native source lives in [`native/`](native/). On the compatible ARM64 device:

```sh
cd native
./build.sh
python3 cybercam-081-release-qa.py --recording-only
python3 cybercam-081-release-qa.py
./package-deb.sh
```

See [native documentation](native/README.md) for detailed settings, dependencies and troubleshooting. See [release notes](RELEASE-0.8.1.md) and [hardware QA evidence](native/HARDWARE-QA-0.8.1.txt).

The December 1, 2026 hardware QA recorded 12/12 C++ suites, 8/8 targeted recording cases and 48/48 comprehensive cases passed. Manual acceptance is separate from automated QA. High-resolution photography is memory-dependent; regular video averaged approximately 16.6 fps in tested cases, and the 1640×1232 recording preset is experimental. Native GIF and timelapse are silent. Wi-Fi Gallery, Stop Motion and Boomerang are not part of the native edition.

## Legacy edition

The older Python source and history are preserved. Its controls, screenshots and features differ from the native edition. See [legacy README](README-LEGACY.md) for historical documentation. Do not use the legacy packaging scripts to build the ARM64 native edition.

## License

See [LICENSE](LICENSE).
