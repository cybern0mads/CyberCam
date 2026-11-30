#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
[[ -x build/cybercam-native ]] || { echo 'Run ./build.sh first'; exit 1; }
command -v fuser >/dev/null
command -v flock >/dev/null
exec 9>"${XDG_RUNTIME_DIR:-/tmp}/cybercam-native-$(id -u).lock"
flock -n 9 || { echo 'Another standalone test is active'; exit 1; }
bl=/sys/class/backlight/backlight
[[ -r $bl/brightness && -r $bl/max_brightness ]] || { echo 'Backlight interface missing'; exit 1; }
previous=$(cat "$bl/brightness"); maximum=$(cat "$bl/max_brightness")
was_active=0; systemctl --user is-active --quiet APPLaunch.service && was_active=1
sudo -v
restore(){ rc=$?; trap - EXIT; if ((was_active)); then systemctl --user start APPLaunch.service || echo 'Restore APPLaunch manually' >&2; fi; printf '%s\n' "$previous" | sudo -n tee "$bl/brightness" >/dev/null || echo 'Restore brightness manually if needed' >&2; exit "$rc"; }
trap restore EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
if ((was_active)); then systemctl --user stop APPLaunch.service; fi
if sudo -n fuser /dev/fb0 >/dev/null 2>&1; then echo 'Framebuffer still in use; refusing to run'; exit 1; fi
printf '%s\n' "$maximum" | sudo -n tee "$bl/brightness" >/dev/null
./build/cybercam-native "$@"
