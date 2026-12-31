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

# The files in src that the cuts need. run_needs checks them.
needs="src/menu/path.[ch] src/menu/save_history.[ch] src/menu/own_background.[ch] src/menu/emulator_save.[ch] src/menu/sound.h"
needs="$needs src/utils/fs.[ch] src/utils/safe_file.[ch] src/utils/blank_save.[ch] src/utils/date_text.[ch] src/utils/text_scan.[ch] src/utils/hash.h src/utils/utils.h src/flashcart/sector_cache.h"
if [ "$1" = --list ]; then
    printf '%s\n' mock pak_detect paks fatfs states tools
    printf "%s tests/host/run.sh tests/host/fat $needs\n" "${cuts[@]}"
    exit
fi
[ $# -gt 0 ] || set -- mock pak_detect paks fatfs states "${cuts[@]}" tools
for part in "$@"; do
    [[ " mock pak_detect paks fatfs states tools ${cuts[*]} " = *" $part "* ]] || { echo "There is no part $part" >&2; exit 2; }
done

out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# Some tests run with the FatFs of RDK. With another version than the one in the menu, they prove nothing.
fatfs=${FATFS_DIR:-libdragon/src/fatfs}
sum=$(for file in ff.c ff.h ffconf.h ffunicode.c diskio.h; do tr -d '\r' < "$fatfs/$file" || echo missing; done | sha256sum | cut -d' ' -f1)
if [ "$sum" != e5d917e98b6d90c70dd5e3c1b39e624388b52fb7f7b9838096d15454f843ac1b ]; then
    echo "$fatfs is not the FatFs of the RDK commit that the menu uses. Run git submodule update, or set FATFS_DIR."
    echo "After an RDK update, put the new checksum in tests/host/run.sh: $sum"
    exit 1
fi
fatfs=$(realpath "$fatfs")

checks="-std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all"
# FatFs uses variables that it never sets, see tools/check_fatfs.sh. RDK compiles it with this option.
fatfs_checks="$checks -ftrivial-auto-var-init=pattern"

# Fails if a file is missing in the list, because then the cuts can't be built on another machine.
run_needs() {
    local files missing patterns
    read -ra patterns <<< "$needs"
    files=$(gcc -MM -iquote src -I tests/host/fat -I "$out" tests/host/fat/test_save_history_cuts.c)
    missing=$(tr -s ' \\' '\n' <<< "$files" | grep '^src/' \
        | xargs realpath --relative-to=. | sort -u \
        | while read -r file; do
            for pattern in "${patterns[@]}"; do [[ $file != $pattern ]] || continue 2; done
            echo "$file"
        done)
    [ -z "$missing" ] || { echo "Add to needs in tests/host/run.sh:" $missing; exit 1; }
}

# Fails if something goes past the functions in src/utils/fs.h.
check_calls() {
    local calls
    calls=$(grep -rnE '(^|[^A-Za-z0-9_.>])(dir_find(first|next)|dir_walk|stat|remove|unlink|rename|f_(opendir|readdir|closedir|findfirst|findnext)) ?\(' \
        src --include='*.[ch]' --exclude-dir=libs | grep -vE '^src/utils/(fs\.[ch]|fat_errors\.c):|^[^:]*:[0-9]+: *(\*|//|/\*)' || true)
    [ -z "$calls" ] || { echo "Use the functions in src/utils/fs.h, see Damaged folders in .claude/agents/review-stability.md:"; echo "$calls"; exit 1; }
    # One use of these adds 12 KB and 8 KB of the C library.
    calls=$(grep -rnE '\<(sscanf|strftime)\(' src --include='*.[ch]' --exclude-dir=libs || true)
    [ -z "$calls" ] || { echo "Use text_scan and date_text from src/utils:"; echo "$calls"; exit 1; }
}

# Fails if something new writes to cartridge memory. A suspended game may wait there, see src/flashcart/cart_memory.h.
check_cart_writes() {
    local files
    files=$(grep -rlE '(^|[^A-Za-z0-9_])(io_write|dma_write[a-z_]*|dma_start[a-z_]*|disk_read|cart_card_rd_cart) ?\(' src --include='*.[ch]' \
        --exclude-dir=libs --exclude-dir=resident --exclude-dir=auto --exclude-dir=boot \
        | grep -vxF "$(grep -v '^#' tests/host/cart_writes.txt)" || true)
    [ -z "$files" ] || { echo "Write to cartridge memory with pi_dma_write_data() or fatfs_read_to_cart(). For another way ask"
        echo "cart_memory_may_write() first, and add the file to tests/host/cart_writes.txt:"; echo "$files"; exit 1; }
}

run_mock() {
    local test name extra
    check_calls
    check_cart_writes
    for test in tests/host/test_*.c; do
        name=$(basename "$test" .c)
        extra=()
        [ "$name" != test_game_check ] || extra=(-x c -w "$fatfs/ffunicode.c")
        # canvas.c needs far more of RDK than this test uses.
        [ "$name" != test_canvas_text ] || extra=(-w -O1 -ffunction-sections -Wl,--gc-sections)
        gcc $checks -iquote tests/host/mock -iquote src -iquote src/menu -I tests/host/mock -I src/libs -o "$out/$name" "$test" "${extra[@]}" -lm
        "$out/$name"
        echo "ok $name"
    done
}

# How RDK finds out what is in a controller, with our patch.
run_pak_detect() {
    local source=${fatfs%/src/fatfs}
    mkdir "$out/pak_detect"
    tr -d '\r' < "$source/src/joybus/joypad_accessory.c" > "$out/pak_detect/library.c"
    patch -s -F0 -o "$out/pak_detect/joypad_accessory.c" "$out/pak_detect/library.c" src/libdragon/joypad_accessory.patch
    gcc $checks -Wno-int-to-pointer-cast -Wno-pointer-to-int-cast -Wno-implicit-fallthrough \
        -I tests/host/pak_detect -I src -I "$source/src/joybus" -I "$source/src" -I "$source/include" -o "$out/test_pak_detect" \
        tests/host/pak_detect/test_pak_detect.c "$out/pak_detect/joypad_accessory.c" "$source/src/joybus/joybus_accessory.c"
    "$out/test_pak_detect"
    echo "ok test_pak_detect"
}

# What the menu does with a pak, interrupted at the commands to it. With ALL_STEPS=1 at every one, which takes much longer.
run_paks() {
    local state=tests/host/state shares=240
    gcc $checks -O1 -Wno-comment -iquote $state -iquote src -I $state -I src/libs -o "$out/test_pak_steps" $state/test_pak_steps.c \
        $state/host.c $state/sim_pak.c src/utils/{safe_file,ini_file,config_names,date_text,text_scan}.c \
        src/menu/{pak_image,pak_io,pak_backup,pak_banks,virtual_pak,path}.c -x c -w src/libs/mini.c/src/mini.c
    seq 0 $((shares - 1)) | xargs -P "$(nproc)" -I{} bash -c 'mkdir "$1/steps{}" && cd "$1/steps{}" && ../test_pak_steps {}/$2 && rm -r "$1/steps{}"' _ "$out" $shares > "$out/steps"
    awk '{ parts += $1; runs += $5 } END { print parts " parts, interrupted " runs " times" }' "$out/steps"
    echo "ok test_pak_steps"
}

# With the FatFs of RDK instead of a mock.
run_fatfs() {
    ln -s "$fatfs" "$out/fatfs"
    run_needs
    gcc $fatfs_checks -iquote src -I tests/host/fat -I "$out" -o "$out/test_read_to_cart" tests/host/fat/test_read_to_cart.c \
        -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
    "$out/test_read_to_cart"
    echo "ok test_read_to_cart"
    gcc $fatfs_checks -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
        -iquote src -I tests/host/background -I "$out" -I tests/host/mock -o "$out/test_background" tests/host/background/test_background.c \
        -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
    "$out/test_background"
    echo "ok test_background"
    compile_with_format test_write_from_cart
    "$out/test_write_from_cart"
    echo "ok test_write_from_cart"
    compile_with_format test_new_folder
    "$out/test_new_folder"
    echo "ok test_new_folder"
    compile_with_format test_blank_save
    "$out/test_blank_save"
    echo "ok test_blank_save"
    compile_with_format test_damaged_folder src/utils/fat_errors.c \
        "-Wl$(printf -- ',--wrap=f_%s' open close read write lseek stat unlink mkdir rename utime)"
    ASAN_OPTIONS=detect_leaks=0 "$out/test_damaged_folder"
    echo "ok test_damaged_folder"
    compile_with_format test_start_reads "-Wl,--wrap=disk_read,--wrap=disk_write,--wrap=disk_ioctl,--wrap=disk_initialize" \
        -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast -Wno-int-conversion -Wno-unused-function
    ASAN_OPTIONS=detect_leaks=0 "$out/test_start_reads"
    echo "ok test_start_reads"
    compile_with_format test_card_space
    "$out/test_card_space"
    echo "ok test_card_space"
    compile_with_format test_async_file -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast
    "$out/test_async_file"
    echo "ok test_async_file"
    compile_with_format make_list -D_GNU_SOURCE -Wno-unused-function -iquote src/menu
    python3 tests/host/fat/test_make_list.py "$out/make_list"
    echo "ok test_make_list"
    gcc $fatfs_checks -Wno-unused-function -O1 -D_GNU_SOURCE -Ddisk_read=__wrap_disk_read -Ddisk_write=__wrap_disk_write \
        -Ddisk_ioctl=__wrap_disk_ioctl -Ddisk_initialize=__wrap_disk_initialize -iquote src -iquote src/menu \
        -I tests/host/state -I tests/host/fat -I "$out/format" -I tests/host/mock -I src/libs -o "$out/test_card_tasks" tests/host/fat/test_card_tasks.c \
        -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
    "$out/test_card_tasks"
    echo "ok test_card_tasks"
    gcc $fatfs_checks -Wno-comment -O1 -iquote src -I tests/host/state -I tests/host/fat -I "$out/format" -I src/libs \
        -o "$out/test_players_cuts" tests/host/fat/test_players_cuts.c -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
    printf 'CARD=%s\n' 0 1 2 3 | xargs -P "$(nproc)" -I{} env -S "{} $out/test_players_cuts"
    echo "ok test_players_cuts"
}

# compile_with_format TEST [OPTION...]: the menu never formats a card, but some tests do.
compile_with_format() {
    if [ ! -d "$out/format" ]; then
        mkdir "$out/format"
        cp -r "$fatfs" "$out/format/fatfs"
        sed -i 's/define FF_USE_MKFS.*/define FF_USE_MKFS 1/' "$out/format/fatfs/ffconf.h"
    fi
    gcc $fatfs_checks -O1 "${@:2}" -iquote src -I tests/host/fat -I "$out/format" -I tests/host/mock -o "$out/$1" "tests/host/fat/$1.c" \
        -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
}

# Suspended games, first with small states to try every sector
run_states() {
    local size
    for size in 0x10000 0x800000; do
        compile_with_format test_state_file -DSTATE_MEMORY_SIZE=$size -Wno-unused-function
        "$out/test_state_file"
    done
    echo "ok test_state_file"
    compile_with_format test_place_of_player -DSTATE_MEMORY_SIZE=0x10000 -I src/libs -Wno-unused-function
    "$out/test_place_of_player"
    echo "ok test_place_of_player"
    compile_with_format test_emulator_place -Wno-unused-function
    "$out/test_emulator_place"
    echo "ok test_emulator_place"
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
    compile_with_format test_save_history_cuts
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
