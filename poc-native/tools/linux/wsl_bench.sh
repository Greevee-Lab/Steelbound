#!/bin/bash
# wsl_bench.sh - W716 LINUX-BENCH: unsichtbare Linux-Testbank fuer Steelbound unter Proton (umu + GE-Proton) und Wine.
#
# Laeuft in einer Linux-Umgebung (gebaut fuer WSL2 Ubuntu 24.04, geht auf jedem Linux mit Xvfb). Startet den
# Release-Ordner (Launcher + Client zusammen, kein Dev-Layout) je Engine in einem EIGENEN Prefix, immer auf einem
# eigenen Xvfb-Display (kein Fenster auf einem echten Bildschirm, kein WSLg), Ton in eine ALSA-Null-Senke (nichts
# wird abgespielt, kein PulseAudio/WSLg-Pulse). Spielabbilder werden nur gelesen (Pfad ueber Z:), nie kopiert.
# Testkonfiguration liegt nur im Bench-Ordner (SB_NO_USERCFG=1, portable.txt, eigener HDD-Ordner je Lauf).
#
#   wsl_bench.sh --app DIR [--engine proton,wine,wine-dxvk] [--game sb,loc] [--mode menu|mission] [--secs N]
#                [--sb-image PFAD] [--loc-image PFAD] [--loc-seed DIR] [--trace] [--cpus LISTE]
#                [--bench DIR] [--tag NAME] [--proton DIR] [--dxvk DIR] [--set "k=v;..."] [--env "K=V ..."]
#                [--launcher-check]
#
#   --app DIR        Release-Ordner (Steelbound.exe, sb_ldr.exe, sb_emu.dll, sb_native.cfg, ...); wird je Lauf
#                    in den Laufordner kopiert (Programmdateien, keine Spieldaten)
#   --engine LISTE   proton (umu-run + GE-Proton, DXVK), wine (System-Wine, wined3d/OpenGL),
#                    wine-dxvk (System-Wine + DXVK aus --dxvk DIR, entspricht "winetricks dxvk"; DIR = entpacktes
#                    DXVK-Release mit x32/ und x64/, Version passend zur Wine-Version - nichts wird geladen)
#   --game LISTE     sb, loc
#   --mode           menu: bis Meilenstein menu (+ Rest der Laufzeit stabil);
#                    mission: SB Teststart Mission 1 (mission_autostart, wie Launcher --alpha-mission),
#                    LoC Solo-Partie im System Link (LAN ohne steelnet, loc_solo_start, Lobby-Folge wie W592)
#   --secs N         Laufzeit des Clients (--run-seconds), Standard 240
#   --sb-image/--loc-image  Linux-Pfad des Spielabbilds (nur gelesen)
#   --loc-seed DIR   LoC-Spielstand-Vorlage (TDATA) fuer --mode mission (wird in den Laufordner kopiert)
#   --trace          Wine-Debugspur WINEDEBUG=+seh,+process,+loaddll (bzw. SB_BENCH_WINEDEBUG)
#   --cpus LISTE     taskset-Kerne (Standard 24-27)
#   --lp-threads N   llvmpipe/lavapipe-Rasterthreads (Standard auto: wine/wined3d = Anzahl Kerne, DXVK-Engines 0).
#                    W716-Befund: lavapipe liest mit Rasterthreads in der SB-Mission unter DXVK Adresse 0 im JIT-Code
#                    (alle Rasterthreads zugleich), danach stirbt der Prozess in Wines Signalhandler; einfaedig stabil,
#                    D3D11-Debug-Schicht unter Windows meldet nichts -> Fehler des Software-Treibers, nicht des Spiels.
#   --launcher-check Launcher-Kommandozeile (--userdata, --check) je Engine im Laufordner (portable)
#   --env "K=V ..."  zusaetzliche Umgebungsvariablen fuer den Spielprozess (Versuche, z. B. PROTON_USE_WOW64=1)
#   --eval-only TAG  vorhandene Laeufe von runs/TAG neu auswerten (summary.md neu, nichts wird gestartet)
#
# Ausgabe: <bench>/runs/<tag>/<engine>_<game>_<mode>/ (out/sb_harness.log, out/start_game.txt, wine.log,
# result.txt) und <bench>/runs/<tag>/summary.md (Tabelle Engine x Spiel x Meilenstein x Laufzeit).
# Exit: 0 = alle Laeufe haben ihr Ziel erreicht, 1 = mindestens einer nicht, 2 = Aufruf/Umgebung fehlerhaft.
# Beendet nur eigene Prozesse (PID bzw. wineserver -k des eigenen Prefix).
set -u

