<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Contributing to Vitrine

Thank you for wanting to help. Vitrine is a hobby project, so an answer can take a while.

## Reporting a problem

Use the [form](https://github.com/Asnivor/vitrine/issues/new/choose). Look through the
[open issues](https://github.com/Asnivor/vitrine/issues) first: your machine's page on the website lists its own. We need:

- Vitrine's version and your system;
- the machine and the model, as the start screen names them;
- what you did, what happened, and what the real machine does, if you know.

Name a game or a ROM by its file name and SHA-1. **Never attach one or link to one**, in an issue, a pull request or a comment. We
remove them. You don't have to choose labels.

## Other ways to help

- Try the games and programs that you know well, on the model that you had, and tell us what is wrong.
- Take a photograph of a machine that has no picture yet, and put it on Wikimedia Commons under a free licence.
- Look through the [list of what we couldn't find](docs/wanted-media.md). A manual or a circuit diagram is often what a machine is
  waiting for.

## Before you write code

A small fix can come straight away. For anything bigger, open an issue first and wait for an answer, so that you don't spend
weekends on something that doesn't fit or that somebody has begun. Two things are settled:

- Vitrine isn't a tool for tool-assisted speedruns. It has saved states, rewind and movies because they let you record and replay
  a session exactly.
- Accuracy comes before speed.

## Building and testing

The [README](README.md#building-from-source) says how to build. The tests run without anyone's ROMs, because every machine
has test programs of our own. Tests that need the original firmware or software skip when they don't find it.

[docs/development.md](docs/development.md) has the rules for the code, and [docs/code-style.md](docs/code-style.md) how it should
read. The most important ones:

- **The same input gives the same frames**, on every system. A movie recorded on Windows has to replay on Linux, so no clocks, threads
  or random numbers of the computer's inside a machine.
- A new machine or model comes with its test program, its picture, its documentation and a way to start each kind of file it takes.
- Say where a fact comes from: a manual, a circuit diagram, a measurement, a test program, or another emulator's source.

## Pull requests

- Branch from `develop` and open the pull request against `develop`. `main` only changes at a release.
- Keep it to one subject. Begin the title with the area: "ZX Spectrum: ...", "UI: ...".
- The tests have to pass on Windows, Linux and macOS. They start by themselves, though for a first contribution somebody has to
  allow them.
- If users will notice the change, add a line to `CHANGELOG.md`.

## Licence

Vitrine is [GPL-3.0-or-later](LICENSE), and so is what you contribute. You keep your copyright. By opening a pull request you say that
you wrote the change, or have the right to give it under this licence.

You may bring in code from other projects if their licence allows it. Keep its notice, and record it in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) in the same change ([docs/licensing.md](docs/licensing.md) says how, and which licences
are compatible). Code that is GPL-2.0-only, non-commercial, without a licence or leaked can't be used, and please don't read it to
write your own version.

## Manners

Be civil, and assume that others mean well. We close discussions that turn hostile.
