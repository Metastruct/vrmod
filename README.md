# VRMod module

[![Report a problem](https://img.shields.io/badge/Report_a_problem-d73a4a?style=for-the-badge&logo=github)](https://github.com/Metastruct/vrmod/issues/new)
[![All issues](https://img.shields.io/badge/All_issues-444444?style=for-the-badge&logo=github)](https://github.com/Metastruct/vrmod/issues)

The binary module that VRMod needs to connect Garry's Mod to your headset. **You need two things to play in VR:**

1. **This module.** Every player who wants to use VR installs it, see Download.
2. **The addon: [Metastruct/vrmod-addon](https://github.com/Metastruct/vrmod-addon).** Servers that have it send it to you.
   Problems with menus, hands or controls belong there.

> [!WARNING]
> **Experimental, and mostly written by AI.** This is an altered version, not the original VRMod module.
> The changes listed under "Our changes" were written with Claude (Anthropic) and directed and tried out by a person.
> They were tested on few computers, and nobody has reviewed all of the code. A binary module can crash the game.

## Why this exists

The [Metastruct](https://metastruct.net) servers use VRMod, so we keep a version that works with them and with the current game.
Neither the module nor our addon is on the Steam Workshop. For now they are maintained for Metastruct, and other servers may need changes.

## Usage

You need the module and the addon first, see [Download](#download).

1. Turn on the headset and controllers and start SteamVR.
2. Start Garry's Mod from Steam as usual, on the desktop.
3. Join a server that has the addon.
4. Open the console, enter `vrmod_start`, then close the console and all menus. VR starts when they are closed.
   Until then the headset doesn't show the game.
5. `vrmod_stop` (older versions: `vrmod_exit`) leaves VR again. `vrmod` opens the settings.

The buttons and menus are explained in [Controls and menus](https://github.com/Metastruct/vrmod-addon/blob/experimental/CONTROLS.md).

### Linux with Monado

[Monado](https://vronlinux.org/docs/fossvr/monado/) replaces SteamVR and has less lag: with our Valve Index, turning the head lagged noticeably in SteamVR and not in Monado.
Games made for SteamVR also need [xrizer](https://vronlinux.org/docs/fossvr/xrizer/) to run on it. The [guide on vronlinux.org](https://vronlinux.org/docs/fossvr/) explains how to set up both and which headsets work.

**Once:**

1. Install Monado. The usual way is [Envision](https://vronlinux.org/docs/fossvr/envision/).
2. Get [xrizer](https://github.com/Supreeeme/xrizer#download--usage). If Envision didn't build it for you, unpack it to `~/.local/share/xrizer`.
3. In Steam, right click on Garry's Mod, Properties, Launch Options. Enter this, with your own path:
   ```
   bash "/home/YOURNAME/.local/share/Steam/steamapps/common/GarrysMod/gmod-monado" %command%
   ```
   `gmod-monado` comes with the Linux download below. It tells the game to use Monado and xrizer, and asks what to do if something is missing.
4. To see your desktop in VR, add [WayVR](https://vronlinux.org/docs/fossvr/wayvr/). Envision can start it together with Monado: Preferences, [Plugins](https://vronlinux.org/docs/fossvr/envision/#plugins).

**Every time:**

1. Close SteamVR.
2. **Turn on the headset, both controllers and the trackers first**, then start Monado, in Envision with Start. It only finds what is on when it starts.
3. Start the game from Steam, join a server and enter `vrmod_start`, as above.
4. When you are done, enter `vrmod_stop` (older versions: `vrmod_exit`) before you stop Monado. Otherwise the game crashes, which happens in xrizer, not in VRMod.

If you stop Monado, start the game again too. For fewer than two controllers, put `CONTROLLERS=1` (or `0`) in front of `bash`.
To use SteamVR again, put `GMOD_VR=0` there. The other settings are explained at the top of the file.

> [!NOTE]
> `gmod-monado` is new. We tried its parts, but not yet a whole game started from Steam with it. It doesn't work with Steam from Flatpak.

## Download

**Only for the 64-bit game:** choose the beta branch `x86-64` in Steam (right click on the game, Properties, Betas).
The 32-bit game is not supported. It can't use enough memory for VR, and nobody has tested it.

| | |
|---|---|
| **Windows** | **[vrmod-windows.zip](https://github.com/Metastruct/vrmod/releases/latest/download/vrmod-windows.zip)** |
| **Linux** | **[vrmod-linux64.zip](https://github.com/Metastruct/vrmod/releases/latest/download/vrmod-linux64.zip)** |

1. Close Garry's Mod.
2. Unpack the file into the `GarrysMod` folder, the one that has the `garrysmod` folder in it. Replace older files.
   To find it in Steam: right click on the game, Manage, Browse local files.

   Afterwards these files should be there, if Steam is in its usual place:

   **Windows**
   ```
   C:\Program Files (x86)\Steam\steamapps\common\GarrysMod\garrysmod\lua\bin\gmcl_vrmod_win64.dll
   C:\Program Files (x86)\Steam\steamapps\common\GarrysMod\bin\win64\openvr_api.dll
   ```

   **Linux**
   ```
   /home/YOURNAME/.local/share/Steam/steamapps/common/GarrysMod/garrysmod/lua/bin/gmcl_vrmod_linux64.dll
   /home/YOURNAME/.local/share/Steam/steamapps/common/GarrysMod/garrysmod/lua/bin/libopenvr_api.so
   /home/YOURNAME/.local/share/Steam/steamapps/common/GarrysMod/gmod-monado   (only needed for Monado)
   ```
3. Start VR as described under [Usage](#usage).

Modules for Linux end in `.dll` too, that is right.
The builds do not support Vive eye and lip tracking (SRanipal), its SDK can't be downloaded freely.

## Who made it

- **Catse** made the original VRMod and its module (zlib licence). The original repository is no longer online.
- **[Pescorr](https://github.com/Pescorr/gmod_vrmod_semioffcial_module)** made the semiofficial module. This version is based on its v103,
  and the first two commits here are theirs. It brought the newer OpenVR, keyboard input (Windows only), overlays, frame timing, skeletal data
  and device properties.
- **Metastruct** made the changes below.

## Our changes

### Windows and Linux

- `SetFpsLimit` and `SetUnfocusedFpsLimit`: change the game's frame rate limits for VR
- `SetVoiceLoopback`: turns on `voice_loopback`, for the speech bubble of the player
- `SetApplicationKey`: VRMod can be its own application in SteamVR, with its own bindings
- `IsDashboardVisible`: tells whether the SteamVR menu is open
- A message in the console when the headset rejects a picture, instead of a black screen without a reason
- The position of the headset always uses the standing tracking space, like everything else

The first two change settings that Garry's Mod does not let addons change. Each function can change only its one setting.

### Windows

- `SendKeyEvent` can be given the scan code of a key, for the number pad and other keyboard layouts
- GitHub builds the module, with the `openvr_api.dll` that it needs
- `build.bat` downloads the OpenVR `.lib` files by itself

### Linux

- Multicore rendering (`SetThreadedFrames` and `QueueFrame`)
- VR can be stopped and started again without restarting the game. After a restart of SteamVR the game still has to be restarted
- Trackers for waist and feet also work with Monado and xrizer. The roles are read from SteamVR's settings
- VR starts inside Steam's Linux container, where the check for a headset always failed. A missing headset is only noticed when VR starts
- The action manifest is found when the game was not started from its own folder
- Text with letters other than A to Z is no longer cut off
- `build.sh` builds the module

### What was tested

| | |
|---|---|
| Linux | Valve Index with three trackers, with SteamVR and with Monado + xrizer |
| Windows | A short test only |

Known problem on Linux: SteamVR can get slower and slower. That is not fixed. Monado with xrizer does not have it.

## Building

**Windows:** Visual Studio 2019 or 2022 with C++, then `build.bat`. It only finds the 2019 Build Tools by itself. For any other version
or edition, set `VCVARS` to the path of its `vcvarsall.bat` first. The module ends up in `install/`. The game also needs `openvr_api.dll`
from [Valve's OpenVR 2.15.6](https://github.com/ValveSoftware/openvr/tree/v2.15.6/bin/win64) in `GarrysMod/bin/win64/`.

**Linux:** `g++`, `curl` and the OpenGL headers (`libgl-dev` on Debian and Ubuntu), then `./build.sh`. Copy both files from `build/` to `garrysmod/lua/bin/`.

**GitHub:** every push builds both modules, see the [Actions tab](https://github.com/Metastruct/vrmod/actions). Pushing a tag also makes a release.

## Licence

- Module: zlib, see [LICENSE](LICENSE)
- OpenVR: BSD-3-Clause, see [deps/openvr/LICENSE_openvr.txt](deps/openvr/LICENSE_openvr.txt)
