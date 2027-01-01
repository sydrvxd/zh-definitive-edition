# ZH Definitive Edition

**EA has not endorsed and does not support this product.**

A free, unofficial mod for Command & Conquer Generals Zero Hour: the engine rebuilt for 64-bit Windows and Direct3D 11,
LAN matches that repair themselves, simulated debris, and room for new models.

[Website with pictures and film](https://zhdefinitive.sydrv.de/en/) · [Deutsche Fassung dieser Datei](README.de.md)

## What is in here

The source code of the engine, its tests, its tools and its menu pictures. You need your own installed copy of Zero Hour to play.
Of the original game, this repository holds only what EA published together with the source code, and a few effect definitions that
GeneralsX already contains. The new models and textures of the mod are not in here.

**The program does not start from this source alone.** It expects `Packs/AdvancedAI.pack`, the scripts of AdvancedAIMod by Lion, r42 and AEI.
That mod belongs to its authors, so it is not included.

This is work in progress. So far it has been tested on a single PC only. Two real computers, internet play and the campaign have not been tested yet.

| Folder | Content |
|---|---|
| `Core/GameEngine` | Game core: user interface, network, files |
| `Core/GameEngineDevice` | Connection to the graphics |
| `Core/Definitive` | Modern layer: graphics driver, sound, video, window and input, physics, diagnostics |
| `Core/Libraries` | 3D library, maths, compression |
| `Game/Code` | Game rules, computer opponents, saved games |
| `Tests` | Automated tests |
| `Tools` | Installer, picture and effect tools |

## Building

You need Visual Studio 2019 or newer with C++, PowerShell 7, [vcpkg](https://github.com/microsoft/vcpkg), and recent versions of CMake and Ninja in your `PATH`.
Install the libraries from `vcpkg.json` into a folder of your choice, then tell the script where they are:

    $env:VCPKG_ROOT = 'C:\vcpkg'
    vcpkg install --triplet x64-windows --x-feature=ffmpeg --x-feature=tests --x-install-root=C:\zh-libs
    pwsh build.ps1 -Installed C:\zh-libs

The result is `build/win64/Game/ZHDefinitive.exe`. `pwsh build.ps1 -Installed C:\zh-libs -Tests` builds and runs the unit tests, no game needed.
So far the project has only been built on the computer it is developed on. If a step fails for you, please open an issue.

Everything else, including the test matches between computer opponents, is described in [README.de.md](README.de.md) (German).

## How this repository works

Development happens elsewhere. This repository receives finished states as single commits, so it has no detailed history.
Each commit names the internal state it was made from.

## Origin and licence

This is a **modified version** of the source code of Command & Conquer Generals Zero Hour, which Electronic Arts released in 2025
under the GNU General Public License v3 with additional terms. It is not the original program and not a product of EA.
The full text is in [LICENSE.md](LICENSE.md).

It builds on the work of

- [Electronic Arts](https://github.com/electronicarts/CnC_Generals_Zero_Hour) and the original development team
- [TheSuperHackers/GeneralsGameCode](https://github.com/TheSuperHackers/GeneralsGameCode) and its contributors
- [fbraz3/GeneralsX](https://github.com/fbraz3/GeneralsX) and its contributors, the direct foundation (state b00b5ef95)

All authors, libraries and their licences are listed in [CREDITS.md](CREDITS.md).
Command & Conquer, Generals and Zero Hour are trademarks of Electronic Arts.