BENCH=${SB_BENCH_ROOT:-$HOME/sbtest/bench}
APP="" ENGINES="proton,wine" GAMES="sb,loc" MODE="menu" SECS=240 TRACE=0 CPUS="24-27" TAG=""
SB_IMAGE="" LOC_IMAGE="" LOC_SEED="" PROTON_DIR="" EXTRA_SET="" LCHECK=0 DXVK_DIR="" EXTRA_ENV="" LP_THREADS=auto EVAL_ONLY=""
while [ $# -gt 0 ]; do
    case "$1" in
        --app) APP=$2; shift ;;
        --engine) ENGINES=$2; shift ;;
        --game) GAMES=$2; shift ;;
        --mode) MODE=$2; shift ;;
        --secs) SECS=$2; shift ;;
        --sb-image) SB_IMAGE=$2; shift ;;
        --loc-image) LOC_IMAGE=$2; shift ;;
        --loc-seed) LOC_SEED=$2; shift ;;
        --trace) TRACE=1 ;;
        --cpus) CPUS=$2; shift ;;
        --lp-threads) LP_THREADS=$2; shift ;;
        --bench) BENCH=$2; shift ;;
        --tag) TAG=$2; shift ;;
        --proton) PROTON_DIR=$2; shift ;;
        --set) EXTRA_SET=$2; shift ;;
        --dxvk) DXVK_DIR=$2; shift ;;
        --env) EXTRA_ENV=$2; shift ;;
        --eval-only) EVAL_ONLY=$2; shift ;;
        --launcher-check) LCHECK=1 ;;
        -h|--help) sed -n '2,41p' "$0"; exit 0 ;;
        *) echo "unbekannte Option: $1" >&2; exit 2 ;;
    esac
    shift
done

die() { echo "FEHLER: $*" >&2; exit 2; }
log() { echo "[bench $(date +%H:%M:%S)] $*"; }

[ -n "$EVAL_ONLY" ] || { [ -n "$APP" ] && [ -f "$APP/sb_ldr.exe" ] && [ -f "$APP/sb_emu.dll" ] && [ -f "$APP/Steelbound.exe" ] ||
    die "--app muss ein Release-Ordner sein (Steelbound.exe, sb_ldr.exe, sb_emu.dll): '$APP'"; }
case "$MODE" in menu|mission) ;; *) die "--mode menu|mission" ;; esac
command -v Xvfb >/dev/null || die "Xvfb fehlt (sudo apt install xvfb)"
[ -z "$TAG" ] && TAG=$(date +%Y%m%d-%H%M%S)
RUNS="$BENCH/runs/$TAG"
mkdir -p "$RUNS" "$BENCH/pfx" || die "Bench-Ordner nicht anlegbar: $BENCH"
NCPU=$(taskset -c "$CPUS" nproc 2>/dev/null || echo 4)

# Linux-Pfad -> Wine-Pfad ueber Laufwerk Z: (Wurzel), Backslashes wie unter Windows
winpath() { printf 'Z:%s' "$1" | tr '/' '\\'; }
# --set-Wert maskieren (Semikolons in Folgen)
esc() { printf '%s' "$1" | sed 's/;/\\;/g'; }

# --- Unsichtbare Umgebung -------------------------------------------------------------------------------------------
XVFB_PID=""
cleanup() {
    if [ -n "$XVFB_PID" ] && kill -0 "$XVFB_PID" 2>/dev/null; then
        kill "$XVFB_PID" 2>/dev/null
        wait "$XVFB_PID" 2>/dev/null
    fi
}
trap cleanup EXIT
trap 'exit 130' INT TERM

