# Glass launcher for the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2

Version 1.1.11 lets long app names roll instead of running into each other. Version 1.1.10 lets a game on the card keep a swipe from the left edge while you play. Version 1.1.9 takes out the sample apps: music, activity, lights, calendar and level. Version 1.1.8 makes recordings clearer. Version 1.1.7 added the voice recorder. In version 1.1.6 the Assistant sets timers. Version 1.1.5 lets it work away from home, and remembers up to six Wi-Fi networks. Version 1.1.4 has a new Timer app: several timers with an alarm, and a stopwatch. Versions 1.1.1 to 1.1.3 fix how the Assistant hears you: the microphone recorded at half speed, and quiet voices and pauses got lost. Version 1.1.0 added it: ask out loud and hear the answer. Versions started over at 1.0.0, which followed launcher 8. Settings scroll and hold a lot more, and new launchers install over Wi-Fi. Apps come from the memory card since launcher 6. V2 board only: a V1 board has a different display chip and touch address, and this build stops with a message on the serial port.

## Install
From launcher 8 on, new launchers come over Wi-Fi: Settings, Updates. Launcher 8 only finds 1.0.0, which it shows as "Version 9"; the next one comes after that. Boards with launcher 2 to 7 need the cable once, because the flash memory is divided differently since.

- Coming from launcher 2 to 7, this keeps the settings: `python -m esptool --chip esp32s3 -p COM5 -b 460800 write_flash 0x0 glass-launcher-1.1.11-start.bin 0x10000 glass-launcher-1.1.11-update.bin`. Both files are needed.
- On any other board, or to start over: `write_flash 0x0 glass-launcher-1.1.11.bin`. This resets the saved settings, the Wi-Fi password included.

If the port does not connect, hold BOOT while plugging in the USB cable, then try again. Once a launcher was installed over Wi-Fi, only use the full file at 0x0 with the cable: the board may be running from the other half of its memory, and then the file at 0x10000 is not the one that starts.

## Use
- The glass lens follows your finger.
- Tap the weather on the home screen for the hours ahead.
- Swipe up for all apps, and down to close them.
- Swipe down on the home screen for controls, and up to close them.
- Hold a finger still on an empty place to change the wallpaper.
- In an app, swipe up from the lower part of the screen to leave, or right from the left edge. A game may take both while you play; the button always works.
- BOOT goes home. Holding BOOT for a second turns a speed display on or off: average speed, slowest frame, and the least free internal memory since the start.
- Settings scroll. They hold the wallpaper, brightness, Wi-Fi, when the screen dims and turns off, raise to wake, sound, 12 or 24 hours, °F or °C, the time zone, the apps, the memory card, updates, the Assistant's server, and under About the speed display, restart and factory reset. On these pages, swipe up from the very bottom to leave.
- Settings, Apps: choose which apps show and in what order, the launcher's own ones too. The first three are on the home screen. A name that is too long for its place rolls through it. An app of the card can have its saved data cleared.
- Factory reset erases everything the board remembers, the Wi-Fi password included. The memory card stays as it is.
- Keyboard: touch near a letter and it jumps up large, slide to correct, lift to type. Lifting above the letters types nothing. "Aa" once is one capital, twice is all capitals. Tap "123" for the numbers page, or hold it, slide to a character and lift to come straight back. Holding "Del" keeps deleting.
- Assistant: tap, ask, and pause: it hears when you are done, or tap again to send at once. The answer is spoken and shown. Tap while it thinks or speaks to stop it. Swipe the text to read all of it. If it did not catch what you said, Play it lets you hear what the server got. It remembers the conversation until you leave the app or do not ask anything for a while. It uses your own voice server, see below. With Sounds off or the volume at zero, answers are only shown. It can also start, pause, resume, add time to, cancel and list timers: "Set a 10 minute pasta timer". They then run in the Timer app.
- Timer: turn the wheels or tap a time, give it a name if you like, and start. Up to four run at once, also in other apps and with the screen off. The next one to run out shows on the home screen, beside the date; tap it to go there. When one runs out, the screen comes on and the alarm sounds for up to two minutes. Stop, BOOT or shaking the board ends it, a tap anywhere else only silences it. With Sounds off or the volume at zero, the alarm is only shown. A restart, such as after an update, ends all timers.
- Stopwatch: the second page of Timer. It counts from the moment the finger touches Start or Stop, and keeps up to 99 laps, the fastest in green and the slowest in orange. It goes on in other apps and with the screen off.
- Recorder: tap to record, tap again to stop. It goes on in other apps and with the screen off, with a red dot at the top and the time on the home screen; tap that to go back. Tap a recording to play it, drag the bar to move in it. Delete asks once more. Steady noise, such as a fan or a hum, is turned down, quiet voices are made louder, and consonants get a lift where this microphone is weak. The board's speaker plays them without the deep tones it can't make. The speaker is silent meanwhile, except for a timer's alarm, which can then be heard in the recording. Asking the Assistant something or installing an update ends a recording and saves it.
- Recordings are ordinary WAV files in the folder `recordings` of the memory card, named after the date and time: 2.9 MB a minute, about 180 hours on 32 GB. Any computer plays them. They may be renamed there; the board shows the names. It lists the 100 newest, and only plays its own format (24 kHz, 16 bits, mono). If the power goes or the card is pulled out, all but the last two seconds or so is kept.
- Weather: tap the temperature for °F or °C, and the town name to change the town.
- Memory card: FAT32, 32 GB or less. Apps are single files in a folder named `apps`. Up to twelve show up. The very first goes to the front of the home screen, later ones to the end. A card may be put in or taken out at any time. Settings, Card says what is on it and what is wrong with files that do not show up.
- Dice (on the card): tap to roll, or shake the board. Drag on the tray to push the dice around. The left button picks the kind (d4 to d20) and number (1 to 6) of dice, or Percentile: two ten-sided dice, one with 00 to 90 and one with 0 to 9, for 1 to 100 (00 and 0 is 100). The right button picks the look, with your own colours and lettering under Mine. The choice is saved. Every bounce makes a knock: the Sounds switch and the volume slider are in the controls (swipe down on the home screen).
- Unless changed in Settings, the screen dims after 30 seconds without touch and turns off after 2 minutes on battery or 10 minutes on USB. A touch, BOOT or picking the board up wakes it. Picked up and not touched, it turns off again after 10 seconds.

