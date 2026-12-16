# Spyro's Adventure (Wii U) for Windows

A PC port of the Wii U version of Skylanders: Spyro's Adventure. Tools in this folder translate the program in **your
own copy** of the game into a Windows program. Nothing of the game is included, and the finished program must not be
shared, because it holds the game's code.

It is made for one build of the game: title `0005000010142D00`, version 0 (Japan).

## What you need

- Your own Wii U copy, as a **`.wua` file** or an **extracted folder** (see below).
- Emanuel's translation mod, from [his video](https://www.youtube.com/watch?v=8DbQCUftKTg) (links in the description).
  The build needs it. Made and tested with version 6 of the mod.
- Windows 10 or 11, [Git](https://git-scm.com), [CMake](https://cmake.org), [Ninja](https://ninja-build.org),
  [Python 3](https://www.python.org) and the [Vulkan SDK](https://vulkan.lunarg.com).
- Visual Studio 2022 **Build Tools** in their normal folder, with C++, the *C++ Clang compiler* and *vcpkg*.

## Which game format to use

| What you have | What to do |
|---|---|
| **`.wua`** (Cemu's single-file format) | Works. Unpack it with the command in step 1 below. |
| **Extracted folder** with `code`, `content` and `meta` in it | Works as it is. |
| `.wud`, `.wux`, or a folder of `.app` and `.h3` files | Does not work directly. These are still encrypted, so turn them into one of the two above first. |

A `.wua` that was already patched with
[JessicaIn3D's English translation](https://gamebanana.com/mods/720366) works too, because that patch does not change
the game's program. You still need Emanuel's mod for the build.

It has to be the **Japanese Wii U** version. Discs or files from the Wii, Xbox 360, PS3 or 3DS do not work here.

## Building

1. Put the game in place.
   - **From a `.wua`:** run these two commands in this folder, with the path to your own file:

     ```
     py -m pip install zstandard
     py tools\wua_extract.py "C:\path\to\your game.wua" game\extracted
     ```
   - **From an extracted folder:** copy `code`, `content` and `meta` into `game\extracted\0005000010142d00_v0`.

   Either way, this file should now exist: `game\extracted\0005000010142d00_v0\code\tfbGame_cafe.rpx`.
2. Download the mod's normal version, not the one called "Patchless", and unzip it. Put the folder that has
   `patches.txt` and `content` in it here, named `ssa_translation_mod`, so that this file exists:
   `reference\ssa_translation_mod\patches.txt`.
3. In this folder, run these one after the other:

```
powershell -ExecutionPolicy Bypass -File get-libraries.ps1
.\tools\recomp\build.cmd
.\languages.cmd
.\runtime\build.cmd
```

`languages.cmd` opens a window where you tick the languages you want, and can be run again later. The program ends up
in `build\runtime`.

4. Tell the launcher where it is: make a text file named `coreoflight.ini` next to `coreoflight.exe` with these two
   lines, using your own folders:

```
ssa = C:\path\to\spyro-wiiu\build\runtime
ssa_disc = C:\path\to\spyro-wiiu\game\extracted\0005000010142d00_v0
```

## Buttons

`languages.cmd` also draws PlayStation buttons over the mod's A, B, X and Y. The pictures are
[Laytonator2's](tools/mod/playstation_buttons/README.md). The triggers, sticks and D-pad pictures stay as the mod has
them, and the controls diagrams are not changed.

## Russian (not fully tested)

Russian comes from the PS3 game, so it needs files from your own PS3 disc: the sound files in
`PolishRussianVoices\audio`, the text in `PolishRussianVoices\text\rus`, the font in
`PolishRussianVoices\textures` and the cutscenes in `PolishRussianVoices\movies`. There is no tool here that
takes them off the disc. The cutscenes also need FFmpeg.

It has not been played through. About three quarters of the text lines are in Russian. Most voice lines are, but some
are missing. Whatever is missing stays in English.

## Licence

MIT, see [LICENSE](LICENSE). The recompiler, and much of the runtime, come from
[Tekken-Tag-2-Recompiled](https://github.com/xruanzin/Tekken-Tag-2-Recompiled) (commit 842fd65).
