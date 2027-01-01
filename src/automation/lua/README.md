<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Lua

Scripts in Lua 5.4, with BizHawk's names for the functions.

| File | What it is |
|---|---|
| `lua_host.*` | runs a script in step with the machine: emu.frameadvance() waits until the next frame has run. Event callbacks can't wait |

The functions are listed in [`docs/development.md`](../../../docs/development.md), and all go through
`automation::Api`.
