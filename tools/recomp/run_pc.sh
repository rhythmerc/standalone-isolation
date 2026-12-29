#!/bin/bash
# run_pc.sh <install folder> <lift_all's out folder> [seconds] [original]
# The lifted game (or the original, to compare) in a sandbox: its home is <out>/home, emptied first; the install is read only;
# no network, no Steam, nothing of the real home. Needs bwrap and an X display (DISPLAY). Libraries the system lacks (pcre 3,
# jpeg 8, SDL2_image: Steam's scout runtime has them) go in <out>/libs. ISO_VERBOSE=1: every call in and out of libraries.
# ISO_FRAMES=1: frames.txt in <out>, what each thread's CPU time a frame is (runtime/frames.c, built as <out>/frames.so);
# ISO_SHOTS=<seconds>: pictures too. ISO_AUDIO=disk: what it plays, in <out>/sound.raw (as its device is opened: samples and nothing else). ISO_STEAM=<folder under out>: the library there (tools/steam/standin.c) in place of Steam's.
# ISO_OVER=<folder>: laid over the install's share/data/data for this run (a level of our own: tools/devroom); the install itself is not written to.
set -e
G=$(readlink -f "$1") O=$(readlink -f "$2") T=${3:-20}
rm -rf "$O/home"; mkdir -p "$O/home" "$O/libs"
SET=(); OVER=(); [ -z "$ISO_OVER" ] || OVER=(--overlay-src "$G/share/data/data" --overlay-src "$(readlink -f "$ISO_OVER")" --ro-overlay "$G/share/data/data"); LIBS="$G/lib/x86_64:$O/libs"; [ -z "$ISO_STEAM" ] || LIBS="$(readlink -f "$ISO_STEAM"):$LIBS"
PRE=; [ "$4" = original ] || PRE="$O/lifted.so"
[ -z "$ISO_FRAMES" ] || { PRE="$O/frames.so ${ISO_PRELOAD:+$O/$ISO_PRELOAD }$PRE"; SET+=(--setenv ISO_FRAMES "$O" --setenv ISO_SHOTS "${ISO_SHOTS:-0}" --setenv ISO_PROFILE "$ISO_PROFILE"); }
[ -z "$PRE" ] || SET+=(--setenv LD_PRELOAD "$PRE"); [ -z "$ISO_VERBOSE" ] || SET+=(--setenv ISO_VERBOSE 1)
exec timeout -k 2 "$T" bwrap --unshare-pid --unshare-net --unshare-ipc --die-with-parent --ro-bind / / --dev-bind /dev /dev --proc /proc \
  --tmpfs /tmp --ro-bind /tmp/.X11-unix /tmp/.X11-unix --tmpfs "$(readlink -f "$HOME")" --tmpfs /run/user --ro-bind "$G" "$G" "${OVER[@]}" --bind "$O" "$O" \
  --bind "$O/home" "$HOME/box" --setenv HOME "$HOME/box" --unsetenv XDG_RUNTIME_DIR --unsetenv DBUS_SESSION_BUS_ADDRESS \
  --unsetenv WAYLAND_DISPLAY --unsetenv XDG_DATA_HOME --unsetenv XDG_CONFIG_HOME --setenv SDL_AUDIODRIVER "${ISO_AUDIO:-dummy}" --setenv SDL_DISKAUDIOFILE "$O/sound.raw" \
  --setenv LD_LIBRARY_PATH "$LIBS" --setenv LD_BIND_NOW 1 "${SET[@]}" --chdir "$G/bin" ./AlienIsolation
