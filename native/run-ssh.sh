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
mirror_active=0; systemctl is-active --quiet displaymod.service && mirror_active=1
sudo -v
keepalive=''
restore(){
    rc=$?; trap - EXIT INT TERM
    if [[ -n $keepalive ]]; then kill "$keepalive" 2>/dev/null || true; wait "$keepalive" 2>/dev/null || true; fi
    printf '%s\n' "$previous" | sudo -n tee "$bl/brightness" >/dev/null || { echo 'Restore brightness manually if needed' >&2; rc=1; }
    if ((was_active)); then { systemctl --user start APPLaunch.service && systemctl --user is-active --quiet APPLaunch.service; } || { echo 'Restore APPLaunch manually' >&2; rc=1; }; fi
    if ((mirror_active)); then { sudo -n systemctl start displaymod.service && systemctl is-active --quiet displaymod.service; } || { echo 'Restore DisplayMOD with sudo systemctl start displaymod.service' >&2; rc=1; }; fi
    echo 'Display service restoration checked (previously active services only)' >&2
    exit "$rc"
}
trap restore EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
# Maintain sudo authorization during a long benchmark. Close lock fd in helper.
( exec 9>&-; sleeper=''; trap '[[ -z $sleeper ]] || kill "$sleeper" 2>/dev/null || true; exit 0' TERM; while true; do sleep 45 & sleeper=$!; wait "$sleeper" || exit; sleeper=''; sudo -n -v || exit; done ) </dev/null >/dev/null 2>&1 & keepalive=$!
if ((mirror_active)); then sudo -n systemctl stop displaymod.service; fi
if ((was_active)); then systemctl --user stop APPLaunch.service; fi
for ((i=0;i<40;i++)); do
    if ! sudo -n fuser /dev/fb0 >/dev/null 2>&1; then break; fi
    sleep 0.25
done
if sudo -n fuser /dev/fb0 >/dev/null 2>&1; then echo 'Framebuffer still in use; refusing to run' >&2; sudo -n fuser -v /dev/fb0 >&2 || true; exit 1; fi
printf '%s\n' "$maximum" | sudo -n tee "$bl/brightness" >/dev/null
if [[ ${1:-} == --benchmark-session ]]; then
    shift
    CC_BENCHMARK_SESSION=1 python3 ./benchmark-recordings.py "$@"
else
    ./build/cybercam-native "$@"
fi
