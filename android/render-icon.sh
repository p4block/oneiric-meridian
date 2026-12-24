#!/usr/bin/env bash
# Only needed when changing the artwork. The PNGs ship in the checkout.
set -euo pipefail
cd "$(dirname "$0")"
for target in mdpi:48 hdpi:72 xhdpi:96 xxhdpi:144 xxxhdpi:192; do
    directory="res/mipmap-${target%:*}"
    side=${target#*:}
    mkdir -p "$directory"
    rsvg-convert --width "$side" --height "$side" --output "$directory/ic_launcher.png" threshold.svg
done
