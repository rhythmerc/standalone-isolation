# Setting it up

The game is the player's own. Two ways to get it to the headset, both options:

1. **On the headset alone** (as open-ac does): sign in to Steam with a QR code approved on the phone, download the game's
   Linux version from Steam, recompile it there, play.
2. **From a PC** with the game installed: an installer there recompiles it and sends it over.

| Part | State |
|---|---|
| Sign in, ownership, download (`src/steam`, `iso_steam`) | built; not yet run against Steam |
| Stand-in for Steam's library (`tools/steam/standin.c`) | built; the game runs with it to its menu, original and lifted |
| Recompiling on the headset | not started: see below |
| Screens in the headset; the PC's installer | not started |

## Ownership

The original asks Steam when it starts. A headset has no Steam, so it is asked once, at setup, of the player's own account:

- `iso_steam owned <record>` asks for the keys of the game's depots. Steam gives those only to an account that owns them;
  refused, there is no record. A DLC counts when Steam gives its depot's key.
- `tools/steam/owned.c` asks a running Steam program on a PC instead.
- The record holds the app's number, the language and the DLC owned, and nothing about the account.
- The stand-in answers the game from it. No record: "Steam is not running", and the game leaves, as the original does.
- What the game saves to Steam's cloud, the stand-in keeps in a folder on the device.
- The sign-in's token is kept in the app's own folder, readable by its owner only (`iso_steam logout` forgets it). The
  program never sees a password.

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
