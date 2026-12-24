# The Aster CT-80, Lobo MAX-80 and TRS-80 Model II: work log

- 2026-12-23: the CT-80 written, a model of the `trs80` core, with its tests; not yet built.
- 2026-12-23: the MAX-80 written on new shared parts (`TextCrtc`, `FluxStation`, `Msm5832`), not yet built.
- 2026-12-23: the Model II and Model 12 written, a core of their own (`trs80m2`), not yet built.
- 2026-12-24: merge/night merged by the main session and checked; DMK disks told apart by their shape; the MAX-80's stand-in card removed, as its case is its own.
- 2026-12-24: the first build's six failures looked into with real software: the DMA's vector, DMK marks, the MAX-80's
  RAM behind its block, and what three tests typed or waited for.
- 2026-12-24: merge/night merged again; ways to start, the missing test ROM and the shelf's folders added for its new tests.
