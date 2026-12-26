# Moments that need care in VR

A running list, added to as we meet them. Each is first built as the game has it, as the baseline; what to do instead is decided
together later.

| Moment | Where | What is wrong in a headset | State |
|---|---|---|---|
| Waking in the pod | First level (`bsp_torrens`), the opening | The camera is moved by a first-person animation: it lies, turns and sits up by itself, uncomfortable to wear | Built (`viewer/blink.h`, `viewer/moments.h`): the first look is kept, still, with the head free, until the glass has come to rest (15 s); the eyes shut; the game goes through the rest 8 times as fast in the dark; they open as she stands. Her body and hands are not shown in it. It comes out of black over 1.5 s; the blink takes half a second, as where she will stand is known: the eyes open there while the game still hurries, and its interface is shown when it is done. The panel's Moving tab has the game's own way |
| Menus and films | Everywhere | A flat screen that hangs in the room; over the world it has no depth of its own, and what is behind it can be nearer than it is | Baseline: 2.4 m ahead, 62 degrees across, comes round when one has turned away. Prompts and subtitles may want to be nearer the middle |
| Any camera turn that is not the head's | Everywhere | The game's camera is taken whole, so the stick's pitch and an animation's roll tilt the world | Gone while the player has control: the view is ours, level. Scripted cameras are still taken whole |
| Getting dressed | First level, the locker with her name on it in the crew's room, (31.1, 9.0) | The same: the camera is animated | Built: her own eyes and the player's hands are kept as the locker opens, they shut once its door rests (or after 3 s), and open as she stands there dressed. Opening it by hand would go well with it |
| What can be used | Everywhere | What the eyes look at glows, has its prompt in the middle of the picture, and gets the button | Built: the main hand (the right) points at it instead. Orange: point, and press A. Blue: take it with a grip (`viewer/glow.h`: all of its light at once, then down to half and back every 1.6 s for as long as the hand points; for orange a faint ray goes from the hand to it, a layer of its own over the eyes; blue has none, it was in the way). Our choice of it (`own_view.c`) is one the game's own rays from her eyes meet too, within its 2.5 m: nothing through a wall or from across the room, which once begun left her without hands and with the stick on the camera. What the game has nothing glow of (cupboards that can be searched, some terminals) our renderer lights (`light_up`). Run in the original game on the PC: from afar nothing is chosen, close by the cupboard is. The prompt is over that hand, her health under the other. What takes her card has neither glow, prompt nor button: the card is the only way |
| The card | First level: the sign-in console by her locker. Every level: the emergency phones the game is saved at | A button starts an animation | Built (`viewer/card.h`), the console tried on the headset, the phones not yet: near a slot the card waits beside it, seen through; pointed at (within 18 degrees, no loose thing being straighter) it glows and a grip brings it to the hand, as with loose things; gripped it is solid, its handle in the fist wherever it was taken, and free; within 4 cm of the slot and about straight it is drawn onto the slot's line, and only what the hand does along that counts, with a light buzz; 7 cm out or 10 cm aside it is free again; let go it goes back. In whole (15 cm), the game's button is pressed for her and her own eyes are kept while its animation runs. It flies there from her chest, just behind what one sees, and back there when done or left behind. With cards by hand switched off, the button works as in the game |
| The shower | First level, a few rooms in | The water was not drawn; a button and an animation worked it | Built: the water is drawn (docs/RENDERER.md, "Particles"), and the button is pressed with a finger ("Buttons" below) |
| Steps in the room | Everywhere | The eyes went and her body stayed: the two drifted apart for good | She follows (`viewer/first_person.h`): a lean of 15 cm is free, beyond that she is walked after the head, and wholly under it as the stick walks her; a wall or a table stops her, and the stick, but never the head: one can lean over it, and she comes after as soon as she can. A headset recentred moves nothing |
| Doorways | Everywhere | The eyes jolted as one crossed them: brushing the frame held her for a frame, and the eyes took that for a wall | Made gentle (`viewer/first_person.h`; at worst 3 cm between two frames where it was 11). On the headset, eight times through the first door: never over 1.2 cm. To be felt by someone |
| Her hands | Everywhere | None were shown | The game's own, to a little behind the wrist, where the controllers are; trigger and grip bend the fingers (`render/hand_rig.h`). While a scene has her: the game's own, on her arms, as it moves them; none in the pod |
| Walking | Everywhere | It went where the head looks | The debug panel's Moving tab: towards the head, the off hand or the primary one. A stick pushed within 15 degrees of straight goes straight (a bow-tie dead zone; the same tab) |
| Into the second level | The end of the first | It froze as it loaded | Built: the game's bounce light waited for a buffer that a step we leave out empties (QUEST.md) |
| Waking on the floor | The second level's start | The game holds her head: lying in smoke, two heavy blinks, then she gets up | Built: lying is kept still as first seen, the head free, the game's own blinks in it; as she stirs the eyes shut, the game goes 8 times as fast, and they open once she stands (about 1.6 s) |
| The spacesuit's helmet | The second level | Fixed to the game's camera | Built: below, "The helmet" |
| Terminals with text | Every level | An animation takes her to the screen and a camera holds her there; the pad steps through the folders, B leaves | Built: no animation, her own eyes, and she can walk. Touch the screen or press A to start it; one that is off (1.6 m off at most) already has the green ray and the cross on it, and no orange: pointing at it is the same before and after. The first finger points at whatever hand is at the screen; beyond 12 cm a faint green ray and a cursor of blocks on the film show where, and both go as the hand comes near. A (X for the left hand) or a tap clicks; what the ray is at shines or has a frame; a finger lights nothing but the key it presses. The right stick scrolls a page the hand is at, or it is dragged. 2.1 m away it goes out by itself. From 80 cm before the screen the eyes come down level with it, as in a crouch, and go up again 90 cm away; and where the game's walls stop her, within 1.5 m of it, the stick takes the eyes on, to 38 cm from it (`FirstPerson::screen`). The game's bar of buttons is hidden; its "Access terminal" stays, at the hand (`viewer/screen.h`, `terminal.c`) |

