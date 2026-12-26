#!/bin/sh
# check_fatfs.sh AR READELF LIBRARY: fails unless FatFs in libdragon was compiled with the option that sets every variable.
# f_mkdir uses some that it never sets. With other values than those of the option, a folder that can't be made on exFAT
# frees the clusters of other files, and the next write goes over them. tests/host/fat/test_new_folder.c shows it.
object=$(mktemp)
trap 'rm -f "$object"' EXIT
"$1" p "$3" ff.o > "$object"
"$2" --debug-dump=info --dwarf-depth=1 "$object" | grep -q "DW_AT_producer.*-ftrivial-auto-var-init=pattern" || {
    echo "FatFs in '$3' was not compiled with -ftrivial-auto-var-init=pattern, or has no debug information that says so."
    echo "Without this option, the menu could overwrite files on exFAT cards. Build libdragon again with the options of its n64.mk."
    exit 1
}
