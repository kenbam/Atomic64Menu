#!/bin/bash
# Builds and runs the host tests for saved state. Needs gcc and src/libs/mini.c.
set -e
# No crash dumps from tests that fail
prlimit --core=1:1 --pid $$ 2>/dev/null || true
cd "$(dirname "$0")/../../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT

mini=src/libs/mini.c/src/mini.c
common="tests/host/state/host.c src/utils/safe_file.c src/utils/ini_file.c src/utils/config_names.c src/utils/date_text.c src/utils/text_scan.c"

run() {
    local name=$1; shift
    gcc -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -Wno-comment \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -iquote tests/host/state -iquote src -I tests/host/state -I src/libs \
        -o "$out/$name" "tests/host/state/$name.c" $common "$@" -x c -w $mini
    (cd "$out" && ./"$name")
    echo "ok $name"
}

run test_ini_file
run test_settings src/menu/settings.c src/menu/save_retry.c
# The simulated power cuts jump out of functions, which leaks.
ASAN_OPTIONS=detect_leaks=0 run test_playtime src/menu/playtime.c src/menu/playtime_months.c src/menu/playtime_waiting.c src/menu/save_retry.c src/menu/time_text.c \
    src/utils/file_printf.c -Wl,--wrap=fprintf,--wrap=malloc
run test_launch_record src/menu/launch_record.c
run test_bookkeeping src/menu/bookkeeping.c src/menu/save_retry.c src/menu/game_type.c src/menu/path.c
run test_disk_pairs src/menu/disk_pairs.c
run test_manual_pages src/menu/manual_pages.c
run test_emulator_save src/menu/emulator_save.c src/utils/blank_save.c
run test_save_history src/menu/save_history.c
run test_save_path src/menu/save_path.c src/menu/path.c
run test_pak_file_name src/menu/pak_file_name.c
run test_pak_image src/menu/pak_image.c
pak="tests/host/state/sim_pak.c src/menu/pak_image.c src/menu/pak_io.c src/menu/pak_backup.c src/menu/pak_banks.c src/menu/virtual_pak.c src/menu/path.c"
run test_pak_io $pak
run test_pak_backup $pak -Wl,--wrap=fopen,--wrap=fread,--wrap=fclose,--wrap=malloc,--wrap=calloc
ASAN_OPTIONS=detect_leaks=0 run test_virtual_pak $pak
cp tests/host/texts/metadata.txt "$out/"
run test_rom_info src/menu/rom_info.c src/menu/rom_byte_order.c src/menu/game_type.c src/menu/library_index.c src/menu/game_name.c src/menu/rom_metadata.c src/menu/game_texts.c src/menu/path.c src/boot/cic.c src/suspend/tested_games.c -Wl,--wrap=cic_detect
gcc -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -Wno-comment -fsanitize=address,undefined -fno-sanitize-recover=all \
    -iquote tests/host/state -iquote src -I tests/host/state -I src/libs \
    -o "$out/print_texts" tests/host/texts/print_texts.c $common src/menu/rom_metadata.c src/menu/game_texts.c src/menu/path.c -x c -w $mini
python3 tests/host/texts/test_text_order.py "$out/print_texts"
echo "ok test_text_order"
run test_boxart src/menu/rom_metadata.c src/menu/game_texts.c src/menu/path.c
run test_cheat_list src/menu/cheat_list.c
run test_cheat_order src/menu/cheat_list.c src/menu/cheat_order.c
run test_browser_history src/menu/browser_history.c src/menu/name_blocks.c
run test_read_ahead src/menu/read_ahead.c
run test_folder_list src/menu/folder_list.c src/menu/name_blocks.c -Wl,--wrap=malloc,--wrap=realloc,--wrap=directory_next
run test_name_blocks src/menu/name_blocks.c -Wl,--wrap=malloc
run test_browser_search src/menu/game_type.c src/menu/name_match.c src/menu/path.c src/menu/game_name.c src/menu/time_text.c
run test_discover -Wno-unused-variable src/menu/path.c src/menu/time_text.c
run test_time_text src/menu/time_text.c
# Finds the use of a local variable whose function has returned
ASAN_OPTIONS=detect_stack_use_after_return=1 run test_attract_text src/menu/time_text.c
run test_text_viewer -I tests/host/mock
run test_music_player
run test_remote_buttons -DFEATURE_PERF_TRACE
run test_screensaver -lm
run test_wav64_file src/menu/wav64_file.c
run test_song_file src/menu/song_file.c src/menu/wav64_file.c -Wl,--wrap=read,--wrap=open,--wrap=close
run test_manual_cache -I tests/host/mock src/menu/manual_file.c
run test_manual_viewer -I tests/host/mock src/menu/path.c -lm
run test_box_scans -I tests/host/mock src/menu/manual_file.c src/menu/box_scans.c src/menu/path.c
run test_close_view -I tests/host/mock -lm
run test_box_memory -I tests/host/mock -Wno-unused-variable -ffunction-sections -Wl,--gc-sections -lm
run test_game_model -I tests/host/mock -Wno-unused-variable -ffunction-sections -Wl,--gc-sections -lm
run test_game_viewer -I tests/host/mock -Wno-unused-variable -Wno-unused-value -lm
run test_background_memory src/menu/damage.c -lm
run test_manuals -I tests/host/mock src/menu/manual_file.c src/menu/manuals.c src/menu/path.c
run test_load_emulator src/menu/path.c src/menu/game_type.c src/menu/genesis_header.c
# cart_load.c has functions that only the console needs
run test_game_boy_saves -Wno-unused-function src/menu/genesis_header.c src/menu/emulator_choice.c src/menu/save_history.c src/menu/save_path.c src/menu/emulator_save.c src/utils/blank_save.c src/menu/path.c
run test_snes_header src/menu/snes_header.c
run test_genesis_header src/menu/genesis_header.c src/menu/game_type.c
run test_label_lines
