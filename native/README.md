# CyberCam 0.8.2 Aurora — Release Candidate

Based on the hardware-accepted Ghost7 source. The existing Ghost7 ARM64 build was tested on Gh0st OS with libcamera 0.7.2. The separate stock OS candidate requires compilation and physical validation. No Python runtime or network required for core camera operation. See ../STOCK-BUILD.md for release gates. The following older development notes are retained for reference.

## Aurora controls (Ghost7 baseline)

Physical F/Z/X/C or Fn arrow keys move within menus and the gallery; Enter opens/selects and Backspace returns. Gallery: Tab category, K twice delete, M zoom, V fullscreen, I info, P paired image. Video player: left/right seek, Enter play/pause. Camera sounds can be set to Classic at 100% for initial hardware validation. Older shortcuts and release statements in the historical sections below may no longer apply.

## Build and test without replacing the installed application

```sh
cd ~/CyberCam-0.8.1-Native
./build.sh
./run-ssh.sh --settings "$HOME/.config/cybercam-native/preview-081.conf" --output "$HOME/Pictures/CyberCamNative081" 2>&1 | tee native-081.log
```

Close the installed camera before testing. The wrapper temporarily stops active APPLaunch and DisplayMOD services, polls framebuffer release, and restores previously active services and the backlight on exit. A separate settings file and media directory avoid changing v0.7.3 preferences or media. Gallery includes the selected output folder and legacy Python media. Build uses one job and requires C++20, CMake, pkg-config, libcamera >= 0.8, libjpeg, ALSA (libasound2-dev), and the installed FFmpeg development libraries, ffmpeg and ffprobe. No ARM64 binary is included in the ZIP.

## Main controls

| Key | Action |
|---|---|
| 1 / 2 / 3 / 4 | Photo / GIF / Video / Timelapse |
| N | Quick NORMAL look, without cycling filters |
| L | Open category-ordered 26-look menu; W/S select, Enter or 6 apply, 0 back |
| 5 | Cycle next look directly |
| 6 | Capture / start / stop |
| 7 | Cycle mode resolution |
| 8 | Timelapse interval |
| G | Gallery |
| 9 | Settings; W/S scroll, A/D change, 0 back |
| X | Cancel pending burst/timer or GIF capture |
| E | Export active GIF |
| Q | Exit |

## Creative features

- Retains original 16 filter IDs and adds PORTRA400, INFRARED, NOIR, CYANOTYPE, DISPOSABLE90, THERMAL, MARS, MAC1984, AMBER CRT, COMIC, CINEMA, PS1 RETRO. Film, infrared and thermal effects are visual simulations, not sensor measurements or exact film emulations.
- GBOY now uses bounded box downsampling, luma autocontrast, mean-centered 1.35x contrast, Floyd–Steinberg diffusion and nearest-neighbor enlargement. At full strength the pre-JPEG luma is binary. This approximates the original Pillow algorithm in YUV; it is not a pixel-identical RGB/Pillow port. The other 15 original looks retain their v0.7.3 algorithms pending further visual parity work.
- 25/50/75/100% strength across photo, live preview, video, timelapse and GIF. Reduced strength allocates a temporary original YUV copy; test at 8 MP on device. Original resolution is retained but creative processing can reduce effective detail.
- Save Original defaults ON. When a look is applied, save the unfiltered JPEG first, then filter the same in-memory frame and save a second JPEG with a matching base name and look suffix. NORMAL mode saves one JPEG. Original is clean (no added date stamp), but reflects any camera exposure/WB, rotation and digital zoom. Date stamp is optional on the final photo. Existing files are never overwritten.
- Timer (off/3/5/10 seconds), sequential 1/3/5-photo burst, rule-of-thirds preview grid, 1/1.5/2/3x digital zoom, EV -2 to +2, auto/daylight/cloudy/tungsten white balance, optional shutter beep. Exposure and WB require advertised libcamera controls; actual device behavior is unverified. Burst captures wait for the JPEG writer, so burst speed depends on resolution and filter. Shutter sound defaults OFF.

## Native audio (experimental)

Regular video only. Microphone defaults ON. The recorder opens native ALSA capture at 48 kHz, mono S16_LE, using the tested `plughw:CARD=ES8389Audio,DEV=0` device name (not a card number), with `default` as an open-failure fallback. Override using `CCN_AUDIO_DEVICE=...`. No FFmpeg capture subprocess or temporary PCM file is used in the production video path. The mic must provide samples before recording starts; readiness wait is bounded to 1.5 seconds after opening/configuring the device. Native libavcodec AAC-LC at 96 kbps is interleaved with the existing H.264 stream through libavformat. Capture uses a three-second bounded PCM queue, a timestamp origin estimated from ALSA read completion/backlog, and a 48 kHz sample clock. Drift is not actively corrected; real clap tests are required. Samples before video onset are trimmed and missing intervals are zero-filled and counted. If microphone initialization fails, record video only. If capture fails after the MP4 header, finish the existing audio track with silence as needed and report missing samples. An encoder/mux/write failure can leave a `.partial.*` file, not a successfully published MP4.

