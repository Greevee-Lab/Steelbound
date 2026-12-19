# Running Steelbound with Proton or Wine (Linux, Steam Deck)

> **Unofficial and experimental.** Steelbound is a Windows program. It may run under Proton or Wine, and from
> version 0.9 it writes diagnostics that show *why* a start works on one machine and fails on another. Nothing here is
> supported yet; reports help to change that. Steelbound downloads nothing for you – every tool below comes from its
> own project.

## What Steelbound needs

- A **32-bit capable** Wine/Proton (the game process `sb_ldr.exe` is a 32-bit program that must sit at the fixed
  address `0x10000`). Current Proton and GE-Proton builds are fine.
- **Direct3D 11** through **DXVK** (Vulkan). Proton and GE-Proton bring DXVK. Plain Wine without DXVK uses wined3d
  (OpenGL); both games run with it too, but slower.
- **Wine 9.0 or newer** (or a current Proton / GE-Proton) – or an older Wine with Microsoft's shader compiler
  installed, see the next point.
- The shader compiler **`d3dcompiler_47.dll`**. Steelbound compiles its shaders at start. Wine/Proton ship their own
  `d3dcompiler_47`; if the start report says the step `shader` failed, install the native one into the prefix (for
  plain Wine: `winetricks d3dcompiler_47`). With the older built-in compiler of Wine 9 a few Line of Contact vertex
  programs fall back to a slower path automatically (log line `SHADE-PERF: … Roh-Variante nicht uebersetzbar`); the
  game still runs.

### Wine 7 and Wine 8: built-in shader compiler too old

The built-in `d3dcompiler_47` of **Wine 7.0** cannot compile Direct3D 11 shaders at all (it answers
`0x80004001`, "not implemented"); the one of **Wine 8.0** compiles simple shaders but not Steelbound's (no `?:`
operator, no `[unroll]`/`[branch]` attributes; `0x80004005`). With either one the game stops at the step `shader`
a few seconds after launch – **with or without DXVK**: DXVK replaces Direct3D, not the shader compiler. This affects
both games. Older Wine versions are not better (not tested separately); some distributions still ship them (for
example Debian 12 with Wine 8.0, Ubuntu 22.04 with Wine 6.0).

The launcher checks the compiler of its prefix before the start (only under Wine/Proton). If it is too old, it says so
and names the fix instead of letting the game stop; *Start anyway* is still possible. From a terminal,
`wine Steelbound.exe --shader-check` prints one line, for example
`SHADER-CHECK wine=7.0 compiler=compile failed hr=0x80004001 start=stops-at-shader …` (exit code 1) or `… start=ok`.

What helps, one of:

- **Wine 9.0 or newer**, or a current Proton / GE-Proton (Steam, umu, Lutris, Heroic, Bottles);
- **`winetricks d3dcompiler_47`** in the prefix you use (installs Microsoft's compiler; tested with Wine 7.0 + DXVK
  1.10.3: Line of Contact reaches its menu).
- Your own game image (`.iso`/`.xiso` or an extracted folder), as on Windows.

## With Steam (as a non-Steam game)

1. Unpack the Steelbound release folder somewhere in your home directory (not inside a Windows prefix). Always start
   the `Steelbound.exe` that sits next to `sb_ldr.exe`; `start_env.txt` (see below) lists where the launcher looked
   for the game client.
2. Steam → *Games* → *Add a Non-Steam Game to My Library…* → *Browse…* → pick `Steelbound.exe`.
3. Right-click the new entry → *Properties…* → *Compatibility* → tick *Force the use of a specific Steam Play
   compatibility tool* → choose a current *Proton* (or *Proton Experimental*, or *GE-Proton* if you installed it).
4. Start it. The launcher opens; pick your game image and press *Launch game*.

Steam Deck: the same steps in Desktop Mode, then play in Game Mode. The window runs fullscreen through gamescope.

## Steam Deck

**Use Steam, not a double-click.** SteamOS has no Wine of its own. When you double-click `Steelbound.exe` in Desktop
Mode, the file manager hands it to whatever app you installed for `.exe` files – usually a Flatpak app such as
**Bottles** or **Wine from Flathub**. Flatpak apps run in a sandbox: unless they have access to the folder, they get
only the one file you clicked (through the *document portal*, a path like `/run/user/1000/doc/…`), or a copy of it.
Steelbound then sees neither its language file `lang/en.lang` nor the game client `sb_ldr.exe` next to it – the
launcher cannot show its texts and cannot start the game. Changing file permissions does not help; the files are
simply not visible inside the sandbox.

From version 0.10 the launcher recognises this and says so at the start (*“Steelbound cannot find its own files next
to Steelbound.exe”*) with the steps below, instead of opening a window that cannot start anything. Under plain Wine or
a Flatpak app it also adds the Steam advice when the game cannot be started or stops before its menu.

What works on the Steam Deck:

