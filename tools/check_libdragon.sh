#!/bin/sh
# check_libdragon.sh SOURCE N64_INST COMMIT: fails unless SOURCE is libdragon at COMMIT and the installed headers are the same.
git="git -c safe.directory=*"
commit=${3:-$($git ls-tree HEAD libdragon | awk '{ print $3 }')}
[ -n "$commit" ] || { echo "Unknown commit of libdragon. Set LIBDRAGON_COMMIT to that of the submodule."; exit 1; }
[ -f "$1/src/rdpq/rdpq_font_internal.h" ] || { echo "No source of libdragon in '$1'. Check out the submodule, or set LIBDRAGON_DIR."; exit 1; }
source=$($git -C "$1" rev-parse HEAD)
[ "$source" = "$commit" ] || { echo "The source of libdragon in '$1' is at '$source', not at $commit."; exit 1; }
for header in "$1"/include/*.h; do
    name=${header##*/}
    cmp -s "$header" "$2/mips64-elf/include/$name" || cmp -s "$header" "$2/include/$name" ||
        { echo "The libdragon in '$2' is another version than the source: $name is different. Install it again."; exit 1; }
done
