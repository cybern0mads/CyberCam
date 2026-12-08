#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
command -v docker >/dev/null || { echo 'Docker is required. Use the GitHub Actions workflow instead if unavailable.' >&2; exit 1; }
# Mount a disposable copy, never the active source/build tree.
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/native" "$work/artifacts"
tar -C native --exclude='./build' --exclude='./dist' --exclude='./.git' -cf - . | tar -C "$work/native" -xf -
docker build --platform linux/arm64 -f ci/Dockerfile.stock -t cybercam-stock-lc08:local .
docker run --rm --platform linux/arm64 --user "$(id -u):$(id -g)" -e HOME=/tmp -v "$work/native:/work/native" -v "$work/artifacts:/artifacts" cybercam-stock-lc08:local bash -euc '
  export CC_PACKAGE_VERSION=0.8.2~stock1+lc08 CC_EXPECT_CAMERA_PREFIX=0.8.
  ./package-deb.sh
  pkg="dist/cybercam_${CC_PACKAGE_VERSION}_arm64.deb"
  dpkg-deb -f "$pkg" Depends | grep -F libcamera0.8
  readelf -d build/cybercam-native | grep -F libcamera.so.0.8
  build/cybercam-native --help
  cp "$pkg" "$pkg.sha256" /artifacts/
  dpkg-deb -f "$pkg" > /artifacts/package-control.txt
  pkg-config --modversion libcamera > /artifacts/libcamera-version.txt
  dpkg-query -W > /artifacts/build-packages.txt
  cp build/Testing/Temporary/LastTest.log /artifacts/ctest.log
  chmod -R a+rX /artifacts
'
mkdir -p stock-artifacts
cp "$work/artifacts/"* stock-artifacts/
(cd stock-artifacts; sha256sum -c *.sha256)
echo 'Candidate only: hardware QA is still required. No package installed or published.'
