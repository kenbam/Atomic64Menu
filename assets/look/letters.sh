#!/bin/bash
# Makes letters.png for Poster and prints the widths for poster_type.c. Needs ImageMagick. The build uses the picture, not this.
# Each letter has 48x64 pixels, with 1 pixel of room at the left and above, and capitals are 56 pixels high.
set -e
cd "$(dirname "$0")"
work=$(mktemp -d -p .)
trap 'rm -rf "$work"' EXIT
set="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789&'!.,:-?()/+"
for ((i = 0; i < ${#set}; i++)); do
    printf '%s' "${set:i:1}" > "$work/letter.txt"
    name=$(printf '%02d' $i)
    magick -size 2400x2400 xc:black -fill white -font Anton-Regular.ttf -pointsize 1000 -gravity NorthWest -annotate +600+300 "@$work/letter.txt" "$work/large.png"
    read -r width left < <(magick "$work/large.png" -trim -format '%w %O\n' info: | tr '+' ' ' | awk '{ print $1, $2 }')
    top=${top:-$(magick "$work/large.png" -trim -format '%O\n' info: | cut -d+ -f3)}
    # 860 pixels are the height of a capital
    magick "$work/large.png" -crop "737x983+$((left - 15))+$((top - 15))" +repage -filter box -resize '48x64!' -depth 8 -colorspace gray "$work/l$name.png"
    printf '%d, ' $(((width * 56 + 430) / 860))
done
echo
magick "$work"/l??.png -append -strip letters.png
