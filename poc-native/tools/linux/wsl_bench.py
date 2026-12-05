#!/usr/bin/env python3
"""wsl_bench.py - W716 LINUX-BENCH: Windows-Aufruf der unsichtbaren Linux-Testbank (wsl_bench.sh in WSL).

  python poc-native/tools/linux/wsl_bench.py [--stage DIR | --build OUT] [--distro Ubuntu-24.04]
         [--engine proton,wine,wine-dxvk] [--game sb,loc] [--mode menu|mission] [--secs N] [--trace]
         [--sb-image PFAD] [--loc-image PFAD] [--loc-seed DIR] [--cpus LISTE] [--tag NAME] [--copy-back DIR]
         [--launcher-check] [--set "k=v;..."] [--dxvk DIR] [--env "K=V ..."] [--lp-threads N|auto]

  --stage DIR    fertiger Release-Ordner (Steelbound.exe + sb_ldr.exe + sb_emu.dll + ...), z. B. die Stage von
                 tools/ci/build_release.py oder ein entpacktes Release-ZIP
  --build OUT    Release-aehnlichen Ordner selbst bauen (build_release.py: Client + Launcher, -A Win32, community,
                 Stage-Zusammenstellung) in OUT (ausserhalb des Quellbaums); LICENSE/THIRD_PARTY.md duerfen fehlen
                 (privates Repo) - die Bank braucht nur die Programmdateien
  --sb-image / --loc-image  Windows-Pfade der Spielabbilder; Standard aus der user.cfg des Nutzers (nur gelesen:
                 game_image, launcher_loc_image). Die Abbilder werden in WSL ueber /mnt/<lw>/ gelesen, nie kopiert.
  --loc-seed DIR LoC-Spielstand-Vorlage (TDATA-Ordner) fuer --mode mission
  --copy-back DIR  summary.md und result.txt-Dateien des Laufs nach DIR (Windows) kopieren
  --dxvk DIR     entpacktes DXVK-Release (x32/, x64/) fuer die Engine wine-dxvk (Windows-Pfad, nur gelesen)
  --env "K=V ..."  zusaetzliche Umgebung fuer den Spielprozess (Versuche)

Schreibt nichts in %LOCALAPPDATA%\\Steelbound und in keine Build-Ordner anderer Worktrees: die Stage wird nach
WSL ~/sbtest/bench/app kopiert, alle Laeufe (Prefix, Daten, Logs) liegen unter ~/sbtest/bench (SB_BENCH_ROOT).
Kein Fenster auf dem Windows-Desktop (Xvfb in WSL, kein WSLg), kein Ton auf dem Windows-Geraet (ALSA-Null).
Exit = Exit von wsl_bench.sh (0 alle Ziele erreicht, 1 nicht alle, 2 Umgebung/Aufruf), 3 = Aufruf hier falsch.
"""
import argparse
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
CREATE_NO_WINDOW = 0x08000000
NEEDED = ("Steelbound.exe", "sb_ldr.exe", "sb_emu.dll", "sb_native.cfg")


def wsl_path(p):
    """Laufwerkspfad (Buchstabe:\\Ordner) -> /mnt/<buchstabe>/Ordner (WSL-Standard-Automount)."""
    p = os.path.abspath(p).replace("\\", "/")
    m = re.match(r"^([A-Za-z]):/(.*)$", p)
    if not m:
        raise ValueError("kein Laufwerkspfad: " + p)
    return "/mnt/%s/%s" % (m.group(1).lower(), m.group(2))


def user_cfg_value(key):
    """Wert aus der user.cfg des Nutzers lesen (nur lesen, nichts schreiben)."""
    base = os.environ.get("LOCALAPPDATA", "")
    path = os.path.join(base, "Steelbound", "user.cfg")
    try:
        with open(path, encoding="utf-8", errors="replace") as f:
            for line in f:
                k, sep, v = line.strip().partition("=")
                if sep and k.strip() == key:
                    return v.strip()
    except OSError:
        pass
    return ""


def build_stage(out):
    sys.path.insert(0, os.path.join(ROOT, "poc-native", "tools", "ci"))
    import build_release as br  # noqa: E402

    if os.path.abspath(out).lower().startswith(ROOT.lower() + os.sep):
        print("FEHLER: --build OUT muss ausserhalb des Quellbaums liegen", file=sys.stderr)
        return None
    a = argparse.Namespace(repro=False, probe=True, generator="", toolset="", sdk="", debuginfo="")
    bdir = os.path.join(out, "build")
    # Versionsinfo verlangt x.y.z[-pre] (sb_verinfo.cmake): Bank-Builds als <VERSION>-bench kennzeichnen
    with open(os.path.join(ROOT, "poc-native", "VERSION"), encoding="utf-8") as f:
        ver = f.read().strip() + "-bench"
    if br.build(bdir, ver, a) != 0:
        return None
    commit, date, _epoch = br.commit_info()
    stage = os.path.join(out, "stage", "Steelbound-%s-win32" % ver)
    if os.path.isdir(stage):
        import shutil
        shutil.rmtree(stage)
    bases = {"build_h": os.path.join(bdir, "harness"), "build_l": os.path.join(bdir, "launcher"), "src": ROOT}
    missing = [m for m in br.assemble(stage, bases, commit, date, ver) if m not in ("LICENSE", "THIRD_PARTY.md")]
    if missing:
        print("FEHLER: Stage unvollstaendig: " + ", ".join(missing), file=sys.stderr)
        return None
    return stage


