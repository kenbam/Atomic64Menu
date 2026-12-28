#!/bin/bash
# run.sh ROM CARD_IMAGE SCRIPT OUT_DIR [NAME=VALUE...]: runs a menu ROM and prints one line per segment.
# The card image is never changed. Writes stay in memory.
# Fails with 3 and a line CRASH SCREEN if a shot, or the last picture before the end or a reset, shows a crash.
# Fails if the log is cut off or has drawing faults, or if a check in the build never ran.
# RIG_CHECK=rdp or canvas: also if the build has no such check.
# OUT_DIR/emulator.txt has the name and SHA-256 of the emulator, and each PNG too. compare_pictures.py reads them.
set -e
here=$(cd "$(dirname "$0")" && pwd)
rig=${RIG_HOME:-$HOME/n64}
rom=$1; export CARD_IMG=$2; script=$3; out=$4; shift 4
mkdir -p "$out" "$rig/shcache"
cp "$script" "$out/script.txt"
python3 "$here/crash_screen.py" --script "$out/script.txt"
cp "$rom" "$out/menu.n64"
emulator=${RIG_EMULATOR:-gopher64}; program=$rig/$emulator/target/release/gopher64
sum=$(sha256sum "$program"); echo "$emulator ${sum%% *}" > "$out/emulator.txt"
rm -f "$out/events.log" "$out"/crash-check-*
export RIG_SCRIPT=$out/script.txt RIG_OUT=$out MESA_SHADER_CACHE_DIR=$rig/shcache LP_NUM_THREADS=${RIG_RENDER_THREADS:-8}
export SDL_AUDIO_DRIVER=dummy SDL_VIDEO_DRIVER=x11
VK_ICD_FILENAMES=${RIG_VULKAN:-$(ls /usr/share/vulkan/icd.d/lvp_icd*.json | head -1)}; export VK_ICD_FILENAMES
for setting in "$@"; do export "${setting?}"; done
unset WAYLAND_DISPLAY PULSE_SERVER
status=0
timeout "${RIG_TIMEOUT:-1800}" "$here/jail.sh" xvfb-run -a -s "-screen 0 800x600x24" \
    "$program" "$out/menu.n64" ${RIG_4MB:+--disable-expansion-pak true} > "$out/stdout.txt" 2>&1 || status=$?
grep -aE "^SEG|panick|ssertion|xception" "$out/stdout.txt" | cut -c1-210 || true
crash=0
python3 "$here/crash_screen.py" --run "$out" || crash=$?
if [ -z "$RIG_NO_PNG" ] && ls "$out"/*.ppm > /dev/null 2>&1; then python3 "$here/ppm_to_png.py" "$out"/*.ppm; fi
[ $crash = 0 ] || exit $crash
[ $status = 0 ] || exit $status
python3 "$here/check_log.py" "$out" $RIG_CHECK
