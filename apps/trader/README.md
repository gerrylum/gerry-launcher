# Star Freight

A space trader for the memory card. Buy where things are cheap, fly there yourself, sell where they are wanted, and pay off a loan of 20,000 in 60 days.

- **Market:** slide to choose how much to buy or sell. A green arrow is cheaper than usual, a red one dearer. Trading moves the price, and it settles again over the days.
- **Travel:** the map shows what the cargo would about bring on each world. A yellow dot is a world with news that changes a price.
- **Flying:** drag or tilt to steer. How the board is held at the start is straight ahead. The autopilot costs money and avoids the rocks, but not pirates. Every trip is put together anew from stretches such as rock walls, comets, mines and laser nets, with an open way through each, and its own sky.
- **On the way** there may be a distress call, an empty ship, a wormhole, a peddler, a race, gold or a beacon. Each can be passed by.
- **Ship:** the hold, engine, shield and guns have four levels, and what is fitted can be seen on the ship. Five ships differ in all of these and in how they handle. The old one is traded in.
- **Pirates** can be paid, fought or outrun. Each has a name, a ship and a way of flying of their own. A patrol looks for relics.

## Files
- `game.c`: the rules. Prices and news come from the seed and the day, so that a game fits into the 64 bytes an app may save
- `flight.c`: flying; `art.c`: draws worlds, rocks, ships and lights; `app.c`: the screens
- `trader.bin`, `pictures.h`: made by `node tools/bake.js`
- `tools/balance.c`, `tools/flights.c`: simulated traders and pilots, to see how hard it is; `tools/fuzz.c`: random fingers
- `web/`: the same code in a browser. `web/build.sh` makes `trader.wasm`, `web/fonts.js` packs it with the letters into `data.js` for the page, `web/play.js` plays a script and saves pictures. `web/build.sh <file> -DTESTS` lets a script open any page

Build the app with `python ../../sdk/build.py .`. It builds, but has not run on a board or in the emulator yet.
