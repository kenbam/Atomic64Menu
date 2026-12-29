#!/bin/bash
# build.sh SOURCES OUT: builds the emulators from the folders get.py made. Run it in tools/emulator/jail.sh.
# N64_INST is the toolchain with the RDK of the menu. The path of SOURCES does not change the result.
# OUT also gets built-from.txt. make_zip.py refuses emulators that were built from something else than its sources.
set -eo pipefail
here=$(dirname "$(realpath "$0")"); sources=$(realpath "$1"); mkdir -p "$2"; out=$(realpath "$2")
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
export N64_INST LC_ALL=C TZ=UTC SOURCE_DATE_EPOCH=0
unset MAKEFLAGS CFLAGS CXXFLAGS

# Names of files that end up in the program must not depend on where the toolchain is
map="-ffile-prefix-map=$N64_INST=/n64 -ffile-prefix-map=$work=/src"
compilers=("N64_CC=$N64_INST/bin/mips64-elf-gcc $map" "N64_CXX=$N64_INST/bin/mips64-elf-g++ $map")
step() { echo "$1"; cp -r "$sources/$1" "$work/$1"; cd "$work/$1"; }
quiet() { "$@" > "$out/build.log" 2>&1 || { tail -30 "$out/build.log"; exit 1; }; }

# The same RDK as in the sources
(cd "$sources/rdk/include" && find . -type f) | while read -r file; do
    cmp "$sources/rdk/include/$file" "$N64_INST/mips64-elf/include/$file"
done
cmp "$sources/rdk/n64.ld" "$N64_INST/mips64-elf/lib/n64.ld"

checksum() { sha256sum | cut -d' ' -f1; }
# Without the files that make_zip.py leaves out, so that the source zip gives the same checksums
folder_checksum() {
    (cd "$1" && find . -type f ! -iname '*.exe' ! -iname '*.dll' ! -iname '*.nes' ! -iname '*n64_bootcode.bin' -print0 \
        | sort -z | xargs -0 sha256sum -b) | checksum
}
rm -f "$out"/*.z64 "$out"/*.rom "$out/built-from.txt"
{
    for commit in "$sources"/*.commit; do
        name=$(basename "$commit" .commit)
        echo "source $name $(tr -d '\r\n' < "$commit") $(folder_checksum "$sources/$name")"
    done
    cd "$here"
    for file in build.sh patches/*.patch; do echo "script $file $(tr -d '\r' < "$file" | checksum)"; done
} > "$work/built-from.txt"

step neon64v2
rm -rf tools/bass-src && cp -r "$sources/bass" tools/bass-src
quiet make -C tools/bass-src/bass
cp tools/bass-src/bass/bass tools/bass
# The boot code of upstream is Nintendo's. This one is free, and wants no checksum in the header.
tail -c +65 "$sources/rdk/boot/bin/ipl3_compat.z64" > src/lib/N64_BOOTCODE.BIN
# Without the two demos that upstream shows if there is no game. They have no author and no license.
# The menu knows by this name that games save by themselves.
sed -i 's/"Neon64 2.0-WIP"/"Neon64 2.0 autosave"/' src/loader.asm
grep -q '"Neon64 2.0 autosave"' src/loader.asm
quiet make loader ERR_EMBED= CHKSUM64=:
cp neon64bu.rom "$out/"

step sodium64
quiet make
cp sodium64.z64 "$out/"

step smsplus64
quiet make RELEASE=1 NODFS=1 "${compilers[@]}" COMMIT="$(cut -c1-7 "$sources/smsplus64.commit")"
cp smsPlus64.z64 "$out/"

step atomic64genesis
quiet make "${compilers[@]}"
cp n64/atomic64genesis.z64 "$out/"

step atomic64gameboy
quiet make APP=player PICTURE=1 "${compilers[@]}"
cp player.z64 "$out/atomic-gb.z64"

step Press-F-Ultra
rm -rf src/libpressf src/FastLZ
cp -r "$sources/libpressf" "$sources/FastLZ" src/
patch -sp1 < "$here/patches/Press-F-Ultra.patch"
quiet make "${compilers[@]}" GIT_VERSION="$(cut -c1-8 "$sources/Press-F-Ultra.commit")"
cp Press-F.z64 "$out/"

rm "$out/build.log"
cd "$out"
for file in *.rom *.z64; do echo "file $file $(checksum < "$file")"; done >> "$work/built-from.txt"
cp "$work/built-from.txt" .
cat built-from.txt
