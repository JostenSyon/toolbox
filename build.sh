#!/bin/bash
# Build Toolbox for the console (aarch64) inside Docker, then make dist/toolbox-<version>.zip.
# No console needed. Requires Docker and python3. Usage: ./build.sh
set -e
cd "$(dirname "$0")"
IMG=toolbox-build
docker build -q -t "$IMG" docker >/dev/null
mkdir -p build
# SDL2_ttf has no header in the container: a minimal one is in compat/, and we link the .so.0 directly, as on the console
docker run --rm -v "$PWD":/src "$IMG" sh -c '
  gcc -std=gnu11 -O2 -Wall -Isrc -Icompat -I/usr/include/SDL2 -o build/toolbox-ui src/toolbox_ui.c \
    -lSDL2 -l:libSDL2_ttf-2.0.so.0 -lm && strip build/toolbox-ui'
file build/toolbox-ui
python3 tools/make_zip.py
