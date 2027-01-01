# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Makes Vitrine's documentation site, and docs/machines.md, from what the cores say about themselves (docs/site.md).

    vitrine-cli catalogue site/catalogue.json       # what the cores say, first
    python tools/site/build.py [--out build/site] [--downloads <releases.json>] [--issues <issues.json>]
    python tools/site/build.py --machines           # docs/machines.md only

The pages come from site/catalogue.json, the text for users in site/pages and site/machines, the screens in site/shots
(tools/site/shots.py) and the photographs in ui/models. Links are relative, so the site works from any folder.
Only Python itself is needed; with Pillow the photographs are made smaller.
"""
import argparse
import html
import json
import pathlib
import re
import shutil
import struct
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
SITE = ROOT / "site"
REPOSITORY = "https://github.com/Asnivor/vitrine"
ADDRESS = "https://vitrine-emulator.net/"
ISSUES = "https://api.github.com/repos/Asnivor/vitrine/issues"  # what site.js asks for a machine's issues
BRANCH = "develop"  # whose documents the pages link to; the published site takes main's (--branch)
# Whose the files in firmware/ are, by folder: the maker's own, or a free one that stands in for it. The sources and the
# licences are in each folder's README.
ORIGINALS = {
    "agon": "the Agon's own, which is free software",
    "amstradcpc": "Amstrad's own, with their permission",
    "aquariusplus": "the Aquarius+'s own, which is free software",
    "cerberus": "the CERBERUS's own, which is free software",
    "neo6502": "the Neo6502's own, which is free software",
    "samcoupe": "the SAM Coupé's own, with its author's permission",
    "zxspectrum": "the Spectrum's own, with Amstrad's permission",
}
REPLACEMENTS = {
    "atari800": ("AltirraOS and Altirra BASIC, by Avery Lee", "Atari's"),
    "atarist": ("EmuTOS, by the EmuTOS team", "Atari's"),
    "c64": ("the MEGA65 project's Open ROMs", "Commodore's"),
    "gba": ("Cult of GBA's BIOS, by DenSinH and fleroviux", "Nintendo's"),
    "loopy": ("Gloopy's ROMs, by seriamaugenlicher", "Casio's"),
    "mega65": ("the MEGA65 project's Open ROMs", "the MEGA65's own ROM"),
    "msx": ("C-BIOS, by the C-BIOS team", "from an MSX maker"),
}

PAGES = {  # the guide, in its order: a file of site/pages, and what the index says of it
    "getting-started": "Unpacking Vitrine, starting a machine and loading a first game.",
    "media": "Loading software, changing disks, faster tape loading and saving to disk.",
    "keyboard": "Keys that yours hasn't got, the hotkeys, and joysticks.",
    "firmware": "Which ROMs are included, and how to add the others.",
    "screen-artwork": "Showing the printed backgrounds of LCD games and the Vectrex's overlays.",
    "picture": "CRT style, bezels, scaling, motion and sound.",
    "states": "Saving and rewinding a game, and recording a session exactly.",
    "video": "Recording video while you play, or from a movie afterwards.",
    "media-tool": "Opening, changing, converting and repairing disk and tape images.",
    "jukebox": "Playing chip music and getting it out of games.",
    "tools": "The debugger, RAM Watch, Lua scripts and remote control.",
    "command-line": "Running games, making videos and converting images from a terminal.",
}


def esc(text):
    return html.escape(str(text), quote=True)


def read(path):
    return path.read_text(encoding="utf-8")


# ---- Markdown, as much of it as our pages use ----
def inline(text, kept=None):
    kept = [] if kept is None else kept  # (a link's text shares the list: a picture in it is kept already)

    def keep(made):
        kept.append(made)
        return f"\0{len(kept) - 1}\0"

    text = re.sub(r"`([^`]+)`", lambda m: keep(f"<code>{esc(m[1])}</code>"), text)
    text = re.sub(r"!\[([^\]]*)\]\(([^)]+)\)", lambda m: keep(f'<img src="{esc(m[2])}" alt="{esc(m[1])}" loading="lazy">'), text)
    text = re.sub(r"\[([^\]]+)\]\(((?:[^()]|\([^()]*\))+)\)",
                  lambda m: keep(f'<a href="{esc(m[2])}">{inline(m[1], kept)}</a>'), text)
    text = esc(text).replace("&#x27;", "'").replace("&quot;", '"')
    text = re.sub(r"\*\*([^*]+)\*\*", r"<strong>\1</strong>", text)
    text = re.sub(r"\*([^*]+)\*", r"<em>\1</em>", text)
    while "\0" in text:
        text = re.sub(r"\0(\d+)\0", lambda m: kept[int(m[1])], text)
    return text


def slug(text):
    return re.sub(r"[^a-z0-9]+", "-", text.lower()).strip("-")


def markdown(text):
    """The page's HTML and its second-level headings."""
    out, headings, lines, at = [], [], text.split("\n"), 0
    while at < len(lines):
        line = lines[at]
        if not line.strip() or line.startswith("<!--"):
            at += 1
        elif line.startswith("```"):
            end = next(i for i in range(at + 1, len(lines)) if lines[i].startswith("```"))
            out.append("<pre><code>" + esc("\n".join(lines[at + 1:end])) + "</code></pre>")
            at = end + 1
        elif m := re.match(r"(#+) (.*)", line):
            level = len(m[1])
            if level == 2:
                headings.append((slug(m[2]), m[2]))
            out.append(f'<h{level} id="{slug(m[2])}">{inline(m[2])}</h{level}>')
            at += 1
        elif line.startswith("|"):
            rows = []
            while at < len(lines) and lines[at].startswith("|"):
                rows.append([c.strip() for c in lines[at].strip().strip("|").split("|")])
                at += 1
            out.append(table(rows[0], rows[2:], markup=inline))
        elif m := re.match(r"(- |\d+\. )", line):
            kind, items = ("ul" if m[1] == "- " else "ol"), []
            while at < len(lines) and lines[at].strip():
                if re.match(r"(- |\d+\. )", lines[at]):
                    items.append(re.sub(r"^(- |\d+\. )", "", lines[at]))
                else:
                    items[-1] += " " + lines[at].strip()
                at += 1
            out.append(f"<{kind}>" + "".join(f"<li>{inline(i)}</li>" for i in items) + f"</{kind}>")
        else:
            part = []
            while at < len(lines) and lines[at].strip() and not re.match(r"(#|\||```|- |\d+\. )", lines[at]):
                part.append(lines[at].strip())
                at += 1
            out.append(f"<p>{inline(' '.join(part))}</p>")
    return "\n".join(out), headings


