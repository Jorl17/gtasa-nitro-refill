# Nitro Refill

Nitro never runs out: it refills after each shot, and a bar shows the charge.

An add-on for GTA San Andreas. It is part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game. That repository lists all the parts.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). Other versions have other addresses, and Steam and Rockstar copies must be downgraded first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [GTA V HUD](https://www.mixmods.com.br/2019/04/gta-v-hud-by-dk22pac-next-gen-old-gen/) 0.925 Next-gen by DK22Pac, for the place of the bar.

## Install

1. Install everything under "What you need".
2. Build the add-on, see "Build". There are no ready builds here yet.
3. Close the game and put the `.asi` file into a new folder in `modloader`, for example `modloader/Nitro Refill/`.
4. Start the game. The `.log` file next to the add-on says whether it works. To remove the add-on, delete the file again.

I install my own setup with [App Recipes](https://github.com/Jorl17/app-recipes), my personal tool that puts a whole modded game together from a recipe. You do not need it for this add-on.

## Details

A plugin for GTA San Andreas 1.0 US with GTA V HUD. Nitro never runs out, a refill takes 5 minutes after every shot, and a bar under the health and armour bars shows the charge.

The changes are in `CAutomobile::NitrousControl`:

- `0x6A3FB9`: we remove the instruction that subtracts one from the number of shots left.
- `0x6A409E`: we use our own refill rate, and leave out the share for the gas pedal.
- `0x6A40E1`: the exhaust effect fades out in 20 seconds after a shot, as in the original game, and not over the whole refill.

We draw the bar from the call at `0x53E504`, right after the game draws the HUD. It is full and bright when the nitro is ready, drains during a shot, and is dim while it refills. Cars driven by other characters use the same nitro code.

### Build and test

`sh build.sh` requires llvm-mingw (i686) in PATH.

`test_nitro_refill.exe <gta_sa.exe>` runs the game's nitro code with the built plugin.

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods to their authors. This project has no connection to them.
