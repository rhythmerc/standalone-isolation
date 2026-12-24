# Moments that need care in VR

A running list, added to as we meet them. Each is first built as the game has it, as the baseline; what to do instead is decided
together later.

| Moment | Where | What is wrong in a headset | State |
|---|---|---|---|
| Waking in the pod | First level (`bsp_torrens`), the opening | The camera is moved by a first-person animation: it lies, turns and sits up by itself, uncomfortable to wear | **Decided**: the first shot as it is; once the pod is open, a blink, and one stands. Not built. Now as it is: the headset follows the game's camera, all its turns too. Her arms and body are drawn, bent as the game has them; not looked at in a headset yet |
| Menus and films | Everywhere | A flat screen that hangs in the room; over the world it has no depth of its own, and what is behind it can be nearer than it is | Baseline: 2.4 m ahead, 62 degrees across, comes round when one has turned away. Prompts and subtitles may want to be nearer the middle |
| Any camera turn that is not the head's | Everywhere | The game's camera is taken whole, so the stick's pitch and an animation's roll tilt the world | Gone while the player has control: the view is ours, level. Scripted cameras are still taken whole |
| Getting dressed | First level, the locker | The same: the camera is animated | **Decided**: a still camera as the locker opens, a blink, then it is closed and she is dressed. Opening it by hand would go well with it |
| The card reader | First level | A button starts an animation | To be talked through: the first thing done with one's hands. Where the card is taken from (the hip, or shown by the slot and grabbed), and how it goes from free in the hand to held to the slot's line |
| The shower | First level, a few rooms in | The water is not drawn; a button works it | To do: the water; the button pressed with a finger, held out as the hand comes near |
| Doorways | Everywhere | The eyes jolted as one crossed them: brushing the frame held her for a frame, and the eyes took that for a wall | Made gentle (`viewer/first_person.h`; at worst 3 cm between two frames where it was 11). On the headset, eight times through the first door: never over 1.2 cm. To be felt by someone |
| Walking | Everywhere | It went where the head looks | The debug panel's Moving tab: towards the head, the off hand or the primary one. A stick pushed within 15 degrees of straight goes straight (a bow-tie dead zone; the same tab) |
| Into the second level | The end of the first | It freezes as it loads | Known, later |
