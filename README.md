# Pokémon Stadium 3DS & Wii U

Native ports of Pokémon Stadium (N64, US 1.0) for Nintendo 3DS and Wii U, built from the
[pret/pokestadium](https://github.com/pret/pokestadium) decompilation.

**Website: [pokemon-stadium-3ds.netlify.app](https://pokemon-stadium-3ds.netlify.app/)**: what the port is,
what you need and how to install it.

This repository contains **no game data**. You need your own copy of the game.

## Branches

This branch (`main`) only has the architecture of the project. Each console has its own branch, with its own
code, build and instructions. The branches do not share history with `main` and are never merged into it.

| Branch | Console | |
|---|---|---|
| [`3ds`](https://github.com/ChonkHouseDev/pokestadium-3ds/tree/3ds) | Old 3DS and New 3DS | Patch `pokestadium_v_<version>_cia.bps` → `.cia` for FBI |
| [`new3ds`](https://github.com/ChonkHouseDev/pokestadium-3ds/tree/new3ds) | New 3DS | Work only for New 3DS (starts as a copy of `3ds`) |
| [`wiiu`](https://github.com/ChonkHouseDev/pokestadium-3ds/tree/wiiu) | Wii U (Aroma) | Patch `pokestadium_v_<version>_wuhb.bps` → `.wuhb` for `sd:/wiiu/apps/` |

The patches are in [Releases](https://github.com/ChonkHouseDev/pokestadium-3ds/releases/latest). Apply the one for
your console to your `.z64` with [Rom Patcher JS](https://www.marcrobledo.com/RomPatcher.js/): everything happens in
your browser and your ROM never leaves your computer. Only the US 1.0 ROM works.

## How it works

- [ARCHITECTURE.md](ARCHITECTURE.md): what each part is and how they talk to each other.
- [PORTING.md](PORTING.md): how to port another N64 decompilation with this method.
- [LESSONS.md](LESSONS.md): what cost us time, so it does not cost you the same.
- [docs/DEV_NOTES.es.md](docs/DEV_NOTES.es.md): the development notes, in Spanish. Most code comments are in Spanish too.

These documents follow the 3DS port, where the method started. The Wii U port shares the game code and the
3DS bottom screen (shown on the GamePad); its own parts are in `platform/wiiu/` of the `wiiu` branch.

## Credits

- Port by **Pokethrasher**.
- [pret/pokestadium](https://github.com/pret/pokestadium): the decompilation.
- [EstebanPdN/mario-kart-64-3ds](https://github.com/EstebanPdN/mario-kart-64-3ds): the 3DS backend the port builds on.
- [libultraship](https://github.com/Kenix3/libultraship) and [Torch](https://github.com/HarbourMasters/Torch);
  [utsnik/libultraship](https://github.com/utsnik/libultraship) (`wiiu-release`) for the Wii U Fast3D interpreter and GX2 backend.
- [mupen64plus-rsp-hle](https://github.com/mupen64plus/mupen64plus-rsp-hle) (GPLv2): audio and JPEG.
  Binaries that include it are under GPLv2.
- `stb_image.h` by Sean Barrett. The bottom-screen letters are drawn from the Poppins font (OFL).
- makerom (3DSGuy/Project_CTR), bannertool, wuhbtool, Floating IPS and Rom Patcher JS for packaging and patching.

## AI use disclosure

AI-assisted development tools were used in this project for implementation, debugging, refactoring, testing
and documentation.

Changes made with AI assistance are reviewed by the maintainer and tested on real hardware (Old 3DS, New 3DS, Wii U) before they are
accepted. The repository does not include prompts, chat transcripts or other tool state: those are
development artifacts, not project source.

Bug reports and contributions are judged on their technical quality, whether or not AI tools were used.

## Licence

The port's own code, tooling and documentation are under CC BY-NC-SA 4.0: you may copy, fork, modify and
share them with credit, not commercially, and under the same licence. The game, the decompilation and the
third-party components are not covered and keep their own terms. See [LICENSE.md](LICENSE.md).

Pokémon Stadium is © Nintendo / Creatures / GAME FREAK / The Pokémon Company.
This is a fan project, not affiliated with or endorsed by them.
