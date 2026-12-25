#!/bin/bash
# libraries.sh <NDK folder> <out folder>: the open libraries the game was linked with, for the headset, as one: libopen.so.
# From their own releases, checked by hash. JPEG in version 8's layout, which the game was built for.
set -e
ndk=$1 out=$2 jobs=${JOBS:-10}
mkdir -p "$out/from" "$out/src"
out=$(cd "$out" && pwd)
get() { # <name> <address> <sha256>
    local file="$out/from/$(basename "$2")"
    [ -f "$file" ] || curl -fsSL --retry 2 -o "$file" "$2"
    [ -z "$3" ] && { echo "$1 $(sha256sum "$file")"; return; }
    echo "$3  $file" | sha256sum -c --quiet
    [ -d "$out/src/$1" ] || { mkdir "$out/src/$1.part"; tar xf "$file" -C "$out/src/$1.part" --strip-components=1; mv "$out/src/$1.part" "$out/src/$1"; }
}
source "$(dirname "$(readlink -f "$0")")/libraries.txt"
[ -n "$ONLY_GET" ] && exit
build() { # <name> [options]
    local name=$1; shift
    cmake -S "$out/src/$name" -B "$out/build/$name" -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_FLAGS="-march=armv8.4-a -fPIC -ffile-prefix-map=$out/=" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 -DCMAKE_INSTALL_PREFIX="$out/usr" -DCMAKE_FIND_ROOT_PATH="$out/usr" -Wno-dev "$@" > "$out/$name.log" 2>&1 &&
    cmake --build "$out/build/$name" -j "$jobs" >> "$out/$name.log" 2>&1 && cmake --install "$out/build/$name" >> "$out/$name.log" 2>&1 || { tail -15 "$out/$name.log"; return 1; }
}
sed -i '/CMAKE_POLICY(SET CMP0026 OLD)/Id' "$out/src/pcre/CMakeLists.txt" # (newer CMakes refuse it; only its tests need it)
build ogg -DBUILD_TESTING=OFF
build vorbis -DOGG_INCLUDE_DIR="$out/usr/include" -DOGG_LIBRARY="$out/usr/lib/libogg.a" &
build freetype -DFT_DISABLE_HARFBUZZ=ON -DFT_DISABLE_PNG=ON -DFT_DISABLE_BZIP2=ON -DFT_DISABLE_BROTLI=ON -DFT_REQUIRE_ZLIB=ON &
build jpeg -DWITH_JPEG8=ON -DENABLE_SHARED=OFF -DWITH_TURBOJPEG=OFF &
build pcre -DPCRE_BUILD_PCRECPP=OFF -DPCRE_BUILD_PCREGREP=OFF -DPCRE_BUILD_TESTS=OFF -DPCRE_SUPPORT_UTF=ON -DPCRE_SUPPORT_UNICODE_PROPERTIES=ON &
for job in $(jobs -p); do wait "$job"; done
"$ndk"/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android29-clang -shared -Wl,-soname,libopen.so -o "$out/libopen.so" \
    -Wl,--whole-archive "$out"/usr/lib/{libogg,libvorbis,libfreetype,libjpeg,libpcre}.a -Wl,--no-whole-archive -lz -lm