## What shines, and what it asks for

| Colour | What to do |
|---|---|
| Orange | Point at it and press A |
| Blue | Take hold of it with the grip |
| Violet | The same, and it goes into her pockets: bring it to her chest and let go |
| Green, a slow pulse | Touch it yourself. There is no other way: no A, and no prompt |

Blue is enough for a card reader: it is the card that shines. The renderer never lights an emergency phone orange either, with cards by hand on, whatever the game says of it. The pulse is there so that green need not be told from orange by its colour.

## Buttons

`viewer/touch_button.h`. From 1.1 m, or pointed at from 3 m, the button pulses, once in 2.4 s. A finger's tip within 15 cm of it: the first finger is
stretched out and the light holds still. The button goes in with the fingertip, clicks at 7 of its 9 mm (a short buzz; the light goes out for 3 s) and
comes back by itself; it has to be let out before it clicks again. Only what comes from its front pushes it, and the finger as drawn stops at it.
Pointing and pressing A instead does nothing but have it shine up once, with a faint buzz.

What moves is cut out of the game's own model as the level is loaded (`kButtons` in `level_renderer.cpp`: which model, where in it, how large). The game is told
of the press as it is of a finger on a terminal that is off. A new one needs its shape there, its record in `by_touch` and, if an animation comes with it,
its links in `terminal.c`.

To see one without the headset: `viewer <level> --at ... --try-moves poke,-20 --live <a recording made there>`; `--try-button MILLIMETRES,GLOW`.

## Out of the dark

`viewer/veil.h`. The game fades its picture to and from black over films and loads; ours does what it does (`LiveFrame::shade`; it is a state and a
share at 0x415DF88). So the world is not seen between the two films before the pod, while it is still being put together. The pod itself
and what else is told with a blink keep their own ways in and out: the game's fades are not seen there.

After a load nothing is seen until she stands where she will. A save's first frame has her eyes 8 m under her feet, and the next ones have her
drop 0.36 m to the floor. Once she has been still for a quarter of a second (or after two) it opens, in 0.7 s.

## The helmet

