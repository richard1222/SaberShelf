# SaberShelf

SaberShelf v1.00 - by Richard (Saber)

WHAT IT IS
SaberShelf is a visual front door for your whole game library. Instead of scrolling the XMB or webMAN's lists, SaberShelf scans everything on your console - installed games, ISOs, and ROMs - and lays it out as a browsable cover grid. Pick a game, and it launches.

WHAT IT DOES
- Scans /dev_hdd0/game (installed games and homebrew, with their real names and icons from PARAM.SFO), game folders, and the ISO/ROM folders: PS3ISO, PS2ISO, PSXISO, PSPISO, and ROMS.
- Shows your library as a cover grid: each game's own ICON0 where it has one, and the cover art files already sitting next to your ISOs (the same ones webMAN uses) where they exist.
- Launches what you pick: ISOs and ROMs mount and play through webMAN (the same flow webMAN's own interface uses), and installed games chain-load directly.
- Every entry has a detail view showing its full path, verified to exist before launch is offered - nothing is a dead end.
- Caches the scan, so opening SaberShelf again is instant; Triangle rescans when you've added games.
- Filter and sort to find things fast in a big library.

WHY IT'S BETTER
- One shelf for everything - installed, ISO, and ROM formats in a single grid instead of three different menus.
- It uses the art already on your console instead of downloading covers or showing blanks.
- Built for big libraries: covers load lazily as you scroll, so a 200-game shelf stays smooth.

Requirements: PS3 with CFW or HEN and webMAN MOD (for ISO/ROM launching).

## Build

PSL1GHT + SDL2. `make pkg` builds the PKG; `make host-test` runs the host tests.

## Credits

by Richard (Saber)

## Community

- Discord server: https://discord.gg/kxjXMva2NG
- Discord: unosdoppleganger

Contributors: Saber (Muse) — contributor
