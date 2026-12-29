# Moments that need care in VR

A running list, added to as we meet them. Each is first built as the game has it, as the baseline; what to do instead is decided
together later.

| Moment | Where | What is wrong in a headset | State |
|---|---|---|---|
| Waking in the pod | First level (`bsp_torrens`), the opening | The camera is moved by a first-person animation: it lies, turns and sits up by itself, uncomfortable to wear | Built (`viewer/blink.h`, `viewer/moments.h`): the first look is kept, still, with the head free, until the glass has come to rest (15 s); the eyes shut; the game goes through the rest 8 times as fast in the dark; they open as she stands. Her body and hands are not shown in it. It comes out of black over 1.5 s; the blink takes half a second, as where she will stand is known: the eyes open there while the game still hurries, and its interface is shown when it is done. The panel's Moving tab has the game's own way |
| Menus and films | Everywhere | A flat screen that hangs in the room; over the world it has no depth of its own, and what is behind it can be nearer than it is | Baseline: 2.4 m ahead, 62 degrees across, comes round when one has turned away. Prompts and subtitles may want to be nearer the middle |
| Any camera turn that is not the head's | Everywhere | The game's camera is taken whole, so the stick's pitch and an animation's roll tilt the world | Gone while the player has control: the view is ours, level. Scripted cameras are still taken whole |
| Getting dressed | First level, the locker with her name on it in the crew's room, (31.1, 9.0) | The same: the camera is animated | Built: her own eyes and the player's hands are kept as the locker opens, they shut once its door rests (or after 3 s), and open as she stands there dressed. Opening it by hand would go well with it |
| What can be used | Everywhere | What the eyes look at glows, has its prompt in the middle of the picture, and gets the button | Built: a hand points at it instead, either of them ("Two hands to point with" below). Orange: point, and press A, or X with the left. Blue: take it with a grip (`viewer/glow.h`: all of its light at once, then down to half and back every 1.6 s for as long as the hand points; for orange a faint ray goes from the hand to it, a layer of its own over the eyes; blue has none, it was in the way). Our choice of it (`own_view.c`) is one the game's own rays from her eyes meet too, within its 2.5 m: nothing through a wall or from across the room, which once begun left her without hands and with the stick on the camera. What the game has nothing glow of (cupboards that can be searched, some terminals) our renderer lights (`light_up`). Run in the original game on the PC: from afar nothing is chosen, close by the cupboard is. The prompt is over the hand that points, and shows that hand's button; her health under the other. What takes her card has neither glow, prompt nor button: the card is the only way |
| The card | First level: the sign-in console by her locker. Every level: the emergency phones the game is saved at | A button starts an animation | Built (`viewer/card.h`), the console tried on the headset, the phones not yet: near a slot the card waits beside it, seen through; pointed at (within 18 degrees, no loose thing being straighter) it glows and a grip brings it to the hand, as with loose things; gripped it is solid, its handle in the fist wherever it was taken, and free; within 4 cm of the slot and about straight it is drawn onto the slot's line, and only what the hand does along that counts, with a light buzz; 7 cm out or 10 cm aside it is free again; let go it goes back. In whole (15 cm), the game's button is pressed for her and her own eyes are kept while its animation runs. It flies there from her chest, just behind what one sees, and back there when done or left behind. With cards by hand switched off, the button works as in the game |
| The shower | First level, a few rooms in | The water was not drawn; a button and an animation worked it | Built: the water is drawn (docs/RENDERER.md, "Particles"), and the button is pressed with a finger ("Buttons" below) |
| The radios, and tape recorders | One radio on the sofa of the first level, one over the first ladder of the second, 65 in all; 27 recorders with a log on them | The pad's A | Built: a radio's large key on top is pressed with a finger, for on and for off, and a recorder's PLAY ("Buttons" below) |
| The fence at the first ladder | Second level, below the ladder | Out of a finger's reach, and an animation pressed it | Built: she may step up to the floor's edge, and presses it with a finger ("Buttons" below) |
| Steps in the room | Everywhere | The eyes went and her body stayed: the two drifted apart for good | She follows (`viewer/first_person.h`): a lean of 15 cm is free, beyond that she is walked after the head, and wholly under it as the stick walks her; a wall or a table stops her, and the stick, but never the head: one can lean over it, and she comes after as soon as she can. A headset recentred moves nothing |
| Doorways | Everywhere | The eyes jolted as one crossed them: brushing the frame held her for a frame, and the eyes took that for a wall | Made gentle (`viewer/first_person.h`; at worst 3 cm between two frames where it was 11). On the headset, eight times through the first door: never over 1.2 cm. To be felt by someone |
| Her hands | Everywhere | None were shown | The game's own, to a little behind the wrist, where the controllers are; trigger and grip bend the fingers (`render/hand_rig.h`). While a scene has her: the game's own, on her arms, as it moves them, also with "Own body" off (until the dev room was made they were missing then); none in the pod |
| Walking | Everywhere | It went where the head looks | The debug panel's Moving tab: towards the head, the off hand or the primary one. A stick pushed within 15 degrees of straight goes straight (a bow-tie dead zone; the same tab) |
| Into the second level | The end of the first | It froze as it loaded | Built: the game's bounce light waited for a buffer that a step we leave out empties (QUEST.md) |
| Waking on the floor | The second level's start | The game holds her head: lying in smoke, two heavy blinks, then she gets up | Built: lying is kept still as first seen, the head and the player's own hands free (the suit's gloves), the game's own blinks in it; as she stirs the eyes shut, the game goes 8 times as fast, and they open once she stands (about 1.6 s) |
| The plank that gives way | The second level, soon after the first vent | 18 seconds with her head thrown about: she catches a pipe and hangs, falls 4 m onto a ledge, rolls off it and down, lies, gets up | Built (`viewer/fall.h`): she falls, lands and slides, with no blink. Below, "A fall". To be felt in the headset |
| The spacesuit's helmet | The second level | Fixed to the game's camera | Built: below, "The helmet" |
| Terminals with text | Every level | An animation takes her to the screen and a camera holds her there; the pad steps through the folders, B leaves | Built: no animation, her own eyes, and she can walk. Touch the screen to start it, or point at it and press that hand's button, A or X; one that is off (2 m off at most) already has the green ray and the cross on it, and no orange: pointing at it is the same before and after. Each hand has a ray and a cross of its own; they go as the hand comes near, and are gone at 12 cm. **Pointing does nothing**, neither with the ray nor with a finger before the glass: nothing lights up or changes until the button is pressed or the glass is touched (a finger that went too far off it used to begin something else). The right stick scrolls a page a hand is at, or it is dragged. 2.1 m away it goes out by itself. From 80 cm before the screen the eyes come down level with it, as in a crouch, and go up again 90 cm away; and where the game's walls stop her, within 1.5 m of it, the stick takes the eyes on, to 38 cm from it (`FirstPerson::screen`). The game's bar of buttons is hidden; its "Access terminal" stays, at the hand (`viewer/screen.h`, `terminal.c`) |

## What shines, and what it asks for

| Colour | What to do |
|---|---|
| Orange | Point at it and press A, or X with the left hand |
| Blue | Take hold of it with the grip |
| Violet | The same, and it goes into her pockets: bring it to her chest and let go |
| Green, a slow pulse | Touch it yourself. There is no other way: no A, and no prompt |

Blue is enough for a card reader: it is the card that shines. The renderer never lights an emergency phone orange either, with cards by hand on, whatever the game says of it. The pulse is there so that green need not be told from orange by its colour.

## Buttons

`viewer/touch_button.h`. From 1.1 m, or pointed at from 3 m, the button pulses, once in 2.4 s. A finger's tip within 15 cm of it: the first finger is
stretched out and the light holds still. The button goes in with the fingertip, clicks at 7 of its 9 mm (a short buzz; the light goes out for 3 s) and
comes back by itself; it has to be let out before it clicks again. Only what comes from its front pushes it, and the finger as drawn stops at it,
whether it can be pressed then or not (the fence's is done with at its first press), until the hand is 25 cm deep or 5 cm beside it.
The fence's stands behind a gutter: straight before it she can walk on over that, up to 42 cm from the box, as if the floor went on.
Pointing and pressing A instead does nothing but have it shine up once, with a faint buzz.

What moves is cut out of the game's own model as the level is loaded (`kButtons` in `level_renderer.cpp`: which model, where in it, how large). The game is told
of the press as it is of a finger on a terminal that is off. A new one needs its shape there, its record in `by_touch` and, if an animation comes with it,
its links in `terminal.c`.

A button of a strong colour of its own (the fence's is red) would be orange in the green light, so its red is held back as it shines.

To see one without the headset: in the running game the order `poke` (`poke 60`: only to 6 cm before it); else `viewer <level> --at ... --try-moves poke,-20 --live <a recording made there>`; `--try-button MILLIMETRES,GLOW`.

## Out of the dark

`viewer/veil.h`. The game fades its picture to and from black over films and loads; ours does what it does (`LiveFrame::shade`; it is a state and a
share at 0x415DF88). So the world is not seen between the two films before the pod, while it is still being put together. The pod itself
and what else is told with a blink keep their own ways in and out: the game's fades are not seen there.

After a load nothing is seen until she stands where she will. A save's first frame has her eyes 8 m under her feet, and the next ones have her
drop 0.36 m to the floor. Once she has been still for a quarter of a second (or after two) it opens, in 0.7 s.

## A fall

The plank over the hole in the floor, at (-111.5, 15.4, -34.2). `viewer/fall.h`: the eyes stay open, level and the player's own, the hands stay theirs, and she only ever goes along two straight lines, each at one speed, as it is the change of speed that is felt.

| Seconds after the plank | |
|---|---|
| 0 - 0.4 | She sees it go. Her last step goes on, slower and slower over half a second, until the head is over where the way down is clear |
| 0.4 - 1.5 | Straight down, at 5 m/s within a quarter of a second |
| 1.5 - 1.9 | She lands on the ledge, and her knees take it: 1.13 m |
| 2.4 - 5.7 | She slides, 6.6 m at 2.4 m/s, down the sloping floor under the slab to where the game will have her stand |
| 5.7 - 8.4 | She lies there, the eyes 0.55 m over the floor |
| 8.4 | She gets up, as out of a crouch |

The line of the slide was found in the level's own triangles (`--orders "solid X Y Z RADIUS FILE"` writes them): nothing is nearer to it than 46 cm. The game goes on with its own scene meanwhile, 18.5 seconds of it, 3.5 times as fast from the slide on, so that
she is on her feet there after 7.4; its camera and her body are not seen. If it is late she lies there for longer. The scene's sound is one recording of 20 seconds, and the times above go by its crashes: the loudest, 1.6 s in, as she lands; those from 2.8 to 3.6 on the
way; the one at 5.7 as she comes to rest. Half a second later it fades, as it would go on for 13 more over the game (`Fall::kEnds`), and she gasps. What she held the game takes from her, as ever: a lit flare is lost.
With "Told with a blink" off in the debug panel it is the game's own.

## The helmet

It is fixed to the head. For a while it had a little freedom of its own (2 degrees, 6 mm, then taken along); that did not feel right in the headset. Its parts
(`LevelRenderer::helmets`: placements named `HELMETS\`, not an NPC's, within 0.6 m of the game's eye) are where the game has them before its own camera as nothing shakes that: its animations and its
breathing (2 mm) are left out. They are gone as the game hides them. No lamp has their shadow: they would be in the way of all light. A suit's helmet is lit by its window instead (RENDERER.md, "The visor"). Gas masks go the same way.

A suit's helmet is open at the neck, 52 degrees below straight ahead, and a headset sees past that. It is closed with black there, along the edge as the eyes see it (`render/visor.cpp`).
Its shell is a band about the opening, some 18 degrees wide; past that, in the upper corners and over the brow, there is nothing of it either. All round, from the middle of the band outwards, black lies right behind the shell.

## The documents

The end of the first level. As soon as the game would have them taken, any of the three folders on the desk is a loose thing like another: blue, taken
with the grip, from as far. Whatever hand has it cannot let go of it. A second later the game is told that they were used (`by_touch`, record 0xCC3A9A6A), and
goes black in two seconds by itself. It hides its own; the one in the hand stays. There is no prompt and no A. Until then they cannot be taken.

## Two hands to point with

`viewer/use_hands.h`, `own_view.c`. Either hand points at what is orange, with a ray of its own, and has its own button: A for the right, X for the left. The game knows of
one thing at a time, so one hand has it: the one that points at something; if both do, the one that had it, unless the other is truer by about 7 degrees or its button is
pressed. X is passed on as A only while the left hand has something; else it is the game's own X.

## Keypads

`viewer/keypad.h`, `keypad_step` in `terminal.c`. The numbers of a door's keypad pulse green, all together, until the first one is pressed; after that this one stays dark until the level is loaded again. It is ready for the code as she comes within 1.4 m of it. The finger stretches out from 32 cm before the keys, and up to 7 cm beside them. Each is
pressed with a finger where it is seen, with a buzz and the game's own sound, and only the one pressed lights up. Her own eyes and steps are kept. A wrong code can be tried again at once; walking away
(1.75 m) ends it. The keypad has no prompt and no A.

The right code opens the door even if Ripley has not found it yet. The original refuses her the keypad until she has.

Tried in the original game on the PC, at the second level's first one: a wrong code, the right one, and walking off half way. Those that take a card are not changed.

## Before a terminal

Within 1.5 m of its screen (`FirstPerson::before_screen`) nothing that she stands against is felt. The eyes go where the head and the stick take them, by the
stick no nearer than 38 cm to the glass; her body comes after them as well as the desk and the chair let it, and what shoves it about does not move them.
Away from the screen it catches up.

## Loose things

Cups, bottles, pens, toys, books, the nodding bird: a hand near one (10 cm from its box), or pointing at it from within 2 m with nothing between it
and the eyes, has it glow blue; the grip takes it, from afar it flies to the hand (a tenth to a fifth of a second); letting go drops or throws it as the hand went. It is `viewer/things.h`, against the level's own triangles
(`LevelRenderer::solid_near`), not the game's physics: of the 240 props in the first level's `_PROPS_\PHYSICS`, the game had given 10 a body that can
move as she signs in (the bird's four are pinned to its animation). So the game does not know that a thing was taken. What it hits makes no sound,
and it is where it was after the level is loaded again.

- Which: by the names of the game's folders (`LevelRenderer::find_loose`), no longer than 64 cm. What stands in one place is one thing. The bird nods on in the hand.
- A thing is a box. What a line from its middle to one of 26 points of its skin meets, that point is behind: so its middle is always somewhere free,
  and nothing goes through a wall. Let go beyond a wall, it is on the eyes' side of it.
- What was lying on a thing that is taken stays in the air; two things pass through one another where both have been taken.
- `viewer ... --live <file> --live-at <n> --at <eye> --try-thing NODDINGBIRD,throw` has a hand do it, `near`, `held`, `far` and `drop` likewise; `,left` for the other hand.

## What she takes along

Scrap, batteries, flares, ammunition: small things that the game has her point at and press a button for. They shine violet for a hand and are taken like any loose thing.
Let go of at her chest (within 16 cm of a place 38 cm under the eyes) a thing is hers: the hand feels it come there, a strong buzz of a tenth of a second, and it pulses in the same violet for as long as it is there, and then the game is told that it
was used, which puts it in her pockets. Let go of anywhere else it falls, and can be picked up again. What the game does not take is where it was after 1.5 seconds.

**How that is taught** (`viewer/stash.h`). With the first of them in the hand, a flare aside: violet sparks, hard slivers with a white tip, fly off it in bursts and are drawn to an angular violet frame at her chest, 38 cm under the eyes and 14 before them. That beats as what lies about
does, and is brighter and closes in as the hand comes near; the thing itself beats faintly with it. After four seconds in the hand there are words beside it, too, "STASH AT CHEST"; at the chest they are "LET GO" (at once if there were
words before, else after 0.8 s: who is quick sees none). Let go of elsewhere, it is told anew with the next. Once anything was put away there, a flare as well, it is not told again: kept with the viewer's own
settings (`--knows-stash`). "Teach the chest" in the debug menu has it back, or off. On the PC: "put" to where some lie, "flare take back 9"; "nod -60" has the pictures look down.

The game names the six nearest of them (`LiveFrame::pickups`: their icon is the same one, REQUIRED_ASSETS\PICKUPS\PICKUP_COMMON); the renderer looks for what is seen there
(`LevelRenderer::pickup_at`); and what is found is told back (`LiveHead::picks`), so only that has no prompt and no button. An icon with nothing to be seen at it stays as the game has it.

Most of them are in no file of the level: the game makes them as it goes. The renderer has a few unseen places of each kind for that (`add_spares`).

## Flares

The game shows a flare at a hand of its own, lights it with X and drops it where she stands when she takes something else. Here flares are **things of ours** (`viewer/flares.h`, since 2026-12-28): capped, struck
(3 s), burning (till 120 s), out; in a hand, on their way, or lying. The game keeps count of those in her pockets and hands them out, and is told what its world has to know:

| what happens | what the game does |
| --- | --- |
| one is chosen on its wheel | puts one into her hand. It is taken out of it at once, still counted, and one of ours comes to the player's |
| struck, or let go of unlit | counts one fewer (`ASK_SPEND`) |
| one burns in a hand, either or both | others see a light where she is (`LiveHead::flares`, 2) |
| one has come to rest, burning | has its own lie there, unseen, for as long as ours burns (`ASK_LAY`): what others come to look for, and its sound |
| that one is taken again | its own is ended (`ASK_END`) |
| an unlit one is put away at her chest | counts one more, if it did not count it still |

So nothing waits for the game's own model, nothing is struck twice, **each hand can hold a burning one**, and the game's own flare never burns in her hand. Fire and light are ours as well (`render/flare_fire.h`). Time is the
game's: they stand still while it does. If a scene of the game's takes her hands, what burns falls and what does not goes into her pockets. One that is out can still be held; let go of, it is gone 5 s later.

Its sounds are the game's, by name, at the ears (`Flares::sounds`): `Play_WPN_Flare_Burn_First_Spark` while it is struck, then `Play_WPN_FLARE_Ignite_B` once, and `Play_Flare_Held` and `Play_WPN_Flare_Hold_metal_Debris` for as
long as any hand has one that burns; `Play_Flare_Throw` as one is let go of. `Play_Flare_Burn`, where one lies, is played by the game's own there. That all of them begin, once each and in that order, was seen in the list of what plays
(`ISO_SOUNDS=1`), though the game's held flare, whose script loads them, is put away by then.

A thing lies once it has been within 2 cm of where it is for a second, though it trembles (`Things::fall`): one dropped between two others hopped by millimetres for ever, in some 5% of 900 pits tried, and a flare there would never
have been told to the game.

Seen on the PC (2026-12-28): one in each hand, both burning; the count right after each step; the number for her light 5, and -1 once both are let go of; the game's own within a millimetre of ours, for three that were dropped, one of
them after it had been taken up again. The game's own flare, the old way, gives the same number at the same times. Not seen: anybody who comes for one; there was nobody at that place.

**The old way** is there behind `--game-flares` ("Ours" off, on the debug menu's "Carrying" page; it changes once no flare is about): the game's own flare, seen where the player's hand has it (`Moments::give`, `flare`, `burning`).
What follows is true of both, but for what is said of the game's own flare in her hand and in the world.

- It comes to the right hand, or to the left one if that is busy, its burning end on the thumb's side. It stays there without a grip until it has been gripped once; from then on it is let go of
  like any other thing.
- That hand's trigger lights it. The triggers do nothing in the game meanwhile. A short buzz says that it burns.
- Let go of while it burns, it flies as the hand moved, falls and lies like any loose thing, and can be picked up and thrown again until it has burnt down. The game has its own thrown flare
  in the world all the while, begun with that place and that speed, so that whoever looks for one finds it. It is not seen: its light, haze and sparks are, at ours (`Moments::burning`). The first
  version went over to the game's flare as that appeared, a few frames late and from where the hand had been: it was seen to jump. Picked up again, it is
  in her hand for the game, too, and burns for what was left of its two minutes. The game strikes it anew then, dim for three seconds; what is seen meanwhile is the fire it had (`was_fire_`). Only one can burn in her hands at a time; the other hand may have an unlit one.
- As it is lit its cap flies off the burning end and lies about, a loose thing as others are (the last three stay). In the game her other hand takes it off, in an animation that is not seen here.
- Let go of unlit, it is a thing like any other, thrown or dropped. The game no longer counts it. Only at her chest does it go back into her pockets.
- Whichever way it is taken it turns, the shortest way, into the one grip that was set by hand for it (`Grip::only`), also if that is worked out only once it is held.
- The other hand can take it out of the first, lit or not. Tossed up and caught it is taken again like any that burns, whether the game has its own in the world by then or not.
- An unlit flare glows violet as a hand points at it, a burning one blue: that one cannot be put away. As one goes to her chest the game's `UI_Collect` is heard, which it plays for its own.
- What goes into her pockets (violet) pulses slowly and dimly where it lies, from 7 m on, brighter from 4 (`viewer/glow.h`, `Call`): "Pulse" in the debug menu.
- One of those picked up again is hers once it is lit, or brought to her chest. A save loaded takes away those that lie about.
- X does nothing in the game while it has a flare in her hand: it would light it or have it aimed and put down by the game's own arms, behind the hand's back.
- One picked up from the world is lit by the same trigger: it becomes hers, is put into her hand by the game, and takes the place of the one that was picked up.

How it is held was set by hand (`Grips::kAuthored`), as is worth it for what is held often or looked at closely. The fingers' last joints lie along it and the thumb is folded over them; one
entry serves both hands, bare and gloved. Measured with the bare hand's skin, not its bones: nowhere more than 2 mm in the flare. (The bones alone said it was clear when it was not.) All other
things are held as worked out ("How a thing sits in the hand").

The debug menu's "Carrying" page has "Flares, in the hand": off, and all is the game's again; and a button that puts one more into her hand. `--orders`: "give flare" (or "give flare left"), "strike left", "flare both 24" (both hands before her, for what those two put there; the left one lets go 4 s after the right), "flare" (lit and thrown), "flare unlit" (thrown as it is), "flare back"

A flare that is held unlit has "RT IGNITE" (LT in the left hand) beside it, drawn by us (`viewer/hint.h`), until one has ever been lit, whichever way: that is kept with the viewer's own settings (`--knows-flares`), as the game's saves have
no room of ours. "Hint" in the debug menu has it back. The game's own words for its own buttons are put away while the player's hand has the flare.

## The wheel

What she carries is chosen at the hand (`viewer/wheel.h`): **B held is the right hand's, Y the left hand's**. The game's own wheel, its ring alone, hangs 45 cm before that hand, 16 cm from its middle to the things in it, square to the
way the hand points, so that the wrist turns as far to each side. The hand points; where its ray meets the wheel is a small cross. **The button let go of on a thing puts it into that hand. The grip closed does the same** and so ends in holding it as ever. In the middle nothing
happens, and nothing is lit there: what is lit is always what letting go would take. A thing is pointed at by its direction, from a little under half way out, so the cross need not be on it.

- Nothing is behind it, not even as it opens. The game lays a dark, lines and a frame over its whole picture, beginning in the same frame as the wheel. From before the game is told of the button until its wheel has faded, only
  the wheel's own picture goes onto the finished one (`runtime/wheel_alone.h`), and the wheel is shown only once two whole frames had it so: the headset may still have the picture before the last. That is some 60 ms later than the
  first it could be seen.
- It stays where it was opened, in the room: she walks and turns by the sticks and has it with her. If the player walks, it comes along once the head is 20 cm off.
- It is the game's: we work its pad (B, and the ray's way as the left stick) and look at its picture. The choice is held for 0.1 s after the button, for the game to have seen it.
- Y for less than 0.15 s is her torch as ever. Where she is not in control (a terminal, a menu, a film) both are the game's buttons.
- A hand that holds something from the level cannot open it. A flare chosen for the other hand goes over to that one.
- Without a grip a chosen flare stays in the hand, until there has been one.
- Only flares are seen in the hand so far. Other things are chosen as well, but are then the game's own to show and to use.

"The wheel" on the debug menu's "Carrying" page: "At the hand" off gives the game's own on its screen; "Its ray" hides the ray and leaves the cross; "Faces the hand" off turns it to the eyes. `--orders`: "wheel right 0", "wheel left 90 grip", "wheel right 90 back" (points there, then to the
middle), "wheel right middle", with the seconds after it.
(brought to her chest), "flare take" (the nearest that lies about is picked up first), "flare 20" (held for so long; goes with the others), "flare toss", "flare quick" (tossed up and caught, the second at once), "flare pass" (to the left hand), "flare take wrong" (with the hand upside down), "flare tilt" and "flare over" (turned on its side, or upside down, once it burns), and "shot NAME" for a picture of both eyes as it goes on.

## Levers

A lever's bar shines blue all the while it can be used (see What has to be found). A hand at it (15 cm), or one that points at it from no farther than 90 cm, takes it with a grip. It goes with the hand about its hinge, with a tick every 15 degrees;
the hand is seen round the bar wherever the real one is. Let go of early it goes back by itself. 43 degrees before its end it is pulled, and goes the rest alone, as a wrist does not: the hand feels it, and the game is told that the thing was used (`src/viewer/lever.h`).
A hand feels it, too, as it comes within reach of a lever or a door, as it takes hold, every 15 degrees, and at a door's stop. And it is heard, by recordings that are played
as it goes (`src/viewer/creak.h`; where they are from: `src/viewer/sounds/README.md`; the game's own for its animation of the same are whole ones, a second and more long, and did not go with a hand): nothing is heard
while nothing moves, and the faster the louder and a little higher. A lever is one short recording: its middle goes on by grains for as long as it moves, its end is the blow at the lever's; the generator's bar is the same, lower. Only a door clicks as a hand takes it. A
locker's door runs through longer ones, another for each move, and strikes its stop as hard as it was thrown. Sounds made by calculation came first and were far off. They go to a stream of the viewer's own beside the game's sound
(`hand_sounds.h`), so the game's volume settings do not reach them yet. "Creaks" on the panel's page Hands, `--no-creaks`; "How loud" there, `--creak-loud`, 0.4 of the recordings' own unless it is set.

The lockers for a space suit have one: CLOSE at the top, OPEN at the bottom. It is two half bars on one hinge, one for each bay, and only one of them is asked for: the one on the side of the door that this pull opens
(in a suit the bay that has none, else the one that has). That half alone shines, is taken and moves. Getting out of a suit takes two steps, as it does in the game's own animation: the lever down lets go the door on the side where no suit hangs, which springs
ajar by 3 degrees, the middle of its free edge shining, as it has no handle; and that is swung open, taken anywhere along that edge (`src/viewer/swing.h`). It goes with the hand and swings on with the speed it had when it is let go: thrown, all the way to its stop. Past 46 degrees, once it has slowed down (1.6 s at most), the game is told. Whoever walks off (3.5 m)
finds both as they were. Getting into one is the lever alone still: not reached yet. The game's own go at it (a camera of its own for 4.5 seconds as she gets out of the suit, 13 and more as she gets into
one; black; and she stands there) is not seen: the eyes shut as the lever is down, the game hurries through it, and they open 0.9 seconds later,
once she stands before it again (she is herself 0.8 seconds before that, over a floor she has not come to yet, and in the black). The locker cannot be used again after that, so its lever is at rest.

## Generators

The generators in walls (`AYZ\CONTROLS\WALL_GENERATOR`, five in all: three in the second level, one each in the shopping centre and the nest). The game asks for A again and again for each of three strokes of a
short lever, by a camera and an animation, and ends with one of her pressing the yellow button. Here a hand does all of it (`src/viewer/pump.h`), and she stands and looks as she likes:

- The bar shines blue, as all levers; not while it is held. A hand takes it with a grip and pulls it down, 55 degrees, about 9 cm at the hand.
- It is held one way: a fist from the front, as she has it in the game, the back of the hand to the eyes, the fingers over the bar and round behind it, the thumb closed under it. Fitted to the skin of her
  hands in the slot as it is (17 mm over the bar, 27 behind it). The left hand has it a little aslant, so that its arm comes from the left. A hand behind the wall, or with its palm to the eyes, takes nothing.
- It goes with the hand, as fast as that goes, with a light tick every 6 degrees and a strong one at the end. (A heavy bar that came after the hand at its own pace was tried in the headset and dropped: it did
  not follow the hand, a quick pull tore the hand off it, and it was too slow.) A stroke counts however hard it is pulled; the hand as drawn stays on the bar until the real one is 60 cm off.
- It pulls again only from near its rest (a tick says so). Let go it springs back up. Strokes are not lost by letting go or walking off.
- Each stroke lights one of the three amber lamps and is heard, by the game's own script. The next lamp blinks as long as nobody pulls, and shows how far a stroke is while somebody does.
- After the third the bar hangs loose and shines no more, and the yellow button is one for a finger (see Buttons), in green. Pressed before that it clicks for nothing, and the bar shines up.
- The green lamp beside the button, which flickers to be seen from across the room, goes dark once a hand has the lever.

The script (`tools/recomp/runtime/terminal.c`): being used counts as a stroke in the generator's own counter of three, and makes it usable again; once more after the third does what her pressing the button began and ended with.
How many are done is never kept by us: it is how many lamps the game has lit. Without hands (a pad alone) A does the same, four times. That the bar goes 55 degrees is taken from its slot (its lower edge meets the bar at 54), not from the game's animation.

**Two more with the same lever.** The generator that stands on the floor (`AYZ\_PROPS_\INTERACTIVE\GENERIC\POWER_GENERATOR_CONTROL`; in `eng_reactorcore`, `hab_corporatepent`, `sci_hospitallower`) has a script of its own that does the same, and is used the same. A door with that lever
(`DOOR_MECHANISM`, its second one) opens by one pull, and has no lamps or button; where a panel is before the lever, that has to be cut away first. Both tried in the dev room on the PC, not in the game's own levels yet.

For tests: `--orders "lever"` (or `"lever left"`) near one does a stroke, `poke` presses the button.

## Ladders

`viewer/ladder.h`. The rungs before her pulse blue. A hand that closes on one stays there in the world, and whatever it then does in the room moves the player the other way: pull down to go up.

- **Two hands on rungs**: the one that gripped last has the player. The other only holds on, is seen on its rung, and takes over from where it then is as the first lets go, so nothing jumps. That is what Meta's
  and Unity's own climbing do by default; the mean of both, the other way in use, moves the player by half of what each hand does. More than 0.6 m from its rung the second hand has let go.
- **How it is held** (`viewer/rung_grip.h`): the rungs are bars of 57 by 60 mm with cut corners, too thick for a fist. Three ways of holding one (the palm before it, over its edge, on top of it) were fitted to the skin of her
  hands, as the flare's grip was: 0.7 mm of a hand at most is in the rung at the size it has in play, under 3 mm at any size there is. The nearest to how the hand points is taken, or the same from below; as the arm comes down
  it goes on to the next. Onto the rung and off it takes 90 ms. The thumb lies along the bar: hers does not reach under it.
- **An open hand stops** at rungs and rails: it is seen before them (or just over or under a rung), wherever the real one is. Between two rungs it goes through. "Stops a hand" on the panel's Moving tab, `--no-solid-ladders`.
- **Letting go**, anywhere but at the top: she falls, by the game's own rules, until the floor. A rung can be caught on the way.
- **At the top**, from the eyes 0.35 m over the upper floor on, the place to step to is shown (docs/RENDERER.md, "The place to step to"): both hands let go, and it is a step up there behind a blink of half a second; or, by choice, a shift: the eyes go there in a straight line at 6 m/s, about 0.3 s, open.
  The choice is on the panel's Moving tab (`--ladder-shift`). For the settings that a player will see: **Ladder Teleport: Shift | Blink**.
  The place is looked for in the level's own triangles, 0.6 to 1.4 m beyond the rungs: a floor, room for a body, best with room to stand; else she lands crouched.
- **From up there**: a hand points at its top from up to 1.9 m, or is at its rails, and grips. A blink, with either choice, as one is turned round, and she hangs on its uppermost rung, facing it. Let go of at once, it is the step back up.
- The head is stopped at the rungs, at the floor and under a ceiling; it is not stopped by what else hangs about a ladder.
- It clanks as the game's own do, for each hand and each rung's height of her feet.

On the game's button as before, an animation: three ladders whose use a script waits for (one of `eng_towplatform`, two of `sci_androidlab`, and one there that is as high as one of them), and two that have no top piece, by which the
others are known. "Hand over hand" on the panel's Moving tab (`--no-ladders`) gives all of them back to it.

Tried in the running game on the PC with hands moved by the program (`--orders "climb up both"`, `"climb top 2.4"`): the 6 m ladder of `hab_airport`, up, over the top, back on from there, down, and dropped from 2.7 m. Not yet by a person.

## Vents

`viewer/crawl.h`. As on a ladder: a hand that has gripped stays where it is in the world, and what it does in the room moves the player the other way. A first version; not yet tried by a person.

- **Before one that is open**, from 2.4 m on, two blue hands pulse on its front's edge, 0.38 m apart: where hers go. Grip there (anywhere on the edge, 0.42 m to either side), pull, and she is over the edge and in. The front is found in
  the level's own triangles; the openings by the 25 leaves of their iris, whose x points out into the room.
- **In it** a hand takes hold of the floor, up to 0.14 m over it, and lies flat there as long as it holds. The first time two blue hands lie on the floor ahead, one after the other, till both hands did it once; that is kept with the settings
  ("Show the floor" on the panel brings them back). They are only shown where the floor is even and wholly in sight.
- **The game's walls hold her**: a pull is a step of her ordinary walk, 3 m/s at most. Only the hand that gripped last pulls; the other holds on, and takes over from where it then is. Turning goes by the stick, as elsewhere.
- **Her head stays in**: 14 cm about the middle between the eyes nothing solid comes, roof or side; who leans or stands up further sees the vent stand still about them. Pressing on the floor lifts the eyes by 10 cm at most. They are 0.62 m
  over the floor however tall one is or sits ("Eyes in one"; `--eyes-crawling`).
- **The stick** neither takes her in nor moves her in there, but does take her away from the front. "Stick too" (`--crawl-stick`) lets it do both.
- **How the hands lie** (`viewer/crawl_grip.h`): each finger is bent joint by joint, for the skin of her hands, to a flat floor and to the front's edge, a box with a round bar 10 cm thick before it.
- An open hand stops at the floor. A grip is felt, and heard as a ladder's rung or step: stand-ins, a vent has sounds of its own that are not looked for yet.

On the panel's Places page, Vents: "Pulled along" (`--crawl`; off since 2026-12-29, after it was tried on the headset: she walks in, up a slope and down it, by the stick), "Stick too", "Show the floor", "Eyes in one". Open: no momentum after letting go; vents in floors; what others hear of it.

Tried in the running game on the PC with hands moved by the program (`--orders "crawl 240 5"`: which way, how many pulls; `push`: pressing on the floor): into the second level's first vent, along its duct both ways, against its ends, and out
again. 0.45 m a pull, the eyes 0.61 to 0.73 m over the floor.

## What has to be found

What the way on hangs on, and is worked by hand, shines from afar and not only when a hand points at it (`viewer/glow.h`, `Cue`): in the colour of what it is, not half as bright across the room,
brighter from 1.6 m of a hand on, full at 30 cm, and never out until it is taken. It beats all the while, at the hand too and a little faster there, down to 40% and back: what only shines could be a lamp. Only the part to take shines: a handle, not its door; where there is none, a soft spot at the middle of the edge to pull. The game says what can be used up to 6 m off. So far: the suit
lockers' lever and door. For whatever comes next (levers, braces, wheels, handles) this is the rule. What there is a choice of (loose things, what is only looked at) glows when pointed at, as before.

## How a thing sits in the hand

Nobody posed a hand for the 176 kinds of props: `viewer/grips.h` works it out from each one's own triangles, once, beside the game and the nearest thing
first; what is taken comes into the hand in about a tenth of a second. Before it is worked out a thing is held as it lay, its nearest side at the palm.

- What is tried: a fist round it (`wrap`), wherever along it, it is thin enough: a bottle by its neck, a wrench by its bar; a fist round a bar at its side with
  room behind it (`handle`); from over its end (`over`); by an edge, the thumb on one face and the fingers on the other (`edge`: books); on the
  flat hand (`flat`: what is too big for the rest); between the tips (`tips`: a spoon). Each at several places and angles, either way up.
- For each the thing is brought to the palm, then each finger closes joint by joint until it meets the thing; the thumb also swings across (`HandPose::across`).
- What counts: how many fingers touch, that they press against each other, that nothing is inside the thing, that its middle is near the hand. Up to ten
  that differ are kept, for each hand.
- What stands is held upright, its top to the thumb, never upside down; by its middle (a bottle's neck costs less), but for a real handle. By name: wrenches,
  hammers and the like are held by the bar, their head past the thumb and their flat in line with the knuckles (`tool`); the joystick by its stick.
- Which it is, of those: the one nearest to how the hand came to it, a good one before a poor one (`Grips::nearest`).
- `viewer ... --try-grips <folder>` pictures the best for every thing of the level; with `ISO_GRIPS=1` it prints what each way came to.

## How large her hands are

The game's props are made for its screen: a beer can is 82 x 180 mm, about 1.3 times a real one. Its hands are not: 84 mm from the middle knuckle to
the tip, small for a hand. So they are drawn 1.2 times as large (`Comfort::hand_size`, in the panel), about the grip, and grips are worked out for that size.

## How a hand sits on a controller

OpenXR's grip has its axis along the handle and the knuckles at right angles to it. No fist is like that: the handle leans ahead. Her hands are tipped
back about the grip by 25 degrees (`Comfort::hand_lean`, in the panel), judged by the headset's own picture of the hand. What she holds goes with them.

## The second level: what is coming

Read from the level's scripts and from the original as it runs (its table of what can be used: 358 records as the level starts, some of them for the
missions that come back here later). Nothing past the first room has been played in ours. "How" is a proposal, not decided.

| What | How many | In the game | How, in VR |
|---|---|---|---|
| Small things to pick up | 75 | Held button | Violet, by the grip, as loose things; let go at the chest to keep it (see What she takes along). With full pockets the game offers none, and none shines |
| Generators in walls | 5 | A again and again, an animation | Blue: their lever, three strokes; then a finger on the button (see Generators) |
| Levers, one and two hands | 7 | A button, an animation | Blue: take hold and pull; at its end the game is told. A camera animation goes away with it |
| Braces on doors | 4 | Animation, with a tool | Blue at the brace: grip and turn. Until then orange, with a blink |
| Vents in walls and floors | 9 and 4 | Animated in and out, then crawling | Orange and a blink to go in and out. Crawling is hers already; the eyes' height has to follow, whether one sits or stands |
| **Done: vents in walls** | | | By hand, first version: above, "Vents". With "Pulled along" off, as it is unless set, she walks in, and out, like through any door (docs/SCENE.md). The way into vents in floors is still the game's animation |
| **Done: ladders** | | | Hand over hand: below, "Ladders" |
| Lifts, wall switches, the transit's call boxes | 8, 3, 2 | A button, some with an animation | Green, by finger, as the shower's |
| Keypads | 2 | A screen of its own, by pad | Built: green, by finger, on the keys ("Keypads" below) |
| Panels to cut | not counted | A tool, traced with the stick | Later, with the tool itself: the hand draws the line |
| Containers | 9 | Held button, an animation | Orange at first; then as a locker's door |
| Places to hide | 1 as it starts | Animation, a camera held inside, breath held | The hiding lockers' design (agreed); under desks the head goes in by itself |
| Suit lockers | 4, two in the first room | An animation | Blue: their lever, then their door (see Levers) |
| Recorders, ID tags, blueprints | 5, 2, 4 | A button | Blue, brought to the eyes or simply kept; then as now |
| Emergency phones, terminals | 8, 4 | | Built, as in the first level |

Scenes that take the camera, by their names in the scripts: `m04_scene01` (and `_plank`), `m04_s02` (its two voices), `m04_sc07_pushbutton` and `m04_sc07_attack`,
`M04_LIFT_MALE` and `_FEMALE`, `m04_cutscene_transition`, films 11 and 12. The attack is the one that throws the view about: the eyes should stay hers, with
the head free. The rest: the first look kept, a blink, and what cannot be kept still in the dark.

People and what they bring: others who walk and talk, and weapons in hand (pistol, shotgun, flares, a wrench): aiming by the hand, loading, and a place on
the body for each. This is the largest piece.

### Not drawn yet

| What | Placed there | Placed in the first level |
|---|---|---|
| Marks of blood, acid and burns (30) | 1314 | 81 |
| What bends the light: some panes, puddles (43) | 264 | 31 |
| Boxes of frost, wet or grime on surfaces (51) | 218 | none |
| Ribbons: sparks, cables of light (13) | 209 | 23 |
| Light painted round small lamps (61) | 57 | 51 |
| Water that lies there (53) | 17 | 1 |

(What is placed is not all shown: marks, for one, wait for something to happen.) Fog and shafts of light are drawn since: RENDERER.md, "Fog and beams of light".

## Beginning at a level

The debug panel's Levels tab (`src/viewer/levels.h`, `tools/recomp/runtime/jump.c`): those levels that are on the headset, each at a start its developers left in it. "With its opening scene" off: the scene runs all the
same, faster and behind shut eyes, until she is herself, so that what it does to the game is done. A film in it is ended the game's own way, A held for the player. The game saves at such a start, so from the first jump on it is given a copy of the saves (`<saves>.jump`), and the
real ones are left as they are until the app is started again. The level begins at its first checkpoint, and as soon as its starts are there the one asked for is chosen, as the game's own menu for them does.
