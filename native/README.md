# CyberCam 0.7.3 Native — Release Preparation

This release candidate adds bounded camera memory recovery and a device-native Debian packaging flow. Gallery, filters, GIF export, and capture features are preserved.

Development source release for M5Stack Cardputer Zero (CM0, ARM64, libcamera >= 0.8), based on the hardware-tested 0.7.2. Higher than published Debian 0.5.3. This is a source ZIP, not a compiled Debian package or an AppStore release.

## Changes from 0.7.1

- Permanent gallery Previous, Play/Pause, Next and Delete controls; Back remains in the header.
- Numeric 4/6 and A/D navigation, 5/Enter playback, X twice to delete; arrows remain supported.
- Gallery selection logs and deletion confirmation cancellation on other keys.

## Retained changes from 0.7.0

- Removed Boomerang and Stop Motion capture modes, including their keyboard routes, onion skin, reverse playback and frame undo code. Existing MP4s and other media remain intact and playable in Gallery.
- Main camera panel now shows Photo, GIF, Video, Timelapse, Gallery and Settings in every interactive mode. Photo shutter is labeled `6 CAPTURE` rather than `6 JPEG`.
- Settings now has a five-row scrolling viewport on the 320x170 LCD, an active-row highlight, position counter and scrollbar. Arrow keys continue to work when delivered by the keyboard. W/S, A/D, Tab and numeric alternatives avoid reliance on Fn-generated arrows. Held navigation keys repeat, but value changes and capture actions do not.
- Preserved native video/timelapse/photography, all sixteen optimized filters, existing media paths and settings format.

## Build and run

```sh
cd ~/CyberCam-0.7.3-Native
./build.sh
./run-ssh.sh 2>&1 | tee native-073.log
```

Same dependencies as 0.7.0: C++20 compiler, CMake, pkg-config, libcamera >= 0.8, libjpeg, FFmpeg libavcodec/libavformat/libavutil development libraries, ffmpeg CLI (GIF/gallery) and ffprobe (diagnostics). No Python runtime or networking. The SSH wrapper temporarily stops APPLaunch, restores the backlight, verifies framebuffer ownership and attempts to restore APPLaunch and brightness at exit.

## Controls

| Key | Action |
|---|---|
| 1 / 2 / 3 / 4 | Photo / GIF / Video / Timelapse |
| G | Gallery directly from the camera screen |
| 5 | Next filter |
| 6 | Capture / start / stop |
| 7 | Change resolution (except fixed-size GIF) |
| 8 | Timelapse interval |
| 9 | Settings |
| 0 | Mode menu / back |
| Q | Exit |

Settings: Up/Down or W/S or 8/2 to move; Tab moves down. Left/Right or A/D or 4/6 change the value; Enter advances the value. 0 or Esc returns. `SETTINGS_SELECTED n/7 key=...` records navigation in the terminal log. The first five settings appear initially; navigating down to rows six and seven scrolls the list. Brightness writes still require existing device permissions, and failures are reported without modifying permissions.

GIF: 6 starts an automatic 20-frame sequence, 320x240 at 10fps; 6 or E exports early after at least two frames. X cancels current GIF capture. Frames are spooled to disk, cleaned after successful export or explicit cancellation, retained on failure. Gallery: 4/A or left/up browses previous; 6/D or right/down browses next; 5/Enter plays or pauses; X twice consecutively deletes selected file; 0/G/Esc returns to camera. Persistent on-screen buttons and separate status row. Playback is a scaled 10fps preview; camera is released while gallery is open. No existing media or old hidden capture directories are automatically deleted.

Photo: VGA, 2MP, 4MP, 8MP. Video and timelapse: VGA, 960x720, 1280x720, 1280x960, 1440x1080, 1640x1232 and 1920x1080. 8MP remains sensitive to memory availability. Filter pipeline and hardware recording implementation unchanged from 0.7.0. Media: ~/Pictures/CyberCamNative; gallery also reads ~/Pictures/CyberCam. Settings: ~/.config/cybercam-native/settings.conf.

## Test

```sh
./build/creative_tests hardware
./test-filters.sh 1640x1232
```

`creative_tests hardware` generates a GIF and standalone hardware-encoded test MP4 (not a creative capture mode), checks decoding and gallery behavior. The host version uses `creative_tests media` for a software-encoded test clip. See TEST-RESULTS.txt. Device compilation and installed APPLaunch behavior for v0.7.3 still need validation. No changes to GitHub or AppStore.

## Memory recovery

Interactive startup, mode changes and return from Gallery use the same fallback policy. On ENOMEM, 8 MP and 4 MP get one retry after cleanup; then photo sizes descend 8 MP, 4 MP, 2 MP, VGA. Movie modes descend their supported preset list without changing modes. Other failures are not treated as memory failures. The saved preference remains intact; the display shows the actual size and a LOW MEM notice. Press the current mode key to retry its preferred size. Diagnostic fixed-size commands fail rather than silently changing resolution. No boot configuration, swap or CMA modifications. Actual 8 MP capture remains to be validated.

## Installable package

Run `./package-deb.sh` on the Cardputer Zero. It builds and runs all tests, resolves actual shared library dependencies with dpkg-shlibdeps, verifies AArch64 ELF and creates `dist/cybercam_0.7.3_arm64.deb` plus SHA-256. Install using `sudo apt install ./dist/cybercam_0.7.3_arm64.deb` after closing any running CyberCam. Launch the CyberCam icon through APPLaunch, not run-ssh.sh. The wrapper execs the native binary as the launcher user; it never stops APPLaunch or uses sudo. No service or permission changes. Existing Python media and settings remain untouched; gallery reads both old and native media paths, but Python preferences are not migrated.

See RELEASE.md for hardware acceptance and publication instructions.
