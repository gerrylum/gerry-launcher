# gerry-launcher

A glass-style, gesture-driven launcher for the Waveshare ESP32-S3-Touch-AMOLED-1.8 **V2**.

- `launcher/`: the firmware, version 7. It loads apps from the memory card. See [its README](launcher/README.md) for use and building.
- `sdk/`: what apps are built against, with an example. See [its README](sdk/README.md).
- `apps/dice/`: the dice roller, the first app for the card. Build it with `python sdk/build.py apps/dice`.
- `mockup/`: the browser version of the interface. Open `index.html`.
- `benchmark/`: the earlier rendering speed test. See [its README](benchmark/README.md).

Ready-to-flash `.bin` files are not kept here. Build the firmware with ESP-IDF 5.5.1: `cd launcher && idf.py build`.
