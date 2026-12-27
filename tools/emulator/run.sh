#!/bin/bash
# run.sh ROM CARD_IMAGE SCRIPT OUT_DIR [NAME=VALUE...]: runs a menu ROM and prints one line per segment.
# The card image is never changed. Writes stay in memory.
# RIG_CHECK=rdp or canvas: fails if the build has no such check, or if it found something.
set -e
here=$(cd "$(dirname "$0")" && pwd)
rig=${RIG_HOME:-$HOME/n64}
rom=$1; export CARD_IMG=$2; script=$3; out=$4; shift 4
mkdir -p "$out" "$rig/shcache"
cp "$script" "$out/script.txt"
cp "$rom" "$out/menu.n64"
export RIG_SCRIPT=$out/script.txt RIG_OUT=$out MESA_SHADER_CACHE_DIR=$rig/shcache LP_NUM_THREADS=${RIG_RENDER_THREADS:-8}
export SDL_AUDIO_DRIVER=dummy SDL_VIDEO_DRIVER=x11
VK_ICD_FILENAMES=${RIG_VULKAN:-$(ls /usr/share/vulkan/icd.d/lvp_icd*.json | head -1)}; export VK_ICD_FILENAMES
for setting in "$@"; do export "${setting?}"; done
unset WAYLAND_DISPLAY PULSE_SERVER
status=0
timeout "${RIG_TIMEOUT:-1800}" "$here/jail.sh" xvfb-run -a -s "-screen 0 800x600x24" \
    "$rig/${RIG_EMULATOR:-gopher64}/target/release/gopher64" "$out/menu.n64" ${RIG_4MB:+--disable-expansion-pak true} > "$out/stdout.txt" 2>&1 || status=$?
grep -aE "^SEG|panick|ssertion|xception" "$out/stdout.txt" | cut -c1-210 || true
if [ -z "$RIG_NO_PNG" ] && ls "$out"/*.ppm > /dev/null 2>&1; then python3 "$here/ppm_to_png.py" "$out"/*.ppm; fi
[ -n "$RIG_CHECK" ] || exit $status
case $RIG_CHECK in
    rdp) proof="RDP_CHECK is on"; fault="RDPQ_VALIDATION" ;;
    canvas) proof="CANVAS frame"; fault="CANVAS wrong" ;;
    *) echo "RIG_CHECK is rdp or canvas"; exit 2 ;;
esac
if ! grep -aq "$proof" "$out/events.log"; then
    echo "NOT CHECKED: no \"$proof\" in the log, so this build has no such check"
    exit 3
fi
faults=$(grep -ac "$fault" "$out/events.log" || true)
echo "$RIG_CHECK check: $faults faults"
[ "$faults" -eq 0 ] || exit 4
exit $status