New Settings rows: AUDIO PROFILE (RAW 0 dB, STANDARD +12 dB, VOICE +18 dB, OUTDOOR +6 dB), MIC GAIN (0/6/12/18 dB or PROFILE), AUDIO LIMITER, PLAYBACK VOL (25/50/75/100%). Selecting a profile resets gain to PROFILE and limiter ON except RAW. These profiles differ in gain only. The limiter uses instantaneous block peak attenuation and a smoothed release, ceiling -1 dBFS before AAC; AAC decoded peaks can differ. No aggressive compression, noise reduction, or automatic gain control is enabled/implemented. A limiter cannot undo input clipping. The live meter estimates post-DSP peak dBFS. System-wide mixer controls are not changed. Gallery playback and shutter sound still use external FFmpeg; playback volume applies only to Gallery audio. GIF and timelapse stay silent.

On device, log `MIC_ACTIVE startup_ms=...`, `MIC_FIRST_OFFSET_US ...`, `AUDIO_MUXED samples=... packets=... missing_samples=... dropped_samples=... xruns=...`, `MP4_SAVED ... FINALIZE_MS ...`. Test actual audio onset, synchronization, loudness, and playback, not just track duration. Target startup <200 ms and finalization <1s are not benchmarked. Record with a clap at start and end, then check:

```sh
ffprobe -v error -show_entries stream=codec_type,codec_name,width,height,sample_rate,channels,start_time,duration -of json FILE.mp4
ffmpeg -hide_banner -i FILE.mp4 -af silencedetect=noise=-45dB:d=0.3 -vn -f null -
ffmpeg -hide_banner -i FILE.mp4 -af volumedetect -vn -f null -
```

If hardware capture conflicts with PipeWire or fails, report the log; an ALSA default PCM may be selected using `CCN_AUDIO_DEVICE=default`. `CCN_AUDIO_OUTPUT_BACKEND=pulse CCN_AUDIO_OUTPUT=default` selects Pulse playback if needed. FFmpeg is still needed for Gallery, GIF and test fixture generation. The old subprocess path in `audio.hpp` remains solely for the legacy synthetic regression test and shutter helper; it is not used by `Recorder`.

## Gallery

4/A previous, 6/D next, 5/Enter play/pause/open, X twice delete, 0/G back. F cycles ALL, PHOTO, VIDEO, GIF, LAPSE, ORIGINAL, FILTERED. Original category includes explicit NORMAL pairs and unsuffixed native photos; unknown legacy names remain available in PHOTO and ALL. T opens four-thumbnail grid (one decoder at a time); 5 opens selected file. I shows filename, resolution, size, duration and modification date. The footer identifies the selected filter/role. Z toggles centered 2x view; V toggles expanded view with navigation overlays. Filtered photographs appear first within matching original/filtered groups. P switches to the matching image, returning to ALL if it is hidden by the category. Both remain separate files; deletion only removes the selected file. Legacy PNG images are included. Long legacy filenames can be truncated on the small display.

The four-frame recording queue and queue/audio timing diagnostics from the tested 0.7.7 patch are integrated. Benchmark duration supports 5–600 seconds. 8 MP uses the validated single-buffer default; allocation failure remains possible under extreme memory pressure.

## Release

Run all twelve suites on device and validate the live capture and playback before building the final package. The existing `package-deb.sh` supports version 0.8.1 and resolves device runtime dependencies. Once validated, it generates `dist/cybercam_0.8.1_arm64.deb` plus checksum. Do not install it until satisfied with the standalone test; do not submit it to AppStore yet. No new GitHub commit was made by this build. See RELEASE.md and TEST-RESULTS.txt.

## Performance validation

`./build/filter_bench --reps 5 > filter-bench.csv` measures all 26 looks at all ten presets (synthetic YUV420 input; no camera or audio). Use explicit size arguments to narrow the matrix. Times exclude frame copying and encoding. Run `python3 benchmark-recordings.py --size 1640x1232 --decode` for real camera + audio with preview; repeat `--size` for additional resolutions or `--look` for selected looks. This runs 26 independent recordings by default, holds one display-service session for the entire benchmark, restores previously active services, aborts on capture failure, uses disk space, retains all clips/logs, and takes several minutes. Results are in the printed Pictures directory. Close other camera apps first. Do not interrupt unless needed; no installed settings/media are changed. A PASS checks expected streams, strictly increasing per-stream packet DTS, and zero reported queue/audio drops, not visual quality or sync.