It is fixed to the head. For a while it had a little freedom of its own (2 degrees, 6 mm, then taken along); that did not feel right in the headset. Its parts
(`LevelRenderer::helmets`: placements named `HELMETS\`, not an NPC's, within 0.6 m of the game's eye) are where the game has them before its own camera as nothing shakes that: its animations and its
breathing (2 mm) are left out. They are gone as the game hides them. No lamp has their shadow: they would be in the way of all light. Gas masks go the same way.

A suit's helmet is open at the neck, 52 degrees below straight ahead, and a headset sees past that. It is closed with black there, along the edge as the eyes see it (`render/visor.cpp`).

## The documents

The end of the first level. As soon as the game would have them taken, any of the three folders on the desk is a loose thing like another: blue, taken
with the grip, from as far. Whatever hand has it cannot let go of it. A second later the game is told that they were used (`by_touch`, record 0xCC3A9A6A), and
goes black in two seconds by itself. It hides its own; the one in the hand stays. There is no prompt and no A. Until then they cannot be taken.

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

The game names the six nearest of them (`LiveFrame::pickups`: their icon is the same one, REQUIRED_ASSETS\PICKUPS\PICKUP_COMMON); the renderer looks for what is seen there
(`LevelRenderer::pickup_at`); and what is found is told back (`LiveHead::picks`), so only that has no prompt and no button. An icon with nothing to be seen at it stays as the game has it.

Most of them are in no file of the level: the game makes them as it goes. The renderer has a few unseen places of each kind for that (`add_spares`).

## Flares

The game shows a flare at a hand of its own, lights it with X and drops it where she stands when she takes something else. Here it is in the player's hand (`Moments::give`):

- It comes to the right hand, or to the left one if that is busy, its burning end on the thumb's side. It stays there without a grip until it has been gripped once; from then on it is let go of
  like any other thing.
- That hand's trigger lights it. The triggers do nothing in the game meanwhile. A short buzz says that it burns.
- Let go of while it burns, it flies as the hand moved, falls and lies like any loose thing, and can be picked up and thrown again until it has burnt down. The game has its own thrown flare
  in the world all the while, begun with that place and that speed, so that whoever looks for one finds it. It is not seen: its light, haze and sparks are, at ours (`Moments::burning`). The first
  version went over to the game's flare as that appeared, a few frames late and from where the hand had been: it was seen to jump. Picked up again, it is
  in her hand for the game, too, and burns for what was left of its two minutes. The game strikes it anew then, dim for three seconds; what is seen meanwhile is the fire it had (`was_fire_`). Only one can burn in her hands at a time; the other hand may have an unlit one.
- As it is lit its cap flies off the burning end and lies about, a loose thing as others are (the last three stay). In the game her other hand takes it off, in an animation that is not seen here.
- Let go of unlit, it is a thing like any other, thrown or dropped. The game no longer counts it. Only at her chest does it go back into her pockets.
- One of those picked up again is hers once it is lit, or brought to her chest. A save loaded takes away those that lie about.
- X does nothing in the game while it has a flare in her hand: it would light it or have it aimed and put down by the game's own arms, behind the hand's back.
- One picked up from the world is lit by the same trigger: it becomes hers, is put into her hand by the game, and takes the place of the one that was picked up.

How it is held was set by hand (`Grips::kAuthored`), as is worth it for what is held often or looked at closely. The fingers' last joints lie along it and the thumb is folded over them; one
entry serves both hands, bare and gloved. Measured with the bare hand's skin, not its bones: nowhere more than 2 mm in the flare. (The bones alone said it was clear when it was not.) All other
things are held as worked out ("How a thing sits in the hand").

The debug menu's "Moving" page has "Flares": off, and all is the game's again; and a button that puts one more into her hand. `--orders`: "give flare", "flare" (lit and thrown), "flare unlit" (thrown as it is), "flare back"
(brought to her chest), "flare take" (the nearest that lies about is picked up first), "flare 20" (held for so long; goes with the others), "flare tilt" and "flare over" (turned on its side, or upside down, once it burns), and "shot NAME" for a picture of both eyes as it goes on.

## Levers

A lever's bar shines blue all the while it can be used (see What has to be found). A hand at it (15 cm), or one that points at it from no farther than 90 cm, takes it with a grip. It goes with the hand about its hinge, with a tick every 15 degrees;
the hand is seen round the bar wherever the real one is. Let go of early it goes back by itself. 43 degrees before its end it is pulled, and goes the rest alone, as a wrist does not: the hand feels it, and the game is told that the thing was used (`src/viewer/lever.h`).
A hand feels it, too, as it comes within reach of a lever or a door, as it takes hold, every 15 degrees, and at a door's stop. And it is heard: the game's own sounds for its animation of the same, begun
by their events' names as the hand does each part (`tools/recomp/runtime/sounds.c`): the hand on the lever, the lever pulled, a locker's door.

The lockers for a space suit have one: CLOSE at the top, OPEN at the bottom. It is two half bars on one hinge, one for each bay, and only one of them is asked for: the one on the side of the door that this pull opens
(in a suit the bay that has none, else the one that has). That half alone shines, is taken and moves. Getting out of a suit takes two steps, as it does in the game's own animation: the lever down lets go the door on the side where no suit hangs, which springs
ajar by 3 degrees, the middle of its free edge shining, as it has no handle; and that is swung open, taken anywhere along that edge (`src/viewer/swing.h`). It goes with the hand and swings on with the speed it had when it is let go: thrown, all the way to its stop. Past 46 degrees, once it has slowed down (1.6 s at most), the game is told. Whoever walks off (3.5 m)
finds both as they were. Getting into one is the lever alone still: not reached yet. The game's own go at it (a camera of its own for 4.5 seconds as she gets out of the suit, 13 and more as she gets into
one; black; and she stands there) is not seen: the eyes shut as the lever is down, the game hurries through it, and they open 0.9 seconds later,
once she stands before it again (she is herself 0.8 seconds before that, over a floor she has not come to yet, and in the black). The locker cannot be used again after that, so its lever is at rest.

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
| Levers, one and two hands | 7 | A button, an animation | Blue: take hold and pull; at its end the game is told. A camera animation goes away with it |
| Braces on doors | 4 | Animation, with a tool | Blue at the brace: grip and turn. Until then orange, with a blink |
| Vents in walls and floors | 9 and 4 | Animated in and out, then crawling | Orange and a blink to go in and out. Crawling is hers already; the eyes' height has to follow, whether one sits or stands |
| **Done: vents in walls** | | | She walks in, and out, like through any door: no animation, no glow, no prompt, and at no moment is she not the player's. She crouches by herself 1.6 m before an open one, her feet go up over its edge while she walks, and once out again she stands up, unless she was crouched before. What the game does instead, and what is changed: docs/SCENE.md. Vents in floors are not done |
| Ladders | 2 | Animated, the camera with it | Hand over hand; at first orange and the view kept level |
| Lifts, wall switches, the transit's call boxes | 8, 3, 2 | A button, some with an animation | Green, by finger, as the shower's |
| Keypads | 2 | A screen of its own, by pad | Green, by finger, on the keys |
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
