# Glass benchmark

For the Waveshare ESP32-S3-Touch-AMOLED-1.8 **V2** (CO5300 display, CST820 touch). It stops with a serial message on a V1 board.

It replays 8 gestures recorded from the browser mockup and times each at 40 and 80 MHz display bus, with one and two CPU cores drawing.

## Flash

Write `glass-bench-v2-fast3.bin` at address `0x0`:

    python -m pip install esptool
    python -m esptool --chip esp32s3 -p COM5 -b 460800 write_flash 0x0 glass-bench-v2-fast3.bin

Replace `COM5` with the board's port. If it does not connect, hold BOOT while plugging in USB. This replaces the firmware on the board. Waveshare's V2 factory image (20261118) restores the original: https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-1.8/tree/main/firmware

## Read the results

Tap the screen, or press BOOT, to step through: frames per second, worst frame, where the slowest frame spends its time, CPU cycles per pixel, playback at 40 MHz, playback at 80 MHz. Frame rates are capped at 60 and green means on budget. The same numbers print over USB serial every 10 seconds.

## Build

    idf.py build flash monitor      (ESP-IDF 5.5)

- `main/glass.c`: the glass renderer, portable C.
- `main/panel.c`: display, touch and reset.
- `main/main.c`: two-core pipeline, measurements and pages.
- `tools/export.js`: records `main/trace.bin` from the mockup.
- `tools/check.c`: compares the C renderer with the mockup on a PC.

## First build, measured on a V2 board (frames per second, 40 MHz, 1 / 2 cores)

Paging cards 41/52, app sheet up 20/30, finger lens 55/59, app sheet down 19/29, quick controls 17/28, open app 22/32, leave app 23/32, tilt 25/38.

Cycles per pixel: wallpaper copy 5.5, frosted glass 22.1, glass edge 193, glass corner 403, solid fill 1.3, blended fill 15.4, text 40.6, scaled icon 118, glass digits 161, finger lens 270, byte swap 5.0. Full screen 16.6 ms at 40 MHz, 8.4 ms at 80 MHz.

## Second build, measured on a V2 board (frames per second, 80 MHz, 1 / 2 cores)

Paging cards 60/60, app sheet up 41/54, finger lens 60/60, app sheet down 35/51, quick controls 31/48, open app 42/56, leave app 42/55, tilt 44/60.

Cycles per pixel: wallpaper copy 5.6, frosted glass 5.9, glass edge 64, glass corner 212, solid fill 1.3, blended fill 15.4, text 49, scaled icon 196, glass digits 116, finger lens 141, byte swap 0.7. Full screen 16.8 ms at 40 MHz, 8.5 ms at 80 MHz.

## Third build, `glass-bench-v2-fast2.bin`

Measured on a V2 board (frames per second, 80 MHz, 1 / 2 cores): paging cards 60/60, app sheet up 49/59, finger lens 60/60, app sheet down 44/57, quick controls 36/55, open app 52/60, leave app 50/59, tilt 44/60. Playback at 80 MHz looked clean.

Cycles per pixel: wallpaper copy 5.5, frosted glass 6.0, glass edge 70, glass corner 59, solid fill 1.4, blended fill 14.4, text 49, icon 12.7, digits while tilting 117, finger lens 106, byte swap 0.7.

Corner lighting, clock digits and icon sizes are prepared at start, and the lens works out its bend every 4 or 8 pixels.

## Fourth build, `glass-bench-v2-fast3.bin`

Measured on a V2 board (frames per second, 80 MHz, 1 / 2 cores): paging cards 60/60, app sheet up 54/60, finger lens 60/60, app sheet down 50/60, quick controls 59/60, open app 60/60, leave app 56/60, tilt 46/60.

Worst frame with two cores: 7, 17, 4, 17, 12, 11, 14 and 13 ms. In the app sheet's slowest frame, fading the clock digits costs the most (7.7 of 26.7 ms on one core).

Pixels hidden by glass are no longer drawn, see-through fills, fades and top edges use the vector unit, straight side edges are stored, and the middle of the lens is a plain copy. A new results page shows where the slowest frames spend their time.
