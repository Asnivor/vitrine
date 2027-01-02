<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# The recompiler: design

Status: the shared part and the PowerPC 603's translation (Bandai Pippin) exist since 29 December 2026, and the Nintendo 64's VR4300 has its translation since 30 December, ahead of that core; see "What has been learned". The PlayStation's R3000A, the Saturn's two SH-2s and the Nintendo 64's RSP have it too.

## What it is for

A recompiler turns a machine's program into the host's own instructions, a stretch at a time, and keeps them. The consoles from 1996 on need it: the Nintendo 64 (93.75 MHz), the Dreamcast (200 MHz), the PlayStation Portable (333 MHz). It may help the Saturn and the
Pippin too. All others stay with interpreters, which are simpler and fast enough.

| Processor | Machines | Guest |
|---|---|---|
| VR4300 | Nintendo 64 | MIPS III, 64 bits, FPU, TLB; done |
| RSP | Nintendo 64 | MIPS I with vectors of eight halfwords; done, the vector instructions as calls |
| SH-4 | Dreamcast | 32 bits, FPU with vectors, store queues |
| Allegrex | PlayStation Portable | MIPS II, FPU, matrix unit |
| R3000A | PlayStation | MIPS I; done |
| PowerPC 603 | Pippin | done |
| SH-2 | Saturn | two of them, on one bus; done |

## The rules

1. **The interpreter is the truth.** Every processor has a complete one, and the recompiler gives the same state after every block, bit for bit: registers, flags, cycles, memory, the order of accesses to devices. A movie recorded with one replays with the other.
2. **So it is a setting without effect on emulation** (Settings, never SyncSettings), on by default where it exists. States don't say which of the two made them.
3. **One description for both hosts.** x86-64 and ARM64 come from the same code. A host without one of them, or one that forbids code made at run time, uses the interpreter, and the core says so.
4. **Nothing is allocated in `run_frame`.** Code memory, tables and the compiler's own memory are taken when the core starts. When the code memory is full, all of it is dropped and filled again; that is also the only way in which old code goes.
5. **No host time and no counters of "hot" code decide anything that shows.** When a block is compiled may depend on what ran; the result may not.

## What has been learned

- **Blocks must be let in by their certain time, not their longest.** The Pippin has an event every 330 clocks. Counting every access as a miss, a block of 32 instructions seldom fitted, and the interpreter did nearly everything. Now only the time without misses counts at the start, and after a miss the block looks again.
- **What a system does decides what must be quick.** The Pippin's spends its time in Apple's 68000 emulator: jumps through registers into other pages, additions that note an overflow, words at odd addresses. Each needed its own quick way.
- **A processor with its cache's contents needs no marks on memory.** The VR4300's code is made from the lines of its emulated cache. A line's address and words name a unit, the unit has the entries of the blocks that begin in it, and each line of the cache knows its unit's number. A refill or a cache instruction only clears that number. A block that goes on into the next line checks that line's number there.
- **Where the timing follows from the code and the pipeline alone, it can be worked out when the code is made.** The RSP has no cache. A block belongs to an address and a state of the pipeline, and its code only adds up cycles already known.
- **The clocks of a cache's misses can't be known beforehand**, so a load or store is translated for the hit alone, and all else is the interpreter's.
- **Floating point cost the most in the host's control register**, set and read around each operation. Rounding to the nearest, the lost part of a result can be worked out exactly instead (`vr4300_float.cpp`), which halves the time, in the interpreter as well.

The VR4300 on a busy Ryzen 7 5800X, in millions of the guest's clocks a second (the console has 93.75):

| Program | Interpreter | Recompiler |
|---|---|---|
| Counting in a loop | 63 | 3,000 |
| Calls with a stack | 71 | 1,500 |
| Copying, with cache misses | 820 | 2,200 |
| Mostly single-precision arithmetic | 88 | 190 |
| n64-systemtest, mostly exceptions | 165 | 216 |

