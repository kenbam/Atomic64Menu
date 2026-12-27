#!/bin/bash
# rdp_test.sh ROM ELF CARD_IMAGE OUT_DIR: does the menu send the RDP anything that can hang a console?
# Needs a build with FLAGS="-DFEATURE_PERF_TRACE -DTEST_NO_START", a new folder for OUT_DIR, and a card as for memory_test.sh.
# RUN="farm emu" uses another program than run.sh to start the emulator.
here=$(cd "$(dirname "$0")" && pwd)
rom=$1 elf=$2 card=$3 out=$4 failed=0

if [ -z "$out" ] || [ -e "$out" ]; then
    echo "rdp_test.sh ROM ELF CARD_IMAGE OUT_DIR, where OUT_DIR is a new folder"
    exit 2
fi
mkdir -p "$out"
settings=$("$here/rdp_vars.sh" "$elf") || exit 2

# At normal speed and with an RDP that is still busy when the next commands come
for slow in 1 8; do
    for script in tour grid manual; do
        name=$script-$slow
        # shellcheck disable=SC2086
        ${RUN:-"$here/run.sh"} "$rom" "$card" "$here/scripts/$script.txt" "$out/$name" $settings RIG_RDP_SLOW=$slow > "$out/$name.log" 2>&1
        if ! grep -aq "RDPCHECK on: " "$out/$name/events.log"; then
            echo "FAILED $name: not checked, see $out/$name.log"
            failed=1
        elif result=$(RIG_RDP=1 python3 "$here/check_log.py" "$out/$name"); then
            echo "ok $name: $(grep -a "RDPCHECK on: " "$out/$name/events.log" | tail -1 | cut -d' ' -f3-6)"
        else
            echo "FAILED $name: $result"
            failed=1
        fi
    done
done
exit $failed
