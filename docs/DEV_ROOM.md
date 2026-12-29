# The dev room

One room with one of each kind of thing the game lets her use, to work on them: the doors, levers and terminals, what she hides in, a duct with a vent at each end, a ladder, what
lies about to be picked up. She comes in with every weapon and tool, loaded, and with something of everything that things are made of.

It is a level of its own, made on your PC out of pieces of your copy's levels. Nothing of it is in this repository but the list of what stands where, and your copy is only read.

## Make it, and go there

    python tools/devroom/make.py "<the game's folder>"        # 45 s; the first time it also fetches .NET's SDK and CathodeLib to out/

It makes `out/devroom/over`, the level alone, laid over the game's data as the game runs, and `out/devroom/install`, your copy by links with the level in it, for the viewer:

    ISO_OVER=$PWD/out/devroom/over ISO_LIVE=<socket> tools/recomp/run_pc.sh "<the game's folder>" <folder of lifted.so> <seconds>
    build-xr/viewer --xr --game <folder of lifted.so> out/devroom/install

Then the debug panel, Levels:

| Entry | |
|---|---|
| Dev room | with our ways to use things |
| Dev room, vanilla | with the game's: its scripts as they are, all of it used by A, also what is done by hand elsewhere (generators, keypads, radios, terminals, vents) |

They are listed if the level is there. On the headset it belongs with the game's other levels, `share/data/data/env/production/bsp_torens` (318 MB); it loads there in 6.7 s (2026-12-28).

**To the entrance**, a button on the same page while she is in the room, puts her back at its entrance, out of wherever something has left her (`game_jump` with no level's name: another start of the one that is loaded, without loading it).
What has been used stays used until the room is loaded again. A reset without that was tried and given up (2026-12-29): the doors and the keypad went back, but a generator that had been finished did not count strokes again.

## To see how the game does it

- **Her arms** are drawn wherever the game's own camera has her, as it moves them.
- **Places, On a screen**: those scenes are shown on a flat screen 2.6 m ahead, with the game's camera, black about it, in place of moving the head. It works in every level.
  (`Session::submit_flat`: the same picture for both eyes, given to the headset as a quad. The game's prompts are where they are otherwise.)

## What does not work in it yet

(Names in a level that CathodeLib has saved are not in capitals, as those in the game's levels are. What looks for a script by name must not mind: for that reason only one flare could be held here at first.)

- **The rewire box**: pointed at and A does nothing. It is told of 0.6 m below its panel, and also with that made up for the game's rays do not meet it. Not known: whether it is so in the
  game's levels too.
- Only looked at, not used: the button door, the terminals, housed lever, tiny button, lift buttons, call box, sequence, save terminal, cage lever, record storage, keyboard, dial system, lift, self destruct module, tracker game, suit
  locker, floor vent, the vent to be cut open, the crates; the doors for cutting, hacking and with a brace; the keycard door with its card.

## The names

Everything has its name over it (Surfaces, Names, turns them off): large things' are read from across the room, small ones' from near. They are what to call things by, in tickets too.
They are the `label` and `tag` lines at the end of `room.txt`; `make.py` puts them beside the level as `labels.txt`, `viewer/labels.h` reads them, `render/labels.cpp` draws them.

Where, as she comes in, facing the doors:

| | |
|---|---|
| The row of doors before her, from her left | Keypad (the code is 1234), automatic, pull lever, turn lever, button, hacking, cutting, keycard, braced |
| The wall behind her | Rewire box, housed lever, tiny button, lift buttons, transit call box, interaction sequence, save terminal, wall generator, generator control, cage lever, record storage, Nostromo terminal, terminal, keyboard |
| Beyond the doors | The duct, with a vent at one end and one to be cut open at the other; dial system, internal lift, self destruct module, tracker mini game, ladder |
| The left wall | Two lockers, trolley, suit locker |
| Tables | What is picked up, the weapons and tools as they are found, the keycard; crates and cupboards to look through beside them |
| By the right wall | Floor vent |

## room.txt

A line a piece: which, from which level, where, and what is set on it. Its head says how. `as:<n>` takes the settings that the nth of them has in its level; what cannot be guessed
is best looked up there. After a change, `make.py` again.

- **Zones.** Pads, containers, cutting panels and rewire boxes begin as their zone is loaded (SCENE.md, "The pads of doors"): `zone room` puts what follows in one.
- **Pads** stand far apart, or one darkens the other's.
- **A duct** needs a `Logic_Vent_System` that knows its two vents; without it she is stopped inside.
- **Numbers.** The game makes a number of what a thing is in, and by such numbers our runtime knows what a finger works (`terminal.c`, `radios.h`: SCENE.md). So a piece's own is made of its
  name and which of them it is: the nth `Wall_Generator` in the list stays the nth. Put another of the same kind after the ones that are there. `ISO_USES=1` prints them all.

## What had to be done for it

- The name `BSP_Torens` is in the game's list of levels, with no level behind it. So no list has to be changed.
- The game ends if a level's `models_level.bin` is not one it came with. For this one level, by its name, our runtime takes that back (`jump_refused` in `jump.c`; `SEEN` in `lift.py`).
  Every other level is held to it as ever.
- Havok's files are written by CathodeLib as Windows has them, and Feral's build reads another form: `havok.py` makes the one into the other. `havok.py <game> check <level>` does it to a level
  that has both, and compares.
