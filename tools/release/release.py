#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""What a release needs to know (docs/releases.md).

    release.py --version     the version in CMakeLists.txt
    release.py --notes       a release's notes: that version's section of CHANGELOG.md, the machines that are new, the issues settled, then the commits since the last release
    release.py --dev-commits  the commits since the dev build before
    release.py --check       whether it can be released: a dated section with something in it, and no tag of that name yet
    release.py --published   the releases on GitHub as the site's download page takes them (through gh)
    release.py --start 0.2.0  start the coming version's section of CHANGELOG.md
    release.py --set 0.2.0    put a version that is about to be released into CMakeLists.txt and vcpkg.json
"""
import argparse
import json
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
VERSION = re.compile(r"(project\(Vitrine\s+VERSION )(\d+\.\d+\.\d+)", re.S)
HEADING = re.compile(r"^## (\d+\.\d+\.\d+) \((.+)\)$", re.M)


sys.stdout.reconfigure(encoding="utf-8")


def read(name):
    return (ROOT / name).read_text(encoding="utf-8")


def write(name, text):
    (ROOT / name).write_text(text, encoding="utf-8", newline="\n")


def version():
    return VERSION.search(read("CMakeLists.txt"))[2]


def section(wanted):
    """The date and the text of a version in CHANGELOG.md, or None."""
    text = read("CHANGELOG.md")
    found = list(HEADING.finditer(text))
    for index, heading in enumerate(found):
        if heading[1] == wanted:
            end = found[index + 1].start() if index + 1 < len(found) else len(text)
            return heading[2], text[heading.end():end].strip()
    return None


def check():
    now = version()
    wrong = []
    has = section(now)
    if has is None:
        wrong.append(f"CHANGELOG.md has no section for {now}")
    else:
        if not re.fullmatch(r"\d{4}-\d{2}-\d{2}", has[0]):
            wrong.append(f"CHANGELOG.md's {now} has no date yet: ({has[0]})")
        if not has[1]:
            wrong.append(f"CHANGELOG.md says nothing about {now}")
    tags = subprocess.run(["git", "ls-remote", "--tags", "origin", f"refs/tags/v{now}"], cwd=ROOT, capture_output=True, text=True)
    if tags.returncode != 0:
        wrong.append("the tags on origin can't be read")
    elif tags.stdout.strip():
        wrong.append(f"v{now} is released already: raise the version (release.py --set)")
    for line in wrong:
        print(line, file=sys.stderr)
    return 1 if wrong else 0


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, encoding="utf-8", check=True).stdout


def last_release():
    """The tag of the release before this one, or None."""
    tags = git("tag", "--merged", "HEAD", "--sort=-v:refname").split()
    return next((tag for tag in tags if re.fullmatch(r"v\d+\.\d+\.\d+", tag) and tag != f"v{version()}"), None)


def machines():
    """Every machine in the first release; after that, those that the release before didn't have. From site/catalogue.json."""
    def listed(text):
        return {core["id"]: core for core in json.loads(text)["systems"]}

    now = listed(read("site/catalogue.json"))
    before = last_release()
    old = listed(git("show", f"{before}:site/catalogue.json")) if before else {}
    rows, systems, models = [], 0, 0
    for core in sorted(now.values(), key=lambda core: (core["system"].casefold(), core["year"])):
        had = {model["name"] for model in old.get(core["id"], {}).get("models", [])}
        new = [model["name"] for model in core["models"] if model["name"] not in had]
        if core["id"] in old and not new:
            continue
        systems += core["id"] not in old
        models += max(1, len(new))
        rows.append("| " + " | ".join(str(cell).replace("|", "\\|") for cell in
                                     (core["system"], core["maker"], core["year"], ", ".join(new))) + " |")
    if not rows:
        return ""
    if before:
        head = f"## New machines\n\n{systems:,} new systems, {models:,} new models."
    else:
        head = f"## The machines\n\nAll {systems:,} systems, in {models:,} models."
    return (f"{head}\n\n<details><summary>The list</summary>\n\n| System | Maker | Year | Models |\n|---|---|---|---|\n"
            + "\n".join(rows) + "\n\n</details>")


