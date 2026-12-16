# Changes to the 3DS games

The launcher downloads tsapZ's ready-made 3DS ports by itself. This folder holds our changes to them, for people who
want to build the games themselves:

- **A full portal menu** that opens by itself when the game asks for a Skylander, or with Select + Start. It lists
  every Skylander by group, not only the figure files you already have.
- **Progress is saved to the figure files,** after a backup of each file.
- **More settings:** 60 FPS, 5x and 6x resolution, filling the screen, vsync, button layout, portal options and full
  gold.

`skylanders-3ds.patch` applies to [tsapZ/3dsrecomp](https://github.com/tsapZ/3dsrecomp), commit
`5178d72138f464511bae002575019e4382cd5c69`. No game files are included, and a finished game program must not be shared,
because it holds the game's code.

## Building

You need your own **European** cartridge dump and the tools that project's README lists for Windows, plus
`mingw-w64-clang-x86_64-hidapi`. In MSYS2's CLANG64 shell:

```sh
git clone https://github.com/tsapZ/3dsrecomp.git
cd 3dsrecomp
git checkout 5178d72138f464511bae002575019e4382cd5c69
git apply /path/to/this/folder/skylanders-3ds.patch
```

Then build the game as that README says. The names are `ssa`, `giants`, `sf`, `tt` and `scr`. Put the finished `.exe`
and the DLLs it needs in a `3DS` folder next to `coreoflight.exe`, under the game's name, for example
`3DS\Skylanders Swap Force 3DS\sf.exe`. The launcher then starts that one.

The folder names are `Skylanders Spyros Adventure 3DS`, `Skylanders Giants 3DS`, `Skylanders Swap Force 3DS`,
`Skylanders Trap Team 3DS` and `Skylanders SuperChargers Racing 3DS`.

## Licence

The patch is under the **EUPL-1.2**, like 3dsrecomp by [nathsou](https://github.com/nathsou/3dsrecomp) and
[tsapZ](https://github.com/tsapZ/3dsrecomp); see [LICENSE](LICENSE). The files it adds under
`runtime/third_party/skylanders_portal` come from
[skylanders-portal](https://github.com/tsapZ/skylanders-portal) and are MIT.
