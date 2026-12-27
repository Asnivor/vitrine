#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Take the site's screens: every model just switched on, into site/shots/<core>/<model>.png.

    python tools/site/shots.py <vitrine-cli> --firmware-dir <folder> [--core <id>]... [--again] [--jobs N]

It needs the machines' firmware, so it runs on a developer's computer and its pictures are committed. A model whose screen
is there already is left alone (--again takes it anew); one that shows nothing, or whose firmware is missing, gets none.
"""
import argparse
import concurrent.futures
import json
import pathlib
import re
import struct
import subprocess
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]


def set_shape(path, wide, high):
    """The shape of the machine's pixels, in the PNG's own words for it (pHYs)."""
    data = path.read_bytes()
    width, height = struct.unpack(">II", data[16:24])
    body = b"pHYs" + struct.pack(">IIB", width * high, height * wide, 0)
    after = 33  # the signature and IHDR
    path.write_bytes(data[:after] + struct.pack(">I", 9) + body + struct.pack(">I", zlib.crc32(body)) + data[after:])


def take(cli, firmware, core, model, out):
    """One model's screen: "" when it was taken, or why it wasn't."""
    out.parent.mkdir(parents=True, exist_ok=True)
    why = ""
    for key in ("machine", "model") if model else ("",):
        command = [cli, "startup-screen", "--core", core, str(out), "--firmware-dir", firmware]
        if key:
            command += ["--sync", f"{key}={model}"]
        try:
            done = subprocess.run(command, capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=240)
        except subprocess.TimeoutExpired:
            return "took too long"
        if done.returncode == 0:
            if seen := re.search(r"seen as (\d+) x (\d+)", done.stdout):
                set_shape(out, int(seen[1]), int(seen[2]))
            return ""
        lines = (done.stderr + done.stdout).strip().splitlines()
        said = lines[0] if lines else f"exit code {done.returncode}"
        why = why if why and "unknown setting" in said else said
        if done.returncode == 1:  # it ran, and showed nothing
            return why
    return why


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("cli")
    parser.add_argument("--firmware-dir", required=True)
    parser.add_argument("--core", action="append", default=[])
    parser.add_argument("--again", action="store_true")
    parser.add_argument("--jobs", type=int, default=3)
    args = parser.parse_args()
    systems = json.loads((ROOT / "site/catalogue.json").read_text(encoding="utf-8"))["systems"]
    wanted = []
    for system in systems:
        if args.core and system["id"] not in args.core:
            continue
        for model in system["models"]:
            out = ROOT / "site/shots" / system["id"] / f'{model["id"] or system["id"]}.png'
            if args.again or not out.exists():
                wanted.append((system["id"], model["id"], out))
    missing = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        jobs = {pool.submit(take, args.cli, args.firmware_dir, *one): one for one in wanted}
        for job in concurrent.futures.as_completed(jobs):
            core, model, _ = jobs[job]
            if why := job.result():
                missing += 1
                print(f"{core} {model}: {why}", flush=True)
    print(f"{len(wanted) - missing} screens taken, {missing} not")
    return 0


if __name__ == "__main__":
    sys.exit(main())