1. Desktop Mode → unpack the whole Steelbound release folder, for example to `~/Games/Steelbound`
   (internal storage or SD card – not inside a Wine/Bottles prefix).
2. Steam (desktop window) → *Games* → *Add a Non-Steam Game to My Library…* → *Browse…* → pick `Steelbound.exe`
   in that folder (set the file type filter to *All Files* if the `.exe` is not listed).
3. Right-click the new entry → *Properties…* → *Compatibility* → *Force the use of a specific Steam Play
   compatibility tool* → a current *Proton* (or *Proton Experimental*, or *GE-Proton* from ProtonUp-Qt).
4. Start it from Steam once in Desktop Mode (the launcher opens; pick your game image, *Launch game*), then play in
   Game Mode. Steam's *Stop* ends the launcher and the game together.

If you prefer Bottles: give it access to the whole Steelbound folder first (Flatseal → Bottles → *Filesystem* → add the
folder, or `flatpak override --user --filesystem=~/Games/Steelbound com.usebottles.bottles`), then
create the program entry from inside Bottles (*Run Executable…*), not by double-click. Use a current runner
(Wine 9.0 or newer, see above) with DXVK.

## Without Steam

### umu-launcher (recommended)

[umu-launcher](https://github.com/Open-Wine-Components/umu-launcher) runs Proton outside of Steam, with the same
runtime container Steam uses:

```bash
WINEPREFIX="$HOME/Games/steelbound-prefix" GAMEID=umu-default PROTONPATH=GE-Proton \
  umu-run "$HOME/Games/Steelbound/Steelbound.exe"
```

`PROTONPATH=GE-Proton` lets umu use the newest GE-Proton (umu fetches it itself); you can also give the path of an
installed Proton/GE-Proton folder.

### Lutris, Heroic, Bottles

- **Lutris:** *+* → *Add locally installed game* → runner *Wine* → executable `Steelbound.exe`; under *Runner options*
  pick a GE-Proton/wine-ge build (or *umu* in current Lutris) and keep *DXVK* enabled.
- **Heroic:** *Add Game* → *Add a Native or Windows game manually* → executable `Steelbound.exe` → *Wine Version*
  GE-Proton.
- **Bottles:** new bottle of type *Gaming* → *Run Executable…* → `Steelbound.exe`. DXVK is on by default in gaming
  bottles.

### Plain Wine

```bash
export WINEPREFIX="$HOME/Games/steelbound-prefix"
winetricks dxvk            # Direct3D 11 over Vulkan (optional, see below)
wine "$HOME/Games/Steelbound/Steelbound.exe"
```

Current DXVK releases need a recent Wine. With an older Wine (for example Wine 9.0 of Ubuntu 24.04) DXVK cannot start
and the start report stops at the step `d3d11` (DXVK's own log `sb_ldr_d3d11.log` says *“A Vulkan 1.3 capable setup is
required”*). Then use a newer Wine, an older DXVK, or leave DXVK out: without it Wine uses wined3d, which works.

## Tested setups

| Setup | Steel Battalion | Line of Contact |
|---|---|---|
| umu-launcher 1.4 + GE-Proton 11 (DXVK) | menu, mission 1 played for several minutes | menu, System Link match (solo) played for several minutes |
| Wine 9.0 (Ubuntu 24.04 package, wined3d) | menu, mission 1 played for several minutes | menu, System Link match (solo) played for several minutes |
| Wine 8.0 + DXVK 1.10.3 | – | stops at `shader` (built-in compiler too old); launcher warns before the start |
| Wine 7.0 + DXVK 1.10.3, also without DXVK | – | stops at `shader` (built-in compiler cannot compile Direct3D 11 shaders); launcher warns before the start |
| Wine 7.0 + DXVK 1.10.3 + Microsoft `d3dcompiler_47` (as `winetricks d3dcompiler_47`) | – | menu |
| Wine 9.0, game started by the launcher (*Launch game*), launcher started from the home folder like a double-click | menu | – |
| Wine 9.0, only `Steelbound.exe` visible (as in a Flatpak document portal) | launcher explains and names the Steam steps (before 0.10: window full of text keys, no start) | same |

These tests ran with a **software** graphics driver (Mesa llvmpipe/lavapipe) and without a sound device. They show
that both games start, reach their menus, load missions and keep running; they say nothing about speed. Still to be
confirmed on a real Linux PC or Steam Deck:

- real GPU drivers (Mesa RADV/ANV, NVIDIA) and the frame rate, also with DXVK under plain Wine;
- Steam (non-Steam game) and Steam Deck Game Mode (gamescope, fullscreen, window focus);
- sound on a real PulseAudio/PipeWire device (the AUDIO-PATH line in `sb_harness.log` shows the chosen output);
- controllers (gamepad, the original controller through `sbc-bridge.py`), keyboard and mouse;
- Line of Contact online and LAN play against other PCs;
- Lutris, Heroic and Bottles.

## Original controller

The Steel Battalion controller needs the small Linux helper in this folder, because Wine cannot open it through
WinUSB: see [README.md](README.md) (`sbc-bridge.py`). Keyboard, mouse and gamepads work without it.

## When it does not start – what Steelbound records for you

You do not have to press anything. Every start writes small text files into the Steelbound **logs** folder (data
folder, `logs\`; in a portable install next to the program, otherwise in the prefix under
`drive_c/users/<you>/AppData/Local/Steelbound/logs`):

| File | Written by | Content |
|---|---|---|
| `start_launcher.txt` | launcher | start milestones `launcher`, `settings`, `gamedata`, `spawn` with time, duration and code |
| `start_game.txt` | game | milestones `loader` … `menu` (see below), runtime token and DXVK yes/no |
| `start_env.txt` | launcher | runtime environment as seen by the launcher |
| `sb_harness.log` | game | full log; look for the lines `COMPAT:`, `COMPAT-GFX:` and `MILESTONE:` |

The milestone chain is the same on Windows and Linux, so a failing start can be compared with a working one:

| Step | What happens | Typical cause under Wine/Proton |
|---|---|---|
| `launcher`, `settings` | launcher runs, settings folder writable | prefix permissions |
| `gamedata` | game image found and readable | path on another drive, permissions; the code also notes drive `Z:` and upper/lower-case differences |
| `spawn` | `sb_ldr.exe` started | antivirus/sandbox, wrong architecture |
| `loader` | game engine loaded at `0x10000` | 32-bit support missing, address space taken (exit codes 11–15) |
| `config` | configuration read | – |
| `d3d11` | window and Direct3D 11 device | no Vulkan driver, DXVK missing, feature level below 10.0 |
| `shader` | `d3dcompiler_47` loads and compiles test shaders with the language features the game uses | built-in `d3dcompiler_47` too old (Wine 7/8, see above) or replaced by a DLL override |
| `image` | game image opened, version checked | unsupported image (also on Windows) |
| `memory` | game mapped, address ranges reserved | address space below 256 MB or above 2 GB occupied |
| `audio` | sound output | no PulseAudio/PipeWire device (the game continues silently: `warn`) |
| `input` | the game polls its controller | – |
| `net` | network sockets (Line of Contact) | – |
| `frame` | first picture shown | GPU/driver hang |
| `menu` | the game loop runs (300 pictures after the first) | – |

What happens automatically:

- **The game stops before its menu** (crash, missing DLL, shader compiler, Direct3D): the launcher – if it is still
  open – shows *“Last start stopped: <step>”* right away, with *Open report folder*, *Report on GitHub*,
  *Send anonymously* and *Diagnostics*. Under Wine/Proton the status line also asks for the diagnostic package.
- **The start freezes** (no new milestone for 30–90 s, depending on the step): the launcher writes a freeze report
  with the last milestone and, where Wine supports it, a minidump of the game. It never closes the game; the hint
  appears once the game has ended.
- **The game freezes on a black or still picture, often right after the intro**, and the report says *“file missing
  from the game image: …”*: the game image lacks that file and the game keeps asking for it (the same happens on
  Windows). Re-create the image from your original dump; images rebuilt by some conversion tools can miss files.
  Steelbound reads the image itself, so this is not a Wine/Proton setting.
- **The launcher was closed** (or Steam's *Stop* ended both): the next launcher start evaluates the last run and shows
  the hint then.
- **Anonymous report:** only if you allowed anonymous reports in the launcher; it carries codes and numbers only
  (runtime token such as `proton9.0`, DXVK yes/no, the step), never paths or names.

Reports are folders under `crash\` in the data folder. To share everything at once, use *Diagnostics* on the hint,
or *Test tools* → *Problem reports* → *Create diagnostic package*, or `Steelbound.exe --diag-package` (a ZIP with
system info, `compat.txt`, the last logs and reports; user name, computer name and paths removed). In the game, **F11** saves a feedback package whose `info.txt` has the sections
`[compat]` and `[start]`.

**Wine debug traces:** Wine's own messages (`WINEDEBUG=+seh,+process,+loaddll`) of the game process do not show up
when the game is started from the launcher (the launcher starts it without a console). For such a trace, start
`sb_ldr.exe` directly from a terminal in the same prefix: it reads the same settings (`user.cfg`, game image) as the
launcher, e.g. `WINEDEBUG=+seh,+process,+loaddll umu-run ./sb_ldr.exe 2> wine_trace.txt`. Under umu/Proton the
launcher's own text output (`Steelbound.exe --check`, `--userdata`) does not reach the terminal; with plain `wine` it
does. The trace contains paths of your system – check it before you share it.

Please post it as a GitHub issue or in the Discord channel **#hardware-and-os**, together with: distribution, GPU,
how you started it (Steam/umu/Lutris/Heroic/Bottles/Wine) and the Proton/Wine version.
