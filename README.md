# Nitro Refill

Nitro in your car never runs out. You can use the 2, 5 or 10 shots that you bought right after each other, and one comes back every 5 minutes. A small bar under the health and armour bars shows how many are left.

This is one part of [my custom GTA San Andreas mod set](https://github.com/Jorl17/gtasa-mods), the way in which I play the game.

## What you need

- GTA San Andreas **1.0 US** (`gta_sa.exe`). If you have the Steam or the Rockstar version, downgrade it to 1.0 US first.
- [Mod Loader](https://github.com/thelink2012/modloader) and an [ASI loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader).
- [GTA V HUD](https://www.mixmods.com.br/2019/04/gta-v-hud-by-dk22pac-next-gen-old-gen/) 0.925 Next-gen by DK22Pac. The bar is placed for this HUD.
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw), to build the add-on. There is no finished file to download yet.

## Install

1. Install everything under "What you need".
2. Download this repository and build the add-on, see [Build and tests](#build-and-tests). You get the file `AppRecipes.NitroRefill.asi`.
3. Close the game. Make a new folder in `modloader`, for example `modloader/Nitro Refill`, and copy `AppRecipes.NitroRefill.asi` into it.
4. Start the game. Then open `AppRecipes.NitroRefill.log`, which is in the same folder. The line `App Recipes Nitro Refill 1.2.0: active. One shot comes back every 300 seconds.` means that the add-on works.

To remove the add-on, delete that folder.

I normally install my whole game with [App Recipes](https://github.com/Jorl17/app-recipes), my personal installer. You do not need it here.

## How it works

**The original game.** Nitro from a garage has 2, 5 or 10 shots. After each shot it recharges, one is subtracted from the number of shots, and after the last one the nitro is removed.

**What we change:**

- **The nitro stays.** When no shot is left, the game no longer removes the nitro.
- **Every shot can be used at once.** While shots are left, the next one is ready as soon as you let go of the button. Holding the button does not use them all in a row.
- **One shot comes back every 5 minutes,** up to the number that you bought. We read that number from the part that is installed in the car. When you buy nitro again, it is full at once.
- **The flames** of the exhaust fade out in 20 seconds after a shot, as in the original game.

Other drivers with nitro also get their shots back, but they wait 20 seconds between two shots. Unlimited nitro from a cheat or a script does not change.

**The bar.** The number in the middle is how many shots are left. The bar gets shorter during a shot. After that, it shows how far the next shot is that comes back. It is darker when no shot is left. We draw it right after the game has drawn its display. Its position fits the bars of [GTA V HUD](https://www.mixmods.com.br/2019/04/gta-v-hud-by-dk22pac-next-gen-old-gen/), and it is shown only in cars, not on motorcycles.

### Addresses in gta_sa.exe 1.0 US

We read, call or change these addresses:

| Address | Name in the source | What it is |
|---|---|---|
| `0x53E504` | `AFTER_HUD_CALL` | the call right after CHud::Draw in Render2dStuff |
| `0x6A3BD0` | `DO_NITRO_EFFECT` | CAutomobile::DoNitroEffect(float strength) |
| `0x6A3E60` | `STOP_NITRO_EFFECT` | CAutomobile::StopNitroEffect() |
| `0x6A3EA0` | `NITROUS_CONTROL` | CAutomobile::NitrousControl(int shots) |
| `0x6A400E` | `REMOVAL_JUMP` | the jump that keeps the nitro when a shot is left |
| `0x6A409E` | `REFILL_STEP` | the calculation of the recharge in one frame |
| `0x6A40E1` | `REFILL_EFFECT_CALL` | the call for the exhaust effect during the recharge |
| `0x6B2038` | `FRAME_CALL` | the call of NitrousControl in every frame, in CAutomobile::ProcessControl |
| `0x53FF90` | `FIRE_BUTTON` | CPad::GetCarGunFired(), the button for nitro |
| `0x719380` to `0x71A700` | `FONT_...` | the functions of CFont, for the number |
| `0x727B60` | `DRAW_RECT` | CSprite2d::DrawRect |
| `0xB7CD98` | `PLAYER_PED` | CWorld::Players[0].m_pPed |
| `0xC17048` | `SCREEN_HEIGHT` | the height of the screen in pixels |

## Build and tests

Put the `bin` folder of [llvm-mingw](https://github.com/mstorsjo/llvm-mingw) in `PATH` and run this in a shell such as [Git Bash](https://git-scm.com/downloads):

    sh build.sh

The test loads the add-on and runs the nitro code of your own `gta_sa.exe` with it. It does not start the game. Run it in the folder with the built add-on:

    test_nitro_refill.exe <gta_sa.exe>

## Licence

GNU General Public License, version 3, see [LICENSE](LICENSE). GTA San Andreas belongs to Rockstar Games, and the other mods belong to their authors. This project has no connection to them.
