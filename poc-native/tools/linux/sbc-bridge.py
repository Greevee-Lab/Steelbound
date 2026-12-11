#!/usr/bin/env python3
"""sbc-bridge - Steel Battalion Controller (0A7B:D000) for Steelbound under Wine/Proton.

Wine's winusb.dll is a stub, so Steelbound cannot open the controller through WinUSB there.
This helper reads the controller on the Linux side with libusb and passes its raw reports to
Steelbound over UDP on 127.0.0.1. Steelbound decodes them exactly like on Windows, so all
buttons, the gear lever, the tuner dial, the pedals and the LEDs work. No compile step:
Python 3 + the system libusb-1.0 (libusb-1.0-0, present on Ubuntu/Mint) only.

It also takes the controller away from the kernel's xpad driver (which would otherwise treat
it as a plain gamepad) and gives it back on exit.

Contributed by galacticlemonade (community fork), GPL-3.0-or-later like the rest of Steelbound.
Unofficial: not covered by official support.

Usage:
  sbc-bridge.py              run the bridge (Ctrl+C to stop)
  sbc-bridge.py --monitor    also print every report (check the controller without the game)
  sbc-bridge.py --idle-exit  quit a minute after the launcher and the game have closed (for launch scripts)
  sbc-bridge.py --fake       no controller: send a synthetic one (testing)

Protocol (datagrams, each "SBC1" + type byte + payload), Steelbound side: input_sbc_usb.c
  game -> bridge  'H'               hello/keepalive (>= 1/s), exactly 5 bytes; answered with 'I', 'W' or 'N'
                  'O' + 22 bytes    LED report (exactly 27 bytes), sent to the controller unchanged;
                                    only accepted from a client that said hello in the last 3 s
  bridge -> game  'I' + n bytes     raw IN report (26 <= n <= 32), on every change and on 'H'
                  'W'               controller open, no report yet (it only reports changes)
                  'N'               bridge running, but no controller plugged in
Every client that said hello in the last 3 s gets the reports (launcher and game at the same
time); at most MAX_CLIENTS of them. Everything else is ignored. Only 127.0.0.1 is used.
"""
import argparse
import ctypes
import ctypes.util
import os
import signal
import socket
import struct
import sys
import threading
import time

VID, PID = 0x0A7B, 0xD000
DEFAULT_PORT = 47321


def env_port():
    """STEELBOUND_SBC_BRIDGE_PORT if it is a valid port, otherwise the default."""
    v = os.environ.get("STEELBOUND_SBC_BRIDGE_PORT", "").strip()
    if v.isdigit() and 0 < int(v) < 65536:
        return int(v)
    return DEFAULT_PORT


PORT = env_port()
MAGIC = b"SBC1"
IN_LEN, OUT_LEN, RAW_MAX = 26, 22, 32
HELLO_LEN, LED_LEN = len(MAGIC) + 1, len(MAGIC) + 1 + OUT_LEN
RECV_MAX = 64             # larger datagrams arrive truncated and fail the exact length checks
IDLE_EXIT_S = 60          # --idle-exit: quit this long after the last Steelbound process / hello
IDLE_START_S = 300        # --idle-exit: never quit earlier than this after starting (slow Proton start)
IDLE_CHECK_S = 5          # --idle-exit: how often the process list is looked at
CLIENT_TTL = 3.0          # a client counts as connected this long after its last hello
MAX_CLIENTS = 8           # launcher + game + short status probes; more are refused
ERR_REOPEN = 40           # this many read errors in a row: close and reopen the controller
STEELBOUND_EXES = {b"steelbound.exe", b"sb_ldr.exe", b"sb_launcher.exe"}

LIBUSB_ERROR_IO = -1
LIBUSB_ERROR_ACCESS = -3
LIBUSB_ERROR_NO_DEVICE = -4
LIBUSB_ERROR_BUSY = -6
LIBUSB_ERROR_TIMEOUT = -7
LIBUSB_ERROR_PIPE = -9
GONE = (LIBUSB_ERROR_NO_DEVICE, LIBUSB_ERROR_IO)  # unplugged; anything else: log and keep reading

