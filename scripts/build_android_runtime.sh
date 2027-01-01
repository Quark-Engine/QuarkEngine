#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-$ROOT/toolchain/Android}"
WORK="${QUARK_ANDROID_WORK:-$ROOT/build-android}"
ABIS="${QUARK_ANDROID_ABIS:-arm64-v8a x86_64}"
API_LEVEL=26
JOBS="${QUARK_ANDROID_JOBS:-4}"

case "$(uname -s)" in
    MINGW* | MSYS* | CYGWIN*)
        HOST_TAG=windows-x86_64
        EXE=.exe
        if [ -d "$ROOT/toolchain/windows/devkit/bin" ]; then
            export PATH="$ROOT/toolchain/windows/devkit/bin:$PATH"
        fi
        ;;
    Darwin)
        HOST_TAG=darwin-x86_64
        EXE=
        ;;
    *)
        HOST_TAG=linux-x86_64
        EXE=
        ;;
esac

native_path() {
    if command -v cygpath > /dev/null 2>&1; then
        cygpath -m "$1"
    else
        printf '%s\n' "$1"
    fi
}

fail() {
    echo "error: $*" >&2
    exit 1
}

newest() {
    ls -d "$@" 2> /dev/null | sort -V | tail -n 1
}

SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
[ -n "$SDK" ] && [ -d "$SDK" ] || fail "set ANDROID_HOME to the Android SDK"
NDK="${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}"
if [ -z "$NDK" ]; then
    NDK="$(newest "$SDK"/ndk/*/)"
fi
NDK="${NDK%/}"
[ -f "$NDK/build/cmake/android.toolchain.cmake" ] || fail "Android NDK not found; set ANDROID_NDK_HOME"
PLATFORM_JAR="$(newest "$SDK"/platforms/android-*/android.jar)"
[ -n "$PLATFORM_JAR" ] || fail "no Android platform in $SDK/platforms"
BUILD_TOOLS="$(newest "$SDK"/build-tools/*/lib/d8.jar)"
[ -n "$BUILD_TOOLS" ] || fail "no Android build-tools with d8 in $SDK/build-tools"
JAVA_BIN="${JAVA_HOME:+$JAVA_HOME/bin/}"
command -v "${JAVA_BIN}javac$EXE" > /dev/null 2>&1 || fail "javac not found; set JAVA_HOME to a JDK 17+"
command -v cmake > /dev/null 2>&1 || fail "cmake not found"
command -v ninja > /dev/null 2>&1 || fail "ninja not found"

STRIP="$NDK/toolchains/llvm/prebuilt/$HOST_TAG/bin/llvm-strip$EXE"
SYSROOT_LIB="$NDK/toolchains/llvm/prebuilt/$HOST_TAG/sysroot/usr/lib"
TOOLCHAIN_FILE="$(native_path "$NDK/build/cmake/android.toolchain.cmake")"

SOURCES=(
    "SDL|https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-3.4.8|429a9f38483f834da5727a63dd7b5127a7c9d06a16439d7c6de4b7ebbfdb6374"
    "freetype|https://codeload.github.com/freetype/freetype/tar.gz/refs/tags/VER-2-14-3|dc49de6b01a266eef4876a4dd34d9842c475d3e28ff2eff63bd2fb760ab56261"
    "assimp|https://codeload.github.com/assimp/assimp/tar.gz/refs/tags/v6.0.6|5f7ed412b76575621df0525a762b31da5874afff352b3a890c6308db4ac7204c"
    "openal|https://codeload.github.com/kcat/openal-soft/tar.gz/refs/tags/1.24.3|7e1fecdeb45e7f78722b776c5cf30bd33934b961d7fd2a11e0494e064cc631ce"
)

sha256_of() {
    if command -v sha256sum > /dev/null 2>&1; then
        sha256sum "$1" | cut -d ' ' -f 1
    else
        shasum -a 256 "$1" | cut -d ' ' -f 1
    fi
}

fetch_sources() {
    mkdir -p "$WORK/src"
    for entry in "${SOURCES[@]}"; do
        IFS='|' read -r name url hash <<< "$entry"
        local archive="$WORK/src/$name.tar.gz"
        local directory="$WORK/src/$name"
        if [ -f "$directory/.done" ]; then
            continue
        fi
        echo "Downloading $name"
        curl -fsSL --retry 3 -o "$archive" "$url"
        [ "$(sha256_of "$archive")" = "$hash" ] || fail "checksum mismatch for $name"
        rm -rf "$directory"
        mkdir -p "$directory"
        tar -xzf "$archive" -C "$directory" --strip-components=1
        touch "$directory/.done"
    done
}

