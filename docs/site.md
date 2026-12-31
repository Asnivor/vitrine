<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The documentation site

**Status:** built 2026-12-27. For users, not developers: what each machine is, what it takes, which
keys and firmware, and how to use Vitrine.

## What makes it

| Part | Where from |
|---|---|
| Machines, models, chips, sockets, file types, what is typed, keys, settings, firmware | `site/catalogue.json`, which `vitrine-cli catalogue` writes from the cores |
| Help for one machine | `site/machines/<core id>.md`, by hand |
| The guide | `site/pages/*.md`, by hand |
| Photographs and their credits | `ui/models/` and its README |
| Screens | `site/shots/<core>/<model>.png`, by `tools/site/shots.py`; committed. What a machine shows by itself after it is switched on. An LCD game whose screen is empty then has none |
| Downloads | the releases on GitHub, by `tools/release/release.py --published` |
| A machine's issues | GitHub, when the page is opened |
| Look | `site/static/` |

`tools/site/build.py` puts them together with nothing but Python (with Pillow, the photographs become WebP). There is no
framework, and the fonts are ours. Links are relative, so it can be read from a folder.

**A machine's issues** are the one thing that a page asks another site for (the user, 2026-12-30). `site/static/site.js` gets those
with the label `core: <id>` from GitHub as they are at that moment, open ones first shown, ten to a view. That needs the repository to
be public. Without an answer, or without JavaScript, the page still links to them on GitHub. GitHub allows a visitor 60 such
requests an hour; a page takes one. How "fixed" is told from "fixed in the next release" is in [issues.md](issues.md). To see
the lists before that, build with `--issues <file>`: the issues as GitHub's API gives them, in one JSON list.

```
python tools/site/build.py --out build/site     # then open build/site/index.html
```

## Keeping it up to date

- **A core changed** (a model, a file type, a setting, firmware):
  `vitrine-cli catalogue site/catalogue.json` and `python tools/site/build.py --machines` (which writes `docs/machines.md`).
  The `[catalogue]` test compares both with the cores. The sockets need the machine started, so a machine whose firmware
  isn't on your computer keeps the sockets the file has, and the test leaves those out.
- **A new core:** also `python tools/site/shots.py <vitrine-cli> --firmware-dir <folder> --core <id>`, and a help text where a user
  needs one.
- **The screens** need firmware, so they are taken here and committed, not made by a workflow. They show the machine just
  switched on, with nothing in it. A console that shows nothing then (Loopy, Super A'Can) has a title screen, put there by hand.
- **Firmware** is listed by name, size and checksum. The site never has a ROM, or a link to one.

## Publishing

`.github/workflows/site.yml` builds it, and with **publish** ticked puts it on GitHub Pages, from `main` only. It is run by hand, and
fails until Pages is switched on in the repository's settings, with "GitHub Actions" as the source.

A Pages site is **public even when its repository is private**, so switching it on is the owner's decision. While the
repository is private, its releases can't be downloaded by anyone else either, and the download page's links would lead
nowhere.

**The address** is `vitrine-emulator.net`; `www.vitrine-emulator.net` redirects to it (the user, 2026-12-30). It is set as the custom
domain in the repository's Pages settings, so no `CNAME` file is needed. The domain is verified in the owner's GitHub account
before any DNS record points at GitHub, or somebody else could claim it for a site of theirs.

**Links to it** posted in a chat or on a social network show `site/static/share.png`, the logomark of `branding/` on a card of
1200 by 630, with the page's title and description (Open Graph tags, on every page). For search engines each page names its own
address (`canonical`), the start page says what the program is (schema.org), and there are a `sitemap.xml`, a `robots.txt` and a
`404.html`. `build.py` makes them all; the address is its `ADDRESS`.

One repository is enough: the site's source is in `site/`, beside the cores that it describes, and the test can then compare
them.
