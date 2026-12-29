# Apps for the launcher
An app is one `.app` file in the `apps` folder of the memory card. The launcher shows its icon, loads it into memory when it is opened, and runs it.

## Make one
1. Copy `example`, change `app.json` (a new `id`, up to 12 letters and digits) and the icon (`icon.png`, square, at least 78 px).
2. Write the app against `app.h`, which lists everything the launcher does for an app and everything an app can do.
3. With ESP-IDF 5.5's tools on the path: `python build.py <app folder>`. The file is in `<app folder>/build`.
4. Copy it to `apps` on the card.

The launcher does not have to be built or installed again.

## Good to know
- `"plain": true` in `app.json` gives the app the whole screen in black. Without it, the app sits on the launcher's glass with its name and the clock.
- Memory: up to 32 KB fast memory for ordinary variables, so mark large tables `APP_SLOW`. Large buffers come from `os->alloc`. A plain app is also lent 1.26 MB through `scratch()`. One app is in memory at a time.
- What `os->save` stores (64 bytes) is kept in the board, not on the card.
- An app is not walled off: a bad pointer restarts the board, which comes back to the home screen without running the app.
- `APP_API` in `app.h` must be the same in the launcher and the app. Adding to the end of `os_t` or `app_t` also needs a new number, because older launchers do not have the addition.

## How the file works
`build.py` links the app twice at different addresses. Where the two differ is an address, and the list of those goes into the file (`package.h`). The launcher copies the program into the slow memory (PSRAM), corrects the addresses and runs it from there through the instruction cache.
