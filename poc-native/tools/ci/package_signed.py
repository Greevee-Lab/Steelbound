#!/usr/bin/env python3
"""package_signed.py - turn the signed files that come back from the code signing service into the
release package, and prove that signing changed nothing but the signatures.

Used by the "sign" job of .github/workflows/build.yml; runnable locally for tests:

  python poc-native/tools/ci/package_signed.py --unsigned <dir> --signed <dir> --out <dir>
         --name Steelbound-<version>-win32 [--expect-signer "SignPath Foundation"] [--allow-untrusted]

  --unsigned  package folder as built by build_release.py (stage/<name>/, artifact "<name>-unsigned")
  --signed    the same folder after signing (output of the SignPath GitHub action)
  --out       work folder: stage/<name>/ (signed package), <name>.zip, SHA256SUMS.txt, SIGNING.txt

Checks (any failure = exit 1, nothing is packaged):
  1. both folders hold the same file names;
  2. every file except the four binaries (and VERSION.txt, whose file list is rewritten) is unchanged;
  3. every binary carries an Authenticode signature, and removing it gives back the unsigned file
     byte for byte (only the PE checksum and the certificate table entry may differ, the signature
     is appended at the end, padding is zero);
  4. Windows reports the signature as valid (Get-AuthenticodeSignature) and the signer certificate
     subject CN equals --expect-signer; --allow-untrusted accepts test certificates (local tests only);
  5. package allow list and PE hardening, as in build_release.py.
The ZIP is deterministic like the unsigned one (timestamps = commit date).
"""
import argparse
import json
import re
import os
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import build_release as br  # noqa: E402



def pe_layout(b):
    """-> (offset of CheckSum, offset of the certificate table directory entry) for PE32/PE32+."""
    if len(b) < 0x40 or b[:2] != b"MZ":
        raise ValueError("no MZ header")
    pe = struct.unpack_from("<I", b, 0x3C)[0]
    if b[pe:pe + 4] != b"PE\0\0":
        raise ValueError("no PE header")
    opt = pe + 24
    magic = struct.unpack_from("<H", b, opt)[0]
    if magic == 0x10B:
        dd = opt + 96
    elif magic == 0x20B:
        dd = opt + 112
    else:
        raise ValueError("unknown optional header 0x%x" % magic)
    return opt + 64, dd + 4 * 8


def strip_check(unsigned, signed):
    """'' if signed == unsigned + appended Authenticode signature, else the reason."""
    try:
        cu, du = pe_layout(unsigned)
        cs, ds = pe_layout(signed)
    except (ValueError, struct.error) as e:
        return "not a PE file (%s)" % e
    if (cu, du) != (cs, ds):
        return "PE header layout differs"
    if struct.unpack_from("<II", unsigned, du) != (0, 0):
        return "unsigned file already has a certificate table"
    off, size = struct.unpack_from("<II", signed, ds)
    if not off or not size:
        return "no signature (certificate table empty)"
    n = len(unsigned)
    if off < n or off - n > 7 or off + size != len(signed):
        return "signature is not appended at the end (offset %d, size %d, unsigned %d, signed %d)" % (
            off, size, n, len(signed))
    if any(signed[n:off]):
        return "non-zero padding before the signature"
    a, b = bytearray(unsigned), bytearray(signed[:n])
    for x in (a, b):
        x[cu:cu + 4] = b"\0\0\0\0"
        x[du:du + 8] = b"\0" * 8
    if a != b:
        first = next(i for i in range(n) if a[i] != b[i])
        return "content differs from the unsigned file (first difference at offset 0x%x)" % first
    return ""


