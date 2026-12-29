# Glass launcher for the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2

Version 7: a new keyboard of floating letters, after the one on the comma four. Apps come from the memory card since version 6. V2 board only: a V1 board has a different display chip and touch address, and this build stops with a message on the serial port.

## Install
`python -m esptool --chip esp32s3 -p COM5 -b 460800 write_flash 0x0 glass-launcher-7.bin`

If the port does not connect, hold BOOT while plugging in the USB cable, then try again. Installing at 0x0 resets the saved settings, the Wi-Fi password included. To keep them, install only the program: `write_flash 0x10000 glass-launcher-7-update.bin` (works over versions 2 to 6).

## Use
- The glass lens follows your finger.
- Swipe sideways on the home screen to change the card.
- Swipe up for all apps, and down to close them.
- Swipe down on the home screen for controls, and up to close them.
- Hold a finger still on an empty place to change the wallpaper.
- In an app, swipe up from the lower part of the screen to leave, or right from the left edge.
- BOOT goes home. Holding BOOT for a second turns a speed display on or off: average speed, slowest frame, and the least free internal memory since the start.
- Settings has the wallpaper, brightness, Wi-Fi and the clock.
- Keyboard: touch near a letter and it jumps up large, slide to correct, lift to type. Lifting above the letters types nothing. "Aa" once is one capital, twice is all capitals. Tap "123" for the numbers page, or hold it, slide to a character and lift to come straight back. Holding "Del" keeps deleting.
- Weather: tap the temperature for °F or °C, and the town name to change the town.
- Memory card: FAT32, 32 GB or less. Apps are single files in a folder named `apps`. Up to three show up, the first by file name on the home screen. A card may be put in or taken out at any time. Settings, Card says what is on it and what is wrong with files that do not show up.
- Dice (on the card): tap to roll, or shake the board. Drag on the tray to push the dice around. The left button picks the kind (d4 to d20) and number (1 to 6) of dice, or Percentile: two ten-sided dice, one with 00 to 90 and one with 0 to 9, for 1 to 100 (00 and 0 is 100). The right button picks the look, with your own colours and lettering under Mine. The choice is saved. Every bounce makes a knock: the Sounds switch and the volume slider are in the controls (swipe down on the home screen).
- The screen dims after 30 seconds without touch. It turns off after 2 minutes on battery or 10 minutes on USB. A touch or BOOT wakes it.

## Real and sample content
Real: dice, sound and volume, touch, tilt, clock and date, weather, Wi-Fi, battery, brightness, timer, wallpaper.
Sample: music, steps, calendar, lights, voice recordings, and the Bluetooth switch.

## Network
- 2.4 GHz networks only, which is all this chip can receive. No sign-in pages, as in hotels.
- One network is remembered. Its password is stored unencrypted in the board's flash memory, so forget the network before giving the board away.
- The clock comes from pool.ntp.org. The time zone and daylight saving come with the weather, so they are right once a town is chosen.
- Weather comes from Open-Meteo.com every 20 minutes over a secure connection. It is free for non-commercial use and needs no account. The board sends only the town's position, rounded to about 1 km.
- With the screen off on battery, Wi-Fi is off as well.

## Build
ESP-IDF 5.5.1: `idf.py build`. The clock first starts from the build time at UTC-6; change `UTC_OFFSET` in `main/CMakeLists.txt` for another zone. `tools/assets.js` makes `main/assets.bin` from the browser mockup, and `tools/keys.js` makes `main/keys.bin`, the letters of the keyboard. Fonts are under the SIL Open Font License.

- `main/ui.c`: screens, gestures, animation, and finding what changed
- `main/glass.c`: the renderer
- `main/card.c`, `main/sdcard.c`, `main/package.c`: the memory card, and loading an app from it. `../sdk` has what an app needs to know
- `main/sound.c`, `main/speaker.c`: the knocks of the dice, and the sound chip with its amplifier
- `main/panel.c`, `main/board.c`: display driver, and the touch, motion, clock and power chips
- `main/net.c`, `main/radio.c`, `main/weather.c`: the network task, the Wi-Fi radio, and reading the weather service's answers
- `main/main.c`: two-core drawing, sensors and the main loop
- `tools/test.c`: runs the launcher on a PC, compares it with the mockup (`script.txt`), goes through the Wi-Fi and town screens (`pages.txt`) or the dice (`../apps/dice/test.txt`), or tries random touches (`fuzz1`) and checks that partial redraws match full ones
