# Code signing policy

Official Steelbound releases are signed with an **Open Source Code Signing certificate from
[Certum](https://www.certum.eu)** (Asseco Data Systems). The certificate is issued to the
maintainer of Steelbound as an individual open-source developer; its subject starts with
**"Open Source Developer"**. The signing key is kept in Certum's cloud signing service
(SimplySign) and is never stored on a computer.

## What is signed

The Windows program files in every official Steelbound release are signed:

| File | What it is |
|---|---|
| `sb_launcher.exe` | launcher (setup, settings, controller setup, optional steelnet account, game start) |
| `sb_ldr.exe` | client loader |
| `sb_emu.dll` | client core |

Every signature carries a time stamp, so a signed file stays valid after the certificate expires.
Each signed file also carries the product name **Steelbound** and the release version in its file
properties.

Official releases are the ZIP files attached to the
[releases of Greevee-Lab/Steelbound](https://github.com/Greevee-Lab/Steelbound/releases) and linked
from [steelbound.dev](https://steelbound.dev/download.html). Files from anywhere else are not
official, even if they carry the same names. You can check a file in Windows: right-click →
*Properties* → *Digital Signatures*.

## How releases are built

- Every release is built from the public source code in this repository, from the commit the
  release tag (`v<version>`) points to.
- The release build is checked before it is signed: automated self-tests, a scan for files and
  data that must not be shipped, and a first-start check of the packaged program.
- Only these release builds are signed, one release at a time, by the maintainer. Signing needs a
  one-time code from the maintainer's phone each time.
- The release page lists the SHA-256 checksums of all signed files and of the ZIP.
- The package contains no third-party binaries. Third-party source code that is compiled in is listed
  in [THIRD_PARTY.md](THIRD_PARTY.md); its license is compatible with the project license
  (GPL-3.0-or-later).

## Team and roles

Steelbound is maintained by one person, who holds all roles:

| Role | Who |
|---|---|
| Committers and reviewers | [Members of Greevee-Lab](https://github.com/orgs/Greevee-Lab/people) |
| Signing | the maintainer (certificate holder) |

- Pull requests from anyone outside this list are reviewed by a committer before they are merged.
- Multi-factor authentication is required for every account with write access to this repository
  and for the code signing service.

## Privacy

The program works offline. It only connects to other systems for features you turn on yourself:

- **First start:** the launcher asks how it may use the network (online services, version check
  only, or offline). You can change this at any time in the launcher settings.
- **Version check:** one request to the GitHub API for the latest release number. Nothing is
  downloaded or installed.
- **Online play and the optional steelnet account:** connections to the steelnet servers
  (lobbies, relay, Line of Contact campaign) and to the other players in your game.
- **Anonymous network statistics:** only if you agree in the launcher; you can withdraw at any time.
- **Feedback packages and crash reports** are created on your PC and only leave it if you send them
  yourself.

What is processed and stored, and for how long: [privacy policy](https://steelbound.dev/privacy.html)
(section 8).

## Reporting a problem

If you think a signed file was not built from this repository, or you have found a security
problem, please open an issue at <https://github.com/Greevee-Lab/Steelbound/issues> or use the
contact details in the [imprint](https://steelbound.dev/imprint.html).
