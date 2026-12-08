# CyberCam 0.8.2 Aurora — stock OS candidate build

This source bundle is based on the supplied Ghost7 backup. Its camera, audio, UI, filters and navigation algorithms are unchanged; CMake now probes the span and white-balance APIs separately rather than assuming an ABI from the version number. The packaging script supports a separate candidate version and checks the requested libcamera family. Audio playback utilities are recommended dependencies.

## Build in a separate environment

Use the included GitHub Actions workflow on a **new branch** of the CyberCam repository, or use Docker locally. Keep the original Gh0st SD card and verified Ghost7 package untouched. Do not upgrade, downgrade, symlink or replace libcamera on the working device.

1. Extract this archive into a separate directory. Copy `native/`, `ci/`, `.github/workflows/build-stock.yml`, `.dockerignore` and this document into a new branch (review changes before committing). Do not replace unrelated repository files. The workflow runs on pushes to v0.8.2-aurora-stock (and supports manual dispatch when registered on the default branch), has read-only repository permissions and uploads a candidate artifact; it never publishes a release or AppStore package.
2. For a local build on a computer with Docker running, from the extracted root run `bash ci/build-stock.sh`. On Intel hosts Docker needs ARM64 emulation; the public GitHub ARM64 runner is preferred. The script uses a disposable source copy. It creates `stock-artifacts/` containing the candidate `.deb`, checksum, test log, package metadata and build package inventory.
3. The container uses Debian Trixie and the Raspberry Pi signed APT repository. It checks that the resulting libcamera is 0.8.x. The upstream archive is live, not a pinned reproducible snapshot; if the matching library is missing or newer than 0.8.x, it fails rather than silently building against an unintended ABI. This is a stock-like build environment, not an exact copy of the M5Stack image. Compare actual target libraries before installing.

Expected candidate: `cybercam_0.8.2~stock1+lc08_arm64.deb`.

## Hardware verification (separate stock OS SD card)

On a stock OS device, first run `cat /etc/os-release`, `dpkg --print-architecture`, `apt-cache policy libcamera0.8 libavcodec61 libavformat61 libavutil59 libc6 libstdc++6`, and `dpkg-deb -f ./cybercam_0.8.2~stock1+lc08_arm64.deb Depends`. If any dependencies are unavailable, stop. Do not replace system camera libraries to make the package install. Check the checksum; simulate `apt -s install ./cybercam_0.8.2~stock1+lc08_arm64.deb` and stop if it would remove packages, switch camera ABI or unexpectedly upgrade critical libraries. Only after review, install with `sudo apt install ./cybercam_0.8.2~stock1+lc08_arm64.deb`.

Acceptance gates: APPLaunch start/exit and resume; all arrow controls; gallery navigation and seeking; shutter and video cues; microphone capture and playback; 8 MP photo and memory fallback; original GBOY appearance; 1080p H.264 video; 10-minute timelapse with frame counts and ffprobe validation; no unintended media deletion or overwritten files. Compare runtime logs. Do not publish as a universal package without passing physical tests on both camera stacks.

The already-built Ghost7 package remains the known-good artifact on Gh0st OS. Keep it as a separately downloadable legacy build. The store retains the highest version per package; two same-name entries are not a reliable ABI-selection mechanism. Resolve store distribution with maintainers before submitting a new version.
