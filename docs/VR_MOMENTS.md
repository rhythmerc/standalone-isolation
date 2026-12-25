# Moments that need care in VR

A running list, added to as we meet them. Each is first built as the game has it, as the baseline; what to do instead is decided
together later.

| Moment | Where | What is wrong in a headset | State |
|---|---|---|---|
| Waking in the pod | First level (`bsp_torrens`), the opening | The camera is moved by a first-person animation: it lies, turns and sits up by itself, uncomfortable to wear | Built (`viewer/blink.h`, `viewer/moments.h`): the first look is kept, still, with the head free, until the glass has come to rest (15 s); the eyes shut; the game goes through the rest 8 times as fast in the dark; they open as she stands. Her body and hands are not shown in it. It comes out of black over 1.5 s; the blink takes half a second, as where she will stand is known: the eyes open there while the game still hurries, and its interface is shown when it is done. The panel's Moving tab has the game's own way |
| Menus and films | Everywhere | A flat screen that hangs in the room; over the world it has no depth of its own, and what is behind it can be nearer than it is | Baseline: 2.4 m ahead, 62 degrees across, comes round when one has turned away. Prompts and subtitles may want to be nearer the middle |
| Any camera turn that is not the head's | Everywhere | The game's camera is taken whole, so the stick's pitch and an animation's roll tilt the world | Gone while the player has control: the view is ours, level. Scripted cameras are still taken whole |
| Getting dressed | First level, the locker with her name on it in the crew's room, (31.1, 9.0) | The same: the camera is animated | Built, not yet seen working: her own eyes are kept as the locker opens, they shut once its door rests (or after 3 s), and open as she stands there dressed. Opening it by hand would go well with it |
| What can be used | Everywhere | What the eyes look at glows, has its prompt in the middle of the picture, and gets the button | Built: the main hand (the right) points at it instead. Orange: point, and press A. Blue: take it with a grip (`viewer/glow.h`: all of its light at once, then down to half and back every 1.6 s for as long as the hand points; for orange a faint ray goes from the hand to it, a layer of its own over the eyes; blue has none, it was in the way). Our choice of it (`own_view.c`) is one the game's own rays from her eyes meet too, within its 2.5 m: nothing through a wall or from across the room, which once begun left her without hands and with the stick on the camera. What the game has nothing glow of (cupboards that can be searched, some terminals) our renderer lights (`light_up`). Run in the original game on the PC: from afar nothing is chosen, close by the cupboard is. The prompt is over that hand, her health under the other. What takes her card has neither glow, prompt nor button: the card is the only way |
| The card | First level: the sign-in console by her locker. Every level: the emergency phones the game is saved at | A button starts an animation | Built (`viewer/card.h`), the console tried on the headset, the phones not yet: near a slot the card waits beside it, seen through; pointed at (within 18 degrees, no loose thing being straighter) it glows and a grip brings it to the hand, as with loose things; gripped it is solid, its handle in the fist wherever it was taken, and free; within 4 cm of the slot and about straight it is drawn onto the slot's line, and only what the hand does along that counts, with a light buzz; 7 cm out or 10 cm aside it is free again; let go it goes back. In whole (15 cm), the game's button is pressed for her and her own eyes are kept while its animation runs. It flies there from her chest, just behind what one sees, and back there when done or left behind. With cards by hand switched off, the button works as in the game |
| The shower | First level, a few rooms in | The water is not drawn; a button works it | To do: the water; the button pressed with a finger, held out as the hand comes near |
| Steps in the room | Everywhere | The eyes went and her body stayed: the two drifted apart for good | She follows (`viewer/first_person.h`): a lean of 15 cm is free, beyond that she is walked after the head, and wholly under it as the stick walks her; a wall or a table stops her, and the stick, but never the head: one can lean over it, and she comes after as soon as she can. A headset recentred moves nothing |
| Doorways | Everywhere | The eyes jolted as one crossed them: brushing the frame held her for a frame, and the eyes took that for a wall | Made gentle (`viewer/first_person.h`; at worst 3 cm between two frames where it was 11). On the headset, eight times through the first door: never over 1.2 cm. To be felt by someone |
| Her hands | Everywhere | None were shown | The game's own, to a little behind the wrist, where the controllers are; trigger and grip bend the fingers (`render/hand_rig.h`). Hidden while a scene has her, as in the pod |
| Walking | Everywhere | It went where the head looks | The debug panel's Moving tab: towards the head, the off hand or the primary one. A stick pushed within 15 degrees of straight goes straight (a bow-tie dead zone; the same tab) |
| Into the second level | The end of the first | It freezes as it loads | Known, later |
| Terminals with text | Every level | An animation takes her to the screen and a camera holds her there; the pad steps through the folders, B leaves | Built: no animation, her own eyes, and she can walk. Touch the screen or press A to start it. The first finger points at whatever hand is at the screen; beyond 12 cm a faint green ray and a cursor of blocks on the film show where, and both go as the hand comes near. A (X for the left hand) or a tap clicks; what the ray is at shines or has a frame; a finger lights nothing but the key it presses. The right stick scrolls a page the hand is at, or it is dragged. 2.1 m away it goes out by itself. From 80 cm before the screen the eyes come down level with it, as in a crouch, and go up again 90 cm away; and where the game's walls stop her, within 1.5 m of it, the stick takes the eyes on, to 38 cm from it (`FirstPerson::screen`). The game's bar of buttons is hidden; its "Access terminal" stays, at the hand (`viewer/screen.h`, `terminal.c`) |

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
