<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Debugger, scripts and remote control

For people who take programs apart, and for programs that drive Vitrine.

## Debugger

**Debug** opens it on any machine: the disassembly, registers, breakpoints on addresses and on memory, and every part of the machine's memory. **RAM Watch** follows addresses while you play and finds them by how they change.

## Lua

Scripts are in Lua 5.4, with the names that BizHawk uses: `emu`, `memory`, `joypad`, `savestate`, `client` and more.

```
while emu.framecount() < 600 do
  joypad.set({["Key Space"] = emu.framecount() % 50 < 5})
  emu.frameadvance()
end
```

Run one with `vitrine --lua script.lua`, or without a window with `vitrine-cli run --core c64 --script script.lua`.

## From another program

`vitrine-cli serve --core zxspectrum --port 0` starts a machine that waits for commands on a local socket and runs only the frames it is asked for. A client for Python is in the source, in `tools/vitrine_client`.