def table(head, rows, markup=esc, kind=""):
    body = "".join("<tr>" + "".join(f'<td data-l="{esc(h)}">{markup(c)}</td>' for h, c in zip(head, row)) + "</tr>"
                   for row in rows)
    titles = "".join(f"<th>{markup(h)}</th>" for h in head) if any(head) else ""
    return f'<div class="scroll"><table class="stack {kind}"><thead><tr>{titles}</tr></thead><tbody>{body}</tbody></table></div>'


# ---- what goes with the catalogue ----
# The documents that aren't named after their core.
DOCUMENTS = {"v1050": "visual1050", "yes": "philips-yes", "psion2": "psion"}
# Cores that share a source folder, by core.
FOLDERS = {"gamewatch": "lcdgames", "rzone": "lcdgames"} | {
    x: "boards" for x in ("aim65", "et3400", "instructor50", "kim1", "lc80", "mk14", "mpf1", "mpf1p", "pmi80", "sym1", "tec1")}


def starts():
    """How media start that Vitrine types nothing for: (core, slot) to [(extensions, how)], from the tests' list."""
    out = {}
    for line in read(ROOT / "tests/media/starts.txt").split("\n"):
        if line and not line.startswith("#"):
            what, how = line.split(" : ", 1)
            core, slot, *extensions = what.split()
            out.setdefault((core, slot), []).append((extensions, how))
    return out


def photographs():
    """core/model to (the photograph's credit, author, licence), from ui/models/README.md."""
    out = {}
    for line in read(ROOT / "ui/models/README.md").split("\n"):
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) >= 4:
            for name in re.findall(r"`([\w-]+/[^`]+?)\.png`", cells[0]):
                out[name] = (re.sub(r"^(\[[^\]]+\]\([^ ]+\)).*", r"\1", cells[1]), cells[2], cells[3])
    return out


def typed(script):
    """A typist's script (src/host/typing/typist.h) as its reader would type it."""
    text = re.sub(r"~\d+", "", script).replace("{}", "")
    text = re.sub(r"\{(?:Key )?([^}]+)\}", lambda m: f"[{m[1].rstrip('+')}]", text).replace("|", "")
    return re.sub(r"\s*\n\s*", " ⏎ ", text.strip("\n") + ("\n" if text.endswith("\n") else "")).strip()


def shape(png):
    """A screen's proportions as CSS has them: its size, by its pixels' own shape where shots.py has kept that (pHYs)."""
    width, height = struct.unpack(">II", png[16:24])
    if png[37:41] == b"pHYs":
        across, down = struct.unpack(">II", png[41:49])
        width, height = width * down, height * across
    return f"{width / height:.4f}"


