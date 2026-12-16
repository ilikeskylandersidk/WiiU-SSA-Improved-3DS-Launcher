# THIS PROJECT WAS FULLY MADE BY CLAUDE AI

All of the changes in this version were written by Claude, an AI made by Anthropic. The launcher it is based on, the
artwork and the translation mod are other people's work; see [Credits](#credits).

## Gallery

<div align="center">

<img src=".github/images/gallery/slideshow-portal.webp" alt="A slideshow of the three pictures below" width="100%">

<table>
<tr>
<td width="33%"><a href=".github/images/gallery/spyros-adventure-wiiu.jpg"><img src=".github/images/gallery/spyros-adventure-wiiu.jpg" alt="Cynder in Spyro's Adventure, the Wii U game"></a></td>
<td width="33%"><a href=".github/images/gallery/spyros-adventure-3ds.jpg"><img src=".github/images/gallery/spyros-adventure-3ds.jpg" alt="Cynder in Spyro's Adventure, the 3DS game"></a></td>
<td width="33%"><a href=".github/images/gallery/portal-menu-3ds.jpg"><img src=".github/images/gallery/portal-menu-3ds.jpg" alt="The 3DS portal menu, with a card for each Skylander"></a></td>
</tr>
<tr>
<td align="center"><sub>Spyro's Adventure (Wii U)</sub></td>
<td align="center"><sub>Spyro's Adventure (3DS)</sub></td>
<td align="center"><sub>The new portal menu in the 3DS games</sub></td>
</tr>
</table>

<sub>Click a picture to see it in full size. The games and their artwork belong to Activision.</sub>

</div>

<div align="center">

<img src=".github/images/banner.png" alt="Skylanders: Core of Light" width="100%">

# WiiU SSA + Improved 3DS Launcher