# Button names bi0..38 (same order as Steelbound's sbc_test.c), for --monitor
BUTTONS = ("MainWeapon Fire LockOn Eject CockpitHatch Ignition Start OpenClose MapZoomInOut ModeSelect "
           "SubMonitor MainMonZoomIn MainMonZoomOut FSS Manipulator LineColorChange Washing Extinguisher "
           "Chaff TankDetach Override NightScope F1 F2 F3 MainWeaponControl SubWeaponControl MagazineChange "
           "Comm1 Comm2 Comm3 Comm4 Comm5 SightChange Tog:FilterControl Tog:OxygenSupply Tog:FuelFlowRate "
           "Tog:BufferMaterial Tog:VTLocation").split()


def log(msg):
    print(time.strftime("%H:%M:%S"), msg, flush=True)


def gear_name(raw):
    """Gear lever position like Steelbound's sbc_usb_gear_effective."""
    if raw == 254:
        return "R"
    if raw == 255:
        return "N"
    if raw == 0:
        return "-"  # between two positions
    return {7: "R", 0: "N", 1: "1", 2: "2", 3: "3", 4: "4", 5: "5"}.get(raw & 7, "?%d" % raw)


def describe(r):
    """Readable summary of one IN report (layout as in Steelbound's sbc_usb_parse_report)."""
    if len(r) < IN_LEN or r[0] != 0 or r[1] != IN_LEN:
        return "UNEXPECTED report (len %d): %s" % (len(r), r.hex())
    bits = r[2] | r[3] << 8 | r[4] << 16 | r[5] << 24 | (r[6] & 0x7F) << 32
    pressed = [n for i, n in enumerate(BUTTONS) if bits >> i & 1]

    def sb(v):
        return v - 256 if v > 127 else v
    return ("aim %3d,%3d  rot %4d  sight %4d,%4d  pedals L%3d M%3d R%3d  tuner %2d  gear %s  buttons: %s"
            % (r[9], r[11], sb(r[13]), sb(r[15]), sb(r[17]), r[19], r[21], r[23], r[24] & 15,
               gear_name(r[25]), " ".join(pressed) or "-"))


def steelbound_running(proc="/proc"):
    """True if a Steelbound launcher or game process of this user runs.

    Wine shows them as C:\\...\\<name>.exe in /proc/<pid>/cmdline and as <name>.exe in
    /proc/<pid>/comm. Only reads those two small files; processes that vanish or cannot be
    read are skipped. No shell, no external programs."""
    uid = os.getuid() if hasattr(os, "getuid") else None
    try:
        it = os.scandir(proc)
    except OSError:
        return False
    with it:
        for e in it:
            if not e.name.isdigit():
                continue
            try:
                if uid is not None and e.stat(follow_symlinks=False).st_uid != uid:
                    continue
                with open(os.path.join(proc, e.name, "cmdline"), "rb") as f:
                    a0 = f.read(4096).split(b"\0", 1)[0]
                names = [a0.replace(b"\\", b"/").rsplit(b"/", 1)[-1]]
                try:
                    with open(os.path.join(proc, e.name, "comm"), "rb") as f:
                        names.append(f.read(64).strip())
                except OSError:
                    pass
            except OSError:
                continue  # gone in between, or not ours to read
            if any(n.lower() in STEELBOUND_EXES for n in names):
                return True
    return False


def is_loopback(addr):
    return isinstance(addr, tuple) and len(addr) >= 2 and str(addr[0]).startswith("127.")


