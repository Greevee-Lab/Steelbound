#!/usr/bin/env python3
"""Self-test of sbc-bridge.py without a controller (Linux/WSL or Windows, Python 3.8+).

  python3 -I sbc_bridge_test.py            unit tests + end-to-end over 127.0.0.1 (bridge --fake)
  python3 -I sbc_bridge_test.py --no-e2e   unit tests only

Part 1 (in-process): protocol core with a scripted controller and a fake libusb - strict packet
lengths, loopback only, bounded client list (hello flood), LED reports only from registered
clients, two clients at once (launcher + game), USB error handling (timeout, PIPE -> clear_halt,
short packets, NO_DEVICE/IO = unplugged, permanent errors -> reopen), endpoint parsing,
/proc scan for --idle-exit (fake /proc tree: unreadable, vanished, foreign entries) and the
--idle-exit decision.
Part 2 (subprocess): the real script with --fake on a free port; a "launcher" and a "game"
socket both get every report, an unregistered sender cannot set LEDs, a registered one can,
a flood of 40 hello sockets does not push out the two clients.
Exit 0 = all PASS. ASCII output only. Never touches USB hardware.
"""
import ctypes
import importlib.util
import os
import socket
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
BRIDGE = os.path.join(HERE, "sbc-bridge.py")

PASS = FAIL = 0


def check(ok, what):
    global PASS, FAIL
    if ok:
        PASS += 1
    else:
        FAIL += 1
        print("FAIL", what)


def load_bridge():
    spec = importlib.util.spec_from_file_location("sbc_bridge", BRIDGE)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    m.log = lambda msg: LOGS.append(msg)  # quiet, but inspectable
    return m


LOGS = []


def report(k=0):
    r = bytearray(26)
    r[1] = 26
    r[2] = k & 0xFF
    r[9] = r[11] = 0x80
    r[25] = 8
    return bytes(r)


class ScriptDev:
    """Controller stand-in for the protocol core."""

    def __init__(self):
        self.h, self.writes, self.halts, self.closed = True, [], 0, 0

    def write(self, rep):
        self.writes.append(rep)
        return 0

    def clear_halt(self):
        self.halts += 1

    def close(self):
        self.closed += 1
        self.h = None


def mk_bridge(m, monitor=False):
    sent = []
    dev = ScriptDev()
    br = m.Bridge(dev, lambda p, a: sent.append((p, a)), lambda rc: "E%d" % rc, monitor)
    return br, dev, sent


def test_packets(m):
    br, dev, sent = mk_bridge(m)
    L, G = ("127.0.0.1", 40001), ("127.0.0.1", 40002)
    br.on_datagram(b"SBC1H", L, 1.0)
    check(sent == [(b"SBC1W", L)], "hello before first report -> 'W' (controller open)")
    dev.h = None
    br.on_datagram(b"SBC1H", L, 1.1)
    check(sent[-1] == (b"SBC1N", L), "hello without controller -> 'N'")
    dev.h = True
    n = len(sent)
    for bad in (b"SBC1H\0", b"SBC1", b"SBC2H", b"sbc1H", b"SBC1X", b"SBC1I" + report(), b"",
                b"SBC1O" + bytes(21), b"SBC1O" + bytes(23), b"SBC1H" + bytes(59)):
        br.on_datagram(bad, G, 1.2)
    check(len(sent) == n and not dev.writes, "wrong lengths / magic / types: no answer, no LED write")
    check(not br.clients.is_active(G, 1.2), "invalid hello does not register a client")
    br.on_datagram(b"SBC1H", ("10.0.0.5", 40003), 1.3)
    br.on_datagram(b"SBC1H", ("::1", 40003, 0, 0), 1.3)
    br.on_datagram(b"SBC1H", None, 1.3)
    check(len(sent) == n, "non-loopback / odd source addresses ignored")
    # LED only from a registered, recent client; exact 27 bytes
    led = bytes(range(22))
    br.on_datagram(b"SBC1O" + led, G, 1.4)
    check(not dev.writes, "LED from a client without hello refused")
    br.on_datagram(b"SBC1O" + led, L, 1.4)
    check(dev.writes == [led], "LED from registered client passed unchanged (22 bytes)")
    br.on_datagram(b"SBC1O" + led, L, 1.1 + m.CLIENT_TTL + 0.01)
    check(len(dev.writes) == 1, "LED from a client whose hello expired refused")


