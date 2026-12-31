<img width="1360" height="768" alt="image" src="https://github.com/user-attachments/assets/abb979d7-24a5-44f8-98d3-088ba2054a74" />

# Conker's Bad Fur Day: Recompiled

A native PC port of **Conker's Bad Fur Day** (N64, US and European versions). It's
built by statically recompiling the game with [N64Recomp](https://github.com/N64Recomp/N64Recomp),
starting from the [Conker decompilation](https://github.com/mkst/conker). It runs on
[N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) and is rendered by
[RT64](https://github.com/rt64/rt64).

> **This repository contains no game data.** You need your own legally obtained
> copy of the ROM. Everything from the game is extracted from that ROM on
> your machine during the build.

## Download

Ready-to-play Windows, Linux and macOS (Apple Silicon, macOS 15 or later) builds
are on the [Releases page](https://github.com/sciaschi/CBFD-Recompiled/releases).
Unpack one anywhere, run `ConkerRecomp`, and pick your US or European ROM in the launcher
the first time. The packages contain no game data: you still need your own ROM. The
macOS app isn't signed with an Apple developer ID, so the first time, open it and
then choose **Open Anyway** in System Settings > Privacy & Security. To build it
yourself instead, read on.

## Features

- Runs natively on Windows (Direct3D 12 or Vulkan), Linux (Vulkan) and macOS
  (Metal), rendered by RT64. Supports higher resolutions, widescreen,
  anti-aliasing and high frame-rate presentation, with Conker, his shadow and the
  camera interpolated between the game's frames.
- Widescreen across gameplay, menus, cutscenes (or 4:3 cutscenes, with the
  **Cutscene Aspect Ratio** option), split screen and the pause screen, with the
  world drawn and culled for the wider view. **Overscan Borders** hides the N64's
  black border down each side.
- Game controllers and keyboard, with remappable controls (mouse buttons too) and
  rumble settings (motor, style and strength). N64 pads and adapters for real N64
  controllers are built in, and each controller gets its own player in
  multiplayer.
- Mouse and gyro aiming, a free camera on the right stick (or the mouse) that
  stays out of walls, camera turning speed and inversion, and a Field of View
  setting.
- An aiming **Reticle**, a green ring like Live & Reloaded's, and **Swap Sticks**
  and **Lock-On** options for aiming. With Swap Sticks, Conker walks while aiming,
  the sniper scope included (zooming with the D-pad or the mouse wheel).
- Full audio: music, sound effects and the voice acting, each with a volume of its
  own (Music, Sound Effects and Speech, under the Main Volume).
- Saving (EEPROM), stored per user.
- A launcher with settings, controls and a mod menu (RecompFrontend, as in
  Zelda 64: Recompiled and Banjo: Recompiled).
- The game's reflective surfaces (Conker's glass, the logo's sheen) and its point
  lights (the bar's lantern, the N64 logo), drawn as on the N64.
- **Conker's Detail** keeps Conker on his most detailed model, and **Show FPS**
  puts a frame rate counter in the corner.
- Shadows ease toward the light they're cast from, instead of snapping about with
  flickering lights.
- Achievements, the program's own, for reaching the game's scenes.
- The US and European versions, each running its own code in the same program (see
  [The European version](#the-european-version)).
- ROM hacks that only change the game's assets, such as the uncensored ROM and the
  Russian, German and Brazilian Portuguese translations, with the launcher switching
  between them.
- Mod support (`.nrm` mods: function patches and hooks). Three mods are
  included: **Skip Intro**, **Skip Any Cutscene** and **Cheats**.
- Texture packs (RT64's `.rtz`, and GLideN64's `.htc` and `.hts`), for HD textures and
  other replacements.
- Save states: save anywhere with F5 and load with F7, in nine slots
  ([how to use them, and how they work](docs/save-states.md)).
- Netplay (built with the CMake option `CONKER_NETPLAY`, off by default): online
  multiplayer from the launcher's **Netplay** menu. See [Netplay](#netplay).

## Status

The US version is playable, and has been played through to the end. Known issues:

- The European version is new, and hasn't been played through yet. Netplay hasn't been
  tried with it (see [The European version](#the-european-version)).
- Other regions' ROMs aren't supported, nor are ROM hacks that change the game's code
  (see [ROM hacks](#rom-hacks)).
- Linux: the game is played on Linux with real GPU drivers, the Steam Deck
  included, and the build is tested on Ubuntu 24.04. Reports from other
  distributions and GPUs are welcome, especially about performance or audio.
- macOS: the game is played on Apple Silicon with Metal (the build is tested on
  an Apple M3 Pro with macOS 27 and Xcode 27). It hasn't been confirmed played
  through on macOS yet, and Intel Macs haven't been tried.

If the game crashes on Windows, a report is written to `crash.log` next to the
executable and shown in a message box. On Linux and macOS, the crash report is printed
to the terminal, or, started from the desktop, to `conker.log` next to the game (in your user
folder on macOS, or where the game's folder can't be written to); the run before is kept as
`conker.prev.log`. Please include it when reporting a problem.

## What you need to build it

- The **US** ROM of Conker's Bad Fur Day in big-endian `.z64` format, with
  SHA-1 `4cbadd3c4e0729dec46af64ad018050eada4f47a`. It is never committed: the
  build extracts what it needs from your copy.
- To play the European version too, its ROM as well (`.z64`, SHA-1
  `ee7bc6656fd1e1d9ffb3d19add759f28b88df710`), given to the build after the US one:
  `build.cmd us.z64 eu.z64` or `./build.sh us.z64 eu.z64`. The US ROM is needed either
  way, and without the European one you get a build that only plays the US version.
- A folder path without an apostrophe (`'`) to clone into. Some of RT64's build
  steps break on one.

Then follow the guide for your system: [Windows](#building-on-windows),
[Linux](#building-on-linux) or [macOS](#building-on-macos). Each is one command
once the tools are installed. The first full build takes a while, because the
recompiled game is a lot of C code.

## Building on Windows

Windows 10 or 11 (x64). Everything builds natively; `build.cmd` does all of it.

### 1. Install the tools (once)

- [Git for Windows](https://git-scm.com/download/win).
- [Python 3](https://www.python.org/downloads/). In the installer, tick *Add
  python.exe to PATH*.
- **Visual Studio 2022 or later** with the *Desktop development with C++*
  workload. The free *Build Tools for Visual Studio* edition is enough.

### 2. Get the code and build

In a Command Prompt, in the folder you want it in (for example `D:\Games`), with
the path to your ROM:

```bat
git clone --recursive https://github.com/sciaschi/CBFD-Recompiled.git
cd CBFD-Recompiled
build.cmd "C:\path\to\your\conker.z64"
```

The first build takes a while. When it's done, the game is
`host\build-win\ConkerRecomp.exe` (see [Playing](#playing)).

### Updating

```bat
git pull
build.cmd
```

The script updates the submodules and their patches, and only rebuilds what
changed.

## Building on Linux

Tested on Ubuntu 24.04 (x86-64). You need a Vulkan driver: Mesa's, which most
distributions install by default, or NVIDIA's.

```sh
git clone --recursive https://github.com/sciaschi/CBFD-Recompiled.git
cd CBFD-Recompiled
./build.sh ~/path/to/your/conker.z64
```

On Ubuntu and Debian, the script lists the packages it's missing and offers to
install them. On other distributions, install the equivalents of `git python3
cmake ninja-build clang pkg-config libsdl2-dev libdbus-1-dev libfreetype-dev`
yourself. When it's done, run `host/build/ConkerRecomp` (see [Playing](#playing)).

To update: `git pull`, then `./build.sh` again.

## Building on macOS

macOS on Apple Silicon or Intel. The game renders with Metal. `build.sh` does all
of it, as on Linux.

### 1. Install the tools (once)

- **Xcode**, from the App Store. The Command Line Tools alone aren't enough: RT64
  compiles its shaders with Xcode's Metal compiler. Open Xcode once to finish its
  setup. If `xcode-select -p` doesn't print a path inside `Xcode.app`, run
  `sudo xcode-select -s /Applications/Xcode.app`.
- [**Homebrew**](https://brew.sh).
- Optionally, for building mods: `brew install llvm` (Apple's clang can't compile
  for the N64's MIPS processor).

### 2. Get the code and build

In Terminal, in the folder you want it in, with the path to your ROM:

```sh
git clone --recursive https://github.com/sciaschi/CBFD-Recompiled.git
cd CBFD-Recompiled
./build.sh ~/path/to/your/conker.z64
```

Put the ROM's path in quotes if it has spaces or an apostrophe, for example
`./build.sh "$HOME/Downloads/Conker's Bad Fur Day (USA).z64"`.

The first build takes a while. If some tools are missing, the script lists the
Homebrew packages (`cmake ninja pkg-config sdl2 freetype`) and offers to install
them. It also offers to download Xcode's Metal Toolchain (about 850 MB), which
Xcode 26 and later install separately. When it's done, the game is
`host/build/ConkerRecomp` (see [Playing](#playing)).

To turn it into a standalone `ConkerRecomp.app` that runs without Homebrew (as the
release workflow does), run `sh host/package_macos.sh` after `brew install
dylibbundler`. The app ends up in `host/build/`.

### Updating

```sh
git pull
./build.sh
```

The script updates the submodules and their patches, and only rebuilds what
changed.

## What the build does

`build.sh` holds the full sequence, if you'd rather run the steps yourself:

1. Checks your ROM (copied to `conker/baserom.us.z64`) and applies the patches in
   `recomp/` to N64Recomp, N64ModernRuntime and RT64.
2. Builds N64Recomp.
3. Runs `recomp/recompile.py`, which unpacks the game's code from your ROM and
   recompiles it into `RecompiledFuncs/`. Which functions there are, and where,
   comes from `recomp/conker.us.syms.toml`: names, addresses and sizes, but no
   code. The code itself only ever comes from your ROM. With the European ROM too
   (`conker/baserom.eu.z64`), it does the same into `RecompiledFuncsEU/`.
4. Builds the game (`host/`) with CMake.

### Working on the decompilation

`recomp/conker.us.syms.toml` (and `mods/syms/`) are generated from the
decompilation in `conker/`, which needs its own Linux tools: IDO, which runs
through the MIPS binutils, and the Python packages in `requirements.txt`. On
Linux, macOS, or in WSL on Windows, `./build.sh --decomp` builds the decompilation
too, checks that it rebuilds your ROM's code byte for byte, and regenerates those
files from it (`recomp/run.sh`). The decompilation is a work in progress, and
most of the code is still the original assembly.
[DevOldSchool's conkers-bfd-decomp](https://github.com/DevOldSchool/conkers-bfd-decomp)
is further along, and this project follows its progress
([issue #57](https://github.com/sciaschi/CBFD-Recompiled/issues/57)).

On macOS, `--decomp` also needs `coreutils` and `mips-linux-gnu-binutils` from
Homebrew (the script offers to install them). The decompilation comes with two
Linux programs, the IDO compiler and a patched gzip that compresses exactly as the
original game's did, so the script puts macOS replacements in `tools/macos/`:
IDO's macOS build from
[ido-static-recomp](https://github.com/decompals/ido-static-recomp), and GNU gzip
1.10 built with the same one-line change.

## Playing

Run `host/build/ConkerRecomp` (Linux and macOS) or `host\build-win\ConkerRecomp.exe`
(Windows). The first time, pick **Load ROM** in the launcher and select your ROM
(the same `baserom.us.z64` works). After that it's remembered, so just choose
**Start Game**. With **Start Game Directly** on the General tab, the game starts as
soon as the program opens, without the launcher. To get to the launcher while
playing (to install mods or turn them on or off), choose **Return to Launcher** in
the settings' Quit prompt: the program restarts at the launcher.

- **Settings** (in the launcher, or Esc / the controller's menu button in game)
  has its options by tab: General (deadzone, rumble), Camera (turning, the free
  camera, field of view, aiming with the stick), Mouse & Gyro, Graphics
  (resolution, aspect ratio, anti-aliasing, frame rate, texture packs), Controls,
  Sound, Achievements and Mods. The tabs scroll sideways when they don't all fit.
- **Achievements** are the program's own, for reaching the game's scenes (the
  ones its Chapters menu lists), from the first death to the end credits. They're
  kept on this computer, in `achievements.txt` with the settings, and the
  Achievements tab lists them. Only what you do in play counts: scenes a save
  had already reached unlock when a new game reaches them. **Achievement
  Notifications** on the General tab turns off the line in the corner as one
  unlocks; they still unlock and are listed. **Notifications** above it turns off
  every line the program shows in the corner (achievements, save states, the
  texture pack's F8), and each kind has its own setting too.
- Saves, settings and the stored ROM live in `~/.config/ConkerRecompiled` on
  Linux, `~/Library/Application Support/ConkerRecompiled` on macOS and
  `%LOCALAPPDATA%\ConkerRecompiled` on Windows. Put an empty `portable.txt` next
  to the executable to keep them there instead.
- **Save states**: F5 saves the game exactly as it is, F7 loads it back, F6
  picks the next of the nine slots (rebind them, to keys, mouse or controller
  buttons, in the Controls tab's **Hotkeys**). They never touch the game's own saves. See
  [docs/save-states.md](docs/save-states.md). **Save State Notifications** on the
  General tab turns off the line in the corner saying a state was saved or loaded,
  or another slot picked (one saying it couldn't be still shows).
- Default controller controls: A = A, B = B, Z = either trigger, L = LB,
  R = RB, C buttons = right stick (C-Up on its click too), in the menus A accepts
  and B goes back.
- Default keyboard controls: move with WASD, A = Space, B = E, Z = left click,
  R = right click, L = Enter (skips cutscenes), Start = Tab, C buttons = IJKL,
  D-pad = arrow keys (up and down also on the mouse wheel). The mouse starts off
  (the cursor free), and the first click or scroll while playing turns it on,
  at Mouse: Sensitivity 50, so it aims and turns the camera; after that, a
  sensitivity of 0 you set yourself stays. Everything can be
  remapped in Controls, and **Reset to defaults** there brings these back for a
  profile made before they changed.
- **Presets and profiles** (Controls tab): **Load preset** puts a ready-made
  layout in the profile: for controllers **Standard** (the defaults), **Modern**
  (LT = R to aim, RT = Z, and Aiming: Swap Sticks on) and **Old Skool** (the
  N64-style layout from before, B on X); for the keyboard **Standard** (which
  also turns the mouse camera on, at Mouse: Sensitivity 50 if it was off) and
  **Classic** (the old keyboard layout). **New profile** makes your own, a copy
  of the one in use that you can name and remap; the **Profile** list at the top
  picks which one you play with, for the controller and the keyboard each.
- **Players' controllers** (Controls tab, issue #160): controllers take players
  1-4 in the order they first press a button. **Assign controllers** picks the
  order instead (each player presses a button on theirs, in turn), until the game
  is closed. The **Player** list beside the profile picks each player's own
  controller profile, or **Same as Player 1** (the default). The keyboard and
  mouse are always player 1's. Beside the keyboard switch at the bottom, **Swap
  Sticks** and **Free Camera** are the picked player's own Aiming: Swap Sticks
  and Right Stick: Free Camera (player 1's are the Camera tab's), so in split
  screen each player can have them on or off; the **Modern** preset turns Swap
  Sticks on for the player it's loaded for.
- N64 pads and adapters for real N64 controllers (raphnet-tech's, Mayflash,
  Hyperkin, the NSO and 8BitDo 64 controllers) are mapped from
  `assets/controllerdb.txt`, with the C buttons as the right stick. A controller
  SDL doesn't know can be given a mapping in the `SDL_GAMECONTROLLERCONFIG`
  environment variable, which takes precedence.

## Netplay

Built with `-DCONKER_NETPLAY=ON` (see [tools/netplay/README.md](tools/netplay/README.md) for what it
needs), the launcher has a **Netplay** menu: every player runs the game on their own computer and sees
the match on their own screen. Everyone needs the same build and the same ROM, with no mods on.

- **Hosting:** by a join code (your address and a forwarded UDP port), or visible to games on the same
  network with no code at all. With a netplay server set (Settings; there's none by default, and anyone
  can run one: [tools/netplay/server](tools/netplay/server/README.md)), also through a room code with no
  port to forward, a public room list and Quick Match. Matches through a server go through its relay by
  default, so nobody sees anyone's address.
- **The waiting room:** players mark themselves Ready and the host starts; the host can kick a player,
  and anyone can block one. Several players can play on one computer, each with their own controller.
  Others see you by a name made from a random player id, kept in `netplay.json`. It stays the same in
  every match and on every server (that's how blocking and coming back to your place work), so players
  who meet you again can tell it's you. **New name** (Settings) makes a new id.
- **During a match:** players can leave and come back, and new players or spectators can join a match
  under way. If one game drifts from the host's (a desync), the host sends its game and the match goes on.
  Each player gets their own input delay, sized for their connection; a computer that falls behind
  catches up, and one whose inputs stop is let go of a while and comes back by itself. **Rollback** (the
  host's choice, on by default) hides lag by predicting the others' inputs and correcting them.
- **Screens:** by default each player sees only their own view, full screen (the host decides).

Each run writes `conker.log` next to the game (in your user folder on macOS, or where the game's folder
can't be written to), and keeps the run before as `conker.prev.log`: attach them to netplay reports.
They don't hold join codes, private room codes or other players' addresses.

## ROM hacks

A ROM hack that only changes the game's assets (its audio, textures, models or
text), such as an uncensored patch that restores the bleeped words, plays like the
US ROM. The recompiled code only comes from the ROM's code, which has to be the US
ROM's, so hacks that change the game's code are refused. A hack that repacks the
game's compressed code without changing it, as the Russian fan translation does, is
checked unpacked and plays too (**Version: US Russian**).

The translations known by name, each a patch you apply to your own US ROM (none is
included here):

- **US Russian**, the Russian fan translation.
- **US German**, [ConkerDeutschMod](https://github.com/niehoff90/ConkerDeutschMod) 0.2.0,
  German voices and text.
- **US Brazilian Portuguese** and **US Brazilian Portuguese Uncensored**, the
  translation by João13, Mumm-Ra and By FTR (1.0.1). Its own boot screen isn't shown:
  the recompiled game doesn't run the ROM's boot code, and the rest plays as it is.

Other versions of these, or other hacks of the US ROM's assets, play too, listed as
**US ROM hack** with the start of their hash.

The launcher's **Version** option says which ROM is in play, with its region (for
example **Version: US Original** or **Version: US Uncensored**), and so does the
window's title. **Add ROM** loads another: pick the hack's `.z64`, and it's put in
play. After that, selecting Version switches between the ROMs you've loaded. Other
regions' ROMs are refused, with a message naming the region. Each is kept in
`rom_versions/` in the data folder (64 MB apiece). Saves are shared between them.

## The European version

The European ROM (**Version: EU Original**) runs at a European N64's 50 Hz rather
than 60 Hz. Load it as you would the US one, and switch between the two with the
launcher's **Version**.

It's newer here than the US version, so some things aren't done yet:

- **Not every mod may work with it.** Mods are built against the US version's code, and
  the game converts them for this one as they load, so the same `.nrm` file works on both.
  A mod that uses something the European version doesn't have, or has changed, can't be
  converted: the game then says why and doesn't start, until you turn that mod off in
  the **Mods** menu. Texture packs haven't been tried with it.
- **Netplay hasn't been tried with it,** and its timing is still the US version's.
- ROM hacks and translations of the European ROM are refused.

If you build it yourself, the build needs both ROMs (see
[What you need to build it](#what-you-need-to-build-it)).

## Mods

Mods are `.nrm` files, and work with the US and European versions. Install one by copying it
into the `mods` folder of the data folder above (or dropping it onto the Mods menu), then enable it in the
**Mods** menu. Some mods have options there too.

Each release has the included mods built, in its `Mods` zip (the same `.nrm`
files work on every system). Their source is in `mods/`. Build one on Linux, macOS
(which also needs `brew install llvm lld`, as Apple's clang can't compile for MIPS)
or in WSL, from the repository root, after `recomp/run.sh`. It links with `ld.lld`
(`sudo apt install lld`), or GNU ld (`mips-linux-gnu-ld`) where there's none, but
GNU ld can't link a mod that calls the game's functions, such as Skip Intro:

```sh
sh mods/build_mod.sh mods/skip_cutscenes
```

The `.nrm` ends up in the mod's `build/` folder.

- **Skip Intro** (`mods/skip_intro`): boots straight to the main menu, skipping
  the notices, logos and the chainsaw opening.
- **Skip Any Cutscene** (`mods/skip_cutscenes`): L skips a cutscene even the
  first time you see it. An option also allows skipping the ones the game never
  lets you skip.
- **Cheats** (`mods/cheats`): infinite health, infinite lives and a full wallet,
  each toggled in the mod's options.

Writing your own is covered in [recomp/README.md](recomp/README.md#mods).

### Texture packs

Texture packs replace the game's textures with new ones, such as HD textures.
They're RT64 texture packs, the same format as Zelda 64: Recompiled's and Banjo:
Recompiled's: an `rt64.json` listing each texture's hash and its replacement
image. Install a `.rtz` pack like a mod (the `mods` folder, or dropped onto the
Mods menu), then pick it in **Settings > Graphics > Texture Pack**, which turns it on and
the other packs off. Packs installed while the game runs are listed there from
the next start. Its default, **Set in the Mods Menu**, leaves them to the
**Mods** menu instead, where several can be on at once (later ones in the list
take precedence). While playing, **F8** switches between the texture pack and
the game's own textures, to compare them (**Texture Pack On/Off** in the
Controls tab's **Hotkeys** binds it to another key or a button).

GLideN64 texture packs (for Project64 and RetroArch) work too. Install the
pack's `.htc` or `.hts` file the same way (**Install Mods** or dropped onto the Mods menu),
or put it in the `mods` folder and start the game or press the Mods menu's
refresh button: it's unpacked, once, into a pack folder beside it, with its
progress shown (a large pack takes a minute or so), and turned on. It's then in
the **Mods** menu, and listed in **Settings > Graphics > Texture Pack**. GLideN64 names each texture by a
different hash than RT64 (Rice's), which the game's RT64 works out as each
texture is loaded. Only packs stored as RGBA8 are unpacked (not those built with
texture compression).

[`tools/texture_packs/gliden64_to_rt64.py`](tools/texture_packs/gliden64_to_rt64.py)
makes a `.rtz` from a GLideN64 pack (a `.htc`, or a folder of
`...#crc#format#size_all.png` files) to share:

```sh
python tools/texture_packs/gliden64_to_rt64.py pack.htc --out my_pack --name "My Pack" --author Me --rtz my_pack.rtz
```

Given folders of textures dumped while playing (RT64's developer mode, below:
F1, **Start dumping textures**), it instead lists the dumped textures with
RT64's hashes, as RT64 without live matching needs (see the tool).

To make a pack from scratch, put a folder in `mods` with a `mod.json` (`"game_id": "conker"`,
plus an `id`, `version`, `display_name`, `authors` and `minimum_recomp_version`)
and an `rt64.json`:

```json
{ "configuration": { "configurationVersion": 3, "hashVersion": 5 }, "textures": [] }
```

With it enabled, and RT64's developer mode on (`"developer_mode": true` in
`graphics.json` in the data folder), RT64's inspector (F1) shows each draw's
texture hash and has a **Replace** button that picks an image and adds it to the
folder's `rt64.json`. Zip the folder's contents (without `mod.json`) and rename
it to `.rtz` to share it.

## How it works

[recomp/README.md](recomp/README.md) documents the whole pipeline:

- how the decomp's ELF is prepared for N64Recomp (`recomp/prepare_elf.py`);
- the recompiler configuration and hooks (`conker.toml`);
- the audio microcode;
- the changes to N64Recomp, N64ModernRuntime and RT64 (Conker's graphics
  microcode, widescreen);
- the host application in `host/`;
- debugging tools.

## AI assistance

This project was made with heavy use of an AI coding assistant (Claude, through
Claude Code). That covers the recompilation setup, the patches to the tools, the
host application, the mods, and the functions decompiled to C in this repository.

What's checked, and how:

- **Decompiled C** is only kept when it compiles to exactly the original
  instructions. The build fails unless the rebuilt code is byte-for-byte
  identical to the ROM's.
- **The port** is checked by playing it, and by comparing its behaviour with
  the original running in an emulator.

What isn't checked: names, types and comments don't change the compiled bytes,
so a byte-for-byte match says nothing about whether they're right. Names that
end in an address (for example `resetSlotState_150104F0`) are best guesses based
on what the code appears to do. Treat them as hints, not established facts.

This is an independent project. The AI-assisted work here isn't part of the
upstream decompilation, and the people behind that project and other N64
decompilation communities aren't responsible for it. Please report problems here,
not to them.

## Contributing

Bug reports, fixes and patches are welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).

## Credits

- The [Conker's Bad Fur Day decompilation](https://github.com/mkst/conker) project,
  whose work this is built on.
- The macOS port, and support for ROM hacks, by
  [nitrostemp](https://github.com/nitrostemp).
- [N64Recomp](https://github.com/N64Recomp/N64Recomp),
  [N64ModernRuntime](https://github.com/N64Recomp/N64ModernRuntime) and
  [RecompFrontend](https://github.com/N64Recomp/RecompFrontend) by Wiseguy and
  contributors.
- [RT64](https://github.com/rt64/rt64) by Darío and contributors.
- [ConkerBFDReloaded](https://github.com/DahSidiAbdallah/ConkerBFDReloaded) by
  dahmedvall95, whose widescreen pause background led to this project's.
- The mod headers follow the
  [Banjo: Recompiled mod template](https://github.com/BanjoRecomp/BKRecompModTemplate).
- Fonts: [Inter](https://rsms.me/inter/), [Noto Emoji](https://fonts.google.com/noto/specimen/Noto+Emoji)
  and [promptfont](https://shinmera.github.io/promptfont/).

## License

This project's own code is under the [MIT License](LICENSE). The submodules keep
their own licenses, and a build combines them:

- N64ModernRuntime (librecomp and ultramodern) is under the
  [GPL, version 3](tools/N64ModernRuntime/COPYING). As the program includes it,
  the program as a whole is distributed under the GPL version 3, which gives
  everyone who gets it the right to its source: this repository, at the release's
  tag. The release packages include the GPL's text (`LICENSE-GPL-3.0.txt`) and
  [`LICENSES.txt`](.github/release/LICENSES.txt), which lists them.
- RT64 is under the MIT License, but the live texture pack matching that
  [`recomp/rt64.patch`](recomp/rt64.patch) adds (`src/hle/rt64_rice_hash.cpp`) is
  under the GPL, version 2 or later: it imitates the Rice texture hashing of
  GlideHQ (Hiroshi Morii, as in GLideN64) and Rice Video, both under the GPL
  version 2 or later ([recomp/README.md](recomp/README.md#local-changes-to-the-tools)).
  That's compatible with the GPL version 3.
- The macOS linker wrapper, [`host/macos/ld64`](host/macos/ld64), which lets mods
  patch the program's code there, follows Banjo: Recompiled's
  ([github.com/BanjoRecomp/BanjoRecomp](https://github.com/BanjoRecomp/BanjoRecomp),
  `.github/macos/ld64`) and is under the GPL, version 3, as that is. It's only
  used to build, and isn't part of the program.

The game itself is not included and not covered by them.

Conker's Bad Fur Day is © Rare Ltd. This project is not affiliated with or
endorsed by Rare, Microsoft or Nintendo.
