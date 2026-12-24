#!/bin/bash
# run.sh <level, as Production/Tech_Hub> <poses file> <out folder> [deadline, seconds]: pictures from the player's own game, unchanged on
# disk, at the places of the file (tools/harness/vanilla.c has its form), on a hidden screen of the graphics card.
# Needs what lift_all's folder has for run_pc.sh (ISO_GAME_LIBS, default out/game: libs and steam), bwrap, gamescope, gcc.
# The sandbox: the install read only, an empty home, no network. The game ends by itself (vanilla.c). Nothing here stops it or its
# screen by force, as that has left the graphics driver stuck: if it does not end, it is left as it is, the lock with it, and this says so.
set -e
cd "$(dirname "$(readlink -f "$0")")/../.."
LEVEL=$1 POSES=$(readlink -f "$2") O=$(readlink -m "$3") END=${4:-90}
G=${ISO_INSTALL:-$HOME/.local/share/Steam/steamapps/common/Alien Isolation}; G=$(readlink -f "$G")
L=$(readlink -f "${ISO_GAME_LIBS:-out/game}"); H=$PWD/out/harness
mkdir -p "$O" "$H"
exec 9> "$H/lock"; flock -n 9 || { echo "a copy still runs (out/harness/lock)"; exit 4; }
pgrep -x AlienIsolation > /dev/null && { echo "the game runs already"; exit 4; }
healthy() { timeout 30 vulkaninfo --summary 2>&1 | grep -q 'deviceName *= NVIDIA'; }
[ ! -e "$H/STOP" ] || { echo "stopped after: $(cat "$H/STOP")"; exit 5; }
healthy || { echo "the graphics card does not answer: nothing started"; exit 5; }
gcc -O1 -Wall -Wextra -shared -fPIC -o "$H/vanilla.so" tools/harness/vanilla.c -ldl -lm -lpthread
python3 tools/harness/settings.py "$G/share/data/data/engine_settings.xml" "$H/engine_settings.xml"
# a film of nothing, a fifth of a second long, in place of every film: the level is not hidden behind its opening
[ -s "$H/nothing.webm" ] || ffmpeg -nostdin -loglevel error -y -f lavfi -i color=black:s=1920x1080:r=30:d=0.2 -f lavfi -i anullsrc=r=48000:cl=stereo -shortest -c:v libvpx -c:a libvorbis "$H/nothing.webm"
FILMS=(); for f in "$G"/share/data/data/ui/movies/*.webm; do FILMS+=(--ro-bind "$H/nothing.webm" "$f"); done
rm -rf "$O/home" "$O/done" "$O/display"; mkdir -p "$O/home"; rm -f "$O"/*.ppm "$O"/*.txt.old
cp "$POSES" "$O/poses.in"
# the screen is there until the file "done" is: it closes as what it runs ends
setsid gamescope --backend headless -W 1280 -H 720 -r 60 -- bash -c 'echo $DISPLAY > "$0/display"; while [ ! -e "$0/done" ]; do sleep .2; done' "$O" > "$O/gamescope.log" 2>&1 & S=$!
for i in $(seq 60); do [ -s "$O/display" ] && break; sleep .25; done
[ -s "$O/display" ] || { touch "$O/done"; echo "no screen"; exit 1; }
t=$SECONDS
SET=(--setenv VANILLA_OUT "$O" --setenv VANILLA_POSES "$O/poses.in" --setenv VANILLA_DEADLINE "$END" --setenv VANILLA_OPTIONS "level=$LEVEL ${VANILLA_OPTIONS-skip_frontend no_ui}")
for v in FOV SETTLE FREEZE EVERY; do n=VANILLA_$v; [ -z "${!n}" ] || SET+=(--setenv $n "${!n}"); done
setsid bwrap --unshare-pid --unshare-net --unshare-ipc --ro-bind / / --dev-bind /dev /dev --proc /proc \
  --tmpfs /tmp --ro-bind /tmp/.X11-unix /tmp/.X11-unix --tmpfs "$(readlink -f "$HOME")" --tmpfs /run/user --ro-bind "$G" "$G" \
  --ro-bind "$H/engine_settings.xml" "$G/share/data/data/engine_settings.xml" "${FILMS[@]}" --ro-bind "$L" "$L" --ro-bind "$H" "$H" --bind "$O" "$O" \
  --bind "$O/home" "$HOME/box" --setenv HOME "$HOME/box" --unsetenv XDG_RUNTIME_DIR --unsetenv DBUS_SESSION_BUS_ADDRESS \
  --unsetenv WAYLAND_DISPLAY --unsetenv XDG_DATA_HOME --unsetenv XDG_CONFIG_HOME --setenv SDL_AUDIODRIVER dummy --setenv DISPLAY "$(cat "$O/display")" \
  --setenv LD_LIBRARY_PATH "$L/steam:$G/lib/x86_64:$L/libs" --setenv LD_BIND_NOW 1 --setenv LD_PRELOAD "$H/vanilla.so" "${SET[@]}" \
  --chdir "$G/bin" ./AlienIsolation > "$O/run.log" 2>&1 < /dev/null & P=$!
for i in $(seq $(((END + 40) * 2))); do kill -0 $P 2> /dev/null || break; sleep .5; done
if kill -0 $P 2> /dev/null; then
  echo "the game did not end by itself in $((SECONDS - t)) s" | tee "$H/STOP"; echo "it is left as it is, and so is its screen"; exit 5
fi
wait $P && r=0 || r=$?
echo "the game ended after $((SECONDS - t)) s, exit $r"; touch "$O/done"
for i in $(seq 40); do kill -0 $S 2> /dev/null || break; sleep .5; done
! kill -0 $S 2> /dev/null || { echo "the screen did not close" | tee "$H/STOP"; exit 5; }
healthy || { echo "the graphics card does not answer after the run" | tee "$H/STOP"; exit 5; }
echo "the graphics card answers"; ls "$O"/*.ppm 2> /dev/null || { tail -5 "$O/log.txt"; exit 1; }
