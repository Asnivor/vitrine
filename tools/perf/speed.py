#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""How fast every machine runs, against its real speed.

    python tools/perf/speed.py <vitrine-cli> <results.tsv> [--games <list.tsv>] [--core <id>]... [--rewind]

Without --games: every model of site/catalogue.json, just switched on. With it: the list's lines, each a core's id, a tab
and a game's file. One runs at a time, and each is timed from its frame 300 (a game's 1500), when it has started. What is
in the results already is left alone, so that a run can be stopped and gone on with. Nothing else should be running.
Needs the machines' firmware (VITRINE_FIRMWARE). At the end: the slowest, as a table.
"""
import argparse
import json
import pathlib
import re
import subprocess

ROOT = pathlib.Path(__file__).resolve().parents[2]
SPEED = re.compile(r"frames only ([\d.]+) fps, (\d+)% of its own ([\d.]+); the slowest took ([\d.]+) ms")


def models(only):
    for system in json.loads((ROOT / "site/catalogue.json").read_text(encoding="utf-8"))["systems"]:
        if not only or system["id"] in only:
            for model in system.get("models") or [{"id": ""}]:
                yield system["id"], model["id"], ["--core", system["id"]], 300, 300


def games(path, only):
    for line in pathlib.Path(path).read_text(encoding="utf-8").splitlines():
        core, game = line.split("\t")
        if not only or core in only:
            yield core, pathlib.Path(game).name, ["--game", game], 1500, 600


def measure(cli, arguments, skip, frames, limit):
    command = [cli, "run", *arguments, "--frames", str(skip + frames), "--speed-from", str(skip)]
    try:
        done = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=limit)
    except subprocess.TimeoutExpired:
        return None, f"took more than {limit} s"
    if found := SPEED.search(done.stdout):
        return found.groups(), ""
    return None, ((done.stderr + done.stdout).strip().splitlines() or [f"exit code {done.returncode}"])[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("cli")
    parser.add_argument("results")
    parser.add_argument("--games")
    parser.add_argument("--core", action="append")
    parser.add_argument("--rewind", action="store_true")
    args = parser.parse_args()
    results = pathlib.Path(args.results)
    done = {}
    if results.exists():
        for line in results.read_text(encoding="utf-8").splitlines():
            core, name, *rest = line.split("\t")
            done[core, name] = rest
    for core, name, arguments, skip, frames in games(args.games, args.core) if args.games else models(args.core):
        if (core, name) in done:
            continue
        found, why = None, ""
        for key in ("model", "machine") if not args.games and name else ("",):
            chosen = [*arguments, *(["--sync", f"{key}={name}"] if key else []), *(["--rewind"] if args.rewind else [])]
            found, why = measure(args.cli, chosen, skip, frames, 240)
            if found or "unknown setting" not in why:
                break
        done[core, name] = [found[1], found[0], found[2], found[3]] if found else ["", why]
        with results.open("a", encoding="utf-8", newline="\n") as out:
            out.write("\t".join([core, name, *done[core, name]]) + "\n")
    print("% of its own speed, frames a second, its own, slowest frame (ms)")
    for (core, name), row in sorted((item for item in done.items() if item[1][0]), key=lambda item: int(item[1][0]))[:60]:
        print(f"{row[0]:>6} {row[1]:>8} {row[2]:>7} {row[3]:>8}  {core} {name}")


if __name__ == "__main__":
    main()
