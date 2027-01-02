# Star Freight

A space trader for the memory card. Buy where things are cheap, fly there yourself, sell where they are wanted, and pay off a loan of 20,000 in 60 days.

- **Market:** slide to choose how much to buy or sell. A green arrow is cheaper than usual, a red one dearer. Trading moves the price, and it settles again over the days.
- **Travel:** the map shows what the cargo would about bring on each world. A yellow dot is a world with news that changes a price.
- **Stars:** the chart leads to other suns, each with five to eight worlds that nobody drew. A jump takes days and fuel. Further from home, prices differ more, pirates are tougher, and the first time so far out pays a prize. A better engine reaches further.
- **Flying:** drag or tilt to steer. How the board is held at the start is straight ahead. The autopilot costs money and avoids the rocks, but not pirates. Every trip is put together anew from stretches such as rock walls, comets, mines and laser nets, with an open way through each, and its own sky.
- **On the way** there may be a distress call, an empty ship, a wormhole, a peddler, a race, gold or a beacon. Each can be passed by.
- **Starbases** have no market. Goods are swapped for goods there, and that does not move what they count for. Three jobs are offered every five days: crates to bring to a world in time, one of them dangerous. To dock by hand, fly through the green rings. About half the stars have one, home has the Hub.
- **Shops:** no place sells every ship, and about a third of the worlds sell neither ships nor parts. `sells()` in `game.c` says where.
- **Games** for money at starbases and some worlds: dice, three crates and Daredevil. Each gives back about 95 of 100.
- **Sounds:** each ship has an engine of its own. The launcher plays nothing but knocks, so `sounds.c` makes everything from those.
- **Ship:** the hold, engine, shield and guns have four levels, and what is fitted can be seen on the ship. Five ships differ in all of these and in how they handle. The old one is traded in.
- **Pirates** can be paid, fought or outrun. Each has a name, a ship and a way of flying of their own. A patrol looks for relics.

## Files
- `game.c`: the rules. Prices and news come from the seed and the day, so that a game fits into the 64 bytes an app may save
- `worlds.c`: makes the pictures of the worlds out there, a few rows in every frame. Stars, names, goods and looks all come from the seed and the place, so only two bytes say where the ship is. 240 steps in each direction, about 58,000 stars
- `flight.c`: flying; `art.c`: draws worlds, rocks, ships and lights; `app.c`: the screens
- `trader.bin`, `pictures.h`: made by `node tools/bake.js`
- `tools/balance.c`, `tools/flights.c`: simulated traders and pilots, to see how hard it is; `tools/stars.c`: looks for worlds that overlap; `tools/places.c`: what is sold where, and what swaps, jobs and games give back; `tools/fuzz.c`: random fingers
- `web/`: the same code in a browser. `web/build.sh` makes `trader.wasm`, `web/fonts.js` packs it with the letters into `data.js` for the page, `web/play.js` plays a script and saves pictures. `web/build.sh <file> -DTESTS` lets a script open any page

Build the app with `python ../../sdk/build.py .`. It has run inside the launcher in Espressif's emulator, jumps and flights included, also with as little fast memory free as next to Wi-Fi. It has not run on a board yet. Counted there in instructions, flying and jumping take 20 to 35 ms a picture with the work of both cores added up.
