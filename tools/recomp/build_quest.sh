#!/bin/bash
# build_quest.sh <the player's game folder> <out folder> <NDK clang for aarch64> <gnu-libstdc++ for arm64-v8a, libgnustl_shared.so>
# The game and the libraries it comes with, lifted and built for the headset: <out>/*.so and quest_run. Everything written is
# derived from the game: an ignored folder, and it stays there.
set -e
game=$1 out=$2 cc=$3 cxx=$4 here=$(dirname "$(readlink -f "$0")") python=${PYTHON:-python3} jobs=${JOBS:-10}
includes="-I $here/../pcrecomp/runtime/recomp64_cpu -I $here/runtime"
mkdir -p "$out"
cp "$cxx" "$out/libgnustl_shared.so"
lift() { "$python" "$here/lift_all.py" "$1" "$2" --jobs "$jobs" --cc "$cc"; "$cc" -O1 -fPIC -fvisibility=hidden -w -c "$2/src/table.c" -o "$2/table.o"; }
lift "$game/bin/AlienIsolation" "$out/game"
"$cc" -march=armv8.4-a -O2 -fPIC -fvisibility=hidden $includes -c "$here/runtime/quest.c" -o "$out/quest.o"
"$cc" -shared -fuse-ld=lld -Wl,-Bsymbolic -Wl,-soname,lifted.so "$out/quest.o" "$out/game/table.o" @"$out/game/objects" -lm -ldl -o "$out/lifted.so"
for one in cf:libCoreFoundation.so.476 uc:libicuuc.so.51 i18n:libicui18n.so.51; do
    name=${one%%:*}
    lift "$game/lib/x86_64/${one#*:}" "$out/$name"
    "$cc" -shared -Wl,-soname,"lib$name.so" "$out/$name/table.o" @"$out/$name/objects" "$out/lifted.so" -lm -o "$out/lib$name.so"
done
"$cc" -march=armv8.4-a -O2 -fPIE -pie -rdynamic -fvisibility=hidden "$here/runtime/quest_run.c" "$here/runtime/scene.c" "$here/runtime/own_view.c" "$here/runtime/terminal.c" "$here/runtime/ladder.c" "$here/runtime/carried.c" "$here/runtime/jump.c" "$here/runtime/sounds.c" "$here/runtime/steps.c" "$here/runtime/film_decoder.c" -ldl -lm -o "$out/quest_run"
"$cc" -march=armv8.4-a -O2 -fPIC -shared -DISO_LIBRARY -Wl,-Bsymbolic -Wl,-soname,libgame.so -fvisibility=hidden "$here/runtime/quest_run.c" "$here/runtime/scene.c" "$here/runtime/own_view.c" "$here/runtime/terminal.c" "$here/runtime/ladder.c" "$here/runtime/carried.c" "$here/runtime/jump.c" "$here/runtime/sounds.c" "$here/runtime/steps.c" "$here/runtime/film_decoder.c" -ldl -lm -o "$out/libgame.so"
# What stands in for SDL, curl, Fontconfig and OpenGL, for Steam's library, and the open libraries the game was linked with.
"$cc" -march=armv8.4-a -O2 -fPIC -shared -Wl,-Bsymbolic -Wl,-soname,libplayer.so "$here/runtime/quest_sdl.c" "$here/runtime/quest_ui.c" "$here/runtime/quest_ears.c" "$here/runtime/quest_room.c" -lEGL -lGLESv3 -landroid -laaudio -llog -lm -o "$out/libplayer.so"
"$cc" -O2 -fPIC -shared -Wl,-soname,libsteam_api.so "$here/../steam/standin.c" -lm -o "$out/libsteam_api.so"
JOBS=$jobs "$here/libraries.sh" "$(cd "$(dirname "$cc")/../../../../.." && pwd)" "$out/open"
cp "$out/open/libopen.so" "$out/"