def wsl(distro, script, *args):
    """bash-Skript in WSL ausfuehren. --exec: ohne die Standard-Shell der Distribution (die wuerde $1 usw. vorher
    aufloesen). Ausgabe zeilenweise durchreichen (CREATE_NO_WINDOW: kein Konsolenfenster)."""
    cmd = ["wsl.exe", "-d", distro, "--exec", "bash", "-c", script, "wsl_bench"] + list(args)
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8",
                         errors="replace", creationflags=CREATE_NO_WINDOW)
    for line in p.stdout:
        print(line, end="", flush=True)
    return p.wait()


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    src = ap.add_mutually_exclusive_group(required=True)
    src.add_argument("--stage")
    src.add_argument("--build")
    ap.add_argument("--distro", default="Ubuntu-24.04")
    ap.add_argument("--engine", default="proton,wine", help="proton, wine, wine-dxvk (braucht --dxvk)")
    ap.add_argument("--game", default="sb,loc")
    ap.add_argument("--mode", default="menu", choices=("menu", "mission"))
    ap.add_argument("--secs", type=int, default=240)
    ap.add_argument("--trace", action="store_true")
    ap.add_argument("--sb-image")
    ap.add_argument("--loc-image")
    ap.add_argument("--loc-seed")
    ap.add_argument("--cpus", default="24-27")
    ap.add_argument("--lp-threads", default="auto")
    ap.add_argument("--tag", default="")
    ap.add_argument("--set", default="")
    ap.add_argument("--launcher-check", action="store_true")
    ap.add_argument("--copy-back")
    ap.add_argument("--dxvk")
    ap.add_argument("--env", default="")
    a = ap.parse_args(argv)

    stage = build_stage(a.build) if a.build else a.stage
    if not stage or not all(os.path.isfile(os.path.join(stage, n)) for n in NEEDED):
        print("FEHLER: kein Release-Ordner (%s) in '%s'" % (", ".join(NEEDED), stage), file=sys.stderr)
        return 3
    sb_img = a.sb_image or user_cfg_value("game_image")
    loc_img = a.loc_image or user_cfg_value("launcher_loc_image")
    args = ["--engine", a.engine, "--game", a.game, "--mode", a.mode, "--secs", str(a.secs), "--cpus", a.cpus,
            "--lp-threads", a.lp_threads]
    if sb_img:
        args += ["--sb-image", wsl_path(sb_img)]
    if loc_img:
        args += ["--loc-image", wsl_path(loc_img)]
    if a.loc_seed:
        args += ["--loc-seed", wsl_path(a.loc_seed)]
    if a.trace:
        args.append("--trace")
    if a.launcher_check:
        args.append("--launcher-check")
    if a.tag:
        args += ["--tag", a.tag]
    if a.set:
        args += ["--set", a.set]
    if a.dxvk:
        args += ["--dxvk", wsl_path(a.dxvk)]
    if a.env:
        args += ["--env", a.env]
    # Stage + Skript nach WSL kopieren (Programmdateien, keine Spieldaten), dann die Bank starten
    prep = ('set -e; B="${SB_BENCH_ROOT:-$HOME/sbtest/bench}"; mkdir -p "$B"; rm -rf "$B/app.new"; '
            'cp -r "$1" "$B/app.new"; rm -rf "$B/app"; mv "$B/app.new" "$B/app"; '
            'tr -d "\\r" < "$2" > "$B/wsl_bench.sh"; shift 2; exec bash "$B/wsl_bench.sh" --app "$B/app" "$@"')
    rc = wsl(a.distro, prep, wsl_path(stage), wsl_path(os.path.join(HERE, "wsl_bench.sh")), *args)
    if a.copy_back and a.tag:
        os.makedirs(a.copy_back, exist_ok=True)
        back = ('B="${SB_BENCH_ROOT:-$HOME/sbtest/bench}/runs/$1"; cd "$B" && '
                'tar -cf "$2/bench_$1.tar" summary.md */result.txt */set.txt */out/start_game.txt 2>/dev/null; true')
        wsl(a.distro, back, a.tag, wsl_path(a.copy_back))
    return rc


if __name__ == "__main__":
    sys.exit(main())
