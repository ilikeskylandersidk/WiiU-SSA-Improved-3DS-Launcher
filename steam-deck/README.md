# The Steam Deck version

The same launcher for the Steam Deck, with Spyro's Adventure (Wii U) and the 3DS games built to run on it directly. No
Windows layer (Proton) and no emulator is used.

**There is no ready-made download.** The finished games contain parts of the original games, so you build them on your
Windows PC from your own copies and then copy one file to your Deck. **Never share or upload that file.**

I play it on a Steam Deck OLED. Spyro's Adventure (Wii U) and the 3DS games run great there with the
[recommended settings](#recommended-graphics-settings) below.

## What you need

- A Windows 10 or 11 PC, with the Windows version of the games you want already built and working:
  [Spyro's Adventure](../spyro-wiiu/README.md), the [3DS games](../3ds/README.md), or both.
- [MSYS2](https://www.msys2.org), [Git](https://git-scm.com) and [Python 3](https://www.python.org).
- About 2 GB for the tools. Each game also takes its own size on the PC and on the Deck. Spyro's Adventure with every
  language is the biggest, at about 20 GB, so untick the languages you don't want in `spyro-wiiu\languages.cmd`.

## Build it on the PC

Open PowerShell in this folder (`steam-deck`) and first allow scripts in this window:

```
Set-ExecutionPolicy -Scope Process Bypass
```

Then:

1. Get the Linux libraries, once. They come from Debian, SDL and Khronos:

   ```
   .\setup.ps1
   ```
2. Build the launcher, and then the games you want. Leave out the lines you don't need:

   ```
   .\build.ps1 launcher
   .\build.ps1 spyro
   .\build.ps1 3ds -Recomp C:\path\to\3dsrecomp -Games ssa,giants,sf,tt,scr
   ```

   The 3DS names are `ssa` (Spyro's Adventure), `giants`, `sf` (Swap Force), `tt` (Trap Team) and `scr` (SuperChargers
   Racing).
3. Pack everything with your own game files:

   ```
   py pack.py
   ```

   This makes `out\Skylanders-SteamDeck.tar`. It only holds the games you built.

If MSYS2 is not in `C:\msys64`, add `-Msys2 "D:\your\msys64"` to the `setup.ps1` and `build.ps1` lines, and
`--msys2 "D:\your\msys64"` to the `pack.py` line.

## Put it on the Deck

1. On the Deck, press the **Steam** button, then **Power** > **Switch to Desktop**.
2. Copy `Skylanders-SteamDeck.tar` to your Home folder, for example with a USB stick. Format the stick as exFAT, because
   FAT32 can't hold a file this big.
3. Right-click the file and choose **Extract** > **Extract archive here**. You get a folder called `Skylanders`. Keep it
   on the Deck's own drive or on an SD card that the Deck formatted.
4. Open the folder, right-click `Skylanders.sh` and choose **Add to Steam**.
5. Go back to Gaming Mode. The launcher is in your library under **Non-Steam**.

Your saves, figures and settings are all in that `Skylanders` folder. Deleting it deletes them too.

**To update later,** build again and run `py pack.py --programs`. Extract the small `Skylanders-SteamDeck-update.tar` in
the same place and let it replace the files. Your saves and settings stay.

## Controls

| What | Press |
|---|---|
| Portal of Power, in Spyro's Adventure | hold **View** and press **Menu**, or press both sticks in |
| Portal of Power, in the 3DS games | hold **View** and press **Menu** |
| The launcher's page with the 3DS games | press the right stick in |
| Settings in the launcher | **Y** |

View and Menu are the two small buttons beside the screen. Spyro's Adventure shows PlayStation buttons on the Deck too:
Cross is **A**, Circle is **B**, Square is **X** and Triangle is **Y**.

## Recommended graphics settings

These are the settings I use on my Steam Deck OLED, and Spyro's Adventure and the 3DS games run great with them. They are
the defaults: a new copy starts with them, so you don't have to change anything for those games. The Deck's screen has
1280x800 pixels, so higher settings mostly cost speed and battery.

| Games | Settings |
|---|---|
| Spyro's Adventure | Resolution **1x**, 3D world **Sharper**, Sharpening **A little**, Texture filtering **16x**, **60 fps** |
| 3DS games | the **Steam Deck** picture preset (3x resolution, 2x edge smoothing, 8x texture filtering), **60 fps** |
| The other console games | if one is slow, try the **Performance** preset and **Native Vulkan** under *Graphics interface*, then restart the game |

On a Steam Deck OLED, also open the **...** menu > **Performance** and set the **Frame Limit** to 60.

## If it does not start

In Desktop Mode, open Konsole and type `bash ~/Skylanders/Skylanders.sh`. It says what is wrong. To only check whether
anything is missing, type `bash ~/Skylanders/Skylanders.sh --check`. Spyro's Adventure also writes
`SSAPort/build/runtime/ssaport.log` in that folder.

## Licences

The scripts here are MIT, like the launcher. SDL3 is under the zlib licence. The Linux libraries come from
[Debian](https://www.debian.org), each under its own licence, and the packed file is for your own Deck only.