- **A machine that is only looked after when something is due makes a recompiler simple.** The PlayStation's board used to follow the processor's clock at every instruction. Now it says at which clock the next thing happens, and a block may run as long as each of its instructions begins before that. The states at the end of every field are the same bytes as the interpreter's.
- **A load's delay slot is mostly invisible.** On the R3000 the instruction after a load still finds the register's old value. When that instruction is known not to look, the new value goes into the register at once; otherwise it waits in the state as the interpreter's does.
- **Look for the lines of delay slots too.** A block whose branch ends a line needs the next line's unit. No block ever begins there, so nothing ever filled it in, and the interpreter did 20 million branches of *Gran Turismo 2*.
- **Random programs need anything-at-all words as well.** Two function codes that the R3000 doesn't have were taken for ordinary ones. Only a word that wasn't made by the test's own rules showed it.
- `CodePages` (pages with an entry for each instruction) took the place of the `BlockTable` below, and blocks go to one another through its entries.

## What makes the host's code: sljit

[sljit](https://github.com/zherczeg/sljit) (simplified BSD licence, compatible with ours) takes instructions for an idealised processor and writes them for x86-64, ARM64 and others. It is in PCRE2, and ares's Nintendo 64 is built on it.

| Choice | For | Against |
|---|---|---|
| **sljit** | one description for both hosts; code memory for Windows, Linux and macOS is there; C, small, no dependencies; its memory functions can be replaced (rule 4) | its registers are few and named by role; vectors only for simple things |
| asmjit | complete, allocates registers | each host's instructions written separately |
| xbyak with oaknut | exact control | everything written twice |
| an intermediate language of our own, with our own back ends | could optimise across a block | the most work, and the most places for faults |

sljit goes in as a third-party library with its commit pinned, like the others. vcpkg has no port of it (checked in our copy), so it is vendored under `external/` with a row in `THIRD-PARTY-NOTICES.md`. The RSP's vectors are beyond it: those instructions call C++ functions that use SSE2 or NEON, the
same ones that the interpreter uses. A call for each costs little beside the eight multiplications.

## The parts

`src/devices/cpu/recompiler/`, shared, knows no processor:

| Part | What it does |
|---|---|
| `CodeMemory` | one block of executable memory: takes it, fills it, drops it; says whether this host allows it |
| `CodePages` | from a page of memory (and a state key, see below) to its blocks; forgets a page when it is written to |
| `RegisterCache` | the guest's registers in the host's |
| `Emitter` | a thin C++ layer on sljit: guest registers in host registers, loads and stores of the state structure, calls of C++ functions, exits |

Beside each processor, `src/devices/cpu/<cpu>/<cpu>_recompiler.*` holds that processor's translation. It is a template on the same `Link` as the interpreter, so a memory access that isn't plain RAM calls the same function in both.

### What a block is

- It starts anywhere and ends at a jump with its delay slot, at a page's end, at an instruction that can change the machine's mode, or after 64 instructions.
- Its key is the physical address and the few bits of state that change what an instruction means: for the VR4300 the width of addresses, the FPU's mode and whether COP1 is on, and the byte order; for the SH-4 PR, SZ and FR.
- The state structure is the interpreter's own. Within a block, guest registers live in host registers and go back before anything can look: a call, an exit, an access that may raise an exception.
- **Exceptions.** Each instruction that can raise one knows its address and the cycles so far. On the rare path the block writes these back and leaves for the interpreter's exception code. No signals, no page faults caught from the host.
- **Any instruction may call the interpreter's function for it.** So a translation can begin with all of them doing so, and be right from the first day; then the common ones are written out one by one, with a measurement for each step.

### Time

Every core has a count of cycles up to the next event. A block knows its own number of cycles apart from what a cache miss or an interlock adds, which it counts as it goes. **A block is only entered when its longest time still fits before the next event; otherwise the interpreter goes on to the
event, one instruction at a time.** Interrupts are thus taken at the same instruction in both. An access to a device first brings the cycle count up to date, and may move the next event closer: such an access ends the block when the event is now inside it.

### Code that changes

RAM pages of 4K have a mark when code was made from them. Every write to a marked page, by the processor, the RSP or a DMA, drops that page's blocks: plain writes test the mark in the same step as the address. A processor with an instruction cache (the VR4300, the R3000A, the SH-4) runs **what
its cache holds**, not what the RAM holds, and there are games that rely on it. There a block's validity is that of its cache lines: a block is made from the cached bytes and remembers them, and a refill that brings other bytes drops it.

### The host's side

| Host | Code memory |
|---|---|
| Windows | `VirtualAlloc`, writable and executable; a second mapping where a policy forbids both at once |
| Linux | two mappings of one memory file, one writable, one executable |
| macOS on ARM64 | `MAP_JIT` with `pthread_jit_write_protect_np` for the thread; a signed release needs the entitlement `com.apple.security.cs.allow-jit` |

ARM64 also needs its instruction cache cleared after each block, which sljit does. The block that writes and the thread that runs are the same, so there is no third party to wait for.

### The FPU

The VR4300, the SH-4 and the Allegrex each differ from IEEE and from each other in denormals, NaNs and flags. The interpreters do this in functions that give the same bits on every host. The recompiler calls those first. Then additions, subtractions, multiplications and comparisons of normal numbers, rounded to the
nearest, may be done by the host in place, with a test that sends everything else to the function. IEEE fixes the bits of these, so x86-64 and ARM64 agree. No fused multiply and add.

## How it is checked

1. **Lockstep.** A test build runs the recompiler and an interpreter side by side on a copy of the state: after each block, all registers and cycles must be equal, and so must the list of memory accesses. The first difference prints the block, its guest instructions and both states.
2. **Made-up programs.** For each processor, blocks of random valid instructions with random registers, a few hundred thousand of them, from a fixed seed. This runs in the suite on every platform.
3. **The machines' own test programs** (n64-systemtest and its like) and every core's test ROM of ours run in both modes with the same digests.
4. **Games**: the frame hashes of some minutes of each local game, equal in both.
5. ARM64 through the Mac's runner, x86-64 on Windows and Linux.

## The order of work

1. The shared part with sljit, tested by itself. Done.
2. The PowerPC 603, because the Pippin is there to try it on. Done, and measured further.
3. The SH-2 of the Saturn: measured on 29 December 2026 and left. Virtua Fighter 2 runs at 85 to 105 frames a second on a Ryzen 7 5800X, where the console shows 60. The two processors take 58% of that time, the VDP2 21%, the sound 19%. They take turns about every 17 instructions, because they share a bus and each sees what the other writes, so that a translated stretch would hardly begin before it had to stop. One function for each instruction with its registers' fields known (instead of nested switches) gained nothing either.
   Looked at again on 30 December: nine tenths of what the two processors execute are loops of a few instructions that wait, for an interrupt, for the free timer's capture flag (how Sega's library calls the second processor) or for a delay to run out. A translation would run these faster; `Sh7604` doesn't run them at all (`look_for_waiting()`, `devices/cpu/sh2`), to the same clock. Virtua Fighter 2 went from 97 to 160 frames a second. A recompiler would work on the rest, which still takes turns.
   And once more the same evening, as the SH-2s still took 30 to 50% of the time: done (`devices/cpu/sh2/sh7604_recompiler.*`). With the waiting gone, one processor often has a long turn. The turns that are short are no obstacle after all, thanks to the *careful* blocks: each block exists in two forms, one that is entered only if all of it fits before the limit, and one that looks at the limit before each instruction.
4. The VR4300, the R3000A and the RSP: done. Open: the RSP's vector instructions as the host's own.
5. The SH-4 and the Allegrex with their cores.

## What the interpreters must do for it

- All of a processor's state in one plain structure of fixed layout.
- Decoding apart from execution; one function for each instruction, of the state and the `Link`.
- One place through which every write to RAM that could hold code goes, whoever writes.
- One count of cycles to the next event, which everything that schedules one keeps right.

The Nintendo 64 will need this. The PlayStation's R3000A has it.

## Open

- How much faster it is, which decides what the Dreamcast can do on an ordinary PC. To be measured at step 3, not guessed.
- Whether blocks jump straight to one another. It saves the most after the first steps, but each such jump must still respect the next event. Left for a measurement.
- Phones and consoles that forbid code made at run time are no targets.
