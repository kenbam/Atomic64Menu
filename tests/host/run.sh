#!/bin/sh
# Builds and runs the host tests with address and undefined behavior checks.
set -e
# No crash dumps from tests that fail
prlimit --core=1:1 --pid $$ 2>/dev/null || true
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

# Some tests run with the FatFs of libdragon. With another version than the one in the menu, they prove nothing.
fatfs=${FATFS_DIR:-libdragon/src/fatfs}
sum=$(for file in ff.c ff.h ffconf.h ffunicode.c diskio.h; do tr -d '\r' < "$fatfs/$file" || echo missing; done | sha256sum | cut -d' ' -f1)
if [ "$sum" != e5d917e98b6d90c70dd5e3c1b39e624388b52fb7f7b9838096d15454f843ac1b ]; then
    echo "$fatfs is not the FatFs of the libdragon commit that the menu uses. Run git submodule update, or set FATFS_DIR."
    echo "After a libdragon update, put the new checksum in tests/host/run.sh: $sum"
    exit 1
fi

# FatFs uses variables that it never sets, see tools/check_fatfs.sh. libdragon compiles it with this option.
fatfs_options="-ftrivial-auto-var-init=pattern"

for test in tests/host/test_*.c; do
    name=$(basename "$test" .c)
    gcc -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all \
        -iquote tests/host/mock -iquote src -iquote src/menu -I tests/host/mock -I src/libs -o "$out/$name" "$test" -lm
    "$out/$name"
    echo "ok $name"
done

# With the FatFs of libdragon instead of a mock.
ln -s "$(realpath "$fatfs")" "$out/fatfs"
gcc $fatfs_options -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote src -I tests/host/fat -I "$out" -o "$out/test_read_to_cart" tests/host/fat/test_read_to_cart.c \
    -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
"$out/test_read_to_cart"
echo "ok test_read_to_cart"

gcc $fatfs_options -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -Wno-pointer-to-int-cast -Wno-int-to-pointer-cast \
    -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote src -I tests/host/background -I "$out" -o "$out/test_background" tests/host/background/test_background.c \
    -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
"$out/test_background"
echo "ok test_background"

# The menu never formats a card, but the test does.
mkdir "$out/format"
cp -r "$out/fatfs/" "$out/format/fatfs"
sed -i 's/define FF_USE_MKFS.*/define FF_USE_MKFS 1/' "$out/format/fatfs/ffconf.h"
gcc $fatfs_options -std=gnu17 -g -O1 -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote src -I tests/host/fat -I "$out/format" -o "$out/test_save_history_cuts" tests/host/fat/test_save_history_cuts.c \
    -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
gcc $fatfs_options -std=gnu17 -g -O1 -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote src -I tests/host/fat -I "$out/format" -o "$out/test_new_folder" tests/host/fat/test_new_folder.c \
    -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
"$out/test_new_folder"
echo "ok test_new_folder"
# One process per card, because this test takes minutes.
jobs=""
for card in 0 1 2 3 4 5 6; do
    CARD=$card "$out/test_save_history_cuts" & jobs="$jobs $!"
done
for job in $jobs; do wait "$job"; done
echo "ok test_save_history_cuts"

gcc $fatfs_options -std=gnu17 -g -O1 -Wall -Wextra -Wno-unused-parameter -Wno-comment -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote src -I tests/host/state -I tests/host/fat -I "$out/format" -I src/libs -o "$out/test_players_cuts" tests/host/fat/test_players_cuts.c \
    -x c -w "$out/format/fatfs/ff.c" "$out/format/fatfs/ffunicode.c"
jobs=""
for card in 0 1 2 3; do
    CARD=$card "$out/test_players_cuts" & jobs="$jobs $!"
done
for job in $jobs; do wait "$job"; done
echo "ok test_players_cuts"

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
python3 tests/host/test_check_flashing.py
echo "ok test_check_flashing"
