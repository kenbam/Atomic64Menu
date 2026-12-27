#!/bin/bash
# build.sh SOURCES OUT: builds the emulators from the folders get.py made. Run it in tools/emulator/jail.sh.
# N64_INST is the toolchain with the libdragon of the menu. The path of SOURCES does not change the result.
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

step neon64v2
rm -rf tools/bass-src && cp -r "$sources/bass" tools/bass-src
quiet make -C tools/bass-src/bass
cp tools/bass-src/bass/bass tools/bass
# The boot code of upstream is Nintendo's. This one is free, and wants no checksum in the header.
tail -c +65 "$sources/libdragon/boot/bin/ipl3_compat.z64" > src/lib/N64_BOOTCODE.BIN
# Without the two demos that upstream shows if there is no game. They have no author and no license.
# The menu knows by this name that games save by themselves.
sed -i 's/"Neon64 2.0-WIP"/"Neon64 2.0 autosave"/' src/loader.asm
grep -q '"Neon64 2.0 autosave"' src/loader.asm
quiet make loader ERR_EMBED= CHKSUM64=:
cp neon64bu.rom "$out/"

step sodium64
quiet make
cp sodium64.z64 "$out/"

if [ -d "$sources/smsplus64" ]; then      # Not in emulators-source.zip
    step smsplus64
    patch -sp1 < "$here/patches/smsplus64.patch"
    quiet make RELEASE=1 NODFS=1 "${compilers[@]}"
    cp smsPlus64.z64 "$out/"
fi

step Press-F-Ultra
rm -rf src/libpressf src/FastLZ
cp -r "$sources/libpressf" "$sources/FastLZ" src/
patch -sp1 < "$here/patches/Press-F-Ultra.patch"
quiet make "${compilers[@]}" GIT_VERSION="$(cut -c1-8 "$sources/Press-F-Ultra.commit")"
cp Press-F.z64 "$out/"

rm "$out/build.log"
cd "$out" && sha256sum -- *