class Clients:
    """Steelbound sockets that said hello recently (bounded; launcher and game may both listen)."""

    def __init__(self, max_n=MAX_CLIENTS, ttl=CLIENT_TTL):
        self.max_n, self.ttl, self.seen = max_n, ttl, {}

    def hello(self, addr, now):
        """Register/refresh addr. -> 'new', 'known' or 'full' (refused, nothing stored)."""
        for c in [c for c, t in self.seen.items() if now - t >= self.ttl]:
            del self.seen[c]  # closed launcher/game sockets and old probes
        if addr in self.seen:
            self.seen[addr] = now
            return "known"
        if len(self.seen) >= self.max_n:
            return "full"
        self.seen[addr] = now
        return "new"

    def active(self, now):
        return [c for c, t in self.seen.items() if now - t < self.ttl]

    def is_active(self, addr, now):
        t = self.seen.get(addr)
        return t is not None and now - t < self.ttl


def idle_should_exit(now, started, alive):
    """--idle-exit: quit once nothing of Steelbound was alive for IDLE_EXIT_S, never before IDLE_START_S."""
    return now - alive > IDLE_EXIT_S and now - started > IDLE_START_S


class Usb:
    """Minimal libusb-1.0 wrapper (synchronous API, thread-safe in libusb)."""

    def __init__(self):
        name = ctypes.util.find_library("usb-1.0") or "libusb-1.0.so.0"
        try:
            self.lib = lib = ctypes.CDLL(name)
        except OSError:
            sys.exit("libusb-1.0 not found. Install it:  sudo apt install libusb-1.0-0")
        vp, i, u8p, ip = ctypes.c_void_p, ctypes.c_int, ctypes.POINTER(ctypes.c_ubyte), ctypes.POINTER(ctypes.c_int)
        lib.libusb_init.argtypes = [ctypes.POINTER(vp)]
        lib.libusb_open_device_with_vid_pid.argtypes = [vp, ctypes.c_uint16, ctypes.c_uint16]
        lib.libusb_open_device_with_vid_pid.restype = vp
        lib.libusb_close.argtypes = [vp]
        lib.libusb_set_auto_detach_kernel_driver.argtypes = [vp, i]
        lib.libusb_claim_interface.argtypes = [vp, i]
        lib.libusb_release_interface.argtypes = [vp, i]
        lib.libusb_interrupt_transfer.argtypes = [vp, ctypes.c_ubyte, u8p, i, ip, ctypes.c_uint]
        lib.libusb_control_transfer.argtypes = [vp, ctypes.c_uint8, ctypes.c_uint8, ctypes.c_uint16,
                                                ctypes.c_uint16, u8p, ctypes.c_uint16, ctypes.c_uint]
        lib.libusb_clear_halt.argtypes = [vp, ctypes.c_ubyte]
        lib.libusb_error_name.argtypes = [i]
        lib.libusb_error_name.restype = ctypes.c_char_p
        lib.libusb_get_device_list.argtypes = [vp, ctypes.POINTER(ctypes.POINTER(vp))]
        lib.libusb_get_device_list.restype = ctypes.c_ssize_t
        lib.libusb_free_device_list.argtypes = [ctypes.POINTER(vp), i]
        lib.libusb_get_device_descriptor.argtypes = [vp, ctypes.c_char_p]
        self.ctx = vp()
        rc = lib.libusb_init(ctypes.byref(self.ctx))
        if rc:
            sys.exit("libusb_init failed: %s" % self.err(rc))

    def err(self, rc):
        return self.lib.libusb_error_name(rc).decode()

    def present(self):
        """True if a 0A7B:D000 is on the bus (even if it cannot be opened)."""
        lst = ctypes.POINTER(ctypes.c_void_p)()
        n = self.lib.libusb_get_device_list(self.ctx, ctypes.byref(lst))
        found = False
        desc = ctypes.create_string_buffer(18)
        for k in range(max(n, 0)):
            if self.lib.libusb_get_device_descriptor(lst[k], desc) == 0:
                vid, pid = struct.unpack_from("<HH", desc.raw, 8)
                found = found or (vid, pid) == (VID, PID)
        if n >= 0:
            self.lib.libusb_free_device_list(lst, 1)
        return found

    def transfer(self, h, ep, data, length, timeout_ms):
        buf = (ctypes.c_ubyte * length).from_buffer_copy(data.ljust(length, b"\0")) if data else (ctypes.c_ubyte * length)()
        got = ctypes.c_int(0)
        rc = self.lib.libusb_interrupt_transfer(h, ep, buf, length, ctypes.byref(got), timeout_ms)
        return rc, bytes(buf[:max(0, min(got.value, length))])