def test_two_clients(m):
    br, dev, sent = mk_bridge(m)
    L, G = ("127.0.0.1", 40011), ("127.0.0.1", 40012)
    br.on_datagram(b"SBC1H", L, 10.0)
    br.on_datagram(b"SBC1H", G, 10.1)
    del sent[:]
    check(br.on_read(0, report(1), 10.2), "report accepted")
    got = sorted(a for p, a in sent if p == b"SBC1I" + report(1))
    check(got == sorted([L, G]), "launcher and game both get the report")
    del sent[:]
    br.on_read(0, report(1), 10.3)
    check(not sent, "unchanged report not resent")
    br.on_datagram(b"SBC1H", G, 10.4)
    check(sent[-1] == (b"SBC1I" + report(1), G), "hello answered with the current report")
    # launcher stops saying hello (closed): only the game keeps getting reports
    for k in range(5):
        br.on_datagram(b"SBC1H", G, 11.0 + k)
    del sent[:]
    br.on_read(0, report(2), 15.0)
    check([a for p, a in sent] == [G], "closed launcher drops out after the TTL, game stays")


def test_flood(m):
    br, dev, sent = mk_bridge(m)
    L, G = ("127.0.0.1", 40021), ("127.0.0.1", 40022)
    br.on_datagram(b"SBC1H", L, 20.0)
    br.on_datagram(b"SBC1H", G, 20.0)
    for p in range(1000):
        br.on_datagram(b"SBC1H", ("127.0.0.1", 50000 + p), 20.1)
    check(len(br.clients.seen) <= m.MAX_CLIENTS, "hello flood: client list bounded (%d <= %d)"
          % (len(br.clients.seen), m.MAX_CLIENTS))
    check(br.clients.is_active(L, 20.2) and br.clients.is_active(G, 20.2), "flood does not push out known clients")
    flood_led = ("127.0.0.1", 50999)
    br.on_datagram(b"SBC1O" + bytes(22), flood_led, 20.2)
    check(not dev.writes, "refused flood socket cannot set LEDs")
    # after the TTL the slots are free again
    br.on_datagram(b"SBC1H", ("127.0.0.1", 41000), 20.1 + m.CLIENT_TTL + 0.1)
    check(br.clients.is_active(("127.0.0.1", 41000), 23.3), "slots free again after the TTL")
    check(any("too many" in x for x in LOGS), "refusal logged")
    n = sum(1 for x in LOGS if "too many" in x)
    check(n <= 2, "refusal log rate-limited (%d lines for 1000 hellos)" % n)


