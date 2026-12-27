#!/bin/sh
# Builds a browser app here into a folder any static server can serve: scripts/build-web.sh gallery-web build/gallery
set -e
cd "$(dirname "$0")/.."
BLOOD=${BLOOD:-$HOME/.blood/toolchains/v0.0.24/blood}
OUT=${2:?usage: build-web.sh FOLDER OUT}
mkdir -p "$OUT"
rm -f "$OUT/app.wasm"
"$BLOOD" build "$1" --target wasm32-unknown-unknown --emit cdylib -o "$OUT/app.wasm"
cp web/js/*.js web/page/* "$OUT/"