def authenticode(paths):
    """Get-AuthenticodeSignature for several files -> {name: (status, subject)}."""
    ps = ("$ErrorActionPreference='Stop'; $r=@{}; foreach($p in ($env:SB_SIG_PATHS -split '\\|')){ "
          "$s=Get-AuthenticodeSignature -LiteralPath $p; "
          "$r[[IO.Path]::GetFileName($p)]=@([string]$s.Status, [string]$s.SignerCertificate.Subject) }; "
          "$r | ConvertTo-Json -Compress")
    env = dict(os.environ, SB_SIG_PATHS="|".join(os.path.abspath(p) for p in paths))
    out = subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", ps],
                         capture_output=True, text=True, env=env)
    if out.returncode != 0:
        raise RuntimeError("Get-AuthenticodeSignature failed: %s" % out.stderr.strip()[:300])
    return {k: tuple(v) for k, v in json.loads(out.stdout or "{}").items()}


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--unsigned", required=True)
    ap.add_argument("--signed", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--name", required=True)
    ap.add_argument("--expect-signer", default="SignPath Foundation")
    ap.add_argument("--allow-untrusted", action="store_true", help="accept untrusted test certificates")
    ap.add_argument("--request-url", default="", help="signing request URL, recorded in SIGNING.txt")
    a = ap.parse_args(argv)
    errs = []
    PE_FILES = br.pe_files(a.unsigned)  # W547: sb_account.exe only if the build has it
    fu, fs = br.list_files(a.unsigned), br.list_files(a.signed)
    if fu != fs:
        errs.append("file lists differ: only unsigned %s, only signed %s" % (
            sorted(set(fu) - set(fs)), sorted(set(fs) - set(fu))))
    for rel in sorted(set(fu) & set(fs)):
        if rel in PE_FILES or rel == "VERSION.txt":
            continue
        if br.sha256(os.path.join(a.unsigned, rel)) != br.sha256(os.path.join(a.signed, rel)):
            errs.append("changed by signing although it is no binary: " + rel)
    for n in PE_FILES:
        pu, ps_ = os.path.join(a.unsigned, n), os.path.join(a.signed, n)
        if not (os.path.isfile(pu) and os.path.isfile(ps_)):
            errs.append("missing binary: " + n)
            continue
        with open(pu, "rb") as f:
            u = f.read()
        with open(ps_, "rb") as f:
            s = f.read()
        why = strip_check(u, s)
        if why:
            errs.append("%s: %s" % (n, why))
        else:
            br.log("%s: only the signature was added (%d -> %d bytes)" % (n, len(u), len(s)))
    if not errs:
        try:
            sig = authenticode([os.path.join(a.signed, n) for n in PE_FILES])
        except (RuntimeError, ValueError) as e:
            sig, errs = {}, errs + [str(e)]
        for n in PE_FILES:
            st, subj = sig.get(n, ("missing", ""))
            ok_status = st == "Valid" or (a.allow_untrusted and st in ("UnknownError", "NotTrusted"))
            br.log("%s: signature %s, signer %s" % (n, st, subj or "-"))
            if not ok_status:
                errs.append("%s: signature status %s" % (n, st))
            cn = re.search(r"(?:^|,\s*)CN=(\"[^\"]*\"|[^,]*)", subj or "")
            cn = cn.group(1).strip().strip('"') if cn else ""
            if a.expect_signer and cn != a.expect_signer:
                errs.append("%s: signer CN %r is not %r" % (n, cn, a.expect_signer))
    if errs:
        for e in errs:
            br.log("SIGNED PACKAGE ERROR " + e)
        return 1
    out = os.path.abspath(a.out)
    stage = os.path.join(out, "stage", a.name)
    if os.path.isdir(stage):
        shutil.rmtree(stage)
    shutil.copytree(a.signed, stage)
    br.refresh_version_txt(stage)
    errs = br.verify_stage(stage) + br.harden_errors(stage)
    for e in errs:
        br.log("PACKAGE ERROR " + e)
    if errs:
        return 1
    _c, _d, epoch = br.commit_info()
    zpath = br.make_zip(stage, os.path.join(out, a.name + ".zip"), epoch)
    rows = ["%s  %s/%s" % (br.sha256(os.path.join(stage, rel)), a.name, rel) for rel in br.list_files(stage)]
    rows.append("%s  %s" % (br.sha256(zpath), os.path.basename(zpath)))
    with open(os.path.join(out, "SHA256SUMS.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(rows) + "\n")
    with open(os.path.join(out, "SIGNING.txt"), "w", encoding="utf-8", newline="\n") as f:
        f.write("Signed package %s\n" % a.name)
        f.write("signing request: %s\n" % (a.request_url or "-"))
        f.write("signer: %s\n" % a.expect_signer)
        for n in PE_FILES:
            f.write("%s  unsigned %s  signed %s\n" % (n, br.sha256(os.path.join(a.unsigned, n)),
                                                      br.sha256(os.path.join(stage, n))))
    br.log("signed ZIP %s: %d bytes" % (os.path.basename(zpath), os.path.getsize(zpath)))
    for r in rows:
        if r.endswith((".exe", ".dll", ".zip")):
            br.log("  " + r)
    return 0


if __name__ == "__main__":
    sys.exit(main())