def fixed():
    """The issues of this release's milestone that were settled (docs/issues.md). Not for the first release: nobody had it before."""
    if not last_release():
        return ""
    listed = subprocess.run(["gh", "issue", "list", "--state", "closed", "--milestone", version(), "--limit", "2000", "--json",
                             "number,title,stateReason"], cwd=ROOT, capture_output=True, text=True, encoding="utf-8", check=True).stdout
    issues = [issue for issue in json.loads(listed) if issue["stateReason"] == "COMPLETED"]
    lines = [f"- {issue['title']} (#{issue['number']})" for issue in sorted(issues, key=lambda issue: issue["title"].casefold())]
    return "## Issues settled\n\n" + "\n".join(lines) if lines else ""


def notes():
    """A release's notes. GitHub takes 125,000 characters at most: the commits get what the rest leaves."""
    text = "\n\n".join(part for part in (section(version())[1], machines(), fixed()) if part)
    return (text + "\n\n" + commits(limit=min(100000, 120000 - len(text)))).strip()


def commits(dev=False, limit=100000):
    """The commits since the last release (or the last dev build), as a list."""
    if dev:
        tags = git("tag", "--merged", "HEAD~1", "--sort=-creatordate").split()
        earlier = [tag for tag in tags if re.search(r"^dev-|-dev\.\d+$", tag)]
    else:
        earlier = [tag for tag in (last_release(),) if tag]
    if not earlier:
        return "This is the first dev build." if dev else ""  # (CHANGELOG.md says that)
    lines = git("log", "--no-merges", "--format=- %s (%h)", f"{earlier[0]}..HEAD").splitlines()
    kept, size = [], 0
    for line in lines:
        size += len(line) + 1
        if size > limit:
            kept.append(f"- and {len(lines) - len(kept)} earlier ones")
            break
        kept.append(line)
    return f"## Commits since {earlier[0].removeprefix('v')}\n\n" + "\n".join(kept)


def published():
    listed = subprocess.run(["gh", "api", "--paginate", "repos/{owner}/{repo}/releases"], cwd=ROOT, capture_output=True, text=True,
                            encoding="utf-8", check=True).stdout
    out = []
    for release in json.loads(listed):
        if release["draft"] or not re.fullmatch(r"v\d+\.\d+\.\d+", release["tag_name"]):
            continue  # the dated dev builds
        out.append({"version": release["tag_name"][1:], "date": release["published_at"][:10],
                    "assets": [{"name": a["name"], "url": a["browser_download_url"], "size": a["size"]} for a in release["assets"]]})
    print(json.dumps(out, indent=1))


def set_version(wanted):
    if not re.fullmatch(r"\d+\.\d+\.\d+", wanted):
        sys.exit("a version is three numbers: 0.2.0")
    write("CMakeLists.txt", VERSION.sub(lambda m: m[1] + wanted, read("CMakeLists.txt"), count=1))
    write("vcpkg.json", re.sub(r'("version(?:-\w+)?": ")[^"]+', lambda m: m[1] + wanted, read("vcpkg.json"), count=1))
    start(wanted)


def start(wanted):
    if not re.fullmatch(r"\d+\.\d+\.\d+", wanted):
        sys.exit("a version is three numbers: 0.2.0")
    if section(wanted) is None:
        text = read("CHANGELOG.md")
        at = HEADING.search(text).start()
        write("CHANGELOG.md", text[:at] + f"## {wanted} (in work)\n\n" + text[at:])


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    what = parser.add_mutually_exclusive_group(required=True)
    for name in ("version", "notes", "dev-commits", "check", "published"):
        what.add_argument("--" + name, action="store_true")
    what.add_argument("--set", metavar="VERSION")
    what.add_argument("--start", metavar="VERSION")
    args = parser.parse_args()
    if args.version:
        print(version())
    elif args.notes:
        print(notes())
    elif args.dev_commits:
        print(commits(dev=True))
    elif args.check:
        return check()
    elif args.published:
        published()
    elif args.start:
        start(args.start)
    else:
        set_version(args.set)
    return 0


if __name__ == "__main__":
    sys.exit(main())
