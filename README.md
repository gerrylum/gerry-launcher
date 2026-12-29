# gerry-launcher

A glass-style, gesture-driven launcher for the Waveshare ESP32-S3-Touch-AMOLED-1.8 **V2**.

- `launcher/`: the firmware, version 5. The dice app is still compiled into it. See [its README](launcher/README.md) for use and building.
- `mockup/`: the browser version of the interface. Open `index.html`.
- `benchmark/`: the earlier rendering speed test. See [its README](benchmark/README.md).

Ready-to-flash `.bin` files are not kept here. Build the firmware with ESP-IDF 5.5.1: `cd launcher && idf.py build`.
