#!/bin/sh
# The Quest app on a headset over adb (docs/QUEST.md).
#   tools/quest.sh install                    the debug APK
#   tools/quest.sh push <env folder> <level>  a level of your install (.../share/data/data/env, tech_hub), only the files
#                                             the viewer reads, to the app's own storage
#   tools/quest.sh run <level> [options...]   starts the viewer in it; the options are the viewer's
#   tools/quest.sh log | stop
set -e
cd "$(dirname "$0")/.."
PKG=org.standaloneisolation.app
DIR=/sdcard/Android/data/$PKG/files
TMP=/data/local/tmp/standalone-isolation
case "$1" in
install) adb install -r android/app/build/outputs/apk/debug/app-debug.apk ;;
push)
  [ $# -eq 3 ] || { echo "usage: tools/quest.sh push <env folder> <level>" >&2; exit 2; }
  for f in "global/world/global_textures_headers.all.bin" "global/world/global_textures.all.pak" \
           "production/$3/renderable/models_level.bin" "production/$3/renderable/level_models.pak" \
           "production/$3/renderable/level_models.mtl" "production/$3/renderable/level_models.cst" \
           "production/$3/renderable/level_shaders_dx11.pak" "production/$3/renderable/level_texture_headers.all.bin" \
           "production/$3/renderable/level_textures.all.pak" "production/$3/world/reds.bin" "production/$3/world/models.mvr" \
           "production/$3/renderable/radiosity_runtime.bin" "production/$3/renderable/radiosity_instance_map.txt" \
           "production/$3/world/occluder_triangle_bvh.bin" "production/$3/world/state_0/nav_mesh"; do
    size=$(stat -c %s "$2/$f")
    [ "$(adb shell "stat -c %s '$DIR/env/$f' 2>/dev/null" | tr -d '\r')" = "$size" ] && continue # there already
    # (adb push cannot make folders in the app's storage; the shell can, and copies the file in.)
    adb shell "mkdir -p '$TMP' '$DIR/env/$(dirname "$f")'"
    adb push "$2/$f" "$TMP/file"
    adb shell "cp '$TMP/file' '$DIR/env/$f' && rm '$TMP/file'"
  done
  adb shell "chmod -R a+rX '$DIR/env'" # (the shell's files; the app is another user)
  ;;
run)
  level=$2
  shift 2
  args=$(mktemp)
  printf '%s\n' "env/production/$level" "$@" > "$args"
  adb shell am force-stop $PKG
  adb shell rm -f "$DIR/viewer.log"
  adb push "$args" "$DIR/args.txt" > /dev/null
  rm -f "$args"
  adb shell am start -n $PKG/.ViewerActivity
  ;;
log) adb shell cat "$DIR/viewer.log"; adb logcat -d -s SDL:I | grep viewer: | tail -20 ;;
stop) adb shell am force-stop $PKG ;;
*) sed -n '2,8p' "$0"; exit 2 ;;
esac
