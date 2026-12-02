#!/bin/sh
# Build the dESPerado board variant from its pinned upstream source.
set -eu
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
checkout=${1:-"$here/../../output/meshtastic-src"}
revision=54e0d8d0ab2ff56b3a9ce967e53f79e49af560fb
if [ ! -e "$checkout" ]; then
    git clone --depth 1 --branch v2.7.26.54e0d8d --recurse-submodules --shallow-submodules \
        https://github.com/meshtastic/firmware.git "$checkout"
fi
test "$(git -C "$checkout" rev-parse HEAD)" = "$revision"
variant="$checkout/variants/esp32s3/desperado"
mkdir -p "$variant"
cp "$here"/desperado/* "$variant/"
cp "$here/../desperado_os/src/screen_calibration.cpp" "$here/../desperado_os/include/screen_calibration.h" "$variant/"
if ! git -C "$checkout" apply --reverse --check "$here/panel.patch" 2>/dev/null; then
    git -C "$checkout" apply "$here/panel.patch"
fi
pio run -d "$checkout" -e desperado
