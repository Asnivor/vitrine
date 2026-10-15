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

## Status

On the 6C001-1 master, the symbols are found reliably: 377 components, checked by eye over the sheet.
Automatic wiring still breaks or bridges some nets: 110 nets are read but not driven. Known causes: some pad cells (the circled crosses) are not detected, so wires through them bridge; and dense routing near the output buffers.

The next step is to make `manual.json` complete. It records joins, names and ignored regions, each
checked against the scan. With that done, `sim.py` can run the whole chip.
