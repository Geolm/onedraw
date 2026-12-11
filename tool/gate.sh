#!/bin/sh
# odscene regression gate : for every tool/examples/*.json, render the scene with -header,
# PSNR-check it against tool/examples/<stem>_ref.png when a reference is committed, and
# smoke-compile the generated header (the emit is part of the feature : a header that does
# not compile fails the gate). Run from anywhere, the script cds to the repo root.
set -e
cd "$(dirname "$0")/.."

for scene in tool/examples/*.json; do
    stem=$(basename "$scene" .json)
    ref="tool/examples/${stem}_ref.png"
    if [ -f "$ref" ]; then
        ./build/tool/odscene "$scene" -o "build/gate_${stem}.png" -header "build/gate_${stem}.h" \
            -compare "$ref" -fail-below 50
    else
        ./build/tool/odscene "$scene" -o "build/gate_${stem}.png" -header "build/gate_${stem}.h"
    fi
    xcrun clang -fsyntax-only -I lib "build/gate_${stem}.h"
    echo "gate ok : ${stem}"
done
