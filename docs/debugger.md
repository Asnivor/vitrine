<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The debugger and RAM Watch

**Status (2026-12-11):** built, for every core with a CPU (the ZX Spectrum, SAM Coupé, Amstrad CPC, BBC Micro
and C64; every new core that gives the debug services gets it free). Headless in `host/debug/`, drawn by the
GUI's debug tools (Shift+F12, or `--panel debug`). Tests: `tests/unit/host/debugger_tests.cpp` (`[debugger]`,
`[ramwatch]`; `[allcores]` steps through every core and checks it ends exactly as an undisturbed run).

## What it does

| Window | What |
|---|---|
| **Debugger** | Run / Break, Step into, Step over (a call: CALL, RST, JSR, BSR, LBSR...), Step out (to the instruction after the routine returns), Frame advance, Run to cursor. Where it stopped: the reason, the frame and the instruction within it. Registers, editable while paused. The disassembly follows the PC with a few instructions before it; click sets the cursor, double-click (or the context menu) a breakpoint. |
| **Breakpoints** | Execute (before the instruction at an address), **Change** (after an instruction changes a byte in any memory domain: works on every core), Read and Write (after an instruction reads or writes an address; the CPU's data accesses, not its opcode fetches: every core). Each can be switched off. |
| **Memory** | BizHawk's Hex Editor: a hex view of each memory domain (the CPU's System Bus first), go to; while paused, click a byte and type two hex digits to change it (the arrows move); bytes the last frame changed in amber; Find next (a byte sequence, round from the selection); Watch (the selected byte to RAM Watch); the address/value poke box as before. |
| **RAM Watch** | BizHawk's RAM Watch: byte, word or double word, little- or big-endian, unsigned, signed, hex, binary, fixed point (12.4, 20.12, 16.16) or float; the previous value (last frame, last change or the original), a change count, **freeze** (the value written before every frame: a cheat), double-click to write a value, separators, reordering. Loads and saves BizHawk's `.wch` files (`userdata/watches/<core>.wch` by default). |
| **RAM Search** | BizHawk's RAM Search: Start takes every address of a domain (bytes, words or double words, aligned or not, signed, unsigned or hex); each search keeps the candidates whose value compares (<, >, <=, >=, =, !=, differs by) with the previous value (at the last search), a number, an address, a change count or a difference; Undo steps back; Watch sends a candidate to RAM Watch. `host::RamSearch`. |
| **Trace logger** | As before: BizHawk's trace format, per instruction, to a file. |

The windows lie docked round the picture, those on the right as tabs. Drag one by its tab to have it float or to dock it
elsewhere; the places are kept (`debug/windows` in the config), and **Tidy** in the Debugger window puts them back.

## How it stops mid-frame on any core

A core runs a whole frame at a time (`Core::run_frame`), and none of them can stop half-way and carry on.
The debugger doesn't ask them to. Cores are deterministic (the movie rules), so:

1. While armed (a breakpoint is set or a step is pending), the debugger saves the core's state before each
   frame, with the frame's input, and counts the instructions the frame runs through the core's execute hook
   (`ExecHooks`), noting the first one where its condition is met.
2. When a frame meets it, the frame still runs to its end as usual (movies, rewind, printers and the rest see
   an ordinary frame). The debugger then saves the end, loads the start, and runs the frame again until the
   hook has been called *n* times, where it **throws** (a private type, not a `std::exception`) out of
   `run_frame`. The core is left holding the exact state between instruction *n − 1* and *n*: registers and
   memory as the CPU sees them there.
3. Stepping, stepping over or out, running to an address and continuing are searches for the next instruction
   meeting a condition: first by replaying the rest of the held frame (throwing at the hit), then, if the frame
   ends first, in the frames the session runs next.
4. Before anything else touches the core (the next frame, a state save or load, media, a movie), the
   `Session` asks the debugger to **settle**: the end state is loaded back. Nothing outside the debugger ever
   sees a core that was stopped part-way.

Edits made while stopped mid-frame (registers, pokes) are journalled with their instruction number and made
again at that point on every replay, and in the final run to the frame's end. A state saved while stopped is the
frame's end.

The `[allcores]` test checks the central promise on every core: after breaking in, stepping, stepping over and
out and resuming, the machine's state is byte-for-byte that of a run the debugger never touched.

**Why not a stoppable frame loop per core?** It would mean surgery on every core's frame loop (and each new
core's), with partial-frame video and audio and resumption to get right in each. The replay costs at most a
frame of emulation per step, which is milliseconds, and works for every core that has an execute hook.

**Limits:**
- Breaking happens at instruction boundaries of the main CPU (the one the execute hook reports); a second CPU
  (the C64's 1541, the BBC's second processor) runs on, as it does in BizHawk.
- Step out follows calls and returns by their disassembly (a conditional call or return counts only when taken),
  and counts an interrupt as a call where the core reports interrupts (the step hook); elsewhere an interrupt
  handler's return can end a step out early.
- Between frames a CPU can be part-way through an instruction (the PC past a prefix); the disassembly then
  marks the instruction that contains the PC.
- Read and Write watchpoints use the core's report of the CPU's data accesses (`ExecHooks::set_ram_access_hook`):
  every core has it (the 6502 cores leave out opcode fetches by SYNC; a 6502's dummy reads count, as they are real
  bus reads). A core without it would have Change alone.

## Listings

`vitrine-cli disassemble --core <id> --from A --to B [--frames N] [--media slot=path] [--trace out.txt]` writes
the CPU's view of memory from A to B (hex) as the debugger shows it (address, bytes, instruction), after running N
frames, to stdout or a file: a whole ROM, or a loaded program once it is in.

## Lua: BizHawk's memory callbacks

`event.onmemoryexecute(fn, address [, name])`, `event.onmemoryread(fn [, address] [, name])` and
`event.onmemorywrite(fn [, address] [, name])` call `fn(address)` from inside the frame as the machine runs (never
on the debugger's replays), as BizHawk's do; each returns an id for `event.unregisterbyid`, and
`event.unregisterbyname` removes them by name. They are listeners on the session's debugger, which owns the core's
hooks (`Debugger::add_exec_listener`, `add_access_listener`), so they work beside breakpoints and the GUI's tools.

## The remote protocol

`debug.breakpoints`, `debug.add_breakpoint [kind, address, domain]`, `debug.remove_breakpoint [index]`,
`debug.clear_breakpoints`, `debug.step [how=into|over|out]`, `debug.run_to [address]`, `debug.resume`,
`debug.position` and `debug.disassemble [address, count]` (`src/automation/remote/dispatch.h`). A step or run
that the frame held doesn't reach runs frames on the server until the debugger stops (at most `max_frames`,
600 by default; `debug.resume` runs none unless asked), and answers where it stopped. Registers and memory are
read with `emu.registers` and `memory.read` as usual: while stopped, they are the machine's mid-frame.

## Headless

`host::Debugger` (attach it to a `Session`; it registers itself) and `host::RamWatch` hold all of it. The GUI
only draws them. `Session::set_before_frame` is where RAM Watch writes its frozen values.

## Not done yet

