# MU-TH-UR's console

The Torrens has a MU-TH-UR room like the Nostromo's, whole, behind a door without power: nobody gets in there in the original. Here the door opens, the wall
lights up, and the player can sit down, type a question, and is answered on her monitor. Nothing of the first level changes by it.

## The room

`tools/recomp/runtime/muthr.c`. The level's script (`world/commands.bin`) says that the door is without power and that ten fields of the wall are off, each in a value of
its own. They are set as the game reads the script, in memory; the player's files stay as they are. The monitor at the chair is a part without a film. It is told to the
app with the material of a running one, whose picture no part of this level shows, and from then on what it shows is ours (640 x 480, `src/scene/muthr_text.h`).

## The console

`src/viewer/mother.h`, `prompt_picture.h`. Within 1.4 m of the chair A sits the player down, behind a blink; B gets up, to where they stood. While seated a keyboard floats over the
monitor, for either hand's ray and trigger. The game hears of its menu alone meanwhile. A scene, a loaded save or another level ends it at once.

The debug panel's Levels tab has "To MU-TH-UR's console": from anywhere on the Torrens to beside the chair. The game takes her there by 0.3 m a step, so from the other end of the ship it is dark
for 4 to 5 seconds. Opened over the game's own menu, it waits until that is closed.

## What is heard

`src/viewer/mother_sound.*`, a stream of its own that is open only while someone is in the room. All of it is the game's: strokes out of `Play_Interact_Keyboard`, two recordings of
`Play_Nostromo_Mother_Approach` (as the player comes in; as she comes up), and one of `Play_Torrens_Bridge_Computer_04` while her words appear.

The app cannot carry them, so the PC's setup makes `keys.bin` out of the player's own copy: `tools/setup/mother.py`, in Python alone, in some seconds. It has a decoder for Wwise's Vorbis,
whose codebooks are in the game's program. By itself:

    python3 tools/setup/mother.py <the game's Linux version> [<its second depot>] keys.bin

## What she says

`src/mother/cards.txt` is all she knows, a sentence a line, each marked: from the game, from the film, from the fans' wiki, or made up here (birthdays, the menu, what is in the hold). It is read
on the headset, so a new sentence needs no build. `src/mother/mind.*` finds what fits:

1. A question that stands over a sentence (`? how old is the ship / when was the ship built`) is answered with it. That is most of what is asked: some 2650 wordings.
2. Else her language model, if there is one, picks from the ten sentences that fit best, or says that none does. Without it the words are looked for in all sentences, rare ones counting more, and the
   best one is the answer.
3. "He" and "she" are whoever was spoken of last ("who is kane", "how did he die"), and so is nobody at all ("how old?"). The `@ he` and `@ she` lines on top of the cards name the people.
4. What is classified she declines, and what she has nothing on she says so. The time is the headset's.

She thinks for 1.8 s before she says anything, and for 3.5 s if the model had to pick. The original does not hurry either. Over what she must not say she falters for 8 s, and only over that. That gives
her away, and so do her lists: ask her if the captain is an android, and she tells you who aboard is registered as human. One name is missing.

### The language model

It is a TinyBERT: two layers of 128, 18 MB. It can only judge, and makes no text. It is shown the question with one sentence at a time, and with the questions that are known for that sentence, and says how
well that answers it and whether it is a yes or a no. What she says is always a sentence of the cards, at most with "Affirmative." or "Negative." before it, so it can make nothing up. The ten are
found by their words, by the questions of the cards (`?`, and `~`: more of them, only for this), by those of `questions.txt` (the same, written by a language model), and by what the words mean to the
model (`Cards::near`).

With it come the words of the language, and so she sees through mistyped ones (`src/mother/spelling.*`): a key beside the right one, two in the wrong order, one too many or too few, a space too many or
none at all.

What it is good for are questions in the player's own words. Two lists of them, asked in this program on a PC. The 70 were written before the result was known and their answers judged by hand. The 122 are
those of `training_test.tsv` that are not the cards' own. They were at hand while this was made, though nothing was trained on them; "mistyped" is the same with about two mistakes in each.

| | 70: right, of 60 | declined, of 10 without an answer | 122: right, of 107 | mistyped | declined, of 15 | |
|---|---|---|---|---|---|---|
| without a model | 34 | 3 | | | | |
| TinyBERT | 48 | 8 | 75 | 61 | 14 | 18 MB |
| SmolLM2-360M, as it was here before | 54 | 10 | 83 | 52 (71 with the help for mistyped words) | 12 | 407 MB |

It was SmolLM2-360M at first, trained for the same task. That understands a little more, but as it came it took 2.3 to 5.8 s for an answer on the headset, with the game running, and as much memory as it is large.
The small one needs about 50 ms for a question on one thread of a PC. It has not been timed on the headset.

It is not in the players' zip. To add it, put [`model.bin` and `words.bin`](https://github.com/SputnikKaputtnik/standalone-isolation/releases/tag/mother-model-2) into the zip's folder `app/mother` before the
setup is started. It is in memory only while someone is seated. To make them yourself (some minutes on a graphics card), from
[cross-encoder/ms-marco-TinyBERT-L2-v2](https://huggingface.co/cross-encoder/ms-marco-TinyBERT-L2-v2):

    python3 tools/mother/train_model.py <its folder> <trained>
    python3 tools/mother/pack_model.py <its folder> <trained>/model.safetensors <trained>/questions.txt <out>

New sentences can be added without training it again (some were), but how well it picks those has not been measured.
