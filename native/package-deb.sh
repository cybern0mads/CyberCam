#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
# Keep release candidates below final 0.8.2.
version="${CC_PACKAGE_VERSION:-0.8.2~ghost7}"
dpkg --validate-version "$version"
if [[ -n ${CC_EXPECT_CAMERA_PREFIX:-} ]]; then
  camera_version=$(pkg-config --modversion libcamera)
  [[ "$camera_version" == "$CC_EXPECT_CAMERA_PREFIX"* ]] || { echo "Unexpected libcamera $camera_version" >&2; exit 1; }
fi
[[ $(dpkg --print-architecture) == arm64 && $(uname -m) == aarch64 ]] || { echo 'Build in an ARM64 Linux environment, not an x86 host.' >&2; exit 1; }
for tool in dpkg-deb dpkg-shlibdeps readelf strip; do command -v "$tool" >/dev/null || { echo "Missing $tool (install dpkg-dev and binutils)" >&2; exit 1; }; done
./build.sh
binary="$PWD/build/cybercam-native"
readelf -h "$binary" | grep -q 'Machine:.*AArch64' || { echo 'Wrong executable architecture' >&2; exit 1; }
# Resolve dependency names and minimum symbol versions against installed device libraries.
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/debian"
cat > "$work/debian/control" <<CONTROL
Source: cybercam
Section: graphics
Priority: optional
Maintainer: Cybern0mads <358342606+cybern0mads@users.noreply.github.com>
Standards-Version: 4.7.0

Package: cybercam
Architecture: arm64
Description: CyberCam native camera
CONTROL
deps=$(cd "$work"; dpkg-shlibdeps -O -e"$binary" | sed -n 's/^shlibs:Depends=//p')
[[ -n "$deps" && "$deps" == *libcamera* ]] || { echo 'Missing resolved libcamera runtime dependency' >&2; exit 1; }
stage="$work/pkg"
install -Dm755 "$binary" "$stage/usr/lib/cybercam/bin/cybercam-native"
strip --strip-unneeded "$stage/usr/lib/cybercam/bin/cybercam-native"
install -Dm644 config/low-memory.yaml "$stage/usr/lib/cybercam/config/low-memory.yaml"
install -Dm755 packaging/cybercam "$stage/usr/bin/cybercam"
install -Dm644 packaging/cybercam.desktop "$stage/usr/share/APPLaunch/applications/cybercam.desktop"
install -Dm644 packaging/cybercam.png "$stage/usr/share/APPLaunch/share/images/cybercam.png"
install -Dm644 LICENSE "$stage/usr/share/doc/cybercam/copyright"
install -Dm644 README.md "$stage/usr/share/doc/cybercam/README.md"
mkdir -p "$stage/DEBIAN" dist
size=$(du -sk "$stage" | cut -f1)
cat > "$stage/DEBIAN/control" <<CONTROL
Package: cybercam
Version: $version
Section: graphics
Priority: optional
Architecture: arm64
Maintainer: Cybern0mads <358342606+cybern0mads@users.noreply.github.com>
Depends: $deps, ffmpeg
Recommends: pulseaudio-utils | alsa-utils
Installed-Size: $size
Homepage: https://github.com/cybern0mads/CyberCam
Description: CyberCam by Cybern0mads - native offline camera for Cardputer Zero
 Photos up to 8 MP, hardware H.264 video and timelapse, GIF animation,
 26 creative filters, native ALSA/AAC microphone audio, and local gallery.
 High resolutions depend on
 available camera memory. No background service or network required.
CONTROL
out="$PWD/dist/cybercam_${version}_arm64.deb"
dpkg-deb --root-owner-group --build "$stage" "$out"
dpkg-deb -I "$out"
dpkg-deb -c "$out"
(cd dist; sha256sum "$(basename "$out")" > "$(basename "$out").sha256")
printf '\nBuilt: %s\n' "$out"