start_xvfb() {
    local n
    for n in $(seq 90 130); do
        # freies Display: weder Sperrdatei noch abstrakter Socket in Benutzung
        [ -e "/tmp/.X$n-lock" ] && continue
        grep -q "@/tmp/.X11-unix/X$n\$" /proc/net/unix 2>/dev/null && continue
        Xvfb ":$n" -screen 0 1280x1024x24 -nolisten tcp -noreset > "$RUNS/xvfb.log" 2>&1 &
        XVFB_PID=$!
        local i
        for i in $(seq 40); do
            # nur das eigene Xvfb zaehlt: startet ein zweiter Lauf gleichzeitig dasselbe Display, beendet sich einer
            # der beiden Server ("already active") - der muss das naechste Display nehmen
            sleep 0.25
            kill -0 "$XVFB_PID" 2>/dev/null || break
            if DISPLAY=":$n" xdpyinfo >/dev/null 2>&1 || grep -q "@/tmp/.X11-unix/X$n\$" /proc/net/unix 2>/dev/null; then
                sleep 0.5
                kill -0 "$XVFB_PID" 2>/dev/null || break
                BENCH_DISPLAY=":$n"
                return 0
            fi
        done
        kill "$XVFB_PID" 2>/dev/null
        wait "$XVFB_PID" 2>/dev/null
        XVFB_PID=""
    done
    return 1
}

invisible_env() {
    # Kein WSLg/Wayland/echter X-Server, kein Pulse (WSLg-Pulse spielt sonst auf dem Windows-Geraet ab)
    unset WAYLAND_DISPLAY PULSE_SERVER PULSE_COOKIE
    export DISPLAY="$BENCH_DISPLAY"
    export XDG_RUNTIME_DIR="$BENCH/xdg"
    mkdir -p "$XDG_RUNTIME_DIR" && chmod 700 "$XDG_RUNTIME_DIR"
    export PULSE_SERVER="unix:$BENCH/xdg/no-pulse"   # existiert nie -> libpulse verbindet nicht
    export PULSE_RUNTIME_PATH="$BENCH/xdg/pulse"
    # ALSA: Standardgeraet = Null-Senke (Datei nur im Bench-Ordner, ueber HOME-unabhaengigen Pfad)
    export ALSA_CONFIG_PATH="$BENCH/alsa.conf"
    cat > "$ALSA_CONFIG_PATH" <<'EOF'
# W716 wsl_bench: Standard-PCM verwirft alles (kein Ton auf einem echten Geraet)
pcm.!default { type null }
ctl.!default { type hw card 0 }
pcm.null { type null }
EOF
    export LP_NUM_THREADS="$NCPU"
    unset WINEDEBUG
    [ "$TRACE" = 1 ] && export WINEDEBUG="${SB_BENCH_WINEDEBUG:-+seh,+process,+loaddll}"
    [ "$TRACE" = 1 ] || export WINEDEBUG="${SB_BENCH_WINEDEBUG:-err+all,fixme-all}"
}