def test_usb_errors(m):
    br, dev, sent = mk_bridge(m, monitor=True)
    G = ("127.0.0.1", 40031)
    br.on_datagram(b"SBC1H", G, 30.0)
    del sent[:]
    check(br.on_read(m.LIBUSB_ERROR_TIMEOUT, b"", 30.1) and not sent, "timeout: nothing sent, still open")
    check(br.on_read(m.LIBUSB_ERROR_PIPE, b"", 30.2) and dev.halts == 1 and dev.h, "PIPE: clear_halt, still open")
    check(br.on_read(-8, b"", 30.3) and dev.h, "OVERFLOW: logged, still open")
    check(br.on_read(0, report()[:10], 30.4) and dev.h and not sent, "short packet ignored")
    check(br.on_read(0, report() + bytes(7), 30.5) and not sent, "overlong packet (> 32) ignored")
    check(br.on_read(0, report(3), 30.6) and sent[-1][0] == b"SBC1I" + report(3), "valid report after glitches")
    LOGS.clear()
    for k in range(m.ERR_REOPEN - 1):
        check(br.on_read(-99, b"", 31.0 + k * 0.05), "error %d below limit keeps reading" % k) if k == 0 else \
            br.on_read(-99, b"", 31.0 + k * 0.05)
    check(dev.h is True, "errors below the limit: still open")
    check(sum(1 for x in LOGS if "read error" in x) <= 1, "read errors rate-limited in the log")
    br.on_datagram(b"SBC1H", G, 33.9)
    check(not br.on_read(-99, b"", 34.0) and dev.closed == 1, "permanent errors: controller closed for reopen")
    check(sent[-1] == (b"SBC1N", G), "clients told 'N' on close")
    dev.h = True
    br.on_read(0, report(4), 35.0)
    check(not br.on_read(m.LIBUSB_ERROR_NO_DEVICE, b"", 35.1) and dev.closed == 2, "NO_DEVICE = unplugged")
    dev.h = True
    check(not br.on_read(m.LIBUSB_ERROR_IO, b"", 35.2) and dev.closed == 3, "IO = unplugged")
    check(br.last == b"", "last report forgotten after unplug")
    br.on_datagram(b"SBC1H", G, 35.3)
    check(sent[-1] == (b"SBC1N", G), "hello after unplug -> 'N'")
    check("aim 128,128" in m.describe(report(1)) and "MainWeapon" in m.describe(report(1)), "--monitor text")
    check(m.describe(b"\x01" * 26).startswith("UNEXPECTED"), "--monitor flags foreign reports")
    check([m.gear_name(v) for v in (7, 8, 9, 13, 254, 255, 0)] == ["R", "N", "1", "5", "R", "N", "-"],
          "gear names like sbc_usb_gear_effective")


class FakeLib:
    """Fake libusb-1.0 for Controller (only the calls it makes)."""

    def __init__(self, cfg, report_bytes):
        self.cfg, self.rep, self.calls = cfg, report_bytes, []

    def libusb_open_device_with_vid_pid(self, ctx, vid, pid):
        self.calls.append(("open", vid, pid))
        return 1234

    def libusb_set_auto_detach_kernel_driver(self, h, on):
        self.calls.append(("detach", on))
        return 0

    def libusb_claim_interface(self, h, i):
        self.calls.append(("claim", i))
        return 0

    def libusb_control_transfer(self, h, rt, req, val, idx, buf, ln, to):
        src = self.cfg if (rt, req) == (0x80, 6) else self.rep if (rt, req) == (0xA1, 1) else b""
        n = min(len(src), ln)
        for i in range(n):
            buf[i] = src[i]
        return n

    def libusb_clear_halt(self, h, ep):
        self.calls.append(("halt", ep))
        return 0

    def libusb_release_interface(self, h, i):
        self.calls.append(("release", i))
        return 0

    def libusb_close(self, h):
        self.calls.append(("close",))


class FakeUsb:
    def __init__(self, lib):
        self.lib, self.ctx, self.reads = lib, None, []

    def err(self, rc):
        return "E%d" % rc

    def transfer(self, h, ep, data, length, timeout_ms):
        return self.reads.pop(0) if self.reads else (-7, b"")


