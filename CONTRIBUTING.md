# Contributing to Steelbound

Thank you for considering a contribution. Steelbound is free software under
the **GNU General Public License, version 3 or (at your option) any later version** (SPDX: `GPL-3.0-or-later`, see `LICENSE`).
Contributions are accepted under the same license ("inbound = outbound"):
no separate rights agreement, no copyright transfer. Nothing here is legal
advice.

## Reporting bugs and ideas

Bug reports and ideas are welcome from everyone. Use the in-game feedback
(**F11** with screenshot, **F9** with a 5-second clip, or **Esc → Feedback**)
or open an issue with one of the templates (*Bug report*, *Idea*). See
“Reporting bugs” and “Known issues” in the [README](README.md).

### Labels (suggested set for maintainers)

The issue templates set `bug` or `enhancement` plus `needs-triage`.
Maintainers then sort issues with these labels:

| Label | Use for |
|---|---|
| `bug` | Something does not work as expected |
| `enhancement` | Idea or feature request |
| `needs-triage` | New, not yet looked at |
| `needs-info` | Waiting for details from the reporter (steps, log, settings) |
| `confirmed` | Reproduced by a maintainer |
| `known-issue` | Listed under “Known issues” in the README |
| `duplicate` | Already reported elsewhere (link the original) |
| `crash` | Game or launcher closes or freezes |
| `graphics` | Rendering, textures, shaders, display modes |
| `performance` | Frame rate, stutter, load |
| `input` | Keyboard, mouse, gamepad, original controller |
| `audio` | Sound and music |
| `launcher` | Launcher pages, setup, settings |
| `saves` | Save games, import, save protection |
| `vr` | VR mode (experimental) |
| `docs` | Documentation |
| `wontfix` | Out of scope, for example other game versions for now |

## What I cannot accept

- **No game content:** no XBE or disc-image parts, textures, screenshots,
  audio, movies, saves or packs derived from the game. Test against your
  own copy, but never add game material to pull requests. In issues, the
  only exception is the screenshot or short clip from the in-game feedback
  package that shows the problem.
- **No incompatible code:** only code you wrote yourself, or code under a
  license that is compatible with the GPL version 3 (for example MIT, BSD,
  Apache-2.0, LGPL/GPL version 3). No code, tables or text copied from
  projects licensed GPL-2.0-only, or from any source whose license is
  unclear. Re-derive facts independently and say which independent source
  you used.
- **No secrets:** no credentials, tokens, webhook URLs, machine paths or
  personal data.

Pull requests that contain any of the above will be closed without review.

## Developer Certificate of Origin

Every commit in a pull request needs a sign-off line. With it you confirm
the [Developer Certificate of Origin 1.1](https://developercertificate.org/):
the contribution is your own work (or you have the right to submit it), and
you license it under the project's license.

```
Signed-off-by: Your Name <you@example.com>
```

(`git commit -s` adds it. Replace the name and address with your own; the
address above is only a format example, not a real contact.)

Pull requests without a sign-off cannot be merged. Every pull request from
someone outside the team is reviewed by a maintainer before it is merged.

## Practical notes

- One topic per pull request; describe the cause, the change and how you
  tested it.
- New behaviour needs a configuration switch with the old path kept
  available, and must not regress the 120 FPS budget.
- User-visible text goes through language keys (English default); log lines
  stay untranslated English.
- Online features stay opt-in: contributions must not add downloads,
  self-updates, telemetry or new network use.