class Controller:
    def __init__(self, usb):
        self.usb, self.h, self.ep_in, self.ep_out, self.initial = usb, None, 0x82, 0x01, b""

    def open(self):
        lib = self.usb.lib
        h = lib.libusb_open_device_with_vid_pid(self.usb.ctx, VID, PID)
        if not h:
            return False
        lib.libusb_set_auto_detach_kernel_driver(h, 1)  # take it from xpad, give it back on release
        rc = lib.libusb_claim_interface(h, 0)
        if rc:
            log("cannot claim the controller: %s" % self.usb.err(rc))
            lib.libusb_close(h)
            return False
        self.h = h
        self._find_endpoints()
        self.initial = self._get_report()
        log("initial state via GET_REPORT: %s" % ("received" if self.initial else "none (normal)"))
        log("controller opened (IN 0x%02x, OUT 0x%02x)" % (self.ep_in, self.ep_out))
        return True

    def _find_endpoints(self):
        """Interrupt endpoints of interface 0 from the configuration descriptor (like the WinUSB path)."""
        buf = (ctypes.c_ubyte * 512)()
        n = self.usb.lib.libusb_control_transfer(self.h, 0x80, 6, 0x0200, 0, buf, 512, 1000)
        if n <= 0:
            return
        d, pos, iface, ep_in, ep_out = bytes(buf[:min(n, 512)]), 0, -1, 0, 0
        while pos + 2 <= len(d) and d[pos] >= 2:
            ln, typ = d[pos], d[pos + 1]
            if pos + ln > len(d):
                break  # truncated descriptor
            if typ == 4 and ln >= 9:
                iface = d[pos + 2] if d[pos + 3] == 0 else -1
            elif typ == 5 and ln >= 7 and iface == 0 and d[pos + 3] & 3 == 3:
                addr, mps = d[pos + 2], struct.unpack_from("<H", d, pos + 4)[0]
                if addr & 0x80 and mps >= IN_LEN and not ep_in:
                    ep_in = addr
                elif not addr & 0x80 and mps >= OUT_LEN and not ep_out:
                    ep_out = addr
            pos += ln
        self.ep_in, self.ep_out = ep_in or self.ep_in, ep_out or self.ep_out

    def _get_report(self):
        """Current state via GET_REPORT (XID class request), so the game gets it before the first change."""
        buf = (ctypes.c_ubyte * RAW_MAX)()
        n = self.usb.lib.libusb_control_transfer(self.h, 0xA1, 0x01, 0x0100, 0, buf, IN_LEN, 200)
        return bytes(buf[:n]) if IN_LEN <= n <= RAW_MAX else b""

    def read(self):
        if self.initial:
            data, self.initial = self.initial, b""
            return 0, data
        return self.usb.transfer(self.h, self.ep_in, None, RAW_MAX, 100)

    def clear_halt(self):
        if self.h:
            self.usb.lib.libusb_clear_halt(self.h, self.ep_in)

    def write(self, rep):
        if self.h:
            rc, _ = self.usb.transfer(self.h, self.ep_out, rep, OUT_LEN, 500)
            return rc
        return 0

    def close(self):
        if self.h:
            self.usb.lib.libusb_release_interface(self.h, 0)
            self.usb.lib.libusb_close(self.h)
            self.h = None