def test_fake_libusb(m):
    # config: config(9) iface0(9) ep 0x84 IN mps32 interrupt, ep 0x02 OUT mps32 interrupt
    cfg = bytes([9, 2, 32, 0, 1, 1, 0, 0x80, 50,
                 9, 4, 0, 0, 2, 0x58, 0x42, 0, 0,
                 7, 5, 0x84, 3, 32, 0, 4,
                 7, 5, 0x02, 3, 32, 0, 4])
    lib = FakeLib(cfg, report(7))
    usb = FakeUsb(lib)
    c = m.Controller(usb)
    check(c.open() and c.h == 1234, "fake libusb: controller opened")
    check(("detach", 1) in lib.calls and ("claim", 0) in lib.calls, "xpad detached automatically, interface 0 claimed")
    check((c.ep_in, c.ep_out) == (0x84, 0x02), "endpoints from the configuration descriptor")
    check(c.read() == (0, report(7)), "GET_REPORT state delivered first")
    usb.reads = [(0, report(8))]
    check(c.read() == (0, report(8)), "then interrupt reads")
    c.clear_halt()
    check(("halt", 0x84) in lib.calls, "clear_halt on the IN endpoint")
    c.close()
    check(("release", 0) in lib.calls and ("close",) in lib.calls and c.h is None, "close releases + closes")
    # truncated / hostile descriptor: defaults kept, no exception
    for bad in (bytes([9, 2, 32]), bytes([9, 4, 0, 0, 2, 0, 0, 0, 0, 7, 5, 0x81, 3, 255]), bytes([2, 2] * 300),
                bytes([0] * 20)):
        c2 = m.Controller(FakeUsb(FakeLib(bad, b"")))
        try:
            c2.open()
            ok = (c2.ep_in, c2.ep_out) in ((0x82, 0x01), (0x81, 0x01))
        except Exception as e:  # noqa: BLE001 - any exception is a failure here
            ok = False
            print("  exception:", e)
        check(ok, "odd configuration descriptor handled (%d bytes)" % len(bad))
    c3 = m.Controller(FakeUsb(FakeLib(cfg, report(1)[:10])))
    c3.open()
    check(c3.initial == b"", "short GET_REPORT answer ignored")


def test_proc_scan(m):
    with tempfile.TemporaryDirectory() as d:
        def mk(pid, cmd, comm=None):
            os.makedirs(os.path.join(d, pid))
            with open(os.path.join(d, pid, "cmdline"), "wb") as f:
                f.write(cmd)
            if comm is not None:
                with open(os.path.join(d, pid, "comm"), "wb") as f:
                    f.write(comm)
        mk("1", b"/sbin/init\0")
        mk("22", b"python3\0sbc-bridge.py\0--idle-exit\0")
        mk("self", b"C:\\Steelbound\\Steelbound.exe\0")       # not a pid
        mk("33", b"")                                          # kernel thread
        os.makedirs(os.path.join(d, "44"))                      # vanished (no cmdline)
        check(not m.steelbound_running(d), "no Steelbound process found")
        mk("55", b"C:\\Games\\Steelbound\\Steelbound.exe\0--x\0")
        check(m.steelbound_running(d), "launcher (Wine cmdline C:\\...\\Steelbound.exe) found")
        os.remove(os.path.join(d, "55", "cmdline"))
        os.rmdir(os.path.join(d, "55"))
        mk("66", b"wine-preloader\0", b"sb_ldr.exe\n")
        check(m.steelbound_running(d), "game found by comm (sb_ldr.exe)")
        check(not m.steelbound_running(os.path.join(d, "missing")), "missing /proc: False, no exception")
    with tempfile.TemporaryDirectory() as d:
        os.makedirs(os.path.join(d, "77"))
        with open(os.path.join(d, "77", "cmdline"), "wb") as f:
            f.write(b"Z:/x/sb_launcher.exe\0" + b"A" * 100000)
        check(m.steelbound_running(d), "old launcher name, long cmdline read bounded")
    check(m.idle_should_exit(1000.0, 0.0, 900.0), "idle: exit after 60 s without Steelbound")
    check(not m.idle_should_exit(1000.0, 0.0, 950.0), "idle: stays while Steelbound was alive < 60 s ago")
    check(not m.idle_should_exit(200.0, 0.0, 0.0), "idle: never before 300 s after start")
    if sys.platform.startswith("linux"):
        check(isinstance(m.steelbound_running(), bool), "real /proc scan runs")
        # a real process that looks like Wine's launcher (argv0 = Windows path)
        sl = subprocess.Popen(["C:\\Games\\Steelbound\\Steelbound.exe", "5"], executable="/bin/sleep")
        try:
            time.sleep(0.2)
            check(m.steelbound_running(), "real /proc: process with Wine-style argv0 found")
        finally:
            sl.kill()
            sl.wait()


