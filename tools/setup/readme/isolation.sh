#!/bin/sh
# Makes the headset app of Alien: Isolation's first level from your own copy, and installs it. See README-LINUX.txt.
here=$(cd "$(dirname "$0")" && pwd)
python="$here/python/linux/bin/python3.13"
[ -x "$python" ] || chmod +x "$python"
exec "$python" -I -X utf8 "$here/app/setup.py" "$@"
