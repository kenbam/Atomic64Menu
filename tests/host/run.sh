#!/bin/sh
# Builds and runs the host tests with address and undefined behavior checks.
set -e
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
    -iquote src -I tests/host/background -I "$out" -o "$out/test_background" tests/host/background/test_background.c \
    -x c -w "$fatfs/ff.c" "$fatfs/ffunicode.c"
"$out/test_background"
echo "ok test_background"

python3 tests/host/test_make_library_index.py
echo "ok test_make_library_index"
