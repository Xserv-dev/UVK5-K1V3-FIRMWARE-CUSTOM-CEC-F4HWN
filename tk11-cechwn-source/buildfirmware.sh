#!/usr/bin/env sh
set -eu

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BUILD_DIR="$SCRIPT_DIR/build"

for tool in cmake ninja arm-none-eabi-gcc arm-none-eabi-objcopy arm-none-eabi-size; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        printf 'ERROR: Required tool not found on PATH: %s\n' "$tool" >&2
        exit 1
    fi
done

cmake -S "$SCRIPT_DIR" -B "$BUILD_DIR" -G Ninja
cmake --build "$BUILD_DIR"

if [ ! -f "$BUILD_DIR/tk11-cechwn.bin" ]; then
    printf 'ERROR: Build completed without creating tk11-cechwn.bin.\n' >&2
    exit 1
fi

printf 'Firmware image: %s\n' "$BUILD_DIR/tk11-cechwn.bin"
