#!/bin/bash
# Set up the Mac build dependencies: Homebrew libraries plus the local .sdk directory.
# Components already in .sdk are kept. Delete one, such as .sdk/mlt, to reinstall it.
set -euo pipefail

QT_VERSION=6.10.3
AQT_VERSION=3.3.0
MLT_VERSION=7.42.0
MLT_SHA256=8800e343f43aaa885bd5d9d23553030fa220aa3e2f0c94d9fd6a936d41638cdd

fail() { echo "$*" >&2; exit 1; }

[[ $(uname -s) == Darwin && $(uname -m) == arm64 ]] || fail "This script needs an Apple silicon Mac."
xcode-select -p >/dev/null 2>&1 || fail "Install the macOS command line tools first: xcode-select --install"
# The Makefile and packager expect Homebrew in its default Apple silicon location.
BREW=/opt/homebrew/bin/brew
[[ -x $BREW ]] || fail "Install Homebrew first: https://brew.sh"

cd "$(dirname "$0")/.."
SDK="$PWD/.sdk"

# Install only what is missing, so existing Homebrew packages are not upgraded.
for formula in ffmpeg openssl@3 pkgconf sdl2; do
    [[ -d /opt/homebrew/opt/$formula ]] || "$BREW" install "$formula"
done

mkdir -p "$SDK/bin"
# Stage inside .sdk so that finished components move into place on the same volume.
WORK=$(mktemp -d "$SDK/.setup.XXXXXX")
trap 'rm -rf "$WORK"' EXIT

echo "Preparing the download tools"
python3 -m venv "$WORK/venv"
PIP=("$WORK/venv/bin/python" -m pip --disable-pip-version-check --quiet)

# Download a wheel from PyPI, verify its SHA-256 and unpack it.
wheel() {
    echo "Downloading $1 $2"
    echo "$1==$2 --hash=sha256:$3" > "$WORK/$1.txt"
    "${PIP[@]}" download --no-deps --only-binary=:all: --require-hashes -r "$WORK/$1.txt" -d "$WORK/$1-wheel"
    unzip -q "$WORK/$1-wheel/"*.whl -d "$WORK/$1"
}

if [[ ! -x $SDK/cmake/bin/cmake ]]; then
    wheel cmake 4.5.1 0186dbbe478778bf84be5285ae3ed7efdf16cd7956aa10b150b52d3d3846c853
    chmod +x "$WORK/cmake/cmake/data/bin/"*
    rm -rf "$SDK/cmake"
    mv "$WORK/cmake/cmake/data" "$SDK/cmake"
fi

if [[ ! -x $SDK/bin/ninja ]]; then
    wheel ninja 1.13.2 fd82e26c0706ad4ab88e5fdd26f3fab0a987a90f810160f6c322e752c6af298b
    chmod +x "$WORK/ninja/ninja-1.13.2.data/scripts/ninja"
    mv "$WORK/ninja/ninja-1.13.2.data/scripts/ninja" "$SDK/bin/ninja"
fi

# Creator bundles this standalone FFmpeg. MLT uses the Homebrew FFmpeg libraries.
if [[ ! -x $SDK/bin/ffmpeg ]]; then
    wheel imageio-ffmpeg 0.8.2 113f7c0b6ea4bbc67005ddb0d8b63ed27a35b01c13c79ea9c459442f627aa4f3
    chmod +x "$WORK/imageio-ffmpeg/imageio_ffmpeg/binaries/ffmpeg-macos-aarch64-v9.0"
    mv "$WORK/imageio-ffmpeg/imageio_ffmpeg/binaries/ffmpeg-macos-aarch64-v9.0" "$SDK/bin/ffmpeg"
fi

if [[ ! -x $SDK/qt/bin/qmake ]]; then
    echo "Downloading Qt $QT_VERSION"
    "${PIP[@]}" install "aqtinstall==$AQT_VERSION"
    # aqt checks the archives against the checksums published by Qt. It logs to the current directory.
    (cd "$WORK" && venv/bin/python -m aqt install-qt mac desktop "$QT_VERSION" clang_64 --archives qtbase -O "$WORK/qt")
    rm -rf "$SDK/qt"
    mv "$WORK/qt/$QT_VERSION/macos" "$SDK/qt"
fi

if [[ ! -f $SDK/mlt/lib/mlt/libmltavformat.so ]]; then
    echo "Building MLT $MLT_VERSION"
    curl -fsSL --retry 3 -o "$WORK/mlt.tar.gz" \
        "https://github.com/mltframework/mlt/releases/download/v$MLT_VERSION/mlt-$MLT_VERSION.tar.gz"
    echo "$MLT_SHA256  $WORK/mlt.tar.gz" | shasum -a 256 -c - >/dev/null || fail "The MLT download has the wrong checksum."
    mkdir "$WORK/mlt"
    tar -xzf "$WORK/mlt.tar.gz" -C "$WORK/mlt" --strip-components 1

    # Creator needs only the core and avformat modules, so turn off the rest.
    flags=()
    while read -r module; do
        [[ $module == MOD_AVFORMAT ]] || flags+=("-D$module=OFF")
    done < <(sed -nE 's/^ *option\((MOD_[A-Z0-9_]+) .*/\1/p' "$WORK/mlt/CMakeLists.txt")

    export PATH="$SDK/cmake/bin:$SDK/bin:/opt/homebrew/bin:$PATH"
    export PKG_CONFIG_PATH="/opt/homebrew/opt/ffmpeg/lib/pkgconfig"
    cmake -S "$WORK/mlt" -B "$WORK/mlt-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$SDK/mlt" -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/ffmpeg \
        -DCLANG_FORMAT=OFF -DRELOCATABLE=OFF "${flags[@]}"
    cmake --build "$WORK/mlt-build"
    DESTDIR="$WORK/mlt-root" cmake --install "$WORK/mlt-build" >/dev/null
    rm -rf "$SDK/mlt"
    mv "$WORK/mlt-root$SDK/mlt" "$SDK/mlt"
fi

echo "Ready: $SDK. Run make to build Creator."
