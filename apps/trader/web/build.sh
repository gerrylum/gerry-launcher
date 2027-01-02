#!/bin/sh
# Builds trader.wasm, which is the game and the launcher's drawing code. Needs: pip install ziglang. Usage: web/build.sh <output file> [-DTESTS]
cd "$(dirname "$0")/.." && M=../../launcher/main
python3 -m ziglang cc -target wasm32-wasi -mexec-model=reactor -O2 -std=gnu23 -w -msimd128 -Wl,-z,stack-size=262144 -I$M -I../../sdk -I. \
  web/host.c app.c game.c flight.c art.c worlds.c sounds.c $M/ui.c $M/weather.c $M/glass.c $M/zones.c $M/release.c $M/logins.c $M/json.c $M/talk_read.c $M/tape.c $M/clear.c $M/sound.c $M/package.c -o "$1" $2
