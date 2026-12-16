# Pokémon Stadium Wii U

This is the **Wii U** branch. The project overview and the other branches are in [`main`](https://github.com/ChonkHouseDev/pokestadium-3ds).

A native Wii U port of Pokémon Stadium (N64, US 1.0), built from the
[pret/pokestadium](https://github.com/pret/pokestadium) decompilation. It runs on a Wii U with Aroma. It shares the game
code with the 3DS port, and the GamePad reuses the 3DS bottom screen (`platform/3ds/host/gb_*.inc`).

**Website: [pokemon-stadium-3ds.netlify.app](https://pokemon-stadium-3ds.netlify.app/)**: what the port is,
what you need and how to install it.

This repository contains **no game data**. You need your own copy of the game.

## Wii U

- Up to 4 players: GamePad, Pro Controller and Classic Controller, in the order they connect.
- The GamePad shows the 3DS bottom screen: Game Paks, team selection and the touch battle board.
- Up to 4 Transfer Paks, one per player.
- A 3DS can join the Wii U as a player through the consoles' own local wireless, with no Wi-Fi or router.
- GB Tower runs on the Wii U. It needs the Game Boy game itself: on the 3DS, **Copy cartridges** in Link sends the
  Red, Blue or Yellow installed from the Virtual Console to the Wii U, with its save if it has one. You can also put your own
  `.gb`/`.gbc` next to its save in `sd:/wiiu/apps/pokestadium/saves/`.

### Play it on Wii U

You need a Wii U with Aroma and your own Pokémon Stadium cartridge (US 1.0) dumped to a `.z64` file.

1. Download the Wii U patch (`pokestadium_v_<version>_wuhb.bps`) from
   [Releases](https://github.com/ChonkHouseDev/pokestadium-3ds/releases/latest).
2. Apply it to your `.z64` with [Rom Patcher JS](https://www.marcrobledo.com/RomPatcher.js/): pick your ROM, pick the
   patch, apply. Everything happens in your browser: your ROM never leaves your computer.
3. Rename the result to `pokestadium.wuhb` and copy it to `sd:/wiiu/apps/` on your Wii U SD. It shows up on the
   Wii U Menu. Your ROM is inside the `.wuhb`, so nothing else has to be copied.

The game keeps its save in `sd:/wiiu/apps/pokestadium/save.fla`.

### Build for Wii U

You need devkitPro with devkitPPC and wut (`dkp-pacman -S wiiu-dev`), a checkout of
[utsnik/libultraship](https://github.com/utsnik/libultraship) on the `wiiu-release` branch (its Fast3D interpreter
and GX2 backend), and a checkout of [pret/pokestadium](https://github.com/pret/pokestadium) already extracted and
built with your ROM. It produces `pokestadium.wuhb`.

```bash
DEVKITPRO=/opt/devkitpro \
LUS_WIIU=/path/to/libultraship-wiiu \
platform/wiiu/build_wiiu.sh /path/to/pret-pokestadium /path/to/output
```

## How it works

- [ARCHITECTURE.md](ARCHITECTURE.md): what each part is and how they talk to each other.
- [PORTING.md](PORTING.md): how to port another N64 decompilation with this method.
- [LESSONS.md](LESSONS.md): what cost us time, so it does not cost you the same.
- [docs/DEV_NOTES.es.md](docs/DEV_NOTES.es.md): the development notes, in Spanish. Most code comments are in Spanish too.

## Credits

- Port by **Pokethrasher**.
- [pret/pokestadium](https://github.com/pret/pokestadium): the decompilation (`src/`, `include/`, `lib/`, `yamls/`, `linker_scripts/`).
- [EstebanPdN/mario-kart-64-3ds](https://github.com/EstebanPdN/mario-kart-64-3ds): the 3DS backend the port started from.
- [libultraship](https://github.com/Kenix3/libultraship) and [Torch](https://github.com/HarbourMasters/Torch).
- [utsnik/libultraship](https://github.com/utsnik/libultraship) (`wiiu-release`): the Fast3D interpreter and GX2 backend of the Wii U build, with [wut](https://github.com/devkitPro/wut) and devkitPPC.
- [mupen64plus-rsp-hle](https://github.com/mupen64plus/mupen64plus-rsp-hle) (`third_party/`, GPLv2): audio and JPEG.
  Binaries that include it are under GPLv2.
- `stb_image.h` by Sean Barrett. The bottom-screen letters are drawn from the Poppins font (OFL).
- wuhbtool, Floating IPS and Rom Patcher JS for packaging and patching.

## AI use disclosure

AI-assisted development tools were used in this project for implementation, debugging, refactoring, testing
and documentation.

Changes made with AI assistance are reviewed by the maintainer and tested on a real Wii U before they are
accepted. The repository does not include prompts, chat transcripts or other tool state: those are
development artifacts, not project source.

Bug reports and contributions are judged on their technical quality, whether or not AI tools were used.

## Licence

The port's own code, tooling and documentation are under CC BY-NC-SA 4.0: you may copy, fork, modify and
share them with credit, not commercially, and under the same licence. The game, the decompilation and the
third-party components are not covered and keep their own terms. See [LICENSE.md](LICENSE.md).

Pokémon Stadium is © Nintendo / Creatures / GAME FREAK / The Pokémon Company.
This is a fan project, not affiliated with or endorsed by them.
