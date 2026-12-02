# CyberCam v0.7.3 — Native Edition

Release preparation branch. The full native source archive and ARM64 Debian binary have not yet been uploaded. Do not publish until installed-device tests pass.

CyberCam has been rewritten in C++ for Cardputer Zero. The new offline camera engine features hardware-accelerated H.264 video and timelapse, photo capture up to 8 MP (subject to camera memory), 16 optimized retro filters, looping GIFs, and local gallery playback. Direct Gallery access, visible navigation, and scrollable settings improve keyboard usability. The new camera memory recovery policy retains preferred resolutions and reports active fallback resolution. Boomerang, Stop Motion and Wi-Fi sharing are not included in this edition. Existing media is preserved; both legacy and native media directories are visible in Gallery. ARM64 package replaces the prior architecture-independent Python package under the same package name. Requires compatible libcamera 0.8 runtime and FFmpeg libraries.

## Release gates

- Upload complete native source to `native/` on this branch.
- Build with `./package-deb.sh` on Cardputer Zero and run all six test suites.
- Validate installation and upgrade from the existing 0.5.3 package, APPLaunch handoff and exit, 8 MP capture and fallback, all capture modes, Gallery, settings and preservation of existing media.
- Review and merge the source branch; tag the verified commit `v0.7.3` and attach `cybercam_0.7.3_arm64.deb` and its SHA-256 checksum to the GitHub release.
- Submit the verified package to the existing `cybercam` listing at https://dev.cardputer.cc/. Do not unpublish 0.5.3.
