#!/bin/bash
# memory_test.sh ROM CARD_IMAGE OUT_DIR: does the menu have enough memory without an Expansion Pak?
# Needs a build with FLAGS=-DFEATURE_PERF_TRACE, a new folder for OUT_DIR, and a card for scripts/grid.txt, manual.txt and tour.txt.
# RUN="farm emu" uses another program than run.sh to start the emulator.
here=$(cd "$(dirname "$0")" && pwd)
rom=$1 card=$2 out=$3 failed=0

if [ -z "$out" ] || [ -e "$out" ]; then
    echo "memory_test.sh ROM CARD_IMAGE OUT_DIR, where OUT_DIR is a new folder"
    exit 2
fi

# free_memory LOG: the least that was free in one piece, and in all, in KB. `largest` is what one malloc gets. When malloc makes the heap
# larger, it doesn't count the free end it already has (`top`), so `largest` can jump by 16 KB with the same memory in use.
free_memory() {
    grep -a "HEAP t=" "$1" | tr -d '\r' | awk '{
        for (i = 1; i <= NF; i++) if (split($i, part, "=") == 2) value[part[1]] = part[2] + 0
        end = value["top"] + value["total"] - value["arena"]
        piece = value["largest"] > end ? value["largest"] : end
        all = value["total"] - value["used"]
        if (NR == 1 || piece < least_piece) least_piece = piece
        if (NR == 1 || all < least) least = all
    } END { printf "%d KB free in one piece, %d KB in all", least_piece / 1024, least / 1024 }'
}

# check NAME SCRIPT PROOF COUNT [NAME=VALUE...]: PROOF has to be there in at least COUNT different lines
check() {
    local name=$1 script=$2 proof=$3 count=$4 log="$out/$1/stdout.txt"; shift 4
    ${RUN:-"$here/run.sh"} "$rom" "$card" "$here/scripts/$script" "$out/$name" RIG_4MB=1 "$@" > "$out/$name.log" 2>&1
    local total found faults
    total=$(grep -aom1 " total=[0-9]*" "$log" 2>/dev/null | cut -d= -f2)
    if [ -z "$total" ] || [ "$total" -gt 4194304 ]; then
        echo "FAILED $name: no run with 4 MB, see $out/$name.log"
        failed=1
        return
    fi
    found=$(grep -aoE "$proof" "$log" | sort -u | wc -l)
    faults=$(grep -acE "NO MEMORY|PAK change [0-9] gave [1-9]|ERROR " "$log")
    if [ "$found" -lt "$count" ] || [ "$faults" -gt 0 ]; then
        echo "FAILED $name: $found of $count found, $faults times without memory"
        failed=1
    else
        echo "ok $name: at least $(free_memory "$log")"
    fi
}

mkdir -p "$out/pak"
python3 "$here/make_pak.py" "$out/pak/a.pak" "MARIO KART 64:60" "HEXEN:20" "TUROK:7"
python3 "$here/make_pak.py" "$out/pak/b.pak" --banks 4 "QUAKE:150" "GAUNTLET:9"

check grid grid.txt "GRID cover of .*" 60
check manual manual.txt "MANUAL sheet [0-9]+" 5
check tour tour.txt "(MANUAL sheet [0-9]+|DISCOVER cover of .*)" 20
check pak pak.txt "PAK change [0-9] gave 0" 3 RIG_CONTROLLERS=2
exit $failed