class Site:
    def __init__(self, out, downloads, branch, issues=None):
        self.issues = issues
        self.branch = branch
        self.out = out
        data = json.loads(read(SITE / "catalogue.json"))
        self.systems = sorted(data["systems"], key=lambda s: (s["maker"].lower(), s["year"], s["system"].lower()))
        self.formats = data["formats"]
        self.starts = starts()
        self.photographs = photographs()
        self.downloads = downloads
        self.version = re.search(r"VERSION (\d+\.\d+\.\d+)", read(ROOT / "CMakeLists.txt"))[1]
        self.addresses = [] # of the pages, for the site map
        self.model_count = sum(len(s["models"]) for s in self.systems)

    # ---- pictures ----
    def card(self, system, model):
        """The path of a model's own photograph under ui/models, or None."""
        path = ROOT / "ui/models" / system["id"] / f'{model["id"]}.png'
        return path if model["id"] and path.is_file() else None

    def first_card(self, system):
        for model in system["models"]:
            if path := self.card(system, model):
                return path
        found = sorted((ROOT / "ui/models" / system["id"]).glob("*.png"))
        return found[0] if found else None

    def picture(self, path, root, alt="", eager=False):
        name = f"pictures/{path.parent.name}/{path.stem}"
        ready = next((n for n in (name + ".webp", name + ".png") if (self.out / n).is_file()), None)
        if ready is None:
            (self.out / name).parent.mkdir(parents=True, exist_ok=True)
            try:
                from PIL import Image
                ready = name + ".webp"
                Image.open(path).convert("RGBA").save(self.out / ready, quality=82, method=4)
            except ImportError:
                ready = name + ".png"
                shutil.copyfile(path, self.out / ready)
        return f'<img src="{root}{esc(ready)}" alt="{esc(alt)}"{"" if eager else " loading=lazy"}>'

    # ---- pages ----
    def page(self, path, title, body, about="", here="", head=""):
        # The page for addresses that aren't there is shown at any depth, so its links start from the top.
        missing = path == "404.html"
        root = "/" if missing else "../" * path.count("/")
        address = ADDRESS + re.sub(r"(^|/)index\.html$", r"\1", path)
        links = "".join(f'<a href="{root}{to}"{" aria-current=page" if name == here else ""}>{name}</a>' for name, to in (
            ("Machines", "machines/index.html"), ("Guide", "guide/index.html"), ("Formats", "formats.html"),
            ("Download", "download.html")))
        mark = read(SITE / "static" / "github.svg").strip().replace("<svg ", '<svg aria-hidden="true" ', 1)
        github = f'<a class="out" href="{REPOSITORY}">{mark}<span>GitHub</span></a>'
        full = title if title.startswith("Vitrine") else f"{title} · Vitrine"
        if missing:
            head = '<meta name="robots" content="noindex">\n'
        else:
            self.addresses.append(address)
            head = f'''<link rel="canonical" href="{address}">
<meta property="og:type" content="website">
<meta property="og:site_name" content="Vitrine">
<meta property="og:title" content="{esc(title)}">
<meta property="og:description" content="{esc(about)}">
<meta property="og:url" content="{address}">
<meta property="og:image" content="{ADDRESS}static/share.png">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="Vitrine, multi-system emulator">
<meta name="twitter:card" content="summary_large_image">
<meta name="theme-color" content="#3fa9f5">
{head}'''
        text = f"""<!DOCTYPE html>
<html lang="en-GB">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{esc(full)}</title>
<meta name="description" content="{esc(about)}">
{head}<link rel="icon" href="{root}static/icon.png">
<link rel="stylesheet" href="{root}static/site.css">
</head>
<body>
<header class="top"><a class="mark" href="{root}index.html"><img src="{root}static/icon.png" alt="">VITRINE</a><nav>{links}{github}</nav></header>
<main>
{body}
</main>
<footer><div class="stripes" aria-hidden="true"></div>
<p>Vitrine {self.version}, licensed under the <a href="{REPOSITORY}/blob/{self.branch}/LICENSE">GPL, version 3 or later</a>.
<a href="{root}credits.html">Photographs and credits</a>. {github}</p>
<p>Product names are trademarks of their owners, who are not involved in this project.</p></footer>
<script src="{root}static/site.js"></script>
</body>
</html>
"""
        to = self.out / path
        to.parent.mkdir(parents=True, exist_ok=True)
        to.write_text(text, encoding="utf-8", newline="\n")

    def build(self):
        if self.out.exists():
            marker = self.out / ".vitrine-site"
            if any(self.out.iterdir()) and not marker.is_file():
                sys.exit(f"{self.out} isn't a site made by this script: give an empty folder")
            shutil.rmtree(self.out)
        self.out.mkdir(parents=True)
        (self.out / ".vitrine-site").write_text("made by tools/site/build.py\n", encoding="utf-8")
        (self.out / ".nojekyll").write_text("", encoding="utf-8")
        shutil.copytree(SITE / "static", self.out / "static")
        for name in ("inter/Inter-Regular.ttf", "inter/Inter-SemiBold.ttf", "inter/InterDisplay-Bold.ttf",
                     "jetbrains-mono/JetBrainsMono-Regular.ttf"):
            shutil.copyfile(ROOT / "ui/fonts" / name, self.out / "static" / name.split("/")[1])
        shutil.copyfile(ROOT / "ui/vitrine-icon.png", self.out / "static/icon.png")
        if (SITE / "shots").is_dir():
            shutil.copytree(SITE / "shots", self.out / "shots")
        shutil.copytree(ROOT / "docs/images", self.out / "images")
        self.home()
        self.machines()
        for index, system in enumerate(self.systems):
            self.machine(system, self.systems[index - 1], self.systems[(index + 1) % len(self.systems)])
        self.guide()
        self.format_list()
        self.download()
        self.credits()
        self.page("404.html", "Page not found", '<section class="head"><h1>Page not found</h1><p>There is no page at this address. '
                  'Try the <a href="/machines/index.html">machines</a> or the <a href="/guide/index.html">guide</a>.</p></section>',
                  "There is no page at this address.")
        self.for_search_engines()
        print(f"{self.out}: {len(self.systems)} systems, {self.model_count} models, "
              f"{sum(1 for _ in self.out.rglob('*.html'))} pages")

    def for_search_engines(self):
        places = "".join(f"<url><loc>{esc(address)}</loc></url>\n" for address in self.addresses)
        (self.out / "sitemap.xml").write_text('<?xml version="1.0" encoding="UTF-8"?>\n'
                                              '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n'
                                              f"{places}</urlset>\n", encoding="utf-8", newline="\n")
        (self.out / "robots.txt").write_text(f"User-agent: *\nAllow: /\n\nSitemap: {ADDRESS}sitemap.xml\n",
                                             encoding="utf-8", newline="\n")

    def described(self):
        """What the program is, as search engines read it (schema.org)."""
        about = {"@context": "https://schema.org", "@graph": [
            {"@type": "WebSite", "name": "Vitrine", "url": ADDRESS},
            {"@type": "SoftwareApplication", "name": "Vitrine", "url": ADDRESS, "applicationCategory": "GameApplication",
             "applicationSubCategory": "Emulator", "operatingSystem": "Windows, Linux, macOS",
             "softwareVersion": self.version, "downloadUrl": ADDRESS + "download.html", "image": ADDRESS + "static/share.png",
             "license": "https://www.gnu.org/licenses/gpl-3.0.html", "sameAs": REPOSITORY,
             "offers": {"@type": "Offer", "price": "0", "priceCurrency": "GBP"}}]}
        return f'<script type="application/ld+json">{json.dumps(about)}</script>\n'

    def home(self):
        shelves = [["zxspectrum/ZXSpectrum48", "bbcmicro/B", "c64/C64Pal"], ["amiga/a500", "atarist/520stfm", "apple2/IIe"]]
        cases = ""
        for shelf in shelves:
            shown = ""
            for name in shelf:
                core, wanted = name.split("/")
                folder = ROOT / "ui/models" / core
                path = next((p for p in sorted(folder.glob("*.png")) if p.stem.lower() == wanted.lower()), None)
                system = next(s for s in self.systems if s["id"] == core)
                path = path or self.first_card(system)
                shown += f'<a href="machines/{core}.html" title="{esc(system["system"])}">{self.picture(path, "", system["system"], True)}</a>'
            cases += f'<div class="shelf">{shown}</div>'
        text = ""
        for index, part in enumerate(re.split(r"(?=<h2)", markdown(read(SITE / "pages/home.md"))[0])):
            picture = re.search(r"<p>(<img[^>]*>)</p>", part)
            if picture:
                rest = part.replace(picture[0], "")
                text += f'<div class="pair{" other" if index % 2 == 0 else ""}"><div>{rest}</div>{picture[1]}</div>'
            else:
                text += part
        oldest = min(s["year"] for s in self.systems if s["year"])
        self.page("index.html", f"Vitrine: emulator for {self.model_count:,} computers, consoles and handhelds", f"""
<section class="hero"><div class="say"><h1>An emulator for {self.model_count:,} computers, consoles and handhelds</h1>
<p>Vitrine runs software for home computers, games consoles, handhelds, business machines and hobby kits, from {oldest} onwards. It is free, and works on
Windows, Linux and Macs with Apple silicon.</p>
<form class="find" action="machines/index.html"><label for="q">Find a machine</label><input id="q" name="q" type="search"
placeholder="Spectrum, Mega Drive, 1982, 6502"><button>Search</button></form>
<p class="go"><a class="button" href="download.html">Download</a> <a href="guide/getting-started.html">Getting started</a></p></div>
<div class="case">{cases}</div></section>
<section class="prose wide">{text}</section>""",
                  f"Vitrine is a free emulator of {len(self.systems)} systems in {self.model_count:,} models: computers, consoles and handhelds. For Windows, Linux and macOS.",
                  head=self.described())

    def machines(self):
        rows = ""
        for s in self.systems:
            words = " ".join([s["system"], s["maker"], str(s["year"] or ""), s["id"]] + [
                " ".join((m["name"], m["processor"], m["video"], m["sound"])) for m in s["models"]]).lower()
            path = self.first_card(s)
            shown = self.picture(path, "../") if path else '<span class="none">No photograph</span>'
            count = f'{len(s["models"])} models' if len(s["models"]) > 1 else ""
            about = " · ".join(str(x) for x in (s["maker"], s["year"] or "", count) if x)
            rows += (f'<a class="item" href="{s["id"]}.html" data-w="{esc(words)}" data-y="{s["year"]}"><span class="plinth">{shown}</span>'
                     f'<b>{esc(s["system"])}</b><small>{esc(about)}</small></a>')
        self.page("machines/index.html", "Machines", f"""
<section class="head"><h1>Machines</h1><p><span id="count">{len(self.systems)}</span> systems. You can search by name, maker, year or chip.</p>
<div class="find"><label for="q">Find a machine</label><input id="q" type="search" placeholder="Spectrum, Mega Drive, 1982, 6502">
<label for="sort">Order</label><select id="sort"><option value="maker">By maker</option><option value="year">By year</option>
<option value="name">By name</option></select></div></section>
<section class="grid" id="list">{rows}</section><p class="empty" id="empty" hidden>No machines match. Try fewer words, or just the maker's name.</p>""",
                  "Every machine that Vitrine emulates, with its models.", "Machines")

    def machine(self, s, before, after):
        cid, root = s["id"], "../"
        names = {m["id"]: m["name"] for m in s["models"]}
        parts = []
        card = self.first_card(s)
        shot = SITE / "shots" / cid
        shots = sorted(shot.glob("*.png")) if shot.is_dir() else []
        order = {m["id"]: i for i, m in enumerate(s["models"])}
        shots.sort(key=lambda p: (order.get(p.stem, -1 if p.stem == cid else 999), p.stem))

        links = ["models", "media", "keys", "firmware", "artwork", "settings", "issues"]
        helptext, headings = "", []
        own = SITE / "machines" / f"{cid}.md"
        if own.is_file():
            helptext, headings = markdown(read(own))
        # models
        rows = []
        for m in s["models"]:
            path = self.card(s, m)
            shown = f'<span class="plinth">{self.picture(path, root, m["name"])}</span>' if path else ""
            facts = "".join(f"<dt>{name}</dt><dd>{esc(m[key])}</dd>" for name, key in (
                ("Processor", "processor"), ("Picture", "video"), ("Sound", "sound"), ("Memory", "memory"), ("Media", "media")) if m[key])
            rows.append(f'<article class="model">{shown}<div><h3>{esc(m["name"])}</h3><dl>{facts}</dl></div></article>')
        many = len(s["models"]) > 1
        parts.append(f'<h2 id="models">{"Models" if many else "The machine"}</h2><div class="models">{"".join(rows)}</div>')
        # media
        if s.get("slots"):
            rows = []
            for slot in s["slots"]:
                where = esc(slot["name"])
                if len(slot.get("models", [])) in range(1, 5):
                    where += f'<small>{esc(", ".join(names.get(m, m) for m in slot["models"]))}</small>'
                rows.append((where, " ".join(f"<code>.{esc(e)}</code>" for e in slot["extensions"]), self.ways(cid, slot)))
            merged = self.same_slots(rows)
            parts.append('<h2 id="media">Media</h2><p>The file types you can load, and how they start. Keys shown there '
                         'are typed by Vitrine for you. Where nothing is said, you start the software by hand.</p>' + table(("Slot", "File types", "How it starts"), merged, markup=str, kind="media"))
        else:
            links.remove("media")
        # keys
        moved = [(c.removeprefix("Key "), h) for c, h in s["keys"].items()
                 if h and c.startswith("Key ") and c.removeprefix("Key ").lower() != h.lower()]
        others = [(c, h) for c, h in s["keys"].items() if h and not c.startswith("Key ")]
        if moved or others:
            parts.append('<h2 id="keys">Keys and controllers</h2><p>Keys that are the same on your keyboard aren\'t listed. '
                         'You can change any of them in the machine\'s own menu.</p>')
            if shared := self.shared_keys(s["keys"]):
                parts.append(f'<p>This machine and Vitrine both use {shared}. Vitrine gets them unless you choose '
                             '<b>Machine first</b> under <b>Keys</b> in the menu bar '
                             f'(<a href="../guide/keyboard.html#who-gets-a-key">more about this</a>).</p>')
            if moved:
                parts.append(f"<details{' open' if len(moved) < 16 else ''}><summary>{len(moved)} keys that are somewhere else</summary>" +
                             table(("Original key", "Your key"), [(f"<kbd>{esc(a)}</kbd>", self.host_keys(b)) for a, b in moved], markup=str, kind="keys") + "</details>")
            if others:
                parts.append(f"<details{' open' if len(others) < 24 else ''}><summary>Joysticks, mouse and buttons</summary>" +
                             table(("Original key", "Your key"), [(esc(a), self.host_keys(b)) for a, b in others], markup=str, kind="keys") + "</details>")
        else:
            links.remove("keys")
        # firmware
        if s["firmware"]:
            rows = []
            for f in s["firmware"]:
                files = "<br>".join(f'{esc(x["name"])} <small>{x["size"]:,} bytes</small> {self.sums(x)}' for x in f["files"])
                accepted = f"<details><summary>{len(f['files'])} accepted</summary>{files}</details>" if files else ""
                need = "Required" if f["required"] else "Optional"
                if folder := self.ships(f):
                    if folder in ORIGINALS:
                        need, accepted = "Included", f"Original: {esc(ORIGINALS[folder])}."
                    else:
                        name, whose = REPLACEMENTS[folder]
                        accepted = f"Free replacement: {esc(name)}. It isn't {esc(whose)}." + (
                            " The original is optional: you can add your own copy." + accepted if not self.ships({"files": f["files"][:1]}) else "")
                        need = "Included"
                rows.append((esc(f["about"]), need, accepted))
            parts.append('<h2 id="firmware">Firmware</h2><p>The files marked "Included" come with Vitrine. You need your own copies of any others. '
                         f'<a href="{root}guide/firmware.html">How to add them</a>. Vitrine knows a file by its SHA-1. The other checksums are for looking it up elsewhere.</p>'
                         + table(("What", "", "Files"), rows, markup=str, kind="firmware"))
        else:
            links.remove("firmware")
        # screen artwork
        if artwork := s.get("artwork"):
            one = len({x["file"] for x in artwork}) == 1  # MAME has one file for all the games
            rows = [(esc(x["title"]), f'<code>{esc(x["file"])}</code>', esc(", ".join([x["title"]] + [n.upper() for n in x["names"]]))) for x in artwork]
            say = (f'One file, <code>{esc(artwork[0]["file"])}</code>, has the sheets of all {len(rows)} games.' if one else
                   f'{len(rows)} games can have theirs.')
            parts.append(f'<h2 id="artwork">Artwork</h2><p>{esc(artwork[0]["adds"])} isn\'t part of what Vitrine draws by itself. It\'s the maker\'s own artwork, so Vitrine '
                         f'doesn\'t include it, but it shows your copy if you have one. {say} '
                         f'<a href="{root}guide/screen-artwork.html">How to add it</a>.</p>'
                         f"<details{' open' if len(rows) < 12 else ''}><summary>{len(rows)} games</summary>"
                         + table(("Game", "File", "Other names it's found by"), rows, markup=str, kind="firmware") + "</details>")
        else:
            links.remove("artwork")
        # settings
        rows = [(f'<b>{esc(x["name"])}</b>', esc(x["about"]), esc(self.default(x))) for x in s["machine_settings"] + s["settings"]]
        if rows:
            parts.append(f'<h2 id="settings">Settings</h2><details{" open" if len(rows) < 12 else ""}><summary>{len(rows)} settings</summary>'
                         + table(("Setting", "What it does", "Default"), rows, markup=str, kind="settings") + "</details>")
        else:
            links.remove("settings")
        same = {}  # models whose screens are alike share one
        for p in shots:
            same.setdefault(p.read_bytes(), []).append(p)
        gallery = ""
        for data, group in list(same.items())[:12]:
            who = ", ".join(names.get(p.stem, s["system"]) for p in group)
            gallery += (f'<figure><img src="{root}shots/{cid}/{esc(group[0].name)}" alt="The screen of the {esc(who)}" '
                        f'style="aspect-ratio:{shape(data)}" loading="lazy"><figcaption>{esc(who)}</figcaption></figure>')
        head = self.picture(card, root, s["system"], True) if card else ""
        labels = {"models": "Models" if many else "The machine", "media": "Media", "keys": "Keys", "firmware": "Firmware", "artwork": "Artwork", "settings": "Settings", "issues": "Issues"}
        jumps = "".join(f'<a href="#{a}">{esc(t)}</a>' for a, t in headings) + "".join(f'<a href="#{x}">{labels[x]}</a>' for x in links)
        doc = ROOT / "docs" / (DOCUMENTS.get(cid, cid) + ".md")
        if not doc.is_file():
            raise SystemExit(f"{cid} has no document of its own: {doc}")
        folder = f"src/cores/{FOLDERS.get(cid, cid)}"
        if not (ROOT / folder / "README.md").is_file():
            raise SystemExit(f"{cid} has no README in its source folder")
        more = (f'<p class="more">For what is emulated, what was tested and what is open, read <a href="{REPOSITORY}/blob/{self.branch}/docs/{doc.name}">the core\'s own document</a>. '
                f'Its source is in <a href="{REPOSITORY}/tree/{self.branch}/{folder}">{folder}</a>.</p>')
        credit = self.credit(card)
        body = f"""
<section class="machine{'' if card else ' plain'}"><div class="say"><p class="where"><a href="index.html">Machines</a></p><h1>{esc(s["system"])}</h1>
<p class="lead">{esc(s["about"])}</p><p class="by">{esc(" · ".join(str(x) for x in (s["maker"], s["year"] or "") if x))}</p></div>
{f'<div class="case one">{head}</div>' if card else ''}</section>
<nav class="jumps" aria-label="On this page">{jumps}</nav>
<div class="prose wide">{helptext}
{f'<h2 id="screens">Screens</h2><div class="shots">{gallery}</div>' if gallery else ''}
{"".join(parts)}{self.known(s)}{more}{credit}</div>
<nav class="around"><a href="{before["id"]}.html">← {esc(before["system"])}</a><a href="{after["id"]}.html">{esc(after["system"])} →</a></nav>"""
        self.page(f"machines/{cid}.html", f'{s["system"]} emulator', body,
                  f'{s["about"]} Emulated by Vitrine, free for Windows, Linux and macOS.', "Machines")

    def known(self, system):
        """The machine's issues. The page only has the links; site.js puts the list in, as it is at the time."""
        import urllib.parse
        label = f"core: {system['id']}"
        search = urllib.parse.quote_plus(f'is:issue label:"{label}"')
        report = urllib.parse.urlencode({"template": "bug.yml", "machine": system["system"]})
        source = ISSUES + "?" + urllib.parse.urlencode({"labels": label, "state": "all", "per_page": 100})
        if self.issues is not None:  # a preview without GitHub
            source = f"issues/{system['id']}.json"
            to = self.out / "machines" / source
            to.parent.mkdir(parents=True, exist_ok=True)
            found = [x for x in self.issues if label in (name["name"] for name in x["labels"])]
            to.write_text(json.dumps(found), encoding="utf-8")
        return f"""<h2 id="issues">Issues</h2><div class="issues" data-from="{esc(source)}"><p class="find" hidden><label for="state">Show</label>
<select id="state"><option value="open">Open</option><option value="closed">Closed</option></select></p>
<p class="say" role="status"></p><ul tabindex="0" aria-label="Issues" hidden></ul></div>
<p><a href="{REPOSITORY}/issues?q={search}">See them on GitHub</a>, or <a href="{REPOSITORY}/issues/new?{esc(report)}">report a problem with this machine</a>.</p>"""

    @staticmethod
    def sums(file):
        names = (("SHA-1", "sha1"), ("CRC32", "crc32"), ("MD5", "md5"), ("SHA-256", "sha256"))
        return "".join(f'<code class="sum"><b>{name}</b> {file[key]}</code>' for name, key in names if key in file)

    def ships(self, firmware):
        """The folder of firmware/ that one of the accepted files is in, or None."""
        if not hasattr(self, "sums"):
            import hashlib
            top = ROOT / "firmware"
            self.sums = {hashlib.sha1(p.read_bytes()).hexdigest(): p.relative_to(top).parts[0]
                         for p in top.rglob("*") if p.is_file()}
        return next((self.sums[x["sha1"]] for x in firmware["files"] if x["sha1"] in self.sums), None)

    @staticmethod
    def same_slots(rows):
        """Puts drives that take the same together: "Drive A, Drive B" in one row."""
        seen = {}
        for name, *what in rows:
            seen.setdefault(tuple(what), []).append(name)
        return [(names[0] + "".join((" " if "<small>" in before else ", ") + name for before, name in zip(names, names[1:])), *what)
                for what, names in seen.items()]

    def ways(self, core, slot):
        """How a slot's files start, in one cell. The types are named only where they differ."""
        ways = {}
        flux = []
        for extension in slot["extensions"]:
            way = self.how(core, slot, extension)
            if way is None:
                flux.append(extension)
            else:
                ways.setdefault(way, []).append(extension)
        if flux: # as the slot's other images do
            most = max(ways, key=lambda way: len(ways[way]), default="")
            ways.setdefault(most, []).extend(flux)
        if len(ways) == 1:
            return next(iter(ways))
        return "".join(f'<div class="way">{" ".join(f"<code>.{esc(e)}</code>" for e in extensions)}<span>{way}</span></div>'
                       for way, extensions in ways.items() if way)

    def how(self, core, slot, extension):
        script = slot.get("typed", {}).get(extension)
        if script:
            return f"<kbd>{esc(typed(script))}</kbd>"
        found = ""
        for extensions, how in self.starts.get((core, slot["id"]), []):
            if extension in extensions or ("*" in extensions and not found):
                found = how
        if not found and extension in ("hfe", "scp", "raw", "ctr", "hxcstream", "mfm", "ipf"):
            return None
        if found.startswith("itself, "):
            return "Starts on its own, " + esc(found.removeprefix("itself, "))
        if found.startswith("never, "):
            reason = found.removeprefix("never, ")
            return "Not started for you: " + esc(reason)
        return {"itself": "Starts on its own, with no keys needed",
                "by its contents": "Vitrine looks at what is on it and types what that needs"}.get(found, "")

    @staticmethod
    def shared_keys(keys):
        """The hotkeys (src/frontend/hotkeys.cpp) that the machine's controls use as well, as text."""
        used = {name.strip() for binding in keys.values() for name in binding.split(",")}
        numbers = [n for n in range(1, 13) if f"F{n}" in used]
        runs = []
        for n in numbers:
            if runs and runs[-1][1] == n - 1:
                runs[-1][1] = n
            else:
                runs.append([n, n])
        names = [f"<kbd>F{a}</kbd>" if a == b else f"<kbd>F{a}</kbd> to <kbd>F{b}</kbd>" for a, b in runs]
        names += ["<kbd>Pause</kbd>"] if "Pause" in used else []
        return names[0] if len(names) == 1 else ", ".join(names[:-1]) + " and " + names[-1] if names else ""

    @staticmethod
    def host_keys(binding):
        return ", ".join(f"<kbd>{esc(k.strip())}</kbd>" for k in binding.split(","))

    @staticmethod
    def default(setting):
        value = setting["default"]
        for option in setting.get("options", []):
            if option["id"] == value:
                return option["name"]
        return {True: "On", False: "Off"}.get(value, value) if isinstance(value, bool) else value

    def credit(self, card):
        if card is None or (found := self.photographs.get(f"{card.parent.name}/{card.stem}")) is None:
            return ""
        return f'<p class="credit">Photograph: {inline(found[0])}, {inline(found[1])}, {inline(found[2])}; cut out by Vitrine.</p>'

    def guide(self):
        pages = []
        for name, about in PAGES.items():
            path = SITE / "pages" / f"{name}.md"
            text = read(path)
            title = re.search(r"^# (.*)$", text, re.M)[1]
            pages.append((name, title, about, text))
        listing = "".join(f'<li><a href="{n}.html"><b>{esc(t)}</b></a> {inline(a)}</li>' for n, t, a, _ in pages)
        self.page("guide/index.html", "Guide", f'<section class="head"><h1>Guide</h1></section><ol class="guides">{listing}</ol>',
                  "How to use Vitrine.", "Guide")
        for name, title, about, text in pages:
            body, headings = markdown(text)
            side = "".join(f'<a href="{n}.html"{" aria-current=page" if n == name else ""}>{esc(t)}</a>' for n, t, _, _ in pages)
            jumps = "".join(f'<a href="#{a}">{esc(t)}</a>' for a, t in headings)
            self.page(f"guide/{name}.html", title, f'<div class="book"><nav class="side" aria-label="Guide">{side}</nav>'
                      f'<article class="prose"><nav class="jumps">{jumps}</nav>{body}</article></div>', about, "Guide")

    def format_list(self):
        names = {s["id"]: s["system"] for s in self.systems}
        rows = []
        for f in sorted(self.formats, key=lambda f: f["name"].lower()):
            machines = ", ".join(f'<a href="machines/{m}.html">{esc(names[m])}</a>' for m in f["machines"] if m in names)
            rows.append((esc(f["name"]), " ".join(f"<code>.{esc(e)}</code>" for e in f["extensions"]), machines or "Many"))
        self.page("formats.html", "Formats", f"""<section class="head"><h1>Formats</h1><p>Vitrine and the media tool can open these {len(rows)} formats, and zip, 7z, RAR and LHA archives of them.</p><div class="find"><label for="q">Find a format</label><input id="q" type="search" placeholder="tzx, Kryoflux, Amiga"></div></section>
<section class="wide" id="rows">{table(("Format", "Files", "Machines"), rows, markup=str, kind="formats")}</section>""",
                  "Every disk, tape, cartridge and snapshot format that Vitrine reads.", "Formats")

    def download(self):
        text, _ = markdown(read(SITE / "pages/download.md"))
        found = ""
        if self.downloads:
            release = self.downloads[0]
            rows = [(f'<a class="button" href="{esc(a["url"])}">{esc(a["name"])}</a>', f'{a["size"] / 1048576:.0f} MB') for a in release["assets"]]
            found = f'<h2>Vitrine {esc(release["version"])}</h2><p>{esc(release["date"])}</p>' + table(("File", "Size"), rows, markup=str)
        else:
            found = '<p class="note">There is no public release yet.</p>'
        self.page("download.html", "Download", f'<section class="head"><h1>Download</h1></section><div class="prose wide">{found}{text}</div>',
                  "Packages of Vitrine for Windows, Linux and macOS, and how to build it yourself.", "Download")

    def credits(self):
        names = {s["id"]: s["system"] for s in self.systems}
        rows = [(esc(names.get(k.split("/")[0], k)) + f" <small>{esc(k.split('/')[1])}</small>", inline(v[0]), inline(v[1]), inline(v[2]))
                for k, v in sorted(self.photographs.items())]
        text, _ = markdown(read(SITE / "pages/credits.md"))
        self.page("credits.html", "Credits", f'<section class="head"><h1>Photographs and credits</h1></section><div class="prose wide">{text}'
                  f'{table(("Machine", "Photograph", "By", "Licence"), rows, markup=str)}</div>', "Who took the photographs, and under which licences.")


