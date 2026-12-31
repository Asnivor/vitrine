<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Automation

One API for scripts and other programs to drive a machine, offered in three ways: in C++ (`api.*`, which the tests use), in
Lua and over TCP. Whatever drives the machine only asks: the program that embeds this decides when frames run.

| Folder | What it is |
|---|---|
| `api.*` | the API itself: memory, controls, states, media, movies |
| `lua/` | Lua 5.4 with BizHawk's names (`emu`, `memory`, `joypad`, `savestate`, ...), run in step with the machine |
| `remote/` | the TCP server: `server.*` the protocol (a length`, `a kind`, `then JSON or bytes)`, ``dispatch.*` the methods |

`tools/vitrine_client` is a client in Python. How to use all three is in [`docs/development.md`](../../docs/development.md).
