# Joysticks on the GPIO pins

Two Amiga-type joysticks can be wired straight to the Raspberry Pi's 40-pin header. Each switch connects its pin to ground. The pins
have pull-ups inside the Pi, so no other parts are needed.

**3.3 V only.** Never connect 5 V to these pins, and leave pin 7 (+5 V) of the joystick plug unconnected. Autofire joysticks and others with
electronics in them need that 5 V and must not be connected.

| Joystick plug (DB9) | Joystick 1: GPIO (header pin) | Joystick 2: GPIO (header pin) |
|---|---|---|
| 1, up | 4 (7) | 23 (16) |
| 2, down | 17 (11) | 24 (18) |
| 3, left | 27 (13) | 25 (22) |
| 4, right | 22 (15) | 12 (32) |
| 6, fire | 5 (29) | 16 (36) |
| 9, second button | 6 (31) | 20 (38) |
| 5, third button | 13 (33) | 26 (37) |
| 8, ground | any ground: 6, 9, 14, 20, 25, 30, 34 or 39 | any ground |

Joystick 1 is the Amiga's port 2, where most games look for player 1. Joystick 2 shares port 1 with the mouse: in AmigaOS, the one that
moved last has the port.

Switch them on in **F12 > Controllers > GPIO joysticks**, then choose **Save settings**. They are off by default. If a pin reads as
pressed from the start, the menu names it and ignores it.

An Amiga mouse cannot be connected to these pins.