# ---------------------------------------------------------------------------- end-to-end

def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def recv_all(s, dur):
    out, end = [], time.monotonic() + dur
    while time.monotonic() < end:
        s.settimeout(max(0.01, end - time.monotonic()))
        try:
            out.append(s.recv(64))
        except (socket.timeout, OSError):
            pass
    return out


def e2e():
    port = free_port()
    env = dict(os.environ, STEELBOUND_SBC_BRIDGE_PORT=str(port), PYTHONIOENCODING="ascii")
    p = subprocess.Popen([sys.executable, "-I", "-u", BRIDGE, "--fake"], env=env,
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = []
    reader = threading.Thread(target=lambda: out.extend(p.stdout), daemon=True)
    reader.start()
    try:
        time.sleep(1.0)
        dst = ("127.0.0.1", port)
        launcher = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        game = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        stray = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        for s in (launcher, game, stray):
            s.bind(("127.0.0.1", 0))
        for s in (launcher, game):
            s.sendto(b"SBC1H", dst)
        flood = []
        for _ in range(40):
            f = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            f.bind(("127.0.0.1", 0))
            f.sendto(b"SBC1H", dst)
            flood.append(f)
        stray.sendto(b"SBC1O" + bytes([0x11] * 22), dst)    # no hello: must be ignored
        res = {}

        def rx(name, s):
            res[name] = recv_all(s, 2.5)

        def keepalive():
            for _ in range(5):
                time.sleep(0.5)
                launcher.sendto(b"SBC1H", dst)
                game.sendto(b"SBC1H", dst)
        th = [threading.Thread(target=rx, args=("L", launcher)), threading.Thread(target=rx, args=("G", game)),
              threading.Thread(target=keepalive)]
        for t in th:
            t.start()
        for t in th:
            t.join()
        rl = [x for x in res["L"] if x[:5] == b"SBC1I"]
        rg = [x for x in res["G"] if x[:5] == b"SBC1I"]
        check(len(rl) >= 3 and len(rg) >= 3, "e2e: launcher and game both receive reports (%d / %d)"
              % (len(rl), len(rg)))
        check(set(rl[-3:]) & set(rg), "e2e: same reports on both sockets")
        check(all(len(x) == 5 + 26 for x in rl + rg), "e2e: every 'I' carries exactly 26 bytes")
        game.sendto(b"SBC1O" + bytes([0x22] * 22), dst)
        game.sendto(b"SBC1O" + bytes([0x33] * 21), dst)      # wrong length: ignored
        time.sleep(0.5)
        for f in flood:
            f.close()
        for s in (launcher, game, stray):
            s.close()
    finally:
        p.terminate()
        try:
            p.wait(5)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait(5)
        reader.join(2)
    text = b"".join(out).decode("ascii", "replace")
    check("LED report " + "22" * 22 in text, "e2e: LED report from the registered game applied")
    check("11" * 22 not in text, "e2e: LED report from an unregistered socket ignored")
    check("33" * 21 not in text, "e2e: LED report with wrong length ignored")
    check(text.count("Steelbound connected") <= 8, "e2e: at most MAX_CLIENTS connections accepted")
    check("too many Steelbound connections" in text, "e2e: flood refused")
    check("Traceback" not in text, "e2e: no exception in the bridge")
    if FAIL:
        print(text[-2000:])


def main():
    m = load_bridge()
    for t in (test_packets, test_two_clients, test_flood, test_usb_errors, test_fake_libusb, test_proc_scan):
        before = FAIL
        t(m)
        print("%s %s" % ("PASS-BLOCK" if FAIL == before else "FAIL-BLOCK", t.__name__))
    if "--no-e2e" not in sys.argv:
        before = FAIL
        e2e()
        print("%s e2e" % ("PASS-BLOCK" if FAIL == before else "FAIL-BLOCK"))
    print("sbc_bridge_test: %d PASS, %d FAIL" % (PASS, FAIL))
    return 1 if FAIL else 0


if __name__ == "__main__":
    sys.exit(main())
