#!/bin/bash
# memory_test.sh ROM CARD_IMAGE OUT_DIR: does the menu have enough memory, without an Expansion Pak and with one?
# Needs a build with FLAGS=-DFEATURE_PERF_TRACE, a new folder for OUT_DIR, and a card for scripts/grid.txt, manual.txt and tour.txt,
# with a list of games and menu/music/menu.mp3. The test uses a copy with the longest list that loads. Needs mtools.
# RUN="farm emu" uses another program than run.sh to start the emulator.
here=$(cd "$(dirname "$0")" && pwd)
rom=$1 card=$2 out=$3 failed=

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

# check NAME SCRIPT NAME=VALUE PROOF COUNT [PROOF COUNT...]: runs scripts/SCRIPT with $size MB. Each PROOF has to be there in at least COUNT
# different lines. NAME=VALUE can be empty.
check() {
    local name=$1-${size}mb script=$2 setting=$3 log="$out/$1-${size}mb/stdout.txt" code=0 total found problem fault less; shift 3
    [ "$size" -eq 8 ] || less=RIG_4MB=1
    ${RUN:-"$here/run.sh"} "$rom" "$card" "$here/scripts/$script" "$out/$name" $less ${setting:+"$setting"} > "$out/$name.log" 2>&1 || code=$?
    total=$(grep -aom1 " total=[0-9]*" "$log" 2>/dev/null | cut -d= -f2)
    if [ -z "$total" ] || [ $((total > 4194304 ? 8 : 4)) -ne "$size" ]; then
        problem=", no run with $size MB"
    else
        [ "$code" -eq 0 ] || problem=", the run ended with exit $code"
        while [ $# -gt 1 ]; do
            found=$(grep -aoE "$1" "$log" | sort -u | wc -l)
            [ "$found" -ge "$2" ] || problem="$problem, $found of $2 with \"$1\""
            shift 2
        done
        fault=$(grep -am1 -oE "NO MEMORY.*|PAK change [0-9] with [0-9]+ banks gave [1-9]|ERROR .*" "$log" | tr -d '\r')
        [ -z "$fault" ] || problem="$problem, the log has \"$fault\""
    fi
    if [ -n "$problem" ]; then
        echo "FAILED $name: ${problem#, }, see $out/$name.log"
        failed="$failed $name"
    else
        echo "ok $name: at least $(free_memory "$log")"
    fi
}

mkdir -p "$out/pak-4mb" "$out/pak-8mb"
export MTOOLS_SKIP_CHECK=1
if ! mdir -b -i "$card" ::/menu/music/menu.mp3 > /dev/null 2>&1 || ! mcopy -n -i "$card" ::/menu/library.idx "$out/library.idx"; then
    echo "The card needs menu/music/menu.mp3 and menu/library.idx"
    exit 2
fi
cp --sparse=always "$card" "$out/card.img"
chmod u+w "$out/card.img"
card="$out/card.img"
# What FEATURE_PERF_TRACE takes, from the `end` of both menu.elf. The list is shorter by that, so there is as much memory as in a release.
test_build=34
python3 "$here/make_long_list.py" "$out/library.idx" "$out/long.idx" $test_build && mcopy -o -i "$card" "$out/long.idx" ::/menu/library.idx || exit 2

for size in 4 8; do
    python3 "$here/make_pak.py" "$out/pak-${size}mb/a.pak" --seed 1 "MARIO KART 64:60" "HEXEN:20" "TUROK:7"
    python3 "$here/make_pak.py" "$out/pak-${size}mb/b.pak" --seed 2 --banks 4 "QUAKE:150" "GAUNTLET:9"
    check grid grid.txt "" "GRID cover of .*" 60
    check manual manual.txt "" "MANUAL sheet [0-9]+" 5
    check tour tour.txt "" "DISCOVER cover of .*" 16 "MANUAL sheet [0-9]+" 4
    check pak pak.txt RIG_CONTROLLERS=2 "PAK change [0-9] with 1 banks gave 0" 3 "PAK change [0-9] with 4 banks gave 0" 2
done
rm "$card"
if [ -n "$failed" ]; then
    echo "MEMORY TEST FAILED:$failed"
    exit 1
fi
echo "MEMORY TEST PASSED, all 4 parts with 4 and 8 MB"
