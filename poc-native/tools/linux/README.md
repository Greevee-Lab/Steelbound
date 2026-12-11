# Steel Battalion Controller on Linux (Wine / Proton)

Under Wine the original controller cannot be opened through WinUSB, because Wine's `winusb.dll`
is only a stub. `sbc-bridge.py` reads the controller on the Linux side with libusb instead and
passes its raw reports to Steelbound over UDP on `127.0.0.1:47321`. Steelbound decodes them
exactly as on Windows, so every control works: all buttons and toggle switches, the gear lever,
the tuner dial, the pedals, both sticks and the LEDs. The launcher (for "Test & calibrate") and
the game can use the bridge at the same time.

Without the bridge, Linux binds the controller to its `xpad` driver as an ordinary gamepad with
only a few buttons. Steelbound then sees a gamepad, not the original controller. The bridge
takes the controller away from `xpad` while it runs and gives it back when it exits.

No Zadig, no driver install, nothing to compile: Python 3 and the system libusb-1.0 only.

How to run Steelbound itself under Proton/Wine (Steam, umu-launcher, Lutris, Heroic, Bottles) and
what its start diagnostics record: [PROTON.md](https://github.com/Greevee-Lab/Steelbound/blob/main/poc-native/tools/linux/PROTON.md).

> **Unofficial.** This is a community contribution by
> [galacticlemonade](https://github.com/galacticlemonade) (GPL-3.0-or-later, like the rest of
> Steelbound). It is not officially supported. Feedback and fixes are welcome.

## The quick way: "Linux setup" in the launcher

When the Steelbound launcher runs under Wine/Proton, the Controls page shows a **Linux setup**
button in the controller card (instead of the Windows "Setup guide"). It opens the setup assistant
described in the next section. The status line under "Original controller (USB)" tells you whether
the bridge runs and sees the controller.

## Setup assistant in the launcher

The assistant checks, line by line, what the controller needs and shows a light for each line
(green = fine, yellow = look at it, red = missing, grey = cannot be checked from here). It only
reads; nothing on your system is changed unless you confirm it in a question first. **Check again**
repeats the checks, **Open full guide** opens a page with all commands below filled in with the
real path of your `sbc-bridge.py`. Each **?** opens the matching part of this section.

What Steelbound does when you confirm, and what it never does:

- It only starts or uses files shipped with Steelbound in the `linux` folder. Before starting the
  bridge it checks the file's size and SHA-256 against the version built into this Steelbound; a
  changed or replaced file is never started.
- It downloads nothing. Apart from the udev rule (only after you confirm, see
  [Check: Controller access](#check-controller-access)) it changes nothing outside its own folder.
- Your password is only ever typed into your system's own dialog (pkexec). Steelbound never sees or
  stores it.
- Paths are not written to any log.
- Everything can be left off: without your confirmation the assistant only shows information.

### Check: Runtime

- **Wine** (Lutris, Bottles, Heroic with Wine, plain `wine`): Steelbound can start the bridge
  itself. **Start now** in the "SBC bridge" line starts it once; the option **Start the SBC bridge
  with Steelbound** (off by default) starts it every time the launcher starts, if no bridge is
  running yet. Both ask first and start exactly
  `/usr/bin/python3 -I '<Steelbound>/linux/sbc-bridge.py' --idle-exit` as a normal program of
  your user (no shell, no root).
- **Steam/Proton** (also umu-launcher): the launcher runs inside Steam's runtime container. A
  program started from there runs inside that container too – with the container's own Python and
  libusb – and there is no clean way out to your normal system. So the assistant does not start the
  bridge under Proton. Instead, **Copy launch option** in the "SBC bridge" line puts the Steam
  launch option (see [Starting the bridge with Steelbound](#starting-the-bridge-with-steelbound), A)
  on the clipboard: in Steam, Steelbound → *Properties…* → *Launch options*, paste it, then start
  Steelbound from Steam. Under Proton the assistant checks Python, libusb and the udev rule on your
  normal system (it can see it at `/run/host`).

### Check: Bridge file

`linux/sbc-bridge.py` must be next to `Steelbound.exe` and unchanged. "differs from the version
shipped" means the file was edited or replaced; extract the `linux` folder from the release package
again. (If you deliberately run your own bridge, start it yourself, see
[Starting the bridge with Steelbound](#starting-the-bridge-with-steelbound), D.)

### Check: Python 3

The bridge needs Python 3 (`python3`). It is installed on almost every desktop distribution;
otherwise install the package `python3` with your package manager.

### Check: libusb

The bridge reads the controller with the system libusb-1.0, for example
`sudo apt install libusb-1.0-0` (Debian, Ubuntu, Mint), `sudo dnf install libusb1` (Fedora),
`sudo pacman -S libusb` (Arch). The assistant looks for `libusb-1.0.so.0` in the usual library
folders.

### Check: Controller access

Without the udev rule only root may open the controller. **Set up…** (plain Wine with `pkexec`)
shows exactly what will happen and then asks your system to do it once as administrator: write
the rule line from `60-steel-battalion-controller.rules` to
`/etc/udev/rules.d/60-steel-battalion-controller.rules`, reload the udev rules and apply them to
devices of vendor `0a7b` only. Your system asks for your password in its own window. The rule line
is built into Steelbound; no file from your user folder is copied as root. Without `pkexec` (and
under Proton) **Copy command** puts the commands from [Setup (once)](#setup-once), step 2, on the
clipboard; paste them into a terminal. Afterwards unplug the USB adapter and plug it back in.
"installed, but cannot be opened yet" usually means exactly that: replug the adapter (or log out
and back in).

### Check: Controller (USB)

Linux must see the controller (`0a7b:d000`, `lsusb`). "Linux uses it as a plain gamepad (xpad)"
is normal while the bridge is not running: the bridge takes the controller over while it runs and
gives it back when it quits. Not found: check the Xbox-to-USB adapter and plug it in directly
(no hub). "Cannot be checked from here" appears where `/sys` is not visible (for example in WSL).

### Check: SBC bridge

Steelbound asks the bridge on `127.0.0.1:47321` the same way the game does. "running, controller
connected" = ready. "running, but it sees no controller" = see the two lines above. "not running"
= start it: **Start now** (Wine), the Steam launch option (Proton), or one of the ways in
[Starting the bridge with Steelbound](#starting-the-bridge-with-steelbound).

## Setup (once)

1. **Find the files.** They are in the `linux` folder of the Steelbound release package, next to
   `Steelbound.exe`: `sbc-bridge.py`, `60-steel-battalion-controller.rules` and this README. Run
   the commands below in that folder. (Older packages do not contain the folder; then get the
   three files from this folder of the repository.)

2. **Allow your user to open the controller without sudo:**

   ```bash
   sudo cp 60-steel-battalion-controller.rules /etc/udev/rules.d/
   sudo udevadm control --reload-rules && sudo udevadm trigger
   ```

   Then unplug the controller's USB adapter and plug it back in.

3. **Check that the controller is seen** (press buttons, move the levers; Ctrl+C to stop):

   ```bash
   python3 sbc-bridge.py --monitor
   ```

   Every change is printed with button names, axes, tuner and gear; every 10 seconds a summary
   line follows (reports, errors, Steelbound connections). If it says `libusb-1.0 not found`:
   `sudo apt install libusb-1.0-0` (or your distribution's libusb package).

4. **In the Steelbound launcher**, turn on **Original controller (USB)** (setting `sbc_usb=1`) and
   press **Check**. With the bridge running it reads "SBC bridge running, controller connected".

## Starting the bridge with Steelbound

The bridge has to run while Steelbound runs. Steelbound finds it on its own under Wine/Proton.
The controller can be unplugged and plugged in again during play, as on Windows. Pick one way:

**A. Steam (Steelbound added as a non-Steam game, Proton).** Steelbound → *Properties…* →
*Launch options*:

```bash
python3 '/path/to/Steelbound/linux/sbc-bridge.py' --idle-exit & %command%
```

The part before `%command%` runs on your normal system (outside the Steam runtime container), so
it uses your Python and libusb and the udev rule from step 2. Steam may show Steelbound as running
until the bridge has quit (about a minute after closing); if that bothers you, use C.

**B. Lutris.** *Configure* → *System options* → *Pre-launch script*:

```bash
/usr/bin/python3 '/path/to/Steelbound/linux/sbc-bridge.py' --idle-exit
```

Leave *Wait for pre-launch script completion* off. (Lutris needs an absolute path as the first
word, hence `/usr/bin/python3`.)

**C. With every login (works with every launcher: Steam, umu, Lutris, Heroic, Bottles, …).** The
bridge then always runs in the background and waits for the controller and for Steelbound:

```bash
mkdir -p ~/.config/autostart
cat > ~/.config/autostart/steelbound-sbc-bridge.desktop <<EOF
[Desktop Entry]
Type=Application
Name=Steelbound controller bridge
Exec=python3 "/path/to/Steelbound/linux/sbc-bridge.py"
NoDisplay=true
EOF
```

Log out and back in (or start it once by hand, see D). While it runs, other programs don't see
the controller as a gamepad. To turn this off, delete
`~/.config/autostart/steelbound-sbc-bridge.desktop` and log out and back in.

**D. By hand:** `python3 sbc-bridge.py` in a terminal, before or while Steelbound runs.

`--idle-exit` (A and B) keeps the bridge running while the launcher or the game is open – also
while the launcher just sits in its menus – and quits it about a minute after both have closed
(at the earliest five minutes after it started, for slow Proton starts). If a bridge is already
running (for example from C), a second start with `--idle-exit` does nothing.

Replace `/path/to/Steelbound` with your folder; the launcher's "Linux setup" does that for you.
Keep the single quotes if the path contains spaces.

## Options

| Environment variable | Where | Meaning |
|---|---|---|
| `STEELBOUND_SBC_BRIDGE` | Steelbound (Wine side) | unset: bridge used automatically under Wine only. `0`/`off`: never. `1`/`on`: also on Windows. `<port>` or `127.x.y.z:<port>`: other loopback address (other addresses are refused; the bridge only listens on 127.0.0.1). |
| `STEELBOUND_SBC_BRIDGE_PORT` | sbc-bridge.py | listening port (default 47321) |

`sbc-bridge.py --fake` sends a synthetic controller (cycles through the buttons, tuner and gears)
for testing without hardware. `python3 sbc_bridge_test.py` (repository only) tests the bridge
without a controller.

## Checking it

The launcher's status line under "Original controller (USB)" shows one of:

| Status | Meaning |
|---|---|
| SBC bridge running, controller connected | everything is ready |
| SBC bridge running, but it sees no controller | plug in the USB adapter; first time: udev rule (setup step 2) |
| No SBC bridge found | the bridge is not running – start it (see above) |
| Your Steel Battalion Controller is seen as a gamepad … | the controller is bound to `xpad`; start the bridge |

In the game, the feedback report (F11) contains a line `controller bridge: ...` (in the log:
`CTRL: SBC-Bridge ...`), for example
`bridge=auto (wine) target=127.0.0.1:47321 state=connected opens=1`. `state=no answer` means the
bridge is not running; `helper running, no controller` means it runs but sees no controller.

## Troubleshooting

Stop a running bridge first (`pkill -f sbc-bridge.py`), then run `python3 sbc-bridge.py --monitor`:

| It prints | Meaning / what to do |
|---|---|
| `waiting for the controller (0A7B:D000) ...` | Linux does not see the controller. Check the USB adapter; `lsusb` should list `0a7b:d000`. |
| `controller found but cannot be opened: no permission?` | Install the udev rule (setup step 2), then unplug and replug the adapter. |
| `port 47321 is in use - is sbc-bridge already running?` | Another bridge is running (for example from autostart). That one works too; to test, stop it as above. |
| buttons and axes appear, but Steelbound does not react | Turn on **Original controller (USB)** in the launcher, and check the status line / `controller bridge:` line above. |
| `USB read error ... (still reading)` or short packets in the summary | Usually harmless glitches of the USB adapter; the bridge keeps reading and reopens the controller if the errors do not stop. If input stops, try another USB port (no hub). |
| `too many Steelbound connections` | More than 8 programs talk to the bridge at once; close old launcher windows. |
| The launcher's controller test shows a gamepad and Xbox buttons | That is `xpad`: the bridge is not running. Start it. |

## How it works (for the curious)

Datagrams on `127.0.0.1`, each `SBC1` + a type byte: Steelbound sends `H` (hello, once a second;
exactly 5 bytes) and `O` + 22 bytes (LED report). The bridge answers a hello with the current
state (`I` + report), `W` (controller open, nothing reported yet) or `N` (no controller), and
sends `I` + report to every client that said hello in the last 3 seconds, on every change. LED
reports are only taken from such a client. Packets with a wrong length or from anywhere else are
dropped; the bridge never listens on a network interface. For `--idle-exit` it looks at the names
of your own processes in `/proc` (`Steelbound.exe`, `sb_ldr.exe`) and nothing else.