def write_machines_page():
    data = json.loads(read(SITE / "catalogue.json"))
    systems = sorted(data["systems"], key=lambda s: (s["maker"].lower(), s["year"], s["system"].lower()))
    models = sum(len(s["models"]) for s in systems)
    text = f"""# The machines

Every machine that Vitrine emulates: {len(systems)} systems, {models} models. The names are those that the machine picker shows, and
`vitrine-cli list-cores` gives each one's processor, chips, memory, media and settings. What works on a machine and what is
still open is in its own document ([README.md](README.md) lists them), and what firmware it needs in
[firmware.md](firmware.md).

This page is made by `python tools/site/build.py --machines` (see [site.md](site.md)): don't edit it.

| Maker | System | Year | Models |
|---|---|---|---|
"""
    for s in systems:
        names = ", ".join(m["name"] for m in s["models"])
        text += f'| {s["maker"]} | {s["system"]} | {s["year"] or ""} | {"" if names == s["system"] else names} |\n'
    (ROOT / "docs/machines.md").write_text(text, encoding="utf-8", newline="\n")
    print(f"docs/machines.md: {len(systems)} systems, {models} models")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--out", default=str(ROOT / "build/site"))
    parser.add_argument("--branch", default=BRANCH, help="the branch whose documents the pages link to")
    parser.add_argument("--downloads", help="a JSON file of releases: version, date, assets (name, url, size)")
    parser.add_argument("--issues", help="a JSON file of issues as GitHub's API gives them: the pages show these, not today's")
    parser.add_argument("--machines", action="store_true", help="write docs/machines.md and nothing else")
    args = parser.parse_args()
    if args.machines:
        write_machines_page()
        return
    downloads = json.loads(read(pathlib.Path(args.downloads))) if args.downloads else None
    issues = json.loads(read(pathlib.Path(args.issues))) if args.issues else None
    Site(pathlib.Path(args.out), downloads, args.branch, issues).build()


if __name__ == "__main__":
    main()
