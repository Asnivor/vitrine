<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Debugger, scripts and remote control

The debugger works on every machine. Open it from the **Debug** menu to see the disassembly and registers, set breakpoints, and look at memory. **RAM Watch** is in the same menu. Use it to find the address where a game keeps its score or lives, by searching for values that change.

## Lua scripts

Scripts are written in Lua 5.4. If you have written any for BizHawk, most of the function names will be familiar. This one taps Space once every 50 frames:

```
while emu.framecount() < 600 do
  joypad.set({["Key Space"] = emu.framecount() % 50 < 5})
  emu.frameadvance()
end
```

Run it with `vitrine --lua script.lua`, or without a window with `vitrine-cli run --core c64 --script script.lua`.

## Controlling it from another program

`vitrine-cli serve --core zxspectrum --port 0` starts a machine and waits for commands on a local network port. The machine only runs when it is told to, one or more frames at a time, which suits automated testing. There is a Python client in the source code under `tools/vitrine_client`.
