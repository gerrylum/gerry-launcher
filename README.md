# gerry-launcher

A glass-style, gesture-driven launcher for the Waveshare ESP32-S3-Touch-AMOLED-1.8 **V2**.

- `server/`: what the voice server needs for that: its connection to Claude, and `timers.sh`, which installs it.
- `launcher/`: the firmware, version 1.1.10. It loads apps from the memory card, updates itself over Wi-Fi, records voice notes to the card, and has an Assistant that answers spoken questions through a voice server at home, from anywhere, and sets timers when asked. See [its README](launcher/README.md) for use and building.
- `sdk/`: what apps are built against, with an example. See [its README](sdk/README.md).
- `apps/dice/`: the dice roller, the first app for the card. Build it with `python sdk/build.py apps/dice`.
- `apps/rascal/`: Rooftop Rascal, an endless runner in 3D about an orange cat, also for the card. Build it with `python sdk/build.py apps/rascal`.
- `apps/trader/`: Star Freight, a space trader, also for the card. Playable in a browser too, see [its README](apps/trader/README.md).
- `mockup/`: the browser version of the interface. Open `index.html`.
- `benchmark/`: the earlier rendering speed test. See [its README](benchmark/README.md).

Ready-to-flash `.bin` files are under [Releases](https://github.com/gerrylum/gerry-launcher/releases), where boards also look for updates. Build the firmware with ESP-IDF 5.5.1: `git submodule update --init`, then `cd launcher && idf.py build`.
