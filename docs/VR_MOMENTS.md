# Moments that need care in VR

A running list, added to as we meet them. Each is first built as the game has it, as the baseline; what to do instead is decided
together later.

| Moment | Where | What is wrong in a headset | State |
|---|---|---|---|
| Waking in the pod | First level (`bsp_torrens`), the opening | The camera is moved by a first-person animation: it lies, turns and sits up by itself, uncomfortable to wear | Built (`viewer/blink.h`, `viewer/moments.h`): the first look is kept, still, with the head free, until the glass has come to rest (15 s); the eyes shut; the game goes through the rest 8 times as fast in the dark; they open as she stands. Her body and hands are not shown in it. The panel's Moving tab has the game's own way |
| Menus and films | Everywhere | A flat screen that hangs in the room; over the world it has no depth of its own, and what is behind it can be nearer than it is | Baseline: 2.4 m ahead, 62 degrees across, comes round when one has turned away. Prompts and subtitles may want to be nearer the middle |
| Any camera turn that is not the head's | Everywhere | The game's camera is taken whole, so the stick's pitch and an animation's roll tilt the world | Gone while the player has control: the view is ours, level. Scripted cameras are still taken whole |
| Getting dressed | First level, the locker | The same: the camera is animated | **Decided**: a still camera as the locker opens, a blink, then it is closed and she is dressed. Opening it by hand would go well with it |
| The card | First level: the sign-in console by her locker. Every level: the emergency phones the game is saved at | A button starts an animation | Built (`viewer/card.h`), the console tried on the headset, the phones not yet: near a slot the card waits beside it, seen through; gripped it is solid, its handle in the fist wherever it was taken, and free; within 5 cm of the slot and about straight it is drawn onto the slot's line, and only what the hand does along that counts, with a light buzz; 10 cm off it is free again; let go it goes back. In whole (15 cm), the game's button is pressed for her and her own eyes are kept while its animation runs. The button alone still works |
| The shower | First level, a few rooms in | The water is not drawn; a button works it | To do: the water; the button pressed with a finger, held out as the hand comes near |
| Steps in the room | Everywhere | The eyes went and her body stayed: the two drifted apart for good | She follows (`viewer/first_person.h`): a lean of 15 cm is free, beyond that she is walked after the head, and wholly under it as the stick walks her; at a wall the eyes stop with her. A headset recentred moves nothing |
| Doorways | Everywhere | The eyes jolted as one crossed them: brushing the frame held her for a frame, and the eyes took that for a wall | Made gentle (`viewer/first_person.h`; at worst 3 cm between two frames where it was 11). On the headset, eight times through the first door: never over 1.2 cm. To be felt by someone |
| Her hands | Everywhere | None were shown | The game's own, to a little behind the wrist, where the controllers are; trigger and grip bend the fingers (`render/hand_rig.h`). Hidden while a scene has her, as in the pod |
| Walking | Everywhere | It went where the head looks | The debug panel's Moving tab: towards the head, the off hand or the primary one. A stick pushed within 15 degrees of straight goes straight (a bow-tie dead zone; the same tab) |
| Into the second level | The end of the first | It freezes as it loads | Known, later |
