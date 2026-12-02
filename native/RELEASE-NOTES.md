# CyberCam 0.8.1 — recording reliability candidate

- Based on v0.8.0, which passed native compilation, 12/12 C++ suites and two five-minute GBOY recordings (10,002 frames, zero queue drops and audio gaps); two short recordings failed.
- Requests 600 ms ALSA capture buffer independently of the 30 ms period. Explicit 120 ms legacy control and fallback; actual hardware parameters logged and validated.
- Optional six-frame raw queue and per-thread nice -5 experiments; default queue four, normal inherited priority. No OS changes or privilege elevation.
- Adds microphone capture gap/backlog and recorder CPU-vs-wall scheduling diagnostics.
- Retains 26 looks (including GBOY), single-buffer 8 MP photography, Gallery, GIF, timelapse, audio endpoint and asynchronous MP4 writer.
- Eight targeted recording tests, six-test short-only mode and strict 48-case full QA.

Native build and device recording reliability require validation.