# --- Engines --------------------------------------------------------------------------------------------------------
find_proton() {
    [ -n "$PROTON_DIR" ] && { [ -x "$PROTON_DIR/proton" ] && return 0; die "--proton: kein Proton-Ordner '$PROTON_DIR'"; }
    PROTON_DIR=$(ls -d "$HOME"/.local/share/Steam/compatibilitytools.d/*/ 2>/dev/null | sort -V | tail -1)
    PROTON_DIR=${PROTON_DIR%/}
    [ -x "$PROTON_DIR/proton" ]
}

engine_ok() {
    case "$1" in
        proton) command -v umu-run >/dev/null || [ -x "$HOME/.local/bin/umu-run" ] || return 1; find_proton ;;
        wine) command -v wine >/dev/null ;;
        wine-dxvk) command -v wine >/dev/null && [ -f "$DXVK_DIR/x32/d3d11.dll" ] && [ -f "$DXVK_DIR/x64/d3d11.dll" ] ;;
        *) return 1 ;;
    esac
}

UMU=$(command -v umu-run || echo "$HOME/.local/bin/umu-run")

# engine_env ENGINE: setzt WINEPREFIX und RUNNER
engine_env() {
    export WINEPREFIX="$BENCH/pfx/$1"
    case "$1" in
        proton)
            # fester Proton-Ordner und kein Runtime-Update: umu laedt nichts nach
            # PROTONFIXES_DISABLE: keine Datenbank-Abfrage/Spiel-Fixes, PROTON_USE_XALIA=0: kein Barrierefreiheits-Helfer
            export GAMEID=umu-default PROTONPATH="$PROTON_DIR" UMU_RUNTIME_UPDATE=0 STORE=none PROTONFIXES_DISABLE=1 PROTON_USE_XALIA=0
            RUNNER=("$UMU")
            ;;
        wine|wine-dxvk)
            unset GAMEID PROTONPATH
            export WINEARCH=win64
            RUNNER=(wine)
            ;;
    esac
    # kein Mono/Gecko-Dialog (wuerde nachladen wollen), keine Menue-Eintraege; wine-dxvk: DXVK statt wined3d
    # winedbg aus: ein Absturz endet den Lauf sofort statt in einem (unsichtbaren) Debugger-Dialog zu warten
    WINEDLLOVERRIDES="mscoree,mshtml=d;winemenubuilder.exe=d;winedbg.exe=d"
    [ "$1" = wine-dxvk ] && WINEDLLOVERRIDES="$WINEDLLOVERRIDES;d3d11,dxgi,d3d10core,d3d9=n,b"
    export WINEDLLOVERRIDES
}

prefix_init() { # einmal je Engine: Prefix anlegen (ohne Mono/Gecko-Abfragen), wine-dxvk: DXVK-DLLs einsetzen
    local e=$1
    [ -f "$WINEPREFIX/.sb_bench_ok" ] && return 0
    log "$e: Prefix anlegen ($WINEPREFIX)"
    mkdir -p "$WINEPREFIX"
    case "$e" in
        proton) "$UMU" wineboot -u > "$WINEPREFIX/../$e-init.log" 2>&1 ;;
        *) wineboot -i > "$WINEPREFIX/../$e-init.log" 2>&1; wineserver -w ;;
    esac
    if [ "$e" = wine-dxvk ]; then
        local d f
        for d in x32:syswow64 x64:system32; do
            for f in d3d11 dxgi d3d10core d3d9; do
                [ -f "$DXVK_DIR/${d%%:*}/$f.dll" ] || continue
                cp -f "$DXVK_DIR/${d%%:*}/$f.dll" "$WINEPREFIX/drive_c/windows/${d##*:}/$f.dll" || return 1
            done
        done
    fi
    [ -d "$WINEPREFIX/drive_c" ] || return 1
    date > "$WINEPREFIX/.sb_bench_ok"
}

kill_prefix() { # nur der eigene Prefix
    case "$1" in
        proton) WINEPREFIX="$BENCH/pfx/proton" "$PROTON_DIR/files/bin/wineserver" -k 2>/dev/null ;;
        *) WINEPREFIX="$BENCH/pfx/$1" wineserver -k 2>/dev/null ;;
    esac
}

# --- Testfolgen -----------------------------------------------------------------------------------------------------
# LoC: Titel -> System Link Play -> MISSION SELECT -> MatchMaking -> Create Match -> MISSION 00 -> CREATE (Lobby),
# BEGIN -> YES, VT-Auswahl zeitgesteuert (W592 solo602.py, belegt unter Windows)
LOC_LOBBY="scn=1.1+90>32,8;scn=5.1+60>40,6;f+30>32,8;scn=3.1+60>32,8;scn=8.1+60>32,8;scn=8.0+60>98,8;f+30>32,8;mn0=0+60>32,8;f+60>104,8;f+40>32,8;"
LOC_BEGIN="f+240>0,1;f+30>98,10;f+40>98,10;f+40>98,10;f+40>32,10;f+90>0,1;f+30>100,10;f+40>32,10;f+120>0,1;"
LOC_VT="f+300>0,1;f+30>32,8;f+120>0,1;f+30>32,8;f+90>32,8;f+120>0,1;f+30>98,8;f+30>98,8;f+30>32,8;f+120>0,1;f+600>0,1;sync>=60>32,8;sync>=200>0,1"
LOC_MISSION="400:72,20;700:73,20;1100:290,99999;1120:291,99999;1140:292,99999;1160:293,99999;1180:294,99999;1500:13,6;1700:13,6;1850:82,10;1900:69,20;1950:32,50@120;2650:82,10@800;2000:87,200@600;2300:65,40@600;2400:0,1;6000:0,1;9000:0,1"

game_set() { # game_set GAME RUNDIR -> --set-Kette (stdout)
    local g=$1 r=$2 s
    s="vr_enable=0;audio_live=1;audio_capture=0;input_focus_only=1;alpha_welcome=0;replay_autoplay=;width=640;height=480;aspect_mode=1;interp_fps=0;window_mode=0"
    if [ "$g" = sb ]; then
        s="$s;game_image=$(winpath "$SB_IMAGE");hdd_root=$(winpath "$r/hdd")"
        [ "$MODE" = mission ] &&
            s="$s;mission_autostart=1;mission_vt=-1;mission_difficulty=-1;mission_skip_intro=1;hdd_root_us=$(winpath "$r/hdd_us")"
    else
        s="$s;loc_boot=1;game_image=$(winpath "$LOC_IMAGE");hdd_root=$(winpath "$r/hdd");hdd_root_loc=$(winpath "$r/hdd_loc")"
        if [ "$MODE" = mission ]; then
            s="$s;loc_sync=1;loc_replay=999999:0,1;loc_steps=$(esc "$LOC_LOBBY$LOC_BEGIN$LOC_VT");loc_replay_tick=$(esc "$LOC_MISSION")"
            s="$s;loc_transport=udp;loc_lan=1;loc_lan_room=BENCH$$;loc_net_addr=random;loc_solo_start=1"
        fi
    fi
    [ -n "$EXTRA_SET" ] && s="$s;$EXTRA_SET"
    printf '%s' "$s"
}

# --- Auswertung -----------------------------------------------------------------------------------------------------
MS_ORDER="loader config d3d11 shader image memory audio input net frame menu"
last_ms() { # letzter erreichter Meilenstein (ok/warn) aus out/start_game.txt bzw. MILESTONE:-Zeilen
    local r=$1 m best="-"
    local f="$r/out/start_game.txt" h="$r/out/sb_harness.log"
    for m in $MS_ORDER; do
        if grep -a -q -E "^$m[ =:]+(ok|warn)" "$f" 2>/dev/null || grep -a -q -E "MILESTONE: .*\b$m\b.*(ok|warn)" "$h" 2>/dev/null; then
            best=$m
        fi
    done
    printf '%s' "$best"
}

evaluate() { # evaluate ENGINE GAME RUNDIR RC SECONDS -> result.txt + Tabellenzeile
    local e=$1 g=$2 r=$3 rc=$4 dt=$5 h ms goal reached="nein" extra="" ap fr
    h="$r/out/sb_harness.log"     # eigene Zeile: in "local a=.. b=$a" wird $a vor der Zuweisung ausgewertet
    ms=$(last_ms "$r")
    goal=menu
    [ "$MODE" = mission ] && goal=mission
    if [ "$ms" = menu ]; then
        [ "$goal" = menu ] && reached="ja"
        if [ "$goal" = mission ]; then
            if [ "$g" = sb ] && grep -a -q "MISSION-AUTO: .*Mission laeuft" "$h" 2>/dev/null; then
                reached="ja"; ms="mission"
            elif [ "$g" = loc ] && grep -a -q -E "LOCSYNC: (t=[0-9]+s )?Rahmen=[1-9][0-9]{3,} " "$h" 2>/dev/null; then
                reached="ja"; ms="mission"
            fi
        fi
    fi
    ap=$(grep -a -m1 "AUDIO-PATH:" "$h" 2>/dev/null | sed 's/.*AUDIO-PATH: //' | cut -d' ' -f1,4-6)
    fr=$(grep -a -o "watchdog: [0-9]*s, Frames=[0-9]*" "$h" 2>/dev/null | tail -1 | grep -o "[0-9]*$")
    grep -a -q "watchdog: --run-seconds erreicht" "$h" 2>/dev/null && extra="geordnetes Ende"
    # Sehr langsame Darstellung (Software-Treiber): der 5-s-Zaehler des Watchdogs driftet hinter die Uhr, dann endet
    # der Testlauf ueber den Hauptthread-Ausgang (Sleep run-seconds + 3 s, Exit 0, Statistikzeilen) - ebenfalls stabil
    if [ -z "$extra" ] && [ "$rc" = 0 ] && [ "$dt" -ge "$SECS" ] && grep -a -q "KRNL unimplementierte Aufrufe" "$h" 2>/dev/null; then
        extra="Ende nach Laufzeit (Hauptthread)"
    fi
    iso=$(grep -o "isolation=[A-Za-z-]*" "$r/isolation.txt" 2>/dev/null | cut -d= -f2)
    [ "$iso" = FEHLER ] && reached="nein"
    # Ziel nur mit stabilem Rest der Laufzeit: geordnetes Ende des Clients (--run-seconds) und Exit 0
    if [ "$reached" = ja ] && { [ -z "$extra" ] || [ "$rc" != 0 ]; }; then
        reached="nein"
        ms="$ms, dann Abbruch"
    fi
    {
        echo "engine=$e game=$g mode=$MODE"
        echo "exit=$rc seconds=$dt secs=$SECS milestone=$ms goal=$goal reached=$reached frames=${fr:--}"
        echo "audio_path=$(grep -a -m1 "AUDIO-PATH:" "$h" 2>/dev/null | sed 's/.*AUDIO-PATH: //' | cut -c1-120)"
        echo "compat=$(grep -a -m1 "COMPAT:" "$h" 2>/dev/null | sed 's/.*COMPAT: //' | cut -c1-160)"
        echo "gfx=$(grep -a -m1 "COMPAT-GFX:" "$h" 2>/dev/null | sed 's/.*COMPAT-GFX: //' | cut -c1-120)"
        echo "end=${extra:--} isolation=${iso:--} lp_threads=$(grep -a -o 'LP_NUM_THREADS=[0-9]*' "$r/env.txt" 2>/dev/null | cut -d= -f2) env=${EXTRA_ENV:--}"
    } > "$r/result.txt"
    printf '| %s | %s | %s | %s | %s | %ss | %s | %s | %s | %s |\n' "$e" "$g" "$MODE" "$ms" "$reached" "$dt" "$rc" \
        "${fr:--}" "${ap:--}" "${iso:--}" >> "$RUNS/summary.md"
    [ "$reached" = ja ]
}

# --- Isolationsbeleg ------------------------------------------------------------------------------------------------
# Unix-Sockets des laufenden Spielprozesses: erlaubt sind nur der eigene Xvfb und der eigene wineserver. Jede
# Verbindung zu WSLg (X0, /mnt/wslg, PulseServer) oder einem PulseAudio-Server zaehlt als Fehler.
iso_check() { # iso_check RUNDIR PROZESSMUSTER -> RUNDIR/isolation.txt
    local r=$1 p ino peer bad=0 n=0 all
    p=""
    for ino in $(pgrep -f "$2"); do # der Spielprozess selbst (nicht umu.exe/start.exe mit demselben Pfad)
        [ "$(cat "/proc/$ino/comm" 2>/dev/null)" = sb_ldr.exe ] && p=$ino
    done
    if [ -z "$p" ]; then
        echo "isolation=- (Prozess nicht gefunden)" > "$r/isolation.txt"
        return
    fi
    all=$(ss -xpa 2>/dev/null)
    {
        echo "pid=$p display=$DISPLAY"
        for ino in $(printf '%s\n' "$all" | awk -v pid="pid=$p," 'index($0, pid) {print $8}'); do
            peer=$(printf '%s\n' "$all" | awk -v i="$ino" '$6 == i {print $5, $9}' | head -1)
            n=$((n + 1))
            echo "peer $ino: ${peer:-?}"
            case "$peer" in
                *"X11-unix/X${DISPLAY#:} "*|*wineserver*) ;;
                *) bad=1 ;;
            esac
        done
        echo "audio-drv: $(grep -o -E 'wine(alsa|pulse)\.drv' "/proc/$p/maps" 2>/dev/null | sort -u | tr '\n' ' ')"
        if [ $bad = 0 ]; then echo "isolation=ok sockets=$n"; else echo "isolation=FEHLER sockets=$n"; fi
    } > "$r/isolation.txt"
}

# --- Ein Lauf -------------------------------------------------------------------------------------------------------
run_one() { # run_one ENGINE GAME
    local e=$1 g=$2 r="$RUNS/${1}_${2}_$MODE" set t0 rc dt pid
    mkdir -p "$r/out" "$r/hdd" "$r/hdd_us" "$r/hdd_loc"
    cp -a "$APP/." "$r/app/"
    : > "$r/app/portable.txt"       # Datenordner = Programmordner (Lauf), nie ein Benutzerordner
    if [ "$g" = loc ] && [ "$MODE" = mission ] && [ -n "$LOC_SEED" ]; then
        cp -a "$LOC_SEED" "$r/hdd_loc/TDATA"
    fi
    set=$(game_set "$g" "$r")
    printf '%s\n' "$set" > "$r/set.txt"
    engine_env "$e"
    log "$e/$g/$MODE: Start (${SECS}s, Display $DISPLAY, Kerne $CPUS)"
    t0=$(date +%s)
    (
        cd "$r/app" || exit 2
        export SB_CFG_SET="$set" SB_OUT_DIR="$(winpath "$r/out")" SB_HDD_ROOT="$(winpath "$r/hdd")" SB_NO_USERCFG=1
        if [ "$LP_THREADS" != auto ]; then
            export LP_NUM_THREADS="$LP_THREADS"
        elif [ "$e" != wine ]; then
            export LP_NUM_THREADS=0       # DXVK auf lavapipe: einfaedig (siehe --lp-threads)
        fi
        for kv in $EXTRA_ENV; do export "${kv?}"; done
        export DXVK_LOG_PATH="$r" DXVK_LOG_LEVEL=info   # DXVK-Logs (d3d11/dxgi) je Lauf, nur bei DXVK-Engines
        if [ "$TRACE" = 1 ] && [ "$e" = proton ]; then export PROTON_LOG=1 PROTON_LOG_DIR="$r"; fi
        env | grep -E '^(LP_NUM_THREADS|WINEDLLOVERRIDES|WINEDEBUG|DISPLAY|PROTONPATH|UMU_RUNTIME_UPDATE|PULSE_SERVER|ALSA_CONFIG_PATH|DXVK_CONFIG|PROTON_USE_WOW64)=' > "$r/env.txt"
        exec taskset -c "$CPUS" timeout -k 20 $((SECS + 180)) "${RUNNER[@]}" ./sb_ldr.exe --run-seconds "$SECS"
    ) > "$r/wine.log" 2>&1 &
    pid=$!
    # Fortschritt sparsam: Meilenstein alle 30 s
    local lastp="" cur
    while kill -0 "$pid" 2>/dev/null; do
        sleep 10
        cur=$(last_ms "$r")
        if [ "$cur" != "$lastp" ]; then log "$e/$g: Meilenstein $cur ($(( $(date +%s) - t0 ))s)"; lastp=$cur; fi
        if [ "$cur" = menu ] && [ ! -f "$r/isolation.txt" ]; then
            iso_check "$r" "runs.$TAG.${e}_${g}_$MODE.app.sb_ldr\.exe"
        fi
    done
    wait "$pid"; rc=$?
    dt=$(( $(date +%s) - t0 ))
    kill_prefix "$e"
    [ "$e" = proton ] && [ -f "$r/steam-umu-default.log" ] && mv -f "$r/steam-umu-default.log" "$r/proton.log"
    evaluate "$e" "$g" "$r" "$rc" "$dt"
}

launcher_check() { # Launcher-Kommandozeile im Laufordner (portable): Datenorte, user.cfg schreiben, Einstellungen pruefen
    local e=$1 r="$RUNS/${1}_launcher" rc1 rc2 rc3
    mkdir -p "$r"
    cp -a "$APP/." "$r/app/"
    : > "$r/app/portable.txt"       # user.cfg entsteht nur im Laufordner
    engine_env "$e"
    ( cd "$r/app" && timeout -k 10 120 "${RUNNER[@]}" ./Steelbound.exe --userdata ) > "$r/userdata.txt" 2>&1
    rc1=$?
    # --check liest nur user.cfg: erst mit dem SB-Abbild schreiben (prueft den Schreibweg), dann pruefen. Unter Proton
    # startet umu.exe den Launcher ohne Konsole: die Textausgabe fehlt dort, der Exit-Code gilt (Wine: Text im Log)
    ( cd "$r/app" && timeout -k 10 120 "${RUNNER[@]}" ./Steelbound.exe --write-user-cfg         --set "game_image=$(winpath "$SB_IMAGE")" ) > "$r/write.txt" 2>&1
    rc2=$?
    ( cd "$r/app" && timeout -k 10 120 "${RUNNER[@]}" ./Steelbound.exe --check ) > "$r/check.txt" 2>&1
    rc3=$?
    kill_prefix "$e"
    printf '| %s | launcher | --userdata/--write-user-cfg/--check | exit %s/%s/%s | %s | - | - | - | - | %s |
' "$e"         "$rc1" "$rc2" "$rc3" "$([ $rc1 = 0 ] && [ $rc2 = 0 ] && [ $rc3 = 0 ] && echo ja || echo nein)"         "$(grep -q '^game_image=Z:' "$r/app/user.cfg" 2>/dev/null && echo user.cfg-im-Laufordner || echo -)" >> "$RUNS/summary.md"
}

# --- Ablauf ---------------------------------------------------------------------------------------------------------
if [ -n "$EVAL_ONLY" ]; then # Neuauswertung: Engine/Spiel/Modus aus dem Ordnernamen, Exit/Laufzeit aus result.txt
    RUNS="$BENCH/runs/$EVAL_ONLY"
    [ -d "$RUNS" ] || die "keine Laeufe: $RUNS"
    head -7 "$RUNS/summary.md" > "$RUNS/summary.new"
    mv -f "$RUNS/summary.new" "$RUNS/summary.md"
    FAIL=0
    for d in "$RUNS"/*_*_*/; do
        d=${d%/}; n=$(basename "$d")
        [ -f "$d/result.txt" ] || continue
        MODE=${n##*_}; g=${n%_*}; g=${g##*_}; e=${n%_*_*}
        rc=$(grep -o "exit=[0-9]*" "$d/result.txt" | head -1 | cut -d= -f2)
        dt=$(grep -o "seconds=[0-9]*" "$d/result.txt" | head -1 | cut -d= -f2)
        SECS=$(grep -o "secs=[0-9]*" "$d/result.txt" | head -1 | cut -d= -f2)
        [ -z "$SECS" ] && SECS=$dt       # aeltere result.txt ohne secs=
        evaluate "$e" "$g" "$d" "$rc" "$dt" || FAIL=1
    done
    cat "$RUNS/summary.md"
    exit $FAIL
fi
start_xvfb || die "kein Xvfb-Display startbar (siehe $RUNS/xvfb.log)"
invisible_env
log "Bench $RUNS, Display $DISPLAY (Xvfb PID $XVFB_PID), Ton: ALSA-Null, llvmpipe-Threads $LP_THREADS (wine $NCPU)"
{
    echo "# W716 Linux-Bench $TAG"
    echo
    echo "App: $(head -3 "$APP/VERSION.txt" 2>/dev/null | tail -1 | tr -d '\r'), Modus $MODE, Laufzeit ${SECS}s, Kerne $CPUS"
    echo "Vulkan: $(vulkaninfo --summary 2>/dev/null | grep -m1 -E 'deviceName' | sed 's/.*= //')"
    echo
    echo "| Engine | Spiel | Modus | Meilenstein | Ziel | Laufzeit | Exit | Rahmen | AUDIO-PATH | Isolation |"
    echo "|---|---|---|---|---|---|---|---|---|---|"
} > "$RUNS/summary.md"
FAIL=0
for e in ${ENGINES//,/ }; do
    if ! engine_ok "$e"; then
        log "$e: nicht verfuegbar - uebersprungen"
        printf '| %s | - | - | Engine fehlt | nein | - | - | - | - | - |\n' "$e" >> "$RUNS/summary.md"
        FAIL=1
        continue
    fi
    engine_env "$e"
    prefix_init "$e" || { log "$e: Prefix-Anlage fehlgeschlagen"; FAIL=1; continue; }
    [ "$LCHECK" = 1 ] && launcher_check "$e"
    for g in ${GAMES//,/ }; do
        img=$SB_IMAGE
        [ "$g" = loc ] && img=$LOC_IMAGE
        if [ -z "$img" ] || [ ! -r "$img" ]; then
            log "$e/$g: kein lesbares Spielabbild - uebersprungen"
            FAIL=1
            continue
        fi
        run_one "$e" "$g" || FAIL=1
    done
done
log "fertig: $RUNS/summary.md"
cat "$RUNS/summary.md"
exit $FAIL
