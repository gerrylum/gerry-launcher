# Rooftop Rascal

An endless runner for the memory card: an orange tabby cat runs over the rooftops of a city, into the screen.

- Tap or swipe up to jump, and again in the air for a second jump. Swipe left or right to change lanes. Swipe down to slide under washing.
- A run gets harder the longer it lasts, without end: the cat runs faster, the obstacles come sooner after each other and leave fewer ways through, the gaps get wider.
- There are three kinds of gaps between the roofs, and a run begins with one of each: short ones to jump over; long ones with two planks, of which the dark one with the cracks breaks; and long ones with a ramp in one lane that throws the cat across. The long ones are too far even for two jumps.
- During a run, swipes from the edges of the screen steer the cat too and do not leave the game (for the left edge this needs launcher 1.1.10). BOOT still leaves it. Between runs, all is as in other apps.
- The left button on the title screen changes the light: Moonlight, Morning or Dusk. The best score, the light and the quality are saved.
- **Speed test** lets the game play itself for about 25 seconds, once with each way of drawing, and shows a table: frames a second, the longest frame, and the time per frame for working out the shapes and for painting them, all in milliseconds. The best looking one with at least 37 frames a second is marked. Tap another line to pick that instead. The same numbers go to the serial port.

| | pixels drawn |
|---|---|
| Full | 368 x 448 |
| Mid | 184 x 448, smoothed to full width |
| Low | 184 x 224, smoothed to full size |

"No glow" leaves out the light on the roofs and around the bulbs. "Plain" has one colour in place of each picture of bricks, slate and so on.

## Files

- `app.c`: the screens and the speed test
- `game.c`: the rules, the roofs that are made up on the way, and the autopilot
- `city.c`, `cat.c`: what is drawn, and the three moods
- `r3d.c`: the 3D renderer. Both cores share the shapes, then draw the picture in bands of ten rows with a depth buffer. At Mid and Low the depth and the coarse picture lie in the launcher's own strip, which is fast memory, so the app itself needs only 2.4 KB of it: next to Wi-Fi there is no room for more
- `rascal.bin`, `icon.png`: the painted pictures, made by `node assets.js` from the code in `mockup/`
- `mockup/`: the design, runs in a browser
- `test.txt`: a walk through the screens for the launcher's `tools/test.c`; `tools/test.c`: draws the game on a PC

The renderer does without `recip0.s` and `rsqrt0.s`: the emulator does not know them.
