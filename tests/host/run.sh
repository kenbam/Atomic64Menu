#!/bin/bash
# Builds and runs the host tests with address and undefined behavior checks.
# run.sh PART... runs only these parts. run.sh --list prints the parts, to run them on several machines,
# each with the files it needs unless it needs all of them.
set -e
# No crash dumps from tests that fail
prlimit --core=1:1 --pid $$ 2>/dev/null || true
cd "$(dirname "$0")/../.."

# test_save_history_cuts has 7 cards, and each is split into so many shares.
shares=(5 2 3 1 1 1 1)
cuts=()
for card in "${!shares[@]}"; do
    for ((share = 0; share < shares[card]; share++)); do cuts+=("cuts-$card-$share"); done
done

if [ "$1" = --list ]; then
    printf '%s\n' mock fatfs tools
    # What gcc -MM prints for it
    needs="src/menu/path.[ch] src/menu/save_history.[ch] src/menu/menu_paths.h src/menu/sound.h"
    needs="$needs src/utils/fs.[ch] src/utils/safe_file.[ch] src/utils/hash.h src/utils/utils.h"
    printf "%s tests/host/run.sh tests/host/fat $needs\n" "${cuts[@]}"
    exit
fi
[ $# -gt 0 ] || set -- mock fatfs "${cuts[@]}" tools
for part in "$@"; do
    [[ " mock fatfs tools ${cuts[*]} " = *" $part "* ]] || { echo "There is no part $part" >&2; exit 2; }
done

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
checks="-std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all"
fatfs=$(realpath "${FATFS_DIR:-libdragon/src/fatfs}")

run_mock() {
    local test name
    for test in tests/host/test_*.c; do
        name=$(basename "$test" .c)
        gcc $checks -iquote tests/host/mock -iquote src -iquote src/menu -I tests/host/mock -I src/libs -o "$out/$name" "$test" -lm
        "$out/$name"
        echo "ok $name"
    done
}

# With the FatFs of libdragon instead of a mock.
run_fatfs() {
    ln -s "$fatfs" "$out/fatfs"
    gcc $checks -iquote src -I tests/host/fat -I "$out" -o "$out/test_read_to_cart" tests/host/fat/test_read_to_cart.c \
        -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
    "$out/test_read_to_cart"
    echo "ok test_read_to_cart"
    gcc $checks -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
        -iquote src -I tests/host/background -I "$out" -o "$out/test_background" tests/host/background/test_background.c \
        -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
    "$out/test_background"
    echo "ok test_background"
}

run_tools() {
    local test
    for test in tests/host/test_*.py; do
        python3 "$test"
        echo "ok $(basename "$test" .py)"
    done
}

# run_cuts CARD-SHARE...: as many at once as there are processors.
run_cuts() {
    # The menu never formats a card, but the test does.
    mkdir "$out/format"
    cp -r "$fatfs" "$out/format/fatfs"
    sed -i 's/define FF_USE_MKFS.*/define FF_USE_MKFS 1/' "$out/format/fatfs/ffconf.h"
    gcc $checks -O1 -iquote src -I tests/host/fat -I "$out/format" -o "$out/test_save_history_cuts" tests/host/fat/test_save_history_cuts.c \
        -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
    local part
    for part in "$@"; do
        echo "CARD=${part%-*} SHARE=${part#*-}/${shares[${part%-*}]}"
    done | xargs -P "$(nproc)" -I{} env -S "{} $out/test_save_history_cuts"
    echo "ok test_save_history_cuts $*"
}

selected=()
for part in "$@"; do
    case $part in
        cuts-*) selected+=("${part#cuts-}") ;;
        *) "run_$part" ;;
    esac
done
[ ${#selected[@]} = 0 ] || run_cuts "${selected[@]}"