configure_and_build() {
    local source="$1"
    local build="$2"
    shift 2
    cmake -S "$(native_path "$source")" -B "$(native_path "$build")" -G Ninja \
        -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN_FILE" \
        -DANDROID_ABI="$ABI" \
        -DANDROID_PLATFORM="android-$API_LEVEL" \
        -DANDROID_STL=c++_shared \
        -DCMAKE_BUILD_TYPE=Release \
        "$@" > "$build.configure.log" 2>&1 || {
        tail -n 40 "$build.configure.log"
        fail "configure failed: $build"
    }
    cmake --build "$(native_path "$build")" --parallel "$JOBS" > "$build.build.log" 2>&1 || {
        grep -E "error|FAILED" "$build.build.log" | head -n 40
        fail "build failed: $build"
    }
}

build_dependency() {
    local name="$1"
    local prefix="$2"
    local build="$WORK/$ABI/$name"
    shift 2
    if [ -f "$build/.installed" ]; then
        return
    fi
    echo "Building $name for $ABI"
    mkdir -p "$build"
    configure_and_build "$WORK/src/$name" "$build" \
        -DCMAKE_INSTALL_PREFIX="$(native_path "$prefix")" \
        -DCMAKE_PREFIX_PATH="$(native_path "$prefix")" \
        -DCMAKE_FIND_ROOT_PATH="$(native_path "$prefix")" \
        "$@"
    cmake --install "$(native_path "$build")" > "$build.install.log" 2>&1 || fail "install failed: $name"
    touch "$build/.installed"
}

build_abi() {
    local prefix="$WORK/$ABI/prefix"
    build_dependency SDL "$prefix" -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF \
        -DSDL_EXAMPLES=OFF
    build_dependency freetype "$prefix" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DFT_DISABLE_ZLIB=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_HARFBUZZ=ON \
        -DFT_DISABLE_BROTLI=ON
    build_dependency assimp "$prefix" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
        -DASSIMP_BUILD_TESTS=OFF -DASSIMP_BUILD_ASSIMP_TOOLS=OFF -DASSIMP_BUILD_SAMPLES=OFF -DASSIMP_BUILD_ZLIB=ON \
        -DASSIMP_INSTALL_PDB=OFF -DASSIMP_WARNINGS_AS_ERRORS=OFF -DASSIMP_NO_EXPORT=ON
    build_dependency openal "$prefix" -DLIBTYPE=SHARED -DALSOFT_UTILS=OFF -DALSOFT_EXAMPLES=OFF \
        -DALSOFT_TESTS=OFF -DALSOFT_INSTALL_EXAMPLES=OFF -DALSOFT_INSTALL_UTILS=OFF

    echo "Building Quark Engine for $ABI"
    local engine="$WORK/$ABI/engine"
    mkdir -p "$engine"
    configure_and_build "$ROOT" "$engine" -DQC_ANDROID_PREFIX="$(native_path "$prefix")" -DBUILD_TESTING=OFF

    local triple
    case "$ABI" in
        arm64-v8a) triple=aarch64-linux-android ;;
        x86_64) triple=x86_64-linux-android ;;
        armeabi-v7a) triple=arm-linux-androideabi ;;
        x86) triple=i686-linux-android ;;
        *) fail "unknown ABI $ABI" ;;
    esac

    mkdir -p "$OUT/$ABI"
    local library
    for library in "$engine/libmain.so" "$engine/libQuarkEngine.so" "$engine/libQuarkCore.so" \
        "$prefix/lib/libSDL3.so" "$prefix/lib/libopenal.so" "$SYSROOT_LIB/$triple/libc++_shared.so"; do
        [ -f "$library" ] || fail "missing $library"
        "$STRIP" --strip-unneeded -o "$(native_path "$OUT/$ABI/$(basename "$library")")" "$(native_path "$library")"
    done
}

build_dex() {
    echo "Building classes.dex"
    local java="$WORK/java"
    rm -rf "$java"
    mkdir -p "$java/classes" "$java/dex"
    find "$WORK/src/SDL/android-project/app/src/main/java" -name "*.java" | while read -r file; do
        native_path "$file"
    done > "$java/sources.txt"
    "${JAVA_BIN}javac$EXE" -nowarn -source 11 -target 11 -encoding UTF-8 \
        -classpath "$(native_path "$PLATFORM_JAR")" -d "$(native_path "$java/classes")" \
        @"$(native_path "$java/sources.txt")" 2>&1 | grep -v "^warning\|^Note\|warning$" || true
    find "$java/classes" -name "*.class" | while read -r file; do
        native_path "$file"
    done > "$java/classes.txt"
    [ -s "$java/classes.txt" ] || fail "javac produced no classes"
    "${JAVA_BIN}java$EXE" -cp "$(native_path "$BUILD_TOOLS")" com.android.tools.r8.D8 --release \
        --min-api "$API_LEVEL" --lib "$(native_path "$PLATFORM_JAR")" --output "$(native_path "$java/dex")" \
        @"$(native_path "$java/classes.txt")"
    cp "$java/dex/classes.dex" "$OUT/classes.dex"
}

fetch_sources
rm -rf "$OUT"
mkdir -p "$OUT"
for ABI in $ABIS; do
    build_abi
done
build_dex
echo "Android runtime written to $OUT"