class FakeController:
    """Synthetic controller for testing without hardware: walks through the buttons and the gears."""

    def __init__(self):
        self.h, self.t0, self.leds = True, time.monotonic(), b""

    def open(self):
        log("fake controller active")
        self.h = True
        return True

    def read(self):
        time.sleep(0.05)
        k = int((time.monotonic() - self.t0) * 2)
        r = bytearray(IN_LEN)
        r[1] = IN_LEN
        bit = k % 39
        r[2 + bit // 8] |= 1 << (bit % 8)
        r[9] = r[11] = 0x80
        r[24] = k % 13
        r[25] = 7 + k % 7
        return 0, bytes(r)

    def clear_halt(self):
        pass

    def write(self, rep):
        if rep != self.leds:
            self.leds = rep
            log("LED report " + rep.hex())
        return 0

    def close(self):
        self.h = None


class Bridge:
    """Protocol core: datagrams from Steelbound and reports from the controller (no sockets inside)."""

    def __init__(self, dev, send, err_name=str, monitor=False):
        self.dev, self.send, self.err_name, self.monitor = dev, send, err_name, monitor
        self.lock = threading.Lock()      # clients, last, seen
        self.dev_lock = threading.Lock()  # LED writes (main thread) against close (USB thread)
        self.clients = Clients()
        self.last = b""
        self.seen = None          # monotonic time of the last accepted hello
        self.errors_in_row = 0
        self.log_next = {}        # rate limit for repeated log lines
        self.stats = {"reports": 0, "timeouts": 0, "odd": 0, "errors": 0}

    def log_limited(self, key, msg, now, every=10.0):
        if now >= self.log_next.get(key, 0.0):
            self.log_next[key] = now + every
            log(msg)

    def to_clients(self, pkt, now):
        with self.lock:
            cl = self.clients.active(now)
        for c in cl:
            self.send(pkt, c)

    def on_datagram(self, pkt, addr, now):
        """One datagram from a local socket. Strict lengths; everything unexpected is dropped."""
        if not is_loopback(addr) or pkt[:4] != MAGIC or len(pkt) < HELLO_LEN:
            return
        typ = pkt[4:5]
        if typ == b"H" and len(pkt) == HELLO_LEN:
            with self.lock:
                res = self.clients.hello(addr, now)
                if res != "full":
                    self.seen = now
                last = self.last
            if res == "full":
                self.log_limited("full", "too many Steelbound connections (%d) - ignoring %s:%d"
                                 % (MAX_CLIENTS, addr[0], addr[1]), now)
                return
            if res == "new":
                log("Steelbound connected from %s:%d" % (addr[0], addr[1]))
            self.send(MAGIC + (b"I" + last if last else b"W" if self.dev.h else b"N"), addr)
        elif typ == b"O" and len(pkt) == LED_LEN:
            with self.lock:
                ok = self.clients.is_active(addr, now)
            if ok:  # LED reports only from a client that said hello (no stray local senders)
                with self.dev_lock:
                    rc = self.dev.write(pkt[5:])
                if rc and self.monitor:
                    self.log_limited("led", "LED write failed: %s" % self.err_name(rc), now)

    def on_read(self, rc, data, now):
        """Result of one controller read. Returns False if the controller was closed."""
        if rc == LIBUSB_ERROR_TIMEOUT:
            self.stats["timeouts"] += 1
            self.errors_in_row = 0
            return True
        if rc and rc not in GONE:
            self.stats["errors"] += 1
            self.errors_in_row += 1
            if self.errors_in_row >= ERR_REOPEN:
                log("controller keeps failing (%s) - reopening it" % self.err_name(rc))
                self.close_dev(now)
                return False
            self.log_limited("rd", "USB read error %s (still reading)" % self.err_name(rc), now)
            if rc == LIBUSB_ERROR_PIPE:
                self.dev.clear_halt()
            return True
        if rc:
            log("controller disconnected (%s)" % self.err_name(rc))
            self.close_dev(now)
            return False
        self.errors_in_row = 0
        if not IN_LEN <= len(data) <= RAW_MAX:
            self.stats["odd"] += 1
            if self.monitor:
                self.log_limited("short", "short packet ignored (len %d): %s" % (len(data), data.hex()), now, 2.0)
            return True
        with self.lock:
            changed = data != self.last
            self.last = data
        self.stats["reports"] += 1
        if changed:
            self.to_clients(MAGIC + b"I" + data, now)
            if self.monitor:
                log(describe(data))
        return True

    def close_dev(self, now):
        with self.dev_lock:
            self.dev.close()
        self.errors_in_row = 0
        with self.lock:
            self.last = b""
        self.to_clients(MAGIC + b"N", now)

    def summary(self, now):
        with self.lock:
            ncl = len(self.clients.active(now))
        s = self.stats
        msg = ("last 10 s: %d reports, %d idle polls, %d short packets, %d errors; %d Steelbound connection(s); "
               "controller %s" % (s["reports"], s["timeouts"], s["odd"], s["errors"], ncl,
                                  "open" if self.dev.h else "not open"))
        for k in s:
            s[k] = 0
        return msg


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--monitor", action="store_true", help="print every controller report")
    ap.add_argument("--idle-exit", action="store_true",
                    help="quit a minute after the Steelbound launcher and game have closed")
    ap.add_argument("--fake", action="store_true", help="synthetic controller (no hardware)")
    a = ap.parse_args(argv)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        sock.bind(("127.0.0.1", PORT))
    except OSError:
        if a.idle_exit:
            return 0  # already running (started by an earlier launch)
        sys.exit("port %d is in use - is sbc-bridge already running?" % PORT)

    usb = None if a.fake else Usb()
    dev = FakeController() if a.fake else Controller(usb)

    def send(pkt, addr):
        try:
            sock.sendto(pkt, addr)
        except OSError:
            pass

    br = Bridge(dev, send, usb.err if usb else str, a.monitor)
    stop = threading.Event()

    def usb_loop():
        warned = 0.0
        while not stop.is_set():
            if not dev.h:
                if dev.open():
                    warned = 0.0
                    continue
                if time.monotonic() - warned > 30:
                    warned = time.monotonic()
                    if usb and usb.present():
                        log("controller found but cannot be opened: no permission? "
                            "Install the udev rule (see README.md) and re-plug it.")
                    else:
                        log("waiting for the controller (0A7B:D000) ...")
                stop.wait(1)
                continue
            rc, data = dev.read()
            if not br.on_read(rc, data, time.monotonic()) or rc not in (0, LIBUSB_ERROR_TIMEOUT):
                stop.wait(0.05)  # no busy loop on errors

    t = threading.Thread(target=usb_loop, daemon=True)
    t.start()

    def on_term(*_):
        raise KeyboardInterrupt

    signal.signal(signal.SIGTERM, on_term)
    log("sbc-bridge listening on 127.0.0.1:%d" % PORT)
    sock.settimeout(1.0)
    started = time.monotonic()
    next_stats, alive, next_check = started + 10, started, 0.0
    try:
        while True:
            try:
                pkt, addr = sock.recvfrom(RECV_MAX)
            except socket.timeout:
                pkt, addr = b"", None
            except OSError:
                pkt, addr = b"", None  # e.g. ICMP error from a closed client socket
            now = time.monotonic()
            if pkt:
                br.on_datagram(pkt, addr, now)
            if a.monitor and now >= next_stats:
                next_stats = now + 10
                log(br.summary(now))
            if a.idle_exit and now >= next_check:
                # Stay while Steelbound runs, even when it does not talk to the bridge (launcher idle).
                next_check = now + IDLE_CHECK_S
                with br.lock:
                    seen = br.seen
                if (seen is not None and now - seen < IDLE_EXIT_S) or steelbound_running():
                    alive = now
                if idle_should_exit(now, started, alive):
                    log("Steelbound closed - exiting")
                    break
    except KeyboardInterrupt:
        pass
    stop.set()
    t.join(timeout=1)
    with br.dev_lock:
        dev.close()
    sock.close()
    return 0


if __name__ == "__main__":
    sys.exit(main())