**A changed version of [Skylanders: Core of Light](https://github.com/tsapZ/SkylandersCoreOfLight) by tsapZ.**<br>
Spyro's Adventure runs from the **Wii U** game, and the five 3DS games get a settings screen of their own.

</div>

> This is an unofficial fan project, and it is not the original launcher. Please report problems with this version
> here, not to tsapZ. For the original, with ready-made downloads and the Xbox 360 version of Spyro's Adventure, go to
> [tsapZ/SkylandersCoreOfLight](https://github.com/tsapZ/SkylandersCoreOfLight).

> **No game is included,** in any form: no game files, no translation files, no figures and no ready-made Spyro's
> Adventure program (it would hold the game's own code). You need your own copies of the games.

## Why this version exists

- **I prefer Toys for Bob's Spyro's Adventure.** The Wii U version was made by Toys for Bob, the studio that created
  Skylanders. The Xbox 360 version, which the original launcher uses, is a port by XPEC.
- **The 3DS side needed more.** At the time of writing (December 2026), the original launcher has no settings screen
  for the 3DS games. Their portal is a simple list of your own figure files, and does not save progress to them. Here
  the launcher has full 3DS settings, and the games get a proper portal menu with every Skylander that saves progress.
  The portal menu and some settings are changes to the games themselves, so they need a [build of your own](3ds/README.md).

The 3DS games still need your own **European** copies, as in the original.

## What is different here

- **Spyro's Adventure is the Wii U game.** The card starts a PC port of the Wii U version, which came out only in
  Japan, instead of the Xbox 360 one. No emulator is used. The port's code is in [`spyro-wiiu`](spyro-wiiu/README.md).
- **Its language is picked in the launcher's settings,** not on a flag screen in the game.
- **PlayStation buttons in Spyro's Adventure.** The game shows Cross, Circle, Square and Triangle. The other console
  games normally show Xbox buttons.
- **A settings screen for the 3DS games:** picture, layout, controls, sound and portal, before you start them.
- **A proper portal menu in the 3DS games,** for builds made with the changes in [`3ds`](3ds/README.md).
- **A Steam Deck version** of the launcher, Spyro's Adventure and the 3DS games. See [Steam Deck](#steam-deck).
- **This copy does not update itself,** because an official update would replace the changes. The other games still
  get their updates from tsapZ.

It is based on Core of Light 0.7.0-beta.2.

## The games

| Game | What you need |
|---|---|
| Spyro's Adventure | your own Japanese **Wii U** copy, as a **`.wua` file** or an **extracted folder** (with `code` and `content` in it), and the port built from [`spyro-wiiu`](spyro-wiiu/README.md) |
| Giants, Swap Force, Trap Team, SuperChargers, Imaginators | your own Xbox 360 discs; the launcher downloads tsapZ's ports |
| The five 3DS games | your own European cartridges; the launcher downloads tsapZ's ports |

Wii U files in other formats (`.wud`, `.wux`, or `.app` files) are still encrypted and don't work directly. The
[port's guide](spyro-wiiu/README.md#which-game-format-to-use) shows what to do with each one.

The new 3DS portal menu and some 3DS settings, such as 60 FPS and 5x and 6x resolution, only work in a 3DS game built
with my changes. The code and steps are in [`3ds`](3ds/README.md). In tsapZ's ready-made 3DS ports, those settings do
nothing.

## Spyro's Adventure: get the translation mod

**I strongly recommend [Emanuel's translation mod](https://youtu.be/8DbQCUftKTg).** It is the one I use. The Wii U game is in Japanese only, and the mod adds English and
nine more languages, with voices and text. The port is built with it.

**It is worth having even if you only want English.** It is more than a translation: it also has much sharper text
(the font pictures are 3 to 6 times the size of the original's), fixes titles that didn't fit on the screen, and makes
the web codes compatible with the Wii version's. You can leave out every extra language and keep these improvements.

- Get it from [Emanuel's video](https://youtu.be/8DbQCUftKTg). The download links are in the
  description, and Emanuel asks people to share the video because the links can change.
- The mod is Emanuel's work and contains parts of the game, so it is not included here.

**You don't patch your game file with it.** Emanuel's mod is a folder of files, not a `.wua`. You put it next to the
port as shown below, and your own `.wua` or extracted folder stays as it is.

**Where to put it:**

1. Download the normal version, not the one called "Patchless", and unzip it.
2. Find the folder that has `patches.txt`, `rules.txt` and a folder named `content` in it.
3. Rename that folder to `ssa_translation_mod` and move it into `spyro-wiiu\reference` (make `reference` if it isn't
   there). This file should now exist: `spyro-wiiu\reference\ssa_translation_mod\patches.txt`.
4. Open `spyro-wiiu\languages.cmd`, tick the languages you want and press **Apply**. This also adds the PlayStation
   buttons.
5. Build the game with the steps in [`spyro-wiiu/README.md`](spyro-wiiu/README.md). Your own Wii U copy has to be in
   place before step 4, as that page shows. Your copy is only read, never changed.

**You choose the languages.** English is always there. Danish, Dutch, Finnish, French, German, Italian, Norwegian,
Spanish and Swedish are optional, and you switch between the ones you kept in the launcher's settings.

**To delete languages you don't want:**

1. Close the game.
2. Open `spyro-wiiu\languages.cmd`. Remove the tick from each language you don't want. English always stays.
3. Press **Apply** and wait until it says `done`. Their files are then gone from the game, and the mod's other
   improvements stay. You don't need to build the game again.

Please don't delete language files by hand. Some files are shared by all languages, and the game needs them. The mod you
downloaded, in `spyro-wiiu\reference\ssa_translation_mod`, still holds every language. You can delete that folder to
save more space, but you need it again if you want to change the languages later.

**Russian is optional too, and has not been fully tested.** Some lines have no Russian text or voice, so there may be
missing translations and audio, which stay in English. It also needs files from your own PS3 copy of the game.

## Steam Deck

The launcher, Spyro's Adventure (Wii U) and the 3DS games can also run on a **Steam Deck**, without Proton or an
emulator. The [Steam Deck guide](steam-deck/README.md) has every step, from building it on your Windows PC to adding it
to Steam, as well as the controls and the graphics settings I recommend.

There is no ready-made download for the Deck either, because the finished games contain parts of the original games. You
build it from your own copies, and the result is for your own Deck only.

To open the Portal of Power on the Deck, hold **View** and press **Menu** (the two small buttons beside the screen).

## Building

There is no ready-made download yet. You need Windows 10 or 11, Git, CMake, Ninja and the Visual Studio 2022 Build
Tools with C++. In the **x64 Native Tools Command Prompt**:

```
git clone --recursive https://github.com/ilikeskylandersidk/WiiU-SSA-Improved-3DS-Launcher.git
cd WiiU-SSA-Improved-3DS-Launcher
cmake --preset release
cmake --build --preset release
```

The launcher is then `out\build\release\coreoflight.exe`. For Spyro's Adventure, follow
[`spyro-wiiu/README.md`](spyro-wiiu/README.md) as well.

How the rest of the launcher works (figures, saves, profiles, achievements, controls) is in
[docs/launcher.md](docs/launcher.md) and in the
[original's README](https://github.com/tsapZ/SkylandersCoreOfLight#readme).

## Credits

- **[tsapZ](https://github.com/tsapZ)**: [Core of Light](https://github.com/tsapZ/SkylandersCoreOfLight), the launcher
  this is made from (MIT), and the Xbox 360 and 3DS ports it downloads.
- **Emanuel**: the [translation mod](https://youtu.be/8DbQCUftKTg) for the Wii U game.
- **[Tekken-Tag-2-Recompiled](https://github.com/xruanzin/Tekken-Tag-2-Recompiled)** (MIT, Petexy / Linexy): the Wii U
  recompiler and runtime that the Spyro's Adventure port started from.
- **[morpheus284](https://github.com/morpheus284)**: the card frames, bottom bar, background and icon, under
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) (`assets/ui/morpheus284`). The banner is made from them.
- **[Laytonator2](https://github.com/Laytonator2)**: the PlayStation button pictures, under
  [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
- **[skylanders-portal](https://github.com/TheBiemGamer/skylanders-portal)** by TheBiemGamer (MIT), in tsapZ's fork.
- **[mitch030504](https://github.com/mitch030504)**: the Linux port of the launcher and the games.
- **[SkyP4tcher](https://github.com/SkyP4tcher)**: the converters behind the Wii U figures (LGPL-2.1-or-later,
  downloaded separately).
- **[3dsrecomp](https://github.com/nathsou/3dsrecomp)** by nathsou: what the 3DS ports are built on (EUPL-1.2).
- **[Dear ImGui](https://github.com/ocornut/imgui)** (MIT), **[stb_image](https://github.com/nothings/stb)** (public
  domain / MIT), **[ZArchive](https://github.com/Exzap/ZArchive)** (MIT-0), **[zstd](https://github.com/facebook/zstd)**
  (BSD), **[Noto Sans](https://github.com/notofonts/latin-greek-cyrillic)** (SIL OFL, `fonts/OFL.txt`), **SDL2** (zlib)
  and **[AMD's address library](https://github.com/decaf-emu/addrlib)** (MIT).
- Figure save data builds on public research, among others **[SkyReader](https://github.com/reedstrm/SkyReader)**.
  Reading Xbox discs follows [extract-xiso](https://github.com/XboxDev/extract-xiso) and [Xenia](https://xenia.jp).

The changes in this version were fully made by [Claude](https://claude.ai), an AI. tsapZ says almost all of the original's
code was too.

## License

MIT, see [LICENSE](LICENSE); the Wii U port has its own copy in [spyro-wiiu/LICENSE](spyro-wiiu/LICENSE). The 3DS
changes in [`3ds`](3ds/README.md) are under the EUPL-1.2. Artwork and
fonts keep the licences named above. Skylanders is a trademark of Activision. This project is not affiliated with or
endorsed by Activision, Nintendo, Microsoft or Sony.
