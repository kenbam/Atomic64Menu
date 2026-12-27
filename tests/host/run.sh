#!/bin/sh
# Builds and runs the host tests with address and undefined behavior checks.
set -e
# No crash dumps from tests that fail
prlimit --core=1:1 --pid $$ 2>/dev/null || true
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for test in tests/host/test_*.c; do
    name=$(basename "$test" .c)
    gcc -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all \
        -iquote tests/host/mock -iquote src -iquote src/menu -I tests/host/mock -I src/libs -o "$out/$name" "$test" -lm
    "$out/$name"
    echo "ok $name"
done

# With the FatFs of libdragon instead of a mock.
fatfs=${FATFS_DIR:-libdragon/src/fatfs}
ln -s "$(realpath "$fatfs")" "$out/fatfs"
gcc -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote src -I tests/host/fat -I "$out" -o "$out/test_read_to_cart" tests/host/fat/test_read_to_cart.c \
    -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
"$out/test_read_to_cart"
echo "ok test_read_to_cart"

gcc -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote src -I tests/host/background -I "$out" -I tests/host/mock -o "$out/test_background" tests/host/background/test_background.c \
    -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
"$out/test_background"
echo "ok test_background"

# The menu never formats a card, but the test does.
mkdir "$out/format"
cp -r "$out/fatfs/" "$out/format/fatfs"
sed -i 's/define FF_USE_MKFS.*/define FF_USE_MKFS 1/' "$out/format/fatfs/ffconf.h"
gcc -std=gnu17 -g -O1 -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote src -I tests/host/fat -I "$out/format" -o "$out/test_save_history_cuts" tests/host/fat/test_save_history_cuts.c \
    -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
# First with small states, to try every sector
for size in 0x10000 0x800000; do
    gcc -std=gnu17 -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=all \
        -DSTATE_MEMORY_SIZE=$size -iquote src -I tests/host/fat -I "$out/format" -o "$out/test_state_file" tests/host/fat/test_state_file.c \
        -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
    "$out/test_state_file"
done
echo "ok test_state_file"
# One process per card, because this test takes minutes.
jobs=""
for card in 0 1 2 3 4 5 6; do
    CARD=$card "$out/test_save_history_cuts" & jobs="$jobs $!"
done
for job in $jobs; do wait "$job"; done
echo "ok test_save_history_cuts"

python3 tests/host/test_projects_used.py
echo "ok test_projects_used"
python3 tests/host/test_make_library_index.py
echo "ok test_make_library_index"
python3 tests/host/test_text_pack.py
echo "ok test_text_pack"
python3 tests/host/test_cheat_lines.py
echo "ok test_cheat_lines"
python3 tests/host/test_make_cheat_files.py
echo "ok test_make_cheat_files"
python3 tests/host/test_setup_card.py
echo "ok test_setup_card"
python3 tests/host/test_make_box_pack.py
echo "ok test_make_box_pack"
python3 tests/host/test_correct_names.py
echo "ok test_correct_names"
python3 tests/host/test_make_manuals.py
echo "ok test_make_manuals"
python3 tests/host/test_choose_cheats.py
echo "ok test_choose_cheats"
