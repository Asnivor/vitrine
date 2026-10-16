<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# Schematic tracing tools

These tools turn a scanned CAD logic drawing, such as the Ferranti ULA sheets in `docs/ferranti/`, into a
netlist, and simulate it. They were written to trace the 6C001 (Spectrum ULA) master drawing; see
[`docs/ferranti-ula.md`](../../docs/ferranti-ula.md).

The scans are not in the repository. Nothing here contains drawing content except the coordinates in
the per-drawing `*_manual.json` files.

Every script runs with `python -I` and needs numpy, Pillow and PyMuPDF (`fitz`). Coordinates are
native pixels of the page rendered at 2x (the tracer's `ink.png`).

## Pipeline

| Step | Command | Output |
|---|---|---|
| 1. Wires | `tracer.py build <pdf> <cache>` | `segs.json`: horizontal and vertical wire segments (long lines in chained pieces, since a photographed sheet bends them), and junction dots. Also `ink.png` |
| 2. Symbols | `gates.py template <cache> <name> x0,y0,x1,y1` once per symbol kind, then `gates.py detect <cache> 0.85` | `tpl/*.npy` (cut from the drawing itself) and `gates.json`: every NOR, inverter, buffer, pad and cell box, in four orientations |
| 3. Netlist | `netlist.py build <cache>` (reads `<cache>/manual.json`) | `netlist.json`: nets, and each symbol's pins with roles (in, out, q, nq, t, d, c...) |
| 4. Check | `sim.py check <cache>` | Nets read but not driven, and nets with several drivers. Each one is a tracing fault |

### Inspection helpers

| Script | Purpose |
|---|---|
| `crop.py <pdf> x0,y0,x1,y1 out.png` | The original scan, with coordinate ticks |
| `tracer.py grid <cache> out.jpg box` | The ink image with a labelled grid |
| `tracer.py show <cache> out.jpg box x,y...` | The nets at the given points, drawn in colour |
| `gates.py show` and `netlist.py show` | The detected symbols, and their pins and roles |
| `diag.py <cache> out.jpg box` | Undriven nets in red, driving pins in green |
| `shownet.py`, `netat.py`, `near.py`, `bridge.py` | One net drawn; the net at a point; the segments near a point; the path that joins two points, for finding false connections |

## Conventions the tracer relies on (Ferranti CAD sheets)

- **Wires:** a T junction or a crossing connects only at a dot, and a corner always connects.
- **Wire ink:** wires are solid ink. Photo-stitch seams and pencil notes are faint, so they are dropped.
- **Gates:** they are drawn as NOR, with an inverted (bubbled) output. The output is at the symbol's tip,
  and the inputs are on its back.
- **Cell macros** are defined on sheet `/2` (6C001/2, 5C102/2, 7K010/2):
  - `T`: a toggle flip-flop.
  - `Dc`: a latch with clear.
  - `E/N.E`: the counter cell.
  - `D1 D2`: a two-input D flip-flop.
  - The synchronous reset is the `R` pin.

## 6C001-1 templates

To recreate the templates on the master drawing (`5 - ULA 6C001-1 Logic 101083.pdf`):

```
gates.py template c017 nor 1436,1050,1538,1140
gates.py template c017 inv 1044,527,1146,617
gates.py template c017 buf 781,795,866,882
gates.py template c017 pad 905,815,952,862
gates.py template c017 boxt 1278,508,1370,628
gates.py template c017 boxe 4420,488,4515,606
gates.py template c017 boxd 3240,1558,3336,1678
gates.py template c017 boxdd 2850,4075,2945,4225
gates.py template c017 boxsel 3906,1260,4000,1410
gates.py template c017 invs 7784,3678,7894,3782
gates.py template c017 nor2 4595,4240,4705,4325
gates.py template c017 pad2 1030,2512,1083,2565
```

Then copy `6c001-1_manual.json` to `c017/manual.json`.

## Manual corrections (`manual.json`)

Every entry is checked against the scan by eye:

| Key | Meaning |
|---|---|
| `names` | Pin labels: a point on each named wire |
| `components` | Symbols the detector missed, such as a pad touched by a wire, or the Y/U/V DAC block. `sides` limits which of their edges take wires |
| `erase` | Boxes of annotation (pencil notes, printed labels touching wires, a photo crease) that hold no wire |
| `no_join` | Points where wires cross without connecting, but the trace joined them |
| `cuts`, `joins` | A connection to remove between two points, or one to add |
| `ignore` | Regions whose symbols to drop, such as the title block |

`junctions.py <cache> <pdf> <net | "x,y;x,y"> out.jpg` makes one contact sheet of every doubtful join between
a net's drivers (or between two points), cropped from the scan. That's how false joins are found quickly.

## Status

**6C001-1 master (017): traced and running.**
- 383 components; every net that is read has exactly one driver. `6c001-1_gates.json` holds the symbols and `6c001-1_manual.json` the checked corrections.
- `sim.py` models the cell macros exactly as sheet 6C001/2 defines them:
  - T: toggles on the falling edge; the R variant resets synchronously.
  - Dc: a latch, transparent while its clock is low.
  - D1/D2: latches D1 OR D2.
  - E/N.E counter cell: E toggles, N.E holds, both low clears.
  - The G/N.G/N.E/N.F selector.
- **Result:** run from the oscillator alone, the netlist counts 224-T-state lines (H-J divide by 7) and 312 lines (N-S divide by 39), and drives /INT low for 32 T-states once every 69,888, at counter line 248.
- **Ferranti's own test program** (092), replayed with `membrain.py`, passes its functional tests: decodes, the counter test mode, /INT, CPU halting and every DRAM row bit. The fetch edges are one oscillator cycle early (§3.11 of `docs/ferranti-ula.md`).

To reproduce:

```
tracer.py build <pdf> c017
gates.py template ...                      (as above)
gates.py detect c017 0.85
copy 6c001-1_manual.json to c017/manual.json
netlist.py build c017
sim.py check c017                          -> 0 undriven, 0 multiply driven
frame.py c017 600000                       -> N.INT low pulses 32 T wide, every 69888 T
```

The simulation uses a unit gate delay. The zero-width glitches it shows on decoded outputs are hazards of that model, not of the chip.

## Replaying Ferranti's production test (`membrain.py`)

`membrain.py` runs a Membrain tester listing against a netlist, and reports every compare that disagrees.
The language is decoded in `docs/ferranti-ula.md` §3.11. The listings themselves (091, 092) aren't in the
repository: transcribe them locally, e.g. to `tests/data/local/ferranti-work/membrain/package.mb`.

```
membrain.py c017 package.mb --trace --show --inertial --cycle 40,80,52 --invs 12 [--video]
```

| Option | Meaning |
|---|---|
| `--trace`, `--show` | Print every compare, and the masked pins' values |
| `--inertial` | Inertial gate delays: a pulse shorter than a gate is swallowed (`--gate N` sets the delay, default 2) |
| `--cycle R,F,S` | One tester cycle, in gate delays: the oscillator rises at R and falls at F; compares strobe at S (`end`: settled) |
| `--invs N` | The drawing's small "invs" inverters (the /CAS delay chain) take N gate delays |
| `--video` | Compare channel 58 (luminance) and 45 (sync) through approximations from the colour DAC's logic inputs |
| `--probe net,net` | Print these nets at each compare |
| `--save T file`, `--load file --from T` | Checkpoint at step T, and resume from it (a whole run is about 1.5 M oscillator cycles) |
| `--half N`, `--settle N`, `--strobe N`, `--osc-high`, `--osc-invert`, `--hold-high`, `--latch-high`, `--edge-rise` | Other timing models tried; see §3.11 |

The netlist corrections the replay found are in `6c001-1_manual.json`, as for the drawing. The A2 row-bit
correction goes **against** the drawing, on the test's evidence, and is described in that file's `notes`.

`netlist.py`: a `no_join` point also stops the facing-ends rule bridging the gap it sits in.