## Network
- 2.4 GHz networks only, which is all this chip can receive. No sign-in pages, as in hotels.
- Up to six networks are remembered. The board joins the one used last, or tries the others in turn when that one is not there. The seventh takes the place of the one not used for longest. To use another one, tap it under Settings, Wi-Fi; Forget is there too, also for networks out of range. The passwords are stored unencrypted in the board's flash memory, so do a factory reset before giving the board away.
- A phone's hotspot works if it uses 2.4 GHz. On an iPhone that is Personal Hotspot, Maximize Compatibility.
- The clock comes from pool.ntp.org. The time zone and daylight saving come with the weather, so they are right once a town is chosen. A zone chosen by hand in Settings has its daylight saving built in.
- Weather comes from Open-Meteo.com every 20 minutes over a secure connection. It is free for non-commercial use and needs no account. The board sends only the town's position, rounded to about 1 km.
- With the screen off on battery, Wi-Fi is off as well.
- Once a day the board asks GitHub for the newest release of this repository. This can be turned off under Settings, Updates. Nothing is installed without a tap.

## The Assistant's server
The board only records, plays and shows. Understanding speech, thinking, searching the web and speaking happen on a computer at home that runs [xiaozhi-esp32-server](https://github.com/xinnan-tech/xiaozhi-esp32-server), so keys for AI services stay there and never get onto the board.

- Enter the server's address in the Assistant or under Settings, Assistant: a number like 192.168.1.20 or a name your network knows. Without a port it asks port 8003, where the server's page `/xiaozhi/ota/` says where to connect for the conversation. Both have to be reachable from the board.
- The connection inside your network is not encrypted, as is usual for this server. The question's sound and the answer pass through it, and the server passes them on to the services it is set up with. The address is stored on the board and erased by a factory reset.
- If the server's page gives a secure address (`wss://`), the board remembers it and uses it from any network. See below.
- Timers: the board offers the server three tools (`self.timer.start`, `self.timer.change`, `self.timer.list`, in the Model Context Protocol, which this server knows). The server's language model has to use them. For [aipi-lite-selfhost](https://github.com/Heretikio/aipi-lite-selfhost) with the Claude connection, `../server/timers.sh` sets that up. Run this on the server's computer: `curl -fsSL https://raw.githubusercontent.com/gerrylum/gerry-launcher/main/server/timers.sh | bash`. It keeps the old version, tries the new one with one question to Claude before it restarts anything, and `... | bash -s undo` goes back. A launcher or a server without this still works with the other, only without timers.
- The microphone is only on between the tap and the end of the question. There is no wake word.
- Messages: "The server didn't answer" is about the page on port 8003, "The voice server didn't answer" about the address that page gave. "I didn't catch that" means no words were understood.

### Away from home
The server has no lock of its own and spends your AI credits, so do not open its ports on the router. [Tailscale Funnel](https://tailscale.com/docs/features/tailscale-funnel) gives it an encrypted address, and a long random path in that address keeps strangers out: anything else gets "not found". On the server, in the folder with its `data`:

    KEY=$(openssl rand -hex 16)
    sudo tailscale funnel --bg --set-path=/$KEY/ http://127.0.0.1:8000/xiaozhi/v1/

Then set `websocket: wss://<name>.<tailnet>.ts.net/<KEY>/` under `server:` in `data/.config.yaml`, and `min_silence_duration_ms: 700` under `VAD:`, as a stutter of a phone's connection during a short pause would otherwise pass for the end of the question. Restart the server, and ask the Assistant one question at home. That is when the board learns the address; Settings, Assistant then says "Works away from home, too".

- Treat the address like a password. To change it, turn the old path off (`sudo tailscale funnel --set-path=/<old KEY>/ off`), do the steps above again, and ask one question at home.
- Port 8003 stays at home. The board asks it only where it learned the address, and only when that address stops working.
- From then on conversations at home take the same way, encrypted.

## Updates
- The flash memory holds two launchers. A new one goes into the half that is not running, is checked against the SHA-256 in `launcher.txt` and against its own, and starts after a restart. If it crashes or loses power within its first 15 seconds, the board goes back to the one before.
- Versions are major.minor.patch, like 1.0.0. Boards only compare the build number, which goes up by one with every release. Launcher 8 was number 8, and 1.0.0 is number 9.
- What protects a download is the secure connection to GitHub. Releases are not signed separately, so whoever can publish a release in this repository can install software on the boards.
- To publish one: write the new version in `version.txt`, raise the number in `build.txt` by one, change `notes.txt` (up to four lines of 39 plain letters, shown on the board) and merge into main. The workflow builds it and makes the release.
- The launcher may be up to 8,128 KB. It has about 1,700 KB to spare.

## Build
ESP-IDF 5.5.1: `git submodule update --init` once, which gets the source of Opus (BSD license), then `idf.py build`. The clock first starts from the build time at UTC-6; change `UTC_OFFSET` in `main/CMakeLists.txt` for another zone. `tools/assets.js` makes `main/assets.bin` from the browser mockup, and `tools/keys.js` makes `main/keys.bin`, the letters of the keyboard. Fonts are under the SIL Open Font License.

- `main/ui.c`: screens, gestures, animation, and finding what changed
- `main/glass.c`: the renderer
- `main/card.c`, `main/sdcard.c`, `main/package.c`: the memory card, and loading an app from it. `../sdk` has what an app needs to know
- `main/sound.c`, `main/speaker.c`: the knocks of the dice and the timer's alarm, and the sound chip with its amplifier
- `main/talk.c`, `main/talk_read.c`: the Assistant's conversation with its server. `components/opus` is the sound format they use. `speaker.c` also has the microphone
- `main/recorder.c`, `main/tape.c`: recording to the memory card and playing from it, and the format of the files
- `main/clear.c`: makes recorded speech clearer, and suits it to the small speaker. Portable C
- `main/panel.c`, `main/board.c`: display driver, and the touch, motion, clock and power chips
- `main/net.c`, `main/radio.c`, `main/logins.c`, `main/weather.c`: the network task, the Wi-Fi radio, the remembered networks, and reading the weather service's answers. `main/json.c` finds the values in them
- `main/updater.c`, `main/release.c`: installing a new launcher, and reading what GitHub has. `tools/release.py` makes the files of a release
- `main/zones.c`: time zones to choose by hand
- `main/main.c`: two-core drawing, sensors and the main loop
- `tools/test.c`: runs the launcher on a PC, compares it with the mockup (`script.txt`), goes through the pages of Settings (`settings.txt`), the Wi-Fi and town screens (`pages.txt`, `away.txt`), the Assistant (`talk.txt`), the recorder (`recorder.txt`), long names (`names.txt`), the timers (`timer.txt`, with the dice as well) or the dice (`../apps/dice/test.txt`), or tries random touches (`fuzz1`) and checks that partial redraws match full ones