The settings debounce waits 1 s after the last change (max 5 s when idle), defers during capture, retries failed saves and flushes on orderly exit. Abrupt power loss before flush may lose recent changes. The previously validated CINEMA LUT patch is included. GBOY/MAC1984 resizing, COMIC, PORTRA400, DISPOSABLE90 and generic INFRARED/PS1 paths were optimized with full-frame equivalence tests. The microphone device and sample format are unchanged; see the 0.8.1 recording changes below.

## v0.7.7 real-time video path (retained)

`./build/filter_bench --video --reps 5 1640x1232` measures the new video path; without `--video` the original photo path is measured. GBOY and MAC1984 video use an aspect-preserving grid no larger than 320×240, still with Floyd–Steinberg and full export dimensions. Their texture is intentionally coarser; photo, preview, GIF and timelapse retain the original algorithm. FILM1999, DISPOSABLE90, C64RETRO, NEONEDGE and COMIC use specialized exact-output paths. ARM64 NEON acceleration in FILM1999, C64RETRO, NEONEDGE and COMIC requires on-device equivalence and speed validation. The timestamp checks in the benchmark inspect the actual MP4 DTS separately from the decoder output time base. The 0.7.9 finalization order waits for the final encoded video timestamp. A 10-second test does not establish long-term A/V sync.

## 0.8.1 recording reliability QA
26 selectable looks. 4TONE and PIXEL are retired; old photos retain their Gallery labels and their old settings default to NORMAL. GBOY is unchanged. Run `python3 cybercam-081-release-qa.py` for 48 device cases, then repeat the five-minute GBOY recording using `python3 benchmark-recordings.py --size 1640x1232 --look GBOY --duration 300 --decode`. All queue/audio counters must be zero. See RELEASE-NOTES.md. Historical benchmark data includes retired internal IDs.

## 0.8.0 asynchronous MP4 writer (retained)
Full-resolution 3280x2464 photos default to one camera buffer (validated on 0.7.9 patched hardware, including dual capture and Gallery return). All other camera profiles remain unchanged. Both H.264 and AAC hand off deep-copied compressed packets to one writer thread after MP4 header creation. The queue accounts for up to 4 MiB and 512 outstanding packets, including the active write (not total process memory, the producer’s temporary packet copy, or internal FFmpeg buffers). A 1.5 s full-queue timeout or sink error fails the recording explicitly and leaves a partial file; packets are never silently discarded by the writer. The worker waits for the writer to drain before writing the trailer and publishing. `MUX_WRITER` reports peak accounted bytes, packet count, actual mux call latency and enqueue latency. The previous `AUDIO_STAGE_TIMING mux_max_ms` is now `enqueue_max_ms`. The 0.8.0 ALSA profile used 120 ms; see the new 0.8.1 profile below. The H.264 encoder, GBOY, other filters and audio endpoint calculations are unchanged.

After building on Cardputer Zero, run `python3 cybercam-081-release-qa.py --recording-only` (eight targeted tests) before the full 48-case suite. Keep outputs on the SD card to exercise the intended write path. This is a release candidate, not hardware-certified.

## 0.8.1 independently configurable recording experiments
Default: `CCN_AUDIO_BUFFER_MS=600 CCN_VIDEO_QUEUE=4 CCN_MIC_NICE=0`. The new ALSA setup requests a 600 ms hardware/plugin buffer and a separate 30 ms period, reports negotiated values, and falls back to the original 120 ms setup if configuration fails. The QA does not count a fallback or inadequate negotiated size (<500 ms) as a pass for the new profile. No changes to microphone sample rate, gain, filter, bitrate, timestamps, async mux writer, photo profiles, OS settings or installed application.

First run `python3 cybercam-081-release-qa.py --recording-only` (three 30 s NORMAL 1080p, three 30 s GBOY 1640x1232, two 300 s GBOY). For short isolated comparison use `CCN_AUDIO_BUFFER_MS=120 python3 cybercam-081-release-qa.py --short-only` (legacy ALSA setup), or `CCN_VIDEO_QUEUE=6 python3 cybercam-081-release-qa.py --short-only` (two more raw frames; roughly 5.9 MiB at 1080p, excluding allocation overhead). Do not combine changes until independently tested. `CCN_MIC_NICE=-5` requests negative nice for the capture thread only, subject to existing process permissions; default is inherited normal priority, no sudo/capability or scheduler changes. If denied, QA reports failure of that experiment; no need to grant extra permissions merely to run it.

`MIC_PRIORITY`, `MIC_CAPTURE_TIMING`, and `SCHED_DIAGNOSTICS` report the requested/effective nice, maximum gap between successful reads, estimated capture backlog, recorder thread CPU time during the worst wall-time iteration, and maximum accepted-frame timestamp gap. These help distinguish CPU work from waiting or descheduling, but do not prove a specific kernel or hardware cause. `--short-only` runs six tests, `--recording-only` runs eight, and full release QA remains 48. Keep strict zero queue drops, missing audio samples and XRUNs. Native hardware acceptance pending.
