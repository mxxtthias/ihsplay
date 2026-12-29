#!/usr/bin/env bash
# Builds the desktop (Linux) version of IHSplay and takes screenshots of the UI under a virtual display.
# It lets you check layouts (centering, clipping, focus colors, navigation) without the TV or a GitHub Actions run.
#
#   tools/dev/ui-preview.sh            # build + screenshots into ./ui-preview/
#   BUILD_DIR=/tmp/b OUT_DIR=/tmp/o tools/dev/ui-preview.sh
#
# Needs (Ubuntu/WSL): cmake ninja-build libsdl2-dev libfreetype-dev libfontconfig-dev libprotobuf-c-dev libopus-dev
#   libmbedtls-dev uuid-dev libasound2-dev libpulse-dev xvfb xdotool imagemagick protobuf-c-compiler
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$ROOT/build-preview}"
OUT_DIR="${OUT_DIR:-$ROOT/ui-preview}"
# CMake 4 refuses projects that still declare cmake_minimum_required < 3.5 (the inih dependency does).
# The variable is inherited by the nested ExternalProject builds, so no submodule has to change.
export CMAKE_POLICY_VERSION_MINIMUM="${CMAKE_POLICY_VERSION_MINIMUM:-3.5}"

# Draw with SDL's software renderer and without GLX in the virtual display. Mesa's software OpenGL differs between
# machines (CI screenshots came out with streaks and broken corners); the software renderer is deterministic.
export SDL_RENDER_DRIVER=software
export LIBGL_ALWAYS_SOFTWARE=1

WIDTH="${WIDTH:-1920}"
HEIGHT="${HEIGHT:-1080}"

if [ "${1:-}" != "--session" ]; then
# Same ihslib patches the webOS build applies, in the same order (skipped when already applied)
for NAME in ihslib-disconnect-once ihslib-stability ihslib-smooth-video; do
    PATCH="$ROOT/tools/patches/$NAME.patch"
    if [ -f "$PATCH" ] && git -C "$ROOT/core" apply --check "$PATCH" 2>/dev/null; then
        git -C "$ROOT/core" apply --whitespace=nowarn "$PATCH"
    fi
done

if [ ! -f "$BUILD_DIR/build.ninja" ]; then
    cmake -S "$ROOT" -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Debug
fi
ninja -C "$BUILD_DIR" ihsplay

mkdir -p "$BUILD_DIR/app/fonts" "$OUT_DIR"
cp "$ROOT"/deploy/webos/fonts/*.ttf "$BUILD_DIR/app/fonts/"
fi

run_session() {
    export SDL_AUDIODRIVER=dummy
    # Own data folder: the real settings of whoever runs this are never touched, and the Computers pane has samples
    export XDG_DATA_HOME="$OUT_DIR/data"
    mkdir -p "$XDG_DATA_HOME/mariotaku/ihsplay"
    key64() { printf "$1%.0s" $(seq 1 32); }
    printf '1a2b3c4d5e6f7081 %s matthias\nfeedc0de00112233 %s Sala-PC\n' "$(key64 ab)" "$(key64 cd)" \
        > "$XDG_DATA_HOME/mariotaku/ihsplay/host_keys.txt"
    cd "$BUILD_DIR/app"
    ./ihsplay >"$OUT_DIR/app.log" 2>&1 &
    local app=$!
    sleep 4
    shot() { import -window root "$OUT_DIR/$1.png"; }
    key() { xdotool key "$1"; sleep 0.7; }

    shot 01-home
    key Return; sleep 1                     # open Settings (focus starts on the category list)
    shot 02-settings-streaming
    key Right; key Down; key Down; key Down; key Down; key Down; key Down; key Down # last Streaming row (Reset)
    sleep 1; shot 03-settings-streaming-end
    key Left; key Down; shot 04-settings-input
    key Down; shot 05-settings-decoder
    key Down; shot 06-settings-computers
    key Down; shot 07-settings-interface
    key Down; shot 08-settings-about
    key Up; key Up; key Up; key Up; key Up; key Up   # up to the X button
    shot 09-settings-close-focused
    kill "$app" 2>/dev/null || true

    # Screens that normally need a PC: debug builds can open them with sample data (IHSPLAY_PREVIEW, see
    # app/debug_preview.h). Each one runs in its own app instance.
    preview() {
        local mode="$1" name="$2"
        shift 2
        IHSPLAY_PREVIEW="$mode" ./ihsplay >"$OUT_DIR/app-$mode.log" 2>&1 &
        local pid=$!
        sleep 4
        for k in "$@"; do key "$k"; done
        shot "$name"
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    }
    preview connecting 10-connecting
    preview overlay 11-overlay-good
    preview overlay-fair 12-overlay-fair
    preview overlay-poor 13-overlay-poor
    preview overlay 14-disconnect-dialog Right Return
    preview pin 15-pairing-pin
    preview error 16-connection-error
}

if [ "${1:-}" = "--session" ]; then
    run_session
    exit 0
fi

export BUILD_DIR OUT_DIR
# Through bash explicitly: the executable bit is lost when files are uploaded from the GitHub web UI
xvfb-run -a -s "-screen 0 ${WIDTH}x${HEIGHT}x24 -extension GLX" bash "${BASH_SOURCE[0]}" --session
echo "Screenshots written to $OUT_DIR"
