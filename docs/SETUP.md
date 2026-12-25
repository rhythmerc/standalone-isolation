# Setting it up

The game is the player's own. Two ways to get it to the headset, both options:

1. **On the headset alone** (as open-ac does): sign in to Steam with a QR code approved on the phone, download the game's
   Linux version from Steam, recompile it there, play.
2. **From a PC**, Windows or Linux, that has the game's Linux version: a program there recompiles it and sends it over. The first level so far.

| Part | State |
|---|---|
| Sign in, ownership, download (`src/steam`, `iso_steam`) | built; not yet run against Steam |
| Stand-in for Steam's library (`tools/steam/standin.c`) | built; the game runs with it to its menu, original and lifted |
| Recompiling on the headset | not started: see below |
| The PC's setup, first level only (`tools/setup`) | built; see below |
| Screens in the headset | not started |

## Ownership

The original asks Steam when it starts. A headset has no Steam, so it is settled once, at setup. The player's own whole copy of the game is
enough: nobody has to sign in.

- The PC's setup checks every file it takes against Steam's version by hash, and then writes the record. No copy, or not a right one: no
  record and no app. Without DLC, as its files are not taken.
- `iso_steam owned <record>`, for the headset alone, where the game is downloaded with the player's account: it asks for the keys of the
  game's depots, which Steam gives only to an account that owns them.
- `tools/steam/owned.c` asks a running Steam program on a PC instead.
- The record holds the app's number, the language and the DLC owned, and nothing about the account.
- The stand-in answers the game from it. No record: "Steam is not running", and the game leaves, as the original does.
- What the game saves to Steam's cloud, the stand-in keeps in a folder on the device.
- The sign-in's token is kept in the app's own folder, readable by its owner only (`iso_steam logout` forgets it). The
  program never sees a password.

## The PC's setup

`tools/setup/setup.py`, given out as a zip that `release.py` makes. What players read: `tools/setup/readme`. In order:

1. **Finds the game's Linux version**: installed, or as Steam's console fetches it on any system (`download_depot`, two depots, each in a
   folder of its own). The Windows program is another one (32 bits, Direct3D 11), which nothing here knows.
2. **Checks the files** the app takes against `files.txt` in the zip: names, sizes and hashes, made by `release.py` from an install as Steam gives it.
3. **Recompiles**: `lift_all.py`, with clang and lld out of Google's NDK. Of its zip only the needed 80 MB are fetched (`fetch.py`).
   Windows and Linux give the same C and the same machine code.
4. **Packs the app** (`apk.py`): ours (built with `-Pbundle`), the game's files and libraries, signed with a key made on that PC. No Java.
   `Bundle.java` unpacks it at its first start.
5. **Installs it** by adb.

From nothing to the app: under 5 minutes on a Ryzen 5 5600X with 11 at once. About 3 GB in the work folder; 2 GB of app, and 2.7 GB more once unpacked.

The zip has nothing of the game: our programs, libraries of ours and of open source built for the headset, Python for both systems, and the list.
`release.py` looks for the game's files, records, keys and private paths in it before it is done.

    cd android && ./gradlew -Pbundle assembleDebug
    python3 -I tools/setup/release.py <that app> <libopen.so> <the install> <the NDK> out/setup/release

Not tried yet: a real Windows PC (it ran whole under Wine, but for installing), and `download_depot` for these depots on Windows.

## Steam's side

`iso_steam login | owned <record> | list | get <folder> [path] | logout`. The protocol is described in open-ac's
docs/STEAM.md, where `src/steam` comes from. The Linux version is taken (the one the lifter knows): the depots for Linux or for
every system, and the owned DLC's. A download goes on where it stopped.

## Recompiling on the headset

The recompiled code comes from the game, so it cannot be shipped: a headset alone has to make it. That needs, in the app:

- the lifter, which is in Python with capstone and pcrecomp now;
- a compiler: clang and a linker for Android, or a code generator of our own;
- time and memory: on the PC (Ryzen 5 5600X, 11 at once) a full build takes about 4 minutes. Not measured on a Quest.

An Android app may load a library it made in its own folder, but not start a program from there: the compiler has to come in the
APK. To be tried before the screens are made, as this decides whether the first way is possible.
