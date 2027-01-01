<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Remote control

The API over TCP, for other programs.

| File | What it is |
|---|---|
| `server.*` | the protocol: a length, a kind, then JSON or bytes. Frames run only on request |
| `dispatch.*` | carries out a request. The methods are listed at the head of the header |

`tools/vitrine_client` is a client in Python.
