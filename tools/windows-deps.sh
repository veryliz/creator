#!/usr/bin/env bash
set -euo pipefail
if [[ ${MSYSTEM:-} != UCRT64 ]]; then
    echo "Open the MSYS2 UCRT64 shell on Windows." >&2
    exit 1
fi
pacman -S --needed --noconfirm make mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,pkgconf,qt6-base,mlt,sdl2-compat,sdl3,openssl,ffmpeg,python,python-pefile}
