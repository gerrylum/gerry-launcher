# Star Freight

A space trader for the memory card. Buy where things are cheap, fly there yourself, sell where they are wanted, and pay off a loan of 20,000 in 60 days.

- **Market:** slide to choose how much to buy or sell. A green arrow is cheaper than usual, a red one dearer. Trading moves the price, and it settles again over the days.
- **Travel:** the map shows what the cargo would about bring on each world. A yellow dot is a world with news that changes a price.
- **Flying:** drag or tilt to steer. How the board is held at the start is straight ahead. The autopilot costs money and avoids the rocks, but not pirates.
- **Pirates** can be paid, fought or outrun. A patrol looks for relics.

## Files
- `game.c`: the rules. Prices and news come from the seed and the day, so that a game fits into the 64 bytes an app may save
- `flight.c`: flying; `art.c`: draws worlds, rocks, ships and lights; `app.c`: the screens
- `trader.bin`, `pictures.h`: made by `node tools/bake.js`
- `tools/balance.c`, `tools/flights.c`: simulated traders and pilots, to see how hard it is; `tools/fuzz.c`: random fingers
- `web/`: the same code in a browser. `web/build.sh` makes `trader.wasm`, `web/fonts.js` packs it with the letters into `data.js` for the page, `web/play.js` plays a script and saves pictures

Build the app with `python ../../sdk/build.py .`. It builds, but has not run on a board or in the emulator yet.
